# 🔥Teleios Engine — DirectX 12 Engine
<div align="center"> 
  <img src="Showcase/sponzaCurtains.jpg" alt="Sponza at night, lit by a few lamps"> 
  <br>
  <br>
  <b>A DirectX 12 game engine in C++23, written from scratch: deferred renderer, physics, 3D audio, animation and networking in one static library.</b> 
</div>


## 🎯 Vision

It started as a place to learn how DirectX 12 really works. Now it is growing towards one goal: everything an open-world multiplayer survival game needs, in a library that a game simply links.

- The low-level parts are ours: render graph, memory, descriptors, frame sync, shaders.
- Where a great library exists, it does the work behind our own interface: PhysX, Steam Audio, Recast, EnTT, libsodium, DLSS.
- A game never sees any of them, only Teleios headers.

What comes next is in the [roadmap](ROADMAP.md).


## 🎮 Try it

Start `Sandbox.exe` and pick a sample:

<div align="center"> 
  <img src="Showcase/launcher.png" width="90%" alt="Window of Sandbox in which a sample is picked"> 
</div>

Each one also starts directly, for example `Sandbox.exe -outdoor`:

| Argument | What you get |
| --- | --- |
| `-outdoor` | A street with sun, cascaded shadows, street lamps and a full day and night |
| `-world-gfx` | 200 000 blades of grass in the wind, a lake, decals and levels of detail |
| `-terrain` | Hills, rock and a path with levels of detail, a hole in the ground. **F** drops a ball, **R**/**T** raise and lower the ground |
| `-ui` | Menus, a HUD and an inventory with drag and drop, at any resolution |
| `-endpoints` | A level and a menu which name endpoints, and what a game gets from them |
| `-navigation` | A crowd finds its way. **B** drops a wall in front of it, **R** and **F** change the ground, left click sends it somewhere |
| `-renderer` | Materials with shaders of their own and passes added by the application. **1** to **7** turn the passes on and off, **8** shows debug lines, **V** a view model |
| `-models` | glTF, FBX and OBJ models |
| `-world` | A map of 2 x 2 km which is streamed around the camera and a car: **V** drives, **T** teleports |
| `-level` | A level from a file: **F** drops a crate, **L** saves it and loads it again |
| `-playground` | Walk, climb, open doors and drive a car. The panel shows the keys, which can be changed |
| `-physics` | Shoot balls at things. **F** shoots, **G** pushes, **R** resets |
| `-particles` | Campfire, explosion, sparks and rain |
| `-animation` | Skinned characters, cross-fades and a crowd |
| `-anim-layers` | Aiming while walking, a weapon with a working scope, mirrors |
| `-picking` | What an editor needs: nothing is simulated, a click picks, **G** moves the picked entity, **P** switches the simulation, the right button looks around. The panel docks |
| `-ragdoll` | Walking characters which fall and get up. Click or **F** pushes one, **H** only a part, **G** gets them up |
| `-ecs` | Entities, components and systems |
| `-audio` | Sound that goes around corners. Put headphones on |
| `-networking` | Server, client and peer to peer, with a simulated bad connection if you like |

Got an RTX card? Add `-upscaler dlss -quality performance` to any of them but networking, or switch it live in the inspector.

**Insert** hides the interface, **Escape** frees the mouse, and **W A S E** with **Space** and **Ctrl** fly the camera, **Shift** makes it faster.


## ✏️ Editor

`Editor.exe` makes the scene files which games load: objects, lights, triggers and sounds placed in the viewport with handles for moving, rotating and scaling, an object tree, an inspector for the components of the engine and of the game, panels for the endpoints and for sky, fog and post process, undo for everything and copies of unsaved work after a crash. It needs no code of the game. It also edits the screens of a game (`.rml` and `.rcss`) in a preview at any resolution, with an element tree, styles and sample data, without typing markup. How to use it is in [BUILDING.md](BUILDING.md#the-editor).

<div align="center">
   <img src="Showcase/editor.jpg" width="90%" alt="The editor with a small map, its panels and the handles of a crate">
</div>

Landscapes are made there too: tiles of terrain which are raised, smoothed, cut and painted with a brush, with grass and trees painted on them.

<div align="center">
   <img src="Showcase/terrain.jpg" width="90%" alt="A small landscape made in the editor: hills with pines, a meadow with grass, a path, sand and the hole of a cellar">
</div>


## 📸 Gallery

<div align="center"> 
   Sponza, ACES tone mapping, bloom and ambient occlusion<br>
   <img src="Showcase/sponzaGallery.jpg" width="45%" alt="Sponza from the upper floor"> 
   <img src="Showcase/sponzaHall.jpg" width="45%" alt="Sponza between the curtains"> 
</div>

<div align="center"> 
   Street, morning and night<br>
   <img src="Showcase/street.jpg" width="45%" alt="Street in the morning with long shadows"> 
   <img src="Showcase/streetNight.jpg" width="45%" alt="The same street at night, lit by lamps"> 
</div>

<div align="center"> 
   Grass, water and decals<br>
   <img src="Showcase/lake.jpg" width="45%" alt="Lake surrounded by grass and trees"> 
   <img src="Showcase/decals.jpg" width="45%" alt="Decals on ground, walls and a metal ball"> 
</div>

<div align="center"> 
   Particles<br>
   <img src="Showcase/campfire.jpg" width="45%" alt="Campfire with smoke and embers"> 
   <img src="Showcase/rain.jpg" width="45%" alt="Rain at night next to a campfire"> 
</div>

<div align="center"> 
   Animation, and a scope which renders its own view<br>
   <img src="Showcase/animation.jpg" width="45%" alt="Fox, astronaut and robot walking"> 
   <img src="Showcase/scope.jpg" width="45%" alt="First-person weapon with a scope in front of two mirrors"> 
</div>

<div align="center"> 
   A glTF chess set and the physics playground<br>
   <img src="Showcase/chess.jpg" width="45%" alt="Chess set of marble"> 
   <img src="Showcase/physics.jpg" width="45%" alt="Boxes, balls, pyramids and a ramp in the physics sample"> 
</div>

<div align="center"> 
   Deferred lighting<br>
   <img src="Showcase/deferred.png" width="45%" alt="Deferred lights"> 
   <img src="Showcase/deferred1.png" width="45%" alt="Deferred colored lights"> 
</div>

<div align="center"> 
   DLSS, zoomed in: a quarter of the pixels, and smoother edges than native<br>
   <img src="Showcase/dlss.png" width="90%" alt="The same street drawn natively, stretched from half the resolution, and upscaled by DLSS"> 
</div>

<details>
<summary><b>From the archive</b>: Sponza with the fog and depth of field of older versions</summary>
<br>
<div align="center"> 
   <img src="Showcase/sponzaFog1.png" width="45%" alt="Sponza scene with fog"> 
   <img src="Showcase/sponzaFog2.png" width="45%" alt="Sponza scene fog variation"> 
   <img src="Showcase/sponzaDepthOfField1.png" width="45%" alt="Depth of field on Sponza"> 
   <img src="Showcase/sponzaDepthOfField2.png" width="45%" alt="Depth of field variation"> 
   <img src="Showcase/sponzaTree.png" width="30%" alt="Sponza with trees"> 
   <img src="Showcase/sponzaTreeFog.png" width="30%" alt="Sponza with trees and fog"> 
   <img src="Showcase/sponzaTreeDepthOfField.png" width="30%" alt="Sponza with trees and depth of field"> 
</div>
</details>


## 🚀 What's inside

### Rendering

- **Deferred PBR** - Metalness-roughness and specular-glossiness materials, with a forward pass for everything transparent.
- **Render graph** - Passes say what they read and write. Root signatures are built from what a draw binds, nobody writes them by hand.
- **Your own passes** - A game adds fullscreen effects or whole passes at five places of the frame, without touching the engine.
- **Bindless textures** - One descriptor heap, materials only pass indices.
- **Automatic instancing** - Alike meshes become one draw, also with a tint and shader data of their own. Objects that don't move cost almost nothing.
- **Light and shadow** - Up to 64 point and 64 spot lights, a sun with 4 shadow cascades, and shadow maps that are only redrawn when something in them changed.
- **Outdoors** - Sky, fog, day and night cycle, grass, trees, water, decals and levels of detail.
- **HDR and post-processing** - Bloom, ambient occlusion, exposure, tone mapping and color grading.
- **Meshes made in code** - Vertices and indices become entities with physics, sound geometry and a place in scene files, and can be replaced while the game runs.
- **Particles** - Up to 200 000 at once, as sprites or meshes, and they collide with the world.
- **DLSS** - Super Resolution and DLAA, with every quality mode and model preset to choose from. It sits behind an interface made for more upscalers to come.

### Everything else

- **Physics** - PhysX 5 with fixed steps and interpolation, so movement is smooth at any frame rate. Joints, events, and queries with any shape.
- **Navigation** - Recast and Detour: tiled meshes from colliders and terrain, rebuilt while the game runs, and crowds which avoid each other.
- **Input** - Keyboard, mouse and Xbox gamepads, with actions which can be rebound.
- **Audio** - Steam Audio with HRTF: walls muffle a sound, open doors let it through, rooms echo.
- **Animation** - Skinning, blending, layers, bone masks, clip events, ragdolls and things held in hands. 1000 animated foxes take 1.4 ms of CPU time.
- **Networking** - Own reliable UDP next to TCP, client-server or peer to peer with hole punching, and entities that sync themselves.
- **Scenes and assets** - Scene files, prefabs and definitions of the game, assets with ids which survive moving a file, and loading in the background while the game runs.
- **Entities** - EnTT behind a small API, with systems, timers and C++23 coroutines.
- **Headless mode** - The same game code without window and GPU, for dedicated servers.
- **Tools** - Scene inspector, CPU and GPU timings of every pass, audio debugger, and lines and shapes for debugging with one call.


## 📁 Project Overview

```
Sandbox/           # The samples above
Editor/            # Scene editor
Tests/             # Automated tests of everything that needs no GPU
Examples/          # Smallest application that uses the engine
Importer/          # Turns source assets into the files the engine loads
AssetImporter/     # Command line tool for that, run by the build
Showcase/          # Images made inside the engine
Assets/            # Models, textures and sounds
VcpkgPorts/        # Packages which vcpkg doesn't have, or not the way we need them
Src/               # Engine source code, built as TeleiosEngine.lib
├─ Graphics/       # Renderer
│ ├─ Core/         # Device, command lists, descriptors, memory
│ ├─ Bindables/    # GPU resources and pipeline bindings
│ ├─ Resources/    # GPU resource wrappers
│ ├─ RenderGraph/  # Passes and the jobs they draw
│ ├─ Upscaling/    # DLSS, and whatever comes next
│ ├─ Profiler/     # CPU and GPU timings
│ └─ Imgui/        # ImGui integration
├─ Scene/          # Entities, components, systems, scene files, prefabs
├─ Assets/         # Ids, asset list, imported files
├─ Serialization/  # Describing, saving and loading types
├─ Ecs/            # Registry, built on EnTT
├─ Physics/        # Physics, built on NVIDIA PhysX
├─ Audio/          # Audio, built on Steam Audio and miniaudio
├─ Navigation/     # Navigation meshes and crowds, built on Recast and Detour
├─ Animation/      # Skeletons, clips and blending
├─ Particles/      # Particle simulation
├─ Networking/     # TCP, UDP and peer to peer
├─ Shaders/        # HLSL shaders, compiled when they are needed and then cached
└─ System/         # Window, input, time, jobs
```

How it all fits together is in [ARCHITECTURE.md](ARCHITECTURE.md).


## 🛠 Building

### 📋 Requirements
- Windows, Visual Studio 2022+
- Git
- Vcpkg
- Developer Mode turned ON
- A GPU with DirectX 12, an RTX card for DLSS

### 📥 Cloning

```bash
git clone https://github.com/TheColGateMann4/Teleios-Engine.git
cd Teleios-Engine
```

Then open `Teleios Engine.sln`, pick `Release | x64` and run `Sandbox`. The first build downloads and compiles all dependencies through vcpkg, so get a coffee. Command line builds, tests and common problems are in [BUILDING.md](BUILDING.md).

### ⚠️ Without Developer Mode enabled, DirectX12 initialization will fail. ⚠️ 

The engine uses a preview version of DirectX 12, which Windows only allows in Developer Mode.


## 📜 License

[Apache 2.0](LICENSE). Libraries and models keep their own licenses. If you release something with DLSS in it, read what NVIDIA asks for in [BUILDING.md](BUILDING.md#release-an-application-with-dlss).
