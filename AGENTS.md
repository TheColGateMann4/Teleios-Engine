# AGENTS.md — Teleios Engine Engineering & Coding Guidelines

This document describes the architecture, engineering practices, code style, naming conventions, and commenting guidelines for contributing to **Teleios Engine** (a DirectX 12 C++23 rendering engine).

> **Read [ARCHITECTURE.md](ARCHITECTURE.md) and [CODE_STYLE.md](CODE_STYLE.md) first.** They were checked against the source; where this file differs, they win. Agent roles, workflow and saved research are described in [.ai/README.md](.ai/README.md).

Follow these conventions when writing or modifying code so changes match the repository's design and recent refactors (PRs #3–#12).

---

## 1. Environment, Build & Project Setup

- **Platform / Toolchain**: Windows, Visual Studio 2022+ (`v143`), primary targets **`Debug|x64`** and **`Release|x64`**. (`Win32` configs are legacy defaults and not actively maintained.)
- **Language Standard**: `stdcpplatest` / `stdclatest` (C++23 features such as `std::move_only_function` and `consteval` are used). `Src/.clangd` also uses `-std=c++23`.
- **Compiler Flags (`x64`)**:
  - `WarningLevel`: **`EnableAllWarnings`**
  - `ConformanceMode`: `true`
  - `SDLCheck`: `true`
  - `CharacterSet`: `MultiByte`
  - `/external:W0` with `TreatAngleIncludeAsExternal=true` (keep external headers in `<...>` so third-party warnings stay muted).
- **Dependencies**: Managed via `vcpkg.json` (manifest mode): `assimp`, `imgui` (`freetype-svg`, `win32-binding`, `dx12-binding`), `directxtk12`, `directxtex` (`dx12`), `directx-dxc`, `winpixevent`.
- **DirectX 12 Agility SDK**: Vendored in `ThirdParty/agilitysdk/include` and exported from `Src/Graphics/Core/Graphics.cpp` (`D3D12SDKVersion = D3D12_PREVIEW_SDK_VERSION`, `D3D12SDKPath = ".\\D3D12\\"`). **Windows Developer Mode must be enabled** to run with the preview SDK.
- **Assets**: Plain files in git, without LFS. On `Release|x64`, a post-build step copies `Assets/` into `$(OutDir)Assets` via `robocopy`.
- **Adding New Files**: Always register new `.cpp`, `.h`, and `.hlsl` files in **`Teleios Engine.vcxproj`** and **`Teleios Engine.vcxproj.filters`**. There is no CMake/glob build.
- **Debug vs Release Asset/Shader Paths**:
  - `_DEBUG` runs from `Build/Debug/`, so runtime paths use `../../` (e.g., `../../Src/Shaders/`, `../../Assets/...`).
  - `Release` runs alongside copied assets/shaders, so paths are relative without `../../` (e.g., `Shaders/`, `Assets/...`).
  - Follow the existing `#ifdef _DEBUG` pattern in `Src/Graphics/Bindables/Shader.cpp`, `Src/Graphics/Bindables/Texture.cpp`, and `Src/Scene/ModelImporter.cpp`.

---

## 2. Repository Architecture

```text
Src/
├─ Application.{h,cpp}   # Base class: main loop and hooks. WinMain and the test scene are in Sandbox/Src/
├─ Physics/   # PhysicsWorld, a wrapper around NVIDIA PhysX
├─ System/                                # Window, Input, Time
├─ Error/                                 # Exception hierarchy, InfoQueue, D3D12 MessageMap
├─ Includes/                              # CppIncludes, DirectXIncludes, WRLNoWarnings, BindablesInclude
├─ Macros/                                # ErrorMacros, KeyMacros
├─ Shaders/                               # HLSL sources + TargetShaders.h enums
├─ Scene/                                 # Scene, SceneObject, Material, Mesh, ModelImporter, ObjectTransform, RenderTechnique
│  └─ Objects/                            # Camera, ShadowCamera, PointLight, Model, Cube, Sphere
└─ Graphics/
   ├─ Core/                               # Graphics, DeviceResources, Renderer, Pipeline, CommandList, TempCommandList,
   │                                      # DescriptorHeap, ConstantBufferHeap, GraphicsBufferAllocatorManager,
   │                                      # RootSignature, RootSignatureLayout, PipelineState, ResourceList,
   │                                      # FrameResourceDeleter, Fence, BindableContainer, OcclusionPrimitives, Pix
   ├─ Resources/                          # GraphicsResource, GraphicsBuffer, GraphicsBufferSuballocator, GraphicsTexture, QueryHeap
   ├─ Bindables/                          # Bindable mixin hierarchy & concrete GPU/PSO/RS state wrappers
   ├─ Data/                               # DynamicConstantBuffer, DynamicVertex
   ├─ Imgui/                              # ImguiLayer, ImguiManager
   ├─ Profiler/                           # Profiler, CPUProfiler, GPUProfiler
   └─ RenderGraph/
      ├─ RenderGraph / RenderManager
      ├─ RenderJob/                       # RenderJob, GraphicsRenderJob, RenderGraphicsGeometryJob, RenderGraphicsFullscreenJob
      ├─ RenderPass/                      # RenderPass, GuiPass
      │  ├─ Fullscreen/                   # FullscreenPass, LightningPass, SkyboxPass, DepthOfFieldRenderPass, FogRenderPass, FullscreenPlaceholderPass
      │  └─ Geometry/                     # GeometryPass, PreDepthPass, ShadowPass, GBufferPass, EmissivePass, VisibleDebugPass, OccludedDebugPass
      └─ Steps/                           # RenderStep, RenderGraphicsStep, RenderGraphicsGeometryStep, RenderGraphicsFullscreenStep
```

### Core Engineering Patterns

1. **Explicit `Graphics& graphics` Context**
   - Pass `Graphics& graphics` as the first parameter to engine methods that touch the device, heaps, allocators, frame index, or command lists. Avoid global singletons for graphics state.
   - Use raw non-owning pointers (`CommandList*`, `Camera*`, `SceneObject*`, `Pipeline*`) when referencing objects whose lifetime is owned elsewhere; use `std::shared_ptr` for shared/cached resources and `std::unique_ptr` for exclusive ownership.

2. **Flyweight Resource Caching via `ResourceList`**
   - Immutable/shareable bindables and pipeline objects (`Shader`, `Texture`, `BlendState`, `DepthStencilState`, `RasterizerState`, `StaticSampler`, `ViewPort`, `PrimitiveTechnology`, `RootSignature`, `GraphicsPipelineState`, `DescriptorHeapBindable`) are acquired through `ResourceList::GetResource<T>(...)`.
   - Each cacheable class exposes:
     ```cpp
     static std::shared_ptr<MyType> GetResource(Graphics& graphics, ...);
     static std::string GetIdentifier(...);
     ```
   - Call `ResourceList::ClearUnusedResources(graphics)` rather than manually deleting cached entries; it hands off resources with `use_count() == 1` to `FrameResourceDeleter`.

3. **Bindable Mixin Hierarchy & `BindableContainer`**
   - Inherit from `Bindable` plus the applicable capability interfaces (which virtually inherit `UpdatableBindable`):
     - `CommandListBindable` — binds state/buffers directly to the command list.
     - `PipelineStateBindable` — contributes to `GraphicsPipelineStateParams` / `ComputePipelineStateParams`.
     - `RootSignatureBindable` — declares a root parameter and binds it at draw time via `RootSignatureLayout`.
     - `DescriptorBindable` — allocates a slot in the global shader-visible `DescriptorHeap`.
   - When adding a new bindable type, add an entry to `BindableType` in `Src/Graphics/Bindables/BindableTypes.h` (and include its header in `Src/Includes/BindablesInclude.h` if widely used).
   - Call `SetUpdated()` on `UpdatableBindable` derivatives when state changes so `BindableContainer` revision tracking stays accurate. Jobs do not currently rebuild from it: nothing calls `RenderGraphicsGeometryJob::Update`.

4. **Options Objects for Pipeline States**
   - Prefer typed options classes with default member initializers, getters/setters, and `GetIdentifier() const` (see `DepthStencilStateOptions`, `BlendStateOptions`, `ObjectRasterizerStateOptions`) instead of raw DX12 desc structs or long parameter lists.
   - Because `GetResource` accepts `const Options&`, temporaries can be passed inline (`BlendState::GetResource(graphics, {})`).

5. **Bindless Descriptor Heap & Dynamic Reallocation**
   - Textures and bindless resources live in the single global `DescriptorHeap` (`t_textures[] : register(t0)` in HLSL).
   - Call `graphics.GetDescriptorHeap().RequestMoreSpace()` when constructing a resource that will allocate descriptors later; the heap tracks `m_pendingGrowth` and is meant to reallocate via `Update(graphics)`, but growth is currently broken (see "Known limits and traps" in ARCHITECTURE.md). Stay under 4096 descriptors.
   - Per-object/per-material texture indices are passed via `RootSignatureConstants` (root constants) rather than rebinding descriptor tables.

6. **Suballocated Buffers & Strongly Typed Indices**
   - Use `ConstantBufferHeap` and `BufferHeap` (backed by `GraphicsBufferSuballocator`) for GPU buffers; never hardcode frames-in-flight — always query `graphics.GetBufferCount()` and `graphics.GetCurrentBufferIndex()`.
   - Use the strongly typed handles `DynamicBufferIndex`, `StaticBufferIndex`, and `TempBufferIndex` (`BufferIndex<Tag>`).
   - `CachedConstantBuffer` takes `frequentlyUpdated` (`true` -> dynamic heap, `false` -> static heap). Space is reserved per frame in flight, but only the first copy is used; uploads are ordered copies on the command list.

7. **Deferred GPU Resource Deletion**
   - **Never** destroy or overwrite an in-flight `ID3D12Resource`, descriptor heap, or buffer while the GPU may still reference it. Move it into:
     ```cpp
     graphics.GetFrameResourceDeleter()->DeleteResource(graphics, std::move(resource));
     ```
   - Resources are keyed by `(frameIndex, fenceValue)` and released automatically once the fence passes.

8. **RenderGraph, Passes, Jobs, and Steps**
   - `RenderGraph::Initialize(graphics)` defines pass order, render targets, depth-stencil views, and load/store operations (`ResourceDataOperation::keep`, `clear`, `discard`).
   - **Geometry passes** inherit `GeometryPass` and return a `RenderJob::JobType` from `GetWantedJob()`. Scene objects emit `RenderGraphicsGeometryStep`s wrapped in `RenderGraphicsGeometryJob`.
   - **Fullscreen passes** inherit `FullscreenPass`:
     - Override `Initialize(graphics, scene)` to populate `m_step` with shaders, states, and `m_bindables`.
     - **Do not override `InitializePassResources(...)`** — `FullscreenPass` owns job creation and step initialization.
     - Override `InitializeFullscreenResources(graphics, pipeline, scene)` for post-descriptor setup (e.g., reading `GetOffsetInDescriptor()` into `RootSignatureConstants`).
     - Override `Update(graphics, pipeline, scene)` for per-frame updates (e.g., camera matrices).
   - Prefer placing pass-defined state (blend, depth-stencil, viewport, rasterizer) on the pass rather than inside scene objects.

9. **Dynamic Constant Buffers (`DynamicConstantBuffer`)**
   - Define shader buffer layouts with `DynamicConstantBuffer::Layout` and populate `DynamicConstantBuffer::Data`.
   - Use `LayoutType::normal` (256-byte aligned, default for CBVs), `LayoutType::partial` (16-byte aligned), or `LayoutType::data` (no trailing padding — **required** for `RootSignatureConstants`).
   - Optional ImGui metadata structs (`ImguiFloatData`, `ImguiIntData`, `ImguiUintData`, `ImguiColorData`) integrate directly with the inspector UI.

---

## 3. Code Style & Formatting

### Whitespace, Braces & Line Endings
- **C++**: **Tabs** for indentation, **CRLF** (`\r\n`) line endings.
- **HLSL**: **4 spaces** for indentation, **CRLF** line endings.
- **Brace Style**: **Allman** — opening `{` on its own line for classes, structs, enums, functions, control blocks, and scoping blocks.
- **Single-Statement Control Blocks**: Omitting braces for a single-line `if` / `for` body is idiomatic in this codebase when concise. Keep braces for multi-line bodies or nested blocks where clarity benefits.
- **Scoped Setup Blocks**: Inside longer functions/constructors (e.g., `Graphics::Graphics`, `SkyboxPass::SkyboxPass`, `RenderGraph::Initialize`), anonymous `{ ... }` blocks are commonly used to group logical setup steps and limit the scope of temporary variables (`layout`, `bufferData`, descriptors).
- **Trailing Newlines**: Match the surrounding file.

### Headers & Includes
- Always use **`#pragma once`** (never `#ifndef` include guards).
- Prefer **forward declarations** in headers (`class Graphics;`, `class CommandList;`, `class Pipeline;`) to keep compile times low and avoid circular dependencies.
- Include order:
  1. In `.cpp` files: the matching header first (`#include "MyClass.h"`).
  2. Engine umbrella/global headers (`Includes/CppIncludes.h`, `Includes/DirectXIncludes.h`, `Includes/WRLNoWarnings.h`, `Includes/BindablesInclude.h`).
  3. Specific project headers using **`Src/`-rooted paths with forward slashes** (e.g., `"Graphics/Core/Graphics.h"`, `"Macros/ErrorMacros.h"`), or sibling-relative when in the same directory.
  4. External/library headers with **angle brackets** (`<DirectXTex.h>`, `<wrl.h>`, `<pix3.h>`) so `/external:W0` suppresses third-party warnings.
- **Never write `using namespace ...;`** (there are zero occurrences in the repo). Always qualify `std::`, `DirectX::`, `Microsoft::WRL::`, etc.
- Always include `<wrl.h>` via `"Includes/WRLNoWarnings.h"` (handles warning `C4265`).
- `CppIncludes.h` strips unused Win32 headers and `#undef`s conflicting Windows macros (`AddJob`, `UpdateResource`, `LoadImage`, `min`, `max`). Do not re-include `<windows.h>` raw before it.

### Class Layout
- Group declarations into repeated access-specifier sections by responsibility, optionally with a short trailing section comment:
  ```cpp
  class ExamplePass : public FullscreenPass
  {
  public:
  	ExamplePass(Graphics& graphics);
  	virtual ~ExamplePass() = default;

  public: // Lifecycle
  	virtual void Initialize(Graphics& graphics, Scene& scene) override;
  	virtual void InitializeFullscreenResources(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;
  	virtual void Update(Graphics& graphics, Pipeline& pipeline, Scene& scene) override;

  private:
  	void UpdateConstants(Graphics& graphics);

  private:
  	std::shared_ptr<Texture> m_texture;
  	RootSignatureConstants* m_pTextureIndexConstants = nullptr;
  };
  ```
- Constructor member-initializer lists place `:` on its own indented line, followed by one member per line:
  ```cpp
  MyClass::MyClass(Graphics& graphics, const char* name)
  	:
  	BaseClass(graphics),
  	m_name(name)
  {
  }
  ```
- **Special Member Functions**:
  - Mark virtual destructors `virtual ~MyClass() = default;`.
  - Mark overridden virtual methods with **both** `virtual` and `override` (`virtual void Execute(...) const override;`) — this is the consistent repository style.
  - Explicitly `= delete` copy constructors/assignment on non-copyable engine managers and GPU wrappers; mark move constructors/assignment `noexcept = default` where appropriate.
  - Use `static constexpr` for compile-time constants and small pure helpers; use `consteval` for guaranteed compile-time helpers (e.g., `GetNewElementSize`).
  - Use `noexcept` on trivial getters/callbacks where appropriate (e.g., `GetWidth() const noexcept`, `MessageHub(...) noexcept`).
- **Avoid Warning Silencing Hacks**: Because `EnableAllWarnings` is active:
  - Only global warning suppressions that affect the whole codebase belong in `CppIncludes.h` (`4626`, `4820`, `4100`) or narrowly around external headers (as in `WRLNoWarnings.h` for `4265`).
  - Do not scatter `#pragma warning(disable:...)` in regular source files.

---

## 4. Naming Conventions

| Construct | Convention | Examples |
| --- | --- | --- |
| Files (`.h` / `.cpp`) | `PascalCase`, matching primary class name | `DescriptorHeap.h`, `SkyboxPass.cpp`, `GraphicsBufferSuballocator.h` |
| Classes / Structs | `PascalCase` | `RenderGraph`, `BufferAllocatorChunk`, `DepthStencilStateOptions` |
| Interfaces (nested/abstract) | `PascalCase` (occasionally `I`-prefixed) | `ICopyCall`, `BufferAllocatorUpdateListener`, `CommandListBindable` |
| Methods / Functions | `PascalCase` | `InitializeFullscreenResources`, `GetDescriptorHeap`, `UpdateViewMatrix` |
| Member variables | `m_camelCase` | `m_renderPasses`, `m_nextHandleIndex`, `m_initialized` |
| Non-owning raw pointers (members) | `m_pCamelCase` (preferred in newer code) or `m_camelCase` | `m_pInverseMatriesBuffer`, `m_pCameraBuffer`, `m_pResource` |
| `ComPtr` / legacy raw members | `pPascalCase` or `m_pPascalCase` | `pFactory`, `pDevice`, `pDescriptorHeap`, `m_pCommandAllocators` |
| Owned value subsystem members | `camelCase` (no `m_`, seen in `Application`/`Graphics`) | `deviceResources`, `descriptorHeap`, `renderer`, `profiler`, `window`, `scene` |
| Local variables / parameters | `camelCase` | `commandList`, `bufferIndex`, `depthStencilStateOptions` |
| Constructor params colliding with fields | trailing `_` (newer) or leading `_` (older) | `size_`, `allocator_` or `_frameIndex`, `_dst` |
| Global/file constants | `UPPER_SNAKE_CASE` macros or `static constexpr` | `ADDITIONAL_DESCRIPTOR_HEAP_SIZE`, `USED_SHADER_MODEL`, `_pi` |
| Scoped `enum class` (newer code) | `PascalCase` enum & values | `ShaderType::PixelShader`, `ComparisonFunction::Equal`, `BufferType::Static` |
| Scoped `enum class` (older bindables) | `snake_case` values with type prefix | `BindableType::bindable_texture`, `TextureType::texture_albedo`, `DescriptorType::descriptor_SRV` |
| Macros | `UPPER_SNAKE_CASE` | `THROW_ERROR`, `THROW_INTERNAL_ERROR_IF`, `START_CPU_EVENT`, `ENABLE_IF` |
| HLSL files | `<StagePrefix>_<Name>.hlsl` | `VS.hlsl`, `VS_Fullscreen.hlsl`, `PS_GBuffer.hlsl`, `PS_Skybox.hlsl`, `CS_MipMapGeneration.hlsl` |
| HLSL entry points | `VSMain` / `PSMain` / `CSMain` / `HSMain` / `DSMain` / `GSMain` | Defaulted by `GetDefaultEntryPointName` in `Shader.cpp` |
| HLSL resource variables | register-letter prefix + `camelCase` | `t_textures[]`, `s_sampler`, `b_inverseProjection`, `b_diffuseTextureID` |
| HLSL permutation macros | `UPPER_SNAKE_CASE` | `TEXTURE_ANY`, `TEXTURE_DIFFUSE`, `METALNESS_PIPELINE`, `INPUT_NORMAL` |
| `DynamicConstantBuffer` field names | `camelCase` string keys | `"inverseProjection"`, `"skyboxTextureIndex"` |

When adding new enums, prefer `PascalCase` `enum class` values unless extending an existing prefixed enum (e.g., `BindableType` or `TextureType`), in which case **match the existing enum's naming style**.

---

## 5. Comments & Documentation Style

This codebase uses clean, pragmatic, **inline-focused** comments — not verbose Doxygen blocks. Across all 195 C++ files there are **zero** `///` or `/**` Doxygen comments.

### Rules for Writing Comments
1. **Explain *why*, invariants, and non-obvious constraints — not *what* the code does.**
   - Good: `// transpose() since matrices on gpu have to be transposed`
   - Good: `// do not override, it creates a job and initializes step`
   - Good: `// data has to have finished layout with 'data' type since it is padding-less`
   - Good: `// VK_OEM_3 in US standard keyboard is \`~ key`
   - Good: `// non static resources - on shared memory; size multiplied by n frames-in-flight`
   - Avoid: `// increments index by 1` or auto-generated `/** @brief Gets the width. @return The width. */`
2. **Use `//` single-line comments** for method/member notes, inline explanations, and `public:` section labels (`public: // Execution`, `public: // At runtime`, `public: // RenderTargets and DepthStencilViews`).
3. **Keep comment tone concise and direct** (short lowercase phrases are standard in this repo).
4. **Use `/* ... */` block comments only as centered major section headers** in long `.cpp` files (e.g., separating constructors/subsystems as in `Shader.cpp` and `RenderTarget.cpp`). Do not use them for API docstrings.
5. **Use `// TODO: ...`** for known incomplete work or planned refactors (never silently leave broken stubs without either throwing via `THROW_INTERNAL_ERROR` or noting a `TODO`).
6. **Document channel packing and register contracts in HLSL** above structs/outputs, e.g.:
   ```hlsl
   // rt0 RGB: diffuse, A: roughness
   // rt1 RGB: reflectivity, A: metalness
   // rt2 RGB: normal A: flags
   ```
7. **Do not leave dead commented-out code** in new contributions (existing commented scene setups in `Sandbox/Src/SandboxApplication.cpp` are for manual local toggling only).
8. **Document intentional warning suppressions** with a brief comment directly above `#pragma warning(disable:...)`.

---

## 6. Error Handling & Profiling

### Error Macros (`Src/Macros/ErrorMacros.h`)
All engine errors throw exceptions deriving from `ErrorHandler::Exception`, caught at the top level in `Sandbox/Src/EntryPoint.cpp`.

- **`THROW_ERROR(statement)`** — checks `HRESULT` **and** (in `_DEBUG`) drains `graphics.GetInfoQueue()`.
  - **Contract**: Requires a local `HRESULT hr;` **and** a variable named `graphics` in scope!
- **`THROW_ERROR_AT_GFX_INIT(statement)`** — same as `THROW_ERROR`, for use inside `Graphics` methods (uses `*this`).
- **`THROW_ERROR_NO_MSGS(statement)`** — checks `HRESULT` only (still requires local `HRESULT hr;`).
- **`THROW_INFO_ERROR(statement)`** — wraps void D3D12 calls (like `CopyDescriptorsSimple`, `CreateShaderResourceView`) to catch debug-layer validation messages in `_DEBUG`. Requires `graphics` in scope.
- **`THROW_INTERNAL_ERROR("msg")` / `THROW_INTERNAL_ERROR_IF("msg", condition)`** — invariant/bounds/logic errors.
- **`THROW_OBJECT_STATE_ERROR_IF("msg", condition)`** — lifecycle/state errors (e.g., double initialization, calling before `Initialize()`).
- **`THROW_LAST_ERROR`** — Win32 `GetLastError()` failures.
- **`THROW_SHADER_BYTECODE_BLOB_ERROR` / `THROW_ERROR_MESSAGES_BLOB_ERROR`** — DXC / root signature blob compilation errors (expect `pShaderCode` / `pErrorMessages` `ComPtr`s in scope).

Do **not** swallow failed `HRESULT`s or leave D3D12 initialization calls unchecked.

### GPU/CPU Profiling & Debug Markers
- Include `"Graphics/Core/Pix.h"` for PIX instrumentation (compiled out automatically in `Release`):
  - `START_CPU_EVENT(color, name)` / `END_CPU_EVENT()`
  - `START_GPU_EVENT(commandList, color, name)` / `END_GPU_EVENT(commandList)`
  - `SET_GPU_MARKER(commandList, color, name)`
- Use `CommandList` markers (`BEGIN_COMMAND_LIST_EVENT`, `END_COMMAND_LIST_EVENT`, `SET_COMMAND_LIST_MARKER`) from `CommandList.h` when annotating passes/draws.

---

## 7. HLSL Shader Conventions

- **Shader Model**: `6_9` (`USED_SHADER_MODEL L"6_9"` in `DirectXIncludes.h`), compiled at runtime via DXC (`Shader::Reload`).
- **Bindless Textures**: Declare `Texture2D t_textures[] : register(t0);` and `SamplerState s_sampler : register(s0);`, then index using a `uint`/`unsigned int` root constant from `b0` (or material texture-ID cbuffer `b2`).
- **Matrices**: Use `row_major matrix` (e.g., `VS.hlsl`) or transpose as needed (note comment in `PS_GBuffer.hlsl`), matching `DirectX::XMMATRIX` layout from C++.
- **Conditional Compilation**: Gate optional vertex inputs, textures, and PBR workflows (`METALNESS_PIPELINE` vs `SPECULAR_PIPELINE`) behind `#ifdef` macros so one source file generates needed permutations dynamically.
- **No Duplicate Macro Assumptions**: When adding shader macros in C++, pass them via `Shader::GetResource(graphics, L"Name", ShaderType::..., macros)` so `Shader::GetIdentifier` hashes them into the `ResourceList` key.

---

## 8. Known Quirks & Common Pitfalls

- **Check `KeyMacros.h` before using `KEY_O`**: `Src/Macros/KeyMacros.h` currently defines `KEY_O` as `0x5F` (typo; Win32 virtual key for `'O'` is `0x4F`). Do not silently change unrelated files, but be aware when adding input handling.
- **Case-sensitive include mismatch**: `Src/Graphics/RenderGraph/RenderGraph.cpp` includes `"RenderPass/Fullscreen/SkyBoxPass.h"` while the file is `SkyboxPass.h`. Match exact filename casing on disk for new includes.
- **Do not hardcode swap-chain buffer count**: Always use `graphics.GetBufferCount()` / `graphics.GetCurrentBufferIndex()` (never literal `2`).
- **Don't mix `std::string` / `std::wstring` carelessly**: Shader APIs (`Shader::GetResource`, `DxcDefine`, DirectXTex) use wide strings (`L"..."`).
- **Keep `CommandListState` accurate**: Record state transitions, root signatures, PSOs, viewports, and buffers through `CommandList` methods rather than calling raw `ID3D12GraphicsCommandList` methods behind its back.
- **Avoid calling `WaitForGPU()` per frame**: Use fences and `FrameResourceDeleter` for normal frame pacing; `WaitForGPU()` is for teardown or rare full-sync operations.

---

## 9. Contribution & Commit Checklist

Before finishing a change:
1. New `.h` / `.cpp` / `.hlsl` files are added to both `Teleios Engine.vcxproj` and `Teleios Engine.vcxproj.filters`.
2. Code compiles cleanly under **`EnableAllWarnings`** with **`stdcpplatest`** (no new `#pragma warning(disable:...)` workarounds, no `using namespace`).
3. Both `_DEBUG` (`../../`) and `Release` paths are handled for any new runtime asset/shader loads.
4. All D3D12 calls check results with the appropriate `THROW_ERROR` / `THROW_INFO_ERROR` macro.
5. Replaced or freed in-flight GPU resources are handed to `FrameResourceDeleter`.
6. Formatting uses tabs (C++) / 4 spaces (HLSL), Allman braces, CRLF, `#pragma once`, and concise *why*-oriented `//` comments.
7. Keep commit messages short, imperative/past-tense summaries matching git history (e.g., `Added skybox`, `Reworked DescriptorHeap to use reallocation`, `Fixed hardcoded number of frames in flight in CBufferHeap`).
