# Importer: project setup, assimp and ufbx use, runtime assets

Checked at: 856cba0 (2026-12-31)
Covers: `Teleios Engine.vcxproj`, `Sandbox/Sandbox.vcxproj`, `Tests/Tests.vcxproj`, `TeleiosEngine.props`, `TeleiosEngine.Common.props`, `Teleios Engine.sln`, `vcpkg.json`, `vcpkg-configuration.json`, `Src/Animation/*`, `Src/Scene/{ModelImporter,ModelMesh,FbxImporter}.*`, `Src/Graphics/RenderGraph/ParticleAssets.cpp`, `Src/Graphics/Bindables/Texture.cpp`, `Src/System/ContentPaths.cpp`, `Src/Audio/SteamAudio/{MiniaudioInclude.h,MiniaudioImplementation.cpp}`, `Src/Graphics/RenderGraph/RenderPass/Fullscreen/SkyboxPass.cpp`, `Sandbox/Src/*` (asset paths), `Sandbox/Sandbox.rc`, `Sandbox/Src/Launcher/LauncherView.cpp`, `Tests/Src/*` (asset paths), `ThirdParty/ufbx/*`, `Assets/` (sizes), `Build/Debug|Release` (DLL list), `vcpkg_installed/vcpkg/status`, `/c/vcpkg/scripts/buildsystems/msbuild/vcpkg.targets`.
Uncommitted at the time: `Teleios Engine.sln`, `Teleios Engine.vcxproj`, `Teleios Engine.vcxproj.filters`, `Tests/Tests.vcxproj`, `Tests/Tests.vcxproj.filters`, `Src/Serialization/`, `Tests/Src/SerializationTests.cpp`. Project files were read from `HEAD` (`git show HEAD:<file>`). The uncommitted diffs add entries only (sln: Tests config lines for ARM/x86; engine and Tests: one or three new items each), and nothing in this report depends on them.

Outdated since imported files (part 6 of milestone 2): the readers of source files and `TextureProcessor` are in `Importer/`, `TextureCache` is gone, and the engine loads models and textures through `Src/Assets/`. Recheck findings about those.

## Answer

**1. Project setup.** Three projects. The engine is a static library, Sandbox and Tests are console-style applications that reference it. Shared settings live in `TeleiosEngine.Common.props` (compiler, x64 only) and `TeleiosEngine.props` (vcpkg manifest, link libraries, runtime copy target). A new static library needs the engine's Globals, Configuration, property sheet imports and OutDir/IntDir pattern. A new console program additionally needs `..\TeleiosEngine.props` and a ProjectReference. Details under Findings.

**2. assimp.** Included directly in 8 Src files, 3 Tests files and 0 Sandbox files (the list is below, with line numbers). Release copies `assimp-vc143-mt.dll` beside the executable, Debug `assimp-vc143-mtd.dll`, plus its own dependencies `kubazip`, `minizip`, `pugixml`, `poly2tri` and `z` (zlib). Packages only there because of assimp: `rapidjson`, `stb`, `utfcpp`, `kubazip` (with an override in `vcpkg.json`), `minizip`, `polyclipping`, `pugixml`, `jhasse-poly2tri`. Of these, only `rapidjson` is included by engine code (`Src/Animation/GltfFile.h:2`). `zlib` stays, because freetype/libpng (imgui) also use it.

**3. ufbx** is vendored in `ThirdParty/ufbx/` (version 0.25.0), compiled as C by the engine project. Not a vcpkg package.

**4. Asset copy.** Debug reads from the source tree through `ContentPaths::SetAssetRoot("../../")`. Release copies `Assets/` by a robocopy post-build step of the engine library, and copies shaders with `CopyFileToFolders`. `Build/Content/` needs the same two things, plus a different Debug root (see Findings).

**5 and 6.** The runtime asset list is 61 files, 63,245,962 bytes (60.3 MiB) for `Sandbox`, and the Tests add 24 files, 3,204,923 bytes. Total 85 files, 66,450,885 bytes (63.37 MiB) including 48 model images (25.2 MB), the 23 MB HDR, and the 10 launcher pictures (332,545 bytes) which are not runtime files. Full list below.

## Findings

### 1. Project setup

**Solution** (`Teleios Engine.sln`, HEAD): three projects with GUIDs `Sandbox` `{7E3A9C52-1D4B-4F86-A0C7-5B2E8D9F4A13}` (`Sandbox\Sandbox.vcxproj`), `Teleios Engine` `{B468BB1E-5593-44B3-BB51-C679345AD8C5}`, `Tests` `{C3B1A6D4-5E72-4C19-9F0A-2D8B64E7A135}` (`Tests\Tests.vcxproj`). Each project has its configuration mapping lines in `ProjectConfigurationPlatforms`, including ARM/ARM64/x86 rows mapped to x64 or Win32. A new project needs a `Project(...)` block with a new GUID and its own mapping rows for Debug|x64 and Release|x64 (the rest is noise).

**Teleios Engine.vcxproj** (static library):
- `ConfigurationType` StaticLibrary, `PlatformToolset` v143, `CharacterSet` MultiByte for x64 (Unicode for Win32). `UseDebugLibraries` and `WholeProgramOptimization` (Release) are set per configuration.
- Imports `Microsoft.Cpp.Default.props`, then `Microsoft.Cpp.props`, then the `LocalAppData` user props, then `TeleiosEngine.Common.props` for x64 configurations only (lines 70 and 74).
- `OutDir` = `$(ProjectDir)Build\$(Configuration)\`, `IntDir` = `$(ProjectDir)Build\$(Configuration)\Bin\`, `TargetName` TeleiosEngine. `IncludePath` = `$(ProjectDir)Src`.
- `VcpkgEnableManifest` true, `VcpkgUseStatic` false (lines ~100-105). `VcpkgManifestRoot` is not set; it defaults to the project directory, which is the repo root.
- Items with `TurnOffAllWarnings`: `ThirdParty\ufbx\ufbx.c` (line ~320-325).
- Release `PostBuildEvent` (lines ~168-172): `robocopy "$(ProjectDir)Assets" "$(OutDir)Assets" /E /XO /FFT /NFL /NDL` plus `if %ERRORLEVEL% LSS 8 cmd /c exit 0`. No post-build step in Debug.
- Shaders: `CopyFileToFolders` items with `DestinationFolders $(OutDir)\Shaders` for Release|x64 (`Src\Shaders\*.hlsl`), `ExcludedFromBuild` in Debug.
- Agility SDK DLLs: `CopyFileToFolders` to `$(OutDir)D3D12\` (lines ~1055-1070).
- `Target CopyDlssRuntime` (AfterTargets Build, x64): copies `vcpkg_installed\x64-windows\x64-windows\bin\nvngx_dlss.dll` to `$(OutDir)`.

**Common.props** (`TeleiosEngine.Common.props`, imported after `Microsoft.Cpp.props`):
- `TeleiosEngineDir` = `$(MSBuildThisFileDirectory)`.
- `ExternalIncludePath` (x64) += `ThirdParty\agilitysdk\include;ThirdParty\ufbx`. This is how `#include <ufbx.h>` resolves, and also how the Agility headers are found.
- Debug|x64: `WarningLevel` EnableAllWarnings, `SDLCheck`, `ConformanceMode`, `LanguageStandard` stdcpplatest, `LanguageStandard_C` stdclatest, `AdditionalOptions` `/external:W0 /experimental:external`, `MultiProcessorCompilation`, `RuntimeLibrary` MultiThreadedDebugDLL, `TreatAngleIncludeAsExternal` true, `DisableAnalyzeExternal` true, `SupportJustMyCode` false.
- Release|x64: same warnings, `FunctionLevelLinking`, `IntrinsicFunctions`, `NDEBUG`, `/external:W0`. It does **not** set `RuntimeLibrary` (inferred: MSBuild default MultiThreadedDLL).

**TeleiosEngine.props** (imported by Sandbox and Tests, `..\TeleiosEngine.props`):
- Imports `TeleiosEngine.Common.props`. `IncludePath` = `$(TeleiosEngineDir)Src`.
- Vcpkg: `VcpkgEnableManifest` true, `VcpkgUseStatic` false, `VcpkgManifestRoot` = engine dir, `VcpkgInstalledDir` = `vcpkg_installed\x64-windows\`.
- Link (Debug and Release, x64): `AdditionalDependencies` d3d12.lib, dxgi.lib, ws2_32.lib, iphlpapi.lib, bcrypt.lib, Xinput.lib, hid.lib, setupapi.lib (Release also `$(CoreLibraryDependencies)`, COMDAT folding, `UseLinkTimeCodeGeneration`). Debug adds `GenerateDebugInformation`.
- `Target CopyTeleiosEngineRuntime` (AfterTargets Build) runs only when the application's OutDir differs from `$(TeleiosEngineDir)Build\$(Configuration)\`. It copies `ThirdParty\agilitysdk\bin\x64\D3D12Core.dll` and `d3d12SDKLayers.dll` to `$(OutDir)D3D12`, `nvngx_dlss.dll` to `$(OutDir)`, and `Src\Shaders\*.hlsl(i)` to `$(OutDir)Shaders`. For Sandbox and Tests the OutDir is `$(SolutionDir)Build\$(Configuration)\`, which is the engine's own folder, so this target does nothing for them.

**Sandbox/Sandbox.vcxproj**: `ConfigurationType` Application, x64 only. `OutDir` = `$(SolutionDir)Build\$(Configuration)\`, `IntDir` = `...\SandboxBin\`. `SubSystem` Windows, extra link libs `d2d1.lib;dwrite.lib;windowscodecs.lib;dwmapi.lib` (launcher). `ResourceCompile` `Sandbox.rc`, `Image` items for the 10 launcher JPGs. `ProjectReference` to `..\Teleios Engine.vcxproj`. No post-build step.

**Tests/Tests.vcxproj**: Application, x64 only, `SubSystem` Console. `OutDir` = `$(SolutionDir)Build\$(Configuration)\`, `IntDir` = `...\TestsBin\`. `ProjectReference` to the engine. Compiles four Sandbox files directly: `..\Sandbox\Src\UpscalingArguments.cpp`, `..\Sandbox\Src\Playground\PlayerCharacter.cpp`, `Vehicle.cpp`, `PlaygroundCourse.cpp`. No post-build step.

**vcpkg** (`vcpkg.json`, HEAD): `assimp`, `imgui` (freetype-svg, win32-binding, dx12-binding), `directxtk12`, `directxtex` (dx12), `directx-dxc`, `winpixevent`, `physx`, `steam-audio`, `nvidia-dlss`, `miniaudio`, `entt`, `doctest`; override `kubazip` 0.3.16. `vcpkg-configuration.json` adds the overlay `VcpkgPorts`.

**vcpkg auto-link** (inferred from `/c/vcpkg/scripts/buildsystems/msbuild/vcpkg.targets:120`): unless `VcpkgAutoLink` is false, every project that uses vcpkg adds `<installed>\lib\*.lib` to its `AdditionalDependencies`. Nothing in the repo names `assimp.lib`, so every executable already links assimp (and every other installed library) without an explicit entry. A new program therefore gets the libraries of its vcpkg dependencies without listing them.

**A new static library** (e.g. `Importer/`) needs, copied from the engine project: `ProjectGuid` (new), `RootNamespace`, the four ProjectConfiguration entries as needed, `Microsoft.Cpp.Default.props`/`Microsoft.Cpp.props` imports, the property sheet import of `TeleiosEngine.Common.props` for x64 (warnings, language standard, `/external:W0`), `ConfigurationType` StaticLibrary, `PlatformToolset` v143, `CharacterSet` MultiByte, `OutDir`/`IntDir` under `$(ProjectDir)Build\$(Configuration)\`, `TargetName`, the `Vcpkg` block with `VcpkgEnableManifest`, `VcpkgUseStatic` false, and **`VcpkgManifestRoot` set to the repo root** (it defaults to the project folder, where there is no manifest). The `.vcxproj.filters` file and the `.sln` entries are also needed. The engine does not reference `Importer` yet, so the solution order and `ProjectReference`s are a choice for the implementer.

**A new console program** (`AssetImporter`) needs the same, plus `Import Project="..\TeleiosEngine.props"` (or the Common and Vcpkg parts only) and `SubSystem` Console. Sandbox needs a `ProjectReference` to `AssetImporter` and a build step that runs `$(OutDir)AssetImporter.exe` before Sandbox links. For incremental behaviour, use `Inputs`/`Outputs` on the target. Sandbox's own OutDir is the solution's `Build\$(Configuration)\`, so the tool lands there.

### 2. assimp and ufbx in the tree

**Direct includes of assimp (file:line)**:
- `Src/Animation/AnimationImporter.cpp:10` `<assimp/Importer.hpp>`, `:11` `<assimp/scene.h>`, `:12` `<assimp/postprocess.h>`
- `Src/Graphics/RenderGraph/ParticleAssets.cpp:12` `<assimp/Importer.hpp>`, `:13` `<assimp/scene.h>`, `:14` `<assimp/postprocess.h>` (reads particle meshes; `ReadFile` at `:173`)
- `Src/Scene/FbxImporter.cpp:6` `<assimp/scene.h>`, `:7` `<assimp/material.h>` (FBX goes through ufbx, but builds an `aiScene`)
- `Src/Scene/ModelImporter.cpp:22` `<assimp/scene.h>`, `:23` `<assimp/GltfMaterial.h>`
- `Src/Scene/ModelMesh.cpp:13` `<assimp/scene.h>`
- Forward declarations only: `Src/Animation/AnimationImporter.h:10` `struct aiScene;` and `:14-16` `namespace Assimp { class Importer; }`; `Src/Scene/FbxImporter.h:5`; `Src/Scene/ModelImporter.h:9`.
- `Tests/Src/AnimationTests.cpp:14-16` (`Importer.hpp`, `scene.h`, `postprocess.h`), `Tests/Src/FbxImporterTests.cpp:9-10` (`scene.h`, `material.h`), `Tests/Src/SharedSkinTests.cpp:9-10` (`Importer.hpp`, `scene.h`). `AnimationTests.cpp:707-720` and `SharedSkinTests.cpp:172-175` use `Assimp::Importer` as the reference to compare against. `FbxImporterTests.cpp` checks `aiScene` contents.
- `Sandbox/`: no direct assimp include. Sandbox uses assimp only through the engine.

**Direct includes of rapidjson**: `Src/Animation/GltfFile.h:2` `<rapidjson/document.h>` (comment: "installed with assimp"). `GltfFile.cpp`, `GltfInterpolation.cpp` and `GltfInterpolation.h` use it through `GltfFile.h`, and `AnimationImporter.cpp:2-3` includes `GltfFile.h`/`GltfInterpolation.h`.

**Direct includes of other packages that are only there for assimp**: none. No file in `Src`, `Tests` or `Sandbox` includes zlib, minizip, zip, pugixml, poly2tri (jhasse), utfcpp, polyclipping, kubazip or stb. Grep of `stb_`, `stb/`, `vorbis` returned nothing in code.

**vcpkg dependency tree** (`vcpkg_installed/vcpkg/status`): `assimp` depends on `jhasse-poly2tri, kubazip, minizip, polyclipping, pugixml, rapidjson, stb, utfcpp, vcpkg-cmake, zlib`. `minizip` depends on `zlib`. `libpng` and `freetype` (imgui) depend on `zlib`, so zlib stays after assimp goes. Nothing else depends on pugixml, poly2tri or kubazip. stb, rapidjson, utfcpp and polyclipping are header-only or static (no DLL in `bin`).

**DLLs** (`vcpkg_installed/x64-windows/bin`, and `Build/<cfg>/Bin/vcpkg.applocal.log`):
- Release `Build\Release\`: `assimp-vc143-mt.dll`, `kubazip.dll`, `minizip.dll`, `pugixml.dll`, `poly2tri.dll`, `z.dll` (zlib; shared with `libpng16.dll` and `freetype.dll`).
- Debug `Build\Debug\`: `assimp-vc143-mtd.dll`, `kubazip.dll`, `minizipd.dll`, `pugixml.dll`, `poly2tri.dll`, `zd.dll`.
- Only assimp's own DLLs (not zlib): `assimp-vc143-mt(d).dll`, `kubazip.dll`, `minizip(d).dll`, `pugixml.dll`, `poly2tri.dll`.
- These are copied by vcpkg's applocal integration (the log lists them), not by the props. The props name none of them (`Teleios Engine.vcxproj` note on DLL copies, `upscaling-render-path.md` says the same).

**ufbx** (question 3):
- Vendored in `ThirdParty/ufbx/`, tracked in git: `ufbx.c` (33,331 lines), `ufbx.h` (`UFBX_HEADER_VERSION ufbx_pack_version(0, 25, 0)`, `ufbx.h:270`), `LICENSE`, `.gitattributes` with `* -text` ("vendored, kept byte for byte").
- Compiled by the engine project as C: `Teleios Engine.vcxproj` `ClCompile Include="ThirdParty\ufbx\ufbx.c"` (line ~320), `TurnOffAllWarnings`, `SDLCheck` false, `LanguageStandard_C` stdclatest (Common.props).
- Header found through `ExternalIncludePath` (`TeleiosEngine.Common.props`), used at `Src/Scene/FbxImporter.cpp:9` `#include <ufbx.h>`. The header is also listed in the engine project (`ClInclude`, line ~575).
- Not a vcpkg package. `vcpkg.json` has no ufbx entry. Tests and Sandbox get it through the engine library.

### 4. Asset copy in Release and Debug

- **Debug**: `Sandbox/Src/EntryPoint.cpp:46-49` (`#ifdef _DEBUG`) sets `ContentPaths::SetAssetRoot("../../")` and `SetShaderFolder("../../Src/Shaders/")`. The working directory is `Build\Debug\`, so `../../` is the repo root and assets and shaders are read from the source tree. Nothing is copied. Tests do the same (`Tests/Src/ContentPathsTests.cpp:14-18`, `AudioTestTools.cpp:41-47`).
- **Release**: `ContentPaths` root is "" (`Src/System/ContentPaths.cpp`, `AssetRoot()` default empty). The engine's Release post-build robocopies `Assets\` to `Build\Release\Assets\`. The shader `CopyFileToFolders` items copy `.hlsl` to `Build\Release\Shaders\`. The Agility DLLs go to `D3D12\`.
- **`ContentPaths::ResolveAsset`** (`Src/System/ContentPaths.cpp`, `ResolveAsset`) returns absolute paths unchanged and otherwise prepends the root. This is the only place where the root is applied.
- **Build/Content** would need: Release, a robocopy-style copy of `Build\Content\` to `Build\Release\Content\` (or the content root set to the folder beside the exe); Debug, a root of `../Content/` from `Build\Debug\` (because `Build\Content` is two levels from `Build\Debug` only via `../`, not `../../`). That root is a new value, `EntryPoint.cpp:48` and `Tests/Src/ContentPathsTests.cpp:16` both use `../../` today. `Build/` is in `.gitignore` (`/Build`), so the content folder will not be committed.

### 5. Runtime asset opens (file:line, path, loader)

Engine (`Src/`):
- `Src/Graphics/RenderGraph/RenderPass/Fullscreen/SkyboxPass.cpp:46`: `Texture::GetResource(graphics, "Assets/Images/wooden_studio_09_4k.hdr", ...)`. Loader: `Texture` (`.hdr` → `DirectXTex` HDR). Opened in the **constructor**, which runs for every application when `RenderGraph::Initialize` creates all passes (ARCHITECTURE.md section 4; so every graphical program opens this file at startup).
- `Src/Scene/ModelImporter.cpp:100`: `ContentPaths::ResolveAsset(filePath + fileName)` → `ModelFile` (assimp for `.obj` / `.gltf`, ufbx for `.fbx`; `AnimationImporter.cpp:217-241`). Every `Scene::AddModelFromFile` / `AddModelsFromFile` (`Scene.cpp:315-322`).
- `Src/Animation/AnimationImporter.cpp:302` (`LoadAnimationSet` → `ResolveAsset(path)`, `GltfInterpolation`) and `:381` (`LoadSharedSkins` → `GltfFile`, `.gltf` only).
- `Src/Scene/Material.cpp:44,54,70,78,86,100,110,122`: model material maps `filePath + m_properties.*MapPath` → `Texture::GetResource`. These are the textures the models refer to, opened through the same `Texture` loader.
- `Src/Scene/Material.h:78` / `Material.cpp:234`: `Material::CreateTextured(graphics, albedoPath, ...)` → `Texture` (used by Sandbox, see below).
- `Src/Graphics/Bindables/Texture.cpp:42`: `Texture` constructor `ContentPaths::ResolveAsset(path)`. Loader per extension (`Texture.cpp:660-690`): `.png .jpg .jpeg .bmp .gif .tif .tiff` → WIC; `.tga`; `.hdr`; `.dds`. A hand-made `.dds` next to the source is used as is (`Texture.cpp:429`).
- `Src/Graphics/RenderGraph/RenderPass/DecalPass.cpp:301`: `Texture::GetResource(graphics, path.c_str(), ...)` for decal albedo/normal paths (user data, not in the samples except `brickwall.jpg`).
- `Src/Graphics/RenderGraph/ParticleAssets.cpp:170-178` (`AddFile`, assimp `ReadFile(ContentPaths::ResolveAsset(path))`), `:264-290` (`GetTexture`, `Texture::GetResource`), `:300-310` (`GetMesh`). The engine's own smoke texture is `builtin:smoke` (`Src/Particles/ParticleDescription.h:92`), which is generated, not opened.
- `Src/Audio/SteamAudio/SteamAudioSystem.cpp:478` (`LoadClip`) → `SteamAudioClip` → miniaudio decoders (WAV, FLAC, MP3; decoded or streamed).
- `Src/Scene/FbxImporter.cpp:305-350`: `FindTexture` for textures next to an FBX file (no sample uses FBX now).

Sandbox (`Sandbox/`):
- `Sandbox/Src/SandboxApplication.cpp:13` (at start, `-models`): `Assets/Models/glTF/ABeautifulGame/glTF/ABeautifulGame.gltf`, scale 10. Loaded in `InitializeScene`.
- `Sandbox/Src/SandboxApplication.cpp:33` (`OnUpdate`, only when key P is pressed): `Assets/Models/glTF/DamagedHelmet/glTF/DamagedHelmet.gltf`.
- `Sandbox/Src/SandboxApplication.cpp:11-20`: commented out (nanosuit, sponza, Intel Sponza FBX and glTF). Not runtime, not in the list.
- `Sandbox/Src/AnimationSampleApplication.cpp:26` `foxModel = "Assets/Models/glTF/Fox/glTF/Fox.gltf"`: used for `m_fox` and the walking fox (both in `InitializeScene`, around lines 82-97), and by `AddModelsFromFile` for the crowd at `:151` (only when the crowd count is above 0).
- `Sandbox/Src/AnimationSampleApplication.cpp:90-93`: `CesiumMan.gltf`, `RiggedFigure.gltf`, `BrainStem.gltf`, `AnimatedCube.gltf` (`Assets/Models/glTF/<name>/glTF/<name>.gltf`).
- `Sandbox/Src/AnimationLayerSampleApplication.cpp:20` `characterModel = "Assets/Models/glTF/CesiumMan/glTF/CesiumMan.gltf"`, used at `:294` and `:404`.
- `Sandbox/Src/PhysicsSampleApplication.cpp:82` `Material::CreateTextured(graphics, "Assets/Images/brickwall.jpg", ...)` → `Texture`.
- `Sandbox/Src/WorldGraphicsSampleApplication.cpp:471` `bricks->albedoPath = "Assets/Images/brickwall.jpg"` → `DecalPass` → `Texture`.
- `Sandbox/Src/AudioSampleApplication.cpp:80` `soundDirectory = "Assets/Audio/"`; `:280-282` `Melody.wav`, `Melody.flac`, `Melody.mp3` (`ContentPaths::ResolveAsset` → `LoadClip`; the mp3 is streamed, `AudioLoadMode::Stream`). The clap of the sample (`:119`, `:394`) is generated in code, not a file.
- `Sandbox/Src/ParticleSampleApplication.cpp:68` `texturePath = particleSmokeTexture` (`builtin:smoke`, generated). No file.
- `Sandbox/Sandbox.rc:4-13` and `Sandbox/Src/Launcher/LauncherView.cpp:94-100,316-322` (`DecodeImage`, `FindResourceW(..., RT_RCDATA)`): 10 launcher pictures, **embedded in `Sandbox.exe` at build time**, read from the module's resources, not from files at runtime. They are still source inputs of the build (`Sandbox/Launcher/*.jpg`).
- `Sandbox/Src/Launcher/LauncherSamples.cpp` lists the samples; the pictures are `IDR_LAUNCHER_*`.
- `Src/Scene/EntityFactory.cpp:72` (`CreateModelWithLevels` → `level.path`): no caller in Sandbox or Tests (`git grep` found none).

Tests (`Tests/`):
- `Tests/Src/AnimationTests.cpp:193-198` (`Model(name)`: `Models/glTF/<name>/glTF/<name>.gltf` through `AudioTestTools::GetAssetPath` and `"Assets/"+file`), names at `:1007-1027`: `Fox`, `SimpleSkin`, `RiggedSimple`, `BrainStem`, `RecursiveSkeletons`, `CesiumMan`, `InterpolationTest` (`:951-953`).
- `Tests/Src/AnimationTests.cpp:705-709`: static models read by assimp as reference: `DamagedHelmet`, `BoxTextured`, `NormalTangentTest`, `Duck` (`../../Assets/Models/glTF/<name>/glTF/<name>.gltf`).
- `Tests/Src/AnimationTests.cpp:936`: `Assets/Models/glTF/Fox/glTF/Fox.gltf`.
- `Tests/Src/SharedSkinTests.cpp:35-42` and `:161` (`Fox`, `SimpleSkin`, `RiggedSimple`, `RiggedFigure`, `BrainStem`, `CesiumMan`), `:106,175` (`RecursiveSkeletons`).
- `Tests/Src/AnimationLayerTests.cpp:460`: `Assets/Models/glTF/Fox/glTF/Fox.gltf`.
- `Tests/Src/AudioPlaybackTests.cpp:94-113` (`check("Clap.wav")`, `Melody.wav`, `Melody.flac`, `Melody.mp3`), `:137`, `:646` (`Melody.wav`, `Melody.flac`). `GetAssetPath` in `Tests/Src/AudioTestTools.cpp:41-47`. `:120` `Audio/NoSuchFile.wav` must throw (not a file).
- `Tests/Src/ContentPathsTests.cpp:42-48`: `Assets/Images/brickwall.jpg` only as a string, never opened.
- `Tests/Src/FbxImporterTests.cpp`, `TextureCacheTests.cpp`: temp files written by the test, not `Assets/`.

### 6. Count and size of the referenced assets

Method: each `.gltf` root read as JSON, `buffers[].uri` and `images[].uri` followed (`.glb`, Draco, Meshopt, Embedded variants not used). Loose files added by path. Script: `C:\Users\Colgate\AppData\Local\Temp\claude\s\669512659153\scratchpad\closure.py` and `subsets.py`.

Roots:
- Sandbox: `glTF/ABeautifulGame/glTF/ABeautifulGame.gltf` (33 image entries, 1 bin, 35 files, 29,924,628 bytes), `glTF/DamagedHelmet/glTF/DamagedHelmet.gltf` (5 images, 7 files, 3,776,265 bytes), `glTF/CesiumMan/glTF/CesiumMan.gltf` (1 image, 3 files, 514,522 bytes), `glTF/Fox/glTF/Fox.gltf` (1 image, 3 files, 191,732 bytes), `glTF/RiggedFigure/glTF/RiggedFigure.gltf` (0 images, 2 files, 92,486 bytes), `glTF/BrainStem/glTF/BrainStem.gltf` (0 images, 2 files, 3,337,581 bytes), `glTF/AnimatedCube/glTF/AnimatedCube.gltf` (2 images, 4 files, 899,313 bytes).
- Tests only: `glTF/SimpleSkin` (0 images, 5 files, 3,336 bytes), `glTF/RiggedSimple` (2 files, 21,703 bytes), `glTF/RecursiveSkeletons` (2 files, 1,045,669 bytes), `glTF/InterpolationTest` (1 image, 3 files, 54,538 bytes), `glTF/BoxTextured` (1 image, 3 files, 8,868 bytes), `glTF/NormalTangentTest` (3 images, 5 files, 1,923,459 bytes), `glTF/Duck` (1 image, 3 files, 123,306 bytes).
- Loose: `Assets/Images/brickwall.jpg` (198,744 bytes), `Assets/Images/wooden_studio_09_4k.hdr` (23,306,429 bytes), `Assets/Audio/Melody.wav` (768,044), `Melody.flac` (138,443), `Melody.mp3` (97,775), `Clap.wav` (24,044; Tests only).

Totals:
- **Sandbox runtime**: 61 files, 63,245,962 bytes (60.3 MiB). Of which models 56 files, 38,736,527 bytes; loose 5 files, 24,509,435 bytes (the HDR is 23,306,429).
- **Tests additional**: models 23 files, 3,180,879 bytes; `Clap.wav` 24,044 bytes. Total for Tests: 24 files, 3,204,923 bytes (Melody and brickwall are shared with Sandbox).
- **All**: 85 files, 66,450,885 bytes (63.37 MiB). By type: 50 images (48,673,268 bytes; of which 48 are model textures, 25,168,095 bytes, plus brickwall and the HDR); 17 `.bin` (15,293,360 bytes); 14 `.gltf` (1,455,951 bytes); 4 audio (1,028,306 bytes).
- Model image entries: 42 in Sandbox models, 6 in Tests models (48 total, one per file; some files may be shared).
- Launcher pictures: 10 files, 332,545 bytes (embedded at build time, not in the 85).
- The Sandbox's commented-out Sponza and Intel Sponza models (`Assets/Models/sponza/`, `nanosuit/`, `intel_sponza/`) are not counted. `Assets/` has 1,340 files, of which 1,233 are under `Assets/Models/glTF` and the rest elsewhere; `Assets/` is about 1.2 GB in total.

## Inferred

- The DLL copy for assimp and its dependencies comes from vcpkg's applocal integration (the log at `Build/<cfg>/Bin/vcpkg.applocal.log` lists them), not from the repo's props. Rests on that log and the `vcpkg.targets` file.
- vcpkg auto-linking (`VcpkgAutoLink`, `vcpkg.targets:120`) is why no project names `assimp.lib`. Rests on that line. Not tested by building.
- A new static library needs `VcpkgManifestRoot` set to the repo root, because the default is the project's own folder (no manifest there). Rests on the props setting it for the engine only through `VcpkgManifestRoot`.
- Release does not set `RuntimeLibrary`, so it is the MSBuild default (MultiThreadedDLL). Rests on `TeleiosEngine.Common.props` (only the Debug block sets it).
- `SkyboxPass` is constructed in every application, so its HDR is opened at start-up (its constructor is called by `RenderGraph::Initialize`, ARCHITECTURE.md section 4).
- `Build/Content` for Debug would need the root `../Content/` relative to `Build/Debug`, which is the working directory (ARCHITECTURE.md: "The working directory must be `Build/<Configuration>/`").
- The number of unique model images (48) assumes the glTF `images[].uri` list is complete. `.gltf` files may also reference images in extensions (for example `KHR_texture_basisu`); none of the used files were checked for that.

## Unknown

- Whether the vcpkg applocal copy and the `Build/Release/Bin` log match a clean checkout (the log was read from an existing build, not rebuilt).
- Whether any asset is opened by a path built at run time from a list (for example a directory scan). None found in `Src/`, `Sandbox/`, `Tests/` by `git grep` of asset extensions and of `ResolveAsset`/`GetResource`/`AddModelFromFile`/`LoadClip`.
- Whether `Src/Graphics/Bindables/Texture.cpp` or `TextureCache.cpp` reads `Assets/` by name for anything besides the caller's path (not found).
- Whether the uncommitted changes to `Tests/Tests.vcxproj` or the engine project alter the lists above (the diffs were not studied; they add items only).
- The exact effect of `robocopy /XO` on a second build (copies only newer files, does not delete removed ones). Not tested.
