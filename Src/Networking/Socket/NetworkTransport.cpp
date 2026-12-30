#include "NetworkTransport.h"
#include "TcpTransport.h"
#include "UdpTransport.h"

std::unique_ptr<NetworkTransport> NetworkTransport::Create(const NetworkOptions& options)
{
	if (options.GetProtocol() == NetworkProtocol::Udp)
		return std::make_unique<UdpTransport>(options);

	return std::make_unique<TcpTransport>(options);
}
