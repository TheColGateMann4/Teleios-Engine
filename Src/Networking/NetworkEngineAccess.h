#pragma once
#include "Networking/NetworkEndpoint.h"

// lets engine modules use the reserved packet ids of an endpoint. Not for applications
class NetworkEngineAccess
{
public:
	using Handler = std::function<bool(ConnectionId, std::span<const std::byte>)>;

public:
	// one module per endpoint, false if it already has one
	static bool Claim(NetworkEndpoint& endpoint)
	{
		if (endpoint.m_hasEngineModule)
			return false;

		endpoint.m_hasEngineModule = true;
		return true;
	}

	static void Release(NetworkEndpoint& endpoint) { endpoint.m_hasEngineModule = false; }

	// never repeats for one endpoint, also across modules which follow each other
	static std::uint32_t GetNextNumber(NetworkEndpoint& endpoint)
	{
		if (++endpoint.m_lastModuleNumber == 0)
			++endpoint.m_lastModuleNumber;

		return endpoint.m_lastModuleNumber;
	}

	static void Send(NetworkEndpoint& endpoint, ConnectionId connection, std::uint16_t packetId, std::span<const std::byte> body, NetworkDelivery delivery)
	{
		endpoint.SendBytes(connection, packetId, body, delivery);
	}

	// returning false from the handler closes the connection, an empty one removes it
	static void SetHandler(NetworkEndpoint& endpoint, std::uint16_t packetId, Handler handler)
	{
		endpoint.SetIndicationFunction(packetId, std::move(handler));
	}

	// closes the connection with ProtocolError and a reason
	static void Fail(NetworkEndpoint& endpoint, ConnectionId connection, const std::string& text)
	{
		endpoint.FailConnection(connection, text);
	}
};
