#pragma once
#include "Includes/CppIncludes.h"
#include "Networking/NetworkKeys.h"

#include <cstdint>

// of one connection of one endpoint, 0 is none. Never reused by the endpoint
struct ConnectionId
{
	std::uint32_t value = 0;

	explicit operator bool() const { return value != 0; }
	auto operator<=>(const ConnectionId&) const = default;
};

// the same number on every machine of a session, 0 is none
struct MachineId
{
	std::uint32_t value = 0;

	explicit operator bool() const { return value != 0; }
	auto operator<=>(const MachineId&) const = default;
};

inline constexpr MachineId serverMachineId{ 1 };

// what an endpoint is to the machines it is connected to
enum class NetworkRole
{
	Server,
	Client,
	Peer
};

enum class NetworkDelivery
{
	Reliable, // and ordered
	Unreliable // has to fit in GetMaxUnreliableSize. Reliable over TCP
};

enum class NetworkProtocol
{
	Udp,
	Tcp
};

enum class DisconnectReason
{
	LocalRequest,
	RemoteRequest,
	Timeout,
	ConnectionFailed,
	ServerFull,
	VersionMismatch,
	ProtocolError,
	QueueFull,
	Unreachable,
	Refused // by the application of the server or host, with its text
};

enum class NetworkRequestStatus
{
	Confirmed,
	Rejected,
	TimedOut,
	ConnectionLost
};

enum class NetworkClientState
{
	Disconnected,
	Connecting,
	Connected
};

enum class NetworkPeerState
{
	None,
	Joining,
	Joined,
	Hosting
};

// rejection codes used by the engine, applications should not use values from 0xFFFFFF00
namespace NetworkRejection
{
	inline constexpr std::uint32_t NoHandler = 0xFFFFFF00;
	inline constexpr std::uint32_t NotAnswered = 0xFFFFFF01;
	inline constexpr std::uint32_t TooManyRequests = 0xFFFFFF02;
}

// packet ids from this one are reserved for the engine
inline constexpr std::uint16_t firstReservedPacketId = 0xFF00;

struct NetworkStatistics
{
	float roundTripTime = 0.0f; // in seconds
	float packetLoss = 0.0f; // from 0 to 1, always 0 over TCP
	std::uint64_t bytesSent = 0;
	std::uint64_t bytesReceived = 0;
};

// bad network conditions for tests, applied to outgoing UDP only
struct NetworkSimulation
{
	float loss = 0.0f; // from 0 to 1
	float duplication = 0.0f; // from 0 to 1
	float latency = 0.0f; // in seconds
	float jitter = 0.0f; // in seconds
	std::uint32_t seed = 0;
	bool loseHolePunching = false; // none of the datagrams which connect peers get out
};

class NetworkOptions
{
public:
	static constexpr std::size_t maxCredentialsSize = 4096;

public:
	std::uint16_t GetListenPort() const;
	NetworkProtocol GetProtocol() const;
	std::uint32_t GetMaxConnections() const;
	std::uint32_t GetApplicationVersion() const;
	float GetTimeout() const;
	float GetHeartbeatInterval() const;
	std::size_t GetMaxMessageSize() const;
	std::size_t GetMaxQueuedBytes() const;
	const NetworkSimulation& GetSimulation() const;
	bool IsIntroducerOnly() const;
	const std::optional<NetworkKeyPair>& GetKeyPair() const;
	const std::optional<NetworkPublicKey>& GetServerKey() const;
	bool AreUnknownServersAllowed() const;
	const std::vector<std::byte>& GetCredentials() const;

public:
	void SetListenPort(std::uint16_t port); // 0 takes any free one. Not used by clients
	void SetProtocol(NetworkProtocol protocol);
	void SetMaxConnections(std::uint32_t maxConnections);
	void SetApplicationVersion(std::uint32_t version); // both sides need the same one
	void SetTimeout(float timeout); // in seconds, of connecting and of silence
	void SetHeartbeatInterval(float interval); // in seconds
	void SetMaxMessageSize(std::size_t size); // of one packet, at most 64 MiB
	void SetMaxQueuedBytes(std::size_t size); // waiting to be sent on one connection
	void SetSimulation(const NetworkSimulation& simulation);
	void SetIntroducerOnly(bool isIntroducerOnly); // of a host which only brings peers together
	void SetKeyPair(const NetworkKeyPair& keyPair); // of a server or the host of a session. Without one each makes its own
	void SetServerKey(const NetworkPublicKey& key); // the client, or the joining peer, only connects to its owner
	// connects without a server key. Encrypted, but someone in between could pretend to be the server
	void SetUnknownServersAllowed(bool areAllowed);
	// what the admission handler of the server or host gets from a client or joining peer, throws above maxCredentialsSize
	// only sent encrypted, to a server whose key was checked, unless SetUnknownServersAllowed was used
	void SetCredentials(std::span<const std::byte> credentials);

private:
	std::uint16_t m_listenPort = 0;
	NetworkProtocol m_protocol = NetworkProtocol::Udp;
	std::uint32_t m_maxConnections = 32;
	std::uint32_t m_applicationVersion = 0;
	float m_timeout = 10.0f;
	float m_heartbeatInterval = 1.0f;
	std::size_t m_maxMessageSize = 1024 * 1024;
	std::size_t m_maxQueuedBytes = 8 * 1024 * 1024;
	NetworkSimulation m_simulation;
	bool m_isIntroducerOnly = false;
	std::optional<NetworkKeyPair> m_keyPair;
	std::optional<NetworkPublicKey> m_serverKey;
	bool m_areUnknownServersAllowed = false;
	std::vector<std::byte> m_credentials;
};
