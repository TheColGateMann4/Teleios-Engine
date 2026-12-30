#pragma once
#include "Networking/NetworkEndpoint.h"
#include "Networking/Socket/NetworkTransport.h"

#include <deque>
#include <set>

// requests, handlers and dispatch on top of a transport, shared by all endpoints
// what the transport reports is queued first, so handlers are free to call everything but Update
class MessageLayer : public NetworkTransportListener, public NetworkResponderTarget, public std::enable_shared_from_this<MessageLayer>
{
public:
	MessageLayer(std::unique_ptr<NetworkTransport> transport, std::size_t maxMessageSize, bool isClient);
	MessageLayer(const MessageLayer&) = delete;
	MessageLayer& operator=(const MessageLayer&) = delete;
	MessageLayer(MessageLayer&&) = delete;
	MessageLayer& operator=(MessageLayer&&) = delete;

public:
	void Update(float deltaTime);
	void Flush();

	ConnectionId Connect(const std::string& host, std::uint16_t port);
	void Disconnect(ConnectionId connection, const std::string& text);
	std::uint16_t GetPort() const;

public: // for endpoints built on the layer
	// of a connection which the transport opened by other means than Connect
	void AddConnection(ConnectionId connection, MachineId machine);
	// ends it with a disconnected handler in the next update, also if it is not established yet
	void Close(ConnectionId connection, DisconnectReason reason, const std::string& text);
	void Discard(ConnectionId connection); // without telling the application
	void Fail(ConnectionId connection, const std::string& text); // protocol error of the other side
	void SetMachineId(MachineId machine);
	std::vector<ConnectionId> GetAllConnections() const; // also those which are still connecting

	void Send(ConnectionId connection, std::uint16_t packetId, std::span<const std::byte> body, NetworkDelivery delivery);
	void Broadcast(std::uint16_t packetId, std::span<const std::byte> body, NetworkDelivery delivery, ConnectionId except);
	void SendRequest(ConnectionId connection, std::uint16_t packetId, std::span<const std::byte> body, std::uint16_t confirmationId,
		std::function<bool(NetworkRequestStatus, std::span<const std::byte>, std::uint32_t, const std::string&)> function, float timeout);

	void SetIndicationFunction(std::uint16_t packetId, std::function<bool(ConnectionId, std::span<const std::byte>)> function);
	void SetRequestFunction(std::uint16_t packetId, std::function<bool(ConnectionId, std::span<const std::byte>, NetworkResponder&)> function);
	void SetConnectedHandler(NetworkEndpoint::ConnectedHandler handler);
	void SetDisconnectedHandler(NetworkEndpoint::DisconnectedHandler handler);

	const std::vector<ConnectionId>& GetConnections() const;
	bool HasConnection(ConnectionId connection) const; // also one which is still connecting
	bool IsEstablished(ConnectionId connection) const;
	MachineId GetMachineId() const;
	MachineId GetMachineId(ConnectionId connection) const;
	NetworkStatistics GetStatistics(ConnectionId connection) const;
	std::string GetAddress(ConnectionId connection) const;
	std::size_t GetMaxUnreliableSize() const;

public: // NetworkTransportListener
	virtual void OnConnected(ConnectionId connection, MachineId localMachine, MachineId remoteMachine) override;
	virtual void OnMessage(ConnectionId connection, std::vector<std::byte> message) override;
	virtual void OnDisconnected(ConnectionId connection, DisconnectReason reason, const std::string& text) override;

public: // NetworkResponderTarget
	virtual void Confirm(ConnectionId connection, std::uint32_t requestId, std::uint16_t packetId, std::span<const std::byte> body) override;
	virtual void Reject(ConnectionId connection, std::uint32_t requestId, std::uint16_t requestPacketId, std::uint32_t code, std::string_view text) override;

private:
	using IndicationFunction = std::function<bool(ConnectionId, std::span<const std::byte>)>;
	using RequestFunction = std::function<bool(ConnectionId, std::span<const std::byte>, NetworkResponder&)>;
	using ResponseFunction = std::function<bool(NetworkRequestStatus, std::span<const std::byte>, std::uint32_t, const std::string&)>;

	struct ConnectionData
	{
		bool isEstablished = false;
		MachineId machineId;
		std::set<std::uint32_t> unansweredRequests; // of the other side
	};

	// keeps the machine of an ended connection known, also when an exception passes
	class EndedScope
	{
	public:
		EndedScope(MessageLayer& layer, ConnectionId connection, MachineId machine)
			:
			m_layer(layer)
		{
			m_layer.m_endedConnection = connection;
			m_layer.m_endedMachine = machine;
		}
		EndedScope(const EndedScope&) = delete;
		EndedScope& operator=(const EndedScope&) = delete;
		~EndedScope() { m_layer.m_endedConnection = {}; }

	private:
		MessageLayer& m_layer;
	};

	struct PendingRequest
	{
		ConnectionId connection;
		std::uint16_t confirmationId = 0;
		ResponseFunction function;
		double deadline = 0.0;
	};

	// each one leads to at most one call of the application, so an exception loses nothing else
	struct Event
	{
		enum class Type
		{
			Connected,
			Message,
			TransportDisconnected,
			RequestEnded,
			Disconnected
		};

		Type type = Type::Message;
		ConnectionId connection;
		MachineId localMachine;
		MachineId remoteMachine; // of disconnected ones
		std::vector<std::byte> message;
		DisconnectReason reason = DisconnectReason::LocalRequest;
		std::string text;
		NetworkRequestStatus status = NetworkRequestStatus::ConnectionLost;
		ResponseFunction function;
	};

private:
	void DispatchEvents();
	void DispatchEvent(Event& event);
	void DispatchMessage(ConnectionId connection, std::span<const std::byte> message);
	void DispatchRequest(ConnectionId connection, std::uint16_t packetId, std::uint32_t requestId, std::span<const std::byte> body);
	void DispatchResponse(ConnectionId connection, NetworkMessageType type, std::uint16_t packetId, std::uint32_t requestId, std::span<const std::byte> body);
	void ExpireRequests();

	// removes the connection and returns what the application has to be told
	std::vector<Event> Remove(ConnectionId connection, DisconnectReason reason, const std::string& text);

	void SendMessageData(ConnectionId connection, NetworkMessageType type, std::uint16_t packetId, std::uint32_t requestId,
		std::span<const std::byte> body, NetworkDelivery delivery);
	void CheckSize(std::size_t bodySize, NetworkDelivery delivery) const;

private:
	std::unique_ptr<NetworkTransport> m_transport;
	std::size_t m_maxMessageSize = 0;
	bool m_isClient = false;
	bool m_isUpdating = false;
	double m_time = 0.0;
	MachineId m_machineId;
	// while its disconnected handler runs
	ConnectionId m_endedConnection;
	MachineId m_endedMachine;

	std::map<ConnectionId, ConnectionData> m_connections;
	std::vector<ConnectionId> m_establishedConnections;
	std::map<std::uint32_t, PendingRequest> m_requests;
	std::uint32_t m_lastRequestId = 0;
	std::deque<Event> m_events;
	std::size_t m_eventsToDispatch = 0;

	// shared, so a handler can replace itself while it runs
	std::map<std::uint16_t, std::shared_ptr<const IndicationFunction>> m_indicationFunctions;
	std::map<std::uint16_t, std::shared_ptr<const RequestFunction>> m_requestFunctions;
	std::shared_ptr<const NetworkEndpoint::ConnectedHandler> m_connectedHandler;
	std::shared_ptr<const NetworkEndpoint::DisconnectedHandler> m_disconnectedHandler;
};
