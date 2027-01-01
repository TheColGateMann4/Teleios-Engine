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
	virtual const NetworkPublicKey& GetPublicKey() const override;
	virtual void SetAdmissionHandler(AdmissionHandler handler) override;

private:
	// so the transport and the server get the same key pair
	struct HasKeyPair {};
	SocketServer(const NetworkOptions& options, HasKeyPair);

	static std::unique_ptr<NetworkTransport> CreateListening(const NetworkOptions& options);

private:
	NetworkPublicKey m_publicKey;
};
