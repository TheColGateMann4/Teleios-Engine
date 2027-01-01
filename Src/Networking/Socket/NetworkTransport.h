#pragma once
#include "Networking/NetworkTypes.h"

// first byte of every message. Those from Hello on belong to transports and don't reach the message layer
enum class NetworkMessageType : std::uint8_t
{
	Indication,
	Request,
	Confirmation,
	Rejection,

	Hello = 16,
	Accept,
	Refuse,
	Ping,
	Pong,
	Close
};

// type, packet id and request id
inline constexpr std::size_t maxMessageHeaderSize = sizeof(std::uint8_t) + sizeof(std::uint16_t) + sizeof(std::uint32_t);

// must not call the transport back from these
class NetworkTransportListener
{
public:
	virtual ~NetworkTransportListener() = default;

	virtual void OnConnected(ConnectionId connection, MachineId localMachine, MachineId remoteMachine) = 0;
	virtual void OnMessage(ConnectionId connection, std::vector<std::byte> message) = 0;
	// only for connections which were reported as connected or were opened by Connect
	virtual void OnDisconnected(ConnectionId connection, DisconnectReason reason, const std::string& text) = 0;
};

// moves complete messages over connections
class NetworkTransport
{
public:
	static std::unique_ptr<NetworkTransport> Create(const NetworkOptions& options);

	NetworkTransport() = default;
	NetworkTransport(const NetworkTransport&) = delete;
	NetworkTransport& operator=(const NetworkTransport&) = delete;
	virtual ~NetworkTransport() = default; // tells the other sides, without waiting

public:
	virtual void Listen(std::uint16_t port) = 0; // throws if the port is taken
	virtual std::uint16_t GetPort() const = 0;
	virtual ConnectionId Connect(const std::string& host, std::uint16_t port) = 0;

	virtual void Update(float deltaTime, NetworkTransportListener& listener) = 0;
	// does nothing if the connection is not established
	virtual void Send(ConnectionId connection, std::span<const std::byte> message, NetworkDelivery delivery) = 0;
	virtual void Flush() = 0; // sends what is waiting, without receiving or advancing time
	// no more calls of the listener for this connection
	virtual void Disconnect(ConnectionId connection, DisconnectReason reason, const std::string& text) = 0;

	virtual NetworkStatistics GetStatistics(ConnectionId connection) const = 0;
	virtual std::string GetAddress(ConnectionId connection) const = 0;
	// an older connection of this one's address still has to show that it is there, so its place may get free
	virtual bool IsMakingRoom(ConnectionId) const { return false; }
	virtual std::size_t GetMaxUnreliableSize() const = 0; // of one message
};
