#pragma once
#include "Networking/NetworkServer.h"
#include "Networking/Socket/SocketEndpoint.h"

class SocketServer : public SocketEndpoint<NetworkServer>
{
public:
	explicit SocketServer(const NetworkOptions& options);
	SocketServer(const SocketServer&) = delete;
	SocketServer& operator=(const SocketServer&) = delete;
	SocketServer(SocketServer&&) = delete;
	SocketServer& operator=(SocketServer&&) = delete;

public:
	virtual std::uint16_t GetPort() const override;

private:
	static std::unique_ptr<NetworkTransport> CreateListening(const NetworkOptions& options);
};
