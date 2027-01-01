#pragma once
#include "Networking/NetworkTypes.h"
#include "Networking/PacketReader.h"
#include "Networking/PacketWriter.h"

// a message: an id below firstReservedPacketId and its content
template<typename T>
concept NetworkPacket = std::default_initializable<T> && requires(const T constPacket, T packet, PacketWriter& writer, PacketReader& reader)
{
	{ T::packetId } -> std::convertible_to<std::uint16_t>;
	constPacket.Write(writer);
	packet.Read(reader);
};

template<NetworkPacket T>
struct NetworkResult
{
	NetworkRequestStatus status = NetworkRequestStatus::ConnectionLost;
	T value{}; // only if confirmed
	std::uint32_t rejectionCode = 0;
	std::string text; // why it was rejected

	bool IsConfirmed() const { return status == NetworkRequestStatus::Confirmed; }
};

// where a responder sends its answer, implemented by the engine
class NetworkResponderTarget
{
public:
	virtual ~NetworkResponderTarget() = default;

	virtual void Confirm(ConnectionId connection, std::uint32_t requestId, std::uint16_t packetId, std::span<const std::byte> body) = 0;
	virtual void Reject(ConnectionId connection, std::uint32_t requestId, std::uint16_t requestPacketId, std::uint32_t code, std::string_view text) = 0;
};

// answers one request, at once or later. Destroyed without an answer it rejects with NotAnswered
// safe to use after the connection or the endpoint is gone
class NetworkResponder
{
public:
	NetworkResponder() = default;
	NetworkResponder(std::weak_ptr<NetworkResponderTarget> target, ConnectionId connection, std::uint32_t requestId, std::uint16_t requestPacketId);
	NetworkResponder(const NetworkResponder&) = delete;
	NetworkResponder& operator=(const NetworkResponder&) = delete;
	NetworkResponder(NetworkResponder&& other) noexcept;
	NetworkResponder& operator=(NetworkResponder&& other) noexcept;
	~NetworkResponder();

public: // exactly one of them, once
	template<NetworkPacket T>
	void Confirm(const T& packet)
	{
		static_assert(T::packetId < firstReservedPacketId, "packet id is reserved for the engine");

		PacketWriter writer;
		packet.Write(writer);
		ConfirmBytes(T::packetId, writer.GetData());
	}

	void Reject(std::uint32_t code, const std::string& text = {});

	bool CanAnswer() const;
	ConnectionId GetConnection() const;

private:
	void ConfirmBytes(std::uint16_t packetId, std::span<const std::byte> body);
	void Abandon() noexcept;

private:
	std::weak_ptr<NetworkResponderTarget> m_target;
	ConnectionId m_connection;
	std::uint32_t m_requestId = 0;
	std::uint16_t m_requestPacketId = 0;
	bool m_canAnswer = false;
};

// where an admission sends its answer, implemented by the engine
class NetworkAdmissionTarget
{
public:
	virtual ~NetworkAdmissionTarget() = default;

	virtual bool IsAwaitingAdmission(ConnectionId connection) const = 0;
	virtual void Accept(ConnectionId connection) = 0;
	virtual void Refuse(ConnectionId connection, std::string_view text) = 0;
};

// a client or joining peer which waits to be let in, answered at once or later. Destroyed without an answer it refuses
// safe to use after the connection or the endpoint is gone
class NetworkAdmission
{
public:
	NetworkAdmission() = default;
	NetworkAdmission(std::weak_ptr<NetworkAdmissionTarget> target, ConnectionId connection, std::string address, std::vector<std::byte> credentials);
	NetworkAdmission(const NetworkAdmission&) = delete;
	NetworkAdmission& operator=(const NetworkAdmission&) = delete;
	NetworkAdmission(NetworkAdmission&& other) noexcept;
	NetworkAdmission& operator=(NetworkAdmission&& other) noexcept;
	~NetworkAdmission();

public: // exactly one of them, once. They do nothing if the connection is gone
	// the connected handler runs inside of an Update. A full server still refuses with ServerFull
	void Accept();
	// ends with DisconnectReason::Refused and the text there, of which 256 bytes are sent
	void Refuse(const std::string& text = {});

	bool CanAnswer() const; // not answered yet and still waiting
	ConnectionId GetConnection() const;
	const std::string& GetAddress() const;
	std::span<const std::byte> GetCredentials() const; // from someone else's machine, check them

private:
	void Abandon() noexcept;

private:
	std::weak_ptr<NetworkAdmissionTarget> m_target;
	ConnectionId m_connection;
	std::string m_address;
	std::vector<std::byte> m_credentials;
	bool m_canAnswer = false;
};

// base of servers, clients and peers
// all methods have to be called from one thread, and all handlers run inside Update
// handlers may send, request, disconnect and set handlers, but must not call Update or destroy the endpoint
// when the endpoint is destroyed, no handlers or callbacks are called
class NetworkEndpoint
{
public:
	using ConnectedHandler = std::function<void(ConnectionId)>;
	using DisconnectedHandler = std::function<void(ConnectionId, DisconnectReason, const std::string&)>;
	using AdmissionHandler = std::function<void(NetworkAdmission)>; // of servers and hosts

public:
	NetworkEndpoint() = default;
	NetworkEndpoint(const NetworkEndpoint&) = delete;
	NetworkEndpoint& operator=(const NetworkEndpoint&) = delete;
	virtual ~NetworkEndpoint() = default;

public:
	virtual void Update(float deltaTime) = 0; // once per frame
	virtual void Flush() = 0; // sends what is queued now, otherwise the next Update does
	virtual NetworkRole GetRole() const = 0;

public: // messages. Sending to a connection which is not established does nothing
	template<NetworkPacket T>
	void Send(ConnectionId connection, const T& packet, NetworkDelivery delivery = NetworkDelivery::Reliable)
	{
		static_assert(T::packetId < firstReservedPacketId, "packet id is reserved for the engine");

		PacketWriter writer;
		packet.Write(writer);
		SendBytes(connection, T::packetId, writer.GetData(), delivery);
	}

	template<NetworkPacket T>
	void Broadcast(const T& packet, NetworkDelivery delivery = NetworkDelivery::Reliable, ConnectionId except = {})
	{
		static_assert(T::packetId < firstReservedPacketId, "packet id is reserved for the engine");

		PacketWriter writer;
		packet.Write(writer);
		BroadcastBytes(T::packetId, writer.GetData(), delivery, except);
	}

	// every request ends in exactly one call of the callback
	template<NetworkPacket TConfirmation, NetworkPacket TRequest>
	void SendRequest(ConnectionId connection, const TRequest& request, std::function<void(const NetworkResult<TConfirmation>&)> callback, float timeout = 10.0f)
	{
		static_assert(TRequest::packetId < firstReservedPacketId, "packet id is reserved for the engine");
		static_assert(TConfirmation::packetId < firstReservedPacketId, "packet id is reserved for the engine");

		PacketWriter writer;
		request.Write(writer);

		SendRequestBytes(connection, TRequest::packetId, writer.GetData(), TConfirmation::packetId,
			[callback = std::move(callback)](NetworkRequestStatus status, std::span<const std::byte> body, std::uint32_t code, const std::string& text)
			{
				NetworkResult<TConfirmation> result;
				result.status = status;
				result.rejectionCode = code;
				result.text = text;

				if (status == NetworkRequestStatus::Confirmed && !ReadPacket(body, result.value))
					return false;

				if (callback)
					callback(result);

				return true;
			}, timeout);
	}

public: // handlers, an empty one removes the current one
	template<NetworkPacket T>
	void SetIndicationHandler(std::function<void(ConnectionId, const T&)> handler)
	{
		static_assert(T::packetId < firstReservedPacketId, "packet id is reserved for the engine");

		IndicationFunction function;

		if (handler)
			function = [handler = std::move(handler)](ConnectionId connection, std::span<const std::byte> body)
				{
					T packet{};

					if (!ReadPacket(body, packet))
						return false;

					handler(connection, packet);
					return true;
				};

		SetIndicationFunction(T::packetId, std::move(function));
	}

	template<NetworkPacket T>
	void SetRequestHandler(std::function<void(ConnectionId, const T&, NetworkResponder)> handler)
	{
		static_assert(T::packetId < firstReservedPacketId, "packet id is reserved for the engine");

		RequestFunction function;

		if (handler)
			function = [handler = std::move(handler)](ConnectionId connection, std::span<const std::byte> body, NetworkResponder& responder)
				{
					T packet{};

					if (!ReadPacket(body, packet))
						return false;

					handler(connection, packet, std::move(responder));
					return true;
				};

		SetRequestFunction(T::packetId, std::move(function));
	}

	virtual void SetConnectedHandler(ConnectedHandler handler) = 0;
	virtual void SetDisconnectedHandler(DisconnectedHandler handler) = 0;

public: // connections
	// gone at once, the disconnected handler runs in the next Update, but not for one which was not accepted yet
	virtual void Disconnect(ConnectionId connection, const std::string& text = {}) = 0;

	// established ones. Copy it before disconnecting in a loop over it
	virtual const std::vector<ConnectionId>& GetConnections() const = 0;

	virtual MachineId GetMachineId() const = 0;
	virtual MachineId GetMachineId(ConnectionId connection) const = 0;
	virtual NetworkStatistics GetStatistics(ConnectionId connection) const = 0;
	virtual std::string GetAddress(ConnectionId connection) const = 0;
	virtual std::size_t GetMaxUnreliableSize() const = 0; // of one packet

protected: // raw bytes. Functions return false if the bytes can't be read
	using IndicationFunction = std::function<bool(ConnectionId, std::span<const std::byte>)>;
	using RequestFunction = std::function<bool(ConnectionId, std::span<const std::byte>, NetworkResponder&)>;
	using ResponseFunction = std::function<bool(NetworkRequestStatus, std::span<const std::byte>, std::uint32_t, const std::string&)>;

	virtual void SendBytes(ConnectionId connection, std::uint16_t packetId, std::span<const std::byte> body, NetworkDelivery delivery) = 0;
	virtual void BroadcastBytes(std::uint16_t packetId, std::span<const std::byte> body, NetworkDelivery delivery, ConnectionId except) = 0;
	virtual void SendRequestBytes(ConnectionId connection, std::uint16_t packetId, std::span<const std::byte> body,
		std::uint16_t confirmationId, ResponseFunction function, float timeout) = 0;
	virtual void SetIndicationFunction(std::uint16_t packetId, IndicationFunction function) = 0;
	virtual void SetRequestFunction(std::uint16_t packetId, RequestFunction function) = 0;
	virtual void FailConnection(ConnectionId connection, const std::string& text) = 0; // protocol error of the other side

private: // used by engine modules through NetworkEngineAccess
	friend class NetworkEngineAccess;

	bool m_hasEngineModule = false;
	std::uint32_t m_lastModuleNumber = 0;

	// packets have to be read validly and completely
	template<NetworkPacket T>
	static bool ReadPacket(std::span<const std::byte> body, T& packet)
	{
		PacketReader reader(body);
		packet.Read(reader);

		return reader.IsValid() && reader.IsAtEnd();
	}
};
