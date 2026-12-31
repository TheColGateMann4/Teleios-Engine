# Motion vectors, jitter and camera data

Checked at: 29a687d (2026-12-31), before upscaling was added.
Covers: Src/Scene/Scene.cpp Src/Scene/Systems/{CameraSystem,MeshSystem,TransformSystem,LightSystem}.cpp Src/Scene/SkinMatrixStorage.{h,cpp} Src/Graphics/Bindables/{TransformBuffer,UploadedBuffer,SkinBuffers,Sampler}.cpp Src/Graphics/RenderGraph/RenderPass/** Src/Shaders/*

Targets, sizes and the resize chain are in [upscaling-render-path.md](upscaling-render-path.md).

## Who may see the jitter

A jitter in `_31` and `_32` of the projection doesn't change `_11`, `_22`, `_33` and `_43`.

| Consumer | Jitter |
| --- | --- |
| Camera buffer (`VS`, `VS_Foliage`, `VS_Water`), view model slot 127, `ParticleFrameData.projection` | needed |
| Inverse projection of `LightningPass.cpp:120` and `SkyboxPass.cpp:90` | needed. Only uploaded when `viewChanged` or `projectionChanged` is set |
| Frustum and all culling (`CameraSystem.cpp:157`, `Scene::UpdateView`, decals, foliage, water, particles) | must not have it, or everything is tested again every frame |
| Levels of detail, ambient occlusion, decals, water, particle depth | read only the four scalars, no difference |
| Shadow cascades | use `CameraSettings`, no difference |

## Data of the last frame

There is none: camera, transforms and skins are overwritten.

- `TransformBuffer::Update` returns early without changes. Changed scene indices come from `MeshSystem::CollectChanges`. An object which stops moving is not in the list any more, so its previous matrix has to be corrected one frame later.
- Scene indices are reused (`Scene.cpp:878`), so a new mesh must start with previous = current.
- Skins: the range of a skin can move or be reused when its matrix count changes (`SkinMatrixStorage.cpp:23-35`). The previous matrices need the previous offset, or a reset.
- Foliage wind uses `steady_clock` read while drawing (`FoliagePass.cpp:221`) and shrinks with the distance to the camera, so time and camera position of the last frame are needed.
- Mesh particles have a velocity, but no previous position or rotation.
- View models are drawn into a depth buffer of their own, so the main depth doesn't contain them.

## Pipeline states

- The key has the unique shader names with macros, all target formats and the depth format (`PipelineState.cpp:293-306`).
- `vsout.position` of `VS.hlsl` is only `precise` for skinned vertices. The `Equal` test of the G-buffer relies on the same compiled math.

## Mip bias

Samplers are static, in root signatures of jobs which are never rebuilt. So the bias has to go through the shader, with `SampleBias`: `PS_GBuffer.hlsl:30`, `PS_Depth.hlsl:6` (the alpha test has to agree with the G-buffer), `PS_Particle`, `PS_ParticleMesh`. `PS_Decal` uses `SampleGrad`. No constant is visible to all of them, PS `b3` is free in geometry passes. Material textures are point sampled.

## Cuts

`Scene::SetActiveCamera` sets `m_activeCameraSwitched`, used up in `UpdateCamerasAndLights`. A teleport of the camera is not detected: `Scene::TeleportListener` is only for audio.
