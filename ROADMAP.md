# Roadmap

**Goal:** Teleios Engine is a C++ library with everything a game needs. The game which drives it is an open-world multiplayer survival game in the style of Unturned: low-poly, large maps, looting, building, zombies, vehicles and dedicated servers.

This file holds only what is still to be done. How finished systems work is in [ARCHITECTURE.md](ARCHITECTURE.md), and how they were built is in `.ai/tasks/`. **When something is finished, remove it from here.**

## Principles

- **The game decides.** An engine feature is built when the game needs it, and counts as done when the game uses it.
- **Our own design.** No code, tools, formats or content of another engine or game. Reference games only show which features are needed, see [the Unturned survey](.ai/research/unturned-engine-requirements.md).
- **Our own API, good libraries underneath.** Games only see Teleios headers.
- **The server is in charge from the start.** Gameplay code runs on the server, also in single-player, so multiplayer is not added afterwards.

## Decisions to make

| Decision | Needed before | Suggestion |
| --- | --- | --- |
| Mods: supported or not, and content only or also code | Milestone 4, since it affects asset ids and formats | Content only at first |
| Scene and asset file format. No JSON or serialization library is in `vcpkg.json` | Milestone 4 | Text for sources, binary for what the game loads |
| Game UI: own code or a wrapped library | Milestone 6 | Compare both in a short research task |

## Milestones

In order of work. Each ends with something that can be run and checked.

### 1. A game outside this repository
- A game repository with the engine as a git submodule: client on `Application`, dedicated server on `HeadlessApplication`, and a library with the gameplay code they share
- Building from another solution: include paths depend on `$(SolutionDir)`, and system libraries are listed in `Sandbox.vcxproj`. Move both to a `.props` file which applications import
- Asset and shader folders set by the application. In Debug, `../../` is fixed in the code for shaders, textures and models

**Done when:** the game builds in its own solution in Debug and Release, opens a resizable window, and its server starts without a GPU.

### 2. A player in a level
- Character controller: slopes, steps, crouching, jumping, pushing bodies. Zombies and animals use it too
- Trigger and contact events
- Mesh colliders, static and convex
- First-person camera and rebindable input actions

**Done when:** a player walks through a small level made of models, and a trigger opens a door.

### 3. Daylight
- Directional sun and moon with cascaded shadows
- Several point and spot lights shaded, with shadows for a chosen few. Today only the oldest light is shaded
- Day and night cycle, distance fog
- Transparent objects
- Material colors of untextured models, which are black today

**Done when:** an outdoor level looks right at noon, at night and with several lamps lit.

### 4. Scenes and assets
- Save and load scenes, with a format version and stable ids: hierarchy, transforms, models, shapes, materials, lights, cameras, physics bodies and audio
- Keep source data which is lost today: path and import scale of a model, texture folder of a material, description of a physics body
- Assets with stable ids, reusable object templates, and definitions of items and objects as data
- Loading in the background, without stalls
- An offline importer from glTF, PNG, DDS, WAV and OGG. OGG can't be played yet

**Done when:** the level of milestone 2 is loaded from a file, and saving then loading gives the same scene.

### 5. Open world
- Terrain in tiles: heightmap, several texture layers, holes, level of detail, heightfield collider
- Foliage and trees: instanced, culled by distance
- Level of detail for models, and loading of world regions around the player
- Water and decals

**Done when:** a player crosses a map of several tiles on foot, without stalls and at a steady frame rate.

### 6. Game UI
Separate from ImGui, which stays for tools.
- Text, with Japanese and Korean fonts, images, buttons, scrolling, text input, drag and drop
- Scaling with the resolution, and focus shared correctly with game input

**Done when:** a main menu, HUD and inventory work.

### 7. Characters and items
- Animation layers, bone masks and bone changes from code, for aiming and holding items while walking
- A separate first-person view model camera, and weapon scopes
- Particles
- Ragdolls, which need physics joints

**Done when:** a character walks, aims and fires with animation, sound and effects, and falls as a ragdoll.

### 8. Survival slice
Mostly game code. The engine adds what turns out to be missing.
- Items, inventory, interaction, health and hunger, crafting, building
- Zombies and animals, with navigation (Recast/Detour is a candidate)
- Vehicles with suspension and tyre friction
- Saving and loading of the world and players

**Done when:** you can loot, build, fight and drive on one map, then save and continue.

### 9. Public multiplayer
Local play on a dedicated server is part of every milestone from 2 on. This one makes it safe and smooth over the internet.
- Encryption with libsodium: key exchange, authenticated encryption, protection against replays, for TCP, UDP and peer to peer
- Player authentication. **No public test before these two are done**
- Movement prediction and checks on the server
- Sending only what is near a player
- Voice chat, positioned in the world through the audio engine

**Done when:** two clients play on one server with encrypted traffic, also with simulated delay and loss, and tampered or replayed data is rejected.

### 10. Map editor
An application of its own, on the scene files of milestone 4. It can start earlier if building maps in code slows the game down.
- Object tree, inspector, picking, move / rotate / scale gizmos
- Create, duplicate and delete, with undo and redo
- Terrain and foliage brushes, spawn points
- Play and stop, returning to the saved state

**Done when:** a new map is built, saved and played without writing code.

### 11. Polish
- Bloom, ambient occlusion, color grading, vignette
- Weather
- Mod support, as decided
- Performance on slower machines

## Small open items

- [ ] Listening test of `Sandbox.exe -audio` with headphones
- [ ] rapidjson as a dependency of our own in `vcpkg.json`. It is only there because assimp needs it
- [ ] Properties for each instance, such as a tint, in a buffer with the same index as the transform

## Postponed

- **FBX import**, with [ufbx](https://github.com/ufbx/ufbx). glTF covers models and animations. Until then `.fbx` files should be refused with an error, not silently ignored
- Morph targets, moving the host of a peer session to another machine, changing the owner of replicated entities

Other known problems are in [ARCHITECTURE.md, section 9](ARCHITECTURE.md).
