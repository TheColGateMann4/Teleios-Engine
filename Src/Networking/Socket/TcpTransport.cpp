#include "TcpTransport.h"
#include "Networking/PacketReader.h"
#include "Macros/ErrorMacros.h"

#include <algorithm>

namespace
{
	constexpr std::uint32_t protocolMagic = 0x4E4C4554; // "TELN"
	constexpr std::uint16_t protocolVersion = 2;

	constexpr std::size_t maxHandshakeSize = 128; // Hello and Accept, which holds the keys of the server
	constexpr std::size_t maxCloseTextSize = 256;
	constexpr std::size_t maxPendingConnections = 64; // handshaking or closing ones on a server
	constexpr float serverHandshakeTimeout = 5.0f;
	constexpr float closingTimeout = 2.0f;
	constexpr std::size_t receiveBudget = 1024 * 1024; // of one connection in one update

	PacketWriter StartMessage(NetworkMessageType type)
	{
		PacketWriter writer;
		writer.Write(type);
		return writer;
	}

	// what both sides sent in clear before the accept. The key of the client is added by the handshake
	std::vector<std::byte> MakeTranscript(std::uint32_t applicationVersion)
	{
		constexpr std::string_view label = "teleios tcp";

		PacketWriter writer;
		writer.WriteBytes(std::as_bytes(std::span(label)));
		writer.Write(protocolVersion);
		writer.Write(applicationVersion);

		return writer.TakeData();
	}
}

TcpTransport::TcpTransport(const NetworkOptions& options)
	:
	m_options(options),
	m_receiveBuffer(64 * 1024)
{

}

TcpTransport::~TcpTransport()
{
	for (auto& [id, connection] : m_connections)
	{
		if (!connection->socket.IsValid())
			continue;

		if (connection->state == State::Established && !connection->failure)
			QueueClose(*connection, DisconnectReason::LocalRequest, {});

		Flush(*connection);
		connection->socket.ShutdownSend();

		// closing with unread data would reset the connection and could lose the notice
		for (std::size_t received = 0; received < receiveBudget;)
		{
			const SocketResult result = connection->socket.Receive(m_receiveBuffer);

			if (result.status != SocketStatus::Ok)
				break;

			received += result.size;
		}
	}
}

void TcpTransport::Listen(std::uint16_t port)
{
	THROW_OBJECT_STATE_ERROR_IF("Listening needs a key pair", !m_options.GetKeyPair());

	m_listener = TcpSocket::Listen(port);
	THROW_INTERNAL_ERROR_IF("Failed to listen on the port, it may be taken", !m_listener.IsValid());
}

std::uint16_t TcpTransport::GetPort() const
{
	return m_listener.GetLocalPort();
}

ConnectionId TcpTransport::Connect(const std::string& host, std::uint16_t port)
{
	THROW_INTERNAL_ERROR_IF("Host to connect to is empty", host.empty());
	THROW_INTERNAL_ERROR_IF("Port to connect to is 0", port == 0);
	THROW_OBJECT_STATE_ERROR_IF("Connecting needs the key of the server, or unknown servers have to be allowed",
		!m_options.GetServerKey() && !m_options.AreUnknownServersAllowed());

	auto connection = std::make_unique<Connection>(maxHandshakeSize);
	connection->id = { ++m_lastConnectionId };
	connection->state = State::Resolving;
	connection->isOutgoing = true;
	connection->lookup.emplace(host, port);

	const ConnectionId id = connection->id;
	m_connections.emplace(id, std::move(connection));

	return id;
}

void TcpTransport::Update(float deltaTime, NetworkTransportListener& listener)
{
	m_time += deltaTime;

	if (m_listener.IsValid())
		AcceptConnections();

	for (auto iterator = m_connections.begin(); iterator != m_connections.end();)
	{
		if (UpdateConnection(*iterator->second, deltaTime, listener))
			++iterator;
		else
			iterator = m_connections.erase(iterator);
	}
}

void TcpTransport::Send(ConnectionId connection, std::span<const std::byte> message, NetworkDelivery)
{
	Connection* pConnection = Find(connection);

	if (pConnection == nullptr || pConnection->state != State::Established || pConnection->failure)
		return;

	const std::size_t queued = pConnection->output.size() - pConnection->outputOffset;

	if (queued + MessageFramer::headerSize + message.size() + CryptoChannel::tagSize > m_options.GetMaxQueuedBytes())
	{
		pConnection->failure = Failure{ DisconnectReason::QueueFull, "too much data is waiting to be sent" };
		return;
	}

	Queue(*pConnection, message);
	Flush(*pConnection);
}

void TcpTransport::Flush()
{
	for (auto& [id, connection] : m_connections)
		if ((connection->state == State::Established || connection->state == State::Closing) && !connection->failure)
			Flush(*connection);
}

void TcpTransport::Disconnect(ConnectionId connection, DisconnectReason reason, const std::string& text)
{
	Connection* pConnection = Find(connection);

	if (pConnection == nullptr || pConnection->state == State::Closing)
		return;

	if (pConnection->state != State::Established || pConnection->failure)
	{
		m_connections.erase(connection);
		return;
	}

	QueueClose(*pConnection, reason, text);
	StartClosing(*pConnection);
}

NetworkStatistics TcpTransport::GetStatistics(ConnectionId connection) const
{
	const Connection* pConnection = Find(connection);
	return pConnection != nullptr ? pConnection->statistics : NetworkStatistics{};
}

std::string TcpTransport::GetAddress(ConnectionId connection) const
{
	const Connection* pConnection = Find(connection);
	return pConnection != nullptr ? pConnection->address : std::string{};
}

std::size_t TcpTransport::GetMaxUnreliableSize() const
{
	// nothing is lost or split here
	return m_options.GetMaxMessageSize() + maxMessageHeaderSize;
}

void TcpTransport::AcceptConnections()
{
	std::size_t pending = m_connections.size() - CountEstablished();

	// limited, so a flood of connections can't hold the update
	for (std::size_t i = 0; i < maxPendingConnections; i++)
	{
		SocketAddress address;
		TcpSocket socket = m_listener.Accept(address);

		if (!socket.IsValid())
			return;

		if (pending >= maxPendingConnections)
			continue; // closes the socket

		auto connection = std::make_unique<Connection>(maxHandshakeSize);
		connection->id = { ++m_lastConnectionId };
		connection->socket = std::move(socket);
		connection->address = address.ToString();

		const ConnectionId id = connection->id;
		m_connections.emplace(id, std::move(connection));
		pending++;
	}
}

bool TcpTransport::UpdateConnection(Connection& connection, float deltaTime, NetworkTransportListener& listener)
{
	if (connection.failure)
		return Drop(connection, connection.failure->reason, connection.failure->text, listener);

	if (connection.state == State::Closing)
		return UpdateClosing(connection, deltaTime);

	if (connection.state == State::Resolving || connection.state == State::Connecting)
		return UpdateConnecting(connection, deltaTime, listener);

	connection.age += deltaTime;
	connection.silence += deltaTime;
	connection.sinceHeartbeat += deltaTime;

	Flush(connection);

	if (!Receive(connection, listener))
		return false;

	// refused by the handshake just now
	if (connection.state == State::Closing)
		return true;

	if (connection.state == State::Handshake)
	{
		const float timeout = connection.isOutgoing ? m_options.GetTimeout() : serverHandshakeTimeout;

		if (connection.age >= timeout)
			return Drop(connection, DisconnectReason::Timeout, "handshake timed out", listener);
	}
	else
	{
		if (connection.silence >= m_options.GetTimeout())
			return Drop(connection, DisconnectReason::Timeout, "connection timed out", listener);

		if (connection.sinceHeartbeat >= m_options.GetHeartbeatInterval())
		{
			connection.sinceHeartbeat = 0.0f;

			PacketWriter writer = StartMessage(NetworkMessageType::Ping);
			writer.Write(m_time);
			Queue(connection, writer.GetData());
			Flush(connection);
		}
	}

	return true;
}

bool TcpTransport::UpdateClosing(Connection& connection, float deltaTime)
{
	connection.age += deltaTime;
	Flush(connection);

	if (connection.outputOffset == connection.output.size() && !connection.isSendShut)
	{
		connection.socket.ShutdownSend();
		connection.isSendShut = true;
	}

	// read and thrown away until the other side closes, so nothing resets the connection
	for (std::size_t received = 0; received < receiveBudget;)
	{
		const SocketResult result = connection.socket.Receive(m_receiveBuffer);

		if (result.status == SocketStatus::WouldBlock)
			break;

		if (result.status != SocketStatus::Ok)
			return false;

		received += result.size;
	}

	return connection.age < closingTimeout;
}

bool TcpTransport::UpdateConnecting(Connection& connection, float deltaTime, NetworkTransportListener& listener)
{
	connection.age += deltaTime;
	connection.attemptAge += deltaTime;

	if (connection.state == State::Resolving && connection.lookup->IsDone())
	{
		connection.targets = connection.lookup->GetAddresses();
		connection.lookup.reset();

		if (connection.targets.empty())
			return Drop(connection, DisconnectReason::ConnectionFailed, "host was not found", listener);

		if (!StartAttempt(connection))
			return Drop(connection, DisconnectReason::ConnectionFailed, "failed to connect", listener);
	}
	else if (connection.state == State::Connecting)
	{
		const SocketStatus status = connection.socket.CheckConnect();
		const bool isLast = connection.nextTarget == connection.targets.size();

		if (status == SocketStatus::Ok)
		{
			connection.state = State::Handshake;
			connection.handshake.emplace();

			PacketWriter writer = StartMessage(NetworkMessageType::Hello);
			writer.Write(protocolMagic);
			writer.Write(protocolVersion);
			writer.Write(m_options.GetApplicationVersion());
			writer.WriteBytes(connection.handshake->GetOneTimeKey().bytes);
			Queue(connection, writer.GetData());
			Flush(connection);
			return true;
		}

		if (status == SocketStatus::Failed || (!isLast && connection.attemptAge >= connection.attemptTimeout))
		{
			if (!StartAttempt(connection))
				return Drop(connection, DisconnectReason::ConnectionFailed, "failed to connect", listener);
		}
	}

	if (connection.age >= m_options.GetTimeout())
		return Drop(connection, DisconnectReason::Timeout, "connecting timed out", listener);

	return true;
}

bool TcpTransport::StartAttempt(Connection& connection)
{
	while (connection.nextTarget < connection.targets.size())
	{
		// the time which is left is shared between the addresses which are left
		const std::size_t left = connection.targets.size() - connection.nextTarget;
		connection.attemptTimeout = (m_options.GetTimeout() - connection.age) / static_cast<float>(left);
		connection.attemptAge = 0.0f;

		const SocketAddress& target = connection.targets[connection.nextTarget++];
		connection.socket = TcpSocket::StartConnect(target);

		if (connection.socket.IsValid())
		{
			connection.address = target.ToString();
			connection.state = State::Connecting;
			return true;
		}
	}

	return false;
}

bool TcpTransport::Receive(Connection& connection, NetworkTransportListener& listener)
{
	std::vector<std::byte> frame;

	for (std::size_t received = 0; received < receiveBudget;)
	{
		const SocketResult result = connection.socket.Receive(m_receiveBuffer);

		if (result.status == SocketStatus::WouldBlock)
			return true;

		if (result.status != SocketStatus::Ok)
			return Drop(connection, DisconnectReason::ConnectionFailed, "connection was closed", listener);

		received += result.size;
		connection.statistics.bytesReceived += result.size;
		connection.silence = 0.0f;
		connection.framer.Push(std::span(m_receiveBuffer).first(result.size));

		while (connection.framer.Next(frame))
		{
			std::vector<std::byte> message;

			if (!connection.channel)
				message = std::move(frame);
			else
			{
				bool isOpened = false;

				// an empty message is never sent
				if (frame.size() > CryptoChannel::tagSize)
				{
					message.reserve(frame.size() - CryptoChannel::tagSize);
					isOpened = connection.channel->Open(connection.receivedFrames++, MessageFramer::MakeHeader(frame.size()), frame, message);
				}

				if (!isOpened)
					return Drop(connection, DisconnectReason::ProtocolError, "received data which was changed on the way", listener);
			}

			if (!HandleMessage(connection, std::move(message), listener))
				return false;

			if (connection.state == State::Closing)
				return true;
		}

		if (connection.framer.IsBroken())
			return Drop(connection, DisconnectReason::ProtocolError, "received a message of a wrong size", listener);

		if (connection.failure)
			return Drop(connection, connection.failure->reason, connection.failure->text, listener);
	}

	return true;
}

bool TcpTransport::HandleMessage(Connection& connection, std::vector<std::byte>&& message, NetworkTransportListener& listener)
{
	PacketReader reader(message);
	const NetworkMessageType type = reader.Read<NetworkMessageType>();

	if (type < NetworkMessageType::Hello)
	{
		if (connection.state != State::Established)
			return Drop(connection, DisconnectReason::ProtocolError, "message before the handshake", listener);

		listener.OnMessage(connection.id, std::move(message));
		return true;
	}

	const std::span<const std::byte> content = std::span<const std::byte>(message).subspan(1);

	if (connection.state == State::Handshake)
	{
		if (!connection.isOutgoing && type == NetworkMessageType::Hello)
			return HandleHello(connection, content, listener);

		if (connection.isOutgoing && type == NetworkMessageType::Accept)
			return HandleAccept(connection, content, listener);

		if (connection.isOutgoing && type == NetworkMessageType::Refuse)
		{
			const DisconnectReason reason = reader.Read<DisconnectReason>();

			if (reason == DisconnectReason::ServerFull)
				return Drop(connection, reason, "server is full", listener);

			if (reason == DisconnectReason::VersionMismatch)
				return Drop(connection, reason, "versions don't match", listener);
		}
	}
	else
	{
		if (type == NetworkMessageType::Ping)
		{
			const double time = reader.Read<double>();

			if (reader.IsValid() && reader.IsAtEnd())
			{
				PacketWriter writer = StartMessage(NetworkMessageType::Pong);
				writer.Write(time);
				Send(connection.id, writer.GetData(), NetworkDelivery::Reliable);
				return true;
			}
		}
		else if (type == NetworkMessageType::Pong)
		{
			const double time = reader.Read<double>();

			if (reader.IsValid() && reader.IsAtEnd())
			{
				// the value comes from the other side, so it may be anything
				const double roundTrip = m_time - time;

				if (roundTrip >= 0.0 && roundTrip < 3600.0)
					connection.statistics.roundTripTime = static_cast<float>(roundTrip);

				return true;
			}
		}
		else if (type == NetworkMessageType::Close)
		{
			DisconnectReason reason = reader.Read<DisconnectReason>();
			const std::string text = reader.ReadString();

			if (reader.IsValid() && reader.IsAtEnd() && text.size() <= maxCloseTextSize)
			{
				if (reason != DisconnectReason::ProtocolError)
					reason = DisconnectReason::RemoteRequest;

				return Drop(connection, reason, text, listener);
			}
		}
	}

	return Drop(connection, DisconnectReason::ProtocolError, "unexpected message", listener);
}

bool TcpTransport::HandleHello(Connection& connection, std::span<const std::byte> content, NetworkTransportListener& listener)
{
	PacketReader reader(content);
	const std::uint32_t magic = reader.Read<std::uint32_t>();
	const std::uint16_t version = reader.Read<std::uint16_t>();
	const std::uint32_t applicationVersion = reader.Read<std::uint32_t>();

	// something else than this engine gets no answer
	if (magic != protocolMagic || !reader.IsValid())
		return false;

	std::optional<DisconnectReason> refusal;

	// the versions first: what follows them may look different in another one
	if (version != protocolVersion || applicationVersion != m_options.GetApplicationVersion())
		refusal = DisconnectReason::VersionMismatch;
	else if (CountEstablished() >= m_options.GetMaxConnections())
		refusal = DisconnectReason::ServerFull;

	if (refusal)
	{
		PacketWriter writer = StartMessage(NetworkMessageType::Refuse);
		writer.Write(*refusal);
		Queue(connection, writer.GetData());
		StartClosing(connection);
		return true;
	}

	NetworkPublicKey clientKey;
	const std::span<const std::byte> keyBytes = reader.ReadBytes(NetworkPublicKey::size);

	if (!reader.IsValid() || !reader.IsAtEnd())
		return false;

	std::ranges::copy(keyBytes, clientKey.bytes.begin());

	PacketWriter sealed;
	sealed.Write(m_lastMachineId + 1);

	const std::optional<ServerHandshake::Result> result = ServerHandshake::MakeAccept(*m_options.GetKeyPair(), clientKey,
		MakeTranscript(m_options.GetApplicationVersion()), sealed.GetData());

	// a key which can't be used
	if (!result)
		return false;

	connection.state = State::Established;
	connection.machineId = { ++m_lastMachineId };
	connection.framer.SetMaxMessageSize(m_options.GetMaxMessageSize() + maxMessageHeaderSize + CryptoChannel::tagSize);

	PacketWriter writer = StartMessage(NetworkMessageType::Accept);
	writer.WriteBytes(result->accept);
	Queue(connection, writer.GetData());
	connection.channel.emplace(result->channel); // the accept is the last frame in clear
	Flush(connection);

	listener.OnConnected(connection.id, serverMachineId, connection.machineId);
	return true;
}

bool TcpTransport::HandleAccept(Connection& connection, std::span<const std::byte> content, NetworkTransportListener& listener)
{
	const std::optional<NetworkPublicKey>& serverKey = m_options.GetServerKey();
	const std::optional<ClientHandshake::Result> result = connection.handshake->OpenAccept(content, serverKey,
		MakeTranscript(m_options.GetApplicationVersion()));

	if (!result)
	{
		// it doesn't tell why, but the key of the server has its place behind the one-time key
		const bool isOtherKey = serverKey && content.size() >= ServerHandshake::acceptOverhead
			&& !std::ranges::equal(content.subspan(NetworkPublicKey::size, NetworkPublicKey::size), serverKey->bytes);

		return Drop(connection, DisconnectReason::ConnectionFailed,
			isOtherKey ? "the server has another key than expected" : "the answer of the server was changed on the way", listener);
	}

	PacketReader reader(result->content);
	const MachineId localMachine{ reader.Read<std::uint32_t>() };

	if (!reader.IsValid() || !reader.IsAtEnd() || !localMachine)
		return Drop(connection, DisconnectReason::ProtocolError, "bad accept message", listener);

	connection.channel.emplace(result->channel);
	connection.handshake.reset(); // wipes the one-time key
	connection.state = State::Established;
	connection.machineId = serverMachineId;
	connection.framer.SetMaxMessageSize(m_options.GetMaxMessageSize() + maxMessageHeaderSize + CryptoChannel::tagSize);
	listener.OnConnected(connection.id, localMachine, serverMachineId);
	return true;
}

bool TcpTransport::Drop(const Connection& connection, DisconnectReason reason, const std::string& text, NetworkTransportListener& listener) const
{
	// the application never heard of unfinished incoming ones
	if (connection.state != State::Closing && (connection.isOutgoing || connection.state == State::Established))
		listener.OnDisconnected(connection.id, reason, text);

	return false;
}

void TcpTransport::Queue(Connection& connection, std::span<const std::byte> message)
{
	// sent data is dropped here, so the buffer does not grow without end
	if (connection.outputOffset > 0 && connection.outputOffset >= connection.output.size() / 2)
	{
		connection.output.erase(connection.output.begin(), connection.output.begin() + static_cast<std::ptrdiff_t>(connection.outputOffset));
		connection.outputOffset = 0;
	}

	if (!connection.channel)
	{
		MessageFramer::Append(connection.output, message);
		return;
	}

	const auto header = MessageFramer::MakeHeader(message.size() + CryptoChannel::tagSize);
	connection.output.insert(connection.output.end(), header.begin(), header.end());
	connection.channel->Seal(connection.sentFrames++, header, message, connection.output);
}

void TcpTransport::QueueClose(Connection& connection, DisconnectReason reason, const std::string& text)
{
	PacketWriter writer = StartMessage(NetworkMessageType::Close);
	writer.Write(reason);
	writer.WriteString(std::string_view(text).substr(0, maxCloseTextSize));
	Queue(connection, writer.GetData());
}

void TcpTransport::Flush(Connection& connection)
{
	while (connection.outputOffset < connection.output.size())
	{
		const SocketResult result = connection.socket.Send(std::span(connection.output).subspan(connection.outputOffset));

		// broken connections are noticed by receiving, which first reads what the other side still sent
		if (result.status != SocketStatus::Ok || result.size == 0)
			return;

		connection.outputOffset += result.size;
		connection.statistics.bytesSent += result.size;
	}

	connection.output.clear();
	connection.outputOffset = 0;
}

void TcpTransport::StartClosing(Connection& connection)
{
	connection.state = State::Closing;
	connection.age = 0.0f;
	Flush(connection);
}

TcpTransport::Connection* TcpTransport::Find(ConnectionId connection)
{
	const auto iterator = m_connections.find(connection);
	return iterator != m_connections.end() ? iterator->second.get() : nullptr;
}

const TcpTransport::Connection* TcpTransport::Find(ConnectionId connection) const
{
	const auto iterator = m_connections.find(connection);
	return iterator != m_connections.end() ? iterator->second.get() : nullptr;
}

std::size_t TcpTransport::CountEstablished() const
{
	std::size_t count = 0;

	for (const auto& [id, connection] : m_connections)
		if (connection->state == State::Established)
			count++;

	return count;
}
