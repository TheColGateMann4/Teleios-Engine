#include "NetworkClient.h"
#include "Networking/Socket/SocketClient.h"

std::unique_ptr<NetworkClient> NetworkClient::Create(const NetworkOptions& options)
{
	return std::make_unique<SocketClient>(options);
}
