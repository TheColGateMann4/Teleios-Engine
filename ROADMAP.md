# Roadmap: from renderer to an engine that can host Unturned

**Goal:** Teleios Engine is a C++ library with everything a game needs, and a C++ rewrite of Unturned runs as an application on top of it.

## Principles

- **No Unity.** Teleios does not use, need or imitate Unity: not at runtime, not in the tools, not in the build. The original source shows *what the game does*. How the engine does it is our own design.
- **Our own API, good libraries underneath.** If the game needs something, the engine exposes it. Where a proven library does the hard part, use it, but wrap it so that games only see Teleios headers.
- **Audio is a headline feature**, not an afterthought. See milestone 5.

Milestones are in dependency order. Each ends with something that can be run and checked. Facts about the game come from [the requirements report](.ai/research/unturned-engine-requirements.md), checked at U3-SDK commit `b54458b`.

## The size of the job

- The U3 SDK is about 439,000 lines of C# in total. The main game assembly is about 375,000.
- Today Teleios is a renderer. It has no animation, audio, terrain, networking or game UI, and physics is only starting.
- So the engine grows **alongside** the port: build a system, port the game code that needs it, and check it against the original.

## Decisions to make early

These can stop or reshape the project, so settle them before milestone 6.

1. **License.** The U3 SDK license allows a modified game ("Mod") only free of charge and non-commercially, on Windows, macOS and Linux, with its license and notices included. It bans console, mobile and cloud versions, even as a reimplementation. A C++ translation most likely counts as such a modification. Asking Smartly Dressed Games before publishing anything is the safe route. Until then, the port stays in its own repository and no game code enters this one.
2. **Game content.** The original models, textures and sounds are stored in Unity's own bundle format. Because Teleios stays separate from Unity, the engine gets its own asset format, filled from standard files: glTF, PNG, DDS, WAV, OGG. The consequence is that original art does not load by itself. It needs either new content or a standalone extraction tool outside the engine, and the license question applies to both the art and the tool.
3. **Mods.** The original loads C# modules and Unity bundles made by the community. Teleios will not run them. Decide whether the port gets its own mod system.
4. **Multiplayer.** The plan uses our own protocol, built on the Velox networking code (milestone 9). The port therefore cannot join original servers.

## Milestones

### 0. Engine as a library
- `TeleiosEngine.lib` plus the `Sandbox` application
- First PhysX module: static, kinematic and dynamic bodies, box, sphere, capsule and pyramid shapes, forces, raycasts, sweeps, overlaps, 32 collision layers, fixed 0.02 s step
- Bodies linked to scene objects, interpolated between fixed steps, and a fixed-step hook in `Application`
- Basic lit shapes (cube, sphere, pyramid, capsule, quad) and a physics sample scene
- `BUILDING.md`

**Done when:** the full build command gives 0 errors, Sandbox runs, and a separate program links the library and passes physics checks.

### 1. Solid ground for a game
Fix the limits in [ARCHITECTURE.md, section 9](ARCHITECTURE.md) that a game would hit first.
- Create **and destroy** objects, lights and cameras at runtime
- Repair descriptor heap growth, remove the 10-camera limit, handle window resize
- An entity and component model with ordered update stages (fixed, normal, late), timers, and an answer for the game's coroutines
- A headless mode with no window or GPU: needed for the dedicated server and for automated tests
- An automated test project

**Done when:** a test creates and destroys thousands of objects without errors, and the headless mode runs physics.

### 2. Port the game's standalone code
These parts need almost nothing from an engine, and the original tests show whether the port is right.
- `UnturnedDat` (the `.dat` text format), `SDG.NetPak` (network bit packing), `SDG.NetTransport` (transport interfaces), `SystemEx`

**Done when:** C++ versions of the original `UnturnedDat` and `SDG.NetPak` tests pass.

### 3. Physics the game relies on
Built on PhysX, behind our own `PhysicsWorld` API.
- Character controller: players, zombies and animals all need one
- Triggers and contact events, mesh and heightfield colliders (with holes)
- The game's own layers and collision rules
- Then vehicles with suspension and tyre friction, and ragdoll joints
- Tuning is judged by how it feels to play, not by copying another engine's numbers

**Done when:** in Sandbox, a character walks slopes and steps, and a four-wheel vehicle drives on uneven ground.

### 4. The world: terrain, foliage, lighting
- Terrain in 1024 m tiles: 257 x 257 heights, 8 texture layers, holes, level of detail. The height files are plain 16-bit values, so original maps can be read directly
- Instanced drawing with culling, for foliage and trees
- Directional sun and moon with cascaded shadows, several point and spot lights, day and night, fog
- Transparent objects, water, decals, level-of-detail groups

**Done when:** the terrain of an original map loads and can be flown over at a steady frame rate.

### 5. Audio
High-quality positional sound and environment effects are a priority of the project. This milestone can start as soon as milestone 1 is done, but its environment effects need collision geometry from milestones 3 and 4.

**Libraries (decided):** [Steam Audio](https://valvesoftware.github.io/steam-audio/doc/capi/index.html) for spatial sound and acoustics, and miniaudio for devices, decoding and mixing. Both are in vcpkg at the version this repository pins (4.8.1 and 0.11.25), under Apache 2.0 and public domain / MIT-0 terms.

- **Positioning:** HRTF rendering, so headphones give direction including above, below and behind. Sound sources have size, direction, distance falloff, air absorption and Doppler. The listener follows the camera with smooth movement, and split listeners are possible later
- **Environment:** reflections and reverb calculated from the actual level geometry, so a **tunnel** rings, a small room sounds tight and an open field sounds dry, with no hand-placed zones. Designers can still override it with volumes
- **Obstruction:** walls muffle sound by material (wood, concrete, metal, glass), and sound finds its way around corners and through doors
- **Effect chain:** low-pass and high-pass filters, echo, compressor, underwater and deafened states, per-bus effects, ducking
- **Mixing:** buses for effects, music, voice and UI, priorities, a limit on active voices, streaming for music
- **Performance:** mixing on its own thread with no locks or allocation, expensive simulation on worker threads, with cheap fallbacks for distant sounds and slow machines
- **Tools:** an ImGui panel showing sources, rays, occlusion and load

Steps: device, mixer and basic 3D sources; then HRTF; then occlusion and materials; then reflections and reverb; then sound paths and the debug panel.

**Done when:** in Sandbox with headphones, you can point at a hidden sound with your eyes closed, hear it change behind a wall, and hear clearly when you enter and leave a tunnel, with no clicks or dropouts.

### 6. Content, characters and effects
- Our own asset format with stable IDs, background loading and reusable object templates
- An offline importer from glTF, PNG, DDS, WAV and OGG
- Skinned meshes and animation: layers, blending, per-bone masks, and bone changes from code. ozz-animation is a candidate library
- Particles, and separate cameras for the first-person view and weapon scopes
- Bloom, ambient occlusion, color grading, vignette

**Done when:** a first-person character walks, aims and fires with animation, sound and effects, using only assets from our own pipeline.

### 7. Game UI
- The game draws its UI through one interface of its own, Glazier. Implementing that interface on Teleios lets the game's UI code (over 45,000 lines) keep its structure
- Text with Japanese and Korean fonts, images, scrolling, text input, scaling. ImGui stays for debugging only

**Done when:** the main menu and inventory work.

### 8. Playable single-player slice
- Port in this order: assets and items, level loading, player, inventory, interaction, building, zombies, vehicles
- Navigation for zombies and animals. The original's full pathfinding library is not in the SDK, so this needs a replacement such as Recast/Detour

**Done when:** you can load one map, survive, loot, build, fight and drive, then save and reload.

### 9. Multiplayer (postponed)
**Postponed by decision.** These notes are kept for when it starts.

Base: the **Velox networking files**, `C:\Projects\Velox\src\lib` (`Networking.h`, `Networking.cpp`; read at Velox commit `0402d88`). They already have TCP and UDP client and server classes for Windows and Linux, message framing and TCP heartbeats.

Copy them into `Src/Networking/` and adapt them to the engine's error macros and style. Fix or add these first:
- **Bug, split TCP messages:** `HandlePacketBuffering` stores an incomplete message *after* its header was removed, so the next read takes message bytes for a header. Any message that arrives in pieces is corrupted
- **No size limit:** the length sent by the other side is trusted, so one bad client can make the server buffer data without end
- Overlapping `memcpy` when removing the header; it must be `memmove`
- A normal disconnect is noticed only through the heartbeat timeout, and `TCP_Server_Networking::Listen` blocks until someone connects
- UDP has no reliability, ordering, splitting of large messages or connection handshake, and is IPv4 only
- No encryption or authentication in these classes

Then, on top:
- Reliable and unreliable channels over UDP for gameplay; TCP for login and large transfers
- Movement prediction, interpolation and server-side checks
- Voice chat through the audio engine, positioned in the world
- The dedicated server, using headless mode
- A C++ replacement for the original's network code generator

**Done when:** two clients play on one dedicated server, also with simulated delay and packet loss.

### 10. The rest of the game
Remaining content and menus, the map editor, performance, and mod support as decided.

## What to do next

1. Milestone 1, starting with object removal and headless mode, because everything after it depends on them.
2. Milestone 2 can run in parallel. It is the cheapest way to learn how well the port works.
3. Then the character controller (milestone 3) and the first audio step (milestone 5), which do not depend on each other.
