# Networking and entity replication API

Checked at: 21defdb (2026-12-30)
Covers: Src/Networking/NetworkServer.h Src/Networking/NetworkClient.h Src/Networking/NetworkPeer.h Src/Networking/NetworkEndpoint.h Src/Networking/NetworkTypes.h Src/Networking/NetworkTypes.cpp Src/Networking/NetworkPeer.cpp Src/Networking/NetworkEndpoint.cpp Src/Networking/PacketReader.h Src/Networking/PacketWriter.h Src/Networking/NetworkEngineAccess.h Src/Networking/Socket/SocketEndpoint.h Src/Networking/Socket/SocketClient.cpp Src/Networking/Socket/SocketServer.cpp Src/Networking/Socket/SocketPeer.cpp Src/Networking/Socket/MessageLayer.cpp Src/Networking/Socket/UdpTransport.cpp Src/Networking/Socket/TcpTransport.cpp Src/Scene/Replication/EntityReplicator.h Src/Scene/Replication/EntityReplicator.cpp Src/Scene/Replication/SceneEntityReplicator.h Src/Scene/Replication/SceneEntityReplicator.cpp Src/Scene/Replication/NetworkEntityId.h Tests/Src/NetworkTests.cpp Tests/Src/NetworkTestTools.h Tests/Src/PeerTests.cpp Tests/Src/UdpTests.cpp Tests/Src/ReplicationTests.cpp
Uncommitted at the time: none

## Answer

### 1. Endpoints

Factories (all `static std::unique_ptr<T> Create(const NetworkOptions& options = {})`):
- `NetworkServer::Create`: listens at once. Throws if the port is taken. `GetPort()` returns the bound port.
- `NetworkClient::Create`: creates only. `Connect(const std::string& host, std::uint16_t port)` returns `ConnectionId` at once. Throws unless `GetState() == Disconnected`. Ends in connected or disconnected handler.
- `NetworkPeer::Create`: creates only, nothing opened. Throws for TCP and for maxMessageSize < 256.

Lifetime: destroying the endpoint closes its connections (UdpTransport and TcpTransport destructors send close). No handlers run during destruction. Responders and request callbacks then stop firing silently.

Client API (`NetworkClient.h`):
- `ConnectionId Connect(host, port)`: starts a connection.
- `NetworkClientState GetState() const`: `Disconnected`, `Connecting`, `Connected`.
- `ConnectionId GetConnection() const`: the id of the last Connect (0 if none).
- Convenience overloads without a ConnectionId: `Send<T>(packet, delivery = Reliable)`, `SendRequest<TConfirmation>(request, callback, timeout = 10.0f)`, `Disconnect(text = {})`, `GetStatistics()`, `GetAddress()`. Use `GetConnection()` as the target internally.
- Inherited: `Broadcast`, `Update`, `Flush`, all handler setters, `GetConnections`, `GetMachineId`.
- Clients have no `Listen` or `Stop` call. Reconnect by calling `Connect` again once `Disconnected`.

Peer API (`NetworkPeer.h`):
- `void HostSession()`: listens on `GetListenPort()`. Throws if already in a session or if the port is taken. Machine id becomes 1.
- `void JoinSession(const std::string& host, std::uint16_t port)`: binds the UDP socket to `GetListenPort()`, then connects to the host. Throws if already in a session. Failure arrives as the disconnected handler with the host connection.
- `void LeaveSession()`: disconnects all members and stops listening. No-op when state is `None`.
- `NetworkPeerState GetState() const`: `None`, `Joining`, `Joined`, `Hosting`.
- `std::uint16_t GetPort() const`: 0 before the first session.
- `ConnectionId GetConnection(MachineId machine) const`: an established connection to that member, or 0.
- `ConnectionId GetHostConnection() const`: 0 when hosting, or once the host left, or before Joined.
- `bool IsIntroducerOnly(ConnectionId connection) const`.

Endpoint API (`NetworkEndpoint.h`, all methods are on the base):
- `void Update(float deltaTime)` once per frame. Handlers run inside it. Calling Update from a handler throws.
- `void Flush()`: sends what is queued now.
- `NetworkRole GetRole() const`: `Server`, `Client`, `Peer`.
- `template<NetworkPacket T> void Send(ConnectionId, const T&, NetworkDelivery = Reliable)`.
- `template<NetworkPacket T> void Broadcast(const T&, NetworkDelivery = Reliable, ConnectionId except = {})`.
- `template<NetworkPacket TConfirmation, NetworkPacket TRequest> void SendRequest(ConnectionId, const TRequest&, std::function<void(const NetworkResult<TConfirmation>&)>, float timeout = 10.0f)`. The callback runs exactly once.
- `template<NetworkPacket T> void SetIndicationHandler(std::function<void(ConnectionId, const T&)>)`. An empty function removes it.
- `template<NetworkPacket T> void SetRequestHandler(std::function<void(ConnectionId, const T&, NetworkResponder)>)`. An empty function removes it.
- `void SetConnectedHandler(std::function<void(ConnectionId)>)`.
- `void SetDisconnectedHandler(std::function<void(ConnectionId, DisconnectReason, const std::string&)>)`.
- `void Disconnect(ConnectionId, const std::string& text = {})`: the disconnected handler runs in the next Update.
- `const std::vector<ConnectionId>& GetConnections() const`: established ones only. Copy before disconnecting in a loop.
- `MachineId GetMachineId() const`, `MachineId GetMachineId(ConnectionId) const`.
- `NetworkStatistics GetStatistics(ConnectionId) const`: `roundTripTime` in seconds, `packetLoss` 0..1, `bytesSent`, `bytesReceived`. Zeros if not established.
- `std::string GetAddress(ConnectionId) const`.
- `std::size_t GetMaxUnreliableSize() const`.

There is no ping function. RTT is `GetStatistics(conn).roundTripTime`.

Responder (`NetworkEndpoint.h`):
- Move-only. Created by the engine and passed to the request handler.
- `template<NetworkPacket T> void Confirm(const T&)`: throws if already answered. Throws if the body is too large, and then stays answerable.
- `void Reject(std::uint32_t code, const std::string& text = {})`: throws if already answered.
- `bool CanAnswer() const`, `ConnectionId GetConnection() const`.
- Destroyed unanswered: rejects with `NetworkRejection::NotAnswered`.
- Safe to keep after the endpoint is gone: the answer is dropped silently.

Request result (`NetworkEndpoint.h` / `NetworkTypes.h`):
- `NetworkResult<T>`: `status` (`Confirmed`, `Rejected`, `TimedOut`, `ConnectionLost`), `value`, `rejectionCode`, `text`, `IsConfirmed()`.
- Rejection codes: `NetworkRejection::NoHandler` (0xFFFFFF00), `NotAnswered` (0xFFFFFF01), `TooManyRequests` (0xFFFFFF02). Application codes must stay below 0xFFFFFF00.

Connection approval and tokens: none. There is no approval hook, no password or token, and no per-connection user data. Admission is by `maxConnections` and `applicationVersion` only.

Disconnect reasons (`NetworkTypes.h`): `LocalRequest`, `RemoteRequest`, `Timeout`, `ConnectionFailed`, `ServerFull`, `VersionMismatch`, `ProtocolError`, `QueueFull`, `Unreachable`.

Options (`NetworkTypes.h`), all setters on `NetworkOptions`:
- `SetListenPort(uint16)`: 0 is any port. Clients do not use it. Peers use it for both host and join sockets.
- `SetProtocol(NetworkProtocol::Udp | Tcp)`: default Udp. Peers reject Tcp.
- `SetMaxConnections(uint32)`: default 32.
- `SetApplicationVersion(uint32)`: default 0. Both sides must match.
- `SetTimeout(float)`: default 10 s. Throws if not positive.
- `SetHeartbeatInterval(float)`: default 1 s. Throws if not positive.
- `SetMaxMessageSize(size_t)`: default 1 MiB. Throws above 64 MiB.
- `SetMaxQueuedBytes(size_t)`: default 8 MiB.
- `SetSimulation(const NetworkSimulation&)`: outgoing UDP only. Fields: `loss`, `duplication` (0..1), `latency`, `jitter` (s), `seed`, `loseHolePunching`.
- `SetIntroducerOnly(bool)`: a peer host that only introduces, and is not a player.

Packets (`PacketWriter.h`, `PacketReader.h`, `NetworkEndpoint.h`):
- A packet is `NetworkPacket`: default constructible, `static constexpr std::uint16_t packetId` below 0xFF00, `void Write(PacketWriter&) const`, `void Read(PacketReader&)`.
- `PacketWriter`: `Write<T>(T)` for arithmetic and enum, `WriteArray<T>(const std::vector<T>&)` (uint32 count), `WriteString(string_view)`, `WriteBytes(span)`, `GetData()`, `TakeData()`. Little endian.
- `PacketReader`: `explicit PacketReader(std::span<const std::byte>)`, `Read<T>()`, `ReadArray<T>()`, `ReadCount(minElementSize)`, `ReadString()`, `ReadBytes(size)`, `Invalidate()`, `IsValid()`, `IsAtEnd()`, `GetRemaining()`. Never throws. A failed read returns defaults and leaves it invalid.
- A handler's packet is accepted only if the reader is valid and at the end. Otherwise the connection closes with `ProtocolError`.

Creation and handler order for a typical server:
1. `auto server = NetworkServer::Create(options);`
2. Set handlers (`SetConnectedHandler`, `SetDisconnectedHandler`, `SetIndicationHandler<T>`, `SetRequestHandler<T>`).
3. Each frame: `server->Update(dt)`, then the application.

Connected handler: runs when a connection is established. Incoming connections are unknown to the application until then.

### 2. EntityReplicator and NetworkEntityId

`NetworkEntityId` (`NetworkEntityId.h`): `MachineId machine` (owner), `std::uint32_t index` (0 means null), `IsNull()`, `operator<=>`, `Write`/`Read`, and `std::hash` specialization.

`NetworkSpawn` (`EntityReplicator.h`): `NetworkEntityId id`, `MachineId owner`, `XMFLOAT3 position`, `XMFLOAT4 rotation` (quaternion), `XMFLOAT3 scale`, `std::span<const std::byte> data` (valid only during the call).

`EntityReplicatorOptions` (`EntityReplicator.h`), getters and setters:
- `SendInterval` (default 0.05 s), `InterpolationDelay` (0.1 s), `SnapDistance` (5.0), `MaxRemoteEntities` (4096 per connection), `MaxSpawnDataSize` (64 KiB, must fit the endpoint's max message size).
- Setters throw on non-positive or non-finite values.

`EntityReplicator` (`EntityReplicator.h`):
- `using PrefabFunction = std::function<Entity(Scene&, const NetworkSpawn&)>;`
- `static std::unique_ptr<EntityReplicator> Create(Scene& scene, NetworkEndpoint& endpoint, const EntityReplicatorOptions& options = {});` Throws if the endpoint already has a replicator.
- `virtual void RegisterPrefab(std::string_view name, PrefabFunction function) = 0;` Throws on a duplicate name or an FNV-1a hash collision.
- `virtual NetworkEntityId Replicate(Entity entity, std::string_view prefab, std::span<const std::byte> data = {}) = 0;`
- `virtual void StopReplicating(Entity entity) = 0;`
- `virtual void Update(float deltaTime) = 0;`
- `virtual Entity FindEntity(NetworkEntityId id) const = 0;` Null if none.
- `virtual NetworkEntityId GetId(Entity entity) const = 0;` Null if not replicated.
- `virtual bool IsOwned(Entity entity) const = 0;`

How they are passed: `Scene&` and `NetworkEndpoint&` are passed to `Create`. Both must outlive the replicator. The replicator uses the endpoint through its base class.

Ownership: the server owns all entities it replicates. Peers own what they replicated. Clients cannot own anything and `Replicate` throws for them.

Creation order: create the replicator on every machine before connecting. Register the same prefab names on every machine. Then connect or host.

Lookup: `FindEntity` and `GetId` are the mapping. `GetId` returns null if the entity is not replicated. The id is the same on every machine.

Removal: `StopReplicating(entity)` removes it from the other machines. The entity stays in the scene. Destroying an owned entity in the scene also removes it from the others on the next `Update` (the replicator sends a despawn).

Constraints:
- Only top-level entities (no parent). Child replication throws.
- Replicated entities may not have a dynamic body. A prefab that gives one throws. Use a kinematic body.
- The prefab must not return a child or a dead entity, or an entity that is already replicated.
- `Replicate` throws if the machine is not in a session (machine id is 0), if the entity is replicated already, if the prefab is not registered locally, if the data is too large, if the transform is not finite or is above 1e9, or if the entity is dead.

Per-frame order: `endpoint->Update(dt)`, then `replicator->Update(dt)`, both before `Scene::Update` (the test harness does it inside `OnUpdate`).

Destruction order: destroy the replicator before the endpoint and before the scene.

What the replicator destructor does (`SceneEntityReplicator.cpp:101-115`):
1. Removes its three packet handlers.
2. For each owned entity: sends a despawn to others (if sent before). The local entity stays alive in the scene.
3. For each replica received from others: destroys the local replica entity with `Scene::DestroyEntity` (removed on the next `Scene::Update`).
4. `Flush()` on the endpoint, then releases the endpoint claim.

The replicator does not destroy owned entities.

### 3. What throws, and where

Throws (`THROW_*` macros, so they arrive as exceptions):
- `NetworkServer::Create`: port taken (`TcpTransport.cpp:62`, `UdpTransport.cpp:149`), or Winsock start failure (`Socket.cpp:99`).
- `NetworkClient::Connect`: state is not `Disconnected` (`SocketClient.cpp:13`), empty host or port 0 (`TcpTransport.cpp:72-73`, `UdpTransport.cpp:160-161`).
- `NetworkPeer::Create`: TCP, or max message size below 256 (`SocketPeer.cpp:25-26`).
- `NetworkPeer::HostSession` / `JoinSession`: already in a session (`SocketPeer.cpp:66,77`), port taken for host, or socket open fails for join.
- `Send`, `Broadcast`, `SendRequest`: body larger than max message size, or Unreliable larger than `GetMaxUnreliableSize()`. Checked before the connection state, so this throws even when disconnected (`MessageLayer.cpp:555-560`).
- `Update` from inside a handler (`MessageLayer.cpp:46`).
- `Confirm` / `Reject` twice (`NetworkEndpoint.cpp:49,69`).
- Options setters with invalid values (`NetworkTypes.cpp:71,77,83`).
- Replicator: see section 2 (`SceneEntityReplicator.cpp:94-136`).
- Prefab errors on the receiving side: a dynamic body, a child, a dead entity, or an entity already replicated throw inside the handler. The exception leaves `endpoint->Update` or `replicator->Update` (`ReplicationTests.cpp:463` checks this with `CHECK_THROWS(Run(...))`).

Silent or asynchronous (not exceptions):
- `Send` to a connection which is not established: no-op (`MessageLayer.cpp:142`).
- `Disconnect` of an unknown or not-yet-established server connection: no-op (`MessageLayer.cpp:122-131`).
- `SendRequest` to a non-established connection: callback runs in the next `Update` with a failed status (`MessageLayer.cpp:160-166`). Inferred status: `ConnectionLost`.
- Bad host name: disconnected handler with `ConnectionFailed` ("host was not found", `TcpTransport.cpp:280`, `UdpTransport.cpp:761`). Inferred to run asynchronously.
- Connection refused over TCP: `ConnectionFailed`. Over UDP: `Timeout`. The test at `NetworkTests.cpp:489` checks both.
- Indication with no handler: ignored (`MessageLayer.cpp:390`). Request with no handler: rejected with `NoHandler`.
- Bad packet body or wrong type: `ProtocolError` on that connection, no exception.

Sandbox must catch: `Connect`, `Create`, `HostSession`, `JoinSession`, `Send`/`SendRequest` with large data, `Confirm`/`Reject`, `Replicate`, `RegisterPrefab`, and the whole `Update` call (for prefab and handler exceptions).

### 4. Short examples (from Tests/Src)

Packet and reader/writer (`NetworkTests.cpp:25-32`):
```cpp
struct NumberPacket
{
	static constexpr std::uint16_t packetId = 2;
	std::uint32_t number = 0;

	void Write(PacketWriter& writer) const { writer.Write(number); }
	void Read(PacketReader& reader) { number = reader.Read<std::uint32_t>(); }
};
```

Request with async responder (`NetworkTests.cpp:296-305`, `414-438`):
```cpp
std::vector<NetworkResponder> kept;
server->SetRequestHandler<NumberPacket>([&](ConnectionId, const NumberPacket& packet, NetworkResponder responder)
	{
		kept.push_back(std::move(responder));   // answer later
	});
client->SendRequest<NumberPacket>(NumberPacket{ 1 }, [&](const NetworkResult<NumberPacket>& result)
	{
		// result.status: Confirmed, Rejected, TimedOut or ConnectionLost
	}, 0.1f);
// later, on the server:
kept[0].Confirm(NumberPacket{ 5 });   // or kept[0].Reject(code, "text")
```

Connect and wait (`NetworkTestTools.h:62-68`):
```cpp
client.Connect("127.0.0.1", server.GetPort());
// then Update both until client.GetState() == Connected and the server lists the connection
```

Replicated prefab registration (`ReplicationTests.cpp:59-84`):
```cpp
replicator = EntityReplicator::Create(app.scene, *endpoint, options);
replicator->RegisterPrefab("plain", [this](Scene& scene, const NetworkSpawn& spawn)
	{
		spawnData.assign(spawn.data.begin(), spawn.data.end());
		return scene.CreateEntity("replica");   // null Entity refuses the spawn
	});
// owner:
const NetworkEntityId id = replicator->Replicate(entity, "plain", data);
```

Peer mesh (`PeerTests.cpp:143-164`):
```cpp
host.peer.HostSession();
joiner.peer.JoinSession("127.0.0.1", host.peer.GetPort());
// after NetworkPeerState::Joined, wait until every member has a connection to every other one
// ids: peer.GetConnection(otherMachineId)
```

### 5. Features worth exercising in a sandbox

- Start as server or client, both protocols (UDP, TCP). Each protocol has its own behaviour for failure reasons.
- Port in use (Create throws). Fixed listen port.
- Connect to a closed port: `ConnectionFailed` (TCP) or `Timeout` (UDP). Connect while connecting (throws).
- Disconnect from either side (`LocalRequest`, `RemoteRequest`). Reconnect after disconnect.
- `maxConnections` (`ServerFull`), `applicationVersion` (`VersionMismatch`).
- Timeout and heartbeat settings (silent peer).
- Indication (Reliable and Unreliable), broadcast with `except`, large messages up to max message size, oversize throws.
- Requests: confirm, reject with a code and text, deferred answer, timeout, `NotAnswered` (drop responder), `NoHandler`, handler removal.
- `QueueFull` (send more than `maxQueuedBytes`, `UdpTests.cpp` shows the Unreliable case).
- Simulation on UDP: loss, duplication, latency, jitter. Observe `roundTripTime` and `packetLoss`.
- Statistics: `bytesSent`, `bytesReceived`, `GetAddress`.
- Peer: host, join, leave, mesh, `GetConnection(machine)`, `GetHostConnection`, introducer-only host, `loseHolePunching` (`Unreachable` for pairs without a path).
- Replication: prefab registration, `Replicate` with data, `StopReplicating`, owner destroys the entity, kinematic prefab, a prefab that refuses, interpolation and snap options, replicator recreation.
- Known limits (`ARCHITECTURE.md` section 9): no encryption or auth; UDP with several addresses; a peer joined through localhost is unreachable from the internet; a host leaving a peer session blocks new joins.

Not observable from the public API:
- Wire packets, acks, resends, congestion window, sequence numbers, handshake nonce.
- Hole punching steps (only the outcome is visible: connected or `Unreachable`).
- Which local address was used, except through `GetAddress`.
- Pending (not yet established) incoming connections on a server.
- Interpolation buffers and snapshot times of replicas.
- Exact trigger of `QueueFull` beyond `maxQueuedBytes`, and the 1024 unanswered-request limit (`MessageLayer.cpp:8`), which gives `TooManyRequests`.

### 6. Recreate at runtime

- Server, client and peer can be destroyed and recreated while the scene lives. Destroying one closes its connections. The other side sees `ConnectionFailed`/`Timeout`/`RemoteRequest` (test at `NetworkTests.cpp:414-438`). Its pending request callbacks never run.
- Replicator must be destroyed first. Destroying the endpoint while a replicator still points at it is undefined (the replicator keeps a reference).
- Destroying the replicator: owned entities stay alive in the local scene and are despawned on other machines. Replicas on this machine are destroyed (`Scene::DestroyEntity`, removed on the next `Scene::Update`). The other machine's copies of those are not touched by this side.
- Recreating a replicator on the same endpoint: allowed after the old one is destroyed or reset (`ReplicationTests.cpp:621-634`). Owned indices keep counting per endpoint (`NetworkEngineAccess::GetNextNumber`), so ids do not repeat.
- Owned entities from the old replicator are not re-announced by the new one. Inferred from `CheckMovement` (`ReplicationTests.cpp:169-173`), which creates a new entity and replicates it. Call `Replicate` again.

## Findings
- Endpoint factories and Create semantics: `Src/Networking/NetworkServer.h:14-15`, `NetworkClient.h:15`, `NetworkPeer.h:16-17`, `Src/Networking/NetworkPeer.cpp:4-7`.
- Client Connect and state checks: `Src/Networking/Socket/SocketClient.cpp:11-25`.
- Server listens in its constructor: `Src/Networking/Socket/SocketServer.cpp:15-21`.
- Peer host and join, the peer join binds to listen port: `Src/Networking/Socket/SocketPeer.cpp:64-84`.
- Peer LeaveSession: `SocketPeer.cpp:86-101`.
- TCP peer rejection: `SocketPeer.cpp:25`.
- Options and their throws: `Src/Networking/NetworkTypes.h:112-149`, `NetworkTypes.cpp:71,77,83`.
- Message send path, Broadcast, SendRequest and size checks: `Src/Networking/Socket/MessageLayer.cpp:138-174`, `555-560`.
- Handler dispatch and ProtocolError: `MessageLayer.cpp:368-434`.
- Responder rules: `Src/Networking/NetworkEndpoint.cpp:1-95`.
- Destructor of transports: `Src/Networking/Socket/UdpTransport.cpp:111`, `TcpTransport.cpp:33`.
- Packet concept: `Src/Networking/NetworkEndpoint.h:6-13`.
- Replicator Create and claim: `Src/Scene/Replication/SceneEntityReplicator.cpp:87-115`, `EntityReplicator.cpp:59-62`.
- Prefab hash and registration: `SceneEntityReplicator.cpp:23-35`, `117-124`.
- Replicate checks: `SceneEntityReplicator.cpp:126-154`.
- Prefab run and checks on receive: `SceneEntityReplicator.cpp:490-565`.
- Owned removal sends despawn: `SceneEntityReplicator.cpp:425-433`.
- Entity destroyed in scene is despawned: `SceneEntityReplicator.cpp:241-255`.
- Replica destruction: `SceneEntityReplicator.cpp:769-783`.
- Destruction order in tests: `ReplicationTests.cpp:24-26` (replicator member is before endpoint).
- Test harness: `Tests/Src/NetworkTestTools.h:10-68`.

## Inferred
- Connected handler fires only after establishment (from `MessageLayer.cpp:126-127`, `DispatchMessage` requires established).
- Bad host name fails asynchronously (`Drop` in the update path, not in `Connect`).
- Replicas whose local entity is destroyed by the app are dropped from `FindEntity` (`IsAlive` checks at `SceneEntityReplicator.cpp:199-224`), not re-created.

## Unknown
- Exact `status` seen by a `SendRequest` callback when the connection is not established (only the code path is confirmed).
- Whether `NetworkOptions::SetSimulation` validates its values (no check seen).
- Whether the server emits any event before the connection is established (none seen in the public API).
- Behaviour of `SetTimeout` on TCP for silent peers (only the UDP test exists, `NetworkTests.cpp:505`).
