#pragma once
#include "Networking/Socket/MessageLayer.h"

#include <algorithm>
#include <limits>

// for what listens: without a key pair of the application it makes its own
inline NetworkOptions WithKeyPair(NetworkOptions options)
{
	if (!options.GetKeyPair())
		options.SetKeyPair(NetworkKeyPair::Generate());

	return options;
}

// for what connects to a server
inline bool CanConnect(const NetworkOptions& options)
{
	return options.GetServerKey() || options.AreUnknownServersAllowed();
}

// how many connections may wait for their admission without taking the places of players
inline constexpr std::uint32_t maxWaitingConnections = 16;

// what the transport of an endpoint gets: room for the waiting ones and for the messages of the admission
inline NetworkOptions WithAdmissionRoom(NetworkOptions options)
{
	const std::uint32_t connections = options.GetMaxConnections();
	options.SetMaxConnections(connections + (std::min)(maxWaitingConnections, (std::numeric_limits<std::uint32_t>::max)() - connections));
	options.SetMaxMessageSize((std::max)(options.GetMaxMessageSize(), NetworkOptions::maxCredentialsSize));

	return options;
}

// implements NetworkEndpoint for the interfaces derived from it
template<typename TInterface>
class SocketEndpoint : public TInterface
{
public:
	SocketEndpoint(const NetworkOptions& options, std::unique_ptr<NetworkTransport> transport, bool isClient)
		:
		m_layer(std::make_shared<MessageLayer>(std::move(transport), options, isClient))
	{

	}

	SocketEndpoint(const SocketEndpoint&) = delete;
	SocketEndpoint& operator=(const SocketEndpoint&) = delete;
	SocketEndpoint(SocketEndpoint&&) = delete;
	SocketEndpoint& operator=(SocketEndpoint&&) = delete;

public:
	virtual void Update(float deltaTime) override { m_layer->Update(deltaTime); }
	virtual void Flush() override { m_layer->Flush(); }
	virtual void SetConnectedHandler(NetworkEndpoint::ConnectedHandler handler) override { m_layer->SetConnectedHandler(std::move(handler)); }
	virtual void SetDisconnectedHandler(NetworkEndpoint::DisconnectedHandler handler) override { m_layer->SetDisconnectedHandler(std::move(handler)); }
	virtual void Disconnect(ConnectionId connection, const std::string& text) override { m_layer->Disconnect(connection, text); }
	virtual const std::vector<ConnectionId>& GetConnections() const override { return m_layer->GetConnections(); }
	virtual MachineId GetMachineId() const override { return m_layer->GetMachineId(); }
	virtual MachineId GetMachineId(ConnectionId connection) const override { return m_layer->GetMachineId(connection); }
	virtual NetworkStatistics GetStatistics(ConnectionId connection) const override { return m_layer->GetStatistics(connection); }
	virtual std::string GetAddress(ConnectionId connection) const override { return m_layer->GetAddress(connection); }
	virtual std::size_t GetMaxUnreliableSize() const override { return m_layer->GetMaxUnreliableSize(); }

protected:
	virtual void SendBytes(ConnectionId connection, std::uint16_t packetId, std::span<const std::byte> body, NetworkDelivery delivery) override
	{
		m_layer->Send(connection, packetId, body, delivery);
	}

	virtual void BroadcastBytes(std::uint16_t packetId, std::span<const std::byte> body, NetworkDelivery delivery, ConnectionId except) override
	{
		m_layer->Broadcast(packetId, body, delivery, except);
	}

	virtual void SendRequestBytes(ConnectionId connection, std::uint16_t packetId, std::span<const std::byte> body,
		std::uint16_t confirmationId, typename TInterface::ResponseFunction function, float timeout) override
	{
		m_layer->SendRequest(connection, packetId, body, confirmationId, std::move(function), timeout);
	}

	virtual void SetIndicationFunction(std::uint16_t packetId, typename TInterface::IndicationFunction function) override
	{
		m_layer->SetIndicationFunction(packetId, std::move(function));
	}

	virtual void SetRequestFunction(std::uint16_t packetId, typename TInterface::RequestFunction function) override
	{
		m_layer->SetRequestFunction(packetId, std::move(function));
	}

	virtual void FailConnection(ConnectionId connection, const std::string& text) override { m_layer->Fail(connection, text); }

protected:
	std::shared_ptr<MessageLayer> m_layer;
};
