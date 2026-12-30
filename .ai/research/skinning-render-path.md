# Render path facts for GPU skinning

Checked at: `21defdb`, by the researcher; key lines not yet rechecked by the main agent.
Covers: `Src/Graphics/Data/DynamicVertex.*`, `Src/Graphics/Bindables/` (VertexBuffer, InputLayout, UploadedBuffer, TransformBuffer, InstanceBuffer, Shader), `Src/Graphics/Core/` (BindableContainer, PipelineState, RootSignature, CommandList), `Src/Graphics/RenderGraph/`, `Src/Scene/` (Mesh, ModelMesh, PrimitiveMesh, ModelImporter, Material, Scene, Systems), `Src/Shaders/VS.hlsl`.

## Vertex data
- New element type: enum and `ElementMap` in `DynamicVertex.h:10-96`, plus cases in `GetElementSemanticName` and `GetElementFormat` (`DynamicVertex.cpp:59-121`), which only throw at runtime when missing.
- `GetIdentifier` uses semantic names only (`:46-57`): Color3 and Color4 collide. Shader macros are set by hand.
- One vertex buffer per draw, slot 0: attribute buffer, else position buffer (`RenderGraphicsGeometryJob.cpp:213-226`, `CommandList.cpp:340-349`).
- Depth steps bind the position-only buffer but the full input layout of the G-buffer step (`Mesh.cpp:83-86`). So bone data for depth needs a buffer and layout of its own. Suspected existing bug: the opacity variant reads TEXCOORDS that the buffer doesn't have (`Mesh.cpp:101`), not run.
- `DynamicVertex` count starts at -1 (`DynamicVertex.cpp:142`), `ModelMesh` compensates by reading one vertex too many.

## Shaders and caches
- G-buffer VS and its macros belong to the Material (`Material.cpp:11-29, 47-48, 182-185`), which is shared by name: a SKINNED macro there affects every mesh with the material. Depth shaders are chosen in `Mesh::CreateDepthTechnique` (`Mesh.cpp:64-118`).
- Shader cache key contains macros (`Shader.cpp:82-111`). The PSO key contains only the shader path (`PipelineState.cpp:281-306`), but also the input layout: a skinned variant with additional vertex elements doesn't collide.

## Buffers
- Bones (t2) and bone offset for each scene index (t3): two classes derived from `UploadedBuffer` (`UploadedBuffer.h:11-41`, root SRV, grows by itself). `TransformBuffer::Update` is the example for uploading changed ranges.
- Register beside `transformBuffer` (`Scene.cpp:287`), before `InitializePasses` (`:304`). Add in the `GeometryPass` constructor (`GeometryPass.cpp:16-18`). Write beside `UpdateTransformBuffer` (`Scene.cpp:486-490`), after new meshes are initialized (`:483`).

## Instancing
- Group key: material, cull mode, vertex and index entry, all bindables of the step, by pointer (`RenderGraphicsGeometryJob.cpp:24-63`). Two instances of one model share a job as long as no bindable is created per object.
- `sceneIndex` is per MeshComponent, so all submeshes of a node share it.

## Culling and shadows
- The box is the bind pose (`ModelMesh.cpp:101`). For a mesh which animates without moving, set `MeshComponent::boundingBoxChanged` before `Scene::Update` (`MeshComponent.h:19-21`, `MeshSystem.cpp:65-71, 134-140`). `MarkChanged` is not enough.
- That also redraws the shadow map each frame (`Scene.cpp:713`, `ShadowPass.cpp:58-62`).

## Import
- `ModelImporter::AddModelFromFile` returns the root entity, one entity per node (`ModelImporter.cpp:296-344`). Bones and animations are not read.
- Geometry keys are the assimp mesh name only, without file or scale; the first import wins, for materials (`<file>@<material>`) too.
- `scale` applies to vertices and node positions, not to node scale: inverse bind matrices need the same treatment.

## Unknown
- Whether the skipped `SetVertexBuffer` for an equal pointer misses a view changed by growth. Whether a model may be added at runtime without an open command list.
