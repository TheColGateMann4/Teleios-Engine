#pragma once
#include "Networking/NetworkClient.h"
#include "Networking/Socket/SocketEndpoint.h"

class SocketClient : public SocketEndpoint<NetworkClient>
{
public:
	explicit SocketClient(const NetworkOptions& options);
	SocketClient(const SocketClient&) = delete;
	SocketClient& operator=(const SocketClient&) = delete;
	SocketClient(SocketClient&&) = delete;
	SocketClient& operator=(SocketClient&&) = delete;

public:
	virtual ConnectionId Connect(const std::string& host, std::uint16_t port) override;
	virtual NetworkClientState GetState() const override;
	virtual ConnectionId GetConnection() const override;

private:
	ConnectionId m_connection;
	bool m_canConnect = false; // there is a server key, or unknown servers are allowed
};
