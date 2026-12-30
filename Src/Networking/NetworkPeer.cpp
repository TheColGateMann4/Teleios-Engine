#include "NetworkPeer.h"
#include "Networking/Socket/SocketPeer.h"

std::unique_ptr<NetworkPeer> NetworkPeer::Create(const NetworkOptions& options)
{
	return std::make_unique<SocketPeer>(options);
}
