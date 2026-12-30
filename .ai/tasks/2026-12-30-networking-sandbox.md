# Networking sandbox: `Sandbox.exe -networking`

Status: done

## Goal

One playground that exercises everything in the engine over the network: server, client, peer to peer, dedicated server without a window, scripted checks. Plus a DDS cache which allows several instances to start at once.

## Command line

`-networking` and at most one mode. Without a mode the window opens with a menu to choose one.

| Argument | Meaning |
| --- | --- |
| `-server` | window, listen server with a player of its own |
| `-client` | window, connects to `-address` / `-port` |
| `-host`, `-join` | window, peer to peer |
| `-dedicated` | no window: headless server with console output, until Ctrl+C |
| `-introducer` | no window: headless peer host with `SetIntroducerOnly(true)` |
| `-selftest` | no window: runs all checks in one process, prints PASS/FAIL, exit code 0 or 1 |
| `-address <host>` `-port <n>` | default 127.0.0.1, 27015 |
| `-tcp` | client/server over TCP |
| `-name <text>` | player name |
| `-bot` | the player walks, jumps and shoots by itself |
| `-loss <0..1>` `-duplication <0..1>` `-latency <ms>` `-jitter <ms>` | simulated bad network, outgoing UDP |
| `-duration <s>` | exit after this time with code 0, for scripted runs |
| `-tile <n>` | place the window in quarter n of the screen (0-3) |

Arguments are split into whole words. Unknown or bad ones: message and exit code 1. `-networking` is tested before the other samples in `EntryPoint.cpp`, since `-server` and so on may not select another sample.

## Files (`Sandbox/Src/Networking/`)

| File | Content |
| --- | --- |
| `NetworkSampleOptions.h/.cpp` | the parsed command line |
| `NetworkSampleProtocol.h` | packets and spawn data |
| `NetworkSampleSession.h/.cpp` | everything without graphics: endpoint, replicator, players, props, chat, requests, log. Used by all the files below |
| `NetworkSampleHeadless.h/.cpp` | `HeadlessApplication` for `-dedicated` and `-introducer` |
| `NetworkSampleChecks.h/.cpp` | the scripted checks |
| `NetworkSampleApplication.h/.cpp` | `Application` with UI, visuals, sounds, input (stage 2) |

## Session

- Gets `Scene&`, `PhysicsWorld&` and an interface or set of callbacks (`NetworkSampleVisuals`) through which the window application builds meshes, lights and audio for a new entity and hears about events (shot, hit, chat, sound played). Headless passes none. The session never includes graphics.
- Roles: Offline, Server (with or without a local player), Client, PeerHost, PeerJoin, Introducer. `Start(options)` and `Stop()` work at any time while the scene lives, and may be repeated and change role. Destruction order: replicator, endpoint. Start and stop requested from a handler are carried out after `Update`.
- `Update` catches exceptions of the engine, logs them and stops the session instead of closing the program.
- Client/server: the server owns everything. Clients send unreliable input (sequence number, movement, yaw, buttons) at most 60 times per second; old sequence numbers are ignored; the server moves dynamic player bodies in the fixed step. Peer to peer: every machine owns its player and the props it created, all others see kinematic replicas.
- Prefabs: `Player` (capsule), `Prop` (box, sphere, capsule, pyramid; size, color), `Lamp` (point light), `Speaker` (sound source), `Projectile` (small sphere, removed after 6 s). Spawn data is checked: sizes, enum values, finite numbers, name length.
- Static world, built by each machine for itself: ground, some walls and a doorway, ramp, a movable lift driven by the owner side as a replicated kinematic body.
- Packets
  - indications: PlayerInput (unreliable), Chat (server relays; peers broadcast), Ping marker / Emote (unreliable effect at a position), PlaySound (one-shot at a position), Highlight entity (uses `NetworkEntityId`), Blob (up to 1 MiB with checksum, for throughput and size limits), ScoreUpdate.
  - requests: JoinInfo (name, color -> assigned player id, motd), SpawnProp (rejected with own code for a bad size or above the limit of 200 per player), RemoveProp, Push (server does the raycast from the player and answers with the hit entity and distance), Teleport, Echo (timestamp), SlowAnswer (responder is kept and answered after n seconds, to show timeouts), Unanswered (responder is dropped), Unhandled (no handler registered).
  - every value from the network is validated in its handler: finite, in range, length limits, sender owns what it changes, rate limits for spawns and chat.
- State for the UI and checks: players (name, machine, connection, ping, loss, bytes and rates), chat, log with time, request history (kind, status, code, duration), counters.

## Checks (`-selftest`)

Several headless worlds in one process, each with its own session, stepped together with a fixed delta on real loopback sockets. Each check has a name, PASS/FAIL, reason and time limit. No sound device needed.

1. UDP and TCP: connect, machine ids, join info, disconnect with text and reason
2. wrong version, server full, connection refused, port in use, reconnect after a disconnect
3. chat relay, broadcast except sender, blob checksum, oversized unreliable throws, oversized message throws
4. requests: confirm, reject with code, timeout, not answered, no handler, connection lost while waiting
5. replication: late joiner sees everything, position converges, removal, stop replicating, teleport snap, ids equal on all machines, replicas removed when the session stops
6. gameplay: input moves a player on the server and the replicas follow, push, projectile hits a prop, spawn limits, bad spawn data refused, packets with bad values ignored
7. peers: three machines form a full mesh, each owns its player, one leaves, introducer only, unreachable pair with `loseHolePunching`
8. bad network: 10% loss, 5% duplication, 80 ms latency, 20 ms jitter: chat complete and in order, replicas converge
9. scene under replication: `DestroyEntity` of a replicated entity, start and stop ten times without leftover entities or bodies
10. audio: a replicated speaker and one-shots play in an offline audio system, `Render` gives sound that isn't silent

## Window (stage 2)

- Menu for the mode with all options, start/stop, and buttons that start another instance of the same program as client, peer, bot or dedicated server (`CreateProcess`, next `-tile`). Started processes end with the button "close all" and with the program: use a job object or keep the handles. Never touch other processes.
- Panels: players and connection statistics with ping graph, chat, spawn tools for each prefab, requests with buttons for each kind and history, network simulation sliders (applied by restarting the session), blob throughput test, log, checks (runs the same checks in a child process and shows the output).
- Input: arrow keys walk, J jumps, F shoots, G pushes, B spawns the selected prop, X removes the prop in view, T teleports, N ping marker, C follow camera. Free camera and its keys (WASDE, Space, Ctrl, Shift) stay as they are. Keys do nothing while ImGui wants the keyboard.
- Visuals: colored materials for each player, name labels over players, lamps, walls with audio geometry, speakers with positional sound, shots and hits as one-shots, a reverb volume, bus ducking.

## Left

Verified on 2026-12-30: `-selftest` 35 of 35 in Debug and Release. Separate programs on one machine: server and two clients (warm and cold texture cache), three peers, introducer and two peers, dedicated server over TCP, 10% loss with 80 ms latency. All joined, without errors. `Tests.exe` in Debug: 175 of 176, "Default HRTF is symmetric" fails because the installed steam-audio was built before `fix-symmetric-hrtf.patch`.

Not verified: keyboard, mouse and buttons by hand, the sound by ear, two real machines.

Open: once, in an early Debug run, a client stood still for about 20 s in its second frame and never joined. Not seen in later runs, cause unknown. Runs with `-duration` print "a frame took N s" if it returns.

Cached textures with old names (`<name>.dds` without hashes in `Build/*/Textures`) are not used anymore and can be deleted by hand.
