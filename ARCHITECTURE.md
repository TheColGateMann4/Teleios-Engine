# Teleios Engine: Architecture

How the engine works today, written so a contributor (human or AI) can make a correct change without reading the whole repo. Style rules are in [CODE_STYLE.md](CODE_STYLE.md).

Described at commit `7e2b4b1` ("Added skybox (#12)"). If the code and this file disagree, the code wins: fix this file in the same change.

## 1. Where to look

| I want to change... | Start in |
| --- | --- |
| Test scene, entry point | `Sandbox/Src/` |
| Main loop, generic hotkeys, application hooks | `Src/Application.cpp` |
| Physics | `Src/Physics/` (interface), `Src/Physics/PhysX/` (implementation), `Src/Scene/Systems/PhysicsSystem.cpp` (link to entities) |
| Entities, components, update stages | `Src/Ecs/`, `Src/Scene/Components/`, `Src/Scene/Systems/` |
| Creating cameras, lights and basic shapes | `Src/Scene/EntityFactory.cpp`, `Src/Scene/PrimitiveMesh.cpp` |
| Hierarchy and inspector window | `Src/Scene/SceneInspector.cpp` |
| Pass order, render targets, pass inputs | `Src/Graphics/RenderGraph/RenderGraph.cpp` (`Initialize`) |
| A fullscreen effect | `Src/Graphics/RenderGraph/RenderPass/Fullscreen/` (`SkyboxPass` is the best template) |
| A pass that draws scene meshes | `Src/Graphics/RenderGraph/RenderPass/Geometry/` |
| How one draw is recorded, PSO / root signature building | `Src/Graphics/RenderGraph/RenderJob/` |
| Order of the scene update, runtime creation and destruction | `Src/Scene/Scene.cpp` |
| Model loading and material properties | `Src/Scene/ModelImporter.cpp`, `Src/Scene/ModelMesh.cpp`, `Src/Scene/Material.cpp` |
| Texture indices passed to shaders | `Src/Graphics/Bindables/MaterialBindings.cpp` |
| Texture loading, mips, compression, DDS cache | `Src/Graphics/Bindables/Texture.cpp` |
| Shader compilation | `Src/Graphics/Bindables/Shader.cpp` |
| GPU memory, descriptors, frame sync | `Src/Graphics/Core/`, `Src/Graphics/Resources/` |
| Lighting math | `Src/Shaders/PS_Lightning.hlsl` |
| Performance window, CPU and GPU timings | `Src/Graphics/Profiler/` |

"Lightning" in names means lighting, and "Technology" in `PrimitiveTechnology` means topology. Both are established names: do not rename them in passing.

## 2. Library and ownership

The solution has two projects. `Teleios Engine` is a **static library** (`TeleiosEngine.lib`). `Sandbox` is an application that links it and holds the entry point and the test scene. Game and demo code belongs in an application, never in `Src/`.

An application derives from `Application` and overrides:

- `InitializeScene()`: create entities and add systems. Called once, between `Scene::BeginInitialization` and `Scene::FinishInitialization`.
- `OnFixedUpdate(float fixedDeltaTime)`: called before every physics step, so zero or many times per frame. Apply forces and move kinematic bodies here.
- `OnUpdate(float deltaTime)`: per-frame logic. Called after physics and the `Normal` systems.
- `OnLateUpdate(float deltaTime)`: called after the `Late` systems, right before `Scene::Update`. For work that follows other objects.

Sandbox starts `PhysicsSampleApplication` by default. `Sandbox.exe -models` starts `SandboxApplication`, the model scene. `Sandbox.exe -ecs` starts `EcsSampleApplication`, which shows the entity component system.

`Application` in the tree below means that derived object.

```text
Application
├─ Time, Window (owns Input)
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
│  └─ swap chain buffers, back buffer, depth stencil, one Fence per frame
├─ PhysicsWorld                  # abstract, created by PhysicsWorld::Create. Independent of Graphics and Scene. Declared before Scene, must outlive it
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

1. `Graphics::BeginFrame`: starts the ImGui frame, **opens the command list**, updates buffer allocators.
2. UI drawing and hotkeys, free camera input, then `PhysicsWorld::Update` (before each step: `Scene::StorePhysicsPoses`, `Fixed` systems, `OnFixedUpdate`), `Scene::ApplyPhysicsPoses`, `Normal` systems, `OnUpdate`, `Late` systems, `OnLateUpdate`.
3. `Scene::Update`: remove destroyed entities, transforms, cameras, lights, materials, buffer and descriptor growth, light and camera uploads, `UpdatePasses`, initialization of new meshes, transform upload, frustum visibility.
4. `Graphics::Render`: queued copies, bind the descriptor heap, execute passes in order, transition to present, execute.
5. `Graphics::FinishFrame`: present, release retired resources, `ResourceList::ClearUnusedResources`, wait for the next frame's fence.

The command list is open during `Scene::Update`, so recording copies there is valid.

### Timings

The "Performance" window shows CPU and GPU time per step, as averages and maximums of the last 0.5 s. Every render pass gets a row by itself.

- CPU: put `CPUProfilerScope scope(graphics.GetProfiler().GetCPUProfiler(), "Name");` in a block. Scopes nest, and one entered several times in a frame is summed. Main thread only.
- GPU: `GPUProfiler::BeginStep` and `EndStep`. They can't nest, and there are at most 32 in a frame. "Uploads and copies" is open from `Graphics::BeginFrame` until `Renderer::Draw`, so no other step can begin during the update.
- Names are not copied: use string literals.
- "CPU work" is the whole frame without `Present` and the wait for the GPU.

## 5. Render passes, in execution order

| # | Pass | Consumes `JobType` | Writes | Depth |
| --- | --- | --- | --- | --- |
| 1 | `PreDepthPass` | `Depth` | none | main, cleared |
| 2 | `ShadowPass` | `Depth` | none | light cube map, 6 faces, cleared |
| 3 | `GBufferPass` | `GBuffer` | rt0, rt1, rt2 (cleared) | main, `Equal` test |
| 4 | `LightningPass` | fullscreen | back buffer | none (samples depth) |
| 5 | `EmissivePass` | `Emissive` | back buffer | main |
| 6 | `SkyboxPass` | fullscreen | back buffer | main, `Equal` at far plane |
| 7 | `VisibleDebugPass` | `VisibleDebug` | back buffer | main |
| 8 | `OccludedDebugPass` | `OccludedDebug` | back buffer | main, `Greater` test |
| 9 | `FullscreenPlaceholderPass` | fullscreen | swap chain | none |
| 10 | `GuiPass` | none | swap chain | none |

Consequences:

- The G-buffer tests depth with `Equal`, so **every G-buffer mesh needs a matching depth draw**. `Mesh::CreateDepthTechnique` creates it automatically. A change to vertex transforms in `VS.hlsl` must affect both.
- Passes 4 to 8 draw to the offscreen back buffer; pass 9 copies it to the swap chain. New scene effects go before pass 9.
- `ShadowPass` redraws when the light's shadow camera changes, or when a mesh with a depth draw moves, is added or is removed (`Scene::HaveShadowCastersChanged`). Without a light it does nothing.
- `FogRenderPass` and `DepthOfFieldRenderPass` are **entirely commented out** and use an API that no longer exists. The README still lists them. Use `SkyboxPass` as a template, not these.

### Instancing

Automatic: steps with the same vertex and index entries, material, cull mode and bindables (compared by pointer) share one job, and every pass draws a job once per view with all its visible instances.

- "Build instances", before the first pass, writes the scene indices of the visible instances of all passes and views into `InstanceBuffer`. `VS.hlsl` reads `modelTransforms[instanceSceneIndices[firstInstance + SV_InstanceID]]`.
- **A bindable created for each object prevents instancing.** Share it through `GetResource` or the `Material`, or put the data in a buffer indexed by scene index.
- Steps that change geometry or are enabled and disabled at runtime need `SetInstancingAllowed(false)` before they are submitted, as light spheres and camera frustum lines do. Other steps throw when that is changed after submission.
- `ShadowPass` decides in `PrepareDraws` whether to redraw, and builds one list for each cube face.

### G-buffer layout

| Target | RGB | A |
| --- | --- | --- |
| rt0 | diffuse | roughness (glossiness in the specular workflow) |
| rt1 | reflectivity (specular color) | metalness |
| rt2 | camera-space normal, stored as 0..1 | workflow flags / 255 |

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
| PS | `b0` | point lights | `"lightBuffer"` |
| PS | `b1` | material constants (light index for light spheres, color for debug lines) | `Material` or the mesh builder |
| PS | `b2` | texture indices | `MaterialBindings` |
| PS | `t0` | bindless `t_textures[]` | `DescriptorHeapBindable` |
| PS | `s0` | static sampler | `StaticSampler` |

**Fullscreen passes** (pixel shader)

| Pass | Slots |
| --- | --- |
| `LightningPass` | `t0`-`t2` G-buffer, `t3` depth, `t4` shadow cube, `b0` lights, `b2` inverse matrices |
| `SkyboxPass` | `t0` bindless, `b0` texture index, `b1` inverse matrices |
| `FullscreenPlaceholderPass` | `t0` back buffer, `b0` near/far planes |

`LightningPass` finds its inputs by **position**: the last five bindables added in `RenderGraph::Initialize` must be rt0, rt1, rt2, depth, shadow map.

## 7. GPU memory

- **Buffers.** `GraphicsBufferSuballocator` hands out chunks of a large buffer that grows by reallocation. Addresses can therefore change: never cache a GPU address. Fetch it at bind time or register a `BufferAllocatorUpdateListener`, as `VertexBuffer` does.
- **"Dynamic" constant buffers are not per-frame copies.** `frequentlyUpdated = true` reserves space for every frame in flight, but `GetBufferAddress` and `UpdateResource` always use the first copy. Uploads are recorded as copies on the graphics command list, and that ordering is what makes them safe. Do not write to this memory from the CPU directly.
- **Several updates in one frame are fine**, but each creates a temporary upload buffer.
- **Temp buffers throw.** `TempConstantBuffer` and `TempBufferIndex` end in "currently unsupported".
- **Releasing.** Move retired GPU objects into `graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(x))`.
- **Descriptors.** Call `RequestMoreSpace()` in the constructor and `GetNextHandle()` at initialization. The heap starts at 4096 entries; see limits below before relying on growth.
- **Textures.** Processed textures are cached as `.dds` under `Textures/` in the working directory (`Build/Debug/Textures`). The cache key is the path only, not flags or type. After changing mip, compression or format logic, the matching cached file must be regenerated.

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
- Camera and light indices are reassigned every frame. Do not store them. `MeshComponent::sceneIndex` stays the same from the initialization of the mesh until it is removed, then it is reused.
- Steps may not be added to a mesh after it was initialized, because jobs point to them.
- The scene always has an active camera: when it is destroyed, the oldest other one takes over, or a new one is created.
- Capacities are in `SceneLimits.h` and must match the shaders: 10 point lights, 128 camera slots (a camera takes 1, a light 6). Exceeding them throws in `Scene::Update`.

## Physics (`Src/Physics/`)

- `PhysicsWorld`, `PhysicsBody` and `PhysicsShape` are abstract, and are all that engine and game code use. The implementation is NVIDIA PhysX 5.5 on the CPU, in `Src/Physics/PhysX/`. Only `PhysicsWorld.cpp`, which holds the factory `PhysicsWorld::Create`, may include from that folder.
- To add a feature: put a pure virtual method on the interface with engine types only, then implement it in `PhysXWorld` or `PhysXBody`. For a new shape, add a `PhysicsShape` class, a `PhysicsShapeType` value and a case in `PhysXWorld::CreateBody`.
- Units are metres, seconds and kilograms. `Update` runs fixed steps of 0.02 s, at most 16 per call, and drops the rest. Use `GetInterpolationAlpha` for smooth drawing.
- `CreateBody` returns `std::unique_ptr<PhysicsBody>`: whoever holds it owns the body, and destroying it removes the body from the world. Queries return plain `PhysicsBody*`, valid only while the owner keeps the body.
- Destroy bodies before their world. If the world goes first, its bodies are detached: their methods throw, but destroying them is safe.
- Each body has one shape (`PhysicsBoxShape`, `PhysicsSphereShape`, `PhysicsCapsuleShape`, `PhysicsPyramidShape`) and a layer from 0 to 31. `SetLayerCollision` controls which layers collide; queries take their own layer mask and skip triggers by default.
- PhysX errors are collected by a callback and thrown after the call returns, never from inside it. An error while destroying a body is thrown by the next physics call instead.
- `AddForce` lasts for one fixed step. Call it from `OnFixedUpdate`: from `OnUpdate` the result depends on the frame rate.
- `Scene::AddPhysicsBody(entity, *physics, description)` links an entity to a body. Position, rotation and user data come from the entity. Its `PhysicsComponent` owns the body, and dynamic and kinematic bodies then drive its transform, interpolated between steps.
- Move such an entity with `PhysicsSystem::Teleport` or `PhysicsBody::SetKinematicTarget`, not through its transform, which is overwritten. Child entities cannot have a body, and transform scale does not change the collider.
- `PrimitiveMesh::GetPhysicsShape(description)` gives the collider that matches a shape's mesh. A quad has none: use a thin box.
- `Entity::FromUserData(body->GetUserData())` turns a query hit back into its entity.
- `PhysX_64.dll` delay-loads `PhysXCommon_64.dll`, so vcpkg does not copy that DLL by itself. A call in the `PhysXFoundation` constructor makes the application import it: do not remove it.
- `PxFoundation` is one per process and is shared by all worlds through `PhysXFoundation::GetShared`.
- Not there yet: contact and trigger events, character controller, vehicles, joints, mesh and heightfield shapes. See [ROADMAP.md](ROADMAP.md).

## 8. `ResourceList` cache rules

- `GetResource` returns the existing object if the **identifier** matches, and ignores the other arguments. Every option that affects the result must be in `GetIdentifier`.
- Vertex and index entries are keyed by a caller-supplied name. Models use only the assimp mesh name (`<mesh>#AttributeBuffer`), so **two files with the same mesh name share geometry**, and the scale is not part of the key either.
- Unused entries are dropped at the end of each frame. Keep a `shared_ptr` to anything you need.

## 9. Known limits and traps

Verified in the source. Do not build on the assumption that these work, and do not fix them as a side effect of another task.

| Area | Current behaviour | Where |
| --- | --- | --- |
| Descriptor heap growth | Broken: after growing, the **new** heaps are moved into the deleter, leaving null pointers. Descriptors are also written only to the visible heap, never the master copy. Stay under 4096. | `DescriptorHeap::Update` |
| Multiple lights | Only the oldest light is shaded (`pointLightIndex < 1`) and casts shadows. | `PS_Lightning.hlsl`, `ShadowPass` |
| Specular/glossiness materials | Glossiness texture index is never filled in, and the lighting shader reads glossiness from `rt1.g` although it is stored in `rt0.a`. | `MaterialBindings.cpp`, `PS_Lightning.hlsl` |
| Changing PSO or root signature state at runtime | Revision tracking exists, but nothing calls `RenderGraphicsGeometryJob::Update`, so jobs never rebuild. | `GeometryPass::Update` |
| `RootSignatureConstants::SetUpdated(bool)` | Hides the base `SetUpdated()`. It re-uploads the constants but does not bump the revision. | `RootSignatureConstants.h` |
| Constant buffer space | Never given back. Use root constants for per-entity data, as the camera frustum lines do. | `ConstantBufferHeap` |
| `.fbx` files | Accepted and silently ignored. Only `.obj` and `.gltf` load; matching is case-sensitive. | `ModelImporter.cpp` |
| Vertex count | `DynamicVertex` counts from -1, so `GetNumVertices()` is one less than was added. `ModelMesh` hides this by reading `mNumVertices + 1` vertices, past the end of the assimp array. Fix both together. `PrimitiveMesh` passes the real count. | `DynamicVertex`, `ModelMesh.cpp` |
| Pipeline state cache key | Contains only the path of each shader, not its macros, and only the first render target format. Two states that differ only in those are treated as the same. | `GraphicsPipelineStateParams::CreateIdentifier` |
| Window resize | Render targets are sized once at startup. | `Graphics` constructor |

## 10. Recipes

### Add a fullscreen pass

1. Create `MyPass.{h,cpp}` in `RenderPass/Fullscreen/`, deriving from `FullscreenPass`.
2. Constructor: create constant buffers and push them to `m_bindables`.
3. `Initialize`: add `m_bindables` to `m_step`, set the attribute and index buffer entries, then add shaders (`VS_Fullscreen` and yours), topology, viewport, blend, rasterizer and, if a depth target is set, depth-stencil state.
4. `InitializeFullscreenResources`: anything that needs descriptor indices, such as `texture->GetOffsetInDescriptor()`.
5. `Update`: per-frame data. `PreDraw` / `PostDraw`: resource state transitions.
6. Do **not** override `InitializePassResources`.
7. Add the pass at the right place in `RenderGraph::Initialize`, and register the files (section 11).

### Add a geometry pass

1. Add a value to `RenderJob::JobType` before `Count`, and map it in `RenderJob::GetJobGroup`.
2. Derive from `GeometryPass`, return the type from `GetWantedJob`, add pass state in the constructor.
3. Add it to `RenderGraph::Initialize`.
4. Give meshes a `RenderTechnique` of that type.

If you override `Initialize` or `Update`, call the `GeometryPass` version: it sets up the container and the camera index. (`ShadowPass::Update` skips it on purpose.)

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

### Add a new kind of drawn entity

1. Write a mesh builder like `PrimitiveMesh` that returns a `Mesh` with techniques and steps.
2. Use `RenderJob::JobType::GBuffer` for lit geometry, `Emissive` for unlit. Put pass-level state (blend, depth, viewport) on the pass.
3. Add a function to `EntityFactory` that adds the `MeshComponent`, and a `MaterialComponent` with one name for each mesh if it is lit.

### Add a material texture

Change all of these together: `TextureType` in `Texture.h`, both macro lists in `MaterialBindings.cpp`, `MaterialProperties` and the shader macros in `Material.cpp`, the lookup in `ModelImporter.cpp`, and `textureIds` in `PS_GBuffer.hlsl`. **The order in `MaterialBindings.cpp` must equal the order in the HLSL cbuffer.** `PS_Depth.hlsl` assumes the diffuse index is first.

### Add a cached bindable

Implement `GetBindableType`, a static `GetResource` that goes through `ResourceList`, and a complete `GetIdentifier`. Add the enum value in `BindableTypes.h` and the header in `BindablesInclude.h` if widely used.

## 11. Build and files

- Visual Studio 2022, `Debug|x64` or `Release|x64`; vcpkg manifest mode; Git LFS for assets; Windows Developer Mode on.
- Full command, checks and common problems: [BUILDING.md](BUILDING.md). MSBuild is not on `PATH`. Build the **solution**, not a single `.vcxproj`: include paths depend on `$(SolutionDir)`.
- Output in `Build/<Configuration>/`: `TeleiosEngine.lib` and `Sandbox.exe`. System libraries are linked by the application (`Sandbox.vcxproj`), not by the engine.
- The Agility SDK works only if the final executable exports `D3D12SDKVersion` and `D3D12SDKPath`, defined in `Graphics.cpp`.
- There are no automated tests. Verify by building and running with the D3D12 debug layer (on in Debug); validation messages become exceptions through `THROW_ERROR` / `THROW_INFO_ERROR`.
- New engine files must be added to both `Teleios Engine.vcxproj` and `Teleios Engine.vcxproj.filters`; application files to `Sandbox/Sandbox.vcxproj` and its `.filters`. Shaders are `CopyFileToFolders` items: copy an existing entry.
- Shaders compile **at runtime** with DXC, so a successful build does not prove HLSL is valid. In Debug, shader warnings are errors.
- Debug reads assets and shaders from the source tree (`../../`), Release from beside the executable. The working directory must be `Build/<Configuration>/`.
- The include folder is `Src/Includes` on disk but `Src/includes` in git. Do not "fix" this in an unrelated change.
