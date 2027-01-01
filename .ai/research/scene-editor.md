# Scene editor (milestone 8)

Checked at: dd8a6ac (2027-01-01). Read from the worktree `C:\Projects\worktrees\Teleios-ui`, whose HEAD is the "Work in progress" commit on surface shaders. The files read are the worktree's. No git was run (read-only tools only); the commit is master's loose ref, read from `C:\Projects\Teleios Engine\.git\refs\heads\master`.
Covers: Src/Scene/SceneInspector.cpp, Src/Scene/*Inspector.cpp, Src/Scene/Scene.cpp, Src/Scene/SceneFile.cpp, Src/Scene/SceneContent.h, Src/Scene/ComponentTypes.{h,cpp}, Src/Scene/ComponentDescriptions.cpp, Src/Scene/Prefab.{h,cpp}, Src/Scene/Material.{h,cpp}, Src/Scene/MaterialDescription.h, Src/Scene/Foliage.h, Src/Scene/Components/{CameraComponent,FoliageComponent,TransformComponent}.h, Src/Scene/Systems/CameraSystem.cpp, Src/Scene/WorldDescription.h, Src/Scene/WorldStreaming.h, Src/Terrain/TerrainEditing.h, Src/Terrain/TerrainFoliage.h, Src/Terrain/TerrainTileData.h, Src/Graphics/Imgui/{ImguiManager,ImguiLayer}.cpp, Src/Graphics/Core/OcclusionPrimitives.h, Src/Serialization/TypeDescription.h, Src/Assets/{AssetLibrary,AssetIndex,AssetReference,AssetTypes,DataTypes}.h, Src/Application.{h,cpp}, Src/Ecs/Entity.h, vcpkg.json, vcpkg_installed/x64-windows/x64-windows/include/imgui.h, Sandbox/Src/TerrainSampleApplication.cpp, ARCHITECTURE.md, ROADMAP.md (milestone 8).
The surface shader work was not on `master` yet: recheck what is said about Material.cpp.

"ARCH" below means ARCHITECTURE.md, cited by its section or subsection name (its numbered section 9 is "Known limits and traps").

## Answer

1. **What exists.** SceneInspector (hierarchy, selection, transform sliders, physics, audio and animator readouts) and the other *Inspector files are hand-written ImGui code. They are drawn every frame from `Scene::DrawObjectInspector` (Scene.cpp:853-856), which `Application::Update` always calls (Application.cpp:188). They edit values, but cannot add, delete, duplicate, rename, reparent or undo. Rotation is editable only for free cameras. Terrain brushes and foliage scatter exist as code with no UI. Prefabs exist. No duplicate function exists. Ray casts exist only in physics. ImGui is one window on one full-window viewport, with no docking. Gaps are listed under Findings.
2. **Inspector from descriptions.** No inspector uses TypeDescription today. Descriptions give field names, old names, value kinds, byte offsets, an optional min and max per field, enum values, and asset references as an id typed by name. They cover only the saved subset of components (CameraComponent describes only `settings`). Missing: units, tooltips, colours (XMFLOAT3 is just Float3), asset pickers (only "<type> reference" names), entity pickers (Entity is a raw handle), grouping and visibility.
3. **Undo.** Whole-scene bytes (SceneFile::Save and Load) keep ids and references only when the scene is empty and the file has settings (SceneFile.cpp:1216). In any other case ids are new. A single entity through Prefab renumbers ids to 0..n and nulls references outside it (Prefab.h:57-59). So undo of delete or duplicate cannot restore the same ids without an engine change. Brushes can undo with old rectangles through SetHeights, SetWeights and SetHoles, but those do not look at neighbours (TerrainEditing.h:32-33).
4. **Play and stop.** Save and load by bytes work. Not restored: sleep, joints, ragdolls, audio playback position, timers, coroutines, systems, userData, layer collisions (ARCH "Scene files", "Physics", "Ragdolls"). Application::Update runs physics, systems, timers, OnUpdate, animation and Scene::Update in a fixed order with no switch (Application.cpp:215-322), so a non-simulating mode needs an engine change or an own loop. ARCH gives examples of cost only (0.2 ms vs 44 ms for a terrain load; about 5 ms for entities plus 3 ms for meshes for the chess set). I measured nothing.
5. **Game components.** ComponentTypes is a function-local static table, filled by Register at startup, and not thread-safe (ComponentTypes.cpp:392-394, 429-433). A game component that is not registered is left out of a saved file with no issue (ARCH "Scene files"). The engine is a static library, so a game DLL loaded by the editor would carry its own copies of these tables and of per-process engine state. Linking the game code into the editor is the only layout the current build supports without engine work.
6. **Assets.** AssetLibrary has no listing: only Find, Require, GetInfo(id), GetFilePath and Load (AssetLibrary.h:23-35). AssetIndex::Load(folder) returns every AssetInfo with type, source path, settings and size (AssetIndex.h:9-33), which is enough for a browser. No thumbnails exist. Import while running: the library is read once and is constant (AssetLibrary.h:9), so a new instance is needed after an import. Materials made in code keep their properties (GetProperties, Material.h:80), and Scene::AddMaterial stores MaterialData for saving (Scene.cpp:354-360). AddMaterial uses try_emplace, so a name can't be replaced, and properties can't be changed after creation (only SetParameter and SetSurfaceTexture, Material.h:97-104).
7. **Large worlds.** WorldDescription is a .data file: region size, origin and a list of (x, z, scene asset) (WorldDescription.h:9-30). Each region is a .scene file with world positions. An editor can load one region into an empty scene (ids kept, see 3), edit it and SaveToFile it to the source path, because .scene sources are already in imported form (ARCH "Importer"). Streaming has to unload the region first, and the imported copy has to be re-imported.
8. **Gizmos.** ImGuizmo is MIT (README, fetched). Its GitHub page shows no releases; mirrors name 1.83 as the last tag and 1.84 WIP (search results, not confirmed). vcpkg has a port `imguizmo` with MIT licence and a dependency on `imgui` without a pin I could see. Matrix layout, handedness and depth range are not confirmed (the header fetch failed). The engine uses row-vector DirectXMath with LH look-at (CameraSystem.cpp:80-89), so a float[16] consumer needs a transpose, and that must be checked. Installed ImGui is 1.92.8 (imgui.h:32); compatibility with ImGuizmo is unknown until it is built.
9. **Limits that hurt most.** See Inferred.

## Findings

Scene inspector and ImGui
- SceneInspector::Draw: one window "Scene Inspector", hierarchy with a clipper, selection by click (SceneInspector.cpp:34-91, 98-161; selection at 142-143).
- Transform: position sliders limited to -100..100 (SceneInspector.cpp:203-205); rotation only for free cameras (210-226); scale 0.01..10, not for point lights (227-241); a body is teleported when the position changes (243-249).
- Physics readout is read-only (253-271). Audio and reverb are editable (273-390). Animator is editable (392-465). Light sphere diameter and tessellation (495-513). Constant buffers are read-only (516-556).
- No SetParent, CreateEntity, DestroyEntity or undo call in any *Inspector.cpp (grep).
- Scene::DrawObjectInspector (Scene.cpp:853-856); Application::Update calls it in its UI block (Application.cpp:182-189). SceneInspector returns early when ImGui is hidden (SceneInspector.cpp:36).
- ImGui: `ImGui::CreateContext` with no config flags (ImguiManager.cpp:31). Only NoMouse and NoKeyboard are toggled (ImguiLayer.cpp:41-51). vcpkg.json lists imgui with freetype-svg, win32-binding and dx12-binding (vcpkg.json:8-10), so no docking. The installed imgui.h (1.92.8, line 32) has no ImGuiConfigFlags_DockingEnable or ViewportsEnable. The vcpkg imgui port has a feature `docking-experimental` (ports/imgui/vcpkg.json on master, port version 1.93.1, fetched).
- The scene is drawn into the back buffer and ImGui is drawn on top (ImguiLayer.cpp:25-34; ARCH "Render passes", GuiPass). No second viewport. ImGui has a 64-slot SRV heap (ImguiManager.cpp:9) that could show a texture. Camera render targets exist (ARCH "Scene files", render textures).
- Escape toggles mouse look in Application::Update (Application.cpp:175-180). GetKeyDown reacts to typed keys unless IsKeyboardCaptured is checked (ARCH 9, "Keys of the samples").

Picking and rays
- Engine ray tests are physics only: Raycast, RaycastAll, SphereCast, ShapeCast (PhysicsWorld.h:88-102). A body is needed (ARCH "Physics", queries). Lights, cameras, decals, foliage and meshes without a body can't be hit.
- No screen-to-world helper exists (grep for Unproject and XMVector3Unproject: none). Input::GetMousePosition returns POINTS (Input.h:171). Matrix inverses are used only in shaders and passes (SkyboxPass.cpp:90, LightningPass.cpp:120).
- BoundingBox::GetTransformed (OcclusionPrimitives.h:27) and the culling box rule (ARCH "Entities": the box "may be a bit too large, never too small") give a box test for meshes.
- Terrain: Sandbox/Src/TerrainSampleApplication.cpp:472-486 marches the camera's forward ray over TerrainFoliage::Ground until it is below the ground. It is the only terrain pick in the code and uses the view centre, not the mouse. Terrain has no collider unless the entity gets a body (ARCH "Terrain": "A collider is not added with it").
- Picking and culling use `projection`; drawing uses `jitteredProjection` (ARCH 5, "Jitter"; CameraComponent.h:26-29).
- Camera view is LH, from the transform (CameraSystem.cpp:80-89). Projection from CameraSettings (CameraComponent.h:6-18).

Terrain, foliage and prefabs
- TerrainBrush (world X and Z, radius, softness) and brushes Raise, Flatten, Smooth, Paint, SetHole (TerrainEditing.h:13-49). ApplyChanges for colliders (TerrainEditing.h:51-52). TerrainTileData::Create makes a new flat tile (TerrainTileData.h:70-71).
- Sandbox TerrainSampleApplication drives brushes from FindTarget, with keys for raise and lower (TerrainSampleApplication.cpp:544-576).
- Foliage: Foliage::Scatter over settings and kinds (Foliage.h:83-96). FoliageComponent holds a shared const field and settings (FoliageComponent.h:7-13). No paint or brush code. TerrainFoliage: Rules, Ground (a snapshot of the tiles when made), GetSquares and ScatterSquare, so edits regenerate squares (TerrainFoliage.h:12-64).
- Prefab::CreateFromEntity, SaveToFile, GetShared, Instantiate with PrefabPlacement (Prefab.h:20-77). Copies get new ids (Prefab.h:44). Duplicate = CreateFromEntity then Instantiate.
- Below a parent the root gets no body (Prefab.h:25). SetParent throws for an entity with a body (Scene.cpp:125).

Inspector and descriptions
- TypeDescription: name, fields, FindField (TypeDescription.h:120-140). FieldDescription: name, oldNames, ValueDescription (kind, type, enum, array), byte offset, optional minimum and maximum (108-118).
- FieldBuilder: SetLimits, SetMinimum, AddOldName (143-162). Enums: EnumDescription GetValues and Find (74-106). ArrayDescription: count and element access (62-72).
- ValueKind: Bool to Float4x4, String, Enum, Entity, Struct, Array (30-52). Entity fields are ValueKind::Entity (268-269).
- AssetReference: a struct with one id, described as "<asset type> reference" (AssetReference.h:12-63).
- DataTypes::Register, GetAll and Find (DataTypes.h:11-35). Typed definitions can be listed and created by name.
- ComponentType: name, has, canWrite, write, read, collect, needsPhysics, needsAudio (ComponentTypes.h:102-124). Create<T> uses GetType<T> (140-173). Engine components are registered in CreateEngineTypes (ComponentTypes.cpp:358-380).
- Descriptions of the saved subset: Camera describes only settings (ComponentDescriptions.cpp:408-412); lights describe colour and limits (424-456); Primitive describes description (386-390). SavedTransform (ComponentTypes.cpp:22-56) is the saved form of the transform, not the runtime component.
- Transform: setters SetPosition, SetQuaternionRotation, SetEulerRotation, SetScale; getters GetPosition, GetQuaternionRotation, GetScale; no Euler getter (TransformComponent.h:9-31).

Undo and state
- Entity is a uint32 handle (Ecs/Entity.h:6-45). Ids are IdComponent (Scene.cpp:79). CreateEntity takes m_nextId (Scene.cpp:62-66). Duplicate names get a name index (Scene.cpp:64, 82-87).
- Load ids: m_isRestored (SceneFile.cpp:1216) keeps saved ids and settings. Otherwise new ids from m_nextId (SceneFile.cpp:1232-1239). Activate sets the id (1266-1273).
- DestroyEntity marks the entity and its children and cancels their timers and coroutines (Scene.cpp:100-114). RemoveAllEntities destroys the roots, clears the active camera and removes destroyed entities (Scene.cpp:972-984).
- SceneFile::Save(scene) and Load(scene, bytes) (SceneFile.h:41-45). Saving a loaded scene gives the same bytes (ARCH "Scene files").
- Not saved (ARCH "Scene files", "Physics"): sleep, joints, playback positions and effects of audio sources, timers, coroutines and systems, userData, layer collisions, contacts. Audio sources restart from the beginning (ARCH "Scene files", audio). Ragdolls are not saved (ARCH "Animation", ragdolls).
- Unregistered game components are left out with no issue (ARCH "Scene files").
- Materials: Scene::AddMaterial and AddMaterialData (Scene.cpp:354-367). AddMaterial's try_emplace keeps an existing name.
- Terrain edits are per entity: the first change copies the tile (ARCH "Terrain", changing at runtime).

Play and stop
- Application::Update order: input and UI (including the inspector), free camera, physics->Update (line 220, no condition), fixed systems, OnFixedUpdate, ApplyPhysicsPoses, Normal systems, timers (272), OnUpdate (278), UpdateAnimations (284), Late systems, OnLateUpdate, Scene::Update (316), UpdateAudio (322) (Application.cpp:215-322).
- Application::Update and Run are public; the hooks are protected virtual (Application.h:23-42).
- HeadlessApplication::Step runs the same order (ARCH "Headless mode and tests").
- A PhysicsComponent owns its body (ARCH "Physics", Scene::AddPhysicsBody). Timers on an entity are cancelled when it is destroyed (Scene.cpp:107-108).

Components and libraries
- ComponentTypes::Register (ComponentTypes.cpp:429-433), GetAll (436-438), Find (443). The table is a function-local static (392-394).
- DataTypes::Register must run at startup and is not thread-safe (DataTypes.h:10; ARCH "Assets").
- Static library and application split (ARCH "Library and ownership", section 2). Game code belongs in an application, never in Src/. Examples/MinimalApplication exists (ARCH "Importer").
- Per-process state: PhysX foundation (ARCH "Physics"), NGX one per process (ARCH 5, upscaling), ResourceList global (ARCH 2).

Assets and importer
- AssetLibrary: Find, Require, GetInfo, GetFilePath, Load (AssetLibrary.h:23-35). Constant after opening (AssetLibrary.h:9; ARCH "Assets").
- AssetIndex::Load and AssetInfo (AssetIndex.h:9-33). AssetType values Model to Terrain (AssetTypes.h:13-22). AssetSettings is a map (AssetTypes.h:25).
- Import: AssetImport::Import writes the index (ARCH "Importer"). A lock on the content folder allows one import at a time (ARCH "Importer"). A playing streamed clip blocks reimport (ARCH 9, importing a sound).

Large worlds
- WorldDescription and WorldRegionDescription (WorldDescription.h:9-30). CheckWorldDescription rejects bad sizes, missing scenes and duplicate places (28-30).
- WorldStreaming API: SetRadii, SetPoints, Update, LoadNow, UnloadAll, Release, callbacks, HasRegion, GetEntities, GetError (WorldStreaming.h:63-117).
- Region entities belong to the region and are destroyed on unload unless the game released them (ARCH "Large worlds").

## Inferred

- Picking for an editor: a ray from the mouse through the inverse of `projection` (not `jitteredProjection`), then a ray against each entity's box from BoundingBox::GetTransformed, or against physics bodies. Boxes are approximate (too large, so picks can hit the wrong object). No GPU id pass exists (ARCH 5 pass table).
- A non-simulating editor mode can't be done from the application side alone: Application::Update always steps physics and runs systems (Application.cpp:215-322), and Update is not virtual. It needs a flag in Application or an own loop that skips those calls. I did not test an own loop.
- Play and stop by bytes restores entities, bodies and components, but not scene-level timers, coroutines or systems. Timers and coroutines owned by entities are cancelled with them (Scene.cpp:107-108); the others are not touched by RemoveAllEntities (Scene.cpp:972-984). Restored bodies are awake. The editor's Play must decide what to do with entity-owned timers.
- Duplicate and paste with ids kept need a new SceneFile function for a subset of entities. The current load path keeps ids only for a full restore into an empty scene (SceneFile.cpp:1216).
- Game DLL loaded by the editor, with the static engine: each DLL would have its own GetType<T> statics (function-local in TypeDescription.h:386-418), its own ComponentTypes and DataTypes tables, and its own per-process engine state. Not a tested conclusion; treat it as a serious risk.
- ImGuizmo needs the unjittered view and projection and the object's world matrix. Row-vector DirectXMath has to be transposed for a column-major consumer. Writing our own gizmo on ImGui draw lists needs ray and plane math with the same matrices. No effort estimate made.
- Limits most likely to hurt an editor, ranked:
  1. Unregistered game components are dropped from saved files silently (ARCH "Scene files"). An editor without them would save a map missing data, with no warning.
  2. Ids change on load into a non-empty scene and on any prefab round trip (Prefab.h:57-59; SceneFile.cpp:1216). Undo and duplicate are harder than they look.
  3. The frame order in Application::Update is fixed (Application.cpp:215-322), so an edit mode cannot stop physics or systems.
  4. Physics-only ray casts (PhysicsWorld.h:88-102): entities without bodies can't be picked.
  5. Material replacement: AddMaterial keeps the first material of a name (Scene.cpp:354-360), so an edit needs a new name or an engine change.
  6. Constant buffer space is only given back by static CachedConstantBuffers (ARCH 9). Create and delete churn of per-object buffers may keep space in use (inferred, not measured).
  7. Runtime PSO or root signature changes never rebuild jobs (ARCH 9, GeometryPass::Update). A material's blend or two-sidedness changed in the editor may not show (inferred).
  8. SceneInspector is always drawn in Application::Update (Application.cpp:188). A second inspector in the editor would double up.
  9. Terrain neighbours of other sizes crack, and a new tile costs about 1 ms, more without prepared layer textures (ARCH 9, Terrain).
  10. Escape is taken by Application::Update (Application.cpp:175-180), and GetKeyDown fires for keys typed into ImGui fields (ARCH 9).
  11. Foliage fields are immutable and Ground is a snapshot, so each brush stroke regenerates squares (TerrainFoliage.h:12-16).
  12. Height fields have no thickness and are static or kinematic only (ARCH 9, Height fields).
  13. SetParent throws for bodies, so a hierarchy drag-and-drop must check first (Scene.cpp:125).

## Decisions for the user

Not decided here. Each item gives the options and the facts for them.

1. **Where game components live.** (a) Game code as a static library that the editor and the game both link, with one Register function each calls at startup. Facts: matches the static engine and the rules for games (ARCH 2); no runtime loading risk. (b) A game DLL loaded by the editor. Facts: hot reload is possible in principle, but each DLL would duplicate the engine's statics and per-process state (see Inferred). Dependency: every other item that touches game types (inspector, saving, undo).
2. **Undo granularity.** (a) Whole-scene snapshots through SceneFile bytes. Facts: ids and references kept (SceneFile.cpp:1216), simple, cost unknown and probably high with meshes and terrain. (b) Command objects per edit (old and new values of each field or transform). Facts: cheap, no reloads, no ids needed; needs a per-edit record for every kind of change, including terrain rectangles (TerrainEditing.h:32-33). (c) Per-entity snapshots through Prefab. Facts: renumbers ids and nulls outside references (Prefab.h:57-59), so it needs a remap. (d) A new SceneFile subset write and load with ids kept. Facts: engine work in SceneFile.cpp, exists nowhere today.
3. **Play and stop.** (a) Snapshot to bytes and reload on Stop. Facts: restores components and bodies; loses timers, coroutines, systems and ragdolls (ARCH "Scene files"). (b) Run a second scene built from the same file. Facts: no restore needed, doubles memory and GPU state; untested. (c) Pause the current scene with a flag in Application. Facts: Application::Update has no switch (Application.cpp:215-322); engine change.
4. **Viewport.** (a) Keep the single full-window scene with ImGui windows on top. Facts: current state (ImguiLayer.cpp:25-34); no docking. (b) Enable the vcpkg feature `docking-experimental` for dockable panels. Facts: feature exists (ports/imgui), the engine's ImGui version is 1.92.8 in the installed headers; the change touches every ImGui user. (c) Draw the editor view into a render target and show it with ImGui::Image. Facts: camera render targets exist; ImGui has a 64-slot SRV heap (ImguiManager.cpp:9); engine work.
5. **Gizmos.** (a) ImGuizmo. Facts: MIT; vcpkg port exists; maintenance unclear (no releases on GitHub, mirrors name 1.83 and 1.84 WIP); matrix layout and handedness unconfirmed. (b) Own gizmo on ImGui draw lists. Facts: full control, no dependency, needs ray and plane math and the unjittered matrices. Dependency: the viewport decision (4c changes how the gizmo is drawn).
6. **Picking.** (a) Physics ray against bodies. Facts: the only engine ray test (PhysicsWorld.h:88-102); entities without bodies can't be hit; adds bodies to every pickable. (b) Own ray against BoundingBox::GetTransformed. Facts: approximate boxes (ARCH "Entities"). (c) A GPU id pass. Facts: engine work, new render pass (ARCH 5).
7. **Inspector generation.** (a) Generic from TypeDescription, with extra metadata for units, tooltips, colours and pickers. Facts: names, limits, enums, asset references and entity handles exist; no units, tooltips, colours or pickers (TypeDescription.h:108-118, AssetReference.h:61). (b) Hand-written per component, like today. Facts: the existing pattern (SceneInspector.cpp), more code per type. (c) Mixed: generic by default, overrides for types that need more. Dependency: item 1 decides where the descriptions of game types come from.
8. **Editing materials.** (a) Create new named materials for each edit. Facts: AddMaterial keeps the first name (Scene.cpp:354-360). (b) Engine change to replace a material by name. Facts: the scene keeps MaterialData beside each material (Scene.cpp:359), which a replace would have to update. Dependency: prefabs and regions share materials (ARCH "Prefabs", "Large worlds").
9. **Region editing.** (a) Edit one region at a time: unload it in streaming, load it into an empty scene, save its .scene source, re-import. Facts: ARCH "Large worlds"; the region's source is a .scene file. (b) Edit the whole world in one scene. Facts: simpler save but memory and load cost unknown. Dependency: item 10 (importer in the editor).
10. **Importing from the editor.** (a) Run AssetImporter as a separate process and reopen the library. Facts: the library is constant after opening (AssetLibrary.h:9); a separate process avoids linking the importer. (b) Link the Importer library into the editor. Facts: the engine never includes it (ARCH "Importer"); the editor would be the first application to do so. A streamed clip that is playing blocks reimport (ARCH 9).
11. **Terrain and foliage brushes.** (a) Brushes on the mouse ray (needs item 6), or (b) on the view centre as the sample does (TerrainSampleApplication.cpp:472-486). Facts: (b) exists and works; (a) depends on item 6. Foliage brushes would regenerate squares (TerrainFoliage.h:12-16).

Which parts depend on which, as a guess: items 2 and 3 share SceneFile bytes and the id rule, so they are decided together. Items 4, 5 and 6 depend on each other (viewport, gizmo and picking use the same matrices). Item 7 depends on item 1. Item 8 depends on the prefab and region rules. Item 9 depends on item 10. Item 11 depends on item 6.

## Unknown

- Whether ImGuizmo builds with ImGui 1.92.8 and how it handles the engine's matrices, handedness and depth range. The header fetch failed, so its API and layout are not confirmed.
- ImGuizmo's current release. The GitHub releases page is empty in the fetch, and mirrors disagree (1.83, 1.84 WIP). The vcpkg port version also disagrees: a search result gave a date-based version (2024-05-29), a fetch gave 1.10.
- Save and load times for a full editor scene, a region, or a prefab round trip. Only ARCH's examples are known.
- Whether PhysX raycasts hit height fields with the current body setup. ARCH covers only shape casts (ARCH "Physics", queries).
- Whether a scene with meshes can be saved in an editor process without a Graphics device. ARCH says the context's graphics is optional for saving, and a load without it has no meshes.
- What happens to a material brought by a region or prefab when the editor changes it.
- Thumbnails or previews of assets: none found in Src/Assets.
- Whether the worktree's WIP commit changes any file cited here. No git was available.
