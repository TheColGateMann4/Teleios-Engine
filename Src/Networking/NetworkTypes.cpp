#include "NetworkTypes.h"
#include "Macros/ErrorMacros.h"

std::uint16_t NetworkOptions::GetListenPort() const
{
	return m_listenPort;
}

NetworkProtocol NetworkOptions::GetProtocol() const
{
	return m_protocol;
}

std::uint32_t NetworkOptions::GetMaxConnections() const
{
	return m_maxConnections;
}

std::uint32_t NetworkOptions::GetApplicationVersion() const
{
	return m_applicationVersion;
}

float NetworkOptions::GetTimeout() const
{
	return m_timeout;
}

float NetworkOptions::GetHeartbeatInterval() const
{
	return m_heartbeatInterval;
}

std::size_t NetworkOptions::GetMaxMessageSize() const
{
	return m_maxMessageSize;
}

std::size_t NetworkOptions::GetMaxQueuedBytes() const
{
	return m_maxQueuedBytes;
}

const NetworkSimulation& NetworkOptions::GetSimulation() const
{
	return m_simulation;
}

void NetworkOptions::SetListenPort(std::uint16_t port)
{
	m_listenPort = port;
}

void NetworkOptions::SetProtocol(NetworkProtocol protocol)
{
	m_protocol = protocol;
}

void NetworkOptions::SetMaxConnections(std::uint32_t maxConnections)
{
	m_maxConnections = maxConnections;
}

void NetworkOptions::SetApplicationVersion(std::uint32_t version)
{
	m_applicationVersion = version;
}

void NetworkOptions::SetTimeout(float timeout)
{
	THROW_INTERNAL_ERROR_IF("Network timeout has to be positive", !(timeout > 0.0f));
	m_timeout = timeout;
}

void NetworkOptions::SetHeartbeatInterval(float interval)
{
	THROW_INTERNAL_ERROR_IF("Network heartbeat interval has to be positive", !(interval > 0.0f));
	m_heartbeatInterval = interval;
}

void NetworkOptions::SetMaxMessageSize(std::size_t size)
{
	THROW_INTERNAL_ERROR_IF("Max network message size is too large", size > 64 * 1024 * 1024);
	m_maxMessageSize = size;
}

void NetworkOptions::SetMaxQueuedBytes(std::size_t size)
{
	m_maxQueuedBytes = size;
}

void NetworkOptions::SetSimulation(const NetworkSimulation& simulation)
{
	m_simulation = simulation;
}

bool NetworkOptions::IsIntroducerOnly() const
{
	return m_isIntroducerOnly;
}

void NetworkOptions::SetIntroducerOnly(bool isIntroducerOnly)
{
	m_isIntroducerOnly = isIntroducerOnly;
}

const std::optional<NetworkKeyPair>& NetworkOptions::GetKeyPair() const
{
	return m_keyPair;
}

const std::optional<NetworkPublicKey>& NetworkOptions::GetServerKey() const
{
	return m_serverKey;
}

bool NetworkOptions::AreUnknownServersAllowed() const
{
	return m_areUnknownServersAllowed;
}

void NetworkOptions::SetKeyPair(const NetworkKeyPair& keyPair)
{
	m_keyPair = keyPair;
}

void NetworkOptions::SetServerKey(const NetworkPublicKey& key)
{
	m_serverKey = key;
}

void NetworkOptions::SetUnknownServersAllowed(bool areAllowed)
{
	m_areUnknownServersAllowed = areAllowed;
}

const std::vector<std::byte>& NetworkOptions::GetCredentials() const
{
	return m_credentials;
}

void NetworkOptions::SetCredentials(std::span<const std::byte> credentials)
{
	THROW_INTERNAL_ERROR_IF("Network credentials are too large", credentials.size() > maxCredentialsSize);
	m_credentials.assign(credentials.begin(), credentials.end());
}
