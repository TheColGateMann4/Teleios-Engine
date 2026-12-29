# Unturned (U3-SDK) engine requirements

Checked at: U3-SDK commit b54458b (2026-12-29). Teleios Engine not inspected; this report describes what the game needs from an engine and does not cover Teleios source.
Covers: `C:\Projects\U3-SDK\Assets\Runtime`, `C:\Projects\U3-SDK\Assets\Tests`, `C:\Projects\U3-SDK\Assets\Editor\Assembly-CSharp-Editor\Tests`, `C:\Projects\U3-SDK\Assets\Game\Sources\Shaders`, `C:\Projects\U3-SDK\Assets\Resources`, `C:\Projects\U3-SDK\ProjectSettings`
Uncommitted at the time: not checked (no shell in this run). `.git/refs/heads/main` resolves to b54458b.

Paths below are relative to `C:\Projects\U3-SDK\Assets\Runtime\` unless absolute. `A` means `Assembly-CSharp\`. Line numbers are from the files as read.

## Answer

1. **Asset loading.** Content is Unity AssetBundles. Legacy per-asset `.unity3d` files and newer "master bundles" (`.masterbundle` plus a `.dat` config) are loaded with `AssetBundle` APIs. Game definitions (items, vehicles, objects, spawns, etc.) are plain-text `.dat` files, parsed by `UnturnedDat/`. The repo contains no vanilla bundles or `.dat` content; vanilla content comes from the installed Steam game's `Bundles/` folder. Unity-only formats: `.unity3d` / `.masterbundle`, Unity-serialized assets, ShaderLab `.shader`. Readable custom binaries: `.foliage`, `.bin` (holes), `.heightmap` (layout not read). See Findings 1.1 to 1.9.

2. **Physics.** Players, zombies and animals use Unity `CharacterController` with custom move/overlap logic. Vehicles use `WheelCollider` on Rigidbodies. Ragdolls use `CharacterJoint` only. Mesh colliders are used for navigation, roads and debris. Terrain uses `TerrainCollider`. Triggers use `OnTriggerEnter`/`OnTriggerStay`. Collision masks are named bit-mask constants in `Unturned/Utils/RayMasks.cs`. There is no `Physics.Simulate`, `Physics.SyncTransforms` or `autoSimulation` anywhere in Runtime. Rigidbody interpolation is set on items, rubble and wheels.

3. **Terrain, foliage, water.** Tile is 1024 m horizontal, 2048 m vertical; heightmap 257 samples (4 m step); splatmap 256 texels; 2 splat textures x 4 channels = 8 layers per tile; holes are 256x256 bits per tile. Saved as `Landscape/Heightmaps/*.heightmap` and `Landscape/Holes/*.bin`. Foliage is drawn with `Graphics.DrawMeshInstanced`-style batches (up to 1023 instances per call per a comment); storage is binary `.foliage`. Water is a material on water tile renderers with planar reflection toggle, and water volumes use trigger callbacks.

4. **Rendering.** Both forward and deferred paths exist in shader folders. Decals use a `CommandBuffer` injected before lighting into the G-buffer, so the deferred path is required for decals. Post-processing uses URP/HDRP-free Unity PostProcessing (`PostProcessVolume`) with AO, bloom, color grading, vignette, chromatic aberration and lens dirt. Custom shaders: 67 `.shader` under `Game/Sources/Shaders` plus 3 under `A/CustomPostProcess`, and 8 `.cginc` includes. Sun and moon are directional transforms; lights are point/spot objects. LOD groups are used. Scopes use render targets and a scope camera. Sky, fog, rain/snow, clouds, stars and aurora are custom shaders.

5. **Animation.** Legacy `Animation` component with `AnimationState` layers and mixing transforms (`A/Unturned/Characters/CharacterAnimator.cs`). No Mecanim `Animator` controllers found in Runtime. First-person and lean are transform edits in `PlayerLook`.

6. **Audio.** Pooled `AudioSource` components with 2D/3D chosen by `spatialBlend`, linear rolloff, default `AudioMixerGroup`, one-shot handles with stop/release, Doppler disabled unless opted in. Mixer parameters are exposed as options. Reverb-zone and streamed-music code exists but was not fully read.

7. **UI (Glazier).** An abstract `IGlazier` factory with ~30 `Create*` methods plus capability flags, implemented by three backends: IMGUI, uGUI, UI Toolkit. A new backend needs the factory, the `ISleek*` element interfaces and the capability flags. Backend choice: editor preference, then `-Glazier` command line, then uGUI default.

8. **Networking.** `SDG.NetTransport` defines client/server transport interfaces. Three implementations: SteamNetworking, SteamNetworkingSockets, and SystemSockets (namespace seen; folder not located). `SDG.NetPak` serializes messages. `NetGen` (Editor) generates enum and invokable method code in `A/NetGen/`. Steamworks is used heavily (lobbies, workshop, economy, voice, stats, achievements, cloud). Dedicated server is a separate build define (`DEDICATED_SERVER`) with no UI/audio/rendering paths. A headless engine would still need asset loading, physics and networking.

9. **Scripting.** About 183 lines declare `: MonoBehaviour` across about 180 files (count from grep, not all runtime). Coroutines are used for asset loading and startup. Server plugins are .NET assemblies loaded at runtime by `Framework/Modules` (`Assembly.Load`/`LoadFile`, `Activator.CreateInstance` of `IModuleNexus`). Reflection drives asset type creation and NetInvokable discovery.

10. **Unity-free candidates.** `SDG.NetTransport` (0 of 5 files use UnityEngine), `SystemEx` (0 of 18), `UnturnedDat` (22 of 26), `SDG.NetPak` (7 of 11 core/Steamworks/System files; the 4 Unity- or System-Ex serializers are the exceptions). `HostBans` and `LiveConfig` have one file each using UnityEngine; other files not checked. Tests: `Assets/Tests` has 26 files (`SDG.NetPak` 9, `UnturnedDat` 17). Editor tests (`Assets/Editor/Assembly-CSharp-Editor/Tests`) have 15 NUnit files.

11. Not requested as a plan; no recommendations included.

## Findings

### 1. Asset loading

- 1.1 Legacy per-asset bundles are `.unity3d`. Version constants: UNITY_5 = 1, UNITY_2017_LTS = 2, up to NEWEST = 6 (`Unturned/Bundles/Assets.cs:30-55`).
- 1.2 Master bundle config reads `Asset_Bundle_Name`, `Asset_Prefix`, `Master_Bundle_Version` (`Unturned/Bundles/MasterBundleConfig.cs:20-41`); valid versions 2 to 6 (lines 43-50); the bundle must sit beside the config (lines 52-56).
- 1.3 Bundles load with `AssetBundle.LoadFromFile` (`Unturned/Bundles/Bundle.cs:303`), with platform-specific file name variants for macOS and Linux (`Bundle.cs:285-299`). Master bundles load asynchronously with `LoadFromMemoryAsync` (`MasterBundleConfig.cs:293-296`).
- 1.4 `Resources.Load` is the fallback for non-bundle "resource" objects (`Bundle.cs:229-233`). `Assets/Resources` in the repo contains UI fonts and a PanelSettings asset only.
- 1.5 `core.masterbundle` resolves from the Steam install's `Bundles/` folder in editor/development builds (`MasterBundleConfig.cs:127-151`, `:168-199` for the hash file). Search locations: game `Bundles/` with Steam install fallback (`Assets.cs:2319-2334`), subscribed workshop items (`:2016-2037`), Sandbox folders (`:2043-2069`), map `Bundles/` folders (`:2075-2098`).
- 1.6 `.dat` asset files are parsed by `LoadFile` (`Assets.cs:1203-1524`): GUID, Metadata.Type, legacy 16-bit ID, `Master_Bundle_Override`, `Exclude_From_Master_Bundle`, `Bundle_Override_Path`. Falls back to a per-asset `.unity3d` (`:1402`).
- 1.7 `.dat` text format: tokenizer, parser, writer (`Runtime/UnturnedDat/DatTokenizer.cs`, `DatParser.cs`, `DatWriter.cs`). Unity-independent except four files.
- 1.8 Hash checks: client and server compare asset hashes; a mismatch kicks the client (`Assets.cs:2666-2773`); GUID-unknown kicks at `:2638-2662`.
- 1.9 Repo search for `*.unity3d`, `*.masterbundle`, `*.dat`, `*.hash`, `*.asset`, `*.content` found only ProjectSettings assets, Resources UI fonts, and `Game/Sources/Scenes/Menu_Fallback_Terrain.asset`. No vanilla content in the repo.
- 1.10 Custom landscape/foliage binaries: heightmap path `Landscape/Heightmaps/Tile_X_Y[suffix].heightmap` (`Framework/Landscapes/LandscapeTile.cs:208`, `:345`); holes `Landscape/Holes/Tile_X_Y.bin` (`:404`, read at `:278-312`: version byte, then 256 rows of 32 bytes, 8 bits per byte, plus SHA1 hash). Foliage `Foliage/Tile_x_y.foliage` via BinaryReader/Writer (`Framework/Foliage/FoliageStorageV1.cs:76-142`; V2 at `FoliageStorageV2.cs:37-40`, `:303`, `:543`).
- 1.11 Command-line flags: `-SkipAssets`, `-NoDeferAssets`, `-ValidateAssets`, `-ParseAssetMetadata`, `-ResaveAssets`, `-AggressiveGC` (`Assets.cs:225-280`). `-LoadCoreAssetBundleFromSteamInstall` is editor/dev only (`:283`).
- 1.12 Loading runs on a worker thread (`Unturned/Bundles/AssetsWorker.cs:21`, `:88-107`), with main-thread pacing at about 20 fps (`Assets.cs:2230-2241`). Startup opens scene `Menu` (`:2440`).
- 1.13 Redirector assets: loop guard of 32 (`Assets.cs:480-515`).

### 2. Physics

- 2.1 Player controller: `PlayerMovement.cs:110` (property), `:2000` (GetComponent CharacterController), moves via `CheckedMove` at `:1131`, `:1152`, `:1169`, `:1343`. CheckedMove is in `Unturned/Utils/CharacterExtension.cs:94`. Overlap recovery flag `CharacterExtension.cs:293`, default off. Deferred collision toggles `:213-265`. Teleport disables and re-enables the controller (`Player/PlayerInput.cs:1316`).
- 2.2 Server-side lag compensation via capsule history: `Player/CapsuleHistory.cs:37-89`; used at `Player/Player.cs:1024`, `PlayerInput.cs:1537`.
- 2.3 Zombies and animals also use CharacterController (`Zombies/Zombie.cs:1730`, `:3211`, `:3404`; `Animals/Animal.cs:179`, `:1289`; `Zombies/NonPathfindingZombieMovementComponent.cs:79`).
- 2.4 Vehicles: `Interactable/InteractableVehicle.cs` (WheelCollider use at `:1018`, `:1464-1482`, `:5780-5793`); wheel wrapper `Interactable/Wheel.cs:111-112`, Rigidbody interpolation `:320`, WheelCollider API call caching `:1049-1068`. Wheel config and paths in `Unturned/Bundles/VehicleAsset.cs:217-240`, `:601`, `:856-859`. Tire layer `RayMasks.cs:74`, `BLOCK_TIRE` at `:139`.
- 2.5 Ragdolls: `Unturned/Tools/RagdollTool.cs:33`, `:105` (CharacterJoint list). No `HingeJoint`, `ConfigurableJoint`, `FixedJoint` or `SpringJoint` found in Runtime.
- 2.6 Mesh colliders: navigation meshes must be read/write (`Unturned/Bundles/ObjectAsset.cs:834-844`); non-convex MeshCollider on items is an error (`ItemAsset.cs:1068-1071`); roads add MeshColliders at runtime (`Level/Road.cs:1059`); debris (`Managers/StructureManager.cs:549`).
- 2.7 Terrain collider: `Framework/Landscapes/LandscapeTile.cs:99`, `:804`. Holes modified by `LandscapeHoleVolumeManager.cs:90`, `:135`, `:147`.
- 2.8 Triggers: `OnTriggerEnter` in about 30 files, for example `Framework/Devkit/KillVolume.cs:56`, `Framework/Water/WaterVolume.cs:291`, `Unturned/Interactable/Bumper.cs:53`, `Unturned/Level/VolumeTeleporter.cs:38`, `Unturned/Throwables/Rocket.cs:56`, `Unturned/ModHooks/CollisionEventHook.cs:42`. `OnTriggerStay`: `Unturned/Level/Messager.cs:14`. `OnCollisionEnter`: only `Unturned/Throwables/Carepackage.cs:57`.
- 2.9 Layers: 29 named layer bits in `RayMasks.cs:48-77` (DEFAULT, PLAYER, ENEMY, VEHICLE, BARRICADE, STRUCTURE, ITEM, RESOURCE, LARGE, MEDIUM, SMALL, ENVIRONMENT, GROUND, GROUND2, CLIP, NAVMESH, TIRE, TRAP, VIEWMODEL, ...). Composite masks `RayMasks.cs:79-189` (e.g. CHARACTER_CONTROLLER_MOVE at `:179`, BLOCK_* per query). The `LayerMasks` class was not located (see Unknown).
- 2.10 Physics query wrappers: `Unturned/Utils/PhysicsEx.cs:28-67` (Raycast, SphereCast).
- 2.11 Interpolation: `Unturned/Managers/ItemManager.cs:496`, `Unturned/Level/ResourceSpawnpoint.cs:286`, `Unturned/Interactable/InteractableObjectRubble.cs:339`, `Wheel.cs:320`. Set to None at `InteractableVehicle.cs:3809`.
- 2.12 No `Physics.Simulate`, `Physics.SyncTransforms`, `autoSimulation`, or `autoSyncTransforms` in Runtime (grep returned nothing).

### 3. Terrain, foliage, water

- 3.1 Tile: `Framework/Landscapes/Landscape.cs:19` (TILE_SIZE 1024), `:21` (TILE_HEIGHT 2048).
- 3.2 Heightmap: `:23-25` (257 samples, 256 cells, 4 units per cell). Heights scaled by TILE_HEIGHT (`:148`).
- 3.3 Splatmap: `:27-30` (256 texels, 4 units per texel). Layers: `:32-34` (SPLATMAP_COUNT 2 x CHANNELS 4 = 8). Basemap 256 (`:31`).
- 3.4 Holes: `Landscape.cs:35` (256), `LandscapeTile.cs:717` (bool array). Holes stored as bits (see 1.10).
- 3.5 Terrain layers from material assets: `LandscapeTile.cs:457-465`, `:758`.
- 3.6 Editor "without holes" duplicate TerrainData: `Landscape.cs:56`, `LandscapeTile.cs:799-818`. SetHolesDelayLOD path: `Landscape.cs:1212-1219`, `LandscapeTile.cs:137-144`.
- 3.7 Tile counts: `Landscape.cs:1121`, `:1164` (`size / TILE_SIZE_INT`).
- 3.8 Foliage: `Framework/Foliage/FoliageSystem.cs:24-55` (batch config: mesh, material, castShadows), `:129` (comment: DrawMeshInstanced up to 1023 per call). Instancing enforced on materials `FoliageInstanceList.cs:239-264`. Foliage shaders: `Game/Sources/Shaders/Foliage/` (Custom-Card, Custom-Flag, Custom-Foliage, Custom-FoliageSnow) and `Framework/Foliage/` (Detail, Grass, Leaves, with AssumeUniformScale variants). Wind include `CGIncludes/Landscapes/FoliageWind.cginc`.
- 3.9 Water: `Framework/Water/WaterVolume.cs:37` (shared material), `:53-60` (planar reflection toggle), `:133-147` (shader maximumLOD per quality), `:198-204` (tile renderers), `:291` (trigger). Water fallback shader `Game/Sources/Shaders/Water_Fallback/Water_Fallback.shader`.

### 4. Rendering

- 4.1 Forward and deferred shader variants: `Game/Sources/Shaders/Landscapes/HeightTransition/{Deferred,Forward}`. UnturnedPostProcess comment: bloom applies with forward rendering (`Unturned/Managers/UnturnedPostProcess.cs:179`).
- 4.2 Decals: `Unturned/Decals/DecalRenderer.cs:18`, `:31-38`, `:73`, `:90`, `:106` (CommandBuffer before lighting, G-buffer blit, cube mesh). Decal shaders: `Game/Sources/Shaders/Decals/` (Decal-Blast, Decal-Diffuse, Decal-Diffuse-Alpha, Decal-Emissive) and Standard Decalable variants.
- 4.3 Post-processing: `UnturnedPostProcess.cs:14` (MonoBehaviour), `:111-127` (hallucination color grading), `:153-179` (AO, bloom sync), `:294` (PostProcessVolume), `:319-329` (lens dirt, chromatic aberration), `:351-360` (profiles: AmbientOcclusion, Bloom, ColorGrading, Vignette). Custom passes in `A/CustomPostProcess/`: SkyFog, SrScope (ScopeVignette, GaussianBlur shaders).
- 4.4 Shader inventory: 67 `.shader` under `Game/Sources/Shaders` (Aurora_Borealis 1, Bubbles 1, Clouds 2, Cosmetics 4, Decals 4, DepthMask 1, Foliage 4, Framework/Foliage 5, Framework/Particles 2, GL 12, Illuminate 1, Intersect 2, Landscapes 7, Particles 1, RenderTexture 2, Rope 1, Skins 5, Vehicle 1, Sky 1, Standard 8, Stars 1, Water_Fallback 1); 3 `.shader` in `A/CustomPostProcess`; 8 `.cginc` under `Game/Sources/Shaders/CGIncludes`. No `.hlsl`, `.compute` or `.shadergraph` files found.
- 4.5 Sun and moon: `Unturned/Level/LevelLighting.cs:610` (sun transform), `:669` (moon transforms as light directions). Skybox colors, cubemap reflection and forced updates: `:583-589`, `:198`, `:529`, `:554`, `:588-589`. Fog: `:596-608`, `:535` (nightvision fog). Skybox material `:558`.
- 4.6 Point/spot lights: `Unturned/Level/LightLOD.cs` (4 Light references), `NightLight.cs`, `FlickeringLight.cs`, `BlinkingLight.cs`. Shadow-related light settings in `Level/` (about 9 matches).
- 4.7 LOD: `Unturned/Managers/LODGroupManager.cs`, `Unturned/Utils/LodGroupExtension.cs`, `Unturned/ModHooks/LODGroupAdditionalData.cs`.
- 4.8 Scopes: `Unturned/Player/PlayerLook.cs:95-127` (scope camera, scope material, single- vs dual-render), `:1520-1612` (viewmodel transforms). `UnturnedPostProcess.cs:94` (SetSingleRenderScopeTarget, RenderTexture). `Game/Sources/Shaders/RenderTexture/Scope.shader`.
- 4.9 Icons and previews: `General/CameraThumbnailComponent.cs`, `Unturned/Tools/CosmeticPreviewCapture.cs`, `Unturned/Sleek/SleekCameraImage.cs` (camera capture, inferred from names and Camera use).
- 4.10 Weather and particles: `Unturned/Level/Rain.cs`, `Snow.cs`, `LightningWeatherComponent.cs`, `WeatherAsset.cs`, `CustomWeatherComponent.cs`. Shaders: `Clouds`, `Stars`, `Aurora_Borealis`, `CGIncludes/Rain.cginc`, `Snow.cginc`, `Particles/`, `Framework/Particles/`. `Unturned/ModHooks/ParticleSystemCollisionAudio.cs`.
- 4.11 Second camera for viewmodel: inferred (viewmodel layer `RayMasks.cs:56`, `PlayerLook.cs:1520-1612`), not confirmed as a separate `Camera` object.

### 5. Animation

- 5.1 `Unturned/Characters/CharacterAnimator.cs:13` (`protected Animation anim`), `:206` (GetComponent<Animation>). Mixing: `:27-34` (layer 1), `:36-63` (AddMixingTransform on left/right shoulder and skull, layer 1). Runtime clip addition `:65-72` (`anim.AddClip`, equipped-item animation). Removal `:87`.
- 5.2 `Unturned/Player/PlayerAnimator.cs` uses transform edits, no Mecanim Animator controller found. Lean constant `HumanAnimator.LEAN` used in `PlayerLook.cs:1537`.
- 5.3 Bone-level edits: `PlayerLook.cs:1533-1612` (transform rotations for first-person arms and viewmodel).

### 6. Audio

- 6.1 Pooling: `Unturned/Managers/AudioSourcePool.cs:193-260` (pool singleton, on-demand AudioSource creation at `:236-242`, Doppler set to 0 at `:242`, mixer group at `:259-260`).
- 6.2 2D vs 3D: `spatialBlend` (`:76`, `:105`, `:114`, `:131`, `:136`); 3D linear rolloff (`:77`, `:141`); 3D chosen at `:211`.
- 6.3 One-shot handles: `AudioSourcePool.cs:21-42` (stop and release).
- 6.4 Default mixer group and Doppler opt-in: `Unturned/Bundles/Bundle.cs:103-126`, `:112-122`. `Unturned/ModHooks/EnableDopplerEffect.cs` is the opt-in.
- 6.5 Mixer and volume settings: `Unturned/Settings/UnturnedAudioMixer.cs` (SetFloat), `UnturnedMasterVolume.cs`, `OptionsSettings.cs`, `Unturned/UI/Menu/Configuration/MenuConfigurationAudioUI.cs`.
- 6.6 Music: `Unturned/ModHooks/MusicAudioSource.cs` (not read). Clip preload forced for unloaded bundles: `Bundle.cs:194-201` (LoadAudioData).
- 6.7 Reverb: `Unturned/Edit/ReverbGizmoComponent.cs` exists; AudioReverbZone usage not confirmed (see Unknown).
- 6.8 Voice: `Unturned/Player/PlayerVoice.cs` (Steamworks voice).

### 7. UI (Glazier)

- 7.1 Factory interface: `SDG.Glazier/Glazier.cs:12-38` (`IGlazier`: CreateBox, CreateButton, CreateFrame, CreateConstraintFrame, CreateImage (2), CreateSprite (2), CreateLabel, CreateScrollView, CreateSlider, CreateStringField, CreateToggle, numeric fields UInt8/16/32, Int32, Float32, Float64, CreateProxyImplementation at `:38`).
- 7.2 Capability flags: `Glazier.cs:48` (ShouldGameProcessInput), `:54` (ShouldGameProcessKeyDown), `:60` (SupportsDepth), `:66` (SupportsRichTextAlpha), `:71` (SupportsAutomaticLayout), `:77` (SupportsTilingSprite). `Glazier.cs:82` (static Get).
- 7.3 Element interfaces: `SDG.Glazier/Sleek.cs:23` (ISleekElement), `SleekWrapper.cs:12` (wrapper), `SleekProxyImplementation.cs:7`, `SleekLabel.cs:9`, `SleekBox.cs:7`, `SleekButton.cs:9`, `SleekField.cs:11`, `SleekImageTexture.cs:9` (ISleekImage), `SleekSprite.cs:16`, `SleekScrollBox.cs:15`, `SleekSlider.cs:9`, `SleekToggle.cs:9`, `SleekConstraintFrame.cs:7`, `SleekWithTooltip.cs:10`, numeric fields `SleekInt32Field.cs:9,33`, `SleekSingleField.cs:9`, `SleekDoubleField.cs:9`, `SleekByteField.cs:9`, `SleekUInt16Field.cs:9`, `SleekUInt32Field.cs:9`.
- 7.4 Backends (each about 19 files): `A/Glazier_IMGUI/`, `A/Glazier_uGUI/` (plus `GlazieruGUITooltip.cs`), `A/Glazier_UIToolkit/`. Each has a `Glazier_*.cs` with `CreateGlazier()`, and one class per element.
- 7.5 Selection: `A/Glazier/GlazierFactory.cs:16-69`. Editor preference values 1 IMGUI, 2 uGUI, 3 UIToolkit (`:25-42`); `-Glazier` with values IMGUI, uGUI, UIToolkit (`:44-66`); default uGUI (`:68`). Throws on dedicated server (`:18-22`).
- 7.6 Usage: about 149 files implement or reference Sleek types (grep); `Unturned/Sleek/` and `Unturned/UI/` hold the screens. Glazier uses Unity types (Texture, Sprite) in `Glazier.cs:19`.

### 8. Networking

- 8.1 Transport interfaces: `SDG.NetTransport/` (`TransportBase.cs`, `ClientTransport.cs`, `ServerTransport.cs`, `TransportConnection.cs`, `SendType.cs`). Zero UnityEngine usage in the five files.
- 8.2 Implementations: `A/NetTransport_SteamNetworkingSockets/` (4 files), `A/NetTransport_SteamNetworking/` (4 files). SystemSockets namespace used in `A/Unturned/Provider/NetTransportFactory.cs:8`; its source folder was not located.
- 8.3 Factory tags: `NetTransportFactory.cs:18-20` ("sys", "sns", "def"), creation at `:45-63`. Default falls to SteamNetworkingSockets (`:41`, `:63`).
- 8.4 NetPak: `SDG.NetPak/` (NetPakReader.cs, NetPakWriter.cs, NetPakConst.cs, NetMaxValue.cs, NetEnumAttribute.cs, plus Steamworks, System and Unity `*Ex` serializers). `UnityNetPakReaderEx.cs`, `UnityNetPakWriterEx.cs`, `SystemNetPakReaderEx.cs`, `SystemNetPakWriterEx.cs` match `^using UnityEngine` (reason for the System-Ex match not checked).
- 8.5 NetGen: editor generator in `Assets/Editor/Assembly-CSharp-Editor/NetGen/` (NetEnumGenerator, NetGenTool, NetGenUtils, NetGenWriter, NetInvokableGenerator). Generated output: `A/NetGen/NetEnum/` (29 enum files) and `A/NetGen/NetInvokable/` (78 files).
- 8.6 Reflection discovery of invokables: `A/NetInvokable/NetReflection.cs:317` (GetTypes).
- 8.7 Message handlers: `A/NetMessaging/` (ClientMessageHandler_Accepted, ClientMessageHandler_Verify, ServerMessageHandler_Authenticate, ServerMessageHandler_ReadyToConnect).
- 8.8 Steamworks: `A/SteamworksProvider/` services (Achievements, Browser, Cloud, Community, Economy, Matchmaking, Multiplayer/Server, Statistics global/user, Store, Translation, Workshop); `A/ItemStore/SteamItemStore.cs`; `A/Unturned/Provider/Provider.cs` (109 Steam-related matches); `Unturned/Bundles/DedicatedUGC.cs`; `Unturned/Bundles/DedicatedWorkshopUpdateMonitor.cs`; Steam redist check at `Assets.cs:2503-2548`.
- 8.9 Client/server split: `Unturned/Provider/Dedicator.cs:31-35` (`IsDedicatedServer` const under `DEDICATED_SERVER`). Dedicated startup: Rocket plugin version check `Assets.cs:2554-2582`, client-as-server refused `:2585-2591`, `Provider.host()` `:2430-2433`.
- 8.10 Headless: dedicated build skips shaders and materials (`Bundle.cs:142-143`, `:208-209`), audio (`Bundle.cs:103-137`), and Glazier (`GlazierFactory.cs:18-22`). Server still loads all asset definitions for IDs and hashes (`Assets.cs:2319-2334`, `:2430`), uses physics, and runs networking.

### 9. Scripting model

- 9.1 MonoBehaviour declarations: about 183 `: MonoBehaviour` lines across about 180 files (grep count, includes Editor and Devkit).
- 9.2 Coroutines: `Assets.cs:1093` (StartCoroutine reload), `:2122-2243` (loader with yield and 20 fps pacing), `:2255-2442` (startup sequence), `:2603`, `:2617`.
- 9.3 Lifecycle order: `Assets.cs:2606` (Awake sets instance), `:2550` (Start creates worker, starts startup coroutine), `:2611-2619` (Update drives worker and new-asset loading). Startup order is Awake, then Start, then Update.
- 9.4 Plugin modules: `A/Framework/Modules/Module.cs:101` (register assemblies), `:128` (GetTypes), `:177` (Activator of IModuleNexus). `A/Framework/Modules/ModuleHook.cs:183-249` (register and resolve by name, Assembly.Load of byte array or LoadFile), `:821-843` (core assembly nexus). Server plugin dependency Rocket.Unturned (`Assets.cs:2554-2582`).
- 9.5 Other reflection: `A/Framework/Devkit/DevkitTypeFactory.cs:37`, `LevelHierarchy.cs:222`, `Framework/IO/FormattedFiles/KeyValueTables/KeyValueTableReader.cs:149,182`, `Unturned/Bundles/NPCConditionsList.cs:137`, `NPCRewardsList.cs:109`, `Unturned/Provider/Provider.cs:2047` (GameMode by type).

### 10. Port order facts (no ordering recommended)

- 10.1 SDG.NetTransport: 5 files, 0 with UnityEngine.
- 10.2 SystemEx: 18 files, 0 with `using UnityEngine`.
- 10.3 UnturnedDat: 26 files, 4 with UnityEngine (UnityDatEx.cs, UnityDatColorEx.cs, MetadataPreservingDatWriter.cs, EditableDatList.cs).
- 10.4 SDG.NetPak: 11 files, 4 with UnityEngine (Unity and System writer/reader Ex files).
- 10.5 SDG.HostBans: HostBansManager.cs uses UnityEngine; other files not counted.
- 10.6 LiveConfig: LiveConfigManager.cs uses UnityEngine; other files not counted.
- 10.7 SDG.Glazier: uses Unity types (`Glazier.cs:19`).
- 10.8 Tests: `Assets/Tests/SDG.NetPak/` (9 files: NetGenTests, NetPakAngleTests, NetPakDeferReadTests, NetPakReadOverrunTests, NetPakTests, NetPakWriteOverrunTests, StringNetPakTests, SystemNetPakTests, UnityNetPakTests); `Assets/Tests/UnturnedDat/` (17 files). Editor tests `Assets/Editor/Assembly-CSharp-Editor/Tests/` (15 files: Base64, BbCodeTokenizer, ByteDisplay, CommandLine, Confuseable, IPv4, Math, NetInvocationDeferral, PathEx, Port, Redaction, RegionBoundsInt, RegionRadiusMask, RegionVisibilityTracker, TransformNetPak). Editor tests use `NUnit.Framework` (`Tests/*.cs:5`). Assets/Tests framework not inspected.

## Inferred

- Vanilla art, models, audio, levels and item/object definitions come from the installed Steam game's `Bundles/` folder, not this repo (from `Assets.cs:2319-2334` and `MasterBundleConfig.cs:147-149`). A C++ port would need original content, or its own converter.
- Deferred rendering is the primary path because decals require the G-buffer (`DecalRenderer.cs:31-106`), while forward is supported (`LevelLighting`/post-process comments).
- Viewmodel is a separate camera (weak: layer and transforms only).
- The headless engine needs asset definitions, physics and networking, but not shaders, audio, UI or rendering (from `Bundle.cs`, `GlazierFactory.cs`, `Dedicator.cs`).

## Unknown

- Exact byte layout of `.heightmap` (`LandscapeTile.cs:345` not read) and of foliage V2 (`FoliageStorageV2.cs` not read beyond headers).
- `ProjectSettings/DynamicsManager.asset` values (timestep, gravity) and `TagManager.asset` layer names were not read.
- Location of the `LayerMasks` class (names used in `RayMasks.cs`), not found in first search.
- Whether `AudioReverbZone`, occlusion, and streamed music are used in practice (`ModHooks/MusicAudioSource.cs` not read).
- Exact counts: LOD groups, particle systems, skinned meshes, shadow-casting lights; only partial matches recorded.
- SystemSockets transport source folder.
- Framework used by `Assets/Tests` (not inspected).
- Reason `SystemNetPakReaderEx.cs` and `SystemNetPakWriterEx.cs` match `using UnityEngine`.
- Git uncommitted status of U3-SDK (no shell available in this run).
- Physics layer/timestep specifics and whether `Physics.Raycast` wrappers are the only query path.

Note for roadmap: the vanilla game's assets, names, levels and music are not to be reused in a C++ rewrite; a port should use original content.
