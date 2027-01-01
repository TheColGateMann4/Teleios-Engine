#include "SocketServer.h"

SocketServer::SocketServer(const NetworkOptions& options)
	:
	SocketServer(WithKeyPair(options), HasKeyPair{})
{

}

SocketServer::SocketServer(const NetworkOptions& options, HasKeyPair)
	:
	SocketEndpoint(options, CreateListening(options), false),
	m_publicKey(options.GetKeyPair()->GetPublicKey())
{

}

std::uint16_t SocketServer::GetPort() const
{
	return m_layer->GetPort();
}

const NetworkPublicKey& SocketServer::GetPublicKey() const
{
	return m_publicKey;
}

void SocketServer::SetAdmissionHandler(AdmissionHandler handler)
{
	m_layer->SetAdmissionHandler(std::move(handler));
}

std::unique_ptr<NetworkTransport> SocketServer::CreateListening(const NetworkOptions& options)
{
	std::unique_ptr<NetworkTransport> transport = NetworkTransport::Create(WithAdmissionRoom(options));
	transport->Listen(options.GetListenPort());

	return transport;
}
