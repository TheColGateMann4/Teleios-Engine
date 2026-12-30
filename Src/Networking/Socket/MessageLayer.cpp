#include "MessageLayer.h"
#include "Macros/ErrorMacros.h"

#include <iterator>

namespace
{
	constexpr std::size_t maxUnansweredRequests = 1024;
	constexpr std::size_t maxRejectionTextSize = 1024;

	// sets a flag for as long as it lives, also when an exception passes
	class FlagScope
	{
	public:
		explicit FlagScope(bool& flag) : m_flag(flag) { m_flag = true; }
		FlagScope(const FlagScope&) = delete;
		FlagScope& operator=(const FlagScope&) = delete;
		~FlagScope() { m_flag = false; }

	private:
		bool& m_flag;
	};

	template<typename T>
	std::shared_ptr<const T> Share(T function)
	{
		if (!function)
			return nullptr;

		return std::make_shared<const T>(std::move(function));
	}
}

MessageLayer::MessageLayer(std::unique_ptr<NetworkTransport> transport, std::size_t maxMessageSize, bool isClient)
	:
	m_transport(std::move(transport)),
	m_maxMessageSize(maxMessageSize),
	m_isClient(isClient),
	m_machineId(isClient ? MachineId{} : serverMachineId)
{

}

void MessageLayer::Update(float deltaTime)
{
	THROW_OBJECT_STATE_ERROR_IF("Network endpoint can't be updated from its own handler", m_isUpdating);
	const FlagScope updating(m_isUpdating);

	m_time += deltaTime;
	m_transport->Update(deltaTime, *this);

	DispatchEvents();

	// after the answers which have already arrived
	ExpireRequests();
	DispatchEvents();

	// so that what handlers have sent does not wait for the next update
	m_transport->Flush();
}

void MessageLayer::Flush()
{
	m_transport->Flush();
}

void MessageLayer::AddConnection(ConnectionId connection, MachineId machine)
{
	m_connections[connection].machineId = machine;
}

void MessageLayer::Close(ConnectionId connection, DisconnectReason reason, const std::string& text)
{
	// may already be gone, for example disconnected by the handler which failed
	if (!HasConnection(connection))
		return;

	m_transport->Disconnect(connection, reason, text);

	for (Event& event : Remove(connection, reason, text))
		m_events.push_back(std::move(event));
}

void MessageLayer::Discard(ConnectionId connection)
{
	if (!HasConnection(connection))
		return;

	m_transport->Disconnect(connection, DisconnectReason::LocalRequest, {});

	// only the requests have to hear about it
	std::vector<Event> events = Remove(connection, DisconnectReason::LocalRequest, {});
	events.pop_back();

	for (Event& event : events)
		m_events.push_back(std::move(event));
}

void MessageLayer::SetMachineId(MachineId machine)
{
	m_machineId = machine;
}

std::vector<ConnectionId> MessageLayer::GetAllConnections() const
{
	std::vector<ConnectionId> connections;

	for (const auto& [id, data] : m_connections)
		connections.push_back(id);

	return connections;
}

ConnectionId MessageLayer::Connect(const std::string& host, std::uint16_t port)
{
	const ConnectionId connection = m_transport->Connect(host, port);
	m_connections.emplace(connection, ConnectionData{});

	return connection;
}

void MessageLayer::Disconnect(ConnectionId connection, const std::string& text)
{
	const auto iterator = m_connections.find(connection);

	// incoming ones are unknown to the application until they are established
	if (iterator == m_connections.end() || (!m_isClient && !iterator->second.isEstablished))
		return;

	Close(connection, DisconnectReason::LocalRequest, text);
}

std::uint16_t MessageLayer::GetPort() const
{
	return m_transport->GetPort();
}

void MessageLayer::Send(ConnectionId connection, std::uint16_t packetId, std::span<const std::byte> body, NetworkDelivery delivery)
{
	CheckSize(body.size(), delivery);

	if (IsEstablished(connection))
		SendMessageData(connection, NetworkMessageType::Indication, packetId, 0, body, delivery);
}

void MessageLayer::Broadcast(std::uint16_t packetId, std::span<const std::byte> body, NetworkDelivery delivery, ConnectionId except)
{
	CheckSize(body.size(), delivery);

	for (const ConnectionId connection : m_establishedConnections)
		if (connection != except)
			SendMessageData(connection, NetworkMessageType::Indication, packetId, 0, body, delivery);
}

void MessageLayer::SendRequest(ConnectionId connection, std::uint16_t packetId, std::span<const std::byte> body, std::uint16_t confirmationId,
	ResponseFunction function, float timeout)
{
	CheckSize(body.size(), NetworkDelivery::Reliable);

	if (!IsEstablished(connection))
	{
		Event event;
		event.type = Event::Type::RequestEnded;
		event.function = std::move(function);
		m_events.push_back(std::move(event));
		return;
	}

	if (++m_lastRequestId == 0)
		++m_lastRequestId;

	m_requests[m_lastRequestId] = { connection, confirmationId, std::move(function), m_time + timeout };
	SendMessageData(connection, NetworkMessageType::Request, packetId, m_lastRequestId, body, NetworkDelivery::Reliable);
}

void MessageLayer::SetIndicationFunction(std::uint16_t packetId, IndicationFunction function)
{
	m_indicationFunctions[packetId] = Share(std::move(function));
}

void MessageLayer::SetRequestFunction(std::uint16_t packetId, RequestFunction function)
{
	m_requestFunctions[packetId] = Share(std::move(function));
}

void MessageLayer::SetConnectedHandler(NetworkEndpoint::ConnectedHandler handler)
{
	m_connectedHandler = Share(std::move(handler));
}

void MessageLayer::SetDisconnectedHandler(NetworkEndpoint::DisconnectedHandler handler)
{
	m_disconnectedHandler = Share(std::move(handler));
}

const std::vector<ConnectionId>& MessageLayer::GetConnections() const
{
	return m_establishedConnections;
}

bool MessageLayer::HasConnection(ConnectionId connection) const
{
	return m_connections.contains(connection);
}

bool MessageLayer::IsEstablished(ConnectionId connection) const
{
	const auto iterator = m_connections.find(connection);
	return iterator != m_connections.end() && iterator->second.isEstablished;
}

MachineId MessageLayer::GetMachineId() const
{
	return m_machineId;
}

MachineId MessageLayer::GetMachineId(ConnectionId connection) const
{
	const auto iterator = m_connections.find(connection);
	if (iterator != m_connections.end())
		return iterator->second.machineId;

	return connection == m_endedConnection ? m_endedMachine : MachineId{};
}

NetworkStatistics MessageLayer::GetStatistics(ConnectionId connection) const
{
	return IsEstablished(connection) ? m_transport->GetStatistics(connection) : NetworkStatistics{};
}

std::string MessageLayer::GetAddress(ConnectionId connection) const
{
	return HasConnection(connection) ? m_transport->GetAddress(connection) : std::string{};
}

std::size_t MessageLayer::GetMaxUnreliableSize() const
{
	const std::size_t size = m_transport->GetMaxUnreliableSize();
	const std::size_t available = size > maxMessageHeaderSize ? size - maxMessageHeaderSize : 0;

	return (std::min)(available, m_maxMessageSize);
}

void MessageLayer::OnConnected(ConnectionId connection, MachineId localMachine, MachineId remoteMachine)
{
	m_connections[connection].machineId = remoteMachine;

	Event event;
	event.type = Event::Type::Connected;
	event.connection = connection;
	event.localMachine = localMachine;
	m_events.push_back(std::move(event));
}

void MessageLayer::OnMessage(ConnectionId connection, std::vector<std::byte> message)
{
	Event event;
	event.type = Event::Type::Message;
	event.connection = connection;
	event.message = std::move(message);
	m_events.push_back(std::move(event));
}

void MessageLayer::OnDisconnected(ConnectionId connection, DisconnectReason reason, const std::string& text)
{
	Event event;
	event.type = Event::Type::TransportDisconnected;
	event.connection = connection;
	event.reason = reason;
	event.text = text;
	m_events.push_back(std::move(event));
}

void MessageLayer::Confirm(ConnectionId connection, std::uint32_t requestId, std::uint16_t packetId, std::span<const std::byte> body)
{
	CheckSize(body.size(), NetworkDelivery::Reliable);

	const auto iterator = m_connections.find(connection);

	if (iterator != m_connections.end() && iterator->second.unansweredRequests.erase(requestId) != 0)
		SendMessageData(connection, NetworkMessageType::Confirmation, packetId, requestId, body, NetworkDelivery::Reliable);
}

void MessageLayer::Reject(ConnectionId connection, std::uint32_t requestId, std::uint16_t requestPacketId, std::uint32_t code, std::string_view text)
{
	const auto iterator = m_connections.find(connection);

	if (iterator == m_connections.end() || iterator->second.unansweredRequests.erase(requestId) == 0)
		return;

	PacketWriter writer;
	writer.Write(code);
	writer.WriteString(text.substr(0, maxRejectionTextSize));

	SendMessageData(connection, NetworkMessageType::Rejection, requestPacketId, requestId, writer.GetData(), NetworkDelivery::Reliable);
}

void MessageLayer::DispatchEvents()
{
	// those added by handlers wait for the next update, so handlers can't keep this one going
	m_eventsToDispatch = m_events.size();

	while (m_eventsToDispatch > 0)
	{
		m_eventsToDispatch--;

		Event event = std::move(m_events.front());
		m_events.pop_front();

		DispatchEvent(event);
	}
}

void MessageLayer::DispatchEvent(Event& event)
{
	switch (event.type)
	{
		case Event::Type::Connected:
		{
			const auto iterator = m_connections.find(event.connection);

			// may have been disconnected meanwhile
			if (iterator == m_connections.end())
				return;

			iterator->second.isEstablished = true;
			m_establishedConnections.push_back(event.connection);
			m_machineId = event.localMachine;

			if (const auto handler = m_connectedHandler)
				(*handler)(event.connection);

			break;
		}

		case Event::Type::Message:
			DispatchMessage(event.connection, event.message);
			break;

		case Event::Type::TransportDisconnected:
		{
			if (!HasConnection(event.connection))
				return;

			// these run next, before anything else
			std::vector<Event> events = Remove(event.connection, event.reason, event.text);
			m_eventsToDispatch += events.size();
			m_events.insert(m_events.begin(), std::make_move_iterator(events.begin()), std::make_move_iterator(events.end()));
			break;
		}

		case Event::Type::RequestEnded:
			event.function(event.status, {}, 0, {});
			break;

		case Event::Type::Disconnected:
			if (const auto handler = m_disconnectedHandler)
			{
				// the connection is gone, but its machine id is still asked for in the handler
				const EndedScope ended(*this, event.connection, event.remoteMachine);
				(*handler)(event.connection, event.reason, event.text);
			}

			break;
	}
}

void MessageLayer::DispatchMessage(ConnectionId connection, std::span<const std::byte> message)
{
	// messages of a connection which is gone are dropped
	if (!IsEstablished(connection))
		return;

	PacketReader reader(message);
	const NetworkMessageType type = reader.Read<NetworkMessageType>();
	const std::uint16_t packetId = reader.Read<std::uint16_t>();
	const std::uint32_t requestId = type == NetworkMessageType::Indication ? 0 : reader.Read<std::uint32_t>();
	const std::span<const std::byte> body = reader.ReadBytes(reader.GetRemaining());

	if (!reader.IsValid() || type > NetworkMessageType::Rejection || body.size() > m_maxMessageSize)
	{
		Fail(connection, "received a bad message");
		return;
	}

	if (type == NetworkMessageType::Indication)
	{
		const auto iterator = m_indicationFunctions.find(packetId);

		if (iterator == m_indicationFunctions.end())
			return;

		if (const auto function = iterator->second)
			if (!(*function)(connection, body))
				Fail(connection, "received a packet which can't be read");
	}
	else if (type == NetworkMessageType::Request)
		DispatchRequest(connection, packetId, requestId, body);
	else
		DispatchResponse(connection, type, packetId, requestId, body);
}

void MessageLayer::DispatchRequest(ConnectionId connection, std::uint16_t packetId, std::uint32_t requestId, std::span<const std::byte> body)
{
	ConnectionData& data = m_connections.at(connection);
	const bool isTooMany = data.unansweredRequests.size() >= maxUnansweredRequests;

	if (!data.unansweredRequests.insert(requestId).second)
	{
		Fail(connection, "received a request id twice");
		return;
	}

	if (isTooMany)
	{
		Reject(connection, requestId, packetId, NetworkRejection::TooManyRequests, "too many unanswered requests");
		return;
	}

	const auto iterator = m_requestFunctions.find(packetId);

	if (iterator == m_requestFunctions.end() || !iterator->second)
	{
		Reject(connection, requestId, packetId, NetworkRejection::NoHandler, "nothing handles this request");
		return;
	}

	const auto function = iterator->second;
	NetworkResponder responder(weak_from_this(), connection, requestId, packetId);

	// the connection is removed before the responder could answer
	if (!(*function)(connection, body, responder))
		Fail(connection, "received a packet which can't be read");
}

void MessageLayer::DispatchResponse(ConnectionId connection, NetworkMessageType type, std::uint16_t packetId, std::uint32_t requestId, std::span<const std::byte> body)
{
	const auto iterator = m_requests.find(requestId);

	// late answers are ignored
	if (iterator == m_requests.end() || iterator->second.connection != connection)
		return;

	std::uint32_t code = 0;
	std::string text;
	NetworkRequestStatus status = NetworkRequestStatus::Confirmed;

	if (type == NetworkMessageType::Rejection)
	{
		PacketReader reader(body);
		code = reader.Read<std::uint32_t>();
		text = reader.ReadString();
		status = NetworkRequestStatus::Rejected;
		body = {};

		if (!reader.IsValid() || !reader.IsAtEnd())
		{
			Fail(connection, "received a bad rejection");
			return;
		}
	}
	else if (packetId != iterator->second.confirmationId)
	{
		Fail(connection, "received a confirmation of a wrong type");
		return;
	}

	PendingRequest request = std::move(iterator->second);
	m_requests.erase(iterator);

	if (!request.function(status, body, code, text))
	{
		// put back, so it ends with the connection
		m_requests.emplace(requestId, std::move(request));
		Fail(connection, "received a packet which can't be read");
	}
}

void MessageLayer::ExpireRequests()
{
	for (auto iterator = m_requests.begin(); iterator != m_requests.end();)
	{
		if (iterator->second.deadline > m_time)
		{
			++iterator;
			continue;
		}

		Event event;
		event.type = Event::Type::RequestEnded;
		event.status = NetworkRequestStatus::TimedOut;
		event.function = std::move(iterator->second.function);
		m_events.push_back(std::move(event));

		iterator = m_requests.erase(iterator);
	}
}

std::vector<MessageLayer::Event> MessageLayer::Remove(ConnectionId connection, DisconnectReason reason, const std::string& text)
{
	const MachineId machine = GetMachineId(connection);

	m_connections.erase(connection);
	std::erase(m_establishedConnections, connection);

	if (m_isClient && m_connections.empty())
		m_machineId = {};

	std::vector<Event> events;

	for (auto iterator = m_requests.begin(); iterator != m_requests.end();)
	{
		if (iterator->second.connection != connection)
		{
			++iterator;
			continue;
		}

		Event& event = events.emplace_back();
		event.type = Event::Type::RequestEnded;
		event.function = std::move(iterator->second.function);

		iterator = m_requests.erase(iterator);
	}

	Event& event = events.emplace_back();
	event.type = Event::Type::Disconnected;
	event.connection = connection;
	event.remoteMachine = machine;
	event.reason = reason;
	event.text = text;

	return events;
}

void MessageLayer::Fail(ConnectionId connection, const std::string& text)
{
	Close(connection, DisconnectReason::ProtocolError, text);
}

void MessageLayer::SendMessageData(ConnectionId connection, NetworkMessageType type, std::uint16_t packetId, std::uint32_t requestId,
	std::span<const std::byte> body, NetworkDelivery delivery)
{
	PacketWriter writer;
	writer.Write(type);
	writer.Write(packetId);

	if (type != NetworkMessageType::Indication)
		writer.Write(requestId);

	writer.WriteBytes(body);
	m_transport->Send(connection, writer.GetData(), delivery);
}

void MessageLayer::CheckSize(std::size_t bodySize, NetworkDelivery delivery) const
{
	THROW_INTERNAL_ERROR_IF("Network packet is larger than the max message size", bodySize > m_maxMessageSize);
	THROW_INTERNAL_ERROR_IF("Network packet is too large for unreliable delivery",
		delivery == NetworkDelivery::Unreliable && bodySize > GetMaxUnreliableSize());
}
