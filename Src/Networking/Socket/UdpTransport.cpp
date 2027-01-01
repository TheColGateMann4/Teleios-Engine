#include "UdpTransport.h"
#include "Networking/PacketReader.h"
#include "Macros/ErrorMacros.h"

#include <bit>
#include <cstring>

namespace
{
	constexpr float handshakeResendTime = 0.25f;
	constexpr float challengeLifetime = 3.0f; // then the client asks for a new one
	constexpr std::uint64_t cookieLifetime = 5'000'000; // in microseconds
	constexpr float closingTimeout = 2.0f;
	constexpr int noticeCount = 3; // it is not acknowledged
	constexpr std::size_t receiveBudget = 2048; // datagrams in one update
	constexpr std::size_t maxOldHandshakes = 4096;
	constexpr std::size_t maxConnectionsOfAddress = 4;
	constexpr float probeResendTime = 0.25f;
	constexpr float minProbeTime = 1.0f; // enough for the way there and back, also with short heartbeats
	constexpr float maxProbeStep = 0.1f; // of one update, so a hitch here ends no living connection
	constexpr float maxChallengeRate = 20.0f; // per second
	constexpr float denialWait = 1.0f; // for an accept, after a deny
	constexpr float punchResendTime = 0.1f;
	constexpr float betterPathWait = 0.2f; // for a private address after a public one answered
	constexpr std::size_t maxCandidates = 16;

	bool IsLocalPath(const SocketAddress& address)
	{
		const AddressScope scope = address.GetScope();
		return scope == AddressScope::Private || scope == AddressScope::Loopback;
	}

	// SipHash-2-4
	std::uint64_t Hash(const std::array<std::uint64_t, 2>& key, std::span<const std::byte> data)
	{
		std::uint64_t v0 = key[0] ^ 0x736F6D6570736575;
		std::uint64_t v1 = key[1] ^ 0x646F72616E646F6D;
		std::uint64_t v2 = key[0] ^ 0x6C7967656E657261;
		std::uint64_t v3 = key[1] ^ 0x7465646279746573;

		const auto round = [&]()
			{
				v0 += v1; v1 = std::rotl(v1, 13); v1 ^= v0; v0 = std::rotl(v0, 32);
				v2 += v3; v3 = std::rotl(v3, 16); v3 ^= v2;
				v0 += v3; v3 = std::rotl(v3, 21); v3 ^= v0;
				v2 += v1; v1 = std::rotl(v1, 17); v1 ^= v2; v2 = std::rotl(v2, 32);
			};

		const auto compress = [&](std::uint64_t word)
			{
				v3 ^= word;
				round();
				round();
				v0 ^= word;
			};

		const std::size_t whole = data.size() / 8 * 8;

		for (std::size_t i = 0; i < whole; i += 8)
		{
			std::uint64_t word = 0;
			std::memcpy(&word, data.data() + i, 8);
			compress(word);
		}

		std::uint64_t last = static_cast<std::uint64_t>(data.size()) << 56;
		std::memcpy(&last, data.data() + whole, data.size() - whole);
		compress(last);

		v2 ^= 0xFF;

		for (int i = 0; i < 4; i++)
			round();

		return v0 ^ v1 ^ v2 ^ v3;
	}

	std::uint64_t RandomNumber()
	{
		std::uint64_t number = 0;
		FillRandom(std::as_writable_bytes(std::span(&number, 1)));
		return number;
	}

	NetworkPublicKey ReadKey(PacketReader& reader)
	{
		NetworkPublicKey key;
		const std::span<const std::byte> bytes = reader.ReadBytes(NetworkPublicKey::size);

		if (bytes.size() == key.bytes.size())
			std::copy(bytes.begin(), bytes.end(), key.bytes.begin());

		return key;
	}
}

UdpProtocol::PunchKeys UdpProtocol::PunchKeys::Derive(const CryptoKey& secret)
{
	PunchKeys keys;
	keys.punchKey = secret.Derive("punch");
	keys.pairId = secret.DeriveNumber("pair id");
	keys.connectionId = secret.DeriveNumber("connection id");
	keys.lowerKey = secret.Derive("lower sends");
	keys.higherKey = secret.Derive("higher sends");

	return keys;
}

std::vector<std::byte> UdpProtocol::MakeTranscript(std::uint32_t applicationVersion, std::uint64_t nonce, std::uint64_t stamp, std::uint64_t cookie)
{
	PacketWriter writer;
	writer.WriteString("teleios udp");
	writer.Write(version);
	writer.Write(applicationVersion);
	writer.Write(nonce);
	writer.Write(stamp);
	writer.Write(cookie);

	return writer.TakeData();
}

std::vector<std::byte> UdpProtocol::MakePunch(Kind kind, const PunchKeys& keys, MachineId sender)
{
	PacketWriter authenticated;
	authenticated.Write(kind);
	authenticated.Write(keys.pairId);
	authenticated.Write(sender.value);

	PacketWriter writer = Start(kind);
	writer.Write(keys.pairId);
	writer.Write(sender.value);
	writer.Write(keys.punchKey.Authenticate(authenticated.GetData()));

	return { writer.GetData().begin(), writer.GetData().end() };
}

UdpTransport::UdpTransport(const NetworkOptions& options)
	:
	m_options(options),
	m_random(options.GetSimulation().seed)
{

}

UdpTransport::~UdpTransport()
{
	// nothing waits anymore, so everything goes out at once
	m_isDestroying = true;
	SendDelayed(true);

	for (auto& [id, connection] : m_connections)
	{
		if (!connection->protocol || connection->failure)
			continue;

		Flush(*connection);

		if (connection->state == State::Closing)
			SendNotice(*connection, connection->notice.reason, connection->notice.text);
		else
			SendNotice(*connection, DisconnectReason::LocalRequest, {});
	}
}

void UdpTransport::Listen(std::uint16_t port)
{
	// one made here would be unknown to the application, which has to give it to the clients
	THROW_OBJECT_STATE_ERROR_IF("Listening needs a key pair", !m_options.GetKeyPair());

	Open(port);

	FillRandom(std::as_writable_bytes(std::span(m_cookieSecret)));
	m_isListening = true;
}

void UdpTransport::StopListening()
{
	m_isListening = false;
}

void UdpTransport::Open(std::uint16_t port)
{
	if (!m_socket.IsValid())
		m_socket = UdpSocket::Open(port);

	THROW_INTERNAL_ERROR_IF("Failed to listen on the port, it may be taken",
		!m_socket.IsValid() || (port != 0 && m_socket.GetLocalPort() != port));
}

std::uint16_t UdpTransport::GetPort() const
{
	return m_socket.GetLocalPort();
}

ConnectionId UdpTransport::Connect(const std::string& host, std::uint16_t port)
{
	THROW_INTERNAL_ERROR_IF("Host to connect to is empty", host.empty());
	THROW_INTERNAL_ERROR_IF("Port to connect to is 0", port == 0);
	THROW_OBJECT_STATE_ERROR_IF("Connecting needs the key of the server, or unknown servers have to be allowed",
		!m_options.GetServerKey() && !m_options.AreUnknownServersAllowed());

	if (!m_socket.IsValid())
		m_socket = UdpSocket::Open(0);

	THROW_INTERNAL_ERROR_IF("Failed to open a UDP socket", !m_socket.IsValid());

	Connection& connection = AddConnection();
	connection.isOutgoing = true;
	connection.lookup.emplace(host, port);

	return connection.id;
}

void UdpTransport::Update(float deltaTime, NetworkTransportListener& listener)
{
	m_time += deltaTime;

	for (auto& [id, connection] : m_connections)
		if (connection->protocol)
			connection->protocol->Advance(deltaTime);

	std::erase_if(m_oldHandshakes, [this](const OldHandshake& old) { return IsExpired(old.stamp); });

	SendDelayed(false);

	if (m_socket.IsValid())
		ReceiveDatagrams(listener);

	for (auto iterator = m_connections.begin(); iterator != m_connections.end();)
	{
		const ConnectionId id = iterator->first;
		const bool isKept = UpdateConnection(*iterator->second, deltaTime, listener);
		++iterator;

		if (!isKept)
			Remove(id);
	}
}

void UdpTransport::Send(ConnectionId connection, std::span<const std::byte> message, NetworkDelivery delivery)
{
	Connection* pConnection = Find(connection);

	if (pConnection == nullptr || pConnection->state != State::Established || pConnection->failure)
		return;

	// goes out with the next update, together with everything else
	if (!pConnection->protocol->Queue(message, delivery))
		pConnection->failure = Failure{ DisconnectReason::QueueFull, "too much data is waiting to be sent" };
}

void UdpTransport::Flush()
{
	for (auto& [id, connection] : m_connections)
		if (connection->protocol && !connection->failure)
			Flush(*connection);
}

ConnectionId UdpTransport::StartPunching(const CryptoKey& secret, std::vector<SocketAddress> candidates, MachineId localMachine, MachineId remoteMachine)
{
	THROW_OBJECT_STATE_ERROR_IF("UDP socket has to be open to connect to a peer", !m_socket.IsValid());

	Connection& connection = AddConnection();
	connection.isOutgoing = true;
	connection.state = State::Punching;
	connection.localMachine = localMachine;
	connection.remoteMachine = remoteMachine;

	Punching& punching = connection.punching.emplace();
	punching.keys = UdpProtocol::PunchKeys::Derive(secret);
	punching.candidates = std::move(candidates);
	punching.isDecider = localMachine < remoteMachine;

	if (punching.candidates.size() > maxCandidates)
		punching.candidates.resize(maxCandidates);

	SendPunches(connection);

	return connection.id;
}

SocketAddress UdpTransport::GetSocketAddress(ConnectionId connection) const
{
	const Connection* pConnection = Find(connection);
	return pConnection != nullptr ? pConnection->address : SocketAddress{};
}

void UdpTransport::Disconnect(ConnectionId connection, DisconnectReason reason, const std::string& text)
{
	Connection* pConnection = Find(connection);

	if (pConnection == nullptr || pConnection->state == State::Closing)
		return;

	if (pConnection->state != State::Established || pConnection->failure)
	{
		if (pConnection->failure)
			SendNotice(*pConnection, pConnection->failure->reason, pConnection->failure->text);

		Remove(connection);
		return;
	}

	pConnection->state = State::Closing;
	pConnection->age = 0.0f;
	pConnection->notice = { reason, text };

	if (!UpdateClosing(*pConnection, 0.0f))
		Remove(connection);
}

NetworkStatistics UdpTransport::GetStatistics(ConnectionId connection) const
{
	const Connection* pConnection = Find(connection);
	return pConnection != nullptr && pConnection->protocol ? pConnection->protocol->GetStatistics() : NetworkStatistics{};
}

std::string UdpTransport::GetAddress(ConnectionId connection) const
{
	const Connection* pConnection = Find(connection);
	return pConnection != nullptr ? pConnection->address.ToString() : std::string{};
}

bool UdpTransport::IsMakingRoom(ConnectionId connection) const
{
	const Connection* pConnection = Find(connection);

	if (pConnection == nullptr)
		return false;

	const SocketAddress::Key key = pConnection->address.GetKey();

	return std::any_of(m_connections.begin(), m_connections.end(), [&](const auto& entry)
		{
			const Connection& other = *entry.second;

			return entry.first != connection && !other.isOutgoing && other.state == State::Established
				&& other.probeAge.has_value() && other.address.GetKey() == key;
		});
}

std::size_t UdpTransport::GetMaxUnreliableSize() const
{
	return UdpProtocol::maxUnreliableSize;
}

void UdpTransport::ReceiveDatagrams(NetworkTransportListener& listener)
{
	std::array<std::byte, 2048> buffer;
	SocketAddress address;

	// limited, so a flood of datagrams can't hold the update
	for (std::size_t i = 0; i < receiveBudget; i++)
	{
		const SocketResult result = m_socket.Receive(buffer, address);

		if (result.status == SocketStatus::WouldBlock)
			return;

		if (result.status == SocketStatus::Ok && result.size <= UdpProtocol::maxDatagramSize)
			HandleDatagram(address, std::span(buffer).first(result.size), listener);
	}
}

void UdpTransport::HandleDatagram(const SocketAddress& address, std::span<const std::byte> datagram, NetworkTransportListener& listener)
{
	PacketReader reader(datagram);
	const std::uint32_t magic = reader.Read<std::uint32_t>();
	const UdpProtocol::Kind kind = reader.Read<UdpProtocol::Kind>();

	if (!reader.IsValid() || magic != UdpProtocol::magic)
		return;

	switch (kind)
	{
		case UdpProtocol::Kind::ConnectRequest:
			// padded, so the answer is never larger than what caused it
			if (m_isListening && datagram.size() == UdpProtocol::maxDatagramSize)
				HandleConnectRequest(address, reader);
			break;

		case UdpProtocol::Kind::Response:
			if (m_isListening)
				HandleResponse(address, reader, listener);
			break;

		case UdpProtocol::Kind::Challenge:
		case UdpProtocol::Kind::Accept:
		case UdpProtocol::Kind::Deny:
			HandleHandshakeAnswer(kind, address, reader, listener);
			break;

		case UdpProtocol::Kind::Payload:
		case UdpProtocol::Kind::Close:
		{
			const std::uint64_t connectionId = reader.Read<std::uint64_t>();

			if (!reader.IsValid())
				break;

			if (kind == UdpProtocol::Kind::Payload)
				HandlePayload(address, datagram, connectionId, listener);
			else
				HandleClose(address, datagram, connectionId, listener);
			break;
		}

		case UdpProtocol::Kind::Punch:
		case UdpProtocol::Kind::PunchAck:
		case UdpProtocol::Kind::Select:
			HandlePunch(kind, address, reader, listener);
			break;

		default:
			break;
	}
}

void UdpTransport::HandleConnectRequest(const SocketAddress& address, PacketReader& reader)
{
	const std::uint16_t version = reader.Read<std::uint16_t>();
	const std::uint32_t applicationVersion = reader.Read<std::uint32_t>();
	const std::uint64_t nonce = reader.Read<std::uint64_t>();
	const NetworkPublicKey clientKey = ReadKey(reader);

	if (!reader.IsValid())
		return;

	if (version != UdpProtocol::version || applicationVersion != m_options.GetApplicationVersion())
	{
		SendDeny(address, nonce, DisconnectReason::VersionMismatch);
		return;
	}

	// nothing is kept, the cookie says it all when it comes back
	m_lastStamp = (std::max)(m_lastStamp + 1, static_cast<std::uint64_t>(m_time * 1e6));

	PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Challenge);
	writer.Write(nonce);
	writer.Write(m_lastStamp);
	writer.Write(MakeCookie(address, { nonce, m_lastStamp, 0 }, clientKey));
	Transmit(address, writer.GetData());
}

void UdpTransport::HandleResponse(const SocketAddress& address, PacketReader& reader, NetworkTransportListener& listener)
{
	const std::uint16_t version = reader.Read<std::uint16_t>();
	const std::uint32_t applicationVersion = reader.Read<std::uint32_t>();
	Handshake handshake;
	handshake.nonce = reader.Read<std::uint64_t>();
	handshake.stamp = reader.Read<std::uint64_t>();
	handshake.cookie = reader.Read<std::uint64_t>();
	const NetworkPublicKey clientKey = ReadKey(reader);

	// before any work on the keys, which is expensive
	if (!reader.IsValid() || !reader.IsAtEnd() || handshake.cookie != MakeCookie(address, handshake, clientKey))
		return;

	if (IsExpired(handshake.stamp))
		return;

	if (version != UdpProtocol::version || applicationVersion != m_options.GetApplicationVersion())
	{
		SendDeny(address, handshake.nonce, DisconnectReason::VersionMismatch);
		return;
	}

	const SocketAddress::Key key = address.GetKey();
	std::size_t countOfAddress = 0;

	// others can use the address of a client, so a new handshake never ends a connection at once
	for (auto& [id, connection] : m_connections)
	{
		if (connection->isOutgoing || connection->address.GetKey() != key)
			continue;

		if (connection->handshake.nonce == handshake.nonce && connection->clientKey == clientKey)
		{
			connection->handshake.stamp = (std::max)(connection->handshake.stamp, handshake.stamp);

			// the accept was lost. It is the one of the first response, whose stamp and cookie it names
			if (connection->state == State::Established)
				SendAccept(*connection);

			return;
		}

		countOfAddress++;
	}

	for (const OldHandshake& old : m_oldHandshakes)
		if (old.nonce == handshake.nonce && old.address == key && old.clientKey == clientKey)
			return;

	if (countOfAddress >= maxConnectionsOfAddress)
		return;

	if (CountEstablished() >= m_options.GetMaxConnections())
	{
		// a dead one of this address makes room, then a repeat of the response gets in
		if (countOfAddress > 0)
			StartProbes(key);
		else
			SendDeny(address, handshake.nonce, DisconnectReason::ServerFull);

		return;
	}

	const std::uint64_t connectionId = RandomNumber();
	const MachineId machine{ m_lastMachineId + 1 };

	PacketWriter content;
	content.Write(connectionId);
	content.Write(machine.value);

	const std::optional<ServerHandshake::Result> exchange = ServerHandshake::MakeAccept(*m_options.GetKeyPair(), clientKey,
		UdpProtocol::MakeTranscript(applicationVersion, handshake.nonce, handshake.stamp, handshake.cookie), content.GetData());

	if (!exchange)
		return;

	// the client may have started again, then the older ones are dead
	StartProbes(key);

	m_lastMachineId = machine.value;

	Connection& connection = AddConnection();
	connection.handshake = handshake;
	connection.clientKey = clientKey;

	PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Accept);
	writer.Write(handshake.nonce);
	writer.Write(handshake.stamp);
	writer.Write(handshake.cookie);
	writer.WriteBytes(exchange->accept);
	connection.accept = writer.TakeData();

	Establish(connection, address, MakeProtocol(connectionId, exchange->channel), serverMachineId, machine, listener);
	SendAccept(connection);
}

void UdpTransport::HandleHandshakeAnswer(UdpProtocol::Kind kind, const SocketAddress& address, PacketReader& reader, NetworkTransportListener& listener)
{
	const std::uint64_t nonce = reader.Read<std::uint64_t>();
	const SocketAddress::Key key = address.GetKey();

	const auto iterator = std::find_if(m_connections.begin(), m_connections.end(), [&](const auto& entry)
		{
			const Connection& connection = *entry.second;

			return connection.isOutgoing && (connection.state == State::Requesting || connection.state == State::Responding)
				&& connection.handshake.nonce == nonce && connection.address.GetKey() == key;
		});

	if (!reader.IsValid() || iterator == m_connections.end())
		return;

	Connection& connection = *iterator->second;

	if (kind == UdpProtocol::Kind::Challenge)
	{
		const std::uint64_t stamp = reader.Read<std::uint64_t>();
		const std::uint64_t cookie = reader.Read<std::uint64_t>();

		if (!reader.IsValid() || !reader.IsAtEnd())
			return;

		// anyone could have sent one, so every different one is answered and the genuine one is among them
		const bool isRepeated = connection.state == State::Responding
			&& connection.handshake.stamp == stamp && connection.handshake.cookie == cookie;

		if (isRepeated || connection.challengeBudget < 1.0f)
			return;

		connection.challengeBudget -= 1.0f;

		// the age stays that of the first one, so forged ones can't put off asking again
		if (connection.state == State::Requesting)
			connection.attemptAge = 0.0f;

		connection.handshake.stamp = stamp;
		connection.handshake.cookie = cookie;
		connection.state = State::Responding;
		SendHandshake(connection);
	}
	else if (kind == UdpProtocol::Kind::Accept)
	{
		const std::uint64_t stamp = reader.Read<std::uint64_t>();
		const std::uint64_t cookie = reader.Read<std::uint64_t>();
		const std::span<const std::byte> accept = reader.ReadBytes(reader.GetRemaining());

		if (!reader.IsValid() || !connection.keyExchange)
			return;

		// of the response which the server answered, which may be an earlier one than the last
		const std::vector<std::byte> transcript = UdpProtocol::MakeTranscript(m_options.GetApplicationVersion(), nonce, stamp, cookie);
		const std::optional<ClientHandshake::Result> result = connection.keyExchange->OpenAccept(accept, m_options.GetServerKey(), transcript);

		// one which can't be opened may be forged, so the right one is still waited for
		if (!result)
		{
			if (m_options.GetServerKey() && !connection.hasSeenOtherKey)
				connection.hasSeenOtherKey = connection.keyExchange->OpenAccept(accept, std::nullopt, transcript).has_value();

			return;
		}

		PacketReader content(result->content);
		const std::uint64_t connectionId = content.Read<std::uint64_t>();
		const MachineId localMachine{ content.Read<std::uint32_t>() };

		if (!content.IsValid() || !content.IsAtEnd() || !localMachine)
			return;

		connection.keyExchange.reset();
		connection.denial.reset();
		Establish(connection, address, MakeProtocol(connectionId, result->channel), localMachine, serverMachineId, listener);
	}
	else
	{
		const DisconnectReason reason = reader.Read<DisconnectReason>();

		if (!reader.IsValid() || !reader.IsAtEnd() || (reason != DisconnectReason::ServerFull && reason != DisconnectReason::VersionMismatch))
			return;

		// anyone could have sent this, so it ends the attempt only if no accept comes
		if (!connection.denial)
		{
			connection.denial = Failure{ reason, reason == DisconnectReason::ServerFull ? "server is full" : "versions don't match" };
			connection.denialAge = 0.0f;
		}
	}
}

void UdpTransport::HandlePayload(const SocketAddress& address, std::span<const std::byte> datagram, std::uint64_t connectionId, NetworkTransportListener& listener)
{
	const SocketAddress::Key key = address.GetKey();

	// the chooser can be heard before its choice arrives. The id is public, so only what it
	// sent with the keys of the pair gets the path
	for (auto& [id, connection] : m_connections)
	{
		if (connection->state != State::Punching || connection->failure || connection->punching->isDecider
			|| connection->punching->keys.connectionId != connectionId)
			continue;

		std::unique_ptr<UdpConnection> protocol = MakePunchedProtocol(*connection->punching);
		UdpConnection::Messages messages;

		if (!protocol->Receive(datagram, messages))
			continue;

		EstablishPunched(*connection, address, listener, std::move(protocol));
		HandleReceived(*connection, messages, listener);
		return;
	}

	for (auto& [id, connection] : m_connections)
	{
		// a punched one is found by the id alone, as its address may have to be corrected
		if (!connection->protocol || connection->protocol->GetConnectionId() != connectionId
			|| (!connection->punching && connection->address.GetKey() != key))
			continue;

		if (connection->failure)
			return;

		UdpConnection::Messages messages;
		const std::uint64_t latest = connection->protocol->GetLatestCounter();

		// closing ones only look at the acks
		if (!connection->protocol->Receive(datagram, messages))
			return;

		// a datagram copied from elsewhere can have given the wrong address. The next new one corrects it
		if (connection->punching && connection->protocol->GetLatestCounter() != latest)
			connection->address = address;

		HandleReceived(*connection, messages, listener);
		return;
	}
}

void UdpTransport::HandleReceived(Connection& connection, UdpConnection::Messages& messages, NetworkTransportListener& listener)
{
	// the client has the accept, so it is not needed anymore
	connection.accept = {};
	connection.probeAge.reset();

	if (connection.punching)
		connection.punching->isSelecting = false;

	if (connection.state != State::Established)
		return;

	for (std::vector<std::byte>& message : messages)
	{
		if (message.empty() || static_cast<NetworkMessageType>(message[0]) >= NetworkMessageType::Hello)
		{
			connection.failure = Failure{ DisconnectReason::ProtocolError, "unexpected message" };
			return;
		}

		listener.OnMessage(connection.id, std::move(message));
	}

	if (connection.protocol->IsBroken())
		connection.failure = Failure{ DisconnectReason::ProtocolError, "received a message of a wrong size" };
}

void UdpTransport::HandleClose(const SocketAddress& address, std::span<const std::byte> datagram, std::uint64_t connectionId, NetworkTransportListener& listener)
{
	const SocketAddress::Key key = address.GetKey();

	for (auto& [id, connection] : m_connections)
	{
		if (!connection->protocol || connection->protocol->GetConnectionId() != connectionId
			|| (!connection->punching && connection->address.GetKey() != key))
			continue;

		const std::optional<UdpConnection::CloseNotice> notice = connection->protocol->ReadClose(datagram);

		if (!notice)
			return;

		const DisconnectReason reason = notice->reason == DisconnectReason::ProtocolError ? notice->reason : DisconnectReason::RemoteRequest;

		Drop(*connection, reason, notice->text, listener);
		Remove(connection->id);
		return;
	}
}

void UdpTransport::HandlePunch(UdpProtocol::Kind kind, const SocketAddress& address, PacketReader& reader, NetworkTransportListener& listener)
{
	const std::uint64_t pairId = reader.Read<std::uint64_t>();
	const MachineId sender{ reader.Read<std::uint32_t>() };
	const std::uint64_t hash = reader.Read<std::uint64_t>();

	if (!reader.IsValid() || !reader.IsAtEnd())
		return;

	for (auto& [id, entry] : m_connections)
	{
		Connection& connection = *entry;

		if (!connection.punching || connection.punching->keys.pairId != pairId || connection.remoteMachine != sender)
			continue;

		Punching& punching = *connection.punching;
		const std::vector<std::byte> expected = UdpProtocol::MakePunch(kind, punching.keys, sender);

		if (std::memcmp(expected.data() + expected.size() - sizeof(hash), &hash, sizeof(hash)) != 0)
			return;

		if (connection.failure || connection.state == State::Closing)
			return;

		// symmetric NATs show another port to everyone, so this may be a new one
		if (connection.state == State::Punching && punching.candidates.size() < maxCandidates
			&& std::find(punching.candidates.begin(), punching.candidates.end(), address) == punching.candidates.end())
			punching.candidates.push_back(address);

		if (kind == UdpProtocol::Kind::Punch)
		{
			SendPunch(connection, UdpProtocol::Kind::PunchAck, address);
		}
		else if (kind == UdpProtocol::Kind::PunchAck && punching.isDecider)
		{
			if (punching.acknowledged.size() < maxCandidates
				&& std::find(punching.acknowledged.begin(), punching.acknowledged.end(), address) == punching.acknowledged.end())
				punching.acknowledged.push_back(address);

			if (connection.state != State::Punching)
			{
				// the chosen address may be that of a copy, so the others hear of the choice too
				if (punching.isSelecting)
					SendPunch(connection, UdpProtocol::Kind::Select, address);

				return;
			}

			const bool hasLocalPath = std::any_of(punching.candidates.begin(), punching.candidates.end(), IsLocalPath);

			if (IsLocalPath(address) || !hasLocalPath)
			{
				EstablishPunched(connection, address, listener);
			}
			else if (!punching.choice)
			{
				punching.choice = address;
				punching.choiceAge = 0.0f;
			}
		}
		else if (kind == UdpProtocol::Kind::Select && !punching.isDecider)
		{
			if (connection.state == State::Punching)
			{
				EstablishPunched(connection, address, listener);
			}
			else if (connection.address == address)
			{
				// the chooser has not heard anything yet
				connection.protocol->Ping();
				Flush(connection);
			}
		}

		return;
	}
}

bool UdpTransport::UpdatePunching(Connection& connection, float deltaTime, NetworkTransportListener& listener)
{
	Punching& punching = *connection.punching;
	connection.age += deltaTime;
	punching.sinceSend += deltaTime;

	if (punching.choice)
	{
		punching.choiceAge += deltaTime;

		if (punching.choiceAge >= betterPathWait || connection.age >= m_options.GetTimeout())
		{
			EstablishPunched(connection, *punching.choice, listener);
			return true;
		}
	}

	if (connection.age >= m_options.GetTimeout())
		return Drop(connection, DisconnectReason::Unreachable, "no path to the peer was found", listener);

	if (punching.sinceSend >= punchResendTime)
		SendPunches(connection);

	return true;
}

void UdpTransport::EstablishPunched(Connection& connection, const SocketAddress& address, NetworkTransportListener& listener,
	std::unique_ptr<UdpConnection> protocol)
{
	Punching& punching = *connection.punching;
	const SocketAddress chosen = address; // may point into what is cleared here
	punching.choice.reset();
	punching.sinceSend = 0.0f;

	if (!protocol)
		protocol = MakePunchedProtocol(punching);

	Establish(connection, chosen, std::move(protocol), connection.localMachine, connection.remoteMachine, listener);

	if (punching.isDecider)
	{
		punching.isSelecting = true;
		SendSelects(connection);
	}

	// heard at once, so the other side knows the path works
	connection.protocol->Ping();
	Flush(connection);
}

void UdpTransport::SendPunches(Connection& connection)
{
	for (const SocketAddress& candidate : connection.punching->candidates)
		SendPunch(connection, UdpProtocol::Kind::Punch, candidate);

	connection.punching->sinceSend = 0.0f;
}

void UdpTransport::SendSelects(const Connection& connection)
{
	for (const SocketAddress& address : connection.punching->acknowledged)
		SendPunch(connection, UdpProtocol::Kind::Select, address);
}

void UdpTransport::SendPunch(const Connection& connection, UdpProtocol::Kind kind, const SocketAddress& address)
{
	if (!m_options.GetSimulation().loseHolePunching)
		Transmit(address, UdpProtocol::MakePunch(kind, connection.punching->keys, connection.localMachine));
}

bool UdpTransport::UpdateConnection(Connection& connection, float deltaTime, NetworkTransportListener& listener)
{
	if (connection.failure)
	{
		SendNotice(connection, connection.failure->reason, connection.failure->text);
		return Drop(connection, connection.failure->reason, connection.failure->text, listener);
	}

	if (connection.state == State::Closing)
		return UpdateClosing(connection, deltaTime);

	if (connection.state == State::Punching)
		return UpdatePunching(connection, deltaTime, listener);

	if (connection.state != State::Established)
		return UpdateConnecting(connection, deltaTime, listener);

	if (connection.protocol->GetSilence() >= m_options.GetTimeout())
		return Drop(connection, DisconnectReason::Timeout, "connection timed out", listener);

	if (connection.punching && connection.punching->isSelecting)
	{
		connection.punching->sinceSend += deltaTime;

		if (connection.punching->sinceSend >= punchResendTime)
		{
			SendSelects(connection);
			connection.punching->sinceSend = 0.0f;
		}
	}

	if (connection.probeAge)
	{
		*connection.probeAge += (std::min)(deltaTime, maxProbeStep);
		connection.sinceProbe += deltaTime;

		const float probeTime = (std::max)(2.0f * m_options.GetHeartbeatInterval(), minProbeTime);

		if (*connection.probeAge >= (std::min)(probeTime, 0.5f * m_options.GetTimeout()))
			return Drop(connection, DisconnectReason::ConnectionFailed, "replaced by a new connection from the same address", listener);

		if (connection.sinceProbe >= probeResendTime)
		{
			connection.protocol->Ping();
			connection.sinceProbe = 0.0f;
		}
	}

	Flush(connection);
	return true;
}

bool UdpTransport::UpdateConnecting(Connection& connection, float deltaTime, NetworkTransportListener& listener)
{
	connection.age += deltaTime;
	connection.attemptAge += deltaTime;
	connection.sinceHandshake += deltaTime;
	connection.challengeBudget = (std::min)(connection.challengeBudget + deltaTime * maxChallengeRate, maxChallengeRate);

	if (connection.state == State::Resolving)
	{
		if (connection.lookup->IsDone())
		{
			connection.targets = connection.lookup->GetAddresses();
			connection.lookup.reset();

			if (connection.targets.empty())
				return Drop(connection, DisconnectReason::ConnectionFailed, "host was not found", listener);

			if (!StartAttempt(connection))
				return Drop(connection, DisconnectReason::ConnectionFailed, "failed to connect", listener);
		}
	}
	else
	{
		const bool isLast = connection.nextTarget == connection.targets.size();

		// an address which answered is kept
		if (connection.state == State::Requesting && !isLast && !connection.denial && connection.attemptAge >= connection.attemptTimeout)
		{
			StartAttempt(connection);
		}
		else if (connection.state == State::Responding && connection.attemptAge >= challengeLifetime)
		{
			connection.state = State::Requesting;
			connection.attemptAge = 0.0f;
			SendHandshake(connection);
		}
		else if (connection.sinceHandshake >= handshakeResendTime)
		{
			SendHandshake(connection);
		}
	}

	if (connection.denial)
	{
		connection.denialAge += deltaTime;

		if (connection.denialAge >= denialWait || connection.age >= m_options.GetTimeout())
			return Drop(connection, connection.denial->reason, connection.denial->text, listener);
	}

	if (connection.age >= m_options.GetTimeout())
	{
		return Drop(connection, DisconnectReason::Timeout,
			connection.hasSeenOtherKey ? "the server has another key than expected" : "connecting timed out", listener);
	}

	return true;
}

bool UdpTransport::UpdateClosing(Connection& connection, float deltaTime)
{
	connection.age += deltaTime;
	Flush(connection);

	if (connection.protocol->HasUnsentData() && connection.age < closingTimeout)
		return true;

	SendNotice(connection, connection.notice.reason, connection.notice.text);
	return false;
}

bool UdpTransport::Drop(Connection& connection, DisconnectReason reason, const std::string& text, NetworkTransportListener& listener)
{
	// the application already knows about closing ones
	if (connection.state != State::Closing && (connection.isOutgoing || connection.state == State::Established))
		listener.OnDisconnected(connection.id, reason, text);

	return false;
}

UdpTransport::Connection& UdpTransport::AddConnection()
{
	auto connection = std::make_unique<Connection>();
	connection->id = { ++m_lastConnectionId };

	Connection& result = *connection;
	m_connections.emplace(result.id, std::move(connection));

	return result;
}

std::unique_ptr<UdpConnection> UdpTransport::MakeProtocol(std::uint64_t connectionId, const CryptoChannel& channel) const
{
	UdpConnection::Settings settings;
	settings.connectionId = connectionId;
	settings.maxMessageSize = m_options.GetMaxMessageSize();
	settings.maxQueuedBytes = m_options.GetMaxQueuedBytes();
	settings.heartbeatInterval = m_options.GetHeartbeatInterval();

	return std::make_unique<UdpConnection>(settings, channel);
}

std::unique_ptr<UdpConnection> UdpTransport::MakePunchedProtocol(const Punching& punching) const
{
	// the decider is the one with the lower machine id
	const UdpProtocol::PunchKeys& keys = punching.keys;
	const CryptoChannel channel(punching.isDecider ? keys.lowerKey : keys.higherKey, punching.isDecider ? keys.higherKey : keys.lowerKey);

	return MakeProtocol(keys.connectionId, channel);
}

void UdpTransport::Establish(Connection& connection, const SocketAddress& address, std::unique_ptr<UdpConnection> protocol,
	MachineId localMachine, MachineId remoteMachine, NetworkTransportListener& listener)
{
	connection.address = address;
	connection.protocol = std::move(protocol);
	connection.localMachine = localMachine;
	connection.remoteMachine = remoteMachine;
	connection.state = State::Established;

	listener.OnConnected(connection.id, localMachine, remoteMachine);
}

void UdpTransport::Remove(ConnectionId connection)
{
	const Connection* pConnection = Find(connection);

	if (pConnection == nullptr)
		return;

	// only as long as its cookie is good, then a late response is refused anyway
	if (!pConnection->isOutgoing && !IsExpired(pConnection->handshake.stamp))
	{
		if (m_oldHandshakes.size() >= maxOldHandshakes)
			m_oldHandshakes.erase(m_oldHandshakes.begin());

		m_oldHandshakes.push_back({ pConnection->address.GetKey(), pConnection->handshake.nonce, pConnection->clientKey, pConnection->handshake.stamp });
	}

	m_connections.erase(connection);
}

void UdpTransport::StartProbes(const SocketAddress::Key& address)
{
	for (auto& [id, connection] : m_connections)
	{
		if (connection->isOutgoing || connection->state != State::Established || connection->probeAge
			|| connection->address.GetKey() != address)
			continue;

		connection->probeAge = 0.0f;
		connection->sinceProbe = 0.0f;
		connection->protocol->Ping();
	}
}

bool UdpTransport::IsExpired(std::uint64_t stamp) const
{
	const std::uint64_t now = static_cast<std::uint64_t>(m_time * 1e6);
	return now > stamp && now - stamp > cookieLifetime;
}

bool UdpTransport::StartAttempt(Connection& connection)
{
	while (connection.nextTarget < connection.targets.size())
	{
		// the time which is left is shared between the addresses which are left
		const std::size_t left = connection.targets.size() - connection.nextTarget;
		connection.attemptTimeout = (m_options.GetTimeout() - connection.age) / static_cast<float>(left);
		connection.attemptAge = 0.0f;

		const SocketAddress& target = connection.targets[connection.nextTarget++];

		if (!m_socket.CanReach(target))
			continue;

		connection.address = target;
		connection.handshake = { RandomNumber(), 0, 0 };
		connection.keyExchange.emplace();
		connection.challengeBudget = maxChallengeRate;
		connection.state = State::Requesting;
		SendHandshake(connection);
		return true;
	}

	return false;
}

void UdpTransport::SendHandshake(Connection& connection)
{
	const bool isResponse = connection.state == State::Responding;

	PacketWriter writer = UdpProtocol::Start(isResponse ? UdpProtocol::Kind::Response : UdpProtocol::Kind::ConnectRequest);
	writer.Write(UdpProtocol::version);
	writer.Write(m_options.GetApplicationVersion());
	writer.Write(connection.handshake.nonce);

	if (isResponse)
	{
		writer.Write(connection.handshake.stamp);
		writer.Write(connection.handshake.cookie);
	}

	writer.WriteBytes(connection.keyExchange->GetOneTimeKey().bytes);

	if (!isResponse)
	{
		const std::vector<std::byte> padding(UdpProtocol::maxDatagramSize - writer.GetData().size());
		writer.WriteBytes(padding);
	}

	connection.sinceHandshake = 0.0f;
	Transmit(connection.address, writer.GetData());
}

void UdpTransport::SendAccept(const Connection& connection)
{
	// exactly the same bytes again, sealing them anew would use a counter twice
	if (!connection.accept.empty())
		Transmit(connection.address, connection.accept);
}

void UdpTransport::SendDeny(const SocketAddress& address, std::uint64_t nonce, DisconnectReason reason)
{
	PacketWriter writer = UdpProtocol::Start(UdpProtocol::Kind::Deny);
	writer.Write(nonce);
	writer.Write(reason);
	Transmit(address, writer.GetData());
}

void UdpTransport::SendNotice(Connection& connection, DisconnectReason reason, const std::string& text)
{
	if (!connection.protocol)
		return;

	const std::vector<std::byte> datagram = connection.protocol->MakeClose(reason, text);

	for (int i = 0; i < noticeCount; i++)
		Transmit(connection.address, datagram);
}

void UdpTransport::Flush(Connection& connection)
{
	UdpConnection::Datagrams datagrams;
	connection.protocol->Flush(datagrams);

	for (const std::vector<std::byte>& datagram : datagrams)
		Transmit(connection.address, datagram);
}

void UdpTransport::Transmit(const SocketAddress& address, std::span<const std::byte> datagram)
{
	const NetworkSimulation& simulation = m_options.GetSimulation();

	if (simulation.loss > 0.0f && Random() < simulation.loss)
		return;

	const int copies = simulation.duplication > 0.0f && Random() < simulation.duplication ? 2 : 1;

	for (int i = 0; i < copies; i++)
	{
		float delay = simulation.latency;

		if (simulation.jitter > 0.0f)
			delay += (Random() * 2.0f - 1.0f) * simulation.jitter;

		// a datagram which can't be sent is like a lost one
		if (delay > 0.0f && !m_isDestroying)
			m_delayed.emplace(m_time + delay, DelayedDatagram{ address, { datagram.begin(), datagram.end() } });
		else
			m_socket.Send(address, datagram);
	}
}

void UdpTransport::SendDelayed(bool all)
{
	while (!m_delayed.empty() && (all || m_delayed.begin()->first <= m_time))
	{
		m_socket.Send(m_delayed.begin()->second.address, m_delayed.begin()->second.data);
		m_delayed.erase(m_delayed.begin());
	}
}

std::uint64_t UdpTransport::MakeCookie(const SocketAddress& address, const Handshake& handshake, const NetworkPublicKey& clientKey) const
{
	const SocketAddress::Key key = address.GetKey();

	PacketWriter writer;
	writer.WriteBytes(key);
	writer.Write(handshake.nonce);
	writer.Write(handshake.stamp);
	writer.WriteBytes(clientKey.bytes);

	return Hash(m_cookieSecret, writer.GetData());
}

float UdpTransport::Random()
{
	// the same numbers for the same seed everywhere, unlike the standard distributions
	return static_cast<float>(m_random() >> 8) * (1.0f / 16777216.0f);
}

UdpTransport::Connection* UdpTransport::Find(ConnectionId connection)
{
	const auto iterator = m_connections.find(connection);
	return iterator != m_connections.end() ? iterator->second.get() : nullptr;
}

const UdpTransport::Connection* UdpTransport::Find(ConnectionId connection) const
{
	const auto iterator = m_connections.find(connection);
	return iterator != m_connections.end() ? iterator->second.get() : nullptr;
}

std::size_t UdpTransport::CountEstablished() const
{
	std::size_t count = 0;

	for (const auto& [id, connection] : m_connections)
		if (connection->state == State::Established)
			count++;

	return count;
}
