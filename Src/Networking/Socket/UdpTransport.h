#pragma once
#include "Networking/Socket/NetworkTransport.h"
#include "Networking/Socket/SecureHandshake.h"
#include "Networking/Socket/Socket.h"
#include "Networking/Socket/UdpConnection.h"

#include <random>

class PacketReader;

namespace UdpProtocol
{
	// derived from the secret of a pair of peers, which the host gives to both. It never travels between them
	struct PunchKeys
	{
		CryptoKey punchKey; // of the hashes of punches
		std::uint64_t pairId = 0;
		std::uint64_t connectionId = 0;
		CryptoKey lowerKey; // the peer with the lower machine id sends with this one
		CryptoKey higherKey;

		static PunchKeys Derive(const CryptoKey& secret);
	};

	// what both sides of a handshake with a server sent before the accept, without the one-time keys
	std::vector<std::byte> MakeTranscript(std::uint32_t applicationVersion, std::uint64_t nonce, std::uint64_t stamp, std::uint64_t cookie);

	std::vector<std::byte> MakePunch(Kind kind, const PunchKeys& keys, MachineId sender);
}

// one socket for everything, so it can listen and connect at the same time
class UdpTransport : public NetworkTransport
{
public:
	explicit UdpTransport(const NetworkOptions& options);
	UdpTransport(const UdpTransport&) = delete;
	UdpTransport& operator=(const UdpTransport&) = delete;
	UdpTransport(UdpTransport&&) = delete;
	UdpTransport& operator=(UdpTransport&&) = delete;
	virtual ~UdpTransport() override;

public:
	virtual void Listen(std::uint16_t port) override;
	virtual std::uint16_t GetPort() const override;
	virtual ConnectionId Connect(const std::string& host, std::uint16_t port) override;

	virtual void Update(float deltaTime, NetworkTransportListener& listener) override;
	virtual void Send(ConnectionId connection, std::span<const std::byte> message, NetworkDelivery delivery) override;
	virtual void Disconnect(ConnectionId connection, DisconnectReason reason, const std::string& text) override;
	virtual void Flush() override;

	virtual NetworkStatistics GetStatistics(ConnectionId connection) const override;
	virtual std::string GetAddress(ConnectionId connection) const override;
	virtual bool IsMakingRoom(ConnectionId connection) const override;
	virtual std::size_t GetMaxUnreliableSize() const override;

public: // peer to peer
	void Open(std::uint16_t port); // binds without listening, throws if the port is taken
	void StopListening();
	// connects to a peer which does the same, ends in OnConnected or in OnDisconnected with Unreachable
	ConnectionId StartPunching(const CryptoKey& secret, std::vector<SocketAddress> candidates, MachineId localMachine, MachineId remoteMachine);
	SocketAddress GetSocketAddress(ConnectionId connection) const;

private:
	enum class State
	{
		Resolving,
		Requesting, // waits for the challenge
		Responding, // waits for the accept
		Punching, // looks for a path to a peer
		Established,
		Closing // only sends what is left
	};

	struct Failure
	{
		DisconnectReason reason = DisconnectReason::ConnectionFailed;
		std::string text;
	};

	// what identifies the handshake which made a connection, or will make it
	struct Handshake
	{
		std::uint64_t nonce = 0;
		std::uint64_t stamp = 0; // of the cookie, grows with every challenge
		std::uint64_t cookie = 0;
	};

	struct Punching
	{
		UdpProtocol::PunchKeys keys;
		std::vector<SocketAddress> candidates;
		bool isDecider = false; // the peer with the lower machine id chooses the path
		bool isSelecting = false; // until the other side is heard
		std::vector<SocketAddress> acknowledged; // of the decider, all of them are told the choice
		std::optional<SocketAddress> choice; // a public address, waits for a better one
		float choiceAge = 0.0f;
		float sinceSend = 0.0f;
	};

	struct Connection
	{
		Connection() = default;
		Connection(const Connection&) = delete;
		Connection& operator=(const Connection&) = delete;
		Connection(Connection&&) = delete;
		Connection& operator=(Connection&&) = delete;

		ConnectionId id;
		State state = State::Resolving;
		bool isOutgoing = false;
		SocketAddress address;
		std::unique_ptr<UdpConnection> protocol; // once established
		MachineId localMachine;
		MachineId remoteMachine;
		std::optional<Failure> failure; // found outside of Update
		Failure notice; // sent when closing is done
		Handshake handshake;
		std::optional<ClientHandshake> keyExchange; // of an outgoing one, until an accept was opened
		std::vector<std::byte> accept; // datagram of an incoming one, until the client was heard
		NetworkPublicKey clientKey; // one-time, of an incoming one
		std::optional<float> probeAge; // while an incoming one has to show that it is still there
		float sinceProbe = 0.0f;
		float challengeBudget = 0.0f; // how many challenges an outgoing one still answers
		std::optional<Failure> denial; // not authenticated, so the accept is still waited for
		float denialAge = 0.0f;
		bool hasSeenOtherKey = false; // an accept of a server with another key than expected

		float age = 0.0f; // until established, or since closing
		float sinceHandshake = 0.0f;

		std::optional<AddressLookup> lookup;
		std::vector<SocketAddress> targets;
		std::size_t nextTarget = 0;
		float attemptAge = 0.0f;
		float attemptTimeout = 0.0f;

		std::optional<Punching> punching; // kept after establishing, to answer late datagrams
	};

	// of an incoming connection which is gone, so late copies of its response don't bring it back
	struct OldHandshake
	{
		SocketAddress::Key address{};
		std::uint64_t nonce = 0;
		NetworkPublicKey clientKey;
		std::uint64_t stamp = 0; // of its newest cookie
	};

	struct DelayedDatagram
	{
		SocketAddress address;
		std::vector<std::byte> data;
	};

private:
	void ReceiveDatagrams(NetworkTransportListener& listener);
	void HandleDatagram(const SocketAddress& address, std::span<const std::byte> datagram, NetworkTransportListener& listener);
	void HandleConnectRequest(const SocketAddress& address, PacketReader& reader);
	void HandleResponse(const SocketAddress& address, PacketReader& reader, NetworkTransportListener& listener);
	void HandleHandshakeAnswer(UdpProtocol::Kind kind, const SocketAddress& address, PacketReader& reader, NetworkTransportListener& listener);
	void HandlePayload(const SocketAddress& address, std::span<const std::byte> datagram, std::uint64_t connectionId, NetworkTransportListener& listener);
	// of a payload which was accepted
	void HandleReceived(Connection& connection, UdpConnection::Messages& messages, NetworkTransportListener& listener);
	void HandleClose(const SocketAddress& address, std::span<const std::byte> datagram, std::uint64_t connectionId, NetworkTransportListener& listener);
	void HandlePunch(UdpProtocol::Kind kind, const SocketAddress& address, PacketReader& reader, NetworkTransportListener& listener);

	bool UpdatePunching(Connection& connection, float deltaTime, NetworkTransportListener& listener);
	// the protocol is given if it has already received something
	void EstablishPunched(Connection& connection, const SocketAddress& address, NetworkTransportListener& listener,
		std::unique_ptr<UdpConnection> protocol = nullptr);
	void SendPunches(Connection& connection);
	void SendSelects(const Connection& connection);
	void SendPunch(const Connection& connection, UdpProtocol::Kind kind, const SocketAddress& address);

	// these return false when the connection has to be removed
	bool UpdateConnection(Connection& connection, float deltaTime, NetworkTransportListener& listener);
	bool UpdateConnecting(Connection& connection, float deltaTime, NetworkTransportListener& listener);
	bool UpdateClosing(Connection& connection, float deltaTime);
	bool Drop(Connection& connection, DisconnectReason reason, const std::string& text, NetworkTransportListener& listener);

	Connection& AddConnection();
	std::unique_ptr<UdpConnection> MakeProtocol(std::uint64_t connectionId, const CryptoChannel& channel) const;
	std::unique_ptr<UdpConnection> MakePunchedProtocol(const Punching& punching) const;
	// the only way a connection gets established, whatever gave both sides their keys
	void Establish(Connection& connection, const SocketAddress& address, std::unique_ptr<UdpConnection> protocol,
		MachineId localMachine, MachineId remoteMachine, NetworkTransportListener& listener);
	void Remove(ConnectionId connection);
	void StartProbes(const SocketAddress::Key& address); // of the incoming connections from there
	bool IsExpired(std::uint64_t stamp) const; // of a cookie
	bool StartAttempt(Connection& connection);

	void SendHandshake(Connection& connection);
	void SendAccept(const Connection& connection);
	void SendDeny(const SocketAddress& address, std::uint64_t nonce, DisconnectReason reason);
	void SendNotice(Connection& connection, DisconnectReason reason, const std::string& text);
	void Flush(Connection& connection);

	// all outgoing datagrams go through here, and through the simulation
	void Transmit(const SocketAddress& address, std::span<const std::byte> datagram);
	void SendDelayed(bool all);

	std::uint64_t MakeCookie(const SocketAddress& address, const Handshake& handshake, const NetworkPublicKey& clientKey) const;
	float Random(); // from 0 to 1, for the simulation

	Connection* Find(ConnectionId connection);
	const Connection* Find(ConnectionId connection) const;
	std::size_t CountEstablished() const;

private:
	NetworkOptions m_options;
	UdpSocket m_socket;
	bool m_isListening = false;
	bool m_isDestroying = false;
	std::map<ConnectionId, std::unique_ptr<Connection>> m_connections;
	std::vector<OldHandshake> m_oldHandshakes;
	std::multimap<double, DelayedDatagram> m_delayed; // by the time of sending
	std::array<std::uint64_t, 2> m_cookieSecret{};
	std::uint64_t m_lastStamp = 0;
	std::mt19937 m_random;
	std::uint32_t m_lastConnectionId = 0;
	std::uint32_t m_lastMachineId = serverMachineId.value;
	double m_time = 0.0;
};
