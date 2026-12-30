# Roadmap: from renderer to an engine that can host Unturned

**Goal:** Teleios Engine is a C++ library with everything a game needs, and a C++ rewrite of Unturned runs as an application on top of it.

## Principles

- **No Unity.** Teleios does not use, need or imitate Unity: not at runtime, not in the tools, not in the build. The original source shows *what the game does*. How the engine does it is our own design.
- **Our own API, good libraries underneath.** If the game needs something, the engine exposes it. Where a proven library does the hard part, use it, but wrap it so that games only see Teleios headers.
- **Audio is a headline feature**, not an afterthought. See milestone 5.

Milestones are in dependency order. Each ends with something that can be run and checked. Facts about the game come from [the requirements report](.ai/research/unturned-engine-requirements.md), checked at U3-SDK commit `b54458b`.

## The size of the job

- The U3 SDK is about 439,000 lines of C# in total. The main game assembly is about 375,000.
- Today Teleios is a renderer. It has no animation, terrain or game UI, and physics is only starting.
- So the engine grows **alongside** the port: build a system, port the game code that needs it, and check it against the original.

## Decisions to make early

These can stop or reshape the project, so settle them before milestone 6.

1. **License.** The U3 SDK license allows a modified game ("Mod") only free of charge and non-commercially, on Windows, macOS and Linux, with its license and notices included. It bans console, mobile and cloud versions, even as a reimplementation. A C++ translation most likely counts as such a modification. Asking Smartly Dressed Games before publishing anything is the safe route. Until then, the port stays in its own repository and no game code enters this one.
2. **Game content.** The original models, textures and sounds are stored in Unity's own bundle format. Because Teleios stays separate from Unity, the engine gets its own asset format, filled from standard files: glTF, PNG, DDS, WAV, OGG. The consequence is that original art does not load by itself. It needs either new content or a standalone extraction tool outside the engine, and the license question applies to both the art and the tool.
3. **Mods.** The original loads C# modules and Unity bundles made by the community. Teleios will not run them. Decide whether the port gets its own mod system.
4. **Multiplayer.** The plan uses our own protocol, built on the engine's networking module (done, item 7). The port therefore cannot join original servers.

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
- Done: create **and destroy** objects, lights and cameras at runtime
- Done: the 10-camera limit is gone (128 camera slots, of which a light takes 6)
- Done: repair descriptor heap growth (`DescriptorAllocator`, master/visible sync, dedicated ImGui heap), handle window resize (`Window`, `Graphics::Resize`, `RenderGraph::OnResize`, dynamic `ViewPort`, camera aspect ratio)
- Done: an entity and component model (next work, item 1) with ordered update stages (fixed, normal, late)
- Done: timers (`TimerScheduler`, `Scene::DestroyAfter`, scaled/realtime) and C++23 coroutines (`Coroutine`, `CoroutineScheduler`) wired into both `Application` and `HeadlessApplication`
- Done: a headless mode with no window or GPU (`HeadlessApplication`), for the dedicated server and automated tests
- Done: an automated test project, `Tests`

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
**Status:** the engine module works and is connected to scenes. What is left is in next work, item 2.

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
- Skinned meshes and animation, on top of next work, item 6: layers, blending, per-bone masks, and bone changes from code. ozz-animation is a candidate library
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

### 9. Multiplayer
The general networking module is done, see item 7. The game's multiplayer below stays **postponed by decision** and is built on that module.

- Done with item 7: reliable and unreliable delivery over UDP, peer to peer, and entity sync of transforms with interpolation
- Encryption and authentication
- Movement prediction and server-side checks
- Voice chat through the audio engine, positioned in the world
- The dedicated server, using headless mode
- A C++ replacement for the original's network code generator

**Done when:** two clients play on one dedicated server, also with simulated delay and packet loss.

### 10. The rest of the game
Remaining content and menus, the map editor, performance, and mod support as decided.

## Next work

Engine features chosen to be done next. They cut across the milestones above.

### 1. ECS (done)
**Status:** done and checked in Debug and Release, see [the ECS task](.ai/tasks/2026-12-30-ecs.md). Two follow-ups below stay open.

Replace the `SceneObject` class hierarchy with entities, components and systems. First by decision, because audio, serialization, the editor and animation all attach to scene objects.
- Components for transform, hierarchy, mesh, material, light, camera, physics and audio, each of them serializable
- Entities can be created and destroyed at any time. Today an object's index is fixed at startup and baked into its root constant
- Replaces the separate lists in `Scene` (objects, cameras, lights, visibility) and the link from a physics body back to its object
- Ordered update stages (fixed, normal, late), as in milestone 1
- Decided: EnTT, behind `Src/Ecs/Registry.h`

**Performance follow-up.** With 1,000 objects the CPU time shown by the profiler goes from 0.6 to 3.0 ms. In this order, so the later steps can be measured:
- [x] Make the CPU counter include `Render`, and add timings per section: the "Performance" window. The 0.6 and 3.0 ms above were measured without `Render`
- [x] Only sort meshes when there are new ones. Jobs created together also share root signature and pipeline state lookups
- [x] Draw only the visible inspector rows, and cache the order
- [x] Skip unchanged transforms, and skip shadow visibility when shadows aren't redrawn. With 100,000 cubes standing still, CPU time went from 15 to 2.5 ms
- [x] Instancing: objects with the same mesh, material and pipeline state are automatically drawn with one call per pass. With 100,000 cubes, render CPU time went from 143 to 0.7 ms
- [ ] Properties for each instance, such as a tint, read by the shader from a per-object buffer with the same index as the transform
- [ ] Let instanced objects be skinned, once the animation system (item 6) exists: bone matrices of all instances in one shared buffer, so a crowd of the same model can play different animations

**Done when:** the Sandbox scenes run on ECS, and the old hierarchy is gone.

### 2. Fix the remaining audio issues
Plan, decisions and results: [the audio task](.ai/tasks/2026-12-29-audio.md).
- [x] Connect it: `AudioSystem` in `Application`, the listener on the active camera, sources and acoustic geometry as components
- [x] `Sandbox.exe -audio` sample, and offline tests that confirm HRTF, occlusion and reflections by numbers
- [x] Reflections have a direction (ambisonics order 1). The crash in Release is fixed by a patched Steam Audio port in `VcpkgPorts/`
- [x] Distance attenuation is no longer requested from Steam Audio: the engine's own curve is used
- [x] Describe the module in `ARCHITECTURE.md`
- [ ] Listening test with headphones
- [x] Smooth panning in speaker mode, by another patch in the port
- [x] A listener teleport, so camera jumps don't bend the pitch
- [x] Reflections for short sounds
- [x] Balance after the first listening test: reflections no longer cover the direct sound, and they, echo and reverb are blocked together with their sound
- [x] Sound through doorways and around corners, see [the pathing research](.ai/research/steam-audio-pathing.md) and [the sound paths task](.ai/tasks/2026-12-30-sound-paths.md). Verified in Debug and Release with `Tests/Src/AudioPathTests.cpp` and symmetric default HRTF patch (`fix-symmetric-hrtf.patch`)
- [x] Remaining milestone 5 items: ducking, voice limit with priorities, reverb override volumes, underwater and deafened presets, cheap fallbacks for distant sounds, and the ImGui debug panel (`AudioDebugWindow`). Verified in Debug and Release (`Tests.exe` 116/116)

**Done when:** the audio sample passes the milestone 5 listening test, except for features moved to a later step on purpose.

### 3. Scene serialization
Part of the engine itself, so every application and the editor use the same code.
- Save a scene to a file and load a scene from a file, with a format version and stable object IDs
- A **default scene** file, loaded when the application does not ask for another one
- Covers entities and their hierarchy, transforms, models, basic shapes, materials, lights, cameras, physics bodies and audio sources
- Keep the source data that is lost today: a model's file path and import scale, the folder of a material's textures, and the description a physics body was created from
- Store entities as lists of components, as the ECS (item 1) holds them
- To decide: the file format. No JSON or serialization library is in `vcpkg.json` yet

**Done when:** the Sandbox scene is loaded from a file instead of being built in code, and saving then loading it gives the same scene.

### 4. Scene editor
Built on item 3: it opens, edits and saves the same scene files.
- Object tree, inspector, picking in the viewport, move / rotate / scale gizmos
- Create, duplicate and delete objects, with undo and redo
- Play and stop, returning to the saved state
- An application of its own that links the engine, like Sandbox. ImGui is fine here, since this is a tool
- Needs object, light and camera creation and removal at runtime (milestone 1)

**Done when:** a new scene can be built, saved and opened in Sandbox without writing code.

### 5. FBX support
With [ufbx](https://github.com/ufbx/ufbx) (MIT or public domain), in a workflow like the current assimp one: `ModelImporter` reads the file, adds cameras, lights and materials to the scene, then walks the nodes and creates a model for each. Today `.fbx` files are accepted and silently ignored.
- `Model` takes assimp types in its constructor. Put engine-side mesh and node data in between, so both importers feed the same code
- ufbx converts to left-handed axes and metres and fills in missing normals through its load options. Triangulation and index buffers are separate calls. Tangents and merging of small meshes are left to us
- Embedded textures, and the skin and animation data that item 6 needs
- assimp stays for `.obj` and `.gltf`
- ufbx has no vcpkg port. It is one `.h` and one `.c` file, so add it through an overlay port in this repository, or as copied sources

**Done when:** the same model exported as glTF and as FBX looks the same in Sandbox.

### 6. Animation system
Reads animations from model files and plays them. Nothing exists yet: vertices have no bone data and the importer skips bones and animations.
- Read skeletons, skin weights and animation clips from glTF (assimp) and FBX (item 5) into one engine format
- Skinning on the GPU, applied in the depth, shadow and G-buffer passes alike, because the G-buffer tests depth with `Equal`
- Play, pause, loop, speed and cross-fade, as an ECS component
- Layers, bone masks and bone changes from code follow in milestone 6

**Done when:** a skinned character from a glTF file and one from an FBX file play and blend two animations, with correct shadows.

### 7. Networking (done)
Built on 2026-12-30, with more than planned here: reliable UDP, peer to peer and entity sync. How it works: `ARCHITECTURE.md`. Decisions: `.ai/tasks/2026-12-30-networking.md`. The text below is the original plan.

Abstract networking in `Src/Networking/`, structured like physics and audio: engine and game code see only engine types, never sockets.

**Reference:** the Velox files [`Networking.h`](https://github.com/TheColGateMann4/Velox/tree/master/src/lib/Networking.h) and [`Networking.cpp`](https://github.com/TheColGateMann4/Velox/tree/master/src/lib/Networking.cpp) (read at commit `0402d88`). Keep their design: small client and server classes for TCP and UDP with `Connect`, `Listen`, `Send` and `Receive`, message framing and heartbeats, on Windows and Linux.

**Client and server are decoupled** into two files that do not include each other. The little they share (packet header, message types, framing, socket wrapper) goes into a common file.

**Message types**, new compared with Velox:

| Type | Meaning | Answer |
| --- | --- | --- |
| Indication | One-way notice | None |
| Request | Asks the other side for something | Exactly one Confirmation or Rejection |
| Confirmation | The request succeeded, with result data | None |
| Rejection | The request was refused, with a reason | None |

- Both client and server can send all four
- Every request has an ID, repeated in its answer, so several can be open at once. A request without an answer ends in a timeout, and a lost connection ends all open ones
- Typed packets with a handler per packet type, on top of the raw bytes that Velox sends
- Requests need reliable delivery, so they start on TCP. UDP carries indications until it has a reliable channel (milestone 9)

Do not carry over these Velox problems:
- **Split TCP messages:** `HandlePacketBuffering` stores an incomplete message *after* its header was removed, so the next read takes message bytes for a header. Any message that arrives in pieces is corrupted
- **No size limit:** the length sent by the other side is trusted, so one bad client can make the server buffer data without end
- Overlapping `memcpy` when removing the header; it must be `memmove`
- A normal disconnect is noticed only through the heartbeat timeout, and `TCP_Server_Networking::Listen` blocks until someone connects
- UDP is IPv4 only

**Done when:** a server without a window and two clients exchange all four message types, including a rejected and a timed-out request, and messages split into pieces arrive intact.

### Order

- ECS (1) comes first, so the work after it is not written twice
- The editor (4) needs serialization (3), and FBX animations (6) need FBX import (5)
- Networking (7) is done

After that, continue with the standalone game code of milestone 2 and the character controller of milestone 3 (all milestone 1 items are now done).
