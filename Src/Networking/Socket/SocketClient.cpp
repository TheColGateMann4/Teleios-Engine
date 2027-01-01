#include "SocketClient.h"
#include "Macros/ErrorMacros.h"

SocketClient::SocketClient(const NetworkOptions& options)
	:
	SocketEndpoint(options, NetworkTransport::Create(WithAdmissionRoom(options)), true),
	m_canConnect(CanConnect(options))
{

}

ConnectionId SocketClient::Connect(const std::string& host, std::uint16_t port)
{
	THROW_OBJECT_STATE_ERROR_IF("Network client is already connected or connecting", GetState() != NetworkClientState::Disconnected);
	THROW_OBJECT_STATE_ERROR_IF("Connecting needs the key of the server, or unknown servers have to be allowed", !m_canConnect);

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
