#pragma once
#include "Networking/Socket/MessageFramer.h"
#include "Networking/Socket/NetworkTransport.h"
#include "Networking/Socket/SecureHandshake.h"
#include "Networking/Socket/Socket.h"

class TcpTransport : public NetworkTransport
{
public:
	explicit TcpTransport(const NetworkOptions& options);
	TcpTransport(const TcpTransport&) = delete;
	TcpTransport& operator=(const TcpTransport&) = delete;
	TcpTransport(TcpTransport&&) = delete;
	TcpTransport& operator=(TcpTransport&&) = delete;
	virtual ~TcpTransport() override;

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

private:
	enum class State
	{
		Resolving,
		Connecting,
		Handshake,
		Established,
		Closing // only sends what is left
	};

	struct Failure
	{
		DisconnectReason reason = DisconnectReason::ConnectionFailed;
		std::string text;
	};

	struct Connection
	{
		explicit Connection(std::size_t maxMessageSize) : framer(maxMessageSize) {}
		Connection(const Connection&) = delete;
		Connection& operator=(const Connection&) = delete;
		Connection(Connection&&) = delete;
		Connection& operator=(Connection&&) = delete;

		ConnectionId id;
		State state = State::Handshake;
		bool isOutgoing = false;
		TcpSocket socket;
		MessageFramer framer;
		std::optional<ClientHandshake> handshake; // of an outgoing one, until the accept opened
		std::optional<CryptoChannel> channel; // with it, every frame in both directions is sealed
		std::uint64_t sentFrames = 0; // sealed ones, the counter of the next one
		std::uint64_t receivedFrames = 0;
		std::vector<std::byte> output;
		std::size_t outputOffset = 0;
		MachineId machineId; // of the other side
		NetworkStatistics statistics;
		std::string address;
		std::optional<Failure> failure; // found outside of Update
		bool isSendShut = false;

		float age = 0.0f; // until established, or since closing
		float silence = 0.0f;
		float sinceHeartbeat = 0.0f;

		std::optional<AddressLookup> lookup;
		std::vector<SocketAddress> targets;
		std::size_t nextTarget = 0;
		float attemptAge = 0.0f;
		float attemptTimeout = 0.0f;
	};

private:
	void AcceptConnections();
	// these return false when the connection has to be removed
	bool UpdateConnection(Connection& connection, float deltaTime, NetworkTransportListener& listener);
	bool UpdateClosing(Connection& connection, float deltaTime);
	bool UpdateConnecting(Connection& connection, float deltaTime, NetworkTransportListener& listener);
	bool Receive(Connection& connection, NetworkTransportListener& listener);
	bool HandleMessage(Connection& connection, std::vector<std::byte>&& message, NetworkTransportListener& listener);
	bool HandleHello(Connection& connection, std::span<const std::byte> content, NetworkTransportListener& listener);
	bool HandleAccept(Connection& connection, std::span<const std::byte> content, NetworkTransportListener& listener);
	bool Drop(const Connection& connection, DisconnectReason reason, const std::string& text, NetworkTransportListener& listener) const;

	bool StartAttempt(Connection& connection);
	void Queue(Connection& connection, std::span<const std::byte> message);
	void QueueClose(Connection& connection, DisconnectReason reason, const std::string& text);
	void Flush(Connection& connection);
	void StartClosing(Connection& connection);

	Connection* Find(ConnectionId connection);
	const Connection* Find(ConnectionId connection) const;
	std::size_t CountEstablished() const;

private:
	NetworkOptions m_options;
	TcpSocket m_listener;
	std::map<ConnectionId, std::unique_ptr<Connection>> m_connections;
	std::vector<std::byte> m_receiveBuffer;
	std::uint32_t m_lastConnectionId = 0;
	std::uint32_t m_lastMachineId = serverMachineId.value;
	double m_time = 0.0;
};
