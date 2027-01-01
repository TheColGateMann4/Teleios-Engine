# Game UI: own code or a wrapped library

Checked at: 87f443a (2027-01-01) for the RmlUi section and the engine references; the rest as of 856cba0 (2026-12-31)
Covers: `ROADMAP.md` (milestone 4), `vcpkg.json`, `Src/Graphics/RenderGraph/RenderGraph.cpp`, `Src/Graphics/RenderGraph/RenderPass/GuiPass.cpp`, `Src/Graphics/Imgui/*`, `Src/Graphics/Bindables/Texture.h`, `Src/Graphics/Core/Graphics.h`, `Src/System/Input.*`, `Src/System/InputActions.*`, `Src/System/Window.cpp`, `Src/Application.cpp`, `.ai/research/unturned-engine-requirements.md`, plus web sources listed per library.
Uncommitted at the time: `Teleios Engine.sln` (modified), `Src/Serialization/` and `Tests/Src/SerializationTests.cpp` (untracked). None of them touch the UI code above.

Web searches used no project names. Prices and versions are as the sources showed them on 2026-12-31. Where a source disagreed or was silent, this is marked **unknown**.

## Answer

**1. Libraries.** Two of the candidates have a free or cheap license for a small studio and a DX12 path that a team would write: RmlUi (MIT; upstream 6.3, but our vcpkg baseline pins 6.2, see the RmlUi section) and Ultralight (free under a revenue cap, but its core is proprietary). NoesisGUI is a paid, per-project license with a D3D12 context that is not confirmed for a custom engine. Coherent Gameface is quote-only. Details are in the Findings below.

**2. Own-code building blocks.** FreeType (vcpkg 2.15.0, FTL or GPL-2.0-or-later) rasterizes glyphs. HarfBuzz (vcpkg 15.1.0, MIT and MIT-Modern-Variant) shapes text, which Japanese and Korean need. Neither does line breaking, layout, editing, IME or widgets. msdfgen (MIT) is only useful for resolution-independent text. Yoga (MIT) and Clay (Zlib) do layout only.

**3. Engine parts a UI would use.** A UI pass would sit in `RenderGraph::Initialize` between `PostProcessPass` (`RenderGraph.cpp:262-266`) and `GuiPass` (`RenderGraph.cpp:268-270`). Input has text input, key repeat and capture flags. The main gaps: there is no IME message handling, the only font is ImGui's default (Latin), and the capture flags have a single writer (`Application.cpp:123-124`, from ImGui).

**4. Unturned.** Its requirements show that UI is a backend choice behind a factory with capability flags, and that a headless server must not build UI at all.

**5. Table** is at the end.

**Open decision, for the main agent:** the choice depends on (a) whether a CJK/IME/RmlUi check on Windows is acceptable as a spike, (b) license budget (Noesis is €195 to €9,000+ per platform, Ultralight is free only under $100K revenue), and (c) how much team time goes into text editing and IME. Nothing here is decided.

## Findings

### 1. Libraries

**RmlUi** (HTML/CSS-like UI, C++)
- License: MIT (https://github.com/mikke89/RmlUi). Third-party parts under their own licenses.
- Latest release: **6.3**, published 2026-08-22 (GitHub API, https://api.github.com/repos/mikke89/RmlUi/releases/latest).
- vcpkg: port `rmlui`, version **6.3**, license MIT, dependencies `itlib`, `robin-hood-hashing`; default feature `freetype`; optional `lottie`, `lua`, `svg` (https://raw.githubusercontent.com/microsoft/vcpkg/master/ports/rmlui/vcpkg.json).
- Render interface (https://mikke89.github.io/RmlUiDoc/pages/cpp_manual/interfaces/render.html): required are `CompileGeometry(vertices, indices)`, `RenderGeometry(geometry, translation, texture)`, `ReleaseGeometry`, `LoadTexture`, `GenerateTexture(RGBA bytes)`, `ReleaseTexture`, `EnableScissorRegion`, `SetScissorRegion` (window space, top-left origin). Optional are clip masks (`EnableClipMask`, `RenderToClipMask` with Set, SetInverse, Intersect; a stencil is suggested but not required), `SetTransform` (column-major), layers (`PushLayer`, `PopLayer`, `CompositeLayers`, `SaveLayerAsTexture`), filters, shaders and mask images. Layers are needed for `filter`, `backdrop-filter`, `mask-image` and `box-shadow`. Texture handles are `uintptr_t`, with 0 invalid. This maps onto our side as: vertex and index buffers from `GraphicsBufferAllocatorManager`, textures into the engine's bindless `t_textures[]` through `DescriptorBindable`, and scissor as a plain rectangle.
- D3D12 backend: **yes**, `Backends/RmlUi_Renderer_DX12.cpp` (10,086 lines) and `Backends/RmlUi_Backend_Win32_DX12.cpp` (393 lines), tag 6.3 (see the RmlUi section for what it owns).
- Text: FreeType font engine, replaceable by a custom one (https://github.com/mikke89/RmlUi). HarfBuzz is not listed as a core feature; only sample assets mention it. Complex-script shaping: not in the core (HarfBuzz only in `Samples/basic/harfbuzz`). CJK line breaking: none in the source (RmlUi section).
- IME: listed as supported on SDL and Win32 (https://mikke89.github.io/RmlUiDoc/pages/cpp_manual/ime.html, summarized from the GitHub README platform table). Win32 is our platform.
- Scrolling: yes, touch inertial scrolling is listed; the general scroll widget behaviour is **unknown** in detail.
- Gamepad: spatial navigation, "suitable for controllers" (GitHub README).
- Drag and drop: DOM-level `drag` property and `dragstart`/`drag`/`dragover`/`dragdrop` events exist (`Source/Core/EventSpecification.cpp:30-37`, `Source/Core/StyleSheetSpecification.cpp:374`). OS file drop: not found.
- Layout: RML (XHTML1 based) and RCSS (CSS2 with CSS3 parts); data bindings (MVC-style sync of application data and UI).
- Scaling: `SetDensityIndependentPixelRatio` exists (`Source/Core/Context.cpp:158`); no safe-area code found. Size of the dependency: **unknown** (not built).

**NoesisGUI** (XAML, commercial)
- License and prices (https://www.noesisengine.com/licensing.php, euros): Indie €195 per project for all platforms, for revenue or funding up to €100K per year and budget under €250K. Pro €9,000 for the first platform and €3,600 per extra platform (budget under €1.5M). Premium €18,000 first platform, €7,200 each extra (budget €1.5M to €12M). Enterprise by quote. All royalty free. Priority and Premium support cost extra. Source code is listed as a feature for Indie, Pro and Enterprise, but whether it is included is unclear; for Premium it is "OPTIONAL".
- Renderers: the render device notes name D3D11 and Metal as reference devices and do not mention D3D12 (https://www.noesisengine.com/docs/Gui.Core.RenderDeviceNotes.html). A NuGet package `Noesis.App.RenderContexts.D3D12` exists; latest listed version 3.2.7, Jan 2025 (search snippet, not verified on NuGet). Whether it can be used with an engine that owns its own device and command list: **unknown**.
- IME, Japanese and Korean: the only sources were NoesisGUI bug reports, mostly for the Unity integration. Current status in the native SDK on Windows: **unknown**.
- vcpkg port: **unknown** (not checked).
- Latest version: **unknown** beyond the 3.2.7 NuGet entry.

**Ultralight** (HTML/JS, WebKit-based, GPU or CPU renderer)
- License (https://ultralig.ht/, https://github.com/Ultralight-ux/Ultralight): free for commercial use by indie companies with less than $100K annual revenue, full SDK included; above that, contact sales. Core and View/compositor are **proprietary**; WebCore is LGPL/BSD; AppCore is LGPL. Full source only with Enterprise.
- Renderer: GPU renderer through a GPU driver interface that the app implements (textures, render buffers, geometry, command queue); CPU renderer also available. Photon is a pure-GPU vector renderer in 2.0. The GitHub page still shows API docs for 1.3.0 and "ARM64 coming in 1.4"; the website shows **v2.0** as the latest. Versions disagree, so **the current version is unknown**.
- Platforms: Windows x64, macOS, Linux, Xbox, PlayStation 4 and 5, Switch (website).
- vcpkg port: **unknown**.
- Text, CJK and IME: **unknown** (WebKit uses system fonts; not verified in Ultralight's docs).
- Size: a WebKit-based engine, so large (not measured; **unknown** exact figure).

**Coherent Gameface** (cohtml and Renoir, commercial)
- Quote only, per title per platform, valid for the life of the title; source code is an add-on (https://assets.coherent-labs.com/pricing). Integrations: Unreal, Unity, and custom engines (C++ library cohtml).
- DirectX 12: **unknown**.
- Version: a December 2026 article says 3.x arrived in 2026; 2.x is the LTS branch (search snippet, not verified).

**Dear ImGui** (already in the engine, for tools)
- Used through vcpkg `imgui` with `freetype-svg`, `win32-binding`, `dx12-binding` (`vcpkg.json:7-8`). The code loads no font file (grep for `AddFont`, `GetGlyphRanges` in `Src`, `Sandbox/Src` and `Tests/Src` found nothing), so the engine shows ImGui's built-in default font. Inferred: that font is Latin only, so Japanese and Korean would need a font file added, plus glyph ranges. Immediate mode, tool styling; not a retained game UI.

**Clay** (layout only, C, Zlib)
- Zlib (https://github.com/nicbarker/clay). Latest GitHub release v0.14, 2025-06-06 (GitHub API).
- Outputs a sorted list of render primitives, so rendering is ours. Text measurement by a callback (`Clay_SetMeasureTextFunction`), results cached. Scroll containers are built in (mouse wheel, trackpad, drag). Focus and text input: not in the docs read.

**Yoga** (flexbox layout, C++)
- MIT. Latest GitHub release v3.2.1, 2024-12-13; vcpkg port `yoga` version **3.2.2**, MIT, no features (https://raw.githubusercontent.com/microsoft/vcpkg/master/ports/yoga/vcpkg.json). Layout only; text needs a measure callback we write.

**Other building blocks, vcpkg**
- FreeType: port `freetype` **2.15.0**, license FTL OR GPL-2.0-or-later, defaults brotli, bzip2, png, zlib. Rasterizes glyphs; no shaping, layout or fallback by itself. Already pulled in through imgui's `freetype-svg` feature (inferred from `vcpkg.json:8`; not checked whether imgui compiles it in).
- HarfBuzz: port `harfbuzz` **15.1.0** (port-version 2), license MIT-Modern-Variant AND MIT, default feature freetype; features include icu, graphite2, directwrite (Windows). Upstream latest release **15.2.0**, 2026-11-19 (GitHub API). Shapes text (ligatures, Hangul, kana, combining marks). Does not break lines, choose fonts, edit text or handle IME.
- msdfgen: port `msdfgen` **1.13.1** (port-version 1), MIT. Multi-channel signed distance fields for scalable text; needs atlas generation and a shader. Atlas size for Japanese and Korean (Hangul has 11,172 syllables, kanji thousands) would need a dynamic atlas, which is our work.
- stb_truetype: public domain or MIT (upstream license; vcpkg port not checked). Simple rasterizer, no shaping.

### 2. What own code would need

Covered by a library: glyph rasterizing (FreeType), shaping (HarfBuzz), vertex layout with a measure callback (Yoga or Clay). Not covered by any of them and therefore ours in either option: line breaking (UAX #14, CJK rules; ICU is an option in the HarfBuzz port but **unknown** whether needed), font fallback for Latin/Japanese/Korean in one run, glyph atlas and its eviction, text editing (caret, selection, clipboard, undo), IME (WM_IME_* messages, composition string, candidate window position), widgets, focus and navigation, drag and drop (OLE or WM_DROPFILES, plus in-UI drag state), scroll containers, resolution and DPI scaling rules, and the batching of quads into the engine's buffers.

### 3. What the engine already has

- **Render order.** `RenderGraph::Initialize` adds `PostProcessPass` (`Src/Graphics/RenderGraph/RenderGraph.cpp:262-266`, target swap chain) and then `GuiPass` (`RenderGraph.cpp:268-270`, `AddRenderTarget(graphics.GetSwapChainBuffer())`). `GuiPass` calls `ImguiLayer::Draw` (`Src/Graphics/RenderGraph/RenderPass/GuiPass.cpp:19`). A game UI pass fits between these two: it runs after tone mapping and bloom, and before ImGui, so tools draw on top. It draws at output size, after `UpscalePass` (`RenderGraph.cpp:241`), per the ARCHITECTURE rule for effects on the finished picture.
- **Heaps.** ImGui has its own 64-slot shader-visible SRV heap (`Src/Graphics/Imgui/ImguiManager.cpp:9`, `:46`). `ImguiLayer::GetImguiCommands` switches to it and back to the engine heap (`Src/Graphics/Imgui/ImguiLayer.cpp:27-33`). A game UI would use the engine's global heap through `Graphics::GetDescriptorHeap()` (`Src/Graphics/Core/Graphics.h:86`) and `DescriptorBindable` (`Src/Graphics/Bindables/Texture.h:56`, `IndexedTexture::GetOffsetInDescriptor` at `Texture.h:52`).
- **Textures.** The `Texture` constructor at `Texture.h:34` takes a file path and a type (earlier report said line 75; corrected). No in-memory `Texture` constructor exists. Two places build a `GraphicsTexture` from CPU pixels and call `Update`: `ParticleAssets::CreateTexture` (`Src/Graphics/RenderGraph/ParticleAssets.cpp:233-246`, RGBA8 `std::vector<uint32_t>`) and `DecalPass::GetTexture` (`Src/Graphics/RenderGraph/RenderPass/DecalPass.cpp:274-285`, with mip chain from `Decals::CreateMipChain`).
- **Text input.** `Input::GetTextInput()` returns UTF-8 typed this frame without control characters (`Src/System/Input.h:166`). `GetKeyRepeated` covers backspace and arrows (`Input.h:157`). Both are per frame, so a text field must read them in `OnUpdate`.
- **Captures.** `IsKeyboardCaptured` and `IsMouseCaptured` (`Input.h:226`, `:228`) are the flags that stop game input while a UI has focus. Only one writer exists: `Application.cpp:123-124` sets both from ImGui's `io.WantTextInput` and `io.WantCaptureMouse`. A game UI would need its own writer. Otherwise ImGui's flags overwrite it each frame (inferred from the single call site). `InputActionMap` checks the flags (`Src/System/InputActions.cpp:294`, `:440`).
- **Window messages.** `Src/System/Window.cpp` handles `WM_SIZE` (`:404`), `WM_SETFOCUS` (`:481`), `WM_KILLFOCUS` (`:488`), `WM_KEYDOWN` (`:522`) and `WM_CHAR` (`:568`). There is **no** `WM_IME_*` handling (grep over `Src` and `Sandbox/Src`). Messages go through `ImGui_ImplWin32_WndProcHandler` (`Src/Graphics/Imgui/ImguiManager.cpp:139-143`). Inferred: IME composition text never reaches engine code today, so a UI needs its own IME handler.
- **DPI.** Window sizes are real pixels at the monitor's DPI (`Src/System/Window.h:56`). ImGui font scale follows DPI (`ImguiManager.cpp:131-133`). A UI would need its own scale rule, as ARCHITECTURE describes for ImGui.

### 4. Unturned requirements

From `.ai/research/unturned-engine-requirements.md`:
- Section 7 (UI, Glazier): the UI is an abstract `IGlazier` factory with about 30 `Create*` methods (box, button, frame, constraint frame, image, sprite, label, scroll view, slider, string field, toggle, numeric fields, tooltips) and six capability flags (`ShouldGameProcessInput`, `ShouldGameProcessKeyDown`, `SupportsDepth`, `SupportsRichTextAlpha`, `SupportsAutomaticLayout`, `SupportsTilingSprite`). Three backends exist (IMGUI, uGUI, UI Toolkit), chosen by editor preference, command line, then default. About 149 files use the element types (7.1-7.6).
- Section 8.10: a dedicated server skips Glazier entirely and still loads asset definitions, physics and networking. That matches our headless mode: the UI must be optional and must not be created in `HeadlessApplication`.
- Relevant lesson: a thin own widget interface with capability flags, one implementation per backend, and input capture flags the game reads. Glazier itself uses Unity types and cannot be reused.

### 5. Options

| Option | What we still write | Risks |
| --- | --- | --- |
| **A. Own UI on own text and quads**, with FreeType, HarfBuzz and our own layout | Quad and text batcher, glyph atlas with fallback, line breaking, widgets, focus and navigation, text editing, IME handler, scroll, drag and drop, scaling. All of it. | Largest effort. Text editing and IME are the hardest parts. No reference for game UI behaviour to test against. |
| **B. RmlUi 6.3 with our D3D12 render interface** | The render interface (compile geometry into our buffers, textures into the bindless heap, scissor, clip mask, optional layers), input bridge (keys, text, IME on Win32), focus and navigation glue, CJK font setup, sample screens, drag and drop code | CJK line breaking, shaping (HarfBuzz) and IME depth are **unknown**; the upstream D3D12 backend owns its own device, queue and swap chain and cannot record into our command list (RmlUi section); layers and filters needed for some CSS (optional); dependency size **unknown**; API changed between 5.x and 6.x; authoring in RML/RCSS is a second language to learn for the team. |
| **C. NoesisGUI** (XAML) with a D3D12 render device | Render device or integration with our command list and buffers, input bridge, IME (unknown), XAML views | €195 per project (≤€100K revenue) up to €9,000+ per platform for larger projects; closed source unless paid; D3D12 for custom engines not confirmed; IME and CJK status unknown; vendor dependency. |
| **D. Ultralight** (WebKit based) | GPU driver implementation (textures, render buffers, geometry, commands), input bridge, HTML/JS UI | Free only under $100K revenue, then quote; core proprietary; version confusion (1.3 vs 2.0); WebKit is a large dependency; IME and CJK unknown; D3D12 driver details not checked. |
| **E. Coherent Gameface** | Integration into our render path, input bridge, UI content | Quote only, per title and platform; source an add-on; DX12 unknown; vendor lock-in. |
| **F. Clay + own renderer and text** | Everything in A except layout | Clay has no focus or text input; text stack is ours (same as A). Zlib, cheap. |
| **G. Yoga + own renderer and text** | Everything in A except flexbox layout | Layout only; more code than F. |
| **H. Dear ImGui for game UI** | Font loading with CJK glyph ranges, styling, IME check | Immediate mode, Latin default font, not a player-facing look; IME composition not verified; already in the engine, so no new dependency. |

## RmlUi 6.3 in detail

Source: tag 6.3 (`https://codeload.github.com/mikke89/RmlUi/tar.gz/refs/tags/6.3`, paths below relative to the tree; also `https://raw.githubusercontent.com/mikke89/RmlUi/6.3/<path>`), checked 2027-01-01. Line numbers are from that tag.

**Backends/** (`https://api.github.com/repos/mikke89/RmlUi/contents/Backends?ref=6.3`)
- Win32 + DX12: `RmlUi_Backend_Win32_DX12.cpp` (393 lines), `RmlUi_Platform_Win32.cpp` (730), `RmlUi_Renderer_DX12.cpp` (10,086), `RmlUi_Renderer_DX12.h` (704), `RmlUi_Include_DirectX_12.h`, `RmlUi_DirectX/` (bundled D3D12MemAlloc, `D3D12MemAlloc.cpp/.h`, own LICENSE.txt).
- Also present: Win32 DX11 and GL2/VK, SDL, GLFW, SFML, X11, Wayland, and a `RmlUi_Vulkan/` folder (bundled `vk_mem_alloc.h`).
- Owns device and presentation: constructor `RenderInterface_DX12(void* p_window_handle, settings)` (`RmlUi_Renderer_DX12.cpp:821`); `Initialize_Device` calls `D3D12CreateDevice` (`:4585`); it creates its own command queues (`Create_CommandQueue`), command lists, RTV/DSV/SRV heaps (`:886-903`), and the swap chain with `CreateSwapChainForHwnd` (`:4764`). It does **not** take an engine device, queue or command list, so it cannot record into our `CommandList`.
- Features, all in that backend: clip masks (`EnableClipMask` `RenderInterface.h:78`, implemented), transforms, layers with MSAA (`RenderLayerStack`, `RmlUi_Renderer_DX12.h:386-419`), filters: blur, drop shadow, color matrix, blend mask (pipeline list `RmlUi_Renderer_DX12.h:552-561`), MSAA by sample count (`GetMSAASupportedSampleCount`, `.cpp:2654`). Shaders are HLSL source strings compiled at runtime (`pShaderSourceText_*`, `.cpp:65`, `:120`, `:172`).
- Limits: render targets are 1-sample on the swap chain (`.cpp:6462`, comment); the backend uses fixed limits (`RmlUi_Include_DirectX_12.h:186` 3 back buffers; `:215` color format `DXGI_FORMAT_R8G8B8A8_UNORM`; `:229` 128 SRV/CBV/UAV descriptors).
- Inferred: usable as reference code for the D3D12 side (layers, filters, Passthrough/MSAA handling), not as a drop-in base, because it owns device, heaps and presentation. Our bindless heap, upload buffers and root signatures would all have to be replaced. Writing our own `RenderInterface` is the likely path.

**RenderInterface** (`Include/RmlUi/Core/RenderInterface.h`)
- Pure virtual (`= 0`): `CompileGeometry(Span<const Vertex>, Span<const int>)` `:40`; `RenderGeometry(CompiledGeometryHandle, Vector2f translation, TextureHandle)` `:45`; `ReleaseGeometry` `:48`; `LoadTexture(Vector2i& dims, const String& source)` `:54`; `GenerateTexture(Span<const byte>, Vector2i dims)` `:59`; `ReleaseTexture` `:62`; `EnableScissorRegion(bool)` `:66`; `SetScissorRegion(Rectanglei)` `:70`. Everything else is optional with a default: clip mask `:78`/`:86`, `SetTransform(const Matrix4f*)` `:93`, `PushLayer` `:98`, `CompositeLayers` `:105`, `PopLayer` `:107`, `SaveLayerAsTexture` `:112`, `SaveLayerAsMaskImage` `:116`, filters `:122-125`, shaders `:131-140`.
- Vertex: `Include/RmlUi/Core/Vertex.h:16` `ColourbPremultiplied colour`; position and uv are floats. The DX12 input layout is POSITION `R32G32_FLOAT`, COLOR `R8G8B8A8_UNORM`, TEXCOORD `R32G32_FLOAT`, stride `sizeof(Rml::Vertex)` (`RmlUi_Renderer_DX12.cpp:5416-5418`, `:1653`).
- Colour: premultiplied alpha, stated in the doc of `GenerateTexture` (`RenderInterface.h:56`, "red, green, blue, and premultiplied alpha"). sRGB vs linear: **unknown** from docs. The DX12 colour format is UNORM, not `_SRGB` (`RmlUi_Include_DirectX_12.h:215`), so blending is on the stored values with no linear conversion (inferred).
- Lifetime: geometry "valid and immutable until `ReleaseGeometry()`" (`RenderInterface.h:36-39`). Texture release is `ReleaseTexture` (`:62`). The DX12 backend defers destruction until the fence value passes ("Resources deferred for destruction", `RmlUi_Renderer_DX12.h:683`), so a release during GPU use is handled by the backend (inferred from that comment; not tested).
- When called: `LoadTexture` from `ElementImage::LoadTexture` (`Source/Core/Elements/ElementImage.cpp:75`, `:137`, `:253`), `ElementProgress.cpp:129`, `Decorator.cpp:69`. `GenerateTexture` for glyph atlases (`Source/Core/FontEngineDefault/FontFaceLayer.cpp:141`) and box-shadow callbacks (`Source/Core/GeometryBoxShadow.cpp:94-108`). Both run inside `Context::Update`/`Render` on the calling thread (inferred from the call sites).
- Threads: no `std::thread` or mutex in `Source/` or `Include/` (grep), so the library is single-threaded by design (inferred).

**Text** (`Source/Core/ElementText.cpp`, `Source/Core/FontEngineDefault/`)
- Line breaking: tokens are split on whitespace (`BuildToken`, `IsWhitespace`, `ElementText.cpp:571-579`). The `word-break` property (`break-all`, `break-word`) forces breaks inside a token (`ElementText.cpp:247`, `:278`). No kinsoku, UAX #14 or CJK rules were found (grep for `cjk`, `kinsoku`, `hangul`, `ideograph`, `line.break` in `Source/` and `Include/` gave nothing relevant). Inferred: Japanese text without spaces is one token and overflows unless `word-break: break-all` is set.
- Font fallback: `FontFaceHandleDefault::GetOrAppendGlyph` looks into fallback faces (`FontFaceHandleDefault.cpp:343-368`); `LoadFontFace(..., fallback_face, ...)` (`Include/RmlUi/Core/FontEngineInterface.h:36`).
- Fonts from memory: `LoadFontFace(Span<const byte> data, face_index, family, style, weight, fallback)` (`FontEngineInterface.h:58`).
- Glyph atlas: `FontFaceLayer.cpp:100-104` generates a layout with `max_texture_dimensions = 1024`. `TextureLayout::GenerateLayout` (`Source/Core/TextureLayout.cpp:50-61`) adds textures until all glyphs fit, so it grows by adding 1024 x 1024 pages, not by resizing. No glyph eviction found (inferred; not tested with thousands of glyphs).
- HarfBuzz: only `Samples/basic/harfbuzz/` (`FontEngineInterfaceHarfBuzz.cpp`) and the CMake option `RMLUI_HARFBUZZ_SAMPLE` (`CMakeLists.txt:70`). Usable as a model for a custom font engine through `FontEngineInterface`, not part of the core.
- Color emoji: no COLR, CBDT, sbix or SVG glyph code found: **unknown** whether it is unsupported (inferred unsupported).
- Other scales: `Context::SetDensityIndependentPixelRatio` (`Source/Core/Context.cpp:158`), used in `Update` (`:188`, `:205`) and in `ComputeProperty.cpp:35` (comment: a placeholder for px scaling).

**IME and text input** (`Backends/RmlUi_Platform_Win32.cpp`, `Include/RmlUi/Core/TextInputHandler.h`, `TextInputContext.h`)
- The library offers `TextInputHandler` (`OnActivate`/`OnDeactivate`/`OnDestroy`, `TextInputHandler.h:24-32`) and `TextInputContext` (`GetBoundingBox`, `GetSelectionRange`, `SetText`, `SetCompositionRange`, `CommitComposition`, `TextInputContext.h:28-59`). The context is created with a `TextInputHandler*` (`Context.cpp:59`).
- The Win32 backend's `WindowProcedure` (`Platform_Win32.cpp:205`) handles: `WM_CHAR` (`:258`, calls `ProcessTextInput` `:289`), `WM_KEYDOWN`/`WM_KEYUP` (`:256-257`), `WM_IME_STARTCOMPOSITION` (`:293`), `WM_IME_ENDCOMPOSITION` (`:298`), `WM_IME_COMPOSITION` (`:302`, reads the composition string via `ImmGetCompositionString`, then `SetComposition` `:339` or `ConfirmComposition` `:333`), and swallows `WM_IME_CHAR` and `WM_IME_REQUEST` (`:349-351`). It completes the composition on mouse clicks (`:216`).
- Candidate window and caret: `ActivateKeyboard(caret_position, line_height)` (`Platform_Win32.cpp`, about line 130) calls `ImmSetCompositionWindow` (`:145`, `CFS_FORCE_POSITION`) and `ImmSetCandidateWindow` (`:151`). So the IME candidate window is placed at the caret.
- Where composition is drawn: the library draws it as part of the text element (`SetCompositionRange` and `SetText` on the text input context). Inferred from the API; not checked in the rendering code.
- For us: `Src/System/Window.cpp` has no `WM_IME_*` case, so the window procedure must forward `WM_IME_*`, `WM_CHAR`, `WM_KEYDOWN/UP` and mouse messages to the context, as the Win32 backend does, and must return the same `LRESULT` rules. ImGui already receives all messages first (`ImguiManager.cpp:139-143`).

**Other features** (`Source/Core/`, `Include/RmlUi/Core/`)
- Drag: `drag` property values `none, drag, drag-drop, block, clone` (`StyleSheetSpecification.cpp:374`); events `dragstart`, `drag`, `dragmove`, `dragover`, `dragdrop`, `dragout`, `dragend`, `handledrag` (`EventSpecification.cpp:30-37`); `Context.h:364-368` keeps the drag document and drag element. OS file drop (OLE or `WM_DROPFILES`): not found.
- Scroll: `ElementScroll.cpp`, `WidgetScroll.cpp`, `ScrollController.cpp` (scrollbars, `ElementScroll.h:25-28`). Virtualized lists: none found.
- Focus: `Context::GetFocusElement` (`Context.h:118`), `OnFocusChange(element, focus_visible)` (`Context.h:396`). Spatial navigation for gamepads: properties `nav-up`, `nav-right`, `nav-down`, `nav-left` and shorthand `nav` with `auto`, `horizontal`, `vertical`, `tree-order` or an element id (`StyleSheetSpecification.cpp:378-382`), moved by the direction keys in `ElementDocument.cpp:612-632`, `:focus-visible` styles the focus.
- Modal documents: `ModalFlag { None, Modal, Keep }` (`ElementDocument.h:16-19`); only the document, others cannot get focus.
- Tooltips: none found in `Source/` or `Include/` (grep).
- Media queries: `resolution`, `min-resolution`, `max-resolution` (`Source/Core/StyleSheetParser.cpp:170-259`). Safe areas: none found.
- Reload: `ElementDocument::ReloadStyleSheet()` (`Include/RmlUi/Core/ElementDocument.h:62-65`); `Factory` clears style and template caches (`Factory.h:132-134`).
- Data bindings: `Context::CreateDataModel(name, DataTypeRegister*, allow_missing)` (`Include/RmlUi/Core/Context.h:261`); `DataView`, `DataController` exist in `Source/Core/`. Registration syntax, array and struct support, and per-frame cost: **unknown** (not read).
- Multiple contexts: `CreateContext(name, dimensions, render_interface)` (`Include/RmlUi/Core/Core.h:82`). Each context has its own render manager (`Context.cpp:59`). Inferred: one context per player or texture is possible; not tested.
- Errors: `SystemInterface::LogMessage(Log::Type, message)` (`Include/RmlUi/Core/SystemInterface.h:42`). Default logger on Windows shows a message box for `LT_ASSERT` (`Source/Core/LogDefault.cpp:13-19`); we must replace it.
- Exceptions: the core has no `throw` (grep hits are only in bundled `itlib` and `robin_hood.h`). RTTI: `RMLUI_HAS_RTTI` is detected (`Include/RmlUi/Core/Platform.h:54-57`).
- Files: `FileInterface` (`Include/RmlUi/Core/FileInterface.h:25-58`): `Open`, `Close`, `Read`, `Seek`, `Tell`, `Length`, `LoadFile`. Fonts and textures also go through `FileInterface`/`SystemInterface` (`TranslateString`, `JoinPath`).
- Allocations: default `std::` containers with `RMLUI_THIRDPARTY_CONTAINERS` on (`CMakeLists.txt:72`); the allocator hook: **unknown** (not read).

**vcpkg** (`https://raw.githubusercontent.com/microsoft/vcpkg/master/ports/rmlui/vcpkg.json`, `.../versions/r-/rmlui.json`, `.../versions/baseline.json`)
- Master port: `rmlui` 6.3, MIT, deps `itlib`, `robin-hood-hashing`, host `vcpkg-cmake`, `vcpkg-cmake-config`; default feature `freetype` (depends on `freetype` with `default-features: false`); features `lottie` (rlottie), `lua`, `svg` (lunasvg).
- **Our baseline does not have 6.3.** `vcpkg.json:3` pins `builtin-baseline` `86dc619bd8d9697405ae5c944b474117ea9457ce`. At that commit `versions/baseline.json` lists `rmlui` **6.2** (port-version 0), `freetype` 2.14.3, `harfbuzz` 14.2.1. The version list for `rmlui` at that baseline has 6.2 as the newest entry. So 6.3 needs either a newer builtin-baseline (which also moves freetype and harfbuzz, and other ports) or a `vcpkg.json` override (`overrides`: name `rmlui`, version `6.3`) or an overlay port (the repo already uses `vcpkg-configuration.json` with `overlay-ports: ["VcpkgPorts"]`; `VcpkgPorts/` holds `nvidia-dlss` and `steam-audio`).
- Installed now: `vcpkg_installed/x64-windows/` has `freetype.lib`, `imgui.lib`, DLLs for `DirectXTK12`; no `rmlui` (checked by listing `lib/` and `share/`).
- Freetype: rmlui's `freetype` feature uses the same `freetype` port that ImGui's `freetype-svg` feature uses, so there is one FreeType build (inferred from the port graph; not verified by a build).
- Static or dynamic: `BUILD_SHARED_LIBS` defaults to ON (`CMakeLists.txt:20`). The triplet is `x64-windows` (dynamic by default in vcpkg; inferred, not checked in a triplet file). Static build: **unknown**.
- C++ standard: the library requires `cxx_std_17` (`CMake/Utilities.cmake:101`). Our C++23 is above it.
- Warnings: `RMLUI_COMPILER_OPTIONS` ON (`CMakeLists.txt:78`), `RMLUI_WARNINGS_AS_ERRORS` OFF (`:80`). Behaviour under our `/Wall` is **unknown** (not built).

**Against option B, from the source** (summary)
- Upstream D3D12 backend cannot be used as is: it owns device, queue, swap chain and heaps.
- Our vcpkg baseline pins 6.2; 6.3 needs an override or a baseline bump.
- No CJK line breaking found in the core; no color emoji; HarfBuzz only in a sample.
- The IME path needs our window procedure to forward WM_IME_* (none exists today).
- The glyph atlas grows by 1024 x 1024 pages and has no eviction found.
- `LogDefault` opens a message box on assert; the log must be replaced.

## Inferred

- A game UI pass fits between `PostProcessPass` and `GuiPass` and draws at output size (rule from ARCHITECTURE section 5). Based on `RenderGraph.cpp:262-270` and the pass-order table.
- IME composition never reaches engine code today: no `WM_IME_*` in `Window.cpp`, and ImGui's handler is the only hook (`ImguiManager.cpp:139-143`).
- Only ImGui writes the capture flags (`Application.cpp:123-124`), so a game UI must add its own writer and merge both into one rule.
- ImGui's default font is Latin only, so the engine shows no Japanese or Korean text today.

## Unknown

- RmlUi: color emoji (no COLR/CBDT/SVG glyph code found); tooltips (none found in `Source/` or `Include/`); virtualized lists (none found); data-binding API details (not read); memory allocator hooks (not read); dependency size and warnings with `/Wall` (not built).
- NoesisGUI: D3D12 integration for a custom engine; IME and CJK status; vcpkg port; latest version after 3.2.7.
- Ultralight: current version (1.3 vs 2.0 conflict); vcpkg port; IME and CJK; D3D12 driver details; size.
- Coherent Gameface: DX12 support; current version details.
- Stb_truetype vcpkg port version and the exact license text used by the port.
- Whether imgui's vcpkg build compiles in FreeType (for `freetype-svg`).
- Real sizes of every library and effort estimates (none measured; no builds or spikes made).

## Notes for the main agent

- `.ai/research/INDEX.md` is not edited here (researcher rule). Add a line for this report.
- The only file written is `.ai/research/game-ui-options.md`.
