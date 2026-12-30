# Milestone 1 Remainder & Shadow Mapping Acne Fix

- **Status:** done
- **Date:** 2026-12-30

## Summary

Fixed shadow mapping acne on point-light cubemap shadows and completed the remaining Milestone 1 items from [ROADMAP.md](../../ROADMAP.md):
1. Shadow mapping acne fix (`PS_Lightning.hlsl`, `RasterizerState.cpp`, `ShaderResourceView.cpp`)
2. `DescriptorHeap::Update` growth bug repair + dedicated ImGui SRV heap
3. Window resize handling (`Window`, `Graphics::Resize`, `RenderGraph::OnResize`, dynamic `ViewPort`, camera aspect ratio)
4. Timers (`TimerScheduler`, `Scene::DestroyAfter`) and C++23 coroutines (`Coroutine`, `CoroutineScheduler`) wired identically into `Application` and `HeadlessApplication`

## Key Changes

### Shadow Mapping Acne Fix
- `Src/Shaders/PS_Lightning.hlsl`:
  - Replaced non-linear depth compare (`CalculateLightDepth` / `FLT_EPSILON`) with linearized metre depth comparison (`LinearizeLightDepth`) and camera-distance-aware bias.
  - Switched `SampleShadowMap` to `SampleLevel(s_sampler, sampleDir, 0)` to avoid mip/anisotropic smearing across discontinuities and cubemap seams.
  - Added dynamic `t_shadowMap.GetDimensions` texel-scaled world-space normal offset (`max(0.004f, texelSize * (1.5f * (1.0f - NdotL) + 0.5f))`).
  - Precomputed `worldPos`/`worldNormal` and skipped `NdotL <= 0.0f` before `GetOcclusion`.
- `Src/Graphics/Bindables/RasterizerState.cpp`: moderated shadow bias to `DepthBias = 20`, `DepthBiasClamp = 0.002f`, `SlopeScaledDepthBias = 1.5f`.
- `Src/Graphics/Bindables/ShaderResourceView.cpp`: fixed `D3D12_SRV_DIMENSION_TEXTURECUBE` branch to populate `srvDesc.TextureCube` instead of `srvDesc.Texture2DArray`.

### DescriptorHeap Growth & ImGui Heap Decoupling
- Added pure CPU slot allocator `Src/Graphics/Core/DescriptorAllocator.h` (bounds checking, LIFO free list, double-free validation, reservation tracking, geometric growth calculation, live-range coalescing).
- Updated `Src/Graphics/Core/DescriptorHeap.{h,cpp}`:
  - Uses `DescriptorAllocator`.
  - Points `descriptorCpuHandle` to CPU-only `pMasterHeap`.
  - Added `CreateShaderResourceView` / `CreateUnorderedAccessView` writing to `pMasterHeap` and syncing `pDescriptorHeap`.
  - Fixed `Update()` to copy live contiguous ranges `pOldMasterHeap -> pMasterHeap -> pDescriptorHeap` and retire old heaps (previously retired the newly created heaps).
- Updated engine descriptor writers: `ConstantBuffer.cpp`, `ShaderResourceView.cpp`, `Texture.cpp`, `UnorderedAccessView.cpp`.
- Added `DescriptorHeap::Update` calls during `Graphics::FinishInitialization` and `Scene::FinishInitialization`.
- Guarded `FrameResourceDeleter::Update` fence underflow and added `FrameResourceDeleter::Clear()`.
- Added `CommandList::SetDescriptorHeap(Graphics&, ID3D12DescriptorHeap*)` overload.
- Gave `ImguiManager` a dedicated 64-slot shader-visible SRV descriptor heap backed by `DescriptorAllocator`; `ImguiLayer::Draw` binds it around `ImGui_ImplDX12_RenderDrawData` and restores the engine heap afterwards.
- Added `Tests/Src/DescriptorAllocatorTests.cpp`.

### Window Resize Handling
- `Src/System/Window.{h,cpp}`: switched window style to `WS_OVERLAPPEDWINDOW`, fixed `WM_SIZE` (`LOWORD`/`HIWORD`, restore-from-minimize handling, safe non-throwing `ClipCursor`), added `IsMinimized()` and `ConsumeResize(...)`.
- `Src/Graphics/Bindables/RenderTarget.{h,cpp}`: added `SwapChainRenderTarget::ReleaseBuffers`/`Resize` and `BackBufferRenderTarget::Resize`.
- `Src/Graphics/Bindables/DepthStencilView.{h,cpp}`: added `DepthStencilViewMultiResource::Resize` (shadow cube stays at startup resolution).
- `Src/Graphics/Bindables/ShaderResourceView.{h,cpp}`: added `ShaderResourceViewMultiResource::Refresh` overloads updating existing descriptors in place.
- `Src/Graphics/Bindables/ViewPort.{h,cpp}`: window-matching viewports (`dimensions == {0, 0}`) update dynamically on bind; `Pipeline::BeginRender` no longer caches a `static ViewPort`.
- `Src/Graphics/RenderGraph/RenderPass/RenderPass.{h,cpp}`, `FullscreenPlaceholderPass.{h,cpp}`, `RenderGraph.{h,cpp}`, `Renderer.{h,cpp}`: added `OnResize(Graphics&)` and promoted G-buffer targets/SRVs to members.
- `Src/Graphics/Core/Graphics.{h,cpp}`: added `WaitForAllFrames()` (also called from `~Graphics()`) and `Resize(width, height)`.
- `Src/Scene/Components/CameraComponent.h` & `Src/Scene/Scene.{h,cpp}`: added `matchViewportAspect = true` and `Scene::OnResize(width, height)`.
- `Src/Application.cpp`: skips frames/sleeps while minimized and applies pending resizes before `BeginFrame`.

### Timers & C++23 Coroutines
- Added `Src/Scene/TimerScheduler.{h,cpp}` (`TimerHandle`, `SetTimeout`, `SetInterval`, scaled vs realtime, entity ownership, deferred additions during tick, `Cancel`/`CancelAll`).
- Added `Src/Scene/Coroutine.h` (move-only C++23 `Coroutine`, `WaitForNextFrame`, `WaitForSeconds`, `WaitForSecondsRealtime`, `WaitForFixedUpdate`, `WaitForEndOfFrame`, `WaitUntil`, `WaitWhile`, nested `co_await Child()`, exception propagation).
- Added `Src/Scene/CoroutineScheduler.{h,cpp}` (`CoroutineHandle`, synchronous prefix, deepest-leaf driving, `isExecuting` safety guard against self-stop destruction).
- Wired into `Scene.{h,cpp}` (including `SetTimeScale`, `DestroyAfter`, auto-cancel on `Scene::DestroyEntity`), `Application.cpp`, and `HeadlessApplication.cpp` in identical stage order.
- Added `Tests/Src/TimerCoroutineTests.cpp` (registered alongside `DescriptorAllocatorTests.cpp` and new engine files in `.vcxproj` / `.vcxproj.filters`).

## Verification

- **Shader compile:** `dxc.exe -T ps_6_9 -E PSMain -D NUM_POINTLIGHTS=1 -WX Src\Shaders\PS_Lightning.hlsl` -> exit code 0, zero warnings/errors.
- **Debug|x64 build (`/t:Build`, `v145`):** exit code 0, zero warnings in new files.
- **Release|x64 clean rebuild (`/t:Rebuild`, `v145`):** exit code 0.
- **Release `Tests.exe`:** **141/141** test cases passed (**29,209/29,209** assertions).
- **Debug `Tests.exe`:**
  - Non-audio suites (`-tse="Audio,AudioBalance"`): **65/65** passed (**8,113/8,113** assertions).
  - Audio suites (`-ts="Audio,AudioBalance"`): **73/73** passed when run from repo root; the 3 file-loading tests require cwd `Build\Debug` and passed when re-run there (**3/3**, **107/107** assertions) — **141/141** total.
- **Style check:** All 48 new/modified source files and updated docs use CRLF line endings; zero `using namespace` declarations; XML validation passed on all 4 `.vcxproj`/`.filters` files; `<PlatformToolset>v143</PlatformToolset>` unchanged.
- **Not checked:** Visual GUI verification of shadow acne removal, interactive window resizing, and ImGui rendering inside `Sandbox.exe` requires launching the desktop window.
