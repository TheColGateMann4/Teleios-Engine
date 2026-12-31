# Roadmap

**Goal:** Teleios Engine is a C++ library with everything a game needs. The measure is an open-world multiplayer survival game in the style of Unturned: low-poly, large maps, looting, building, zombies, vehicles and dedicated servers. That game is made elsewhere. This file is only about what the engine has to provide for it.

It holds only what is still to be done. How finished systems work is in [ARCHITECTURE.md](ARCHITECTURE.md), and how they were built is in `.ai/tasks/`. **When something is finished, remove it from here.**

## Principles

- **The engine gives the mechanism, the game makes the rules.** Whatever decides how a game feels or plays belongs to the game.
- **A game only needs Teleios headers.** If it has to use PhysX, D3D12 or Winsock by itself, or change engine code, something is missing here.
- **Shown by a sample.** A feature is done when a sample in `Sandbox/` uses it through the public API, and tests cover what needs no GPU. Samples may contain game code, such as a simple character controller. `Src/` may not.
- **It has to work on a server.** What gameplay depends on also runs in `HeadlessApplication`, without a window or a GPU.
- **Our own design.** No code, tools, formats or content of another engine or game. Reference games only show which features are needed, see [the Unturned survey](.ai/research/unturned-engine-requirements.md).

## What belongs where

| Area | Engine | Game |
| --- | --- | --- |
| Physics | Shapes, joints, forces, queries, events | Character controller, vehicles, ragdoll setup, damage |
| World | Scene files, prefabs, terrain, streaming | Maps, spawns, items, what is in a save |
| AI | Navigation mesh, paths, avoidance | Behaviour of zombies and animals |
| UI | Text, controls, layout, focus | Menus, HUD, inventory |
| Networking | Transport, encryption, replication, clock | Prediction, lag compensation, accounts, checks of player actions |
| Voice | Microphone, codec, playback in the world | Who hears whom |
| Weather | Particles, fog, sky, light | When it rains and what that does |

## Decisions to make

| Decision | Needed before | Suggestion |
| --- | --- | --- |
| Scene and asset file format. No serialization library is in `vcpkg.json` | Milestone 2 | Text for sources, binary for what the game loads |
| Mods: what the engine has to support, content only or also code | Milestone 2, since it affects asset ids and formats | Content only at first: several content folders, and ids which can't clash |
| Game UI: own code or a wrapped library | Milestone 4 | Compare both in a short research task |

## Milestones

In order of work. Each ends with something that can be run and checked.

### 1. Physics and input
Physics:
- Casts and overlaps with any shape, and the vector which pushes a shape out of what it overlaps. Today there are only rays, sphere casts, and overlaps of spheres and boxes
- Trigger and contact events
- Mesh colliders, static and convex, and several shapes for one body
- Force at a point, torque, center of mass, damping and locked axes
- Joints with limits

Input and window:
- Mouse wheel, text input and gamepads
- Input actions which can be rebound
- Fullscreen, and VSync which can be turned off. `Present` always waits for it today

**Done when:** a sample has a walking character with slopes and steps, a door opened by a trigger, a simple vehicle and a chain of joints, all written without PhysX headers.

### 2. Scenes and assets
- Save and load scenes, with a format version and stable ids. Components of the game can be registered and are saved too
- Keep source data which can't be read back today: paths of materials and audio clips
- Assets with stable ids, prefabs, and a data format for definitions made by the game
- Loading in the background without stalls, on a job system which games can use too
- Model geometry without `Graphics`, so a dedicated server has the same colliders as its clients. `AddModelFromFile` needs a GPU today
- An offline importer from glTF, FBX, PNG, DDS, WAV and OGG. OGG can't be played yet

**Done when:** a level made of models is loaded from a file by a client and by a headless server, both with the same colliders, and saving then loading gives the same scene.

### 3. Large worlds
- Terrain in tiles: heightmap, several texture layers, holes, level of detail, heightfield collider
- Loading and unloading of world regions around given points, also on a server with several players

**Done when:** a camera and a physics body cross a map of several tiles without stalls and at a steady frame rate.

### 4. Game UI
Separate from ImGui, which stays for tools.
- Text, with Japanese and Korean fonts, images, buttons, scrolling, text input, drag and drop
- Scaling with the resolution, and focus shared correctly with game input

**Done when:** a sample shows a menu, an overlay and a grid with drag and drop, at several resolutions.

### 5. Open renderer
Today passes, `JobType` and material shaders are fixed in the engine.
- Materials with shaders of the application, from more than one shader folder
- Passes added by the application at fixed places in the frame
- Properties for each instance, such as a tint, in a buffer with the same index as the transform
- Meshes from vertices and indices made in code
- Lines and shapes for debugging, drawn with one call

**Done when:** a sample adds a material shader, a pass and a generated mesh without a change in `Src/`.

### 6. Animation and navigation
- Whole poses set from code, for ragdolls. Overrides can only turn joints today
- Events at times of a clip, such as footsteps
- Navigation mesh built from colliders and terrain, also in parts at runtime, with path finding and avoidance (Recast/Detour is a candidate)

**Done when:** a crowd finds its way around an obstacle which appears at runtime, and an animated character falls as a ragdoll.

### 7. Networking and voice
- A filter which decides for each connection which entities it gets. Today everyone gets all of them
- Replicated entities with a parent
- A tick clock shared by server and clients, as a base for prediction and lag compensation in the game
- Encryption with libsodium: key exchange, authenticated encryption, protection against replays, for TCP, UDP and peer to peer
- A hook to accept or refuse a connection by the credentials it brings. **No public test before this and encryption are done**
- Voice: microphone, codec, and audio sources which are fed while they play

**Done when:** two clients play on one server with encrypted traffic, also with simulated delay and loss, tampered or replayed data is rejected, and each only receives what is near it.

### 8. Scene editor
An application of its own, on the scene files of milestone 2.
- Object tree, inspector, picking, move / rotate / scale gizmos
- Create, duplicate and delete, with undo and redo
- Terrain and foliage brushes
- Components and tools of the game can be added
- Play and stop, returning to the saved state

**Done when:** a new map is built, saved and played without writing code.

## Small open items

- [ ] Listening test of `Sandbox.exe -audio` with headphones
- [ ] rapidjson as a dependency of our own in `vcpkg.json`. It is only there because assimp needs it
- [ ] Log to a file, for the engine and the game. Messages of Steam Audio and warnings of PhysX only go to the debugger output today
- [ ] Performance on slower machines

## Postponed

- Morph targets, moving the host of a peer session to another machine, changing the owner of replicated entities

Other known problems are in [ARCHITECTURE.md, section 9](ARCHITECTURE.md).
