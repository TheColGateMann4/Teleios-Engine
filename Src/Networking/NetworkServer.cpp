#include "NetworkServer.h"
#include "Networking/Socket/SocketServer.h"

std::unique_ptr<NetworkServer> NetworkServer::Create(const NetworkOptions& options)
{
	return std::make_unique<SocketServer>(options);
}
