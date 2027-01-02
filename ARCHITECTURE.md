# Teleios Engine: Architecture

How the engine works today, written so a contributor (human or AI) can make a correct change without reading the whole repo. Style rules are in [CODE_STYLE.md](CODE_STYLE.md).

Sections 5, 6 and 9 were checked against the source with upscaling (December 2026). If the code and this file disagree, the code wins: fix this file in the same change.

## 1. Where to look

| I want to change... | Start in |
| --- | --- |
| Test scene, entry point | `Sandbox/Src/` |
| Main loop, generic hotkeys, application hooks | `Src/Application.cpp` |
| Keyboard, mouse, gamepads, actions which can be rebound | `Src/System/Input.cpp`, `Src/System/InputActions.cpp`, `Src/System/Gamepad.cpp` |
| Window, fullscreen, window messages | `Src/System/Window.cpp` |
| Physics | `Src/Physics/` (interface), `Src/Physics/PhysX/` (implementation), `Src/Scene/Systems/PhysicsSystem.cpp` (link to entities), `Src/Scene/PhysicsJoints.cpp` (joints which are saved) |
| Endpoints: names in scene files and UI files which a game listens to | `Src/System/EventHub.cpp`, `Src/Scene/SceneEndpoints.cpp`, `Src/Scene/Components/EndpointComponent.h`, `Src/Ui/RmlUi/UiEndpoints.cpp` |
| UI screens which a scene file names, loaded and closed with their entities | `Src/Scene/SceneUi.cpp`, `Src/Scene/Components/UiDocumentComponent.h` |
| User interface of a game (menus, HUD) | `Src/Ui/` (interface), `Src/Ui/RmlUi/` (RmlUi behind it), `Src/Graphics/Ui/` and `RenderPass/UiPass.cpp` (drawing), `Sandbox/Ui/` (documents of the sample) |
| Changing `.rml` and `.rcss` files, previews of documents (editors) | `Src/Ui/UiSource.cpp`, `UiStyleSource.cpp`, `UiPreviewModel.cpp`, `Src/Ui/RmlUi/UiEditing.cpp` |
| Path finding, crowds, navigation meshes | `Src/Navigation/` (mesh, crowd), `Src/Scene/Systems/NavigationSystem.cpp` (link to entities) |
| Saving timers and coroutines | `Src/Scene/SceneActions.cpp` (registry of named actions), `SceneActionTypes.cpp` (in scene files) |
| Terrain, painted plants | `Src/Terrain/` (tiles, queries, levels of detail, `.terrain` files, colliders, `PaintedFoliage`), `Src/Scene/PaintedFoliageSystem.cpp`, `RenderPass/TerrainPass.cpp` and `Terrain*.hlsl*` (drawing), `Importer/TerrainImport.cpp` (from heightmap pictures) |
| Audio | `Src/Audio/` (interface), `Src/Audio/SteamAudio/` (implementation), `Src/Scene/Systems/AudioSceneSystem.cpp` (link to entities) |
| Imported audio files | `Src/Assets/AudioFile.cpp`, `Importer/AudioImport.cpp`, `Src/Audio/SteamAudio/SteamAudioVfs.cpp` (streams) |
| Networking | `Src/Networking/` (interface), `Src/Networking/Socket/` (implementation), `Src/Scene/Replication/` (entity sync) |
| Animation | `Src/Animation/` (data, sampling, sharing of sets), `Src/Scene/Systems/AnimationSystem.cpp` (playback on entities), `Src/Scene/Ragdolls.cpp` (falling characters), `Src/Scene/SkinMatrixStorage.cpp` and `Src/Graphics/Bindables/SkinBuffers.cpp` (matrices for the GPU) |
| Describing types, saving and loading objects, also without their C++ types (`DynamicObject`, `TypeSchema`) | `Src/Serialization/` |
| Prefabs: saving an entity with its children and adding copies | `Src/Scene/Prefab.cpp` |
| Entities as bytes which keep their ids (undo, duplicate) | `Src/Scene/SceneFragment.cpp` |
| Scene editor (`Editor.exe`) | `Editor/Src/`, see "Editor" |
| Loading models, prefabs and scenes in the background | `Src/Scene/AssetPreparation.cpp` |
| Large maps: loading and unloading regions around points | `Src/Scene/WorldStreaming.cpp`, `Src/Scene/WorldDescription.cpp` |
| Large maps in the editor: map, regions, neighbours | `Editor/Src/EditorWorld*`, `EditorRegions.cpp`, `EditorNeighbours.cpp`, see "Editor" |
| Saving and loading scenes, which components can be saved | `Src/Scene/SceneFile.cpp`, `Src/Scene/ComponentTypes.cpp`, `Src/Scene/ComponentDescriptions.cpp` |
| Components of games in an editor: kept as data, edited without their types | `Src/Scene/Components/DataComponents.cpp`, `Src/Scene/ComponentAccess.cpp` |
| Editing bodies, meshes, decals and audio sources, the object menu of an editor | `Src/Scene/PhysicsBodyEditing.cpp`, `Src/Scene/LiveMeshes.cpp`, `Src/Scene/AssetComponentEditing.cpp`, `Src/Scene/SceneObjects.cpp` |
| Materials which change while running, and for an editor | `Src/Scene/MaterialAccess.cpp`, `Src/Scene/SceneMaterials.cpp` (`Scene::ReplaceMaterial`), `Material::SetValues` |
| Objects which components of scene files share, such as decal materials and audio clips | `Src/Scene/SceneTables.cpp`, `Src/Scene/SceneTableTypes.cpp` |
| Asset ids, the asset list, imported files | `Src/Assets/` |
| Definitions (values of a game in `.data` files), references to assets | `Src/Assets/DataTypes.cpp`, `Src/Assets/DataFile.cpp`, `Src/Assets/AssetReference.h`, `Importer/ObjectImport.cpp` |
| Importing assets, the `AssetImporter` tool | `Importer/`, `AssetImporter/` |
| Worker threads, work for the main thread | `Src/System/JobSystem.cpp` |
| Log file, messages of the engine and the game | `Src/System/Log.cpp` |
| Running without a window or GPU | `Src/HeadlessApplication.cpp` |
| Automated tests | `Tests/Src/`, one file per topic |
| Entities, components, update stages | `Src/Ecs/`, `Src/Scene/Components/`, `Src/Scene/Systems/` |
| Lines and shapes for debugging | `Src/Scene/DebugDraw.cpp` (what is drawn), `RenderPass/DebugDrawPass.cpp` and `VS_DebugLine.hlsl` (drawing) |
| Creating cameras, lights and basic shapes | `Src/Scene/EntityFactory.cpp`, `Src/Scene/PrimitiveMesh.cpp` |
| Meshes from vertices and indices made in code | `Src/Scene/MeshGeometry.cpp` (data, normals, tangents, physics and audio), `Src/Scene/GeneratedMesh.cpp` (GPU buffers, also of basic shapes), `Src/Scene/MeshReplacement.cpp` |
| Hierarchy and inspector window | `Src/Scene/SceneInspector.cpp` |
| Rays from the screen, picking | `Src/Scene/ScenePicking.cpp` |
| Pass order, render targets, pass inputs | `Src/Graphics/RenderGraph/RenderGraph.cpp` (`Initialize`) |
| A fullscreen effect | `Src/Graphics/RenderGraph/RenderPass/Fullscreen/` (`SkyboxPass` is the best template) |
| A pass of an application, without a change in `Src/` | `Renderer::AddPass`, `RenderStage.h`, `RenderPassResources.h`, `RenderStages.cpp`, `RenderPass/Fullscreen/FullscreenEffectPass.cpp`, `Src/Shaders/Effect.hlsli` |
| A pass that draws scene meshes | `Src/Graphics/RenderGraph/RenderPass/Geometry/` |
| How one draw is recorded, PSO / root signature building | `Src/Graphics/RenderGraph/RenderJob/` |
| Order of the scene update, runtime creation and destruction | `Src/Scene/Scene.cpp` |
| Surface shaders of an application (materials with their own HLSL) | `Src/Scene/SurfaceShader.cpp` (registry), `Src/Shaders/Surface.hlsli`, `Material.cpp`, `Mesh::CreateSurfaceTechnique`, `SurfaceEmissivePass`, `Src/Scene/SceneSurfaceTable.cpp` (scene files), `Sandbox/Shaders/` |
| Folders shaders are searched in | `Src/System/ContentPaths.cpp` |
| Model loading and material properties | `Importer/ModelReader.cpp` (source file to plain data, `ModelData.h`), `Src/Assets/ModelContent.cpp` (imported file), `Src/Scene/ModelImporter.cpp` (data to entities), `Src/Scene/ModelMesh.cpp`, `Src/Scene/Material.cpp`, `Src/Scene/MaterialProperties.h` |
| Texture indices passed to shaders | `Src/Graphics/Bindables/MaterialBindings.cpp` |
| Texture mips and compression | `Importer/TextureProcessor.cpp` (source to pixels), `Importer/TextureImport.cpp` |
| Texture loading and upload | `Src/Graphics/Bindables/Texture.cpp`, `Src/Assets/TextureFile.cpp` |
| Shader compilation | `Src/Graphics/Bindables/Shader.cpp` |
| Compiling with DXC and the cache of compiled shaders | `Src/Graphics/Core/ShaderCompiler.cpp`, `Src/Graphics/Core/ShaderCache.cpp` |
| Preparing textures and shaders in jobs | `Src/Graphics/Core/PreparedResources.h`, `Texture::Prepare`, `Shader::Prepare`, `Material::Prepare` |
| GPU memory, descriptors, frame sync | `Src/Graphics/Core/`, `Src/Graphics/Resources/` |
| Lighting math | `Src/Shaders/Lighting.hlsli`, `Src/Shaders/PS_Lightning.hlsl` |
| Upscalers and their settings | `Src/Graphics/Upscaling/` (interface, settings, system), `Src/Graphics/Upscaling/DLSS/` |
| Motion vectors | `Src/Scene/TransformHistory.cpp`, `Src/Scene/CameraHistory.h`, `VelocityPass` and its siblings, `Src/Shaders/Velocity.hlsli` |
| Performance window, CPU and GPU timings | `Src/Graphics/Profiler/` |

"Lightning" in names means lighting, and "Technology" in `PrimitiveTechnology` means topology. Both are established names: do not rename them in passing.

## 2. Library and ownership

The solution has six projects. `Editor` is the scene editor (see "Editor"). `Teleios Engine` is a **static library** (`TeleiosEngine.lib`). `Sandbox` is an application that links it and holds the entry point and the test scenes. `Tests` is a console program with the automated tests. `Importer` is a static library which imports assets, and `AssetImporter` its console program; the engine knows neither. Only they read source files such as glTF, FBX or PNG: the engine loads what they wrote. Game and demo code belongs in an application, never in `Src/`.

An application derives from `Application` and overrides:

- `InitializeScene()`: create entities and add systems. Called once, between `Scene::BeginInitialization` and `Scene::FinishInitialization`.
- `OnFixedUpdate(float fixedDeltaTime)`: called before every physics step, so zero or many times per frame. Apply forces and move kinematic bodies here.
- `OnUpdate(float deltaTime)`: per-frame logic. Called after physics and the `Normal` systems.
- `OnLateUpdate(float deltaTime)`: called after the `Late` systems, right before `Scene::Update`. For work that follows other objects.

Sandbox without arguments opens the launcher (`Sandbox/Src/Launcher/`): a Win32 window drawn with Direct2D, without `Graphics`, which starts `Sandbox.exe` again with the argument of the picked card. A new sample needs an entry in `LauncherSamples.cpp`, a 640x360 JPEG in `Sandbox/Launcher/` and a line in `Sandbox.rc`. `Sandbox.exe -physics`, or an argument which names no sample, starts `PhysicsSampleApplication`. `Sandbox.exe -playground` starts `PlaygroundSampleApplication`, with a walking character, a vehicle, joints and input actions, all game code in `Sandbox/Src/Playground/`. `Sandbox.exe -models` starts `SandboxApplication`, the model scene. `Sandbox.exe -ecs` starts `EcsSampleApplication`, which shows the entity component system. `Sandbox.exe -audio` starts `AudioSampleApplication`, for listening to positional audio. `Sandbox.exe -networking` starts the networking playground in `Sandbox/Src/Networking/`: a window for server, client or peer, or no window with `-dedicated`, `-introducer` and `-selftest`. All arguments are in [BUILDING.md](BUILDING.md). `Sandbox.exe -endpoints` starts `EndpointSampleApplication`: a scene file and a UI document whose endpoints the game listens to. `Sandbox.exe -animation` starts `AnimationSampleApplication`, with skinned characters and a crowd. `Sandbox.exe -ragdoll` starts `RagdollSampleApplication`: characters which fall and get up, and marks where their footstep events are.

`Application` in the tree below means that derived object.

```text
Application
├─ Time, Window (owns Input and polls the gamepads)
├─ Graphics                      # passed everywhere as Graphics&
│  ├─ DeviceResources            # device, one direct queue, swap chain
│  ├─ ConstantBufferHeap, BufferHeap
│  ├─ DescriptorHeap             # the only shader-visible CBV/SRV/UAV heap
│  ├─ FrameResourceDeleter       # deferred GPU resource release
│  ├─ GraphicsBufferAllocatorManager
│  ├─ Renderer
│  │  ├─ Pipeline                # the graphics command list, copy queue, named static resources
│  │  ├─ ImguiLayer
│  │  └─ RenderGraph             # passes and RenderManager
│  ├─ Profiler
│  ├─ UpscalingSystem         # the active Upscaler and its settings
│  └─ swap chain buffers, back buffer, depth stencil, one Fence per frame
├─ PhysicsWorld                  # abstract, created by PhysicsWorld::Create. Independent of Graphics and Scene. Declared before Scene, must outlive it
├─ AudioSystem                   # abstract, created by AudioSystem::Create. Independent of Graphics and Scene. Declared before Scene
└─ Scene                         # Registry (all entities and components), SystemScheduler, materials, shared buffers
```

- Two frames in flight, but always use `graphics.GetBufferCount()`, never a literal.
- All GPU work, including copies, goes through **one direct command list**. There is no async compute or copy queue.
- `ResourceList` is the one global: a static cache of shared resources keyed by type and identifier string.

## 3. Core vocabulary

| Term | Meaning |
| --- | --- |
| **Bindable** | Any piece of draw state: shader, texture, constant buffer, blend state... |
| **BindableContainer** | Holds bindables and sorts them by capability using `dynamic_cast` |
| **Static resource** | A bindable registered by name in `Pipeline`: `"cameraBuffer"`, `"lightBuffer"`, `"transformBuffer"` |
| **Step** | The bindables, vertex/index buffers and material for one draw |
| **Technique** | A list of steps tagged with a `JobType` |
| **Mesh** | A list of techniques, held by a `MeshComponent` |
| **Entity** | A handle. What it is depends on its components |
| **Component** | Plain data attached to an entity |
| **System** | A function that runs over all entities with certain components |
| **Job** | A group of alike steps in one pass, drawn with one instanced draw; owns the resulting PSO and root signature |
| **Pass** | Targets plus jobs, executed in the order added to `RenderGraph` |

A bindable can implement several capabilities (`Src/Graphics/Bindables/Bindable.h`):

- `CommandListBindable`: sets state directly on the command list (topology, viewport, vertex and index buffers).
- `PipelineStateBindable`: contributes to the PSO.
- `RootSignatureBindable`: adds a root parameter and binds it at draw time. Its `ResourceTargets` give shader stage and register slot.
- `DescriptorBindable`: takes a slot in the global descriptor heap.

Root signatures are **built from the bindables**, never written by hand. A C++ slot must match the HLSL `register(...)`.

## 4. Life of the program

### Startup

1. `Graphics` constructor: device, swap chain, back buffer, depth, fences, heaps, then `RenderGraph::Initialize` **creates all passes**. No scene exists yet, so pass constructors cannot use it.
2. `Scene::BeginInitialization` opens the command list.
3. `InitializeScene` of the derived application adds cameras, models and lights.
4. `Scene::FinishInitialization`, in this order:
   1. pick the active camera (creates one if there is none)
   2. create the light, camera and transform buffers and register them as static resources
   3. `Graphics::FinishInitialization` (ImGui, buffer allocation)
   4. materials, then `MeshSystem::InitializeNewMeshes`, which also submits steps
   5. steps become jobs on every pass that wants their `JobType`; transforms, cameras and lights are updated once, because passes read the camera
   6. `InitializePasses`: for each pass `Initialize`, then `InitializePassResources`
   7. `InitializeJobs`: builds root signatures and PSOs
   8. close and execute the command list, wait for the GPU

### Every frame (`Application::Update`)

1. `Application::Run` first calls `Input::Update`, handles the window messages and polls the gamepads. If the window is minimized, skip the frame (`Application::Run` also sleeps 16 ms and re-marks `Time` so `deltaTime` does not spike on restore). If `Window::ConsumeResize` reports a new client size, run `UpscalingSystem::Resize`, which calls `Graphics::Resize` (flush all frames, clear deferred deletions, release swapchain buffers, `ResizeBuffers`, recreate swapchain/back/depth targets, `Renderer::OnResize` for G-buffer targets/SRVs/passes) and `Scene::OnResize` (updates `CameraComponent` aspect ratio where `matchViewportAspect` is `true`).
   Then `UpscalingSystem::Update` applies changed settings and sets jitter and mip bias of the frame.
2. `Graphics::BeginFrame`: starts the ImGui frame, **opens the command list**, updates buffer allocators.
3. UI drawing and hotkeys, free camera input, then `PhysicsWorld::Update` (before each step: `Scene::StorePhysicsPoses`, `Fixed` systems, `Scene::UpdateFixedCoroutines`, `OnFixedUpdate`), `Scene::ApplyPhysicsPoses`, `Normal` systems, `Scene::UpdateTimersAndCoroutines`, `OnUpdate`, `Scene::UpdateAnimations`, `Late` systems, `OnLateUpdate`, `Scene::UpdateEndOfFrameCoroutines`.
4. `Scene::Update`: remove destroyed entities, transforms, cameras, lights, materials, buffer and descriptor growth, light and camera uploads, `UpdatePasses`, initialization of new meshes, transform upload, frustum visibility.
5. `Scene::UpdateAudio`: listener to the active camera, sources and geometry to their entities, then `AudioSystem::Update`.
6. `Graphics::Render`: queued copies, bind the descriptor heap, execute passes in order, transition to present, execute.
7. `Graphics::FinishFrame`: present, release retired resources, `ResourceList::ClearUnusedResources`, wait for the next frame's fence.

The command list is open during `Scene::Update`, so recording copies there is valid. `HeadlessApplication::Step` runs the exact same physics, system, timer, coroutine, and hook order.

Step 3 without `SetSimulating` (below) skips physics, `Fixed`, `Normal` and `Late` systems, timers and coroutines.

### Timings

The "Performance" window shows CPU and GPU time per step, as averages and maximums of the last 0.5 s. Every render pass gets a row by itself.

- CPU: put `CPUProfilerScope scope(graphics.GetProfiler().GetCPUProfiler(), "Name");` in a block. Scopes nest, and one entered several times in a frame is summed. Main thread only.
- GPU: `GPUProfiler::BeginStep` and `EndStep`. They can't nest, and there are at most 96 in a frame. "Uploads and copies" is open from `Graphics::BeginFrame` until `Renderer::Draw`, so no other step can begin during the update.
- Names are not copied: use string literals.
- `Graphics::RequestScreenshot(path)` saves the finished frame as PNG. Hide `ImguiLayer` for a picture without the interface.
- "CPU work" is the whole frame without `Present` and the wait for the GPU.

## 5. Render passes, in execution order

Sizes: "render" is what the scene is drawn at, "output" the window. They are equal without an upscaler.

| # | Pass | Consumes `JobType` | Writes | Depth |
| --- | --- | --- | --- | --- |
| 1 | `PreDepthPass` | `Depth` | none | main, cleared |
| 2 | `ShadowPass` | `Depth` | none | point cubes, sun cascades and spot maps, only views which changed |
| 3 | `GBufferPass` | `GBuffer` | rt0, rt1, rt2 (cleared) | main, `Equal` test |
| 4 | `TerrainPass` | none | rt0, rt1, rt2 | main, with writes of its own |
| 5 | `DecalPass` | none | rt0, rt2 | none (samples depth) |
| 6 | `FoliagePass` | none | rt0, rt1, rt2 | main, with writes of its own |
| 7 | `AmbientOcclusionPass` | fullscreen | half size targets of its own | none (samples depth) |
| 8 | `LightningPass` | fullscreen | scene | none (samples depth) |
| 9 | `EmissivePass` | `Emissive` | scene | main |
| 10 | `SurfaceEmissivePass` | `SurfaceEmissive` | scene, added | main, `Equal` test |
| 11 | `SkyboxPass` | fullscreen | scene | main, `Equal` at far plane |
| 12 | `ParticleMeshPass` | none | scene | main |
| 13 | `WaterPass` | none | scene | main |
| 14 | `TransparentPass` | `Transparent` | scene | main |
| 15 | `ParticlePass` | none | scene | none (samples depth) |
| 16 | `ViewModelPass` | `ViewModel` | scene | its own |
| 17 | `OutputDepthPass` | fullscreen, only while upscaled | none | output depth |
| 18 | `CameraVelocityPass` | fullscreen, only while upscaled | velocity | none (samples depth) |
| 19 | `VelocityPass`, `FoliageVelocityPass` | `Velocity`, none. Only while upscaled | velocity | main, `Equal` test |
| 20 | `ViewModelVelocityPass` | `ViewModelVelocity`, only while upscaled | velocity | main, written |
| 21 | `UpscalePass` | none, only while upscaled | output | none |
| 22 | `BloomPass` | fullscreen | targets of its own | none |
| 23 | `VisibleDebugPass` | `VisibleDebug` | output | output depth |
| 24 | `OccludedDebugPass` | `OccludedDebug` | output | output depth, `Greater` test |
| 25 | `PostProcessPass` | fullscreen | swap chain | none |
| 26 | `DebugDrawPass` | none, only with lines of `DebugDraw` | swap chain | output depth for tested lines |
| 27 | `UiPass` | none, only while the game UI draws | swap chain | a stencil of its own, for clip masks |
| 28 | `GuiPass` | none | swap chain | none |

"Scene" is `Graphics::GetBackBuffer()`, HDR (`R16G16B16A16_FLOAT`) at the render size. "Output" is `Graphics::GetOutputBuffer()`: a target of its own while upscaled, otherwise the scene itself.

Consequences:

- The G-buffer tests depth with `Equal`, so **every G-buffer mesh needs a matching depth draw**. `Mesh::CreateDepthTechnique` creates it automatically. A change to vertex transforms in `VS.hlsl` must affect both.
- New scene effects go before `OutputDepthPass` and use the render size, effects on the finished picture go after `UpscalePass` and use the output size. A pass which draws moving things into the scene also has to write their velocity.
- A surface shader which moves vertices or clips gets depth, velocity and emissive draws of its own from `Mesh::CreateSurfaceTechnique`. All of them run the same `MoveVertex` and `ShadeSurface`, so the `Equal` tests pass. Entities with such a shader have a `SurfaceShapeComponent`: moving ones count as moved every frame (shadow maps, velocity) and their bounds are padded by `boundsPadding`. Clipping ones without `usesTime` are only drawn into the shadow maps again when a value or texture of the material changed.
- A pass whose `RenderPass::IsActive` is false is left out of the frame.
- `ShadowPass` draws a shadow view again only when it sees a change: its light, a mesh with a depth draw which moved, was added or removed, or the terrain in it (`TerrainPass::GetShadowStamp`). Terrain is drawn into the maps by `TerrainPass::DrawShadow`, which `ShadowPass` calls after its meshes.
- `FogRenderPass` and `DepthOfFieldRenderPass` are **entirely commented out** and use an API that no longer exists. The README still lists them. Use `SkyboxPass` as a template, not these.

### Stages for passes of an application

`graphics.GetRenderer().AddPass(stage, pass)` puts a pass at one of these places, `RemovePass` takes it out (`RenderStage.h`). Passes of one stage run in the order they were added. Without any, the frame records exactly what it does without this.

| `RenderStage` | Runs between | Color target | Depth to draw against | Size |
| --- | --- | --- | --- | --- |
| `AfterGBuffer` | 6 and 7 | G-buffer, `GetColorTarget` is rt0 | main | render |
| `AfterOpaque` | 12 and 13 | scene | main | render |
| `AfterScene` | 16 and 17 | scene | main, without view models | render, jittered |
| `AfterUpscaling` | 21 and 22 | output, HDR | none | output |
| `AfterPostProcess` | 25 and 26 | swap chain, finished colors | none | output |

- A pass gets what it may use from `GetStageResources()`: targets, depth, and views of depth and G-buffer at a register of its choice (`GetView`), which stay valid through resizes. `SetReadable` sets the state for reading. After each pass the states of all of these are put back, so the passes of the engine don't notice it.
- It is initialized in `Scene::FinishInitialization` or, when added later, in the next `Scene::Update`, and draws only after that. It gets `Update`, `OnResize`, `IsActive` and a row of its own in the Performance window, under `GetName`.
- The targets of a pass of `AfterUpscaling` are replaced when the upscaler is turned on or off.
- A removed pass is kept until no frame in flight uses it.
- `AddPass` and `RemovePass` throw when they are called from `Initialize`, `Update`, `OnResize` or `ExecutePass` of any pass, and `AddPass` for a `GeometryPass`: meshes are sorted into passes by `JobType`, and an application has none of its own.
- A pass which was initialized can't be added again. Turn it off with `IsActive` or make a new one.

### Instancing

Automatic: steps with the same vertex and index entries, material, cull mode and bindables (compared by pointer) share one job, and every pass draws a job once per view with all its visible instances.

- "Build instances", before the first pass, writes the scene indices of the visible instances of all passes and views into `InstanceBuffer`. `VS.hlsl` reads `modelTransforms[instanceSceneIndices[firstInstance + SV_InstanceID]]`.
- **A bindable created for each object prevents instancing.** Share it through `GetResource` or the `Material`, or put the data in a buffer indexed by scene index.
- **Values of one object** come from `InstancePropertiesComponent` (`tint`, `data`) on the entity with the `MeshComponent`, which keeps it in one draw with the others. `SetInstancePropertiesInHierarchy` sets it below a root, such as of a model. `Scene::Update` compares them with what is uploaded, through `InstancePropertiesStorage`, and copies only what changed into `instanceProperties[sceneIndex]` of `VS.hlsl`. The tint multiplies the diffuse colour, its alpha the opacity of transparent materials. Surface shaders get both as `input.tint` and `input.data` and apply them themselves. A change redraws the shadows and marks the object as moved for meshes with a `SurfaceShapeComponent`, and `MoveVertex` gets the data of the last frame for velocity, but the current tint.
- **Mirrored objects**, whose world matrix has a negative determinant (`scale -1` on one axis), are drawn the right way out. `MeshSystem::CollectChanges` keeps a flag for each scene index in `MirroredObjects`, also for objects which become mirrored later. Their instances of a job get a draw of their own, with a second pipeline state of the opposite winding (`FrontCounterClockwise`, which keeps `SV_IsFrontFace` right too), made at the first such draw. Without mirrored objects nothing changes. Normals and tangents need nothing. Passes with meshes of their own (foliage, particle meshes, terrain, decals) don't use the flag.
- Steps that change geometry or are enabled and disabled at runtime need `SetInstancingAllowed(false)` before they are submitted, as light spheres and camera frustum lines do. Other steps throw when that is changed after submission.
- `ShadowPass` decides in `PrepareDraws` whether to redraw, and builds one list for each cube face.

### G-buffer layout

| Target | RGB | A |
| --- | --- | --- |
| rt0 | diffuse | roughness (glossiness in the specular workflow) |
| rt1 | reflectivity (specular color) | metalness |
| rt2 | camera-space normal, stored as 0..1 | workflow flags / 255 |

### Upscaling (`Src/Graphics/Upscaling/`)

- `Upscaler` is abstract, as in physics and audio, and is all that engine and game code use. Each implementation has a folder of its own. Only `Upscaler.cpp`, which holds the factory, may include from it, and only `DLSS/` may include NGX headers.
- `graphics.GetUpscaling().SetSettings(settings)` is all an application calls. `UpscalingSystem::Update` applies them between frames: it creates the upscaler, asks it for the render size and resizes the scene targets. An upscaler which isn't supported or fails is turned off, and `GetStatusText` tells why. It never throws into the frame.
- **Two sizes.** `Graphics::GetWidth/GetHeight` is the output, the window. `GetRenderWidth/GetRenderHeight` is what the scene is drawn at. Targets and view ports follow one of them (`TargetSize`), render by default.
- **Jitter.** Draw with `CameraComponent::jitteredProjection`, also when a position is reconstructed from depth. Culling, picking and everything after `UpscalePass` use `projection`. Debug lines use `SceneLimits::unjitteredCameraSlot`.
- **Velocity** is UV of the last frame minus UV of this one, without jitter, in a `R16G16_FLOAT` target. `CameraVelocityPass` fills it from depth for all that stands still. What moves by itself is drawn over it by a pass of its own. A new kind of moving geometry needs that too, or it leaves trails.
- The history of transforms, skin matrices and the camera is only kept while upscaled. Call `Scene::ResetTemporalHistory` after a camera cut or a teleport. A change of the active camera does it by itself.
- Vertex shaders which are drawn again for velocity mark their position `precise`, since the second draw tests depth with `Equal`.
- NGX is one per process, so only one `DlssUpscaler` may exist. It is created when it is first used or asked for, which takes 100 ms or more.
- `UpscalingInspector` is the section in the inspector, `Sandbox.exe -upscaler-test` checks every quality and preset. Run it after changes here: the automated tests only cover the settings and sizes.
- **To add an upscaler**: a folder with a class derived from `Upscaler`, a value in `UpscalerType` and `GetName`, a settings struct without SDK types in `UpscalerSettings`, and a case in `Upscaler::Create`. The units and signs of its inputs are described at `UpscalerInputs`.
- Mesh particles and moving transparent surfaces only have the motion of the camera, so they can smear.

## 6. Register map

These slots are shared between C++ and HLSL. Check here before choosing a new one.

**Geometry passes**

| Stage | Register | Content | Set by |
| --- | --- | --- | --- |
| VS | `t0` | transforms (`StructuredBuffer`) | `Scene`, `"transformBuffer"` |
| VS | `b1` | camera matrices array | `Scene`, `"cameraBuffer"` |
| VS | `b2` | current camera index | `GeometryPass` |
| VS | `t1` | scene indices of visible instances | `InstanceBuffer`, `"instanceBuffer"` |
| VS | `b3` | first instance of the draw in `t1` | `GeometryPass` |
| VS | `t6` | tint and data for each scene index, passed on to the pixel shader by `VS.hlsl` | `InstancePropertiesBuffer`, `"instancePropertiesBuffer"` |
| VS | `t2` | skinning matrices, only with `INPUT_SKINNING` | `SkinMatrixBuffer`, `"skinMatrixBuffer"` |
| VS | `t3` | first skinning matrix for each scene index | `SkinOffsetBuffer`, `"skinOffsetBuffer"` |
| VS | `t4`, `t5` | transforms and skinning matrices of the last frame, only with `OUTPUT_VELOCITY` | `"previousTransformBuffer"`, `"previousSkinMatrixBuffer"` |
| VS, PS | `b4` | velocity constants | `Scene`, `"velocityBuffer"` |
| PS | `b1` | material constants (light index for light spheres, color for debug lines) | `Material` or the mesh builder |
| PS | `b2` | texture indices | `MaterialBindings` |
| PS | `b3` | mip bias, 0 without an upscaler | `GeometryPass` |
| PS | `t0` | bindless `t_textures[]` | `DescriptorHeapBindable` |
| PS | `s0` | static sampler | `StaticSampler` |
| PS | `t0`-`t2`, space 1 | lighting settings, point lights, spot lights | `Lighting.hlsli` |
| PS | `t3`-`t5`, space 1 | shadow maps of sun, spot and point lights | `Lighting.hlsli` |
| PS | `s1`, space 1 | shadow comparison sampler | `Lighting.hlsli` |
| VS, PS | `b0`, space 4 | time, parameters and texture indices of a surface shader | `Material` |
| PS, with `movesVertices` also VS | `t0`, `s0`, space 4 | bindless `t_surfaceTextures[]` and their sampler | `Material` |

Decals, terrain, foliage, water and particles draw without jobs. Their instance buffers are in space 2 and their bindless textures in space 3, see the `.hlsli` or `VS_` file of each.

**Terrain** (`Terrain.hlsli`)

| Register | Content |
| --- | --- |
| VS `b1` | camera matrices array. Only the vertex shader sees it |
| `b0` | root constants of the draw: camera index, first node, flags, eye of the levels of detail, mip bias |
| `t0`, `t1`, space 2 | tiles, nodes |
| `t0`, space 3 | bindless textures: heights, holes, weights, layers |
| PS `s0`, `s1` | wrapping anisotropic sampler for layers, clamping one for the tile |

**Fullscreen passes** (pixel shader)

| Pass | Slots |
| --- | --- |
| `LightningPass` | `t0`-`t2` G-buffer, `t3` depth, `t4` point shadows, `t5` ambient occlusion, `b2` inverse matrices, lights as above |
| `SkyboxPass` | `t0` bindless, `b0` texture index, `b1` inverse matrices |
| `AmbientOcclusionPass` | `t2` normals, `t3` depth, `b0` settings |
| `CameraVelocityPass` | `t0` depth, `b4` velocity constants |
| `PostProcessPass` | `t0` picture, `t1` bloom, `b0` settings |
| `FullscreenEffectPass` (`Effect.hlsli`) | `t0` scene color, `t1` depth, `t2` normals, `t3` albedo, `t4` material, `b0` constants of the effect, `b1` camera, `s0` linear, `s1` point |

`LightningPass` finds its inputs by **position**: the last five bindables added in `RenderGraph::Initialize` must be rt0, rt1, rt2, depth, shadow map.

## 7. GPU memory

- **Buffers.** `GraphicsBufferSuballocator` hands out chunks of a large buffer that grows by reallocation. Addresses can therefore change: never cache a GPU address. Fetch it at bind time or register a `BufferAllocatorUpdateListener`, as `VertexBuffer` does.
- **Growth.** `GraphicsBufferSuballocator::Update` grows the buffer by half of its size (at most 64 MB more than is needed, a first buffer fits) and records the copy of the old content at once, on the open graphics command list. Everything written later in the frame must be recorded after it: do not queue these copies. `BufferArithmetic` has the sizes, which are tested without a GPU. The copy queue of `Pipeline` (`AddBufferRegionToCopyPipeline`) has no users now.
- **Pushes** are written into shared upload pages of 1 MB, or the size of one larger push, and copied by the next `Update`: the data is in the buffer only after it. `Graphics::Render` calls it once more before drawing, so what was pushed during the update of the frame is drawn in it. `Write` to a range which waits for a copy, or beyond the buffer, does that first. Up to 8 pages of each allocator are kept and used again once their frame has finished.
- **Freed chunks** are handed out again only after their frame, and join their free neighbors then. A chunk which `Resize` moves is copied at once through a buffer in between, as a resource can't be source and destination of one copy.
- **Buffers indexed by scene index** (`TransformBuffer`, `InstanceBuffer`) derive from `UploadedBuffer`: one GPU buffer and an upload buffer for each frame in flight. `TransformBuffer` uploads only changed ranges.
- **"Dynamic" constant buffers are not per-frame copies.** `frequentlyUpdated = true` reserves space for every frame in flight, but `GetBufferAddress` and `UpdateResource` always use the first copy. Uploads are recorded as copies on the graphics command list, and that ordering is what makes them safe. Do not write to this memory from the CPU directly.
- **Several updates in one frame are fine**, each is a copy from the upload ring.
- **Temp buffers throw.** `TempConstantBuffer` and `TempBufferIndex` end in "currently unsupported".
- **Releasing.** Move retired GPU objects into `graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(x))`. They are destroyed once no frame uses them, over several frames if that takes more than 2 ms. The D3D12 resource of a `GraphicsBuffer` or `GraphicsTexture` destroyed there is released by a thread of `ReleaseThread`, as one large release can take many milliseconds. Other COM objects, and resources destroyed elsewhere, are released where they are destroyed. `ReleaseAll` waits for the thread.
- **Upload ring.** Buffer updates of at most 64 KB and texture mips of that size share one upload buffer for each frame in flight (`UploadRing`). Larger ones create a committed buffer.
- **Descriptors.** Call `RequestMoreSpace()` in the constructor and `GetNextHandle()` at initialization, and create views through `DescriptorHeap::CreateShaderResourceView` / `CreateUnorderedAccessView` so both the CPU master heap and shader-visible heap stay in sync. Slot accounting, free-list reuse, and live-range coalescing live in `DescriptorAllocator`. The heap starts at 4096 entries and grows geometrically in `DescriptorHeap::Update` (retiring old master and visible heaps via `FrameResourceDeleter`). `ImguiManager` owns a separate 64-slot shader-visible SRV heap, bound only during `ImguiLayer::Draw`.
- **Shadow bias.** `PS_Lightning.hlsl` samples the shadow cube at mip 0 with `SampleLevel`, queries its dimensions dynamically, applies a texel-scaled world-space normal offset, skips `NdotL <= 0`, and compares linearized depth in metres with a distance-aware bias. `RasterizerState` uses moderate shadow rasterizer bias (`DepthBias = 20`, `SlopeScaledDepthBias = 1.5`, `DepthBiasClamp = 0.002`).
- **Window resize.** `Window` uses `WS_OVERLAPPEDWINDOW` and reports client resizes via `ConsumeResize` / `IsMinimized`. `Graphics::Resize` waits for all frames, clears deferred deletions, calls `IDXGISwapChain::ResizeBuffers`, recreates swapchain, back buffer, depth stencil, and G-buffer targets, refreshes `ShaderResourceViewMultiResource` descriptors in place, and notifies passes via `RenderPass::OnResize`. Window-matching `ViewPort`s (`dimensions == {0, 0}`) update dynamically when bound; the shadow cube map keeps its startup resolution.
- **Textures.** `Texture` finds its imported file by the path of the source and the settings which follow from type and flags: color (sRGB) for albedo, `usage=data` for all others, `mips=no` and `compression=no` for the flags. So the asset list needs an entry with exactly these settings. The file is read once, holds a DDS with all mips, and is kept in memory only until it is uploaded. Textures have no cache besides the imported files, compiled shaders have one (section 8). `Textures/` folders in `Build/` are left from before and can be deleted.

## Entities (`Src/Ecs/`, `Src/Scene/`)

- `Registry` wraps EnTT, and `Src/Ecs/Registry.h` is the only file that may include it. Everything else uses `Entity` and `Registry`.
- Components are plain data in `Src/Scene/Components/`, with saved data apart from runtime data. Behaviour is in `Src/Scene/Systems/` or in systems added by the application.
- **Keep an `Entity`, not a reference or pointer to a component.** Components move when others are added or removed. Check a kept handle with `Scene::IsAlive`.
- `Scene::CreateEntity` gives every entity an id, name, transform and hierarchy. `EntityFactory` builds cameras, lights and shapes. Both work at any time, also inside `ForEach`.
- `Scene::DestroyEntity` only marks the entity and its children. They are removed at the start of `Scene::Update`: first their render jobs, then the meshes (through `FrameResourceDeleter`), then the entities. Never call `Registry::Destroy` on an entity of the scene.
- `Scene::AddSystem(stage, name, function)` adds a system to the `Fixed`, `Normal` or `Late` stage. Systems run in the order they were added.
- EnTT does not iterate in creation order. Use `GetEntitiesByAge` where order matters. It sorts on every call, so for entities without a parent use `Scene::GetRootEntities`, which is kept sorted.
- `Scene::GetHierarchyRevision` changes when entities are created, removed or get another parent. The inspector rebuilds its cached rows only then. Change parents only through `Scene::SetParent`, or the revision and root list go stale.
- Set parents with `Scene::SetParent`. A child's transform is relative to its parent.
- **Objects that don't move cost almost nothing.** The setters of `TransformComponent` mark it as changed, and `Scene::Update` recalculates, uploads and tests only what changed. Code that changes a transform another way has to call `MarkChanged`.
- Visibility is kept for each view (active camera and 6 shadow faces) and tested again only if its frustum or an object changed. The culling box is the mesh's box turned and scaled by the world transform (`BoundingBox::GetTransformed`), so it may be a bit too large, never too small.
- Camera and light indices are reassigned every frame. Do not store them. `MeshComponent::sceneIndex` stays the same from the initialization of the mesh until it is removed, then it is reused.
- Steps may not be added to a mesh after it was initialized, because jobs point to them.
- The scene always has an active camera: when it is destroyed, the oldest other one takes over, or a new one is created.
- **Timers and coroutines** (`Src/Scene/TimerScheduler.{h,cpp}`, `Src/Scene/Coroutine.h`, `Src/Scene/CoroutineScheduler.{h,cpp}`): exposed on `Scene` (`SetTimeout`, `SetInterval`, `DestroyAfter`, `StartCoroutine`, `StopCoroutine`, `SetTimeScale`, etc.) and ticked identically in both `Application::Update` and `HeadlessApplication::Step`. Scaled timers and `WaitForSeconds` use `deltaTime * timeScale`; realtime timers and `WaitForSecondsRealtime` use unscaled `deltaTime`. Coroutines use C++23 `<coroutine>`, support `WaitForNextFrame`, `WaitForSeconds`, `WaitForSecondsRealtime`, `WaitForFixedUpdate`, `WaitForEndOfFrame`, `WaitUntil`, `WaitWhile`, nested `co_await Child()`, exception propagation, and safe self-cancellation. Timers and coroutines attached to an `Entity` cancel automatically in `Scene::DestroyEntity` (cascading to children).
- **Saved timers and coroutines** (`SceneActions`): a function can't be written to a file, so scene files, prefabs and fragments keep those which run an **action registered by name**, on an entity. Register at startup and start with `SceneActions::StartTimeout`, `StartInterval` and `StartCoroutine`. The handles are those of `Scene`. `Scene::DestroyAfter` uses the built in action `DestroyEntity`. A coroutine is started again by a load, so it keeps its step in `CoroutineProgress` and waits with `TakeWait`. Give coroutines pointers, not references: MSVC's warnings about reference parameters of a coroutine have no line, and MSBuild fails on them.

  ```cpp
  SceneActions::RegisterCoroutine("Game.Door", [](Scene* pScene, Entity door, CoroutineProgress* pProgress) -> Coroutine
  	{
  		if (pProgress->step == 0)
  		{
  			co_await WaitForSeconds{ pProgress->TakeWait(5.0f) }; // the rest of the 5 seconds after a load
  			Open(*pScene, door);
  			pProgress->step = 1;
  		}
  	});
  SceneActions::StartCoroutine(scene, door, "Game.Door");
  ```

  A loaded timer has the time which was left, and an interval keeps its phase. A loaded coroutine runs from the next update on, and only the rest of its innermost wait is kept: what runs before its first wait runs again after each load. One whose action isn't registered, as in the editor, is kept, does nothing, is told by an issue and is saved unchanged. A save tells how many timers and coroutines of an entity have no registered action.
- Capacities are in `SceneLimits.h` and must match the shaders, for example 64 point and 64 spot lights and 128 camera slots, most of which are taken by shadow views. Exceeding them throws in `Scene::Update`.

## Assets (`Src/Assets/`)

- **The running engine loads models, textures and audio from imported files only.** It reads nothing from `Assets/`. `AssetLibrary::GetShared()` is the one library of the process, opened on first use from `ContentPaths::GetContentFolder()`, also headless. `ModelContent::Load`, `TextureFile::Load`, `AudioFile::Load`, `AnimationSets::Load` and `AudioSystem::LoadClip` take the path of the source.
- An asset is named by its source path at runtime. `Find` ignores slashes, the case of ASCII letters and `.` and `..`; `Require` throws with the command which adds a missing asset. The asset root of `ContentPaths` doesn't matter for them.
- `AssetId` is a random 64 bit number, 0 is no asset. An asset keeps it when its file changes or moves.
- `AssetList` is the text list `Assets/AssetList.txt`: path, id, type and settings as `name=value` on one line, separated by tabs and sorted by path, so that git can merge it. An entry is one path, type and settings, so an image used as color and as data is two assets. Errors throw with the line number.
- Every imported file is an `AssetFile`: a header with container version, type, type version, size and XXH64 of the content, then the content. It is written beside the file and renamed. **Raise the type version when the layout of a content changes**, so old files are refused.
- `AssetIndex` lists the imported files of a content folder (`ContentPaths::GetContentFolder`, "Content/").
- `AssetLibrary` reads that index once and is constant afterwards, so workers may use it without a lock. After an import, `ReopenShared` makes `GetShared` give a new one, and the old ones live on for whoever refers to them. `Find(path, type, settings)` wants exactly these settings.
- The numbers of `AssetType` are in files. Never change them.
- `ModelContent` is the content of an imported model (`ModelData`, structure by descriptions, vertices and keys as blocks), `TextureFile` that of a texture (format, original format, whether alpha is opaque, then a DDS) and the names of its settings. Reading checks every count and index and throws. A model with a render texture can't be written.
- `AudioFile` is the content of an imported sound: channels, sample rate, length in frames, then the bytes of the source file unchanged. It needs no audio library.
- `AssetFile::Read` checks the hash of the whole content. To read a file piece by piece, `AssetFile::FindContent` checks only the header and the size, and `AssetFile::Section` reads a part of the file. `AudioFile::Locate` finds the source in an imported sound with these.
- A definition is an object of a described struct in a `.data` file, such as a weapon or a wave. The source is an `AssetFile` of type `Data` itself, written by `DataFile::Save`, and its content is the name of the type, then the object. `DataFile::Read` and `ReadSource` throw for damaged data and for another type. Fields whose content can't be used are added to `issues`; without that vector they throw too.
- `DataFile::Load<T>` gives the running game a `std::shared_ptr<const T>` by source path or id, shared while it is held. A held object stays as it is, there is no hot reload. Main thread only. It throws for any issue.
- `DataTypes` is the table of the types a game registered, by name, so that tools can create, save and load objects without the C++ type (`ReadAny`). Registering is not thread safe: do it at startup. The name of a type is in the files, renaming it makes them unknown.
- `AssetReference<AssetType>` is a field which refers to an asset. It is a struct with the id as a plain number, described as `"<asset type> reference"`, so that an editor can offer the right files.
- Nothing here needs `Graphics` or a device. `ModelContent` uses the data types of `Src/Scene/` and `Src/Animation/`, `TextureFile` uses DirectXTex.

## Importer (`Importer/`, `AssetImporter/`)

- `AssetImport::Import` reads `Assets/AssetList.txt` under a root and writes `<id>.asset` files, `AssetIndex.bin` and `ImportState.bin` into a content folder, `Build/Content/` for the tool. `AssetImporter.exe` is described in [BUILDING.md](BUILDING.md).
- `TeleiosEngine.Content.targets`, imported by applications (`Sandbox`, `Tests`, `Examples/MinimalApplication`), runs it after they are built. A failed asset fails the build. In Release it copies the content to `Content/` beside the executable, Debug applications set the content folder to `Build/Content/`.
- It holds everything which reads sources: `ModelReader`, `AnimationImporter` (assimp), `FbxImporter` (ufbx), the glTF readers (rapidjson) and `TextureProcessor` (WIC). Nothing in `Src/` may include these libraries.
- Audio (`AudioImport.cpp`) is decoded completely with miniaudio of the engine, which checks it and counts the frames at the rate of the file. A file which starts like OGG has to be Vorbis. Audio has no settings, and more than 8 channels or no samples are errors.
- Models come first, since the textures of their materials are added to the list: albedo as a color image, all others with `usage=data`. The choice follows `Material.cpp`: change both together. Then all other assets, one job each.
- Settings of textures are `usage=data`, `mips=no` and `compression=no`, without any it is a color image. `.hdr` images are always stored as `R9G9B9E5`, which has the precision of the file, and never as BC. Models, audio, data, scenes, prefabs and terrain have none.
- `.data`, `.scene`, `.prefab` and `.terrain` files are already in the form of imported files (`ObjectImport.cpp`): the importer doesn't know the types of a game, so it checks the container with its hash and that the content can be read to its end, and passes the content on. Values which don't fit the type are only found when the game loads it. A tile of terrain needs no types of a game and is read completely. Another format of this kind needs one entry in the table of `ObjectImport.cpp`.
- An asset is imported again if its entry, one of the versions, its imported file or a file it depends on changed (buffers of glTF, `.mtl` of OBJ, a `.dds` beside an image). The same size and write time count as unchanged, another time with the same hash too. Textures of FBX models are not watched.
- A `.dds` is used as it is: format and mips are kept, and only what is missing is made (mips, then compression if it has none). Beside an image with the same name it replaces it, size, alpha and HDR included, or it is the source itself.
- **Raise the version of a `TypeImporter` when the same source gives another content**, also after changes of `ModelReader` or `TextureProcessor`, and `ModelContent::version` or `TextureFile::version` when the layout changes. Otherwise nothing is imported again.
- An entry whose source is gone is removed from the list. If none of the listed files exist, the import throws and leaves the list alone. Only files which are named like imported ones are ever deleted from the content folder.
- A failed asset is listed at the end and makes the exit code 1. Its older imported file stays in the index if the engine could still read it.
- A lock on the content folder lets one process import at a time. It goes away with the process.
- Paths of sources are in the code page of Windows: textures with other than ASCII characters in their full path can't be read.
- `TerrainImport` makes tiles from a 16 bit heightmap, the `terrain` command of `AssetImporter` writes them and adds them to the list.

## Terrain (`Src/Terrain/`)

Tiles of terrain with collision, drawn by `TerrainPass`. Data, queries, changes, colliders, saving and the choice of levels of detail don't need `Graphics`.

- `TerrainTileData` is one square tile: size (default 1024 m), heights as 16 bit on a grid of 2^k + 1 samples per side (257), weights of up to 8 layers (256 texels per side, layer after layer, 8 bit), holes as one bit for each cell, and the layers with their textures by source path. The importer adds the textures of the layers of a `.terrain` file to the asset list (albedo as color, normal and ORM with `usage=data`).
- A tile lies from its corner in +X and +Z. Neighbours share their edge samples and need the same values there: `TerrainEdges` copies and compares them. Weights are texel centres, not shared.
- **Every cell is split from its low corner (x, z) to the high one.** `TerrainQueries`, the height field collider and a renderer have to use the same triangles.
- `TerrainQueries` give height (also in holes), normal, hole and strongest layer at a local point, without allocations, and nothing outside of the tile.
- `TerrainFile` reads and writes `.terrain` files, which are `AssetFile`s of type `Terrain`: description of the small values, then heights, weights and holes as blocks. Writing normalizes the weights to 255 per texel. **Raise `TerrainFile::version` when the layout changes.**
- `TerrainAssets` shares imported tiles and one collider for each tile while someone holds them (main thread only), `BuildShape` makes a collider on any thread. It also remembers which asset a shared tile came from (`FindOrigin`) and which tile a shared collider is of (`IsShapeOf`).

Saving and loading (`Scene/SceneTerrainTypes`):

- `TerrainComponent` is the component type "Terrain" of scene files and prefabs, an index into the table "terrainTiles". A tile of an asset which was not changed is a reference to it, any other is stored with its content, once per file. A changed tile of an asset therefore costs its whole size in the file.
- A body whose shape is the height field of the tile of its own entity is saved as that tile, without heights of its own, and gets the shared collider when loaded. A body with the collider of a tile of another entity, and any other height field, goes into the table "heightFields" with its data.
- `AssetPreparation` reads imported tiles and cooks colliders in jobs and prepares the layer textures. Tiles whose content is in the file itself are parsed on the main thread. With a prepared default tile, `SceneFile::LoadAsset` took 0.2 ms instead of 44 ms, and its textures 1.9 ms in the next frame.

Changing at runtime (`TerrainEditing`):

- `SetHeights` (`SetStoredHeights` for stored values), `SetWeights` and `SetHoles` change a rectangle of the tile of one entity and leave its neighbours as they are. `SetTile` swaps the whole tile (other layers), and the collider follows. The brushes `Raise`, `Flatten`, `Smooth`, `Paint` and `SetHole` work on world positions over every tile which they touch. Tiles with the same cell size and size which line up are one grid for them, so shared edge samples stay equal, within the step of the coarser tile if bases or ranges differ. Heights are limited to what all tiles which share the sample can hold.
- **The first change of a tile copies it** (`TerrainComponent::editable`), so shared and imported tiles never change. Don't keep the `tile` pointer over a change, and don't write into a tile yourself: users see changes through `TerrainTileData::changes`, a log of changed rectangles with a revision.
- A body on the same entity which has the collider of the tile follows it: the first change gives it a height field of its own (cooked, 0.3 ms for 257 samples), later ones use `modifySamples` and `setGeometry` in `ApplyChanges`, which `Application` and `HeadlessApplication` call after `OnFixedUpdate`. Call it yourself to have queries see a change at once. Dynamic bodies at the changed area are woken. The height bounds of the PhysX field only grow. Bodies on other entities are not followed.
- A body does not ride up with ground which jumps over it: raise by little in each step.
- A brush of 10 m radius on 0.5 m cells costs about 0.03 ms and 0.01 ms for the collider. The first one on a tile costs 0.1 to 1 ms.
- Settings of `TerrainSettings` are not part of scene files.

Plants painted on a tile (`Terrain/PaintedFoliage`, `Scene/PaintedFoliageSystem`):

- `PaintedFoliageComponent` on the entity of a tile holds an immutable `PaintedFoliage`: up to 16 `FoliagePaintKind`s (mesh, density, sizes, colours, slope, height and layer limits, draw distance) and one density map (a byte per texel, about 1 m) for each. Only these are saved (tables "foliageKinds", "paintedFoliage"), never the copies.
- `PaintedFoliageSystem::Collect`, called by `FoliagePass`, scatters one `FoliageField` per kind and square of about 32 m, all at once for a new component, later about 16 squares a call where the map, the tile (also heights, holes and weights by its change log) or the position changed. A change of maps or kinds replaces the object: never write into it.
- More density only adds copies, so painting doesn't move the others. `Paint` is the brush.

Plants of rules (`TerrainFoliage`): `Ground` answers `Foliage::Scatter` from the tiles of a scene, with rules for the layers and an optional test of the game. Fields can't change, so keep one field and entity for each square (`GetSquares`, `ScatterSquare`, the same result for the same ground) and make new ones where the ground changed. A `Ground` holds the tiles of the moment it was made. Decals follow the ground by themselves, as long as it stays inside of their box.

Drawing:

- `Scene::AddTerrain` gives an entity a `TerrainComponent`. Its position is the corner of the tile, rotation and scale are ignored, also those of parents. A collider is not added with it.
- **CDLOD** (`TerrainLod`): a quadtree per tile, every chosen node draws the same grid of up to 32x32 cells, split like the collider, all nodes of a view in one draw (two with holes). `VS_Terrain` moves the vertices with odd grid coordinates onto those of the coarser level, depending on the distance from the eye. The vertical part of that distance is the one from the height range of all terrain, not from the vertex, which keeps edges closed between nodes and between tiles without skirts. `TerrainSettings::levelDistance` is the range of the finest level in its nodes. `TerrainLod::GetVertexPosition` mirrors the shader for the tests: change both together.
- **Neighbors need the same size and number of samples.** Others show cracks. Equal ones are found by their position, their heights are also used for the normals at the edge. Without a neighbor the slope at an edge is taken over one cell.
- **Layers**: weights as one RGBA8 texture for four layers. Each pixel uses the four strongest, less what the fifth has. Textures repeat along the world, so they are continuous across tiles. `TerrainLayer::hidesRepetition` turns and shifts the textures from place to place by a noise of the world and blends where two places meet, which reads them twice (0.13 to 0.2 ms at 1600x1200 in `-world`). It is for grass or earth, patterns such as bricks would break. There is no triplanar mapping (textures stretch on steep slopes), and the occlusion of ORM is not used, as with meshes. Weights of neighbor tiles are filtered each on their own.
- **Holes** are `clip`ped by position in every pass, so levels of detail don't change them.
- **Shadows**: sun cascades use one level everywhere, chosen by the size of their texels (at least 8 per cell, which is level 0 close up). Spot and point views choose levels from their own position, so a moving camera doesn't redraw them.
- Textures of a `TerrainTileData` are made once, shared and released with the last component. Released ones are kept for later tiles of the same size and format (at most 8 of each), once no frame reads them. Changed rectangles are uploaded alone, through one staging buffer per tile. New textures take about 1.3 ms of the main thread for 257 samples and 256 weights, reused ones 0.7 ms. Layer textures which are not loaded or prepared yet are loaded then and there.
- Terrain is not drawn into render textures.

## Serialization (`Src/Serialization/`)

- A type is described field by field, and `ObjectWriter` and `ObjectReader` save and load through that. They know nothing about the type itself:

```cpp
void Describe(TypeBuilder<DoorComponent>& type)
{
	type.SetName("Door");
	type.Field("openAngle", &DoorComponent::openAngle).SetLimits(0.0, 3.14).AddOldName("angle");
}
```

- `Describe` is a function beside the type, or a friend inside it for private fields. A static member function is not found. It has to be declared before the first use of `GetType`. Enums need one with an `EnumBuilder`.
- A described type needs a default constructor. It may not contain itself, also not in an array.
- Fields can be numbers, `bool`, `XMFLOAT2` to `XMFLOAT4X4`, `std::string`, `Entity`, described structs and enums, and `std::vector`, `std::array` and `std::optional` of these. No `std::vector<bool>`.
- Files stay loadable when fields are added, removed or moved, renamed with `AddOldName`, or changed to another number type. Fractions are cut off for integers. A number which doesn't fit is left out.
- Enum values are saved by name, so their numbers may change. A renamed value needs `OldName`.
- **The numbers of `ValueKind` are in files.** Never change them, add new kinds at the end.
- A field which is missing or can't be used keeps the value of the object. An array of arrays which doesn't fit as a whole is not changed at all. A number outside of its limits is moved to the limit. `GetIssues` lists what couldn't be used, not the fields which the type no longer has.
- `ObjectReader` never throws for bad content: `Read` returns false after damaged data, and fields read before are changed already. A wrong description throws.
- Elements of a `std::vector` are read into new ones, elements of a `std::array` keep the fields which are missing.
- Entities are saved as ids. The writer and the reader get a function which translates them.

Without the C++ types:

- `DynamicObject` is an object of named fields made at runtime. Writer and reader give and take it byte for byte like a described type, also from data alone.
- `TypeSchema` holds descriptions as data, with default values, and goes into `.types` files (version and checksum, loading throws for damaged data). `ObjectReader::Read(schema, ...)` converts stored fields by the same rules as for described types. **A change of these rules has to be made in both readers of `ObjectReader.cpp`.**

## Scene files (`Src/Scene/SceneFile.cpp`)

- `SceneFile` saves a scene to bytes or a file of `AssetType::Scene` and loads it again. Reading is done by `SceneContent`, which [prefabs](#prefabs-srcsceneprefabcpp) use too. Saving a loaded scene gives the same bytes. `.scene` files are sources of assets, and `LoadAsset` loads the imported one by source path or id.
- **`SceneLoadContext`** holds what a load needs: a `Graphics` for meshes, materials and render textures, a `PhysicsWorld` for bodies, an `AudioSystem` for sources, geometry and reverb volumes (without one they are left out, with one issue for each type), an `AssetLibrary` (the shared one if null) and `findBus` for the buses of sources. With `graphics` the load works in `InitializeScene` and while the application runs, like `AddModelFromFile`. Without it, such as on a server, the same file gives the same entities, ids and colliders, no meshes and no render textures.
- Saved: a flag whether there are settings, settings (environment, post process, time scale, active camera), materials made in code, physics shapes (each once, sharing stays), entities with id, name and hierarchy, and their components in `ComponentTypes`: transform, lights, camera, free camera, water, particle effect, primitive, light sphere, view model tag, levels of detail, material names, model component, mesh sources, prefab origin, animator, skin, joint attachment, reverb volume, physics body, physics joints, sleep of dynamic bodies, decal, foliage, render target of a camera, audio source and audio geometry, positions of audio sources, materials which show a render texture, and timers and coroutines of `SceneActions`.
- `SceneSaveResult::issues` names what can't be saved: a `MeshComponent` without a fitting `MeshSourceComponent`, an animator whose animation set doesn't come from `AnimationSets`, a skin of an entity without a mesh of a model, and what of the other components is left out. **Components of a game which are not registered are left out without an issue**, the registry can't list them.
- **Meshes are never saved, their sources are.** `MeshSourceComponent` holds for each mesh of `MeshComponent`, in its order, what it was made from: a basic shape, a mesh of a node of a model, the ball of a light, the lines of a camera or a `MeshGeometry` made in code. `EntityFactory` and `ModelImporter` fill it. **Whoever creates or moves meshes has to keep it in step**, as `CreateModelWithLevels` does.
- `SceneModelLoad` builds the meshes after all components and materials. Each model is read once per load, and geometry is shared with models added in the usual way (`ModelImporter::GetGeometryKey`). A mesh which can't be made is reported and removed together with its source, its material name and its place in `LodComponent`.
- **Models which changed**: nodes, joints and clips are found by number if the name still fits, otherwise by name if exactly one has it (`SceneModelTypes`).
- **Animators** are saved with their animation set (asset and scale) and the state of `AnimatorComponent::GetState`, so they go on as before. `SkinComponent` is made again from the model, only its animator is saved.
- **Assets** are referred to by `AssetPath`, id and source path. The id wins, so that a moved file is found, the path is used for an unknown id. One `SceneAssets` per save or load holds the library (`SceneLoadContext::assets` or the shared one) for components and tables, and only opens it if something refers to an asset. `LoadClip` and textures still load from the shared library.
- **Materials**: the scene keeps plain `MaterialData` beside every `Material` which was added with `AddMaterial`, except those of models (`isFromModel`), which the model brings again. With `graphics` materials are created from both. A name which doesn't exist after that is reported, and the mesh gets the material of its model or a plain one (`$missing`). Materials which an application makes itself have to be added before the load.
- **Shapes of `ModelShapes`** are saved by their description, not as triangles, and come from `ModelShapes::GetShared` again.
- **Render textures** are saved by size and created while loading, which needs `graphics`. Without it the camera component and the materials which show one are left out. All render textures have one size, another one is refused.
- **Audio sources** keep the values which can be changed on them, the clip (path and load mode) and the name of their bus, which `findBus` looks up. Without a match they play on the master bus. Effects are not saved, nor sources with clips made from samples.
- **Playback positions** are a component type of their own, `AudioPosition` (hidden from `ComponentAccess`), written only for sources whose position isn't 0, and set after the source is made. A loaded sound goes on where it was, a paused or ended one too. Prefabs leave it out, so sounds of instances start from the beginning. A position past the end of a clip which became shorter is reported.
- **Audio geometry** saves the mesh of the component, without scale, and places it with the transform it has then. A scale or, for static geometry, a pose which changed after it was added is applied after loading.
- **Tables** (`SceneTables.h`) hold objects which components share by pointer, once each: decal materials and their images, foliage fields, mesh geometry made in code, render textures, materials which show one, audio clips and meshes of audio geometry. They come after the components as blocks with name and size, and a file without such objects has none. Arrays are blocks of bytes. An entry may only refer to tables registered before its own, and a game adds one with `SceneTables::Register`. `SceneFile::CheckContent` walks the format without knowing any type, for the importer: **change it with the format**.
- `Scene::RemoveAllEntities` removes everything at once, without creating a camera for the removed one, so that the next load is one into an empty scene again.
- `Sandbox.exe -level` (`LevelSample*.cpp`) is the example: a level with prefabs from a file, the same file loaded headless, and the comparison of both.
- Into a scene without entities the ids, name indices and settings are those of the file. Into one with entities everything gets new ids, references are translated, and the settings of the scene stay. A material which is there already is kept.
- **Damaged structure throws, refused values don't.** A load throws for data which is cut off or inconsistent, and for bodies without a `PhysicsWorld`. Audio components without an `AudioSystem` don't throw, so that a server needs none. Everything which can be checked is checked before the first entity is created, and a load which throws leaves settings and materials alone and destroys what it created at the next update. A value which is refused, a missing asset or an unknown component only leaves out what has it, with entity, component and reason in `SceneLoadResult::issues`. A `ComponentType` of your own uses `ComponentLoadContext::Report` and `Try` for that.
- Refused are: shape sizes outside of 0.0001 to 1e6 metres and shapes with unusable fields (the bodies which use them are left out), masses of moving bodies outside of 1e-6 to 1e12 kg, moving bodies further out than 1e9, cameras with near and far plane at the same place or a projection which DirectXMath asserts on, levels of detail which don't fall, joints with unusable values or to a body further out than 1e9, values which a decal, foliage, render target or audio component doesn't accept, and what the check of a registered component throws for. Saving does not check this. Other unknown fields and values outside of their limits are handled as by `ObjectReader`.
- **Physics**: velocities, mass, center of mass, damping, locks and gravity are read from the body, friction, restitution and `reportsContacts` from the description. Moving bodies are saved at their pose, not at the interpolated transform. The center of mass is only set if the shapes give another one, so that the inertia is the same. A pose which the body gives back with rounding errors only is saved as it was, so the bytes don't change.
- **Joints** are saved if they were made with `PhysicsJoints::Add`: `PhysicsJointsComponent` is on the entity of body A, and holds name, entity of body B (or the world) and the `PhysicsJointState`, with frames in the bodies, so angle and position 0 stay where they were. They are made after the bodies of all entities (`ComponentLoadContext::afterBodies`), and in steps both entities appear together. A joint whose other entity is gone or not saved is left out with an issue, never turned into one to the world, and so is one whose body isn't made. A broken one stays broken, one which the motion types of the bodies don't allow is kept without acting.
- **Sleep** of dynamic bodies is a component type of its own (`PhysicsSleep`), which has no fields and which `ComponentAccess` doesn't list, so a scene without sleeping bodies has the same bytes as without it. `PhysicsBody::RestoreSleep` is called after the joints: PhysX only wakes a sleeping body when its support goes if a step has found their touch. So the body is awake for the first fixed step (`IsSleeping` is true all the same), and after it is asleep at exactly the saved pose. A setter which wakes, a push, a body nearby which is destroyed or moved before that step, or nothing which holds it leaves it awake. In steps bodies are held with `PutToSleep` until everything is there. Scenes and `SceneFragment::Restore` keep the sleep, prefabs don't write it, and `Duplicate` ignores it: at another place there may be nothing below.
- **Not saved**: targets of kinematic bodies which are pending, contacts and impulses of earlier steps (a stack which was not asleep yet settles again), joints made with `PhysicsWorld` instead of `PhysicsJoints::Add` (reported), `userData`, layer collisions and world options, timers and coroutines without a registered action (see `SceneActions`) and systems.

### Prefabs (`Src/Scene/Prefab.cpp`)

A prefab is an entity with everything below it, to be added to scenes any number of times. Its content has the format of scene files without settings, and it is saved in files of `AssetType::Prefab` (`.prefab`, imported like `.scene`). `Replication::RegisterPrefab` of networking is something else: there a function of the game makes the entities.

```cpp
// once, Prefab::GetShared shares one object while someone holds it: keep it while instances are spawned
m_crate = Prefab::GetShared("Assets/Prefabs/Crate.prefab");
// or from an entity: Prefab::CreateFromEntity(scene, entity).prefab, then SaveToFile

PrefabPlacement placement;
placement.position = { 0.0f, 5.0f, 0.0f };
const PrefabInstance crate = m_crate->Instantiate(scene, { &graphics, physics.get(), audio.get() }, placement);
```

- `CreateFromEntity` takes only the materials, shapes and table entries which the entities use, and no playback positions. Materials are those named by a `MaterialComponent`: one which only a component of a game names is left out. References to entities outside become null, which the issues tell. Ids become 0, 1, 2 and so on and name indices 0, so a prefab made from its instance has the same bytes.
- `Instantiate` works like a load of a scene file into a scene with entities: new ids, references point into the instance, settings, active camera and existing materials stay. Its context has to hold what the components need. Throws leave nothing behind.
- Instances are awake, also those of an entity which slept.
- `PrefabPlacement`: position and rotation of the root, relative to the optional parent. What isn't given is the saved one, the scale always is. Bodies, sounds and volumes are made at the place, and a moving body keeps its velocities relative to its rotation. Its joints to the world move with it, joints to entities outside of the prefab are left out with an issue. **Below a parent the root gets no physics body**, which the issues tell. Foliage stays where it was scattered, since its component doesn't use the transform.
- The root of an instance of a prefab which comes from a file has a `PrefabComponent` with its asset, which scene files keep. A prefab made from an instance leaves the one of the root out. Instances are complete copies: changing a prefab changes no scene.
- **Further instances are cheap**: the `Prefab` reads its content once and keeps models, physics shapes with their cooked meshes, table objects, animation sets and geometry buffers. In Release a new one of 5 entities takes about 0.01 ms headless, and one with two meshes about 0.15 ms with graphics. Materials are made once per scene.
- **Shared between instances** is what is shared between components: shapes, decal materials, foliage fields, clips and **render textures**, so all instances of a camera with a render texture draw into the same one.

### Fragments (`Src/Scene/SceneFragment.cpp`)

For undo and copies: `SceneFragment::Capture` takes some entities with everything below them, `Restore` puts them back after they were destroyed, `Duplicate` adds copies. It is the format of scene files without settings, with the ids of the scene, written by `SceneFile::Write` and read by `SceneContent`, so it holds what a scene file holds (`GetIssues` tells what is left out).

- **Ids stay, handles don't.** Whoever keeps an entity for longer keeps `GetEntityId` and asks `FindEntityById` (which looks through all entities). A restored scene saves the same bytes as before.
- Timers and coroutines of `SceneActions` come back with the rest which they had at the capture, with new handles.
- `Restore` also puts them at their place among the children of a parent which stayed, sets the active camera again if it was one of them, and throws if a living entity has one of the ids. It works before the scene removed the destroyed ones.
- **References from entities which stayed** are remembered at the capture and set again where they are null or dead: in components made with `ComponentTypes::Create` and those kept as data (`DataComponents`), both at any depth, `SkinComponent`, `JointAttachmentComponent` and the joints of `PhysicsJointsComponent`, which are made again with the state they had at the capture. **Not covered**: components of a `ComponentType` with functions of its own, fields which a description leaves out, and handles in code, timers or joints made with `PhysicsWorld`. References from the fragment to entities which are gone become null, with an issue. So undo in the reverse order of the changes.
- Components without a registered type are always kept (`keepsUnknownComponents`), without an issue.
- A body which slept sleeps again after `Restore`, also those outside which the removal or a restored joint woke and which did not move since. Copies of `Duplicate` are awake.
- `Duplicate` gives new ids and name indices. References inside of it point to the copy, others to the same entities as before.
- The objects which components share (tables, physics shapes) are **kept by the fragment**, not made again, so restored and duplicated entities share them with the others. A changed terrain tile is copied at the capture.

### Loading in the background (`Src/Scene/AssetPreparation.cpp`)

Everything which takes long is prepared first. Then the usual load runs at once and gives the same entities, ids, names and issues. There is no second way of making entities: the regions of a world only run the same code in steps (`SceneCreation`, see Large worlds).

```cpp
// in the application, such as in OnUpdate. The handle is a member
m_preparation = AssetPreparation::PrepareModel(jobs, { &graphics }, path, 10.0f);
// also PreparePrefab(jobs, context, path or id) and PrepareScene

if (m_preparation.IsDone()) // GetProgress for a bar, HasFailed and GetError for problems
{
	scene.AddModelFromFile(graphics, path.c_str(), 10.0f); // or Prefab::GetShared(...)->Instantiate, SceneFile::LoadAsset
	m_preparation = {};
}
```

- **The handle owns what was prepared**: keep it until the load is done. Dropping the last copy cancels what has not run and frees the rest. Load with the same path, scale and context, otherwise what differs is made by the load as usual.
- In jobs: reading content and models, animation sets, shapes with their cooked meshes, audio clips, textures, shaders and vertex data. On the main thread, as one function each in `UpdateMainThread`: table objects, `ResourceList` entries, descriptors and buffers. Without `Graphics` in the context only what needs no GPU is prepared.
- A failure is told by the handle, the load then throws or reports what it does without preparing. A handle whose job system is destroyed counts as done.
- **Blocking loads use the jobs too** if the scene has a `JobSystem` (`Scene::SetJobSystem`, the applications set theirs): `AddModelFromFile` and `AddModelsFromFile`, `SceneFile` loads and the first `Instantiate` of a prefab prepare and wait.
- `PrepareScene` is for `LoadAsset`, not for `LoadFromFile`. The prepared content is taken by the next load of the asset, further ones read the file again.
- `ModelContent::LoadShared` reads a model once however many prepare or load it at the same time, from every thread.
- A component type or table of a game takes part with `ComponentType::collect` or a static `Collect` of the table, which add to `PreparationNeeds`. Without one its load does the work.
- What stays in the frame which creates, with the chess set (Release): about 5 ms for the entities, 3 ms to initialize the meshes and 3 ms for buffers which grow.

## Large worlds (`Src/Scene/WorldStreaming.cpp`)

A world is a grid of square regions, each with a scene file of its own which holds **world positions**. `WorldDescription` lists them (region size, origin, and for each region its integer coordinates and scene) and is kept in a `.data` definition. A game which makes worlds with tools calls `DataTypes::Register<WorldDescription>()`. `WorldStreaming` keeps the regions near some points loaded, also without `Graphics`, such as on a server with the points of several players. The engine has the mechanism, the game decides the rules.

```cpp
// in the game, the streaming object is a member
const std::shared_ptr<const WorldDescription> world = DataFile::Load<WorldDescription>("Assets/Worlds/island.data");
m_streaming = std::make_unique<WorldStreaming>(*world, jobs, scene, SceneLoadContext{ &graphics, physics.get(), audio.get() },
	WorldStreamingOptions{ 500.0f, 700.0f });
m_streaming->SetUnloadCallback([this](WorldRegionCoordinates region, std::span<const Entity> entities) { Remember(region, entities); });

m_streaming->SetPoints(std::span(&playerPosition, 1));
m_streaming->LoadNow(); // at the start and after a teleport, blocks

// every frame, such as in OnUpdate
m_streaming->SetPoints(std::span(&playerPosition, 1));
m_streaming->Update();

m_streaming->Release(car); // it was driven out of its region and stays
```

- A region is loaded when a point is within `loadRadius` of its square (on x and z) and unloaded when all are beyond the larger `unloadRadius`. Regions are prepared in jobs (`AssetPreparation::PrepareScene`), nearest first, `preparedAtOnce` of them. One region is created at a time, over as many updates as it needs. Each `Update` goes on with that **or** unloads one region, and they take turns if both wait. Finding what to load costs by the points and the radius, not by the size of the map.
- Loads have `SceneLoadContext::isAdditive`: settings, ids and the active camera of the scene are never those of a region, also if the scene is empty. Cameras and lights of regions work like others, and count for the limits of `SceneLimits.h`.
- **A region owns the entities of its file.** Unloading destroys those without a parent, with everything below them, also what the game has put there. One which the game has put below an entity outside of the region goes with that one, and `Release` gives a root and what is below it to the game. What the game has taken is there twice after the region is loaded again: remembering changes is its job, with the two callbacks. They may not call `Update`, `LoadNow` or `UnloadAll`.
- **Creating takes several updates** (`SceneCreation` in `SceneContent.h`), each at most `createMilliseconds` long plus what one group takes. A group is a hierarchy together with all that its components refer to, and appears **complete**: entities, components, bodies and meshes. Entities of later groups don't exist for any system or for game code, also not in `ForEach`. The region stays `Preparing`, `GetEntities` is empty and the loaded callback waits until all groups are there. `createMilliseconds = 0` creates one group per call.
  - Entity ids and names are those of a load at once. The entities of the game which are made meanwhile get later ids.
  - The game can destroy or `Release` entities of groups which are there. Unloading, moving away, destroying the streaming or an exception removes the half made region.
  - Dynamic bodies have no gravity until the region is complete, since what they rest on can come later.
  - `LoadNow` finishes it at once. `RemoveAllEntities` doesn't: call `UnloadAll` first.
- **New meshes of regions** are initialized over updates if more are waiting than fit into `Scene::SetNewMeshBudget` (1.5 ms, at least 8 per update), and drawn from the update in which they are ready, oldest first. Other meshes are all initialized in the update after their creation, as are the waiting ones after `LoadNow` or `Scene::InitializeAllNewMeshesAtOnce`.
- A region which can't be loaded is `Failed` with `GetError`, and tried again only after it was beyond the unload radius.
- **Materials** which regions brought are released after an unload if no entity has them in a `MaterialComponent` (`Scene::ReleaseUnusedMaterials`). Materials of the application stay. Code which holds only the name of a material of a region can't rely on it.
- What goes with them on the GPU: textures give back their descriptor slot, static constant buffers their space, and `DecalPass` drops the textures of decal images which no one holds anymore. `DescriptorHeap::MakeOwner` is how a slot is tied to the life of something; its result has to be kept.
- `SetRadii` changes the radii for the following updates.
- `Sandbox.exe -world` (`Sandbox/Src/World/`) is the example: a world made from code into a content folder of its own (`SceneLoadContext::assets`), streamed around a camera and a car which is released once it leaves its region, with a check without a GPU (`-headless`) and a measured drive (`-cross`).
- Destroying the object cancels preparations and leaves what is loaded. `UnloadAll` removes it, and the next `Update` loads again unless the points are gone.
- A scene which is not imported can be created in steps too: `SceneCreation::FromContent` with a `SceneContentAsset` made from its bytes, as the editor does for neighbour regions.

## Jobs (`Src/System/JobSystem.h`)

- `Application` and `HeadlessApplication` have a `JobSystem` named `jobs`. `Run` starts a function on a worker and returns a `Job`, `ParallelFor` splits a loop, and the calling thread takes part.
- **Jobs may not use the scene, the registry, `Graphics`, `ResourceList` or the profiler**: none of them has locks. Give the result to the main thread with a completion function or `RunOnMainThread`. The exception are the jobs of `Texture::Prepare` and `Shader::Prepare` (section 8, "Prepared resources"), which only create resources through the device. PhysX shapes may be cooked in jobs with `PhysicsWorld::GetShapeCooker`.
- What a job captures has to live until it is done. Members of a derived application are destroyed before the job system.
- `Background` jobs are for long work such as loading. `Normal` ones are taken first, and background jobs leave one worker free if there are several.
- `UpdateMainThread` runs the queued functions every frame, before the `Normal` systems, with a budget of 2 ms. It runs at least one, so one long function still makes a long frame.

## Log (`Src/System/Log.h`)

- `Log::Write(LogLevel::Info, "game", "...")` writes a line with local time, level and category, for the engine and the game, from any thread. It always goes to the debugger output. Each message is written to the file at once, so a crash loses none.
- **The engine never opens a file by itself**: the game calls `Log::Open(path)`. The file of the last run becomes `<name>.previous<ext>`. If another running program writes to the file, `<name>-2<ext>` up to `-9` is used. `Open` returns false if no file can be made, and the game runs without one. `Log::Close` ends it.
- Threads which may not wait or allocate, such as audio threads, use `Log::WriteRealtime`. It only queues (256 entries, long texts are cut). The next `Write`, `Flush` or `Close` writes them, and one line tells how many the full queue lost. The audio system calls `Flush` in its `Update`.
- A message which repeats right after itself is written once and then as `repeated n times`. The file stops at 64 MB (`Log::Options`).
- Steam Audio, PhysX, RmlUi (category `ui`), failed jobs which nobody looked at and broken particle meshes are logged.

## Input and window (`Src/System/`)

- `Input` needs no window: `Window` fills it from messages and `GamepadPoller` from pads, tests do it by hand. Everything it reports is about the current frame, so read presses in `OnUpdate`: `OnFixedUpdate` runs zero or many times in a frame.
- Mouse buttons are keys (`VK_LBUTTON`). A tap within one frame gives both `GetKeyDown` and `GetKeyUp`.
- `GetTextInput` is UTF-8 without control characters. Text fields use it together with `GetKeyRepeated` for keys such as backspace.
- **Game code uses `InputActionMap`**, not keys: named actions with bindings which can be changed, saved and loaded. It has no state of its own and calculates everything from `Input`. Use one map for each way of playing, such as walking and driving, and `SetEnabled`.
- Give looking with the mouse and with a stick separate actions: the first is a movement, the second a speed.
- While ImGui uses the keyboard or mouse, `IsKeyboardCaptured` and `IsMouseCaptured` are true. Actions and the free camera follow them, the plain getters such as `GetKeyDown` don't.
- Escape switches the mouse look, in `Application::Update`, unless `builtInTools.escapeKey` is off. An application which uses the key too has to switch that off, or switch back as `PlaygroundControls` does.
- `GamepadBackend` is abstract; `Gamepad.cpp` combines `Src/System/XInput/` (Xbox compatible pads) and `Src/System/DualSense/` (PS5 DualSense and DualSense Edge over Windows HID, USB and Bluetooth, including adaptive trigger effects and feedback state reporting). Only `Gamepad.cpp` may include from those folders. Pads read as neutral, don't vibrate and release adaptive trigger effects while the window has no focus.
- `Window::SetFullscreen` is borderless, on the monitor the window is on. Alt+Enter does the same. The new size comes through the usual resize.
- The thread of the window is aware of the DPI, so all sizes are real pixels. ImGui is scaled by the DPI, but not sizes which are written as pixels in the code.
- `Graphics::SetVSync(false)` presents at once. Nothing limits the frame rate then, so **multiply by `deltaTime`**: thousands of frames per second are possible.

## For editors and tools

- `Application::SetSimulating(false)` (also on `HeadlessApplication`): no physics, `Fixed`, `Normal` or `Late` systems, timers or coroutines. Particles and the time of surface shaders stand still (foliage wind and water use their own clocks), animators are posed but don't advance, and the audio system is paused (`AudioSystem::SetPaused`; a pause of the game stays). Input, UI, `OnUpdate`, `OnLateUpdate`, jobs, camera, `Scene::Update` and rendering go on. Lines drawn in the last fixed step stay.
- Move entities, not bodies: without simulation the application calls `Scene::MoveBodiesToEntities` before `Scene::Update`. Call it yourself to query or save bodies in the frame of the change. Velocities are kept.
- `Application::builtInTools` switches off the built-in windows, keys and the free camera. `SetCursorLocked` together with `Scene::UpdateFreeCamera` looks around while a button is held.
- `ImguiLayer::SetPostedInput` lets posted mouse messages reach ImGui, for tests.
- `ImguiLayer::SetIniFile` gives a program a layout file of its own, `Window::SetCloseHandler` asks before the window closes, and entities with `UnsavedComponent` are left out of saved scenes.
- Docking is off until `ImguiLayer::SetDocking(true)`. The application then draws a dock space over the window each frame, whose empty middle shows the scene and gets the mouse. There are no windows outside of the main window.
- `ScenePicking` (rays, world to screen) and `ScenePicker` need no `Graphics`. Window points are the client pixels which `Input::GetMousePosition` gives. Hits are as exact as their `PickAccuracy`: triangles of primitives, generated meshes, models (loaded from their imported files) and terrain, boxes for skinned meshes and moving surface shaders, spheres of a size on screen for entities without a mesh. View models and foliage are not picked as what they show.

## Editor (`Editor/`)

`Editor.exe`, an application of its own which makes scene files. It is not simulating, switches the built-in tools off and knows no code of any game. Nothing of it is in `Src/`; what any editor needs is in the engine (see "For editors and tools").

| Files | What |
| --- | --- |
| `EditorUi*` | UI documents (`.rml`, `.rcss`), see below. `Document`, `Editing`, `Values`, `Layout` and `Preview` have no ImGui and are tested |
| `EditorDocument`, `EditorHistory`, `EditorCommands` | The edited scene, its file and selection, undo. No ImGui, tested without a GPU |
| `EditorSceneSettings`, `EditorEndpoints`, `EditorGrid`, `EditorCamera`, `EditorAutosave` | Settings of the scene with undo, the list of endpoints with warnings, the ground grid, moves of the camera, copies of unsaved work. No ImGui, tested too |
| `EditorTree`, `EditorInspection`, `EditorRotation`, `EditorViewport`, `EditorProject` | What the panels and the viewport decide. No ImGui, tested too |
| `EditorObjects`, `EditorGizmo`, `EditorGizmoTool` | New objects, copies, groups; the math of the handles and their drags. No ImGui, tested too |
| `EditorMaterials`, `EditorAssets`, `EditorImport` | Materials with undo, what assets are used by and what a drop does, runs of `AssetImporter`. No ImGui, tested too |
| `EditorAssetTools`, `EditorMaterialPanel`, `EditorAssetPanel`, `EditorThumbnails`, `EditorAssetCheck` | The windows of materials and assets, drag and drop, small pictures as textures of ImGui, their part of `-check` |
| `EditorTerrain`, `EditorTerrainTool`, `EditorTerrainCommands` | Making terrain, layers and kinds of plants; brush strokes; their undo. No ImGui, tested too |
| `EditorTerrainPanel`, `EditorTerrainCheck` | The Terrain window and dialog, the ring of the brush; the terrain part of `-check` |
| `EditorApplication`, `EditorEditing`, `EditorNavigation`, `EditorStart`, `EditorMarks`, `EditorTreePanel`, `EditorInspectorPanel`, `EditorUiScreen` (picker of the `.rml` of a UI screen), `EditorEndpointsPanel`, `EditorSettingsPanel`, `EditorDialogs`, `EditorCheck`, `EditorCheckInput` | Window, ImGui, menus and keys, the camera, questions at the start, icons and outlines, panels, dialogs, `-check` |

- **Every change is an `EditorCommand`** run by `EditorDocument::Execute`, and commands refer to entities by id only. Only `EditorCommands.cpp` calls the functions of `ComponentAccess` which change something, and `EditorDocument::GetContext` gives the `SceneLoadContext` for them. Commands with the same merge key are one step (a drag).
- **Changes of fields** are `EditorComponentCommand`: it keeps the component of each entity as bytes before and after whatever the function does. New things to place go through `EditorDocument::Create`, whose undo keeps them as a `SceneFragment`.
- **The camera of the viewport** is an entity of the scene with `UnsavedComponent`, which `SceneFile` leaves out. The document makes the scene's camera the active one while it saves. Whatever lists entities has to ask `EditorDocument::IsListed`.
- Panels are made again only after a change: `GetRevision`, `GetTreeRevision` and the hierarchy revision of the scene. Changes which a panel wants are run after it is drawn, loads at the start of the next frame.
- **Nothing of a game gets lost.** The document loads with `keepsUnknownComponents`, which also keeps surface shaders which aren't registered. After `Open` it writes the scene again and compares: if the file would differ, `GetSaveLosses` is not empty and `SaveAs` refuses that file until `AcceptSaveLosses`.
- **Handles** are shapes in window points (`EditorGizmo::GetShapes`), which are both drawn and tested against the mouse, and they take a click before picking does. A drag is one step of `SetTransforms` with a merge key of its own; cancelling discards it (`DiscardStep`). The math takes points relative to the camera first, so it holds far from the origin.
- **A new mesh is stood on what is under it** one frame later (`EditorObjects::Settle`), when the scene has its box. It is not a step of its own.
- **Settings of the scene** (environment, post process, time scale) are walked through their `TypeDescription`s; a new kind of value in them needs a case in `EditorSceneSettings.cpp`.
- **Materials which the editor added** for objects (commands with `MayAddMaterials`) are left out of a save once no entity uses them, through `SceneFile::Save`. Materials of the opened file and of other commands stay.
- **A brush stroke** applies dabs every 1/60 s at where the mouse was then, so it doesn't depend on the frame rate, and aims at the ground as it was before the stroke. It is changed directly and becomes an `EditorStrokeCommand` on release: per tile the XOR of the changed rectangles, packed, and the replaced density maps. The first step of an asset's tile keeps the shared tile, so undo gives the reference back.
- **Autosave** serializes on the main thread (`EditorDocument::Serialize`) and writes on a thread. A locked file marks the copy of a running editor.
- `-check` clicks with posted messages (`ImguiLayer::SetPostedInput`): ImGui otherwise drops the position, since Windows ends its mouse tracking when the real cursor is elsewhere.
- **Materials** are changed by a command of `EditorMaterials` which keeps every material and list of materials it touches before and after (`MaterialAccess::Save`), so an operation which fails half way leaves nothing behind.
- **Imports** run `AssetImporter.exe` as a process of its own, without waiting. Afterwards `AssetLibrary::ReopenShared` takes the new files without a restart. Textures and models which are loaded already stay as they were until the editor starts again.
- Tests compile the files without ImGui: list a new one in `Tests.vcxproj` too.

Large worlds (`EditorWorldWorkspace`, the map is `EditorWorldPanel.cpp`):

- `EditorWorldDocument` is the `.data` file of a `WorldDescription`, with its own undo. Scenes of regions are entries of the asset list of the project, added when a region is made, and are never deleted. **One region is edited at a time**: it is an ordinary scene with world positions, opened as any other, and the open region is the one whose file is the open scene.
- A new region has settings and no entities: **no sun and no camera**, since a game streams many regions at once (two directional lights at most). `EditorNeighbours` adds an unsaved "Editor sun" while the scene has none of its own.
- `EditorNeighbours` creates the neighbour files in steps (`SceneCreation::FromContent`) into the open scene. Their entities have `UnsavedComponent`, so they are not listed, picked or saved, and `TerrainLockedComponent`, so brushes of `TerrainEditing` leave them. Lights, cameras, bodies, sounds, particles, navigation and endpoints are taken off. `Scene::GetNumbering` / `SetNumbering` keep ids and name numbers of the open scene as they were, and the materials they bring are left out of saves unless an own object uses them. Whatever walks all entities has to ask `EditorDocument::IsListed`.
- `EditorMoveToRegionCommand` writes the other region's file and saves the open one at once (`EditorCommand::SavesAtOnce`), also on undo, so objects are never twice or nowhere. A file which can't be loaded and saved without a difference is refused (`EditorRegions`), also for copies of regions.
- `EditorRegions::FindSeams` compares the edges of open and neighbour tiles, `EditorTakeEdgeCommand` takes over their heights.

UI documents are a second kind of document (`EditorUiWorkspace`), open behind or before the scene:

- `EditorUiDocument` holds the texts of the `.rml` and of the linked `.rcss`, with one history of `UiTextEdit`s over them. `EditorUiEditing` changes them only through `UiSource` and `UiStyleSource`. Elements are named by their index in the source (valid until the next change) and by path (the selection).
- `EditorUiPreview` loads the marked text into `Application::ui` after each change, by the file name from an added folder (as a game loads it, so asset paths stay relative), with sheet contents by `SetFileContent`, and `UiPreviewModel` in the place of the game. `UiSystem::SetView` lays it out at a chosen size and draws it scaled into the free middle (`UiDrawList::area`, used by `UiGraphicsBackend` as viewport).
- `EditorUiCanvas` is what the mouse does there, fed with points of the layout: also the tests and `-check-ui` call it.

## Game UI (`Src/Ui/`)

Menus and HUDs of a game: RmlUi documents (`.rml`, `.rcss`, sizes in `dp`). ImGui stays for tools. No RmlUi type is in a header outside of `Src/Ui/RmlUi/`.

- `Application::ui` is the `UiSystem`, `HeadlessApplication` has none. The library starts with the first document, so an application without one pays nothing. Add the folder of your documents with `AddFolder`; relative paths are also looked up in the assets and in `Ui/` beside the program. `engine:base.rcss` gives the elements their looks.
- Values and lists come from data models, which have to be made and filled with their names **before** the document loads. Events are `UiElement::On`. Long lists use `UiSystem::CreateVirtualList`, which only makes elements for the visible rows.
- A document shown as modal takes mouse, keys and pads: `Input::Is...Captured` are then true, and presses which the UI used are consumed, so actions don't see them. The cursor is freed while one is open. ImGui goes first.
- **Documents of a scene** (`UiDocumentComponent`, saved as `UiDocument`: `document`, `isShown`, `isModal`, `order`). `Application::sceneUi` loads them at the first update after they appear and closes them when the entity or component is gone, also in the frame of a destroy. Data models have to be made before that (a missing one is logged), or before `sceneUi.GetDocument(entity)`, which loads at once. Changes of the component are applied; what the game does to the document stays otherwise, and one which it closes isn't loaded again. `builtInTools.sceneUi` off (the editor) loads none.
- `document` is what `LoadDocument` takes. A path below the asset root (`Assets/Ui/menu.rml`) works in every application, also in editors; a name relative to an `AddFolder` only where that folder is added. `.rml` files are not imported: a game ships them itself, with their sheets.
- Scale is `output height / 1080 * UiSystem::SetScale`, without the DPI of the monitor.
- Fonts: Segoe UI as family `ui`, with Yu Gothic UI, Malgun Gothic and Microsoft YaHei of Windows as fallbacks. A game adds its own with `LoadFont`.
- Images are imported textures (by path), `image:<name>` for `CreateImage` (pixels) and `SetImage` (a texture or `RenderTexture`).
- `UiPass` draws at output size with premultiplied alpha. With `UiSystem::SetView` (editors) the layout has a size of its own and is drawn into a rectangle of the output. The library is `VcpkgPorts/rmlui`, which also breaks Japanese and Chinese lines between characters.
- Not there: `box-shadow`, `filter`, `backdrop-filter`, `mask-image` and gradients (they need layers and shaders in the render interface), and sounds: an application plays them from endpoints (recipe).

For editors (tests in `UiSourceTests.cpp`):

- The text of a file is changed, never written from a loaded document. `UiSource` reads an `.rml` as `BaseXMLParser` of RmlUi does (no void elements, `data-for` keeps its content as text, comments don't divide text), `UiStyleSource` an `.rcss` or the content of `<style>` as its `StyleSheetParser`. Each change returns a `UiTextEdit` for undo. Elements are named by `GetPath`, which a new sibling of the same tag before them changes.
- Load `GetMarkedText`, never the file: its `editor-source` attributes lead from `GetElementAt` back to the source (`GetSourceNode`), rows of `data-for` to their template. Marks are indices of the text which was loaded, so reload after each change.
- `UiPreviewModel` makes the data models with sample values; update it before loading. Lists inside of rows and lists of plain values stay empty.
- `UiElement::QueryAll` and `GetBox` give what a rule applies to and the margins, borders and padding of an element.
- `ReloadDocument` loads in place of a shown document and keeps scroll and focus; `SetFileContent` stands in for an unsaved file. Lines in messages and `GetComputedStyle` can be off where a tag has its attributes on several lines.

## Endpoints (`Src/System/EventHub.h`)

Files name endpoints, a game listens to the names: it needs no entity handle or element id, and no code of the game is in a file.

- `Application` and `HeadlessApplication` own `events` (the `EventHub`) and `endpoints` (`SceneEndpoints`), and connect them. Main thread only.
- `Listen` takes a name, `"cellar/*"` for everything below a path, or `"*"`, and returns an `EventSubscription` which has to be kept. Listeners are called in the order in which they started to listen, and may listen, stop, emit, destroy entities and load scenes. Events come in the same order in every run.
- **Scene files**: `EndpointComponent` (saved as `Endpoints`) lists `{ kind, name, isEnabled }` and values `{ name, value }` which all its events carry. `TriggerEnter` and `TriggerExit` need a trigger body on the entity, `ContactBegin` and `ContactEnd` another body, which is made to report contacts before the next step. `Custom` ones are emitted by the game with `endpoints.Emit`. `entity` is the one with the component, `other` what touched it. A destroyed trigger still reports the exit with its values.
- The handlers of `PhysicsWorld::SetTriggerHandler` and `SetContactHandler` stay with the game: the engine uses `SetEventObserver`, which is told after them. An entity which a handler removes at once (`RemoveAllEntities`) emits no entry.
- **UI documents**: `endpoint="menu/start"` on an element. A form emits when submitted, inputs, text areas and drop-downs when their value changes (by the player; `SetValue` of code also for sliders and drop-downs, not for text fields. `CommitComposition` sends the change of text from an input method, which RmlUi leaves out), everything else when clicked; `endpoint-event` picks others, several at once (`"click hover focus"`), each emitted with the same name and its kind: `click`, `change`, `submit`, `hover`, `leave`, `focus`, `blur`, and on `<body>` `show` and `hide` (`UiSource::GetEndpointEvents` lists them). `hover` and `leave` only when the mouse moved (not for a document shown or hidden below it, nor for scrolling), and not between children; `focus` and `blur` only for mouse, keys and pads, not for code or callbacks of the game; `show` and `hide` for every change, also by code, closing and reloading. `data-` attributes which no data binding uses are values (`data-item`, per row with `data-attr-data-item`), with `value` of the control and the fields of a form by their names. A listener at the context collects them, so later elements count and `StopPropagation` doesn't hide them; they are emitted in `UiSystem::ProcessInput` and `Update`, outside of RmlUi, so `data-event-click` and `On` work beside them and listeners may close documents. No UI on a server. `entity` is the one of the scene whose `UiDocumentComponent` names the document, null for documents which the game loaded.
- **Documents of a scene** are declared by `SceneEndpoints` from the text of their files, before they are loaded, hidden ones too and in `HeadlessApplication`. It looks below the asset root and in `Ui/` (`SetDocumentFinder` for other folders, `Application` asks its `UiSystem`). The loaded document only adds what its file doesn't name. Endpoints inside of external `<template>` files are only known once loaded. `SceneEndpoints::ReadSceneFile` lists all of a scene file without running it.
- Values of files are text: read them with `GetString`, `GetInteger`, `GetNumber` and `GetBool`, which convert.
- `GetEndpoints` asks the scene and the documents what they offer now, counted by name, kind and source. `GetUnmatched` gives the listened names which nothing declares, such as misspelled ones: ask after the files are loaded. `UiDocument::GetEndpoints` lists one document for tools. Elements inside of a `data-for` template are only known once there are rows.

## Animation (`Src/Animation/`, `Src/Scene/Systems/AnimationSystem.cpp`)

- `AddModelFromFile` handles animated models by itself: it returns a root entity with an `AnimatorComponent`. Without `Graphics` it does the same with no meshes. Control it with `Play(clip name or index, fade time, loop, speed)`, `SetBlend`, `SetTime`, `SetPaused` and `SetSpeed`. For a crowd use `Scene::AddModelsFromFile`, which loads the model once.
- `AnimationSet` (skeleton and clips) is constant and shared by all copies of a file with the same scale. Every node of the file is a joint. Nothing in `Src/Animation/` needs a GPU, so it also works in headless mode.
- `AnimationSystem` runs between `OnUpdate` and the `Late` systems. An `AnimatorComponent` whose pose didn't change costs nothing.
- `JointAttachmentComponent` makes an entity follow a joint, such as a weapon in a hand. Prefer direct children of the animator entity: others follow a later movement of it one frame late.
- `AnimatorComponent::GetState` and `SetState` give and take everything which decides the pose and how it goes on, as plain data.
- **Skinning is in `VS.hlsl`**, with the macro `INPUT_SKINNING`, the same code in depth, shadow and G-buffer passes. Copies share draws, whatever they play. Skinned meshes use a material variant `<name>#skinned`, since the vertex shader belongs to the material, and a depth vertex buffer with bone data.
- Vertices have up to 4 bones, as indices into the palette of the `SkinComponent`, which all primitives of a node share. Matrices are row vectors: `inverseBind * joint`.
- The culling box is the union of boxes around the vertices of each joint, moved with the joint. It is never too small.
- **A playing animation redraws the shadow map every frame.**
- The importer reads model files with `AnimationImporter::ReadScene`, not `Importer::ReadFile`: assimp loses bone weights when it generates normals for indexed skinned meshes. It also reports STEP and CUBICSPLINE keys as linear, so `GltfInterpolation` reads those from the `.gltf` again.
- 1000 animated foxes take 1.4 ms on the CPU in Release, on one thread. Debug takes about 35 times as long.
- Layers, bone masks and joint overrides are in `AnimatorComponent`, `Sandbox.exe -anim-layers` shows them. Not there yet: morph targets.

- **Poses from code:** `SetPose(local transforms of all joints, weight, BoneMask)` is blended over clips, layers and joint overrides, and `GetPose` and `GetModelMatrices` read the current one. Giving the same pose again changes nothing. With weight 1 and no mask the clips go on but are not evaluated. It is not part of `GetState`: whoever gives it owns it.
- **Events** belong to clips (`AnimationClip::events`, sorted by `AnimationEvents::Add`): name, time, number and text. Imported models read them from an optional text file beside the source, `<model file>.events` with `clip<TAB>time<TAB>name[<TAB>number=..][<TAB>text=..]` (`#0` for a clip without a name), and code adds them with `AnimationSets::AddEvent` before the model is loaded. They are not scaled and not part of saved state.
  - An animator fires an event when a playing clip passes its time, also backwards and for each loop of a large step (at most 32 loops). `SetTime` fires nothing. A clip needs a weight, times that of its layer, of `SetEventWeightThreshold` (0.5), so of two cross-faded clips one fires. Clips hidden by a pose from code fire nothing.
  - Read `GetFiredEvents` of an animator, or all of the frame with `Scene::GetAnimationEvents`, by age of the entities. `Scene::SetAnimationEventHandler` is called for each after every animator is updated, so a handler may create and destroy entities.
- **Ragdolls** (`Src/Scene/Ragdolls.h`, headless too): `Ragdolls::Start` drops an animator entity from its pose, `AddImpulse` pushes it, `GetUp` moves the entity below the hips and blends into a clip, `Stop` ends at once. `StartOptions::joint` drops only a part, held by a kinematic body.
  - `RagdollDescription` (`Src/Animation/`) lists joints with a shape, mass and limits, in the frame of the joint and in units of the set. `Ragdolls::CreateDescription` makes one from the skin and shares it between entities of a model and size. Change a copy by hand or save it with `DataFile`, and give it to `Ragdolls::Add`.
  - `Add` also records the poses, so that a later fall goes on with their velocity. Without it a ragdoll starts at rest.
  - Only rotations come from the bodies, except for the ones without a body above them, so the mesh is never stretched. Bodies which are near each other are kept from colliding by joints without limits.
  - The entity keeps its transform while it falls, and its scale has to be uniform. Remove the character's own collider, or give the ragdoll a layer which doesn't collide with it. The bodies' user data is the entity.
  - Sleeping ragdolls cost a check of their bodies and cast no new shadows. A running one is not saved, the scene file's issues say so.

## Physics (`Src/Physics/`)

- `PhysicsWorld`, `PhysicsBody`, `PhysicsJoint` and `PhysicsShape` are abstract, and are all that engine and game code use. The implementation is NVIDIA PhysX 5.5 on the CPU, in `Src/Physics/PhysX/`. Only `PhysicsWorld.cpp`, which holds the factory `PhysicsWorld::Create`, may include from that folder.
- To add a feature: put a pure virtual method on the interface with engine types only, then implement it in `PhysXWorld`, `PhysXBody` or `PhysXJoint`. For a new shape, add a `PhysicsShape` class, a `PhysicsShapeType` value (also in `ComponentDescriptions.cpp`), a case in `PhysXGeometry::GetSimplePart`, its limits in `PhysXWorld` and a case in `SceneFile.cpp`.
- Units are metres, seconds and kilograms. `Update` runs fixed steps of 0.02 s, at most 16 per call, and drops the rest. Use `GetInterpolationAlpha` for smooth drawing.
- The tasks of a step run on two workers (`SetWorkerThreadCount`) **and on the thread which calls `Update`**, through `PhysXDispatcher`. A step is mostly a chain of tiny tasks, so a caller which only waits depends on how soon Windows wakes the workers. Anything which starts other PhysX work on that dispatcher has to call `RunUntilDone` as well.
- `CreateBody` returns `std::unique_ptr<PhysicsBody>`: whoever holds it owns the body, and destroying it removes the body from the world. Queries return plain `PhysicsBody*`, valid only while the owner keeps the body.
- Destroy bodies before their world. If the world goes first, its bodies are detached: their methods throw, but destroying them is safe.
- Shapes are box, sphere, capsule, pyramid, `PhysicsConvexShape` (hull of points), `PhysicsMeshShape` (triangles), `PhysicsHeightFieldShape` (grid of heights) and `PhysicsCompoundShape` (several of the others, each with a pose and friction of its own). A shape can be shared by any number of bodies and worlds, which saves cooking the mesh again.
- **Triangle meshes are only for static and kinematic bodies**, never for triggers. They are surfaces with one side, the same as the drawn one: what is behind them is not found.
- **Height fields have the same limits as meshes**: static and kinematic only, no triggers, not as the shape of a query, one side. Their cells are split like those of terrain. PhysX doesn't know that one height field continues another, so `PhysXHeightFieldContacts` gives contacts within 5 cm of the border of one the normal of its surface: without it spheres, capsules and boxes get caught between two tiles. `eNO_BOUNDARY_EDGES` is not set, it does nothing for spheres and would take the support of edges away. The collider is immutable, a changed tile needs a new shape and body.
- Each body has a layer from 0 to 31. `SetLayerCollision` controls which layers collide; queries take their own layer mask and skip triggers by default.
- Queries: `Raycast`, `ShapeCast` and `OverlapShape` with any shape but meshes and height fields, `GetPenetrations` for the way out of what a shape overlaps. Each body comes once, `partIndex` tells the part of a compound. Set `PhysicsQueryFilter::ignoredBody` to leave out the body which asks.
- Events: `SetTriggerHandler` and `SetContactHandler`, one of each for a world. They are called between the steps, so handlers may create and destroy bodies. Contacts are only reported if one of the two bodies has `reportsContacts`. When a body is destroyed while touching, the other one gets its event with a null pointer and the user data of the destroyed one.
- PhysX forgets touches without a report when pairs are filtered again, and reports only a part of the first impact. `PhysXEvents` corrects both: read its comments before changing it.
- **Sleep**: `PutToSleep` is at once. PhysX wakes a sleeping body when what it rests on is destroyed or a kinematic support moves away only if a step has found their touch, so for one which has never been simulated use `RestoreSleep`. Moving a static support with `SetPose` wakes nothing, except bodies which `RestoreSleep` still holds.
- **Joints** (`PhysicsJoint.h`): fixed, hinge, slider, ball and distance, made with `CreateHingeJoint` and so on. Whoever holds the `unique_ptr` owns the joint. Anchor and axis are in world space, for the poses at creation, where angle and position are 0. They measure body A relative to body B, or to the world when B is null. A ball joint has either one `swingLimit` or `swingLimits` with its own range around each of two axes, such as for a knee.
- A joint whose body or world is destroyed first is detached: `IsAttached` is false, its other methods throw, destroying it is safe. A broken joint stays readable but does nothing, and `SetJointBreakHandler` tells about it.
- **Joints which are saved** are made with `PhysicsJoints::Add(scene, world, entityA, entityB, description, name)`: the component owns them, the game finds them with `PhysicsJoints::Find` or `FindAs`. `GetState` tells everything a joint is as it was given, also when detached, and `PhysicsWorld::CreateJoint` makes the same one from it. A body which `ComponentAccess` makes again gets its joints back (`PhysicsJoints::Reconnect`), and a body which is moved without simulation (`MoveBodiesToEntities`, `PhysicsBodyEditing::Move`) takes its joints to the world along.
- Joined bodies don't collide with each other unless `bodiesCollide` is set.
- **A chain which carries much more than its own weight needs `PhysicsSolver::TemporalGaussSeidel`** in `PhysicsWorldOptions`. With the default solver, 10 links of 0.5 kg which swing with 5 kg at the end fly apart. An application replaces `physics` at the start of `InitializeScene`, before there are bodies.
- PhysX errors are collected by a callback and thrown after the call returns, never from inside it. An error while destroying a body is thrown by the next physics call instead.
- `AddForce`, `AddForceAtPosition` and `AddTorque` last for one fixed step. Call it from `OnFixedUpdate`: from `OnUpdate` the result depends on the frame rate.
- `Scene::AddPhysicsBody(entity, *physics, description)` links an entity to a body. Position, rotation and user data come from the entity. Its `PhysicsComponent` owns the body, and dynamic and kinematic bodies then drive its transform, interpolated between steps.
- Move such an entity with `PhysicsSystem::Teleport` or `PhysicsBody::SetKinematicTarget`, not through its transform, which is overwritten. Child entities cannot have a body, and transform scale does not change the collider.
- `PrimitiveMesh::GetPhysicsShape(description)` gives the collider that matches a shape's mesh. A quad has none: use a thin box.
- `ModelShapes` (`Src/Scene/ModelShapes.h`) makes colliders of imported models without a GPU, so that client and server get the same triangles. `GetShared` by description or by the root entity of a model shares them while someone holds them (main thread only), `Build` makes one from a `ModelData` on any thread. `FindDescription` tells what a shared shape was made from.
  - The shape is in the space of the root entity **with its scale**, without its position and rotation, which `AddPhysicsBody` takes from the entity. Without an entity leave `rootScale` empty: it is the one of node 0 in the file, and 1 for animated models, whose root is an extra entity.
  - `Mesh` for level geometry (static and kinematic only), `Convex` for a compact prop which may be dynamic, `ConvexParts` for a dynamic or hollow model made of separate meshes. Flat parts of `ConvexParts` get a thickness of 2 cm (0.1 % of their size if that is more) behind their front, `Convex` refuses a flat model.
  - Limits: triangles of a `Mesh` are one-sided also for two-sided materials, skinned meshes are refused (use a capsule), animated models keep the rest pose, and moving a child entity later doesn't change the shape.
  - Triangles of mirrored nodes are turned, so they face outwards. Drawing handles them by itself, see Instancing.
- `Entity::FromUserData(body->GetUserData())` turns a query hit back into its entity.
- `PhysX_64.dll` delay-loads `PhysXCommon_64.dll`, so vcpkg does not copy that DLL by itself. A call in the `PhysXFoundation` constructor makes the application import it: do not remove it.
- `PxFoundation` is one per process and is shared by all worlds through `PhysXFoundation::GetShared`.
- Character controllers and vehicles belong to the game: `PlayerCharacter` and `Vehicle` of the playground sample show how to build them from queries and forces. See [ROADMAP.md](ROADMAP.md).

## Navigation (`Src/Navigation/`)

Recast builds a tiled navigation mesh from physics shapes, Detour finds paths on it and DetourCrowd moves agents with avoidance. None of the library is visible outside of the `.cpp` files of `Src/Navigation/`, whose `NavigationInternal.h` only they include. Nothing needs `Graphics`.

```cpp
// in the application. Both outlive the updates of the scene
m_mesh = std::make_unique<NavigationMesh>(NavigationSettings{}, &jobs);
m_navigation = std::make_unique<NavigationSystem>(*m_mesh);
m_mesh->AddBounds({ { -256.0f, -50.0f, -256.0f }, { 256.0f, 50.0f, 256.0f } }); // where tiles exist, only x and z count

m_navigation->Synchronize(scene); // at the start: take the bodies and build at once
m_mesh->BuildAll();
m_navigation->Register(scene); // a Normal system, so before OnUpdate and the animations

scene.GetRegistry().Add<NavigationAgentComponent>(zombie).goal = target;
```

- **Input** are shapes of static bodies (every `PhysicsShapeType`, height fields are read cell by cell for the area of a tile), chosen by `NavigationSettings::layerMask`, without triggers. Kinematic bodies only block. Dynamic bodies and bodies of entities with an agent don't count. Convex shapes are solid, triangle meshes are surfaces, so one can walk inside of a closed mesh.
- `NavigationAreaComponent` is a box which gives the ground in it another area (`forbidden`, `road`, `water`, own ids up to 15), or, without box, the surface of the body. Costs and exclusion are in `NavigationFilter`, costs are at least 1.
- **Changes**: `NavigationSystem` compares the static and kinematic bodies and the areas of the scene in every `Update` (about 0.1 ms for 1000 bodies, off with `synchronizes`). Moves of less than 2 cm are ignored. A change marks the tiles it touches, jobs build them and `Update` swaps them in, at most 16 in a frame. An outdated result is thrown away, the fourth in a row is taken so that a door which keeps moving and a brush which is held down show up. Without a `JobSystem` one tile is built in each `Update`.
- **Changing terrain**: height fields keep their shape when samples change, so `NavigationSystem` also looks at their revision and builds only the tiles at the changed rectangle. `TerrainEditing` hands changes to colliders in `ApplyChanges`, after `OnFixedUpdate`, so what `Fixed` code changes is noticed in the same frame and what `OnUpdate` changes in the next frame with a fixed step. Jobs never see a height field: the main thread copies the cells of a tile when it starts the job (for a 48 m tile about 1 µs with 1 m cells, 5 to 18 µs with holes). Without the system, call `NavigationMesh::MarkChanged` after `SetSamples`.
- **Bounds** say where tiles exist, counted for each tile, so neighbouring ones may share it. With `WorldStreaming` add bounds of a region in the loaded callback and remove them in the unload callback: bodies which come or go change the tiles at the border by themselves. A goal has to be on the mesh: an agent whose goal is in a region which is not loaded is `Unreachable` and stands, so give it goals within what is loaded.
- **Saved tiles** (`SaveTiles`, `LoadTiles`) are bytes with a checksum of the settings and one of the content, and the same for the same tiles. A game which ships them calls `LoadTiles` and then `NavigationSystem::Adopt`, which takes the bodies without building the tiles again. A body which comes later builds its tiles again.
- **Threads**: everything which changes the mesh belongs to the main thread. Queries may run in jobs: they hold a shared lock which a swap of a tile waits for, and no polygon reference leaves the mesh.
- **Crowd**: paths are searched by the crowd itself, `searchIterations` in each update over all agents, not by the small planner of the library. Agents with the same goal take the rest of each other's paths. A mesh change searches again only for agents whose corridor lost a polygon, and for those which could not reach their goal. States are `Idle`, `Planning`, `Moving`, `Arrived` (also by touching one which arrived at the same goal), `Unreachable` and `OffMesh`.
- With `movesTransform` off the game moves the entity, for example with a character controller, by `desiredVelocity`, and the system reads the transform. Agents have to be entities without parent.
- One mesh is for one agent size: other sizes need another mesh and another system with its own `agentType`. Crowds of different systems don't avoid each other.
- Debug lines of the mesh and paths are drawn by `NavigationDebugDraw` (`Src/Scene/`) with ImGui over the picture. `Sandbox.exe -navigation` is the sample.
- Limits: tiles have no layers of their own for off-mesh links (no jumps, ladders or doors to open), a tile can be at most `8191 * cellHeight` high, and `maxTiles` (4096, which is 9 km² of 48 m tiles) shares the 22 bits of a polygon reference with the polygons of a tile.

## Audio (`Src/Audio/`)

- `AudioSystem`, `AudioSource`, `AudioBus`, `AudioClip`, `AudioGeometry` and `AudioReverbVolume` are abstract, as in physics, and are all that engine and game code use. The implementation, in `Src/Audio/SteamAudio/`, uses Steam Audio for space and acoustics and miniaudio for the device, decoding and mixing. Only `AudioSystem.cpp`, which holds the factory, may include from that folder.
- Path of a sound: clip, effects of the source, spatial part (distance, air, occlusion, then HRTF or panning, plus sound paths around walls and geometric reflections), bus (effects, preset, ducking, volume/mute), parent buses, master, limiter, device. Spatial voices use a second output bus to send pre-reflection direct+path audio to a shared `SteamAudioReverbNode` connected to the master bus (requires `MA_NODE_FLAG_CONTINUOUS_PROCESSING | MA_NODE_FLAG_ALLOW_NULL_INPUT` on miniaudio's 0-input 2-output caching path).
- **Echo and reverb go on the source.** Its effects run before the spatial part, so their tail has the direction of the source, gets quieter with distance and is blocked by walls. Effects on a bus work on the finished mix and can't follow single sources: use them for what changes everything, such as being underwater (`AudioBus::SetPreset` with `Underwater` / `Deafened` provides built-in faded low-pass + reverb wash presets).
- **Bus ducking** (`AudioBus::SetDucking` / `RemoveDucking`): each bus publishes its post-volume RMS level via an atomic; ducked buses apply lock-free attack/hold/release attenuation rules (synchronized via `SteamAudioRenderClock`). Destroying a trigger bus removes all ducking references to it before detaching.
- **Sound paths** (`AudioPathfinder`): standalone world-snapped grid Dijkstra around the listener with corner tightening and 3-band bend loss (`AudioPathLoss`), routing blocked sounds around walls and through openings without baking. Up to 2 distinct directions are blended, smoothed over 0.15 s, and passed to `GetAudibility()` so reflections stay audible through open doorways. `AudioPathfinder::Find` accepts an optional `AudioPathDebug*` to capture tightened waypoints for `AudioSystem::GetDebugSources()`.
- **Voice limits and distant fallbacks**: `AudioSystemOptions` caps active voices (`SetMaxActiveVoices`, default 64), ranking by `priority` then effective loudness with 1.15x hysteresis; virtualized voices fade to silence, skip simulation and DSP, and keep advancing playback time so non-looping clips and one-shots still finish. Beyond `SetHrtfMaxDistance` (default 40 m), spatial rendering crossfades from HRTF to stereo panning. Beyond `SetDetailedSimulationDistance` (default 60 m), pathfinding and transmission are skipped and occlusion uses single-raycast mode.
- **Reverb override volumes** (`AudioReverbVolume`, `AudioReverbVolumeComponent`): oriented boxes evaluated at the listener position with smoothstep falloff over `fadeDistance`, ranked by `priority`, weight, then smallest box volume. The winning volume feeds the shared `SteamAudioReverbNode` and scales geometric reflections by `reflectionsScale`.
- **Debug panel**: `AudioDebugWindow::Draw` (`Src/Scene/AudioDebugWindow.{h,cpp}`) renders the `"Audio"` ImGui window when ImGui is visible, showing `AudioSystem::GetDebugStats()` (device, output mode, lock-free audio thread ms/peak/load, reflection sim ms, pathfinder ms, active/virtualized/reflecting voice counts, geometry/reverb counts) and `GetDebugSources()` (scrollable table plus path waypoints). `SceneInspector` shows audio source, geometry and reverb volume properties.
- Plays WAV, FLAC, MP3 and OGG Vorbis, either decoded into memory or streamed (`AudioLoadMode`). `LoadClip` takes the path of the source, such as `Assets/Audio/Melody.wav`, and throws if it isn't imported.
- A streamed clip reads the source inside of its imported file while it plays, through `SteamAudioVfs`, the files of the resource manager of miniaudio. Its channels, rate and duration are the stored ones: miniaudio gives a length of 0 for a Vorbis stream. Looping does not need the length. Seeking backwards in such a stream, also when it loops, opens its decoder again and decodes up to the position.
- `SoundDecoding` (`MiniaudioInclude.h`) adds the Vorbis decoder before the built-in ones, because miniaudio would try MP3 on OGG data first. Every decoder and the resource manager have to use it. `MiniaudioImplementation.cpp` compiles `stb_vorbis` too.
- `Scene::AddAudioSource`, `Scene::AddAudioGeometry` and `Scene::AddAudioReverbVolume` link entities to audio, one of each per entity. Use child entities for more. A source does not start by itself. Pose comes from the entity's world transform; scale is built into geometry when it is added, and later scale changes are ignored.
- `PrimitiveMesh::GetAudioMesh(description, material)` gives the acoustic mesh of a basic shape. Geometry only moves if `isMovable` was set.
- Destroying an entity destroys its source and cuts the sound. Use `AudioSystem::PlayOneShot` for sounds that must outlive their entity.
- `CreateSource`, `CreateBus`, `CreateGeometry` and `CreateReverbVolume` return a `unique_ptr`: whoever holds it owns the object. Objects that outlive the system are detached: their methods throw, destroying them is safe.
- **Threads.** All methods are called from the main thread. Mixing runs on the audio thread, which must not lock, allocate, read files or throw. Reflections run on one worker thread, and the acoustic scene changes only while it is idle, in `AudioSystem::Update`.
- **Distance.** The engine uses its own curve: `minDistance / distance`, faded to silence before `maxDistance` (`SteamAudioSource::UpdateSpatial`). Steam Audio's own attenuation is not requested.
- **Reflections** use ambisonics order 1 (`SteamAudioSimulation::reflectionsOrder`), so they have a direction. This needs the patched port in `VcpkgPorts/steam-audio`, registered in `vcpkg-configuration.json`: Steam Audio 4.8.1 does an aligned load on unaligned data (`array_math.cpp`), which crashes Release builds above order 0. The same port also patches the default CIPIC 124 HRTF to be left-right symmetric (`fix-symmetric-hrtf.patch`), smooths speaker panning ramps (`fix-panning-ramp.patch`), and fixes the random seed (`fixed-random-seed.patch`). When Steam Audio is updated, check which fixes are included, then remove the port or port the patches. After changing a patch, vcpkg only notices once `vcpkg.json` has a newer timestamp.
- **Reflections must not cover the direct sound**, which carries the direction. Their level is `AudioSystem::SetReflectionsVolume`, 0.25 by default, times `reflectionsVolume` of the source. At 1 they are physically right, but louder than the direct sound in a small room. `Tests/Src/AudioBalanceTests.cpp` guards the balance.
- **Reflections are as audible as their sound**: walls between source and listener lower them too, also those already ringing (`SteamAudioSource::GetAudibility`).
- Reflections arrive a moment after a sound starts. Until then the voice records its input, and catches up when they come, so short sounds get them too.
- When the listener jumps, use `Scene::TeleportListener`, or the jump counts as movement and bends the pitch. A change of the active camera does this by itself.
- **Position** (`AudioSource::GetPosition` / `SetPosition`): seconds of what is heard, without the look ahead of the window, wrapped for loops, also for paused and unheard voices. A set one is returned as it is until the voice has played on. Internally it is in frames at the rate of the system in steps of 1/65536 (pitch ratios are rounded to that), which go to seconds and back exactly. Decoded clips go on sample for sample, a stream which is resampled only closely, since a seek does not bring back the state of its resampler. Vorbis streams decode up to the position, on the job thread.
- **Pause** (`AudioSystem::SetPaused`): the graph is not read, so nothing advances, including tails and fades. The device ramps the last sample to zero and back in, `Render` gives silence. All calls work meanwhile.
- **Offline mode** (`AudioSystemOptions::SetOffline`): no device, samples are pulled with `Render`, and reflections run inside `Update`. Playback only advances in `Render`, so without it sources and one-shots never end.
- Without a sound device the system plays into silence instead of failing (`HasDevice`).

## Networking (`Src/Networking/`)

- `NetworkServer`, `NetworkClient` and `NetworkPeer` are abstract, as in physics and audio, and share `NetworkEndpoint`. The implementation is in `Src/Networking/Socket/`; only the three factory files may include from it, and only `Socket.cpp` may include Winsock. It has to come before `windows.h`, so before every engine header.
- Cryptography is libsodium behind `Socket/Crypto.{h,cpp}`, and only `Crypto.cpp` includes it. `SecureHandshake` is the key exchange: one-time keys of both sides and the long-term key of the server. A server or host has a key pair (`NetworkOptions::SetKeyPair`, otherwise one is made) and tells it with `GetPublicKey`. Clients and joining peers need it (`SetServerKey`), or have to allow unknown servers. Encryption can't be turned off.
- Both transports encrypt themselves (`UdpConnection::Protect` / `Receive`, `TcpTransport::Queue` / `Receive`), so acks, heartbeats and closes are covered, and tests see encrypted data. A `CryptoChannel` has a key for each direction and a 64-bit counter as nonce. **A counter must never be used twice**: resend stored bytes (as the accept) or seal again with a new counter. Change nothing in a connection before its datagram was opened.
- What comes before the keys can be forged (UDP challenge and deny): it may only be a hint. A UDP deny ends an attempt 1 s later if no accept came. Up to 4 connections may come from one address and port, so nobody can take the place of a client. A new one makes the older ones prove that they are still there, or they end.
- Peers get a secret for each pair from the host, so they trust it. A punched connection follows the address of its newest authentic datagram, one with a server keeps its address.
- An application creates what it needs and calls `Update(deltaTime)` once per frame. `Application` and `HeadlessApplication` know nothing about networking. Everything runs on the calling thread, except host name lookup.
- A packet is a struct with `static constexpr std::uint16_t packetId`, `Write(PacketWriter&) const` and `Read(PacketReader&)`. Ids from 0xFF00 belong to the engine: 0xFF00 to 0xFF02 to peer sessions, 0xFF03 and 0xFF04 to the admission, 0xFF10 to 0xFF13 to entity sync.
- Four message types: an indication (`Send`, `Broadcast`) has no answer, a request (`SendRequest`) ends in exactly one confirmation, rejection, timeout or lost connection. `NetworkResponder` may be kept and answered later.
- A packet which was not read validly and completely closes its connection with `ProtocolError`. `PacketReader` never throws, so check nothing in `Read`, but check values in handlers: **they come from someone else's machine**.
- Handlers run inside `Update`. They may send and disconnect, but not call `Update` or destroy the endpoint.
- `NetworkDelivery::Reliable` is ordered. `Unreliable` has to fit in one datagram (`GetMaxUnreliableSize`). TCP delivers both reliably.
- Over UDP, what is sent outside of handlers leaves with the next `Update` or `Flush`.
- **Admission**: after the transport has connected, the client or joining peer sends `NetworkOptions::SetCredentials` (at most 4096 bytes) and the server or host accepts or refuses (`DisconnectReason::Refused`), by itself without `SetAdmissionHandler`. The connected handlers of both sides run after that, ids 0xFF03 and 0xFF04.
- `NetworkAdmission` may be kept and answered later, within `GetTimeout` of connecting; destroyed without an answer it refuses. Who waits is not in `GetConnections` and never reaches the disconnected handler. The transport has room for 16 waiting ones beyond `GetMaxConnections`. Members of a peer session don't ask each other.
- `MachineId` is the same number on all machines of a session, 1 is the server or host. `ConnectionId` is local.
- UDP path: `UdpTransport` (socket, cookie handshake, hole punching, simulation), `UdpConnection` (acks, resending, congestion window; no socket, so tests use a fake clock), `MessageFramer`, `MessageLayer` (requests and handlers, shared by all endpoints).
- **Peer to peer** is a full mesh over UDP. The host introduces each pair, then both punch until they have a path. A pair without one gets the disconnected handler with `Unreachable`, and both stay in the session. There is no relay.
- The host itself must be reachable: a forwarded port, the same LAN, or a public machine with `SetIntroducerOnly(true)`.
- `NetworkOptions::SetSimulation` adds loss, duplication and delay to outgoing datagrams. Test game code with it.

### Entity sync (`Src/Scene/Replication/`)

- `EntityReplicator` shows the entities which one machine owns on the others. The server owns all of them; in peer to peer everyone owns what they passed to `Replicate`. Only the transform is kept up to date: send the rest as packets, with `NetworkEntityId` to name entities.
- Create it on every machine before connecting, register the same prefabs, and call its `Update` after that of the endpoint, in `OnUpdate`. Destroy it before the endpoint and the scene.
- A prefab function builds the replica from the application's data. Returning a null entity refuses the data and closes the connection.
- Replicas are drawn 0.1 s in the past. One with a body needs a kinematic one, which is then moved through physics.
- A replicated entity may have a parent, which has to be replicated by the same machine, at most 16 deep. `Replicate` throws otherwise, and one which later gets a parent which isn't stops being replicated, as do its children. `StopReplicating` takes the replicated children along, the entities stay. In peer to peer nothing can be attached to another peer's entity.
- A child's transform is sent and interpolated local to its parent, so it does not lag behind it. The replicator attaches the replicas itself, prefabs still return entities without a parent. `NetworkSpawn::parent` names the parent, whose replica is built first.
- A new parent is noticed in `Update` and sent reliably (`Parent`). The replica takes it at once and starts interpolating again at the sent pose, so a child can move 0.1 s ahead of the rest there. States carry a version of the parent besides their sequence: late ones of the old space and early ones of the new one are not used.
- Children can't have physics bodies. While a replica has a parent, its body is taken out of its entity (no `PhysicsComponent` then) and moved along, so queries still hit it. It comes back when detached. The owner has to remove its own body before `SetParent` and add it again afterwards.
- A connection gets all owned entities unless it has a viewer (`SetViewer`, or `SetViewPosition` for spectators) and `EntityReplicatorOptions::SetVisibleDistance` is set. An entity comes in at that distance and leaves a margin behind it (a tenth by default). `SetRelevance(..., Always)` ignores the distance, `SetFilter` adds rules of the game, `IsShownTo` says who knows an entity. Set the viewer in the connected handler, otherwise the new connection is first sent everything.
- Coming in and leaving are the usual spawn and despawn, so the replica is destroyed and built again by its prefab, and `GetMaxRemoteEntities` counts only what is shown. Packets of the application about an entity it does not know find nothing.
- Each connection is decided again once per `SetRelevanceInterval` (0.25 s), spread over the frames: all entities are checked against it, without a grid. `EntityRelevance` holds the distance and the schedule, without network or scene. New entities and new viewers are decided in the next `Update`. Spawns of one decision go out nearest first, parents before their children.
- A child is only shown with its parent, and the distance is that of the root. The viewer or an entity with `Always` anywhere in a tree counts for the whole tree. The filter is asked for parents and may hide single children, but not the parents of the viewer.
- A spawn whose transform differs from the last one which was sent makes a resting state follow, otherwise an entity which moves back before the next tick would stay wrong for that connection.
- Connections which know all entities of a tick share its state batches, the others get their own.

## Headless mode and tests

- `HeadlessApplication` runs physics, systems, transforms and audio with no window and no GPU, for dedicated servers and tests. It has the hooks of `Application`. Constructed with `std::nullopt` it makes no audio system. `Step(deltaTime)` runs one frame, `Run(frameTime)` runs in real time until `RequestExit`.
- The frame order is written twice, in `Application::Update` and `HeadlessApplication::Step`. Change both together.
- A headless scene has no meshes, since building them needs `Graphics`, and `Scene::UpdateHeadless` throws if it finds one. `Scene::AddModelFromFile` and `AddModelsFromFile` without `Graphics` create the same entities in the same order, with the same ids and names and all components but `MeshComponent`, also the animator, skins and attachments of animated ones. `EntityFactory` makes cameras, point lights and basic shapes (`CreatePrimitive`) without `Graphics` too, and `Material::DescribeColored` and `DescribeTextured` give the data of their materials for `Scene::AddMaterialData`. What is saved of them gets its meshes when loaded with `Graphics`. No camera is created by itself: create one and call `SetActiveCamera`.
- Audio is offline by default. A server that plays sounds must call `Render` or avoid one-shots, and can turn off reflections with `SetMaxReflectingSources(0)`.
- The executable still links the graphics libraries, because `Scene` refers to them.
- `Tests.exe` uses doctest. Each topic has a suite, for example `Tests.exe -ts=Audio`, and suites can run at the same time. New code that needs no GPU should come with a test. How to run them: [BUILDING.md](BUILDING.md).

## 8. `ResourceList` cache rules

- `GetResource` returns the existing object if the **identifier** matches, and ignores the other arguments. Every option that affects the result must be in `GetIdentifier`.
- Vertex and index entries are keyed by a caller-supplied name. Models use `<path>#<scale>#<mesh index>`, and `<path>#<scale>#<node>#<mesh index>` for skinned meshes, so copies and repeated loads share geometry.
- Unused entries are dropped at the end of each frame. Keep a `shared_ptr` to anything you need.

### Prepared resources

Everything a texture or shader needs which takes long and no command list can run in a job. The constructor on the main thread then only records the copies, makes the descriptor and the entry in `ResourceList`.

- `Texture::Prepare(graphics, jobs, path, type, flags)` and `Shader::Prepare(graphics, jobs, name, type, macros)` start a job, at background priority by default, and return a `PreparedHandle`. Call them from the main thread. `Material::Prepare` does both for everything a material needs, as listed by `Material::GetResources`, which the constructor of `Material` uses too. The shaders which `Mesh` adds for depth and velocity are not part of it, `Mesh::GetImplicitShaders` lists them.
- A texture job reads and checks the imported file, creates the GPU resource and fills one upload buffer for each mip. A shader job takes the shader from the cache or compiles it.
- `ModelMesh::Prepare` puts the vertices and indices of a mesh together the same way, `ModelMesh::CreateBuffers` or `Build` takes them. `AudioSystem::PrepareClip` reads and decodes a clip, which `LoadClip` takes.
- `Graphics::GetPreparedResources` finds them by the identifier of `ResourceList` and holds them weakly. **Keep the handle until the resource was created**: dropping the last one cancels the job or frees the result. Preparing something which `ResourceList` has returns an empty handle.
- The constructor takes a finished result. One which is being prepared is waited for, one which has not started runs on the calling thread. A failed job is not used: the constructor does the work itself and throws then. `HasFailed` of the handle tells it earlier.
- A result which was never taken is released at once, since the GPU never used it. Taken upload buffers go to `FrameResourceDeleter` once their copy is recorded.
- `Graphics` outlives the jobs, since `Application` declares it before `jobs`. In Debug, `InfoQueue` reports no messages on workers, so the next check of the main thread throws them.
- Creating resources on the device is allowed on every thread, recording commands isn't.

### Shader cache

- `ShaderCompiler::Compile` keeps bytecode, reflection and in Debug the PDB in `ContentPaths::GetShaderCacheFolder()`, "ShaderCache/" beside the executable by default. Every thread may call it, and needs no `Graphics`.
- The key has the name, type, entry point, macros, arguments, shader model, path, version of DXC, configuration and `ShaderCache::version`. An entry also has the hash of every file it was compiled from, which the include handler notes, and is used only while all of them match. So `Shader::Reload` sees changed files and includes.
- An entry is written to a temporary file and renamed. A damaged entry or a folder which can't be written only means compiling.
- Old entries are never deleted: remove the folder to start again.
- Main files and `#include` are searched in the engine's folder and those added with `ContentPaths::AddShaderFolder`, in their order. An entry is not used once another of these folders has its own file of one of the names.

## 9. Known limits and traps

Verified in the source. Do not build on the assumption that these work, and do not fix them as a side effect of another task.

| Area | Current behaviour | Where |
| --- | --- | --- |
| Passes of an application | At most 48 (`ApplicationPasses::maxPasses`). No `GeometryPass`, no velocity (what they draw moving smears with an upscaler), not drawn into render textures. The depth at the stages after `ViewModelPass` holds view models only while upscaled. A pass with views of its own (`ShaderResourceView`) has to free their descriptors with `DescriptorHeap::MakeOwner`. Nothing compares the layout of an effect's constants with the cbuffer in its shader. `Effect.hlsli` fixes the inputs at t0 to t4, so a pass which binds others can't include it. A picture of the last frame has to be kept by the pass itself. | `RenderStages`, `FullscreenEffectPass` |
| Changing PSO or root signature state at runtime | Revision tracking exists, but nothing calls `RenderGraphicsGeometryJob::Update`, so jobs never rebuild. | `GeometryPass::Update` |
| `RootSignatureConstants::SetUpdated(bool)` | Hides the base `SetUpdated()`. It re-uploads the constants but does not bump the revision. | `RootSignatureConstants.h` |
| Constant buffer space | Only static `CachedConstantBuffer`s, such as those of materials, give theirs back. Use root constants for per-entity data, as the camera frustum lines do. | `ConstantBufferHeap` |
| Hand-made `.dds` files | A compressed one without mips fails to import unless the entry says `mips=no`. Only single 2D textures. Of a tall image which brings no mips, those below a width of 1 are not made, as for other images. | `TextureProcessor` |
| Child processes and sockets | Sockets are inheritable handles. A child started with handle inheritance keeps the port of its parent taken: pass only the wanted handles with `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`, as `NetworkSampleProcesses` does. | `Src/Networking/Socket/Socket.cpp` |
| Keys of the samples while typing | Samples which use `GetKeyDown` react to keys which are typed in an ImGui field. Use `InputActionMap`, or check `IsKeyboardCaptured`. | `Sandbox/Src/` |
| Audio in Debug | 16 reflecting sources take about 6 times real time to mix, so the sound drops out. Release needs a quarter of real time. | |
| Importing a sound which plays | A streamed clip which is playing holds its imported file open, so importing a changed source fails until it is destroyed. | `SteamAudioVfs.cpp` |
| Network security | A client which allows unknown servers is encrypted, but someone in between can pretend to be the server: don't send passwords then. The host of a peer session can read what its members send each other. Keep the secret of a server's key pair out of the repository and the client. | `Src/Networking/` |
| UDP server with several addresses | Windows picks the address of a reply. If it is not the one the client connected to, the client ignores it. | `UdpSocket` |
| Meeting server and player on one machine | A player who joins through `localhost` can't be reached by players from the internet. Join through the LAN or public address. | `SocketPeer::HandleJoin` |
| Host leaves a peer session | Connections stay, but nobody can join anymore. | `SocketPeer` |
| Loading in the background | The sky picture and textures of particle effects are not prepared. Buffers which grow are made again in the frame which needs them, and one big texture or mesh is still one function on the main thread. | `AssetPreparation` |
| World streaming | A group of a region is created as a whole: one huge hierarchy, or many entities which refer to each other, makes a long frame. The first step of a region also makes its materials. Contacts and queries of physics see the bodies of finished groups while the region is not complete. What `SceneLoadContext::isAdditive` does not cover stays a matter of the file: a file with more directional lights than the scene still supports fails or throws in `Scene::Update`. Physics bodies near a region which is not loaded yet have no ground: keep the load radius large enough for the speed. A moving body which left its region goes with it unless the game releases it. | `WorldStreaming` |
| Terrain | Not in render textures. Neighboring tiles of other sizes or sample counts show cracks, and brushes don't keep their edges equal. A new tile costs about 1 ms of the main thread, much more if its layer textures were not prepared. | `TerrainPass` |
| Height fields | They have no thickness: a body which gets mostly below the surface, or a fast one without sweeping, falls through. | `PhysXGeometry` |
| Ragdolls | Bodies are not swept: a fast one can pass a thin or one-sided collider such as terrain. Limbs which are not near each other in the skeleton or at the start can still wedge into each other. Getting up is a blend, not a get-up animation, and takes the model's origin for its feet. | `Ragdolls.cpp` |
| Prefabs | A scene which has a material of the prefab already keeps it, also if it shows another render texture than the one the cameras of the instance draw into. Making a prefab from an entity loses no shared objects inside of it, but its render textures are new ones. Basic shapes build their vertex data on the CPU for each instance, though the buffers are shared. | `Prefab` |
| Scene files | Joints made with `PhysicsWorld`, effects of audio sources, timers and coroutines which run no registered action of `SceneActions`, and systems are not saved. Loaded cameras keep their aspect ratio until the window is resized. Textures of particle effects and of the sky are saved as paths only, without ids. A loaded sleeping body only stays awake for lack of support if its first step makes it fast. One which would only slowly tip over (a crate more than half over an edge) is not told from a resting stack: removing the support in an editor wakes it before it is saved, but a support which is moved under a body which was asleep already leaves it saved as sleeping, and it stays until something touches or wakes it. | `SceneFile` |
| Surface shaders | A mesh keeps the surface shader it was initialized with. The meshes need texture coordinates, and vertex colours with `usesVertexColor`. `MoveVertex` without `movesVertices` is only seen by the lit draw. Physics, ray casts and decals don't know of moved vertices, and transparent ones have no velocity of their own. Transparent materials blend with the opacity instead of leaving holes, and the velocity of view models is also written where they are clipped. `SurfaceInput` has no direction of view. To give an imported model such a shader, each of its materials has to be copied. Vertices which `MoveVertex` takes further than `boundsPadding`, also through `data` of an instance, are culled too early. | `Material.cpp`, `Mesh::CreateSurfaceTechnique`, `Surface.hlsli` |
| View models | They can't be hidden: `ViewModelComponent` stays once the meshes are initialized, and there is no switch. Destroy the entity and make it again, as `Sandbox.exe -renderer` does. | `ViewModelComponent.h` |
| Scene indices after a removal | `RemoveDestroyedEntities` gives indices back at the start of `Scene::Update`, but `m_transforms` and `m_bounds` only get shorter in `MeshSystem::CollectChanges`, near its end. What runs in between still sees the old size, so a check against it lets indices through which are gone afterwards. Data by scene index has to drop them after the arrays got shorter, as `TransformHistory::EndFrame` does, and a test has to make its calls in this order. | `Scene.cpp`, `TransformHistory.cpp` |

## 10. Recipes

### Add a fullscreen pass

1. Create `MyPass.{h,cpp}` in `RenderPass/Fullscreen/`, deriving from `FullscreenPass`.
2. Constructor: create constant buffers and push them to `m_bindables`.
3. `Initialize`: add `m_bindables` to `m_step`, set the attribute and index buffer entries, then add shaders (`VS_Fullscreen` and yours), topology, viewport, blend, rasterizer and, if a depth target is set, depth-stencil state.
4. `InitializeFullscreenResources`: anything that needs descriptor indices, such as `texture->GetOffsetInDescriptor()`.
5. `Update`: per-frame data. `PreDraw` / `PostDraw`: resource state transitions.
6. Do **not** override `InitializePassResources`.
7. Add the pass at the right place in `RenderGraph::Initialize`, and register the files (section 11).

### Add a pass of the application

For a pixel shader over the picture use `FullscreenEffectPass`, without a change in `Src/`:

```cpp
FullscreenEffectDescription description;
description.shader = L"PS_Outline"; // includes "Effect.hlsli"
description.readsDepth = true;
description.blending = EffectBlending::Alpha;

DynamicConstantBuffer::Layout layout;
layout.Add<DynamicConstantBuffer::ElementType::Float3>("color"); // cbuffer at b0
description.constants = std::move(layout);

auto outline = std::make_shared<FullscreenEffectPass>(graphics, std::move(description));
*outline->GetConstants().Get<DynamicConstantBuffer::ElementType::Float3>("color") = { 0.0f, 0.0f, 0.0f };
graphics.GetRenderer().AddPass(RenderStage::AfterOpaque, outline);
```

- Changes of the constants up to `Scene::Update` are used by that frame. `SetEnabled` turns the effect off and on, `RemovePass` takes it out.
- `Effect.hlsli` declares the inputs (scene color, depth, normals, albedo, material), two samplers and the camera at `b1`, with `GetViewPosition` and `GetWorldPosition` for effects which use the depth.
- Scene color is a copy of what the target holds before the effect, made only when `readsSceneColor` is set. At `AfterGBuffer` that is the albedo. The alpha of the target is always kept.

For other work derive from `RenderPass`: add targets from `GetStageResources()` in `Initialize` and implement `ExecutePass`. Set the states of what it reads itself, and write its constant buffers in `Update`: once draws of the frame have read the buffer heap, writing into it is an error.

### Add a geometry pass

1. Add a value to `RenderJob::JobType` before `Count`, and map it in `RenderJob::GetJobGroup`.
2. Derive from `GeometryPass`, return the type from `GetWantedJob`, add pass state in the constructor.
3. Add it to `RenderGraph::Initialize`.
4. Give meshes a `RenderTechnique` of that type.

If you override `Initialize` or `Update`, call the `GeometryPass` version: it sets up the container and the camera index. (`ShadowPass::Update` skips it on purpose.)

### Draw lines for debugging

```cpp
DebugDraw& debug = scene.GetDebugDraw();

debug.Arrow(position, target); // this frame, hidden behind the scene
debug.Sphere(hit, 0.2f, { .color = { 1.0f, 0.0f, 0.0f }, .duration = 2.0f, .depth = DebugDepth::AlwaysVisible });
```

- Main thread only. Without a duration a line lasts one frame, calls in the fixed stage (also contact handlers) last until the next fixed step. Durations are real time.
- `DebugDraw.h` lists the shapes. At most `DebugDraw::maxLines` lines are kept, further ones are dropped and counted.
- `DebugDrawPass` runs after `PostProcessPass`, so colors are those of the screen. Lines are a pixel wide and not drawn into render textures. Without upscaling, tested lines are drawn over view models, like the debug meshes.
- Without Graphics the lines are only data, which `Scene::UpdateHeadless` throws out again.

### Add a basic shape with physics

```cpp
scene.AddMaterial("red", Material::CreateColored(graphics, { 0.8f, 0.1f, 0.1f }, 0.7f, 0.0f)); // or CreateTextured

const Entity cube = EntityFactory::CreateCube(graphics, scene, "red", { 1.0f, 1.0f, 1.0f }, { 0.0f, 3.0f, 0.0f });

PhysicsBodyDescription description;
description.shape = PrimitiveMesh::GetPhysicsShape(scene.GetRegistry().Get<PrimitiveComponent>(cube).description);
description.motionType = PhysicsMotionType::Dynamic;
scene.AddPhysicsBody(cube, *physics, description);
```

Shapes use the same PBR `Material` and passes as models. Materials are referred to by name and must be registered with `Scene::AddMaterial` before the next `Scene::Update`.

### Make a mesh in code

```cpp
MeshGeometryDescription description; // vertices, indices (clockwise from the front) and optionally colors
// normals and tangents which are left zero are computed. Throws for a description which can't be used
const std::shared_ptr<const MeshGeometry> geometry = MeshGeometry::Create(std::move(description));

// entities with the same object share the buffers and are instanced, and a scene file holds it once
const Entity rock = EntityFactory::CreateMesh(graphics, scene, "stone", geometry, { 0.0f, 1.0f, 0.0f });

// a changed mesh is a new geometry, drawn from the next update on. The entity keeps its place and motion
EntityFactory::SetMesh(graphics, scene, rock, MeshGeometry::Create(std::move(changed)));
```

- The geometry never changes. `SetMesh` only works for an entity of `CreateMesh` without `LodComponent`, and it leaves physics and audio geometry as they are: make them again from `GetPhysicsShape(isConvex)` and `GetAudioMesh(material)`. A convex shape is needed for moving bodies.
- Vertex colors are only seen by surface shaders with `usesVertexColor`. Such a shader on a mesh without colors throws with its name.
- Every replacement uploads the whole mesh and passes over all draw jobs. It is made for a few meshes in a frame, such as a chunk which was dug into, not for vertices which move all the time.

### Add a component and a system

```cpp
struct SpinComponent { float speed = 1.0f; float angle = 0.0f; };

scene.GetRegistry().Add<SpinComponent>(cube).speed = 2.0f;

scene.AddSystem(UpdateStage::Normal, "Spin", [](Scene& scene, float deltaTime)
	{
		scene.GetRegistry().ForEach<SpinComponent, TransformComponent>([&](Entity, SpinComponent& spin, TransformComponent& transform)
			{
				spin.angle += spin.speed * deltaTime;
				transform.SetEulerRotation({ 0.0f, spin.angle, 0.0f });
			});
	});
```

Engine components go in `Src/Scene/Components/`, one per file. `EcsSampleApplication` has more examples.

### Listen to what a level offers

```cpp
// in InitializeScene. In the file: a trigger with Endpoints { TriggerEnter, "cellar/door" } and the value item = "key",
// in a document: <button endpoint="menu/start">
m_subscriptions.push_back(events.Listen("cellar/*", [this](const EndpointEvent& event)
	{
		if (event.kind == EndpointKind::TriggerEnter && event.other == m_player)
			Give(event.GetString("item"));
	}));
m_subscriptions.push_back(events.Listen("menu/start", [this](const EndpointEvent&) { Start(); }));

for (const std::string& name : events.GetUnmatched()) // after the files are loaded
	Log::Write(LogLevel::Warning, "game", "nothing declares " + name);
```

A game emits its own with `events.Emit`, such as for tests without the level. `Sandbox.exe -endpoints` is the example.

### Play the sounds of a menu

The engine plays none. Name the events in the documents, such as `<body endpoint="menu/panel" endpoint-event="show">` and `<button endpoint="menu/start" endpoint-event="click hover focus">`, add the document to the scene (`UiDocument`), and listen once:

```cpp
m_subscriptions.push_back(events.Listen("menu/*", [this](const EndpointEvent& event)
	{
		std::shared_ptr<AudioClip> clip;

		if (event.kind == EndpointKind::UiHoverStart || event.kind == EndpointKind::UiFocus)
			clip = m_hoverSound;
		else if (event.kind == EndpointKind::UiClick)
			clip = m_clickSound;
		else if (event.kind == EndpointKind::UiShow)
			clip = m_openSound;
		else
			return;

		AudioSourceDescription description;
		description.isSpatial = false;
		audio->PlayOneShot(std::move(clip), description);
	}));
```

Listeners of one button have to look at `event.kind`: it also gets the hovers.

### Make a component of the game saveable

Describe its saved fields (see "Serialization") and register it once at startup, before the first scene is saved or loaded:

```cpp
struct DoorComponent { float openAngle = 0.0f; Entity handle; };

void Describe(TypeBuilder<DoorComponent>& type)
{
	type.SetName("Door"); // written into files, and unique among the components
	type.Field("openAngle", &DoorComponent::openAngle).SetLimits(0.0, 3.14);
	type.Field("handle", &DoorComponent::handle);
}

ComponentTypes::Register<DoorComponent>(); // throws if the name is taken
```

- References to entities are translated. Structs of the engine can be fields, their descriptions are in `Src/Scene/ComponentDescriptions.h`.
- `Register` takes a function which checks what limits of single fields can't, and throws for it.
- A component which needs more registers a `ComponentType` with functions of its own. `write` writes exactly one object, `read` reads it and adds the component, and can leave work for after all other components in `afterComponents`. Without `description`, `save`, `apply` and the like an editor can't show it.
- For an editor, which doesn't have the code of the game: after registering, the game calls `ComponentTypes::SaveSchema("Game.types")`, such as behind a command line switch of its own. It returns the names of the types which have no description. The editor loads the file with `TypeSchema::LoadFromFile` and `ComponentTypes::RegisterSchema`, then `ComponentAccess::ApplySchema` for a scene which is open. Their components are kept in one `DataComponents` per entity and saved like those of the game. The `check` of a type is not run in the editor.
- `SceneLoadContext::keepsUnknownComponents` keeps components without a type in `DataComponents` too and saves them again. A game can read them with `DataComponents::Find` and `DynamicObject::Get`. Register types before loading, else `ApplySchema` has to convert them.
- `ComponentAccess` lists, reads, changes, adds and removes components of both kinds, and gives them as bytes for undo. Every changing call takes a `SceneLoadContext`: bodies need `physics`, meshes `graphics` (only in a scene which has meshes), audio sources `audio` and `findBus`. Refused values come back as issues and change nothing. Read only: foliage, terrain, animator, skin, attachments, audio geometry, model, mesh sources, prefab origin, render targets.
- **The edited object is not the saved one** where a file holds an index into a table (bodies, decals, audio sources): it holds the shape, textures or clip itself. Hidden `reference` fields name the object which was there (`EditReferences.h`), so that undo keeps shapes and decal materials shared and brings back what can't be typed in, such as a triangle mesh. The numbers are only good while the program runs.
- **Bodies** (`PhysicsBodyEditing`): a new one is static and fits the meshes, as large as they are drawn. What PhysX can't change on a living body makes the body again. Only an entity without a parent can have one. Changing `Transform` moves the body too. Code which sets a `TransformComponent` directly doesn't: use `PhysicsBodyEditing::Move`.
- **Meshes** (`LiveMeshes`): changes of `Primitive`, `LightSphere`, `ViewModel`, `LevelsOfDetail` and `MaterialList` make them again through `MeshReplacement`. Removing `Primitive` takes its `MaterialList` along, so undo loads `Primitive` first, then `MaterialList`. Levels of detail come off first, and only if each shows all meshes.
- `SceneObjects` lists what a level designer can make and makes it at a position. An audio source without a clip is saved, so that the clip can be chosen later: `AudioSourceComponent::source` can be null.
- **Materials** (`MaterialAccess`, `Scene::ReplaceMaterial`): names are the handles. Colours, numbers and surface parameters only write constants (`Material::IsChangeOfValues`). Everything else makes a new `Material` and the meshes which use it again, and the old one stays if it can't be made: a texture is missing, or a mesh has no texture coordinates or tangents for a map. Meshes made by hand (without `MeshSourceComponent`) only take changes of values. Call between updates. Materials of models are read only: `MakeSceneMaterial` copies one and moves the users. A surface shader which isn't registered shows the standard surface, its name, values and textures stay in the data. `ComponentAccess::Set` of `MaterialList` checks the same.

### Add a new kind of drawn entity

1. Write a mesh builder like `PrimitiveMesh` that returns a `Mesh` with techniques and steps.
2. Use `RenderJob::JobType::GBuffer` for lit geometry, `Emissive` for unlit. Put pass-level state (blend, depth, viewport) on the pass.
3. Add a function to `EntityFactory` that adds the `MeshComponent`, and a `MaterialComponent` with one name for each mesh if it is lit.
- Give it a `MeshSourceType` and fill `MeshSourceComponent` with one source for each mesh, build it from that source in `SceneModelLoad`, and save what the source needs in `SceneModelTypes.cpp`. Without this its meshes can't be saved, and scene files leave them out with an issue.

### Add a material texture

Change all of these together: `TextureType` in `TextureSettings.h`, both macro lists in `MaterialBindings.cpp`, `MaterialProperties.h`, the shader macros in `Material.cpp`, the lookup in `Importer/ModelReader.cpp`, the textures and their usage in `Importer/ModelImport.cpp` (then raise the version of the model importer), and `textureIds` in `PS_GBuffer.hlsl`. **The order in `MaterialBindings.cpp` must equal the order in the HLSL cbuffer.** `PS_Depth.hlsl` assumes the diffuse index is first.

### Add a material shader of the application

1. Put `Surface_<Name>.hlsli` into a folder of the application and add it with `ContentPaths::AddShaderFolder` before the first material. The file writes `ShadeSurface`, and `MoveVertex` after `#define SURFACE_HAS_VERTEX`, see the top of `Surface.hlsli`. The whole file is also compiled into vertex shaders, so nothing of pixel shaders only (`clip`, `ddx`).
2. Register it once at startup with `SurfaceShaders::Register`: parameters, textures with their defaults, and what the shader does (`movesVertices`, `clips`, `emissive`, `twoSided`, `boundsPadding`). Each of these has to be true for what the file does, and `usesTime` false where it doesn't read the time, so that clipping ones aren't drawn into the shadow maps in every frame.
3. Set `MaterialProperties::surface.shader` to the name, for example on the properties of `Material::DescribeColored`, and change values with `Material::SetParameter` and `SetSurfaceTexture`.

Scene files save the name, parameters and texture paths. Without the registration a loaded material takes the standard surface and an issue says so. `Sandbox/Shaders/` has examples, and `Sandbox.exe -renderer` (`RendererSample*.cpp`) uses them together with passes of the application.

### Add a cached bindable

Implement `GetBindableType`, a static `GetResource` that goes through `ResourceList`, and a complete `GetIdentifier`. Add the enum value in `BindableTypes.h` and the header in `BindablesInclude.h` if widely used.

### Add a definition to a game

Describe the struct, register it at startup, and keep the values in `.data` files which are listed in the asset list.

```cpp
struct WeaponDefinition
{
	float damage = 10.0f;
	int magazine = 30;
	AssetReference<AssetType::Audio> shot;
};

void Describe(TypeBuilder<WeaponDefinition>& type)
{
	type.SetName("Weapon");
	type.Field("damage", &WeaponDefinition::damage).SetMinimum(0.0);
	type.Field("magazine", &WeaponDefinition::magazine).SetLimits(1.0, 500.0);
	type.Field("shot", &WeaponDefinition::shot);
}

DataTypes::Register<WeaponDefinition>(); // at startup, for tools which work by name

// by a tool: writes the source file
WeaponDefinition rifle;
rifle.shot = AssetReference<AssetType::Audio>::FromPath("Assets/Audio/Clap.wav");
DataFile::Save("Assets/Weapons/rifle.data", rifle);

// in the game, after "AssetImporter add Assets/Weapons/rifle.data" and an import
std::shared_ptr<const WeaponDefinition> weapon = DataFile::Load<WeaponDefinition>("Assets/Weapons/rifle.data");
```

## 11. Build and files

- Visual Studio 2022, `Debug|x64` or `Release|x64`; vcpkg manifest mode; Windows Developer Mode on.
- Full command, checks and common problems: [BUILDING.md](BUILDING.md). MSBuild is not on `PATH`. Build the **solution**, not a single `.vcxproj`: include paths depend on `$(SolutionDir)`.
- Output in `Build/<Configuration>/`: `TeleiosEngine.lib` and `Sandbox.exe`. System libraries are linked by the application (`Sandbox.vcxproj`), not by the engine.
- The Agility SDK works only if the final executable exports `D3D12SDKVersion` and `D3D12SDKPath`, defined in `Graphics.cpp`.
- `Tests.exe` covers audio, ECS, physics, input, networking, entity sync, headless mode, assets, the importer and animation without drawing, not rendering. Verify rendering by building and running with the D3D12 debug layer (on in Debug); validation messages become exceptions through `THROW_ERROR` / `THROW_INFO_ERROR`.
- New engine files must be added to both `Teleios Engine.vcxproj` and `Teleios Engine.vcxproj.filters`; application files to `Sandbox/Sandbox.vcxproj` and its `.filters`, tests to `Tests/Tests.vcxproj` and its `.filters`. A test file which is not registered is left out without a message: look that the count of tests grew. Shaders, also `.hlsli`, are `CopyFileToFolders` items: copy an existing entry.
- Central headers make builds slow: a change in `Scene.h`, `Graphics.h`, `RenderGraph.h` or `Material.h` compiles over 120 files again, one in `BindableTypes.h` 231. Keep includes out of them (forward declarations, includes in the `.cpp`), and put new types into headers of their own. There is no precompiled header. Numbers: `.ai/research/build-times.md`.
- Shaders compile **at runtime** with DXC, so a successful build does not prove HLSL is valid. In Debug, shader warnings are errors.
- Debug reads shaders from the source tree (`../../`) and imported files from `Build/Content/` (`../Content/`), Release both from beside the executable. The working directory must be `Build/<Configuration>/`.
- The include folder is `Src/Includes` on disk but `Src/includes` in git. Do not "fix" this in an unrelated change.
