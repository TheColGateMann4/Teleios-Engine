# Networking: client/server, peer to peer, entity sync

Status: done

## Goal

ROADMAP next work, item 7, plus what the user added on 2026-12-30: peer to peer with hole punching (no relay), and basic entity sync. Not in scope: prediction, voice, encryption, authentication, ownership transfer, host migration, sync of components other than the transform.

## Decisions

- Own protocol on Winsock, no new vcpkg library. TCP and UDP. UDP gets a reliable ordered stream, because hole punching needs UDP and requests need reliability.
- Engine and game code see only engine types. Winsock is included in one `.cpp`.
- No threads except host name lookup. Everything runs in `Update(deltaTime)` on the calling thread, with non-blocking sockets.
- `Application` and `HeadlessApplication` don't own networking: an application creates what it needs.
- Networking knows nothing about `Scene`. Entity sync lives in `Src/Scene/Replication/`.

## Files

```text
Src/Networking/                 # public, abstract
  NetworkTypes.h/.cpp           # ids, enums, options, statistics
  PacketWriter.h/.cpp, PacketReader.h/.cpp
  NetworkEndpoint.h/.cpp        # common base of the three below: messages, requests, handlers
  NetworkServer.h/.cpp          # does not include NetworkClient.h
  NetworkClient.h/.cpp          # does not include NetworkServer.h
  NetworkPeer.h/.cpp            # phase 3
Src/Networking/Socket/          # implementation, included only by the factories
  Socket.h/.cpp                 # the only file with Winsock. RAII sockets, SocketAddress, name lookup
  MessageFramer.h/.cpp          # length-prefixed messages over a byte stream, for TCP and reliable UDP
  NetworkTransport.h            # internal abstract transport
  TcpTransport.h/.cpp
  UdpTransport.h/.cpp, UdpConnection.h/.cpp   # phase 2
  MessageLayer.h/.cpp           # requests, handlers, dispatch; shared by all endpoints
  SocketServer.h/.cpp, SocketClient.h/.cpp, SocketPeer.h/.cpp
Src/Scene/Replication/          # phase 4
```

## Public interface

- `ConnectionId`: strong type over `uint32_t`, 0 is none, never reused by an endpoint.
- `MachineId`: strong type over `uint32_t`, the same number on every machine of a session. Server is 1; clients get theirs from the server; in P2P the host is 1 and assigns the rest.
- `NetworkDelivery { Reliable, Unreliable }`. Reliable is ordered. Unreliable has to fit in one datagram (`GetMaxUnreliableSize`), larger throws. Over TCP both are reliable.
- `NetworkProtocol { Udp, Tcp }`, UDP by default.
- `DisconnectReason`: LocalRequest, RemoteRequest, Timeout, ConnectionFailed, ServerFull, VersionMismatch, ProtocolError, QueueFull, Unreachable.
- Options classes with defaults and setters like `AudioSystemOptions`: port (0 = any free one), protocol, max connections, application version (checked in the handshake), timeout 10 s, heartbeat 1 s, max message size 1 MiB, max queued bytes per connection 8 MiB, `NetworkSimulation` (loss, duplication, latency, jitter, seed; outgoing UDP only, for tests).
- A packet is a plain struct with `static constexpr std::uint16_t packetId`, `void Write(PacketWriter&) const`, `void Read(PacketReader&)`, checked by a concept. Ids from 0xFF00 are reserved for the engine; public functions throw for them.
- `PacketReader` never throws and never reads past the end: after a bad read it is invalid and returns defaults. Strings and arrays are checked against the remaining bytes before allocating. A packet is dispatched only when it was read validly **and** completely, otherwise the connection closes with ProtocolError.
- Byte order is little endian on the wire.

`NetworkEndpoint` (abstract; templates on top of protected virtual functions with raw bytes):

```cpp
virtual void Update(float deltaTime) = 0;
template<NetworkPacket T> void Send(ConnectionId, const T&, NetworkDelivery = Reliable);             // Indication
template<NetworkPacket T> void Broadcast(const T&, NetworkDelivery = Reliable, ConnectionId except = {});
template<NetworkPacket TConfirmation, NetworkPacket TRequest>
void SendRequest(ConnectionId, const TRequest&, std::function<void(const NetworkResult<TConfirmation>&)>, float timeout = 10.0f);
template<NetworkPacket T> void SetIndicationHandler(std::function<void(ConnectionId, const T&)>);
template<NetworkPacket T> void SetRequestHandler(std::function<void(ConnectionId, const T&, NetworkResponder)>);
void SetConnectedHandler(...); void SetDisconnectedHandler(...);   // (ConnectionId[, DisconnectReason, const std::string& text])
virtual void Disconnect(ConnectionId, const std::string& text = {}) = 0;
virtual const std::vector<ConnectionId>& GetConnections() const = 0;   // established ones
MachineId GetMachineId() const; MachineId GetMachineId(ConnectionId) const;
NetworkStatistics GetStatistics(ConnectionId) const;               // round trip, loss, bytes
std::string GetAddress(ConnectionId) const;
```

- `NetworkResult<T>`: status Confirmed, Rejected, TimedOut or ConnectionLost; value; rejection code and text.
- `NetworkResponder`: move-only, `Confirm(packet)` or `Reject(code, text)` exactly once, may be kept and answered later. A second answer throws. Destroyed without an answer it rejects with NotAnswered. Safe after its connection or endpoint is gone.
- Every request ends in exactly one callback, except when the endpoint is destroyed: then none are called. A lost connection ends its requests before the disconnected handler runs. Late answers are ignored.
- No handler: a request is rejected with NoHandler, an indication is ignored. More than 1024 unanswered requests from one connection: rejected with TooManyRequests.
- Handlers run inside `Update` and may send, request, disconnect and set handlers. Destroying the endpoint in a handler or calling `Update` again throws or is documented as forbidden. An exception from a handler leaves the endpoint usable.

`NetworkServer::Create(options)` listens at once and throws if the port is taken; `GetPort()`.
`NetworkClient::Create(options)`, `Connect(host, port)` returns at once, `GetState()`, overloads without a `ConnectionId`. Failure to connect calls the disconnected handler. It can connect again afterwards.

## Protocol

**Common.** Message: u32 length, u8 message type (Indication, Request, Confirmation, Rejection), u16 packet id, u32 request id (not for indications), body. The length is checked against the limit as soon as it is known, before buffering.

**TCP.** Magic, protocol version and application version from the client, then accept with machine id or a refusal. Unfinished handshakes end after 5 s and are limited in number. TCP_NODELAY. A closed socket is noticed at once. Heartbeats as on UDP.

**UDP.** Datagrams of at most 1200 bytes, dual stack IPv6 and IPv4, falling back to IPv4 alone. ICMP resets are turned off with `SIO_UDP_CONNRESET`.

- Handshake: ConnectRequest (nonce, padded to 1200 bytes against amplification), Challenge (stateless cookie: SipHash with a random secret over address, nonce and time), Response, Accept (random 64-bit token, machine id) or Deny. The server keeps no state before a valid Response. A repeated Response gets the same Accept again.
- Every later datagram carries the token; address and token have to match. Random numbers come from `BCryptGenRandom`.
- Payload: sequence, ack, 32 ack bits, then chunks: a stream segment (offset, bytes) or one unreliable message. The reliable channel is a byte stream read by `MessageFramer`, as in TCP.
- Resend by a round trip estimate (RFC 6298, 50 ms to 1 s, with backoff) and after 3 newer datagrams were acknowledged. Congestion window: slow start, halved on loss. The receive window is limited, data outside is dropped.
- `Disconnect` first delivers what was queued, for up to 2 s, then sends the notice 3 times. The application sees the connection as gone at once.

**Peer to peer** (UDP only, one socket for everything).

- `NetworkPeer::Create(options)`, `HostSession()`, `JoinSession(host, port)`, `LeaveSession()`. The host is also the introducer. With `SetIntroducerOnly(true)` it is a public meeting server which others don't treat as a player.
- A joining peer connects to the host with the normal handshake and sends its local addresses. The host gives it a machine id and sends each pair of peers the other's id, the address the host sees, local addresses and a shared random 128-bit token.
- Both send Punch datagrams to all candidates every 100 ms. The first valid Punch/PunchAck pair picks the address, and the connection uses keys from the token. After 10 s the pair is reported as Unreachable to both applications and both stay in the session.
- Local addresses are accepted only from private ranges, at most 8; loopback only if the host sees the peer on loopback. Introductions are accepted only from the host.
- When the host leaves, existing connections stay, but nobody can join.

## Entity sync

- `EntityReplicator::Create(scene, endpoint, options)`, abstract. `RegisterPrefab(name, function)` on all machines, `Replicate(entity, prefab, data)` on the owner, `StopReplicating`, `Update(deltaTime)` after the endpoint's, `FindEntity(NetworkEntityId)`, `GetId(entity)`, `IsOwned(entity)`.
- `NetworkEntityId`: machine id of the owner and a counter, so it means the same everywhere.
- Only the owner sends. In client/server only the server owns entities, and clients that try are disconnected with ProtocolError. In P2P each peer owns what it created. A message about an entity is valid only from its owner's connection.
- Spawn and despawn are reliable. Transforms are unreliable at 20 Hz, only when changed, with a sequence number; when an object stops, its last state is sent reliably. A new connection gets all entities the machine owns.
- Receivers draw 100 ms in the past, interpolating between snapshots, and hold the last one instead of guessing.
- A lost connection destroys the entities it owned. Values that are not finite are a ProtocolError.

## Phases

1. Types, packets, sockets, framer, TCP, message layer, server, client, tests
2. UDP transport, tests with loss, delay and duplication
3. Peer to peer, tests
4. Entity sync, tests
5. Review, docs, full Debug and Release test run

## Result

All phases are built and reviewed. Test suites: `Network` and `Replication`.

Changed from the design above:

- One `NetworkOptions` for all endpoints. Reserved packet ids fail at compile time.
- `Disconnect` also calls the disconnected handler, in the next `Update`, with LocalRequest.
- `NetworkEndpoint` also has `Flush` and `GetRole`. `NetworkEngineAccess` gives engine modules the reserved ids.
- The payload header also carries the acknowledged stream offset, and the congestion window never drops below 16 segments.
- A joining peer is Joined once the host sent its session information. Punching ends after the timeout of the options.
- A prefab refuses bad data by returning a null entity. Values over 1e9 are a ProtocolError.

Not tested: real networks and routers, two machines, IPv6 beyond loopback, the IPv4-only fallback, the 200 ms preference for a private path.

Known limits are in `ARCHITECTURE.md`, section 9. Left for milestone 9: encryption, authentication, prediction, voice, ownership transfer, host migration.

Found on the way: 5 audio tests about blocked sound fail, already in the build from before this work.
