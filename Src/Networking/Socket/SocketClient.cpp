#include "SocketClient.h"
#include "Macros/ErrorMacros.h"

SocketClient::SocketClient(const NetworkOptions& options)
	:
	SocketEndpoint(options, NetworkTransport::Create(options), true)
{

}

ConnectionId SocketClient::Connect(const std::string& host, std::uint16_t port)
{
	THROW_OBJECT_STATE_ERROR_IF("Network client is already connected or connecting", GetState() != NetworkClientState::Disconnected);

	m_connection = m_layer->Connect(host, port);
	return m_connection;
}

NetworkClientState SocketClient::GetState() const
{
	if (!m_layer->HasConnection(m_connection))
		return NetworkClientState::Disconnected;

	return m_layer->IsEstablished(m_connection) ? NetworkClientState::Connected : NetworkClientState::Connecting;
}

ConnectionId SocketClient::GetConnection() const
{
	return m_connection;
}
