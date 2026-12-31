# Render path facts for temporal upscaling

Checked at: 29a687d (2026-12-31)
Covers: Src/Application.cpp Src/Graphics/Core/{Graphics,DeviceResources,CommandList,Pipeline,Renderer,DescriptorHeap,TempCommandList}.{h,cpp} Src/Graphics/RenderGraph/RenderGraph.cpp Src/Graphics/RenderGraph/RenderTextureViews.cpp Src/Graphics/RenderGraph/RenderPass/** Src/Graphics/RenderGraph/BloomMipChain.h Src/Graphics/Bindables/{RenderTarget,ViewPort,DepthStencilView,ShaderResourceView,Texture,Sampler,UnorderedAccessView,TransformBuffer,UploadedBuffer,SkinBuffers,DepthStencilState}.{h,cpp} Src/Graphics/Profiler/GPUProfiler.{h,cpp} Src/Graphics/Imgui/ImguiLayer.cpp Src/Scene/Scene.{h,cpp} Src/Scene/SceneLimits.h Src/Scene/SkinMatrixStorage.h Src/Scene/Systems/{CameraSystem,LightSystem}.cpp Src/Scene/Material.cpp Src/Scene/Mesh.cpp Src/Scene/EntityFactory.cpp Src/Graphics/RenderGraph/ParticleRenderData.cpp Src/Shaders/*.hlsl Src/Shaders/*.hlsli TeleiosEngine.props TeleiosEngine.Common.props VcpkgPorts/steam-audio/* vcpkg.json vcpkg-configuration.json Examples/MinimalApplication/MinimalApplication.vcxproj Sandbox/Src (ImGui calls only)
Uncommitted at the time: "Teleios Engine.sln" (unrelated)

Notation: `G` = Graphics.cpp, `RG` = RenderGraph.cpp. All paths are under `Src/` unless stated.

## Answer

### 1. Size-dependent uses of the window size

Window size enters through `Graphics::GetWidth/GetHeight` (`Graphics/Core/Graphics.cpp:321-329`), `GetBackBuffer` (`G:311`), `GetDepthStencil` (`G:316`), `GetSwapChainBuffer` (`G:306`), and `ViewPort::GetResource(graphics)` (`Graphics/Bindables/ViewPort.cpp:67-70`). The window-following ViewPort re-reads the size on every `BindToCommandList` (`ViewPort.cpp:54-57`), so it always follows the window.

Size reads from `Graphics`:

| Where | Used for |
| --- | --- |
| `Application.cpp:87` | Resize check: `window.ConsumeResize` vs `graphics.GetWidth/Height`, then `graphics.Resize` and `scene.OnResize` (`:89-90`) |
| `G:43-48` | Ctor: m_width/m_height from the swap chain buffer desc |
| `G:226-227` | Resize: stores the new size |
| `Bindables/DepthStencilView.cpp:133-134` | `DepthStencilViewMultiResource::CreateTexture`: size = requested or window. Used by main depth (`G:59`), ViewModelPass depth (`Geometry/ViewModelPass.cpp:38`), RenderTextureViews depth (`RenderTextureViews.cpp:39`, explicit size) |
| `DepthStencilView.cpp:59` | Single-resource `DepthStencilView` ctor at window size. No construction site found in Src |
| `Bindables/RenderTarget.cpp:270-271` | `BackBufferRenderTarget::CreateTexture`: size = requested or window. Used by `G:55` (back buffer), `RG:53-55` (rt0-rt2), `RenderTextureViews.cpp:35-37` (explicit size) |
| `RenderTarget.cpp:410-411` | `ScaledRenderTarget::CreateTexture`: `window >> level`, min 1; 1x1 until allocated |
| `Bindables/ViewPort.cpp:19-20` | ViewPort ctor with requested 0 |
| `ViewPort.cpp:55,57` | `BindToCommandList` re-reads size for window-following viewports |
| `RenderGraph/RenderPass/Fullscreen/BloomPass.cpp:130` | Bloom level count from window size (`BloomMipChain::GetLevelCount`, `BloomMipChain.h:15-22`) |
| `BloomPass.cpp:132` | Bloom prefilter texel size = window size (the scene texture is the back buffer) |
| `Src/Scene/EntityFactory.cpp:153` | Camera aspect at creation = window aspect |
| `Sandbox/Src/*SampleApplication.cpp` (8 files: AnimationLayer:526, Animation:366, Audio:625, Ecs:484, Outdoor:387, Particle:717, Physics:415, WorldGraphics:541) | ImGui window position only |

`ViewPort::GetResource(graphics)` (window-following, no size argument) is used by:
- `Pipeline.cpp:18` (`BeginRender`, sets the viewport for the whole frame)
- `RenderPass/DecalPass.cpp:104`, `FoliagePass.cpp:75`, `Geometry/GBufferPass.cpp:15` (default when none given), `Geometry/TransparentPass.cpp:35` (default), `Geometry/ViewModelPass.cpp:22`, `ParticleMeshPass.cpp:42`, `ParticlePass.cpp:29`, `WaterPass.cpp:84`, `Fullscreen/PostProcessPass.cpp:54`
- `Fullscreen/FullscreenPass.cpp:75` (`GetViewPort`, default when no `SetViewPort`), used by `LightningPass.cpp:54`, `SkyboxPass.cpp:65`
- `Geometry/GeometryPass`-derived passes get it through their constructors above.

Not window-following (fixed sizes, set by the pass):
- `ShadowPass.cpp:17` (`ViewPort::GetResource(graphics, {size,size})`, shadow resolutions in `SceneLimits.h:17-19`)
- `AmbientOcclusionPass.cpp:23` (`m_halfViewPort`, requested 1x1, then set to target size at `:146`)
- `BloomPass.cpp:19` and `UpdateViews` `:168` (per level)
- `RenderTextureViews.cpp:29`, `:270` (its own size)

Also size-related: `WaterPass.cpp:249` (`CopyResource` from back buffer to `m_sceneCopy`, which must be the same size), `PostProcessPass.cpp:89` (see Q11).

### 2. Pass list in execution order (`RG:31-226`)

All scene-target colour is `Graphics::sceneColorFormat = R16G16B16A16_FLOAT` (`Graphics/Core/Graphics.h:37`), back buffer = window size, 2 copies (`G:55`, `BackBufferRenderTarget` ctor `Bindables/RenderTarget.cpp:197-237`). G-buffer rt0-rt2 use the swap chain format R8G8B8A8_UNORM (`RG:52`, `Application.cpp:9`), window size. Depth is D24_UNORM_S8_UINT, window size, 2 copies (`Bindables/DepthStencilView.cpp:133-136`, `G:59`).

| # | Pass (`RG` line) | Render targets (format, size) | Depth | Shader resources read | Target |
| --- | --- | --- | --- | --- | --- |
| 1 | PreDepthPass (`:34-37`) | none | main, clear, writes (default `DepthWriteMask::All`, `Bindables/DepthStencilState.h:91`) | none | depth only |
| 2 | ShadowPass (`:45-48`) | none | shadow arrays, 2048 cascade, 1024 spot/point, D24 (`:40-42`, `SceneLimits.h:17-19`) | none | shadow maps |
| 3 | GBufferPass (`:57-63`) | rt0, rt1, rt2: R8G8B8A8, window, clear | main, `Equal` (writes, default mask) | none | G-buffer |
| 4 | DecalPass (`:70-75`) | rt0, rt2, keep (blended) | none | depth SRV t3 (`:66`), bindless t0 space3 (`DecalPass.cpp:69`) | G-buffer |
| 5 | FoliagePass (`:80-88`) | rt0, rt1, rt2, keep | main, `LessEqual` (writes) | none | G-buffer |
| 6 | AmbientOcclusionPass (`:102-103`) | 2 x R16G16_FLOAT, half window, ScaledRT level 1 (`AmbientOcclusionPass.cpp:18`) | none | normal rt2 (t2), depth (t3) | half-size AO |
| 7 | LightningPass (`:106-117`) | back buffer (HDR), keep | none | rt0-rt2 (t0-t2), depth (t3), cascade (t3 space1), spot (t4 space1), point cube (t4), AO (t5), `Lighting.hlsli` | scene (HDR) |
| 8 | EmissivePass (`:121-125`) | back buffer | main, default (writes) | none | scene (HDR) |
| 9 | SkyboxPass (`:129-132`) | back buffer | main, `Equal` (fullscreen) | bindless texture, inverse matrices | scene (HDR) |
| 10 | ParticleMeshPass (`:140-147`) | back buffer | main, default | shadow SRVs | scene (HDR) |
| 11 | WaterPass (`:152-159`) | back buffer | main, colour: no depth write; depth draw: writes | depth t3, scene copy t4 (`WaterPass.cpp:36`, from `m_sceneCopy` ScaledRT level 0, `:31`) | scene (HDR), depth |
| 12 | TransparentPass (`:164-171`) | back buffer | main, depth test, no write (`TransparentPass.cpp:32`) | shadow SRVs | scene (HDR) |
| 13 | ParticlePass (`:175-181`) | back buffer, **no DSV bound** | none | depth t3 (soft particles, `PS_Particle.hlsl:4,27`) | scene (HDR) |
| 14 | ViewModelPass (`:186-192`) | back buffer | **own** window-size depth, created in `ViewModelPass.cpp:38` | shadow SRVs | scene (HDR) |
| 15 | BloomPass (`:198-199`) | 6 x R11G11B10_FLOAT, ScaledRT levels 1-6 (`BloomPass.cpp:16`, `BloomMipChain.h:7`) | none | back buffer (`:22`, `:127`), own levels | bloom |
| 16 | VisibleDebugPass (`:202-206`) | back buffer | main, default | none | scene (HDR), after bloom |
| 17 | OccludedDebugPass (`:210-214`) | back buffer | main, `Greater` | none | scene (HDR), after bloom |
| 18 | PostProcessPass (`:218-220`) | swap chain, discard | none | back buffer t0 (`PS_PostProcess.hlsl:89` `Load` at SV_Position), bloom t1 | swap chain |
| 19 | GuiPass (`:224-226`) | swap chain | none | none (ImGui) | swap chain |

- Passes that read depth: DecalPass (`RG:66`), AmbientOcclusionPass (`AmbientOcclusionPass.cpp:117`), LightningPass (`RG:113`), WaterPass (`WaterPass.cpp:253`, `:44`), ParticlePass (`ParticlePass.cpp:20`). Passes that test depth through the DSV: 3, 5, 8, 9, 10, 11, 12, 16, 17, plus the depth-only PreDepth and Water depth draw.
- Scene complete at the end of pass 14 (ViewModel). Bloom (15) reads the scene first; debug passes (16, 17) are drawn after bloom, so their lines are not bloomed but are tone mapped; PostProcess (18) reads the back buffer including debug lines; GUI (19) writes the swap chain after post processing.
- The HDR scene passes are 7-17, all with the back buffer as target. The G-buffer (rt0-rt2) is 8-bit.
- RenderTextureViews (`RenderTextureViews.cpp:23-95`) is not in `RenderGraph`'s pass list. It has its own targets sized by the render texture (`:129-133`, `:251-271`), and copies the colour to the render texture at `:225-235`.

### 3. ScaledRenderTarget (`Bindables/RenderTarget.h:139-179`, `RenderTarget.cpp:322-424`)

- API: `ScaledRenderTarget(graphics, format, level)`; `GetTexture()` (stable object), `GetSize()`, `Allocate(graphics)`, `Release(graphics)`, `Resize(graphics)`; plus the RenderTarget interface (`GetDescriptor`, `GetResource`, state). Only an RTV is created (`CreateView`, `:416-423`); SRVs are made by the user (`ShaderResourceView(graphics, m_targets[i]->GetTexture(), ...)`).
- Size: `window >> level`, min 1 (`:410-411`), 1x1 while not allocated (`:410`). `Allocate` sets the flag and resizes (`:380-385`); `Release` goes back to 1x1 (`:387-394`); `Resize` recreates only if allocated (`:396-404`).
- Users: AmbientOcclusionPass (2 x R16G16_FLOAT, level 1, `AmbientOcclusionPass.cpp:18`; allocate/release with `WaitForSubmittedFrames` at `:83`); BloomPass (6 x R11G11B10_FLOAT, levels 1-6, `BloomPass.cpp:16`; allocated when bloom > 0, `:89-100`, wait at `:92`); WaterPass scene copy (level 0, `sceneColorFormat`, `WaterPass.cpp:31`; allocated only while water exists, `:160-170`, wait at `:164`).
- The window-size formula is evaluated at Allocate and Resize, not at construction, so these targets must be told about a size change through `OnResize` (see Q4).

### 4. Resize chain

`Application::Update` (`Application.cpp:87-91`):
1. `window.ConsumeResize` and size differs from `graphics.GetWidth/Height`, then `graphics.Resize(width, height)` (`G:199-235`):
   - waits all fences (`G:205-207`), `resourceDeleter.ReleaseAll()` (`:209`), `m_swapChainBuffer->ReleaseBuffers()` (`:212`), `ResizeBuffers` (`:219`), `GetBuffer` and `SetBuffers` (`:221-229`), `m_width/m_height` (`:226-227`)
   - `m_backBuffer->Resize(graphics)` (`:230`, `RenderTarget.cpp:239-247`): recreates the GraphicsTextures and rewrites the RTVs in the same handles (`:256-264`)
   - `m_depthStencilView->Resize(graphics)` (`:231`, `DepthStencilView.cpp:116-124`): recreates textures, rewrites the DSVs in the same handles
   - `renderer.OnResize(graphics)` (`:232`, `Renderer.cpp:45-48`) → `RenderGraph::OnResize` (`RG:262-272`):
     - `Resize` on each `m_renderTargets` (rt0-rt2, `RG:99`; `BackBufferRenderTarget::Resize`, `RenderTarget.cpp:239`)
     - `RewriteDescriptors` on each `m_resourceViews` (rt0srv-rt2srv, depthsrv, `RG:100`; `ShaderResourceView.cpp:289-294`)
     - `OnResize` on each pass (`RG:270-271`): `AmbientOcclusionPass::OnResize` (`:93-99`, targets and views), `BloomPass::OnResize` (`BloomPass.cpp:103-111`, targets, views, scene view), `PostProcessPass::OnResize` (`PostProcessPass.cpp:71-74`, scene view), `ViewModelPass::OnResize` (`ViewModelPass.cpp:83-87`, own depth), `WaterPass::OnResize` (`WaterPass.cpp:214-218`, scene copy and view). Other passes use the empty base (`RenderPass.cpp:27-30`).
2. `scene.OnResize(width, height)` (`Application.cpp:90`, `Scene.cpp:373-385`): sets `aspectRatio` only on cameras with `matchViewportAspect`.

Not touched by the chain: RenderTextureViews (resized only from `Prepare`, `RenderTextureViews.cpp:129-133`); window-following ViewPorts (they re-read the size at bind, `ViewPort.cpp:54-57`); shadow maps; the fullscreen passes' descriptors (single-resource SRVs keep their slots, `ShaderResourceView.cpp:181-189`); the `FrameResourceDeleter` contents beyond `ReleaseAll`.

Descriptors: the views keep their slots. Single SRVs take a slot once (`ShaderResourceView.cpp:181-189`, `m_hasDescriptor`). Multi-resource SRVs keep one slot per frame in flight (`ShaderResourceView.cpp:255-287`) and `RewriteDescriptors` writes into those slots (`:289-294`). RTV/DSV handles are rewritten in place (see above). `ScaledRenderTarget::CreateView` writes into its own handle (`RenderTarget.cpp:423`).

Note `Graphics::Resize` has no hook list: any new size-dependent resource needs a call added in `RG::OnResize` or in `G:199-235`.

### 5. Projection matrices

Built:
- Main camera and render-texture cameras: `Scene/Systems/CameraSystem.cpp:140-147` `XMMatrixPerspectiveFovLH(fovAngleY, aspectRatio, nearZ, farZ)`; aspect from `settings.aspectRatio`, or from the render texture for non-active cameras with a target (`:142-145`). Stored in `camera.projection` (`:156`); `camera.view` from `GetViewMatrix` (`:140`).
- View model: `CameraSystem::WriteViewModelCamera` (`:187-194`), separate matrix with `viewModelFovAngleY`, slot `viewModelCameraSlot` (`SceneLimits.h:34`). It does **not** use `camera.projection`.
- Point shadow faces: `LightSystem.cpp:50` (fov 90 deg, aspect 1). Spot: `LightSystem.cpp:106`. Cascades: orthographic, `ShadowCascades.cpp:74`.

Uploaded:
- `CameraSystem::WriteCameraBuffer` (`CameraSystem.cpp:178-185`) from `Scene::UploadCameraAndLightBuffers` (`Scene.cpp:936-952`); also `LightSystem::WriteShadowCameras` (`LightSystem.cpp:404-411`) and the view model slot (`Scene.cpp:941`).

Every read of the projection (confirmed):

C++:
- `CameraSystem.cpp:150-153` (`IsEqual` → `projectionChanged`, which drives `LightningPass::Update` at `LightningPass.cpp:91` and `SkyboxPass::Update` at `SkyboxPass.cpp:84`)
- `CameraSystem.cpp:157` `camera.frustum.Update(view * projection)`. Frustum is used by culling: `Scene::UpdateView` (`Scene.cpp:1136-1144`, re-test only when the frustum changes), `FoliagePass::Prepare` (`FoliagePass.cpp:150`), `DecalPass::Prepare` (`DecalPass.cpp:179`), `WaterPass::Prepare` (`WaterPass.cpp:182`)
- `CameraSystem.cpp:166-169` `CameraFrustumMesh::UpdateGeometry` when the projection differs (only for cameras that have a frustum mesh)
- `LightningPass.cpp:120` `XMMatrixInverse(camera.projection)` → `inverseProjection` (b2 of PS, `PS_Lightning.hlsl:12-16`); `LightningPass::SetView` also at `:84` and `RenderTextureViews.cpp:165`
- `SkyboxPass.cpp:90` inverse → `PS_Skybox.hlsl:12-16`; `RenderTextureViews.cpp:166`
- `AmbientOcclusionPass.cpp:77` stores the projection; `:167-168` uses `_11, _22` (inverse scale) and `_33, _43` (depth values)
- `DecalPass.cpp:250-252` stores `_11, _22, _33, _43`
- `WaterPass.cpp:209-211` stores `_11, _22, _33, _43`
- `ParticleRenderData.cpp:224-226` copies the whole view and projection into `ParticleFrameData`, depthA = `_33`, depthB = `_43`
- `Scene.cpp:1104-1108` `view.projectionScale = camera.projection.r[1]._22` (LOD selection)
- `GeometryPass` and all other passes use only `camera.view` / `cameraIndex`; `TransparentPass.cpp:47-52` uses `camera.view`.

HLSL:
- `VS.hlsl:129-130, 156` (full matrix from `cameras[]`)
- `VS_Foliage.hlsl:104` (full, from `cameras[]`, `b_cameraTransformIndex`)
- `VS_Water.hlsl:30` (full, from `cameras[]`)
- `VS_Particle.hlsl:130` and `VS_ParticleMesh.hlsl:56` (full, from `t_frame[0].projection`, the CPU copy)
- `PS_Lightning.hlsl:29` (full inverse), `PS_Skybox.hlsl:29` (full inverse)
- `VS_Decal.hlsl:34` (`_11`, `_22` as `projectionX/Y`; `z` is not from the matrix), `PS_Decal.hlsl:27, 30` (`_33, _43, _11, _22`)
- `PS_Water.hlsl:54, 62, 109` (`_33, _43, _11, _22`)
- `PS_AmbientOcclusion.hlsl:28` (`_33, _43`), `:37` (`_11, _22` through the inverse scale), `:56` (`_22` through the inverse scale)
- `PS_Particle.hlsl:27` (`depthB / (depth - depthA)`, i.e. `_43 / (depth - _33)`)

Jitter outcome (inference from the above; not a design):
- A jitter in the usual D3D form (row-vector convention, clip x and y offsets in `_31` and `_32`) is invisible to every consumer that reads only `_11, _22, _33, _43`: decals, water reconstruction, AO, particle depth, LOD.
- It is visible to: the camera buffer consumers (`VS.hlsl`, `VS_Foliage.hlsl`, `VS_Water.hlsl`), the frustum (`CameraSystem.cpp:157`), the inverse matrices of LightningPass and SkyboxPass (`:120`, `:90`), the frame copy for particles (`ParticleRenderData.cpp:224`) only if the jitter is in `camera.projection` itself.
- Not visible to the view model (`CameraSystem.cpp:193`, its own matrix) or the shadow views (`LightSystem.cpp`).
- If jitter is added only in `WriteCameraBuffer` (not in `camera.projection`), then only the camera buffer consumers see it; the frustum, inverses, decals, water reconstruction, AO, particles and LOD do not.
- If jitter is added to `camera.projection`, `projectionChanged` becomes true every frame (`CameraSystem.cpp:150-153`), so LightningPass and SkyboxPass re-upload their inverses every frame, and the frustum changes every frame so `Scene::UpdateView` re-tests visibility every frame (`Scene.cpp:1142`).

### 6. Camera buffer and slots

- `Scene::InitializeCameraBuffer` (`Scene.cpp:774-789`): one `cameraBuffers` array of `SceneLimits::maxCameraSlots` = 128 elements, each `view` and `projection` (`Matrix`, row_major in HLSL: `VS.hlsl:12-16`). CachedConstantBuffer with `frequentlyUpdated = true` (`:786`), VS slot b1 (`:786`, `VS.hlsl:18-21`).
- `NUM_CAMERAS` default 128 in `VS.hlsl:8-10`; `VS_Foliage.hlsl:29`, `VS_Water.hlsl:12`, `Decal`/`Particle` do not use the array.
- Slot map (`SceneLimits.h:21-34`):
  - general cameras: 0 .. `maxCameras - 1` = 94 (`maxCameras = 128 - 32 - 1 = 95`, `:26`)
  - point shadow faces: 95 .. 118 (`firstPointShadowSlot = 95`, 6 x 4)
  - cascades: 119 .. 122 (`firstCascadeSlot = 119`, 4)
  - spot shadows: 123 .. 126 (`firstSpotShadowSlot = 123`, 4)
  - view model: 127 (`viewModelCameraSlot`)
- Free slots: none by construction. The 95 general slots are shared by any `CameraComponent`; unused general slots exist only when the scene has fewer cameras. `CameraSystem::Update` throws beyond 95 (`CameraSystem.cpp:135`).
- The current camera index for draws is root constant b2 of VS (`GeometryPass.cpp:30`, `SetCameraTransformIndex` `:225-234`). Water and foliage use their own constants that carry `cameraTransformIndex`.
- Previous-frame camera data: none. The buffer holds only the current frame (`CameraSystem::Update` overwrites `camera.view/projection`, `:156`).

### 7. Object transforms and skins

- `TransformBuffer` (`Bindables/TransformBuffer.cpp:22-27`, `TransformBuffer.h`): `UploadedBuffer` with stride `sizeof(XMMATRIX)` and initial capacity 1024 (`SceneLimits.h:46`), VS slot t0 (`TransformBuffer.cpp:24`, VS `modelTransforms` `VS.hlsl:6-7`, `row_major`).
- `UploadedBuffer` (`UploadedBuffer.cpp:19-31`): one GPU buffer (`m_buffer`) and one upload buffer per frame in flight (`m_uploadBuffers`, indexed by `GetCurrentBufferIndex`, `:72`).
- Partial upload: `TransformBuffer::Update` (`TransformBuffer.cpp:34-78`) copies only `changedIndices` ranges (`BuildRanges` `:80-106`: gap merge <= 16, one range when >= 1/8 changed, one range when > 64 ranges). Growth (`GrowBufferIfNeeded`, `UploadedBuffer.cpp:160-172`) re-uploads everything (`TransformBuffer.cpp:42-43`).
- Source: `Scene::m_transforms` (`Scene.h:320`, `std::vector<XMMATRIX>`), filled by `MeshSystem::CollectChanges` (`Scene.cpp:1025-1031`); `m_changedIndices` (`Scene.h:324`) cleared in `UpdateVisibility` (`Scene.cpp:1132`).
- **Last frame's transform:** not stored anywhere. The CPU vector holds only the current value, the GPU buffer only the current value, and the upload buffer of a frame only the ranges written in that frame. To get the previous value of an instance one needs a new history store (CPU copy before `CollectChanges`, or a second GPU buffer), with the same growth/growth-loss handling. Scene indices are stable for a mesh's lifetime and reused after removal (ARCHITECTURE section "Entities" and `Scene.cpp:859-880`), so history must be reset when an index is reused (inference).
- Skins: `SkinMatrixBuffer` (`SkinBuffers.cpp:10-25`, VS t2 via `{VertexShader, 2}`) and `SkinOffsetBuffer` (`:27-42`, VS t3) use `UploadRanges` (changed ranges only). `SkinMatrixStorage` keeps only `m_matrices` and `m_offsets` (`SkinMatrixStorage.h:45-48`); `Set` overwrites (`Scene.cpp:1041` calls `Set` only when the pose changed). **Last frame's skin matrices are not kept**: the GPU buffer holds only the latest values, and the upload buffer holds only the changed ranges.

### 8. Vertex shaders that write scene depth or colour

| Shader | Moves vertices by | Time/wind | Input registers (space 0 unless noted) |
| --- | --- | --- | --- |
| `VS.hlsl` (VSMain, `:72-159`) | world transform `modelTransforms[...]` (t0), then view and projection from `cameras[cameraTransformIndex]` (b1, b2); skinning if `INPUT_SKINNING` (`:99-125`, t2, t3) | none | t0 transforms, t1 `instanceSceneIndices`, t2 skin matrices, t3 skin offsets, b1 cameras, b2 camera index, b3 `firstInstance`; semantics POSITION, SV_InstanceID, TEXCOORDS, NORMAL, TANGENT, BITANGENT, BLENDINDICES, BLENDWEIGHT |
| `VS_Foliage.hlsl` (`:68-107`) | per-instance rotation (angle), scale by distance and density, wind sway on `position.xz`, `view` then `projection` | `b_time` (from `FoliagePass.cpp:221`, `std::chrono::steady_clock` since construction, seconds): `phase = b_time * b_windSpeed + ...` (`:92-93`) | t0, t1 (space 2) instances and vertices; b1 cameras; b2 foliage constants; SV_VertexID, SV_InstanceID |
| `VS_Water.hlsl` (`:18-33`) | quad from `_corners`, world position from centre and axis; no waves in VS | none in VS (`b_time` is in `waterConstants` but read in PS, `PS_Water.hlsl:43`) | t0 (space 2) water instances (`Water.hlsli:17`); b0 `waterConstants` (`Water.hlsli:20-27`); b1 cameras; SV_VertexID, SV_InstanceID |
| `VS_Decal.hlsl` (`:15-37`) | box faces from `_normals`, `_ups`, `_corners`, transform by `boxToView` (per instance), writes `position = (x*_11, y*_22, 0.5*z, z)` | none | t0 (space 2) decal instances (`Decal.hlsli:17`); b0 `decalConstants` (`Decal.hlsli:20-27`, `_11, _22, _33, _43`, `firstInstance`); no camera buffer |
| `VS_Particle.hlsl` (`:111-133`) | billboards and trail quads from CPU data, `view` and `projection` from `t_frame[0]` | none (CPU simulated) | t0, t1, t2 (space 2) from `Particle.hlsli:39-41`; t3 `t_order`, t4 `t_trailPoints` (space 2, `VS_Particle.hlsl:16-17`); SV_VertexID |
| `VS_ParticleMesh.hlsl` (`:37-59`) | per-particle rotation (CPU `rotation`) and size, `view` and `projection` from `t_frame[0]` | none | t0-t2 (space 2) from `Particle.hlsli`; t3 `t_vertices` (space 2, `:11`); b0 `drawConstants` (`:13-17`); SV_VertexID, SV_InstanceID |
| `VS_Fullscreen.hlsl` (`:8-16`) | none (position passed through) | none | `POSITION`, `TEXCOORDS`, no registers |
| View model | `VS.hlsl` with slot 127 (`ViewModelPass.cpp:45-47`) | none | as `VS.hlsl` |

Which of these read the camera buffer: `VS.hlsl`, `VS_Foliage.hlsl`, `VS_Water.hlsl`. Which read their own copy: particles (`t_frame`, `ParticleRenderData.cpp:224-226`). Which read constants: decals (`b0`).

### 9. Geometry pixel shaders

| Shader | Output | Registers (space 0 unless noted) |
| --- | --- | --- |
| `PS_GBuffer.hlsl`, G-buffer variant (no `FORWARD_LIT`) | `rt0` SV_TARGET0 (diffuse, roughness), `rt1` SV_TARGET1, `rt2` SV_TARGET2 (`:107-112`) | `TEXTURE_ANY`: t0 texture array (`:1-2`), s0 (`:3`), `TEXTURE_ANY`: t0 `SampleTexture` (`:30`); b1 `modelBuffer` (`:6-25`), b2 `textureIds` (`:33`) |
| `PS_GBuffer.hlsl`, `FORWARD_LIT` (transparent and view model) | `color` SV_TARGET (`:98-101`) | same as above, plus `Lighting.hlsli` (`:94-95`): space 1 t0-t4, t5 (point cube, `Lighting.hlsli:87`), s1 comparison (`:92`) |
| `PS_Foliage.hlsl` | `rt0`, `rt1`, `rt2` SV_TARGET0-2 (`:13-18`) | none (no textures, constants or samplers) |
| `PS_Depth.hlsl` (depth draw, from `Mesh.cpp:151`) | depth only | t0 texture array, s0, b2 `textureIds` (`:1-9`) |

Material sampler and texture registers: `t0` array, `s0`, the material constants in `b1`, the texture ids in `b2` (`MaterialBindings.cpp`, `PS_GBuffer.hlsl:33-61`). The C++ side of the sampler is `Material.cpp:28`.

### 10. Samplers

- `StaticSampler` (`Bindables/Sampler.cpp:6-21`): `MipLODBias = 0` (`:14`), `MaxAnisotropy = 16` (`:15`), `MinLOD = 0`, `MaxLOD = FLOAT32_MAX` (`:19-20`). Options: filter, address mode, targets, comparison (`:24-26`). No option for mip bias exists.
- Samplers are **static samplers in the root signature** (`Sampler.cpp:57-60` `AddStaticSampler`; `RootSignature.cpp:324` puts `MipLODBias` into the root signature key). No sampler heap exists: the descriptor heap is CBV_SRV_UAV only (`DescriptorHeap.cpp:134`).
- Material textures: `Material.cpp:28` uses `D3D12_FILTER_MIN_MAG_MIP_POINT` for normal textures and `MIN_MAG_MIP_LINEAR` for render textures. So ordinary material textures are point sampled, with no mip interpolation and no bias.
- Other samplers: linear clamp (`PostProcessPass.cpp:49`, `BloomPass.cpp:156`, `WaterPass.cpp:46`, `DecalPass.cpp:70`); shadow comparison, border (`LightningPass.cpp:39`, `WaterPass.cpp:47`, `ViewModelPass.cpp:18`, `TransparentPass.cpp:17`, `ParticlePass.cpp:24`, `ParticleMeshPass.cpp:37`); `ParticlePass.cpp:23` and `ParticleMeshPass.cpp:36` (wrap, linear).

### 11. Post processing and bloom

- Inputs/outputs: `PostProcessPass` (`PostProcessPass.cpp:9-106`): back buffer as SRV t0 (`:40`, `RG:219`), bloom view t1 (`:48`), `s0` linear clamp (`:49`), constants b0 (`:32`), viewport window-following (`:54`), output swap chain with discard (`RG:219`). `PreDraw/PostDraw` transition the back buffer to shader resource and back (`:78-84`).
- Shader `PS_PostProcess.hlsl`: `t_scene.Load(int3(position.xy, 0))` at SV_POSITION (`:89`), so the back buffer is read one texel per output pixel. Bloom: `SampleLevel(textureCoords)` (`:96`), vignette uses `textureCoords` (`:119`). Output `float4` (`:137`) and optional sRGB (`:126-127`).
- Bloom: `BloomPass` (`BloomPass.cpp:9-201`): prefilter from the back buffer (`:127-132`, texel size = `graphics.GetWidth/Height`, `:132`), downsample levels 1..N (`:134-135`), upsample (`:137-138`), output `m_targets.front()` (`:118-120`, ScaledRT level 1). Exposure: applied in the prefilter (`PS_BloomDownsample.hlsl:24`) and in `PS_PostProcess.hlsl:91`. `PS_BloomUpsample.hlsl:9` declares `b_exposureScale` (use not checked).
- Settings: `PostProcessSettings` (`Scene/PostProcessSettings.h:37`, `exposure` in stops, default 0), UI `Scene/PostProcessInspector.cpp:14`, conversion `Graphics/RenderGraph/PostProcessConstants.h:35` (`exposureScale = 2^clamp(exposure, -20, 20)`). Passed to passes through `scene.GetPostProcess()` in `Update` (`BloomPass.cpp:82-86`, `PostProcessPass.cpp:63-69`, `AmbientOcclusionPass.cpp:76`).
- Bloom and post reads depend on window size: `BloomPass.cpp:130` (level count), `:132` (texel size), `PostProcessPass` `Load` at SV_POSITION (window pixel grid). Bloom levels are ScaledRT (window size at allocation).

### 12. CommandList

- Tracking: every state change goes through `CommandList::SetResourceState(graphics, GraphicsResource*, newState, sub)` (`CommandList.cpp:292-297`): the previous state is read from the resource (`GetResourceState`), a `D3D12_RESOURCE_BARRIER` is recorded (`:313-330`, skipped if equal), and the resource's stored state is set. `SetAllResourcesStates` (`:299-304`) and `SetResourceState(RenderTarget*)` (`:306-311`) do the same. `ID3D12Resource*` overload (`:313`) does not update any stored state.
- Command-list cache: `CommandListState` (`CommandList.h:34-53`) remembers root signature, PSO, root bindables, vertex/index buffer, topology, viewport. `Open` resets it (`CommandList.cpp:121-138`). `SetViewPort` skips the call when the same pointer is bound (`:381-391`, `:89-96`).
- Recording API: `Get()` returns `ID3D12GraphicsCommandList7*` (`CommandList.h:83`, member `pCommandList` `:185`). Helpers: `Draw`, `DrawIndexed`, `Dispatch` (`:167-173`, direct and compute only), `CopyResource` (`:653`), `CopyBufferRegion` (`:592`), `SetRenderTarget` (`:332-346`, `OMSetRenderTargets`), `BeginRenderPass`/`EndRenderPass` (`:206-254`, D3D12 render pass API, used by every pass), `SetDescriptorHeap` (`:415-431`), `SetGraphicsRootSignature`, `SetPipelineState`.
- Compute: `Dispatch` exists (`:167`), `TempComputeCommandList` / `ComputeBindableContainer` (`TempCommandList.h:8-41`). The only compute user is `DepthOfFieldRenderPass` (`RenderPass/Fullscreen/DepthOfFieldRenderPass.cpp:16, 33, 56-58`), which is not added in `RG::Initialize`. So no live compute pass exists.
- UAV: `UnorderedAccessView` for textures (`UnorderedAccessView.cpp:16-41`, typed format `:114+`) and buffers (`:43-70`), descriptors through the shared heap (`DescriptorHeap.cpp:57-63`). Render target and depth textures are created without `ALLOW_UNORDERED_ACCESS` (`RenderTarget.cpp:273`, `DepthStencilView.cpp:136`); only `DepthOfFieldRenderPass.cpp:33` sets that flag. So a UAV on an existing scene target needs a new texture with that flag.
- Recording outside the engine's passes (inference from the code): a library would record on `pipeline.GetGraphicCommandList()->Get()` (`Pipeline.cpp:35-38`). Then (a) the CPU-side resource states are not updated for what it transitions; (b) `CommandListState` is not reset, so the engine's cached root signature, PSO and viewport would be wrong after it changes them; (c) it must not record inside a render pass (`BeginRenderPass` is the D3D12 API, `CommandList.cpp:243-248`); (d) the descriptor heap must be the engine's again after the library (`Renderer.cpp:97` sets it once per frame, `ImguiLayer.cpp:27-34` shows the pattern of switching heaps and restoring the engine heap).

### 13. Device creation and shutdown

- `DeviceResources::InitializeEntryResources` (`DeviceResources.cpp:6-34`, called by `G:25`): debug layer in `_DEBUG` (`:10-17`), factory `CreateDXGIFactory2` (`:19-28`), device `D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_12_0, ...)` (`:30-33`): default adapter, feature level 12_0.
- Adapter: not selected in code; the adapter object is not stored (`DeviceResources.h:15-26`: `GetFactory`, `GetDebugController`, `GetDevice` (`ID3D12Device15`), `GetCommandQueue`, `GetSwapChain`). The LUID is available from the device (`ID3D12Device::GetAdapterLuid`), not used in the code.
- Queue: direct, normal priority (`DeviceResources.cpp:41-49`). Swap chain: `BufferCount = 2`, `FLIP_DISCARD`, format passed in (`:51-71`), window size at creation (`BufferDesc.Width = 0`, `:54-55`).
- Init order in `Graphics::Graphics` (`G:15-71`): `InitializeEntryResources` (`:25`), debug `InfoQueue` (`:27-32`), `InitializeGraphicsResources` (`:34`), swap chain buffers (`:36-52`), back buffer (`:55`), depth (`:59`), fences (`:61-63`), `descriptorHeap`, `constantBufferHeap`, `bufferHeap`, `renderer` (`RenderGraph::Initialize`), `profiler` (`:66-70`).
- ImGui is created later, in `Graphics::FinishInitialization` (`G:191-197`, `:194`), which `Scene::FinishInitialization` calls (`Scene.cpp:340`). `Renderer::Initialize` calls `m_imguiLayer.Initialize` (`Renderer.cpp:21`) before that, and `ImguiLayer::Initialize` reads `graphics.GetImguiManager()` (`ImguiLayer.cpp:15-18`), which is still null then. (Unrelated to upscaling, one line: this is the likely cause of the `ImguiLayer is not initialized` error.)
- Shutdown: `Graphics::~Graphics` calls `WaitForGPU()` (`G:73-76`), which waits only the fence of the current frame (`G:173-176`). `WaitForSubmittedFrames` (`G:178-182`) waits all of them. Member destruction is in reverse declaration order: `deviceResources` is the first member (`Graphics.h:84`), so it is destroyed last among the members. Things declared after it (`m_imguiManager`, fences, back buffer, depth, `Graphics.h:98-103`) are destroyed before the device.
- Resize hook point: `Graphics::Resize` (`G:199-235`); `WaitForGPU` on all fences first (`:205-207`).

### 14. Runtime DLLs and the steam-audio overlay port

- Props: `TeleiosEngine.props` imports `TeleiosEngine.Common.props` (`:8`), sets `VcpkgEnableManifest`, `VcpkgManifestRoot` and `VcpkgInstalledDir` (`:13-18`), links d3d12.lib, dxgi.lib, ws2_32.lib, iphlpapi.lib, bcrypt.lib (`:19-34`). Target `CopyTeleiosEngineRuntime` (`:36-44`, `AfterTargets="Build"`, only when `OutDir` differs from the engine's `Build/<Config>`) copies `ThirdParty/agilitysdk/bin/x64/D3D12Core.dll` and `d3d12SDKLayers.dll` to `$(OutDir)D3D12` and all `Src/Shaders/*.hlsl(i)` to `$(OutDir)Shaders`.
- Users: `Sandbox/Sandbox.vcxproj:38`, `Tests/Tests.vcxproj:38`, `Examples/MinimalApplication/MinimalApplication.vcxproj:39` (`..\..\TeleiosEngine.props`). Engine project: `Teleios Engine.vcxproj:98` (`VcpkgEnableManifest`), `:997` and `:1004` (`CopyFileToFolders` for the agility DLLs).
- Other vcpkg DLLs (imgui, assimp, PhysX, phonon, DirectXTex, mysofa, ...): not copied by these props. The application's build output has them beside the executable, with `Bin/vcpkg.applocal.log` (e.g. `Examples/MinimalApplication/Build/Debug/*.dll`, `Build/Debug/Bin/vcpkg.applocal.log`). This is the vcpkg MSBuild integration, inferred from that output; the props do not name them.
- Overlay: `vcpkg-configuration.json:2` `"overlay-ports": [ "VcpkgPorts" ]`. Root `vcpkg.json` lists `steam-audio` (`:18`), `imgui` (`:7`), `directxtex` (`:12`), `kubazip` (`:25`).
- `VcpkgPorts/steam-audio/`:
  - `vcpkg.json`: name `steam-audio`, version 4.8.1, `supports: !uwp`, dependencies flatbuffers (host), libmysofa, pffft, vcpkg-cmake and vcpkg-cmake-config (host) (`:1-25`)
  - `portfile.cmake`: `vcpkg_from_github` (ValveSoftware/steam-audio, `REF v${VERSION}`, SHA512, `:5-18`); `PATCHES` list (`:11-17`): `use-vcpkg-deps`, `fix-arm64-windows`, `fix-misaligned-load`, `fixed-random-seed`, `fix-panning-ramp`, `fix-symmetric-hrtf` (each with a `# Teleios:` comment); `vcpkg_cmake_configure` on `core/` with `STEAMAUDIO_*` options (`:40-58`); `vcpkg_cmake_install`, `vcpkg_copy_pdbs`, `vcpkg_fixup_pkgconfig`, `vcpkg_cmake_config_fixup` (`:60-63`); removal of debug include and docs (`:66-71`); `usage` file (`:73`); `vcpkg_install_copyright` (`:74-79`)
  - `usage`, the six `*.patch` files, `.gitattributes` (in `VcpkgPorts/`)
  - Patch names match the `ARCHITECTURE.md` section "Audio" list (misaligned load, random seed, panning ramp, symmetric HRTF) plus two that the doc does not mention (`fix-arm64-windows`, `use-vcpkg-deps`).

### 15. GPUProfiler step count

- Limit: `GPUProfiler::maxSteps = 32` (`Graphics/Profiler/GPUProfiler.h:16`), `queriesPerFrame = 2 + 2 * maxSteps` (`:47`), throw when exceeded (`GPUProfiler.cpp:47`).
- Steps per frame now:
  - "Uploads and copies": `Graphics.cpp:116`, ended by `Renderer.cpp:95`
  - one step per pass in `RenderGraph::Execute` (`RG:298-304`): 19 passes (list in Q2)
  - "Render textures" (`RenderTextureViews.cpp:202`), only when render texture views exist
- Total: 20 without render textures, 21 with them. Headroom: 11 or 12 steps.

## Findings

Confirmed by reading the code: the items cited with `path:line` above.

Key facts for the design (confirmed):
- The window size is baked into 19 passes through `ViewPort::GetResource(graphics)`, `GetBackBuffer()` and `GetDepthStencil()`, and the window viewport is re-read on every bind (`ViewPort.cpp:54-57`).
- The scene colour (R16G16B16A16F) and depth (D24, `DepthStencilView.cpp:133-136`) are window size. The G-buffer is 8-bit R8G8B8A8 at the swap chain format (`RG:52`).
- PostProcess reads the back buffer by exact pixel (`PS_PostProcess.hlsl:89`, `Load(position.xy)`). Passes after it (GUI) draw to the swap chain.
- ViewModelPass has its own window-size depth (`ViewModelPass.cpp:38`), independent of the main depth.
- No motion vector, jitter, TAA or upscaler code exists in the rendering code. The matches for "jitter" in the repo are networking (`Src/Networking/Socket/UdpTransport.cpp`, `Src/Networking/NetworkTypes.h`), not rendering.
- Descriptor writes: SRVs and UAVs are written to both the master and the visible heap (`DescriptorHeap.cpp:49-63`).
- Samplers are static (root signature), no mip bias (`Sampler.cpp:14`), materials are point sampled (`Material.cpp:28`).

## Inferred

- Jitter outcome table in Q5: follows from the register and element reads listed there. The "usual" D3D jitter location (`_31`, `_32`) is inferred from the row-vector convention used by `mul(float4(position,1), matrix)` in `VS.hlsl:156`.
- Every frame's visibility re-test when jitter changes `camera.frustum`: inferred from `Scene.cpp:1142` (`!view.valid || view.frustum != frustum`).
- Motion vectors need a history store for transforms, skins, and the view-projection. Inferred from the partial upload and the single current-value buffers (Q7).
- Library recording problems in Q12 (CPU state, cache, render pass, heap): inferred from `CommandList.cpp:292-297`, `:121-138`, `:206-248`, `ImguiLayer.cpp:27-34`.
- Shutdown order in Q13: inferred from `Graphics.h:84-103` member order and `G:73-76`, `G:173-176`.
- DLL copying by vcpkg applocal: inferred from build output under `Examples/MinimalApplication/Build/`.

## Unknown

- Whether DLSS (or any upscaler) accepts the D24 typeless depth SRV (`Texture.cpp:261-262`), or what depth format it needs. Not checked against any SDK documentation here.
- Whether the material shaders in `ViewModelPass` use the G-buffer or forward variant for every material: depends on the material (`Material.cpp:194-209`), not every combination was read.
- `PS_BloomUpsample.hlsl` use of `b_exposureScale` (declared at `:9`, not checked).
- Whether `Lighting.hlsli` reads depth or position data beyond the lines read here.
- The exact jitter convention a given upscaler expects (not researched; no external documentation read).
- Whether `GBufferPass`'s `Equal` test writes depth in practice (default `DepthWriteMask::All` at `DepthStencilState.h:91` is used, so it does; the value is identical).
