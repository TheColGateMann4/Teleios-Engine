#pragma once
#include "Networking/NetworkEndpoint.h"

// has at most one connection, to a server
class NetworkClient : public NetworkEndpoint
{
public:
	NetworkClient() = default;
	NetworkClient(const NetworkClient&) = delete;
	NetworkClient& operator=(const NetworkClient&) = delete;
	NetworkClient(NetworkClient&&) = delete;
	NetworkClient& operator=(NetworkClient&&) = delete;

public:
	static std::unique_ptr<NetworkClient> Create(const NetworkOptions& options = {});

public:
	// returns at once. Ends in the connected handler or, on failure, in the disconnected handler
	// throws unless disconnected
	virtual ConnectionId Connect(const std::string& host, std::uint16_t port) = 0;
	virtual NetworkClientState GetState() const = 0;
	virtual NetworkRole GetRole() const override final { return NetworkRole::Client; }
	virtual ConnectionId GetConnection() const = 0; // of the last Connect

public: // the same as in NetworkEndpoint, for the server
	using NetworkEndpoint::Send;
	using NetworkEndpoint::SendRequest;
	using NetworkEndpoint::Disconnect;
	using NetworkEndpoint::GetStatistics;
	using NetworkEndpoint::GetAddress;

	template<NetworkPacket T>
	void Send(const T& packet, NetworkDelivery delivery = NetworkDelivery::Reliable)
	{
		Send(GetConnection(), packet, delivery);
	}

	template<NetworkPacket TConfirmation, NetworkPacket TRequest>
	void SendRequest(const TRequest& request, std::function<void(const NetworkResult<TConfirmation>&)> callback, float timeout = 10.0f)
	{
		SendRequest<TConfirmation>(GetConnection(), request, std::move(callback), timeout);
	}

	void Disconnect(const std::string& text = {}) { Disconnect(GetConnection(), text); }
	NetworkStatistics GetStatistics() const { return GetStatistics(GetConnection()); }
	std::string GetAddress() const { return GetAddress(GetConnection()); }
};
