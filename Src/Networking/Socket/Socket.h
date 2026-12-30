#pragma once
#include "Includes/CppIncludes.h"

#include <cstdint>

// Winsock stays in Socket.cpp, so no type of it appears here

// keeps Winsock started while anything holds it
class WinsockSession
{
public:
	static std::shared_ptr<WinsockSession> Get();

	WinsockSession();
	WinsockSession(const WinsockSession&) = delete;
	WinsockSession& operator=(const WinsockSession&) = delete;
	~WinsockSession();
};

enum class AddressScope
{
	Invalid, // can't be sent to
	Loopback,
	Private, // private, link-local and unique local ranges
	Public
};

// address and port in a form which can travel between machines
struct IpAddress
{
	bool isIpv6 = false;
	std::array<std::uint8_t, 16> bytes{}; // IPv4 uses the first 4
	std::uint16_t port = 0;
};

struct SocketAddress
{
	alignas(8) std::array<std::byte, 128> storage{}; // sockaddr_storage
	int length = 0;

	// family, port, address and scope, the same for every way of writing one address
	using Key = std::array<std::byte, 24>;

	Key GetKey() const;
	bool operator==(const SocketAddress& other) const { return GetKey() == other.GetKey(); }
	std::string ToString() const;

	static SocketAddress FromIp(const IpAddress& address);
	IpAddress GetIp() const;
	AddressScope GetScope() const;
};

// of the adapters which are up, IPv4 ones first
std::vector<SocketAddress> GetLocalAddresses(std::uint16_t port);

// from the random generator of the system
void FillRandom(std::span<std::byte> data);

// numeric addresses resolve at once, names on a thread which nothing has to wait for
class AddressLookup
{
public:
	AddressLookup(const std::string& host, std::uint16_t port);

public:
	bool IsDone() const;
	const std::vector<SocketAddress>& GetAddresses() const; // only when done, empty if not found

private:
	struct State;
	std::shared_ptr<State> m_state;
};

enum class SocketStatus
{
	Ok,
	WouldBlock,
	Closed,
	Failed
};

struct SocketResult
{
	SocketStatus status = SocketStatus::Failed;
	std::size_t size = 0;
};

// non-blocking
class TcpSocket
{
public:
	TcpSocket() = default;
	TcpSocket(const TcpSocket&) = delete;
	TcpSocket& operator=(const TcpSocket&) = delete;
	TcpSocket(TcpSocket&& other) noexcept;
	TcpSocket& operator=(TcpSocket&& other) noexcept;
	~TcpSocket();

public: // invalid sockets are returned on failure
	// IPv6 and IPv4, or IPv4 alone if that is not possible
	static TcpSocket Listen(std::uint16_t port);
	static TcpSocket StartConnect(const SocketAddress& address);
	TcpSocket Accept(SocketAddress& address);

public:
	SocketStatus CheckConnect(); // WouldBlock while connecting
	SocketResult Send(std::span<const std::byte> data);
	SocketResult Receive(std::span<std::byte> data);
	void ShutdownSend();
	void Close();

	bool IsValid() const;
	std::uint16_t GetLocalPort() const;

private:
	static constexpr std::uintptr_t invalidHandle = ~std::uintptr_t{ 0 };

	// takes ownership and sets the socket up
	TcpSocket(std::uintptr_t handle, std::shared_ptr<WinsockSession> session);

private:
	std::shared_ptr<WinsockSession> m_session;
	std::uintptr_t m_handle = invalidHandle;
};

// non-blocking
class UdpSocket
{
public:
	UdpSocket() = default;
	UdpSocket(const UdpSocket&) = delete;
	UdpSocket& operator=(const UdpSocket&) = delete;
	UdpSocket(UdpSocket&& other) noexcept;
	UdpSocket& operator=(UdpSocket&& other) noexcept;
	~UdpSocket();

public:
	// IPv6 and IPv4, or IPv4 alone if that is not possible. Invalid if the port is taken
	static UdpSocket Open(std::uint16_t port);

public:
	SocketStatus Send(const SocketAddress& address, std::span<const std::byte> data);
	// Failed means that only one datagram or an earlier send went wrong, so receiving can go on
	SocketResult Receive(std::span<std::byte> data, SocketAddress& address);
	void Close();

	bool CanReach(const SocketAddress& address) const; // IPv4 alone can't reach IPv6
	bool IsValid() const;
	std::uint16_t GetLocalPort() const;

private:
	static constexpr std::uintptr_t invalidHandle = ~std::uintptr_t{ 0 };

private:
	std::shared_ptr<WinsockSession> m_session;
	std::uintptr_t m_handle = invalidHandle;
	bool m_isIpv6 = false;
};
