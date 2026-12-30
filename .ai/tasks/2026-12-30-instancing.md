# Automatic instancing

Status: done, not committed

**Goal.** Objects that are alike are drawn with one `DrawIndexedInstanced` per pass and view, without the application doing anything. Measured before (Release, 100,000 cubes): recording draws takes 143 of 170 ms of CPU (PreDepth 31, Shadow 78, GBuffer 34), and "New meshes" 484 ms once.

"Alike" means: same vertex and index buffer entry, same material, same pipeline state and same root parameters. All of these are already shared objects, so equal pointers mean equal state. The same model loaded twice qualifies, because geometry is cached by name and `Scene::AddMaterial` keeps the first material of a name.

## Design

### 1. Stable scene indices
Today `MeshSystem::AssignSceneIndices` renumbers every mesh every frame. Instances have to store the index, so it becomes stable.
- `MeshComponent::sceneIndex` starts as `UINT_MAX` (unassigned), is assigned in `MeshSystem::InitializeNewMeshes` and released in `Scene::RemoveDestroyedEntities`.
- New small class `SceneIndexAllocator` (`Src/Scene/SceneIndexAllocator.{h,cpp}`): `Allocate()` returns the lowest free index, `Release(index)`, `GetCount()` is one past the highest used index. After releasing, the count shrinks over unused indices at the end, so one mass removal doesn't leave a large buffer to upload forever. Suggested: `std::vector<bool>` of used flags plus a min-heap of released indices; the heap may hold stale entries, so popping skips those that are in use or not below the count.
- `AssignSceneIndices` becomes `CollectTransforms`: resize the vector to `GetCount()`, write each matrix at its index. Holes keep any value. It still returns whether a shadow caster moved. An unassigned index throws.
- Visibility vectors have `GetCount()` elements and become `std::vector<std::uint8_t>`, which is faster to read than `vector<bool>`. `Scene::IsVisible` is replaced by `const std::vector<std::uint8_t>& Scene::GetVisibility(unsigned int cameraIndex) const`, which throws for an unknown camera as now.
- Transform capacity: `max(allocator count, Count<MeshComponent>())`.
- `sceneIndexConstant` and `CreateSceneIndexConstant` are removed: no root constants per object any more.

### 2. Instance buffer
`InstanceBuffer` (`Src/Graphics/Bindables/InstanceBuffer.{h,cpp}`), a `Bindable` and `RootSignatureBindable`, root SRV at VS `t1`, static resource name `"instanceBuffer"`. Owned by `RenderGraph`, created and registered with the pipeline at the start of `RenderGraph::InitializePasses`, before passes resolve their static bindables. `GeometryPass` adds it with `AddStaticBindable("instanceBuffer")`.
- Holds scene indices (`uint`) of the visible instances of all passes and views of the frame, one after another.
- One default-heap `GraphicsBuffer` (target state `D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE`) and one `CPUAccess::write` upload `GraphicsBuffer` per frame in flight, indexed by `graphics.GetCurrentBufferIndex()`. That frame's fence has passed by then, so writing is safe.
- `Begin(graphics, maxInstances)`: grow (at least doubling) what is too small, retiring old buffers through `FrameResourceDeleter`, then map the upload buffer. `Push(index)` writes straight to mapped memory (it is write-combined: never read it back). `GetWrittenCount()`. `End(graphics, commandList)`: unmap and `CopyPartiallyTo` the default buffer, skipped when nothing was written.
- It does not use `Buffer` / `BufferHeap`: resizing those in the middle of a frame can lose uploads (see `ResizeTransformBufferIfNeeded`).
- The address may change only in `Begin`, before any draw of the frame, because `CommandListState` skips rebinding the same object. It must be valid even when nothing was ever written.
- `RootSignatureParams::AddDescriptorParameter` and `CommandList::SetGraphicsDescriptor` take `Buffer*`: add what is needed to accept the instance buffer, with as little duplication as possible.

### 3. One job per group
`RenderGraphicsGeometryJob` now stands for one group of alike steps in one pass.
- It stores a contiguous `std::vector<Instance>`; `Instance` is `{ RenderGraphicsGeometryStep* step; unsigned int sceneIndex; }`. The first step is the representative that state is taken from. All members share every bindable by pointer, so when it is removed the next one takes over and the root signature layout stays valid. State this in a comment.
- `GeometryPass` maps the group key to its job. `AssignRenderData` collects new steps; `InitializeJobs` builds the key of each, adds it to the existing job or creates and initializes a new one (order of first appearance). A job keeps its key, so its map entry goes when it becomes empty. **An empty job has to be erased at once**: keys are raw pointers, only unique while a step of the group keeps them alive.
- Group key: material pointer, cull mode, vertex entry (the one `Execute` would use), index entry, and **pointers** of all pipeline state, root signature and command list bindables, with counts between the lists. Build it into a reused vector.
- `GeometryJobCache` stays for jobs that differ in mesh but share root signature and PSO.
- **The rasterizer state must not be added to the step any more.** The depth step is used by both `PreDepthPass` and `ShadowPass`; what the first pass adds would become part of the key in the second and split groups. The job owns it in a member.
- `Execute` gets the instance count and calls `DrawIndexed` with it (new last parameter `instanceCount = 1`).

Steps that must stay alone: light spheres and camera frustum lines change geometry or visibility at runtime. `RenderStep` gets `SetInstancingAllowed(bool)`, default true; when false the step's own pointer is part of the key. Both mesh builders set it to false, and `Mesh::CreateDepthTechnique` copies it from the geometry step. `IsEnabled` is then only checked for jobs whose representative isn't allowed to be instanced. `SetEnabled` and the three `Set...BufferEntry` functions throw (`THROW_OBJECT_STATE_ERROR_IF`) when the step was submitted and allows instancing, since the group would silently ignore the change.

Shared texture indices: `RenderGraphicsGeometryStep::InitializeMaterialBindings` creates `MaterialBindings` per step, so textured objects would never be alike. `Material` keeps one `MaterialBindings`, created on first use (materials are initialized before steps, so texture descriptors exist), and steps with a material share it. Steps with own textures keep creating their own.

### 4. Building the lists
- New virtual `GeometryPass::GetMaxInstanceCount()` (sum of instances over jobs) and `PrepareDraws(InstanceBuffer&, const Scene&)`. `ShadowPass` overrides both: 6 views, or none when it won't redraw.
- For each view: for each job, push the scene index of every visible instance, and if there were any, remember a draw `{ job, firstInstance, instanceCount }`.
- `ShadowPass` decides about redrawing in `PrepareDraws` (the logic at the start of its `ExecutePass`, unchanged) and executes six ranges of draws.
- `GeometryPass::ExecutePass` still begins and ends the render pass when there is nothing to draw, because that clears the targets. For each draw it sets the root constant VS `b3` (`firstInstance`, owned by the pass like the camera constant) and executes the job.
- `Renderer::Draw` calls this for all geometry passes after `ExecuteCopyCalls` and before `gpuProfiler.EndStep`, in a CPU scope `"Build instances"`: copies are not allowed inside a render pass.

### 5. Shader (`VS.hlsl`)
`StructuredBuffer<uint> instanceSceneIndices : register(t1);`, `b3` holds `uint firstInstance`, and `SV_InstanceID` is a new input: `modelTransforms[instanceSceneIndices[firstInstance + instanceID]]`. `SV_InstanceID` does not include the start instance of the draw, hence the constant. The position math stays exactly the same: the G-buffer tests depth with `Equal`.

### 6. Removal
`RemoveRenderData` takes a list of flags by scene index (`std::vector<std::uint8_t>`): jobs erase instances with a flagged index, keeping their order, without touching the steps. `MarkRemoved` / `IsRemoved` go away. Release the indices only after that. `RenderManager::m_submitedRenderData` is never read: remove it, so only data that wasn't assigned yet has to be dropped. Entities destroyed before their mesh was initialized have no index and no jobs: skip them.

## Not included
Per-object colors and other properties, skinning, GPU culling, and skipping unchanged transforms. Per-object data can later be read by the same scene index.

## Result
Release, 100,000 cubes: CPU 170 -> 15 ms, of which render 143 -> 0.7 ms. What is left is mostly visibility (7), transforms (3) and their upload (2). Removing all: "Remove destroyed" 109 -> 52 ms, "Cleanup" 117 -> 71 ms.

The same model loaded twice, and mass removal in Debug, were checked on 2026-12-30: both work.
