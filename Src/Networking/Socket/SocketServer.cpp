#include "SocketServer.h"

SocketServer::SocketServer(const NetworkOptions& options)
	:
	SocketEndpoint(options, CreateListening(options), false)
{

}

std::uint16_t SocketServer::GetPort() const
{
	return m_layer->GetPort();
}

std::unique_ptr<NetworkTransport> SocketServer::CreateListening(const NetworkOptions& options)
{
	std::unique_ptr<NetworkTransport> transport = NetworkTransport::Create(options);
	transport->Listen(options.GetListenPort());

	return transport;
}
