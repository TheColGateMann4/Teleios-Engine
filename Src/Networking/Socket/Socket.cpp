// winsock2.h has to come before any engine header: those include windows.h,
// which would pull in the old winsock.h that conflicts with it
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mswsock.h>

#include "Socket.h"
#include "Macros/ErrorMacros.h"

#include <bcrypt.h>
#include <iphlpapi.h>

#include <atomic>
#include <mutex>
#include <thread>

static_assert(sizeof(sockaddr_storage) <= sizeof(SocketAddress::storage));

namespace
{
	const sockaddr* GetNative(const SocketAddress& address)
	{
		return reinterpret_cast<const sockaddr*>(address.storage.data());
	}

	// an IPv4 address inside of an IPv6 one becomes a plain IPv4 one, so both compare equal
	void Normalize(SocketAddress& address)
	{
		if (GetNative(address)->sa_family != AF_INET6)
			return;

		sockaddr_in6 mapped;
		std::memcpy(&mapped, address.storage.data(), sizeof(mapped));

		if (!IN6_IS_ADDR_V4MAPPED(&mapped.sin6_addr))
			return;

		sockaddr_in native = {};
		native.sin_family = AF_INET;
		native.sin_port = mapped.sin6_port;
		std::memcpy(&native.sin_addr, mapped.sin6_addr.s6_addr + 12, sizeof(native.sin_addr));

		address.storage = {};
		std::memcpy(address.storage.data(), &native, sizeof(native));
		address.length = sizeof(native);
	}

	std::vector<SocketAddress> Resolve(const std::string& host, std::uint16_t port, int flags)
	{
		addrinfo hints = {};
		hints.ai_family = AF_UNSPEC;
		hints.ai_socktype = SOCK_STREAM;
		hints.ai_flags = flags;

		addrinfo* pResults = nullptr;
		std::vector<SocketAddress> addresses;

		if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &pResults) != 0)
			return addresses;

		for (const addrinfo* pResult = pResults; pResult != nullptr; pResult = pResult->ai_next)
		{
			if (pResult->ai_addrlen > sizeof(SocketAddress::storage))
				continue;

			SocketAddress& address = addresses.emplace_back();
			std::memcpy(address.storage.data(), pResult->ai_addr, pResult->ai_addrlen);
			address.length = static_cast<int>(pResult->ai_addrlen);
			Normalize(address);
		}

		freeaddrinfo(pResults);

		return addresses;
	}
}

std::shared_ptr<WinsockSession> WinsockSession::Get()
{
	static std::mutex mutex;
	static std::weak_ptr<WinsockSession> current;

	const std::lock_guard lock(mutex);
	std::shared_ptr<WinsockSession> session = current.lock();

	if (!session)
	{
		session = std::make_shared<WinsockSession>();
		current = session;
	}

	return session;
}

WinsockSession::WinsockSession()
{
	WSADATA data = {};
	THROW_INTERNAL_ERROR_IF("Failed to start Winsock", WSAStartup(MAKEWORD(2, 2), &data) != 0);
}

WinsockSession::~WinsockSession()
{
	WSACleanup();
}

SocketAddress::Key SocketAddress::GetKey() const
{
	Key key{};
	const std::uint16_t family = GetNative(*this)->sa_family;
	std::memcpy(key.data(), &family, sizeof(family));

	if (family == AF_INET)
	{
		sockaddr_in native;
		std::memcpy(&native, storage.data(), sizeof(native));
		std::memcpy(key.data() + 2, &native.sin_port, sizeof(native.sin_port));
		std::memcpy(key.data() + 4, &native.sin_addr, sizeof(native.sin_addr));
	}
	else if (family == AF_INET6)
	{
		sockaddr_in6 native;
		std::memcpy(&native, storage.data(), sizeof(native));
		std::memcpy(key.data() + 2, &native.sin6_port, sizeof(native.sin6_port));
		std::memcpy(key.data() + 4, &native.sin6_addr, sizeof(native.sin6_addr));
		std::memcpy(key.data() + 20, &native.sin6_scope_id, sizeof(native.sin6_scope_id));
	}

	return key;
}

SocketAddress SocketAddress::FromIp(const IpAddress& address)
{
	SocketAddress result;

	if (address.isIpv6)
	{
		sockaddr_in6 native = {};
		native.sin6_family = AF_INET6;
		native.sin6_port = htons(address.port);
		std::memcpy(&native.sin6_addr, address.bytes.data(), sizeof(native.sin6_addr));
		std::memcpy(result.storage.data(), &native, sizeof(native));
		result.length = sizeof(native);
	}
	else
	{
		sockaddr_in native = {};
		native.sin_family = AF_INET;
		native.sin_port = htons(address.port);
		std::memcpy(&native.sin_addr, address.bytes.data(), sizeof(native.sin_addr));
		std::memcpy(result.storage.data(), &native, sizeof(native));
		result.length = sizeof(native);
	}

	Normalize(result);
	return result;
}

IpAddress SocketAddress::GetIp() const
{
	IpAddress result;

	if (GetNative(*this)->sa_family == AF_INET)
	{
		sockaddr_in native;
		std::memcpy(&native, storage.data(), sizeof(native));
		std::memcpy(result.bytes.data(), &native.sin_addr, sizeof(native.sin_addr));
		result.port = ntohs(native.sin_port);
	}
	else if (GetNative(*this)->sa_family == AF_INET6)
	{
		sockaddr_in6 native;
		std::memcpy(&native, storage.data(), sizeof(native));
		std::memcpy(result.bytes.data(), &native.sin6_addr, sizeof(native.sin6_addr));
		result.port = ntohs(native.sin6_port);
		result.isIpv6 = true;
	}

	return result;
}

AddressScope SocketAddress::GetScope() const
{
	const int family = GetNative(*this)->sa_family;

	if (family != AF_INET && family != AF_INET6)
		return AddressScope::Invalid;

	const IpAddress address = GetIp();
	const std::array<std::uint8_t, 16>& bytes = address.bytes;

	if (!address.isIpv6)
	{
		// this network, multicast and broadcast
		if (bytes[0] == 0 || bytes[0] >= 224)
			return AddressScope::Invalid;

		if (bytes[0] == 127)
			return AddressScope::Loopback;

		const bool isPrivate = bytes[0] == 10 || (bytes[0] == 172 && (bytes[1] & 0xF0) == 16) || (bytes[0] == 192 && bytes[1] == 168)
			|| (bytes[0] == 169 && bytes[1] == 254);

		return isPrivate ? AddressScope::Private : AddressScope::Public;
	}

	if (std::all_of(bytes.begin(), bytes.end() - 1, [](std::uint8_t byte) { return byte == 0; }))
		return bytes[15] == 1 ? AddressScope::Loopback : AddressScope::Invalid;

	if (bytes[0] == 0xFF)
		return AddressScope::Invalid;

	const bool isLinkLocal = bytes[0] == 0xFE && (bytes[1] & 0xC0) == 0x80;
	const bool isUniqueLocal = (bytes[0] & 0xFE) == 0xFC;

	return isLinkLocal || isUniqueLocal ? AddressScope::Private : AddressScope::Public;
}

std::vector<SocketAddress> GetLocalAddresses(std::uint16_t port)
{
	constexpr ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME;

	std::vector<std::uint64_t> buffer;
	ULONG size = 16 * 1024;
	ULONG result = ERROR_BUFFER_OVERFLOW;

	// adapters may appear between asking for the size and reading them
	for (int attempt = 0; attempt < 3 && result == ERROR_BUFFER_OVERFLOW; attempt++)
	{
		buffer.resize(size / sizeof(std::uint64_t) + 1);
		result = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
	}

	std::vector<SocketAddress> addresses;

	// peers can still be reached at the address the host sees
	if (result != NO_ERROR)
		return addresses;

	for (const IP_ADAPTER_ADDRESSES* pAdapter = reinterpret_cast<const IP_ADAPTER_ADDRESSES*>(buffer.data()); pAdapter != nullptr; pAdapter = pAdapter->Next)
	{
		if (pAdapter->OperStatus != IfOperStatusUp)
			continue;

		for (const IP_ADAPTER_UNICAST_ADDRESS* pUnicast = pAdapter->FirstUnicastAddress; pUnicast != nullptr; pUnicast = pUnicast->Next)
		{
			const int length = pUnicast->Address.iSockaddrLength;

			if (length <= 0 || static_cast<std::size_t>(length) > sizeof(SocketAddress::storage))
				continue;

			SocketAddress native;
			std::memcpy(native.storage.data(), pUnicast->Address.lpSockaddr, static_cast<std::size_t>(length));
			native.length = length;

			IpAddress address = native.GetIp();
			address.port = port;

			// link-local IPv6 needs the number of an adapter, which means nothing on another machine
			if (address.isIpv6 && address.bytes[0] == 0xFE && (address.bytes[1] & 0xC0) == 0x80)
				continue;

			addresses.push_back(SocketAddress::FromIp(address));
		}
	}

	std::stable_partition(addresses.begin(), addresses.end(), [](const SocketAddress& address) { return !address.GetIp().isIpv6; });

	return addresses;
}

void FillRandom(std::span<std::byte> data)
{
	const NTSTATUS status = BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
	THROW_INTERNAL_ERROR_IF("Failed to get random numbers", status < 0);
}

std::string SocketAddress::ToString() const
{
	char host[NI_MAXHOST] = {};
	char service[NI_MAXSERV] = {};

	if (length == 0 || getnameinfo(GetNative(*this), length, host, sizeof(host), service, sizeof(service), NI_NUMERICHOST | NI_NUMERICSERV) != 0)
		return {};

	const std::string text = host;

	if (text.find(':') == std::string::npos)
		return text + ':' + service;

	return '[' + text + "]:" + service;
}

struct AddressLookup::State
{
	std::shared_ptr<WinsockSession> session = WinsockSession::Get();
	std::vector<SocketAddress> addresses;
	std::atomic<bool> isDone = false;

	State() = default;
	State(const State&) = delete;
	State& operator=(const State&) = delete;
	State(State&&) = delete;
	State& operator=(State&&) = delete;
};

AddressLookup::AddressLookup(const std::string& host, std::uint16_t port)
	:
	m_state(std::make_shared<State>())
{
	m_state->addresses = Resolve(host, port, AI_NUMERICHOST);

	if (!m_state->addresses.empty())
	{
		m_state->isDone = true;
		return;
	}

	// the thread owns the state, so destroying the lookup never blocks
	std::thread([state = m_state, host, port]()
		{
			try
			{
				state->addresses = Resolve(host, port, 0);
			}
			catch (...)
			{
				state->addresses.clear();
			}

			state->isDone = true;
		}).detach();
}

bool AddressLookup::IsDone() const
{
	return m_state->isDone;
}

const std::vector<SocketAddress>& AddressLookup::GetAddresses() const
{
	THROW_OBJECT_STATE_ERROR_IF("Address lookup is not done yet", !IsDone());
	return m_state->addresses;
}

TcpSocket::TcpSocket(std::uintptr_t handle, std::shared_ptr<WinsockSession> session)
	:
	m_session(std::move(session)),
	m_handle(handle)
{
	if (!IsValid())
		return;

	u_long nonBlocking = 1;
	const BOOL noDelay = TRUE;

	if (ioctlsocket(static_cast<SOCKET>(m_handle), FIONBIO, &nonBlocking) != 0)
		Close(); // a blocking socket would stop the whole application
	else
		setsockopt(static_cast<SOCKET>(m_handle), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&noDelay), sizeof(noDelay));
}

TcpSocket::TcpSocket(TcpSocket&& other) noexcept
	:
	m_session(std::move(other.m_session)),
	m_handle(std::exchange(other.m_handle, invalidHandle))
{

}

TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept
{
	if (this != &other)
	{
		Close();
		m_session = std::move(other.m_session);
		m_handle = std::exchange(other.m_handle, invalidHandle);
	}

	return *this;
}

TcpSocket::~TcpSocket()
{
	Close();
}

TcpSocket TcpSocket::Listen(std::uint16_t port)
{
	const std::shared_ptr<WinsockSession> session = WinsockSession::Get();

	for (const int family : { AF_INET6, AF_INET })
	{
		TcpSocket result(static_cast<std::uintptr_t>(socket(family, SOCK_STREAM, IPPROTO_TCP)), session);

		if (!result.IsValid())
			continue;

		const SOCKET handle = static_cast<SOCKET>(result.m_handle);
		const BOOL isExclusive = TRUE;
		setsockopt(handle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&isExclusive), sizeof(isExclusive));

		sockaddr_storage address = {};
		int length = 0;

		if (family == AF_INET6)
		{
			const DWORD isOnlyIpv6 = 0;

			if (setsockopt(handle, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&isOnlyIpv6), sizeof(isOnlyIpv6)) != 0)
				continue;

			sockaddr_in6& native = reinterpret_cast<sockaddr_in6&>(address);
			native.sin6_family = AF_INET6;
			native.sin6_port = htons(port);
			length = sizeof(native);
		}
		else
		{
			sockaddr_in& native = reinterpret_cast<sockaddr_in&>(address);
			native.sin_family = AF_INET;
			native.sin_port = htons(port);
			length = sizeof(native);
		}

		if (bind(handle, reinterpret_cast<const sockaddr*>(&address), length) == 0 && listen(handle, SOMAXCONN) == 0)
			return result;

		// a taken port must not be taken for IPv4 alone
		if (WSAGetLastError() == WSAEADDRINUSE || WSAGetLastError() == WSAEACCES)
			break;
	}

	return {};
}

TcpSocket TcpSocket::StartConnect(const SocketAddress& address)
{
	TcpSocket result(static_cast<std::uintptr_t>(socket(GetNative(address)->sa_family, SOCK_STREAM, IPPROTO_TCP)), WinsockSession::Get());

	if (result.IsValid() && connect(static_cast<SOCKET>(result.m_handle), GetNative(address), address.length) != 0
		&& WSAGetLastError() != WSAEWOULDBLOCK)
		result.Close();

	return result;
}

TcpSocket TcpSocket::Accept(SocketAddress& address)
{
	address.length = static_cast<int>(address.storage.size());

	const SOCKET handle = accept(static_cast<SOCKET>(m_handle), reinterpret_cast<sockaddr*>(address.storage.data()), &address.length);

	if (handle == INVALID_SOCKET)
		return {};

	return TcpSocket(static_cast<std::uintptr_t>(handle), m_session);
}

SocketStatus TcpSocket::CheckConnect()
{
	if (!IsValid())
		return SocketStatus::Failed;

	const SOCKET handle = static_cast<SOCKET>(m_handle);

	fd_set writable;
	fd_set failed;
	FD_ZERO(&writable);
	FD_ZERO(&failed);
	FD_SET(handle, &writable);
	FD_SET(handle, &failed);

	const timeval noWait = {};

	if (select(0, nullptr, &writable, &failed, &noWait) == SOCKET_ERROR || FD_ISSET(handle, &failed))
		return SocketStatus::Failed;

	return FD_ISSET(handle, &writable) ? SocketStatus::Ok : SocketStatus::WouldBlock;
}

SocketResult TcpSocket::Send(std::span<const std::byte> data)
{
	const int size = static_cast<int>((std::min)(data.size(), std::size_t{ 1 } << 20));
	const int sent = send(static_cast<SOCKET>(m_handle), reinterpret_cast<const char*>(data.data()), size, 0);

	if (sent >= 0)
		return { SocketStatus::Ok, static_cast<std::size_t>(sent) };

	return { WSAGetLastError() == WSAEWOULDBLOCK ? SocketStatus::WouldBlock : SocketStatus::Failed, 0 };
}

SocketResult TcpSocket::Receive(std::span<std::byte> data)
{
	const int size = static_cast<int>((std::min)(data.size(), std::size_t{ 1 } << 20));
	const int received = recv(static_cast<SOCKET>(m_handle), reinterpret_cast<char*>(data.data()), size, 0);

	if (received > 0)
		return { SocketStatus::Ok, static_cast<std::size_t>(received) };

	if (received == 0)
		return { SocketStatus::Closed, 0 };

	return { WSAGetLastError() == WSAEWOULDBLOCK ? SocketStatus::WouldBlock : SocketStatus::Failed, 0 };
}

void TcpSocket::ShutdownSend()
{
	if (IsValid())
		shutdown(static_cast<SOCKET>(m_handle), SD_SEND);
}

void TcpSocket::Close()
{
	if (IsValid())
		closesocket(static_cast<SOCKET>(std::exchange(m_handle, invalidHandle)));
}

bool TcpSocket::IsValid() const
{
	return m_handle != invalidHandle;
}

std::uint16_t TcpSocket::GetLocalPort() const
{
	sockaddr_storage address = {};
	int length = sizeof(address);

	if (!IsValid() || getsockname(static_cast<SOCKET>(m_handle), reinterpret_cast<sockaddr*>(&address), &length) != 0)
		return 0;

	// the port is at the same place in both families
	return ntohs(reinterpret_cast<const sockaddr_in&>(address).sin_port);
}

UdpSocket::UdpSocket(UdpSocket&& other) noexcept
	:
	m_session(std::move(other.m_session)),
	m_handle(std::exchange(other.m_handle, invalidHandle)),
	m_isIpv6(other.m_isIpv6)
{

}

UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept
{
	if (this != &other)
	{
		Close();
		m_session = std::move(other.m_session);
		m_handle = std::exchange(other.m_handle, invalidHandle);
		m_isIpv6 = other.m_isIpv6;
	}

	return *this;
}

UdpSocket::~UdpSocket()
{
	Close();
}

UdpSocket UdpSocket::Open(std::uint16_t port)
{
	const std::shared_ptr<WinsockSession> session = WinsockSession::Get();

	for (const int family : { AF_INET6, AF_INET })
	{
		const SOCKET handle = socket(family, SOCK_DGRAM, IPPROTO_UDP);

		if (handle == INVALID_SOCKET)
			continue;

		UdpSocket result;
		result.m_session = session;
		result.m_handle = static_cast<std::uintptr_t>(handle);
		result.m_isIpv6 = family == AF_INET6;

		u_long nonBlocking = 1;

		// a blocking socket would stop the whole application
		if (ioctlsocket(handle, FIONBIO, &nonBlocking) != 0)
			continue;

		const BOOL isExclusive = TRUE;
		setsockopt(handle, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&isExclusive), sizeof(isExclusive));

		// bursts of a whole window would not fit into the default buffers
		const int bufferSize = 4 * 1024 * 1024;
		setsockopt(handle, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&bufferSize), sizeof(bufferSize));
		setsockopt(handle, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&bufferSize), sizeof(bufferSize));

		// otherwise ICMP answers to earlier sends turn into errors of receiving
		BOOL isReported = FALSE;
		DWORD returned = 0;
		WSAIoctl(handle, SIO_UDP_CONNRESET, &isReported, sizeof(isReported), nullptr, 0, &returned, nullptr, nullptr);

		sockaddr_storage address = {};
		int length = 0;

		if (family == AF_INET6)
		{
			const DWORD isOnlyIpv6 = 0;

			if (setsockopt(handle, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&isOnlyIpv6), sizeof(isOnlyIpv6)) != 0)
				continue;

			sockaddr_in6& native = reinterpret_cast<sockaddr_in6&>(address);
			native.sin6_family = AF_INET6;
			native.sin6_port = htons(port);
			length = sizeof(native);
		}
		else
		{
			sockaddr_in& native = reinterpret_cast<sockaddr_in&>(address);
			native.sin_family = AF_INET;
			native.sin_port = htons(port);
			length = sizeof(native);
		}

		if (bind(handle, reinterpret_cast<const sockaddr*>(&address), length) == 0)
			return result;

		// a taken port must not be taken for IPv4 alone
		if (WSAGetLastError() == WSAEADDRINUSE || WSAGetLastError() == WSAEACCES)
			break;
	}

	return {};
}

SocketStatus UdpSocket::Send(const SocketAddress& address, std::span<const std::byte> data)
{
	sockaddr_storage target = {};
	int length = address.length;
	std::memcpy(&target, address.storage.data(), static_cast<std::size_t>(length));

	// the dual stack socket takes IPv4 addresses only inside of IPv6 ones
	if (m_isIpv6 && target.ss_family == AF_INET)
	{
		sockaddr_in native;
		std::memcpy(&native, &target, sizeof(native));

		sockaddr_in6 mapped = {};
		mapped.sin6_family = AF_INET6;
		mapped.sin6_port = native.sin_port;
		mapped.sin6_addr.s6_addr[10] = 0xFF;
		mapped.sin6_addr.s6_addr[11] = 0xFF;
		std::memcpy(mapped.sin6_addr.s6_addr + 12, &native.sin_addr, sizeof(native.sin_addr));

		std::memcpy(&target, &mapped, sizeof(mapped));
		length = sizeof(mapped);
	}

	const int sent = sendto(static_cast<SOCKET>(m_handle), reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()), 0,
		reinterpret_cast<const sockaddr*>(&target), length);

	if (sent >= 0)
		return SocketStatus::Ok;

	return WSAGetLastError() == WSAEWOULDBLOCK ? SocketStatus::WouldBlock : SocketStatus::Failed;
}

SocketResult UdpSocket::Receive(std::span<std::byte> data, SocketAddress& address)
{
	address.storage = {};
	address.length = static_cast<int>(address.storage.size());

	const int received = recvfrom(static_cast<SOCKET>(m_handle), reinterpret_cast<char*>(data.data()), static_cast<int>(data.size()), 0,
		reinterpret_cast<sockaddr*>(address.storage.data()), &address.length);

	if (received < 0)
		return { WSAGetLastError() == WSAEWOULDBLOCK ? SocketStatus::WouldBlock : SocketStatus::Failed, 0 };

	Normalize(address);

	return { SocketStatus::Ok, static_cast<std::size_t>(received) };
}

void UdpSocket::Close()
{
	if (IsValid())
		closesocket(static_cast<SOCKET>(std::exchange(m_handle, invalidHandle)));
}

bool UdpSocket::CanReach(const SocketAddress& address) const
{
	return m_isIpv6 || GetNative(address)->sa_family == AF_INET;
}

bool UdpSocket::IsValid() const
{
	return m_handle != invalidHandle;
}

std::uint16_t UdpSocket::GetLocalPort() const
{
	sockaddr_storage address = {};
	int length = sizeof(address);

	if (!IsValid() || getsockname(static_cast<SOCKET>(m_handle), reinterpret_cast<sockaddr*>(&address), &length) != 0)
		return 0;

	// the port is at the same place in both families
	return ntohs(reinterpret_cast<const sockaddr_in&>(address).sin_port);
}
