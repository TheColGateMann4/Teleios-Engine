#pragma once
#include "NetworkSampleVisuals.h"
#include "Networking/NetworkClient.h"
#include "Networking/NetworkPeer.h"
#include "Networking/NetworkServer.h"
#include "Scene/Replication/EntityReplicator.h"

#include <deque>

class PhysicsWorld;

enum class NetworkSampleRole
{
	Offline, // no endpoint, everything is local
	Server,
	Client,
	PeerHost,
	PeerJoin,
	Introducer
};

struct NetworkSampleSessionOptions
{
	NetworkSampleRole role = NetworkSampleRole::Offline;
	std::string address = "127.0.0.1"; // of the server or host, for Client and PeerJoin
	std::uint16_t port = 0; // to listen on (0 takes any) or to connect to

	// protocol, timeouts, max connections and simulation. Port, version, message size and introducer are set by the session
	NetworkOptions network;
	std::uint32_t version = networkSampleVersion;

	std::string name = "player";
	// not empty: a server or host only lets in who has the same one, the others send theirs. Never logged
	std::string password;
	DirectX::XMFLOAT3 color = { 0.2f, 0.6f, 0.9f };
	std::string motd = "welcome to the networking sample";

	bool hasLocalPlayer = true; // not used by Client, PeerJoin and Introducer
	bool hasLift = true; // Offline, Server and PeerHost
	bool isBot = false; // the session makes the input of the local player
	std::optional<float> visibleDistance; // Server only: clients get what is this near to their player

	std::uint32_t maxObjectsPerPlayer = 200;
	float spawnsPerSecond = 10.0f; // of one client, after a burst of 20
};

// what the local player does, kept until changed
struct NetworkSampleInput
{
	float moveX = 0.0f; // world space, length up to 1
	float moveZ = 0.0f;
	float yaw = 0.0f; // where the player looks and shoots, 0 is +Z, radians
	std::uint8_t buttons = 0; // NetworkSampleButtons, repeats while held
};

struct NetworkSampleSpawnDescription
{
	NetworkSampleObjectKind kind = NetworkSampleObjectKind::Prop; // Prop, Lamp or Speaker
	PrimitiveType shape = PrimitiveType::Box; // of props, not Plane
	DirectX::XMFLOAT3 size = { 0.4f, 0.4f, 0.4f }; // box, pyramid: half extents. sphere: x radius. capsule: x radius, y height
	DirectX::XMFLOAT3 color = { 0.8f, 0.5f, 0.2f };
	NetworkSampleSound sound = NetworkSampleSound::Beep;
	DirectX::XMFLOAT3 position = { 0.0f, 3.0f, 0.0f };
};

enum class NetworkSampleRequestState
{
	Pending,
	Confirmed,
	Rejected,
	TimedOut,
	ConnectionLost,
	Cancelled // the session stopped
};

struct NetworkSampleRequestInfo
{
	std::uint32_t number = 0;
	std::string kind;
	NetworkSampleRequestState state = NetworkSampleRequestState::Pending;
	std::uint32_t code = 0; // of rejections
	std::string text;
	NetworkEntityId entity; // spawned or hit
	float distance = 0.0f; // of a push
	double startTime = 0.0;
	float duration = 0.0f;
};

struct NetworkSampleConnectionInfo
{
	ConnectionId connection;
	MachineId machine;
	std::string address;
	NetworkStatistics statistics; // roundTripTime is the ping
	float sendRate = 0.0f; // bytes per second
	float receiveRate = 0.0f;
};

struct NetworkSamplePlayerInfo
{
	MachineId machine;
	std::string name;
	DirectX::XMFLOAT3 color = {};
	Entity entity;
	NetworkEntityId id;
	bool isLocal = false;
	std::uint32_t score = 0;
	ConnectionId connection; // to that machine, none if there is no direct one
};

struct NetworkSampleChatLine
{
	double time = 0.0;
	MachineId sender;
	std::string name;
	std::string text;
};

struct NetworkSampleLogLine
{
	double time = 0.0;
	std::string text;
};

struct NetworkSampleCounters
{
	std::uint32_t errors = 0; // exceptions of the engine
	std::uint32_t ignoredPackets = 0; // bad values, not allowed or above a rate limit
	std::uint32_t inputsReceived = 0;
	std::uint32_t oldInputs = 0;
	std::uint32_t chatsReceived = 0;
	std::uint32_t effects = 0;
	std::uint32_t shots = 0; // fired by this machine
	std::uint32_t hits = 0; // of projectiles of this machine
	std::uint32_t blobsReceived = 0;
	std::uint32_t damagedBlobs = 0;
	std::uint32_t blobReceipts = 0; // own blobs which arrived intact
	std::uint32_t highlights = 0;
};

// one machine of the networking sample without anything which needs graphics
// scene and physics world have to outlive it. The constructor builds the static world, the destructor removes it
class NetworkSampleSession
{
public:
	NetworkSampleSession(const NetworkSampleSession&) = delete;
	NetworkSampleSession& operator=(const NetworkSampleSession&) = delete;

	NetworkSampleSession(Scene& scene, PhysicsWorld& physics, NetworkSampleVisuals* pVisuals = nullptr);
	~NetworkSampleSession();

public: // lifetime
	// stops first. False if it failed, see GetLastError. From inside of an update it happens afterwards and returns true
	bool Start(const NetworkSampleSessionOptions& options);
	void Stop();

	// client only: connects again after the connection was lost
	bool Reconnect();

	// call from OnUpdate and OnFixedUpdate. Exceptions of the engine are logged and stop the session
	void Update(float deltaTime);
	void FixedUpdate(float fixedDeltaTime);

public: // state
	bool IsRunning() const;
	// the client was disconnected, or the peer is in no session anymore
	bool HasLostSession() const;
	NetworkSampleRole GetRole() const;
	const NetworkSampleSessionOptions& GetOptions() const;
	// in a session: listening, joined or confirmed by the server
	bool IsReady() const;
	std::string GetStatus() const;
	MachineId GetMachineId() const;
	std::uint16_t GetPort() const; // of a server or peer
	std::optional<NetworkPublicKey> GetPublicKey() const; // of a server or host, which others connect with
	const std::string& GetMotd() const;
	const std::string& GetLastError() const;
	std::optional<DisconnectReason> GetLastDisconnectReason() const;
	const std::string& GetLastDisconnectText() const;

	std::vector<NetworkSampleConnectionInfo> GetConnections() const;
	std::vector<NetworkSamplePlayerInfo> GetPlayers() const; // by machine
	const std::deque<NetworkSampleChatLine>& GetChat() const;
	const std::deque<NetworkSampleLogLine>& GetLog() const;
	const std::deque<NetworkSampleRequestInfo>& GetRequests() const;
	const NetworkSampleRequestInfo* GetRequest(std::uint32_t number) const; // nullptr once it left the history
	const NetworkSampleCounters& GetCounters() const;

	// gets every new log line, chat included
	void SetLogSink(std::function<void(const std::string&)> sink);

public: // entities
	Entity GetLocalPlayer() const; // null if there is none
	Entity FindEntity(NetworkEntityId id) const;
	NetworkEntityId GetId(Entity entity) const;
	std::vector<Entity> GetObjects(NetworkSampleObjectKind kind) const; // living ones, replicas too
	void StopReplicating(Entity entity); // the entity stays here

public: // actions of the local player
	void SetInput(const NetworkSampleInput& input);

	// these return the number of the request in the history. Owners do it at once, clients ask the server
	std::uint32_t Spawn(const NetworkSampleSpawnDescription& description);
	std::uint32_t Remove(Entity entity);
	std::uint32_t Push(const DirectX::XMFLOAT3& direction); // peers ask the owner of what they look at
	std::uint32_t Teleport(const DirectX::XMFLOAT3& position);

	// a spot in front of the local player
	DirectX::XMFLOAT3 GetPointInFront(float distance, float height) const;

public: // messages
	bool SendChat(const std::string& text);
	// marker, emote or sound at a position
	void SendEffect(NetworkSampleEffectKind kind, const DirectX::XMFLOAT3& position, NetworkSampleSound sound = NetworkSampleSound::Beep);
	void SendHighlight(Entity entity);
	// to all connections. False if the engine refuses it, for example a too large one
	bool SendBlob(std::size_t size, NetworkDelivery delivery = NetworkDelivery::Reliable);
	void Disconnect(ConnectionId connection, const std::string& text);

	// requests which only test the engine. A none target takes the server, the host or the first connection
	std::uint32_t SendEcho(ConnectionId target = {});
	std::uint32_t SendSlow(float delay, float timeout, ConnectionId target = {});
	std::uint32_t SendUnanswered(ConnectionId target = {});
	std::uint32_t SendUnhandled(ConnectionId target = {});

private:
	struct Bucket
	{
		float tokens = 0.0f;
		float capacity = 0.0f;
		float rate = 0.0f;

		bool Take();
		void Refill(float deltaTime);
	};

	// another machine, kept by everyone for rate limits, the server also keeps its player
	struct Remote
	{
		MachineId machine;
		bool hasJoined = false;
		Entity player;
		NetworkSampleInput input;
		std::uint32_t inputSequence = 0;
		float inputAge = 0.0f;
		Bucket chat;
		Bucket effects;
		Bucket spawns;
		std::uint64_t lastBytesSent = 0;
		std::uint64_t lastBytesReceived = 0;
		float sendRate = 0.0f;
		float receiveRate = 0.0f;
	};

private: // lifetime
	bool StartNow(const NetworkSampleSessionOptions& options);
	void StopNow();
	void RunPending();
	void ReportError(const std::string& text);
	void SetHandlers();
	void SetRequestHandlers();
	void HandleConnected(ConnectionId connection);
	void HandleDisconnected(ConnectionId connection, DisconnectReason reason, const std::string& text);
	void RequestJoin(ConnectionId connection);

private: // entities
	void BuildWorld();
	void RegisterPrefabs();
	Entity CreateObject(const NetworkSampleSpawnData& data, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT4& rotation, bool isReplica);
	Entity CreateStaticBox(NetworkSampleObjectKind kind, const DirectX::XMFLOAT3& position, const DirectX::XMFLOAT3& halfExtents, const DirectX::XMFLOAT3& color, float roll = 0.0f);
	// creates and replicates an owned one
	Entity SpawnOwned(const NetworkSampleSpawnData& data, const DirectX::XMFLOAT3& position);
	void SpawnLocalPlayer();
	DirectX::XMFLOAT3 GetSpawnPoint(MachineId machine) const;
	// rejection code, 0 spawned it
	std::uint32_t TrySpawn(const NetworkSampleSpawnData& data, const DirectX::XMFLOAT3& position, MachineId creator, Entity& entity, std::string& error);
	std::uint32_t TryRemove(Entity entity, MachineId creator, std::string& error);
	PushConfirmationPacket DoPush(Entity player, const DirectX::XMFLOAT3& direction);

private: // simulation
	void MovePlayer(Entity entity, const NetworkSampleInput& input);
	void ApplyImpulse(Entity entity, const DirectX::XMFLOAT3& impulse);
	void Shoot(Entity player, float yaw);
	void UpdateProjectiles(float fixedDeltaTime);
	void UpdateLift(float fixedDeltaTime);
	void RemoveFallen();
	NetworkSampleInput GetBotInput() const;
	void UpdateClientInput(float deltaTime);
	void UpdateStatistics(float deltaTime);

private: // messages
	void EmitEffect(const EffectPacket& packet);
	void ReceiveChat(MachineId sender, const std::string& text);
	void AddScore(MachineId machine, std::uint32_t score);
	// null for a machine which is not known
	Remote* GetRemote(ConnectionId connection);
	void Ignore();
	void Log(const std::string& text);

	template<NetworkPacket T>
	void SendToAll(const T& packet, NetworkDelivery delivery = NetworkDelivery::Reliable, ConnectionId except = {})
	{
		if (m_endpoint)
			m_endpoint->Broadcast(packet, delivery, except);
	}

	std::uint32_t AddRequest(const std::string& kind);
	void FinishRequest(std::uint32_t number, NetworkSampleRequestState state, std::uint32_t code = 0, const std::string& text = {});
	NetworkSampleRequestInfo* FindRequest(std::uint32_t number);
	ConnectionId GetDefaultTarget() const;

	template<NetworkPacket TConfirmation, NetworkPacket TRequest>
	void Request(std::uint32_t number, ConnectionId target, const TRequest& request, float timeout = 10.0f,
		std::function<void(const TConfirmation&, NetworkSampleRequestInfo&)> onConfirmed = {});

private:
	Scene& m_scene;
	PhysicsWorld& m_physics;
	NetworkSampleVisuals* m_pVisuals = nullptr;

	NetworkSampleSessionOptions m_options;
	bool m_isRunning = false;
	bool m_isUpdating = false;
	bool m_isStopPending = false;
	std::optional<NetworkSampleSessionOptions> m_pendingStart;

	// the replicator has to be destroyed first
	std::unique_ptr<NetworkEndpoint> m_endpoint;
	std::unique_ptr<EntityReplicator> m_replicator;
	NetworkClient* m_pClient = nullptr;
	NetworkServer* m_pServer = nullptr;
	NetworkPeer* m_pPeer = nullptr;

	std::vector<Entity> m_world;
	std::map<ConnectionId, Remote> m_remotes;
	std::map<MachineId, std::uint32_t> m_scores;
	std::vector<std::pair<NetworkResponder, float>> m_slowAnswers; // with the time left

	NetworkSampleInput m_input;
	std::uint32_t m_inputSequence = 0;
	float m_sinceInput = 0.0f;
	float m_sinceStatistics = 0.0f;
	std::uint32_t m_blobNumber = 0;

	double m_time = 0.0;
	double m_liftTime = 0.0;
	Entity m_lift;

	bool m_isJoinConfirmed = false;
	std::string m_motd;
	std::string m_lastError;
	std::optional<DisconnectReason> m_lastDisconnectReason;
	std::string m_lastDisconnectText;

	std::deque<NetworkSampleChatLine> m_chat;
	std::deque<NetworkSampleLogLine> m_log;
	std::deque<NetworkSampleRequestInfo> m_requests;
	std::uint32_t m_requestNumber = 0;
	NetworkSampleCounters m_counters;
	std::function<void(const std::string&)> m_logSink;
};

const char* GetDisconnectReasonName(DisconnectReason reason);
