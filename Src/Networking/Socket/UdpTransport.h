#pragma once
#include "Networking/Socket/NetworkTransport.h"
#include "Networking/Socket/Socket.h"
#include "Networking/Socket/UdpConnection.h"

#include <random>

class PacketReader;

// shared by two peers, given to both by the host
using PunchToken = std::array<std::uint64_t, 2>;

namespace UdpProtocol
{
	// derived from the token, which itself never travels between the peers
	struct PunchKeys
	{
		PunchToken key{};
		std::uint64_t pairId = 0;
		std::uint64_t payloadToken = 0;

		static PunchKeys Derive(const PunchToken& token);
	};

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
	virtual std::size_t GetMaxUnreliableSize() const override;

public: // peer to peer
	void Open(std::uint16_t port); // binds without listening, throws if the port is taken
	void StopListening();
	// connects to a peer which does the same, ends in OnConnected or in OnDisconnected with Unreachable
	ConnectionId StartPunching(const PunchToken& token, std::vector<SocketAddress> candidates, MachineId localMachine, MachineId remoteMachine);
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
		double removedAt = 0.0;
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
	void HandlePayload(const SocketAddress& address, std::span<const std::byte> datagram, std::uint64_t token, NetworkTransportListener& listener);
	void HandleClose(const SocketAddress& address, PacketReader& reader, NetworkTransportListener& listener);
	void HandlePunch(UdpProtocol::Kind kind, const SocketAddress& address, PacketReader& reader, NetworkTransportListener& listener);

	bool UpdatePunching(Connection& connection, float deltaTime, NetworkTransportListener& listener);
	void EstablishPunched(Connection& connection, const SocketAddress& address, NetworkTransportListener& listener);
	void SendPunches(Connection& connection);
	void SendPunch(const Connection& connection, UdpProtocol::Kind kind, const SocketAddress& address);

	// these return false when the connection has to be removed
	bool UpdateConnection(Connection& connection, float deltaTime, NetworkTransportListener& listener);
	bool UpdateConnecting(Connection& connection, float deltaTime, NetworkTransportListener& listener);
	bool UpdateClosing(Connection& connection, float deltaTime);
	bool Drop(Connection& connection, DisconnectReason reason, const std::string& text, NetworkTransportListener& listener);

	Connection& AddConnection();
	// the only way a connection gets established, whatever told both sides the token
	void Establish(Connection& connection, const SocketAddress& address, std::uint64_t token,
		MachineId localMachine, MachineId remoteMachine, NetworkTransportListener& listener);
	void Remove(ConnectionId connection);
	bool StartAttempt(Connection& connection);

	void SendHandshake(Connection& connection);
	void SendAccept(const Connection& connection);
	void SendDeny(const SocketAddress& address, std::uint64_t nonce, DisconnectReason reason);
	void SendNotice(Connection& connection, DisconnectReason reason, const std::string& text);
	void Flush(Connection& connection);

	// all outgoing datagrams go through here, and through the simulation
	void Transmit(const SocketAddress& address, std::span<const std::byte> datagram);
	void SendDelayed(bool all);

	std::uint64_t MakeCookie(const SocketAddress& address, std::uint64_t nonce, std::uint64_t stamp) const;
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
