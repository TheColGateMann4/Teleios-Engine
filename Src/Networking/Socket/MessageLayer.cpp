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

MessageLayer::MessageLayer(std::unique_ptr<NetworkTransport> transport, const NetworkOptions& options, bool isClient)
	:
	m_transport(std::move(transport)),
	m_maxMessageSize(options.GetMaxMessageSize()),
	m_maxConnections(options.GetMaxConnections()),
	m_timeout(options.GetTimeout()),
	m_credentials(options.GetCredentials()),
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
	ExpireAdmissions();
	DecideHeldAdmissions();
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
	ConnectionData& data = m_connections[connection];
	data.admission = Admission::None;
	data.machineId = machine;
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
	std::erase_if(events, [](const Event& event) { return event.type == Event::Type::Disconnected; });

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
	m_connections[connection].admission = Admission::Outgoing;

	return connection;
}

void MessageLayer::Disconnect(ConnectionId connection, const std::string& text)
{
	const auto iterator = m_connections.find(connection);

	if (iterator == m_connections.end())
		return;

	// not established ones are unknown to the application, unless its admission handler got them
	if (!m_isClient && !iterator->second.isEstablished && (!iterator->second.hasCredentials || iterator->second.heldCredentials))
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

void MessageLayer::SetAdmissionHandler(NetworkEndpoint::AdmissionHandler handler)
{
	m_admissionHandler = Share(std::move(handler));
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
	ConnectionData& data = m_connections[connection];
	data.localMachine = localMachine;
	data.machineId = remoteMachine;
	// the other side waits longer, so it hears that it was not admitted in time
	data.deadline = m_time + (data.admission == Admission::Incoming ? m_timeout : 2.0 * m_timeout);

	Event event;
	event.type = Event::Type::Connected;
	event.connection = connection;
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

			// incoming ones send their credentials first
			if (iterator->second.admission == Admission::Outgoing)
				SendMessageData(event.connection, NetworkMessageType::Indication, admissionRequestPacketId, 0, m_credentials, NetworkDelivery::Reliable);
			else if (iterator->second.admission == Admission::None)
				Establish(event.connection);

			break;
		}

		case Event::Type::Accepted:
			AcceptNow(event.connection);
			break;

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
	const auto connectionIterator = m_connections.find(connection);

	if (connectionIterator == m_connections.end())
		return;

	const ConnectionData& data = connectionIterator->second;

	PacketReader reader(message);
	const NetworkMessageType type = reader.Read<NetworkMessageType>();
	const std::uint16_t packetId = reader.Read<std::uint16_t>();
	const std::uint32_t requestId = type == NetworkMessageType::Indication ? 0 : reader.Read<std::uint32_t>();
	const std::span<const std::byte> body = reader.ReadBytes(reader.GetRemaining());

	if (!reader.IsValid() || type > NetworkMessageType::Rejection)
	{
		Fail(connection, "received a bad message");
		return;
	}

	// these have limits of their own
	if (type == NetworkMessageType::Indication && packetId == admissionRequestPacketId)
	{
		HandleAdmissionRequest(connection, body);
		return;
	}

	if (type == NetworkMessageType::Indication && packetId == admissionAnswerPacketId)
	{
		HandleAdmissionAnswer(connection, body);
		return;
	}

	if (!data.isEstablished)
	{
		// an unreliable one of a server which has accepted may overtake its answer
		if (data.admission == Admission::Incoming || (data.admission == Admission::Outgoing && type != NetworkMessageType::Indication))
			Fail(connection, "received a message before the admission");

		return;
	}

	if (body.size() > m_maxMessageSize)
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

bool MessageLayer::IsAwaitingAdmission(ConnectionId connection) const
{
	const auto iterator = m_connections.find(connection);

	return iterator != m_connections.end() && iterator->second.hasCredentials && !iterator->second.heldCredentials
		&& !iterator->second.isEstablished && !iterator->second.isAccepted;
}

void MessageLayer::Accept(ConnectionId connection)
{
	if (!IsAwaitingAdmission(connection))
		return;

	m_connections.at(connection).isAccepted = true;

	Event event;
	event.type = Event::Type::Accepted;
	event.connection = connection;

	// from a handler it runs next, otherwise in the next update
	if (m_isUpdating)
	{
		m_events.push_front(std::move(event));
		m_eventsToDispatch++;
	}
	else
		m_events.push_back(std::move(event));
}

void MessageLayer::Refuse(ConnectionId connection, std::string_view text)
{
	if (IsAwaitingAdmission(connection))
		RefuseNow(connection, DisconnectReason::Refused, text);
}

void MessageLayer::Establish(ConnectionId connection)
{
	ConnectionData& data = m_connections.at(connection);
	data.isEstablished = true;
	m_establishedConnections.push_back(connection);
	m_machineId = data.localMachine;

	if (const auto handler = m_connectedHandler)
		(*handler)(connection);
}

void MessageLayer::HandleAdmissionRequest(ConnectionId connection, std::span<const std::byte> credentials)
{
	ConnectionData& data = m_connections.at(connection);

	if (data.admission != Admission::Incoming || data.isEstablished || data.hasCredentials
		|| credentials.size() > NetworkOptions::maxCredentialsSize)
	{
		Fail(connection, "received credentials which were not expected");
		return;
	}

	data.hasCredentials = true;
	DecideAdmission(connection, credentials);
}

void MessageLayer::DecideAdmission(ConnectionId connection, std::span<const std::byte> credentials)
{
	// before the application is asked
	if (IsFull())
	{
		if (m_transport->IsMakingRoom(connection))
			m_connections.at(connection).heldCredentials.emplace(credentials.begin(), credentials.end());
		else
			RefuseNow(connection, DisconnectReason::ServerFull, "server is full");
	}
	else if (const auto handler = m_admissionHandler)
	{
		NetworkAdmission admission(weak_from_this(), connection, m_transport->GetAddress(connection), { credentials.begin(), credentials.end() });
		(*handler)(std::move(admission));
	}
	else
		AcceptNow(connection);
}

void MessageLayer::DecideHeldAdmissions()
{
	// collected first, as a handler may disconnect
	std::vector<ConnectionId> held;

	for (const auto& [id, data] : m_connections)
		if (data.heldCredentials)
			held.push_back(id);

	for (const ConnectionId connection : held)
	{
		const auto iterator = m_connections.find(connection);

		if (iterator == m_connections.end() || (IsFull() && m_transport->IsMakingRoom(connection)))
			continue;

		const std::vector<std::byte> credentials = std::move(*iterator->second.heldCredentials);
		iterator->second.heldCredentials.reset();
		DecideAdmission(connection, credentials);
	}
}

void MessageLayer::HandleAdmissionAnswer(ConnectionId connection, std::span<const std::byte> body)
{
	const ConnectionData& data = m_connections.at(connection);

	PacketReader reader(body);
	const bool isAccepted = reader.Read<bool>();
	DisconnectReason reason = DisconnectReason::Refused;
	std::string text;

	if (!isAccepted)
	{
		reason = reader.Read<DisconnectReason>();
		text = reader.ReadString();
	}

	const bool isKnownReason = reason == DisconnectReason::Refused || reason == DisconnectReason::ServerFull || reason == DisconnectReason::Timeout;

	if (data.admission != Admission::Outgoing || data.isEstablished || !reader.IsValid() || !reader.IsAtEnd()
		|| !isKnownReason || text.size() > maxRefusalTextSize)
	{
		Fail(connection, "received an admission answer which was not expected");
		return;
	}

	if (isAccepted)
		Establish(connection);
	else
		Close(connection, reason, text);
}

void MessageLayer::AcceptNow(ConnectionId connection)
{
	if (!HasConnection(connection))
		return;

	// others may have been accepted meanwhile
	if (IsFull())
	{
		RefuseNow(connection, DisconnectReason::ServerFull, "server is full");
		return;
	}

	// sent first, so it arrives before anything the connected handler sends
	PacketWriter writer;
	writer.Write(true);
	SendMessageData(connection, NetworkMessageType::Indication, admissionAnswerPacketId, 0, writer.GetData(), NetworkDelivery::Reliable);

	Establish(connection);
}

void MessageLayer::RefuseNow(ConnectionId connection, DisconnectReason reason, std::string_view text)
{
	const std::string cut(text.substr(0, maxRefusalTextSize));

	PacketWriter writer;
	writer.Write(false);
	writer.Write(reason);
	writer.WriteString(cut);
	SendMessageData(connection, NetworkMessageType::Indication, admissionAnswerPacketId, 0, writer.GetData(), NetworkDelivery::Reliable);

	Close(connection, reason, cut);
}

void MessageLayer::ExpireAdmissions()
{
	std::vector<ConnectionId> expired;

	// the deadline is known once the transport has connected
	for (const auto& [id, data] : m_connections)
		if (data.admission != Admission::None && data.machineId && !data.isEstablished && !data.isAccepted && data.deadline <= m_time)
			expired.push_back(id);

	for (const ConnectionId connection : expired)
	{
		if (m_connections.at(connection).admission == Admission::Incoming)
			RefuseNow(connection, DisconnectReason::Timeout, "not admitted in time");
		else
			Close(connection, DisconnectReason::Timeout, "no answer to the admission");
	}
}

bool MessageLayer::IsFull() const
{
	return m_establishedConnections.size() >= m_maxConnections;
}

std::vector<MessageLayer::Event> MessageLayer::Remove(ConnectionId connection, DisconnectReason reason, const std::string& text)
{
	const MachineId machine = GetMachineId(connection);

	// the application never heard of incoming ones which were not admitted
	const auto found = m_connections.find(connection);
	const bool isUnknown = found != m_connections.end() && found->second.admission == Admission::Incoming && !found->second.isEstablished;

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

	if (isUnknown)
		return events;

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
