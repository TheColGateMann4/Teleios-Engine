# Threads and what blocks a frame while loading

Checked at: afacff3 (2026-12-31)
Covers: Src/Application.cpp Src/Scene/Scene.cpp Src/Scene/ModelImporter.cpp Src/Scene/Material.cpp Src/Graphics/Core/ResourceList.h Src/Graphics/Core/UploadRing.cpp Src/Graphics/Core/PipelineState.cpp Src/Graphics/Bindables/Texture.cpp Src/Graphics/Bindables/Shader.cpp Src/Graphics/Resources/GraphicsTexture.cpp Src/Graphics/Resources/GraphicsBufferSuballocator.cpp Src/Graphics/Profiler/CPUProfiler.cpp Src/Audio/SteamAudio/SteamAudioSimulation.cpp Src/Physics/PhysX/PhysXWorld.cpp Src/Networking/Socket/Socket.cpp Src/Error/ErrorHandler.h
Uncommitted at the time: none

Outdated since imported files (part 6 of milestone 2): the readers of source files and `TextureProcessor` are in `Importer/`, `TextureCache` is gone, and the engine loads models and textures through `Src/Assets/`. Recheck findings about those.

Shortened by the main agent from the reply of the researcher.

## Threads today

- No thread pool, job type or `std::async`. Threads: audio device (miniaudio), one reflections worker (`SteamAudioSimulation.cpp:68`), 2 PhysX workers (`PhysXWorld.cpp:188`), one detached thread for each host name lookup (`Socket.cpp:320`).
- Exceptions don't cross threads anywhere. `ErrorHandler::Exception` does not derive from `std::exception`. `Application::Run` catches nothing, `WinMain` of Sandbox does (`EntryPoint.cpp`).

## Order of work of `AddModelFromFile` during `OnUpdate`

All on the main thread, all within one frame.

1. At once: assimp or ufbx, `Material` with metadata of each texture (each file is opened up to three times), **DXC compile** of new shader permutations in the `Shader` constructor (`Shader.cpp:71`), vertex building, buffer pushes.
2. In the next `Scene::Update`: decode, mips, BC compression, upload and cache write of every new texture (`Texture.cpp:371-420`), then root signatures and **PSO creation** (`RenderGraphicsGeometryJob.cpp:105-152`).

Only measurement in the docs: 484 ms once for 100,000 new cubes. No step is measured alone.

## What may run on a worker

- Free of shared state: file reading, model parsing, vertex building, DirectXTex decode, mips, compression, DXC compile of text.
- Main thread only: `Scene`, `Registry`, `ResourceList` (static map, no lock), `Pipeline`, `DescriptorHeap`, `ConstantBufferHeap`, suballocators, `UploadRing`, `FrameResourceDeleter`, `CPUProfiler` (no lock, no check of the thread), `AnimationImporter::LoadAnimationSet` (static cache).

## Uploads

- Textures: a temporary upload buffer for each mip, released after the frame (`GraphicsTexture.cpp:182-196`). `Texture` only takes a path, so decoded pixels can't be handed in.
- Vertices and indices: up to 64 KB through `UploadRing`, larger ones with a buffer of their own. No limit for each frame.
- `GraphicsBufferSuballocator` grows to exactly the needed size and copies the whole old buffer each time (`:174-179`), so the cost follows the size of the scene, not of the new model.

## Shaders and PSOs

- Compiled in every run, without a cache on disk. In memory they are shared by name and macros. Debug compiles twice (`Shader.cpp:156-180`).

## COM

- WIC needs COM on each thread which decodes. The engine calls `CoInitializeEx` only for screenshots (`Graphics.cpp:192`). On the main thread it is probably miniaudio which does it (inferred).

## Unknown

- Cost of each step, internals of the descriptor and constant buffer heaps.
