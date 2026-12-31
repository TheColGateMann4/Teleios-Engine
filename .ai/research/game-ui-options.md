# Game UI: own code or a wrapped library

Checked at: 856cba0 (2026-12-31)
Covers: `ROADMAP.md` (milestone 4), `vcpkg.json`, `Src/Graphics/RenderGraph/RenderGraph.cpp`, `Src/Graphics/RenderGraph/RenderPass/GuiPass.cpp`, `Src/Graphics/Imgui/*`, `Src/Graphics/Bindables/Texture.h`, `Src/Graphics/Core/Graphics.h`, `Src/System/Input.*`, `Src/System/InputActions.*`, `Src/System/Window.cpp`, `Src/Application.cpp`, `.ai/research/unturned-engine-requirements.md`, plus web sources listed per library.
Uncommitted at the time: `Teleios Engine.sln` (modified), `Src/Serialization/` and `Tests/Src/SerializationTests.cpp` (untracked). None of them touch the UI code above.

Web searches used no project names. Prices and versions are as the sources showed them on 2026-12-31. Where a source disagreed or was silent, this is marked **unknown**.

## Answer

**1. Libraries.** Two of the candidates have a free or cheap license for a small studio and a DX12 path that a team would write: RmlUi (MIT, vcpkg port 6.3) and Ultralight (free under a revenue cap, but its core is proprietary). NoesisGUI is a paid, per-project license with a D3D12 context that is not confirmed for a custom engine. Coherent Gameface is quote-only. Details are in the Findings below.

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
- Whether the repo ships a D3D12 backend: **unknown** (not read; check the `Backends/` folder of the tag).
- Text: FreeType font engine, replaceable by a custom one (https://github.com/mikke89/RmlUi). HarfBuzz is not listed as a core feature; only sample assets mention it. Complex-script shaping and CJK line breaking: **unknown**; the font-engine page was not read.
- IME: listed as supported on SDL and Win32 (https://mikke89.github.io/RmlUiDoc/pages/cpp_manual/ime.html, summarized from the GitHub README platform table). Win32 is our platform.
- Scrolling: yes, touch inertial scrolling is listed; the general scroll widget behaviour is **unknown** in detail.
- Gamepad: spatial navigation, "suitable for controllers" (GitHub README).
- Drag and drop: not a listed feature (**unknown** whether an API exists).
- Layout: RML (XHTML1 based) and RCSS (CSS2 with CSS3 parts); data bindings (MVC-style sync of application data and UI).
- Scaling: not checked in the docs (**unknown**). Size of the dependency: **unknown** (not built).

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
- **Textures.** The `Texture` constructor found at `Texture.h:75` takes a file path and a type. An in-memory RGBA texture constructor was **not** checked; a glyph atlas or a UI image from memory needs one or a new path (unknown whether one exists elsewhere).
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
| **B. RmlUi 6.3 with our D3D12 render interface** | The render interface (compile geometry into our buffers, textures into the bindless heap, scissor, clip mask, optional layers), input bridge (keys, text, IME on Win32), focus and navigation glue, CJK font setup, sample screens, drag and drop code | CJK line breaking, shaping (HarfBuzz) and IME depth are **unknown**; a D3D12 backend may not exist in the repo (**unknown**); layers and filters needed for some CSS (optional); dependency size **unknown**; API changed between 5.x and 6.x; authoring in RML/RCSS is a second language to learn for the team. |
| **C. NoesisGUI** (XAML) with a D3D12 render device | Render device or integration with our command list and buffers, input bridge, IME (unknown), XAML views | €195 per project (≤€100K revenue) up to €9,000+ per platform for larger projects; closed source unless paid; D3D12 for custom engines not confirmed; IME and CJK status unknown; vendor dependency. |
| **D. Ultralight** (WebKit based) | GPU driver implementation (textures, render buffers, geometry, commands), input bridge, HTML/JS UI | Free only under $100K revenue, then quote; core proprietary; version confusion (1.3 vs 2.0); WebKit is a large dependency; IME and CJK unknown; D3D12 driver details not checked. |
| **E. Coherent Gameface** | Integration into our render path, input bridge, UI content | Quote only, per title and platform; source an add-on; DX12 unknown; vendor lock-in. |
| **F. Clay + own renderer and text** | Everything in A except layout | Clay has no focus or text input; text stack is ours (same as A). Zlib, cheap. |
| **G. Yoga + own renderer and text** | Everything in A except flexbox layout | Layout only; more code than F. |
| **H. Dear ImGui for game UI** | Font loading with CJK glyph ranges, styling, IME check | Immediate mode, Latin default font, not a player-facing look; IME composition not verified; already in the engine, so no new dependency. |

## Inferred

- A game UI pass fits between `PostProcessPass` and `GuiPass` and draws at output size (rule from ARCHITECTURE section 5). Based on `RenderGraph.cpp:262-270` and the pass-order table.
- IME composition never reaches engine code today: no `WM_IME_*` in `Window.cpp`, and ImGui's handler is the only hook (`ImguiManager.cpp:139-143`).
- Only ImGui writes the capture flags (`Application.cpp:123-124`), so a game UI must add its own writer and merge both into one rule.
- ImGui's default font is Latin only, so the engine shows no Japanese or Korean text today.

## Unknown

- RmlUi: whether a D3D12 backend ships in the repo; CJK line breaking; complex-script shaping (HarfBuzz) in the core; scaling rules; drag and drop API; dependency size; text input API details.
- NoesisGUI: D3D12 integration for a custom engine; IME and CJK status; vcpkg port; latest version after 3.2.7.
- Ultralight: current version (1.3 vs 2.0 conflict); vcpkg port; IME and CJK; D3D12 driver details; size.
- Coherent Gameface: DX12 support; current version details.
- Stb_truetype vcpkg port version and the exact license text used by the port.
- Whether imgui's vcpkg build compiles in FreeType (for `freetype-svg`).
- Real sizes of every library and effort estimates (none measured; no builds or spikes made).

## Notes for the main agent

- `.ai/research/INDEX.md` is not edited here (researcher rule). Add a line for this report.
- The only file written is `.ai/research/game-ui-options.md`.
