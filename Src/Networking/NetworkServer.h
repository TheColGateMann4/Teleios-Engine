#pragma once
#include "Networking/NetworkEndpoint.h"

class NetworkServer : public NetworkEndpoint
{
public:
	NetworkServer() = default;
	NetworkServer(const NetworkServer&) = delete;
	NetworkServer& operator=(const NetworkServer&) = delete;
	NetworkServer(NetworkServer&&) = delete;
	NetworkServer& operator=(NetworkServer&&) = delete;

public:
	// listens at once, throws if the port is taken
	static std::unique_ptr<NetworkServer> Create(const NetworkOptions& options = {});

public:
	virtual std::uint16_t GetPort() const = 0;
	virtual const NetworkPublicKey& GetPublicKey() const = 0; // which clients need, see NetworkOptions::SetServerKey
	virtual NetworkRole GetRole() const override final { return NetworkRole::Server; }

	// decides who gets in, before the connected handler runs. Without one everyone does, an empty one removes it
	// who is waiting is not in GetConnections and times out after GetTimeout of the options
	virtual void SetAdmissionHandler(AdmissionHandler handler) = 0;
};
