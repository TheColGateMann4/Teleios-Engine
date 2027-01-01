# Build times

Checked at: cbb44bd (2027-01-01), "Measured" at the commit which made builds faster
Covers: Teleios Engine.sln, Teleios Engine.vcxproj, Sandbox/Sandbox.vcxproj, Tests/Tests.vcxproj, Importer/Importer.vcxproj, AssetImporter/AssetImporter.vcxproj, Examples/MinimalApplication/MinimalApplication.vcxproj, TeleiosEngine.props, TeleiosEngine.Common.props, Src/Includes/CppIncludes.h, Src/Includes/WRLNoWarnings.h, Src/Includes/DirectXIncludes.h, Src/Includes/BindablesInclude.h, Src/Macros/ErrorMacros.h, Src/Error/ErrorHandler.h, Src/Graphics/Core/Graphics.h, Src/Scene/Scene.h, Src/Scene/Material.h, Src/Scene/Mesh.h, Src/Ecs/Registry.h, Src/Networking/Socket/Socket.cpp, Src/Audio/SteamAudio/MiniaudioImplementation.cpp
Uncommitted at the time: none in these files

**Changed since, with build speed work on 2027-01-01:** there is a precompiled header now, `/Fd999` and the header units of the engine are gone, and the command line takes 64-bit tools. "Measured" below has the effect. The tables further down describe the state before.

Method: the direct counts are Grep counts of `#include "..."` lines matched by file name. "Reach" was added by the main agent with a script which follows the includes from all 446 .cpp files, and changes come from `git log --since=2026-12-25` (159 commits). No builds were run and no build times were measured for these parts.

## Measured

Ryzen 9 7900X, 24 threads, 32 GB, nothing else building. One run each. "Before" is the command of BUILDING.md at `9241d2b`, "after" the same with `-m`. "Everything" starts without the folder of the configuration.

| Build | Before | After |
| --- | --- | --- |
| Debug, everything | 156 s | 65 s (90 s without `-m`) |
| Debug, nothing changed | 92 s | 2 s |
| Debug, `Scene.cpp` changed | 90 s | 10 s |
| Debug, `Scene.h` changed | 125 s | 35 s |
| Release, everything | failed after 468 s | 134 s (188 s without `-m`) |
| Release, `Scene.cpp` changed | failed after 380 s | 85 s |
| Release without `/GL`, everything | not measured | 99 s |
| Release without `/GL`, `Scene.cpp` changed | not measured | 13 s |

- **Every Debug build compiled all 303 files of the engine again.** It stopped when `/Fd999` and the header units were removed, both at once, so which one it was is not known.
- Headers listed as `ClCompile` become header units. MSBuild then gives `/Zc:preprocessor` to every file, which a precompiled header made without it refuses (C2855).
- With `/ZI`, `__LINE__` is no constant and needs a cast inside of braces (C2398). Header units had hidden that.
- `/Z7` instead of `/ZI` gained nothing (66 s), so Edit and Continue stays.
- MSBuild of the command line took the 32-bit linker. In Release it ran out of memory, and `Tests.exe` failed with C1002.
- **`-t:Rebuild` deleted installed packages.** vcpkg records the DLLs it copied by their path in `vcpkg_installed`, and Clean deletes what is recorded. On `master` the rebuild of `AssetImporter` alone took 7 of 30 debug DLLs. `KeepTeleiosPackages` in `TeleiosEngine.props` deletes the record before Clean reads it.
- Release spends most of its time in the linker, which generates the code of the engine for each of the three programs.

## Answer

1. Settings and projects (tables below). No precompiled header anywhere. /MP, /GL and LTCG only in the x64 configurations, /GL only in Release. Incremental linking is not set in any file.
2. Direct include counts for the headers measured are below. CppIncludes.h is the hub: 436 of 446 .cpp files reach it. See "Reach and changes".
3. Scene.h by far: 36 commits, each compiling 123 files again. See "Reach and changes".
4. Candidates: the std, Windows, DirectX and WRL block of CppIncludes.h and DirectXIncludes.h. Obstacles: NOSOUND and the NO* macros in CppIncludes.h, NOMINMAX and winsock2 first in Socket.cpp, the STB and MINIAUDIO macros in MiniaudioImplementation.cpp, which must not include CppIncludes.h. One .c file in the vcxproj files (ufbx.c, Importer only).
5. Forward-declaration candidates for Scene.h, Graphics.h, Material.h and Mesh.h are listed below, with the includes that are value members kept apart.
6. Microsoft docs say: /MP does not apply to link-time code generation; /Yc is incompatible with /MP; /GL is off by default and must be enabled; warnings in external headers are controlled by /external:Wn. The docs read do not say how warnings from PCH content are reported.

### Reach and changes

Headers by the work their changes caused (reach times commits):

| Header | .cpp files which reach it | Commits since 2026-12-25 |
| --- | --- | --- |
| Scene/Scene.h | 123 | 36 |
| Graphics/RenderGraph/RenderGraph.h | 125 | 14 |
| Scene/Material.h | 142 | 12 |
| Graphics/Bindables/BindableTypes.h | 231 | 7 |
| Graphics/Core/Graphics.h | 125 | 12 |
| Graphics/Core/Renderer.h | 125 | 10 |
| Scene/SceneLimits.h | 137 | 8 |
| Graphics/Core/CommandList.h | 200 | 5 |

Widest reach of engine headers: ErrorHandler.h 339, ErrorMacros.h 324, Entity.h 244, OcclusionPrimitives.h 238, JobSystem.h 234, DescriptorAllocator.h 233. They hardly change.

Headers which never change, by reach: CppIncludes.h 436 (with the standard headers and windows.h), DirectXIncludes.h 282, WRLNoWarnings.h 238, functional 294, filesystem 256, DirectXMath.h 243, dxcapi.h 148, entt/entity/registry.hpp 135.

### Q1 projects

| Project (sln line) | Type | .cpp files | Depends on | Notes |
| --- | --- | --- | --- | --- |
| Teleios Engine (`Teleios Engine.sln`:8) | StaticLibrary | 303 in vcxproj, 303 .cpp in Src | none | 306 ClCompile entries, 3 of them headers (`Teleios Engine.vcxproj`:327, 337, 338) |
| Sandbox (:6) | Application (`Sandbox.vcxproj`:22, 28) | 50 in vcxproj, 50 in Sandbox/Src | Engine (`Sandbox.vcxproj`:212) | SubSystem Windows (:48) |
| Tests (:10) | Application (`Tests.vcxproj`:22, 28) | 82 in vcxproj: 78 in Tests/Src, 4 in Sandbox/Src (`Tests.vcxproj`:110-113) | Importer (:144), Engine (:147) | SubSystem Console (:51) |
| Importer (:12) | StaticLibrary (`Importer.vcxproj`:22, 28) | 14 .cpp + `ThirdParty/ufbx/ufbx.c` (:65) | none | ProgramDatabase (:47); ufbx.c has TurnOffAllWarnings (:67-68) |
| AssetImporter (:14) | not read | 1 | Importer (:58), Engine (:61) | |
| Examples/MinimalApplication | not in sln | 1 | Engine (:60) | |

Settings in the shared files:
- `Teleios Engine.vcxproj`: WPO true for Release|Win32 (:39) and Release|x64 (:54). StaticLibrary (:30, 36, 43, 51). Debug|x64 adds `/Fd999` (:138). WarningLevel Level3 only for the Win32 configs (:108, 120); the x64 item groups (:134-174) set none.
- `TeleiosEngine.Common.props`: x64 only (conditions at `Teleios Engine.vcxproj`:70, 74). EnableAllWarnings (:12, 28). MultiProcessorCompilation true (:19, 37). Debug only: TreatAngleIncludeAsExternal (:21), DisableAnalyzeExternal (:22), MultiThreadedDebugDLL (:20). `/external:W0 /experimental:external` (:18) and `/external:W0` (:36). stdcpplatest (:16, 34).
- `TeleiosEngine.props` (apps): Release LinkTimeCodeGeneration UseLinkTimeCodeGeneration (:30), EnableCOMDATFolding (:27), OptimizeReferences (:28), GenerateDebugInformation (:21, 31). Release WPO in Sandbox (:31), Tests (:31), Importer (:31).
- No `PrecompiledHeader`, `IncrementalLink` or `DebugInformationFormat` in the engine, Sandbox or Tests files. Those use toolset defaults (inferred).

### Q2 direct include counts (Src, all files; cpp-only in brackets)

| Header | Direct includers |
| --- | --- |
| Includes/CppIncludes.h | 202 [14] |
| Macros/ErrorMacros.h | 173 [167] |
| Graphics/Core/Graphics.h | 83 [80] |
| Includes/DirectXIncludes.h | 86 |
| Scene/Scene.h | 44 [33] |
| Includes/BindablesInclude.h | 29 |
| Includes/WRLNoWarnings.h | 28 |
| Graphics/Bindables/Bindable.h | 27 |
| Graphics/Resources GraphicsBuffer/GraphicsResource/GraphicsTexture.h | 40 |
| Ecs/Registry.h | 14 |
| Scene/ComponentTypes.h | 9 |
| Error/ErrorHandler.h | 8 |
| Scene/Material.h | 15 |
| Graphics/Bindables/Texture.h | 13 |
| Graphics/Bindables/Shader.h | 6 |
| Scene/Mesh.h | 9 |
| System/Log.h | 6 |

Heavy libraries pulled in, from the headers above:
- CppIncludes.h: `<cmath> <memory> <vector> <string> <map> <initializer_list> <optional> <functional> <chrono> <unordered_map> <array> <filesystem> <span> <typeindex> <bitset>` (:17-31), `<windows.h>` (:62), NO* macros before it (:34-60), `#undef` of min/max/LoadImage after it (:87-91).
- DirectXIncludes.h: `<d3d12.h> <DirectXMath.h> <dxgi1_6.h>` (:2-4).
- WRLNoWarnings.h: `<wrl.h>` (:3) inside a 4265 pragma pair (:2, 4).
- Registry.h: `<entt/entity/registry.hpp>` (:7). Other libraries come from individual headers: imgui (many Scene and Graphics .cpp), DirectXTex (Texture.cpp, Graphics.cpp), phonon (SteamAudio headers), PhysX `physx/PxPhysicsAPI.h` (Physics/PhysX headers), RmlUi (Ui/RmlUi).

Through others: see "Reach and changes".

### Q3

See "Reach and changes".

### Q4 PCH candidates and obstacles

Candidates: CppIncludes.h (std, windows.h), DirectXIncludes.h (d3d12, DirectXMath, dxgi1_6) and WRLNoWarnings.h (wrl.h). Inferred reach of CppIncludes.h: ErrorHandler.h includes it (`ErrorHandler.h`:2), ErrorMacros.h includes ErrorHandler.h, and 166 .cpp include ErrorMacros.h directly, so nearly all 303 engine .cpp reach it. The .cpp that do not are MiniaudioImplementation.cpp (on purpose); Socket.cpp reaches it after winsock2.

Obstacles:
- `CppIncludes.h`:34-60 defines NO* macros (NOSOUND at :48) before windows.h. `MiniaudioImplementation.cpp`:1 says it must not include CppIncludes.h for this reason.
- `Socket.cpp`:3-6 define NOMINMAX and include winsock2.h, ws2tcpip.h and mswsock.h before any engine header; the comment at :1-2 says windows.h would conflict. A PCH included first would break this order unless it leaves out windows.h.
- `MiniaudioImplementation.cpp`:3-6 and :29 define STB_VORBIS_HEADER_ONLY and MINIAUDIO_IMPLEMENTATION and `#include <stb_vorbis.c>`. It is a .cpp that includes a .c file.
- `CppIncludes.h`:64-81 has _DEBUG-only console macros. Debug and Release differ in Common.props (TreatAngleIncludeAsExternal, MultiThreadedDebugDLL on Debug only).
- `CppIncludes.h`:5, 8, 11 are pragma warning disables, and `DirectXIncludes.h`:15-29 define a static GUID and a static function in every translation unit, which a PCH would copy.
- `DualSenseBackend.cpp`:4-6 and `XInputBackend.cpp`:3 include hidsdi.h, setupapi.h and Xinput.h; these are not in CppIncludes.h.
- No pch.h, stdafx.h or similar file exists under Src, Sandbox/Src or Tests/Src (Glob, no result).
- `.c` files in the vcxproj files: only `ThirdParty/ufbx/ufbx.c` (Importer.vcxproj:65). The engine has none; stb_vorbis.c is included by a .cpp (above).
- Settings that differ: Importer sets DebugInformationFormat explicitly (:47); no project sets a PCH; Win32 engine configs have no /MP (Common.props is x64 only).

### Q5 forward-declaration candidates (includes used only as pointer, reference or declaration; not judged)

Scene.h (includes :2-13, 15-35, 37):
- Only in declarations or default arguments: Graphics/Bindables/ConstantBuffer.h (CachedConstantBuffer as shared_ptr, Scene.h:401, :416; defined ConstantBuffer.h:88), Physics/PhysicsTypes.h (PhysicsBodyDescription by value in a declaration, Scene.h:179; defined PhysicsTypes.h:29), Audio/AudioGeometry.h (AudioMeshDescription Scene.h:219, AudioGeometryMesh Scene.h:221; defined AudioGeometry.h:12, :6), Audio/AudioReverbVolume.h (Scene.h:224 with `= {}`), Audio/AudioSource.h (Scene.h:216 with `= {}`), Scene/Coroutine.h (Coroutine by value, Scene.h:246-247; defined Coroutine.h:41), Graphics/Core/Pipeline.h (Pipeline& only, Scene.h:305-311), Systems/LightSystem.h (ShadowView in std::vector, Scene.h:108, :381; defined LightSystem.h:19), Systems/AnimationSystem.h (SceneAnimationEvent in vector and const ref, Scene.h:208, :423; defined AnimationSystem.h:12), Scene/RenderTextureView.h (in vector, Scene.h:113, :383).
- By value as members (not forward-declarable): Registry.h (:361), SystemScheduler.h (:362), SceneInspector.h (:363), ParticleSystem.h (:364), LodSelection.h (:386), ShadowViewCache.h (:382), SceneIndexAllocator.h (:403), SkinMatrixStorage.h (:407), TransformHistory.h (:412), CameraHistory.h (:413), InstancePropertiesStorage.h (:404), TimerScheduler.h (:438), CoroutineScheduler.h (:439), PostProcessSettings.h (:395), DebugDraw.h (:396, inline function at :126), LightData.h (:397), TerrainSettings.h (:394), Material.h (MaterialData in std::map, :432).
- Not verified: Scene/SceneLimits.h (no name from it found in the text of Scene.h).

Graphics.h (includes :2-23):
- Pointer, reference or unique_ptr/shared_ptr only: Error/InfoQueue.h (`unique_ptr<InfoQueue>` :137 under _DEBUG, pointer :101), Graphics/Imgui/ImguiManager.h (`unique_ptr` :139, pointer :89), Graphics/Bindables/RenderTarget.h (shared_ptr :92-93, :142-143, :147), Graphics/Bindables/DepthStencilView.h (shared_ptr :94, :98, :144, :148), Graphics/TargetSize.h (enum by value in a declaration :109).
- Value members (not forward-declarable): DeviceResources (:122), ConstantBufferHeap (:123), DescriptorHeap (:125), FrameResourceDeleter (:126), Renderer (:127), Profiler (:128), GraphicsBufferAllocatorManager (:129, also pointer :81), UploadRing (:130), PreparedResources (:131), TemporalState (:132), UpscalingSystem (:133). Fence.h is a std::vector member (:140).
- Uses with no declaration in this file: `Scene&` at :48 (Scene is not forward-declared in Graphics.h), `BufferHeap` at :86 and :124 (not included here).
- Graphics/Core/RootSignature.h: no use in the text of the header (inferred).

Material.h (includes :2-8):
- Declarations only: Graphics/Core/PreparedResources.h (`PreparedHandle` by value as return, :66; defined PreparedResources.h:40).
- Value or struct members: DirectXIncludes.h (XMFLOAT values), Graphics/Bindables/Shader.h (ShaderType and ShaderMacro in MaterialResources, :34-36, :42-46), BindableContainer.h (MeshBindableContainer value, :141), RasterizerState.h (ObjectRasterizerStateOptions value, :148), Scene/MaterialProperties.h (:143), TextureSettings.h (TextureType enum value, :29).

Mesh.h (includes :2-4):
- CppIncludes.h (containers), RenderTechnique.h (`std::vector<RenderTechnique>` value member :66, references :22, :30, :33), Material.h (nested names `MaterialResources::Shader` at :37, which need the full class, not a forward declaration).
- Renderer and InputLayout are forward-declared in the file (:6-7); RenderGraphicsGeometryStep (:57, :59) is used without a declaration in this file.

### Q6 Microsoft documentation

- PCH: https://learn.microsoft.com/en-us/cpp/build/creating-precompiled-header-files
  - /Yu: "the compiler ignores all preprocessor directives (including pragmas) that appear in the source code that will be precompiled."
  - /D macros must match between the compilation that created the PCH and the current one; "The state of defined constants isn't checked."
  - Pragmas retained in a PCH include `warning`, `inline_recursion` and `optimize`.
  - The page says nothing about warnings emitted from PCH content.
- /MP: https://learn.microsoft.com/en-us/cpp/build/reference/mp-build-with-multiple-processes
  - "The /MP option applies to compilations, but not to linking or link-time code generation."
  - /Yc is in the incompatible list: with it the compiler issues D9030 and ignores /MP.
  - "Don't specify the same source file multiple times on a command line."
- /GL: https://learn.microsoft.com/en-us/cpp/build/reference/gl-whole-program-optimization
  - "Whole program optimization is off by default and must be explicitly enabled."
  - "Without whole program optimization, optimizations are performed on a per-module (compiland) basis."
  - "If you compile your program with /GL and /c, you should use the /LTCG linker option."
  - The page does not say what Release without /GL and /LTCG changes for tests or build time.
- /external: https://learn.microsoft.com/en-us/cpp/build/reference/external-external-headers-diagnostics
  - "/external:anglebrackets: Treats all headers included by #include <header> ... as external headers."
  - "/external:W0 effectively turns off warnings for external headers."
  - Pragmas "can still override the default warning level you set for external headers."

## Findings

- No PCH setting or pch file in any project (`Teleios Engine.vcxproj`, `TeleiosEngine.props`, `TeleiosEngine.Common.props`, Sandbox, Tests, Importer, AssetImporter; Glob of pch/stdafx under Src: none).
- `TeleiosEngine.Common.props`:18-19 and :36-37 add `/external:W0` and MultiProcessorCompilation for x64 Debug and Release.
- `CppIncludes.h`:4-11 pragma warning disables; :34-60 NO* macros; :62 windows.h.
- `Socket.cpp`:3-6 NOMINMAX and winsock first; `MiniaudioImplementation.cpp`:1-6, 29.
- `ErrorMacros.h`:2 and `ErrorHandler.h`:2 (CppIncludes reached through error macros).

## Inferred

- Nearly all 303 engine .cpp reach CppIncludes.h and DirectXIncludes.h, because ErrorMacros.h (166 .cpp direct) leads to ErrorHandler.h, which includes CppIncludes.h.
- Release x64 of the engine uses /GL because of WholeProgramOptimization (`Teleios Engine.vcxproj`:54); the Sandbox and Tests link uses LTCG (`TeleiosEngine.props`:30).
- Incremental link: not set, so toolset defaults apply (on for Debug, off for Release).

## Unknown

- Whether the AssetImporter project is an Application or a library, and its settings: not read.
- Whether warnings inside a PCH are reported per translation unit: not stated in the docs read.
- SceneLimits.h use in Scene.h, and RootSignature.h use in Graphics.h: not verified.
- Compile and link times and the effect of removing /GL and /LTCG: not measured.
- TeleiosEngine.Content.targets: not read.
