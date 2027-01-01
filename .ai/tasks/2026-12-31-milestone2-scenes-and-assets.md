# Milestone 2: scenes and assets

- **Status:** in progress
- **Date:** 2026-12-31

## Goal

Everything in milestone 2 of [ROADMAP.md](../../ROADMAP.md). Done when a level made of models is loaded from a file by a client and by a headless server, both with the same colliders, and saving then loading gives the same scene.

Research: [model geometry](../research/model-geometry-and-import.md), [materials, textures, audio](../research/material-texture-audio-sources.md), [scene state](../research/scene-state-for-saving.md), [threads and loading](../research/threads-and-loading.md).

## Decisions of the user

- The whole milestone, then a report.
- **A running game loads imported files only.** No glTF, PNG or assimp at runtime.
- **One central list of assets with their ids, as text** which git can merge. Entries whose file is gone are deleted. Later the editor asks instead.
- Definitions of the game: whatever is easiest to move to the editor later.
- From before: scene and asset files are binary, without a text form. No mods.

Overnight session, said on 2027-01-01, the user is away for about 10 hours:

- Decide without asking: take the recommended solution, the one which scales better. If it is still uncertain, ask an agent with a stronger model or higher effort. Write each decision down for the report.
- **Nothing related to networking**: nobody is there to answer the firewall dialog. No `Network` and `Replication` suites, no `-networking`, and no new work on networking. Parts of milestones which need it are left open and listed.
- When this milestone is done, go on with the next ones of the roadmap, each with its own task file. The context is compacted between them, so everything needed has to be in the files.
- Streams go on, at most two implementers at once. Pushing was not allowed.
- **Whatever draws runs with VSync, at 60 fps, never with an uncapped frame rate.** No `-no-vsync`. Check the frame rate in the report of each run, and stop if it is clearly above 60. Measure GPU times, not frame rates. Every brief has to say this.
- A script in the scratch folder, `keep-awake.ps1`, keeps the PC from going to sleep for up to 10 hours. The screen turns off after 5 minutes.
- The Release test "Sixteen sounds joining their reflections at once stay within the block time" fails when something else builds. Run it alone then.

## Decisions made without asking

Assets:

- The list is `Assets/AssetList.txt`: one line for each asset, sorted by path, without JSON. Lines which are added in different places merge by themselves, and there are no commas to fix.
- **Only what is in the list is imported**, together with the textures its models use, which are added by themselves. `Assets/` has 1.2 GB of test models, many in formats which can't be read. `AssetImporter add <file>` adds one.
- To move a file, change its path in the list too. Then it keeps its id.
- One image used as color and as data is two assets, since sRGB differs.
- Imported files are in `Build/Content/`, named by id, with an index. Debug and Release share them, and Release copies them beside the executable. They are not in git.
- The path of the source stays the name of an asset at runtime, so calls such as `AddModelFromFile` don't change.
- The import code is a library of its own, `Importer/`, for the command line tool, the tests and later the editor. The build of Sandbox runs the tool, which only imports what changed.
- Audio files are checked and copied as they are. OGG through stb_vorbis, which only has to be compiled in.

Types and files:

- **Types are described field by field** (name, type, limits). Saving walks over that description, and so can the inspector of the editor. Components of engine and game and the definitions of the game all use it.
- Fields are stored with their name and size, so fields can be added, removed and moved without breaking old files. A renamed one lists its old name.
- Files made by the game or editor (`.scene`, `.prefab`, `.data`) are in `Assets/` and in the list like any other source.

Scenes:

- Every entity of a model is saved by itself, with the model and the number of its node. Nothing has to be merged on load.
- Ids of entities stay the same when a scene is loaded into an empty one. What is added to a scene gets new ids, and references are translated.
- Materials are kept as plain data too, also without a GPU, so a server can save a scene.
- Instances of prefabs are copies which know where they came from. Overrides wait for the editor.
- Joints, timers and coroutines aren't saved: they are code of the game.

Design of part 3, for its brief:

- `AssetId` is a random 64 bit number, written as 16 hexadecimal digits. 0 is no asset. The list is checked for ids and entries which appear twice.
- A line of the list has the path, the id, the type and settings as `name=value`, separated by tabs. The path comes first, so that sorting by line sorts by path.
- Every imported file starts with the same header: magic number, version of the container, type, version of the type, size and hash of the content. A file which doesn't fit is refused with its name.
- The library of a running game reads the index once and is constant afterwards, so workers may ask it for files without a lock. It finds assets by id and by source path with type.
- Headless and graphical applications own the same library. It knows nothing about `Graphics`.

## Parts

Each is one or more commits.

1. [x] Job system. Its code came in with `8c5d16d`, the commit of the DualSense backend
2. [x] Type descriptions and binary serialization, `d5e7f47`
3. [x] Asset ids, list, index, file container, library
4. [x] Meshes and materials from plain data instead of assimp, `402d905`
5. [x] Processing of textures apart from their upload
6. [x] Importer library and tool, model and texture files, engine without assimp
7. [x] Audio assets, OGG (never tried with a real `.ogg`)
8. [x] Saving and loading scenes (8a, 8b1, 8b2)
9. [x] Colliders from models, also headless
10. [x] Prefabs (10b) and definitions (10a)
11. [x] Loading in the background, measured. 11a: textures, shaders and the shader cache, 11b: models, prefabs and scenes, 11c: the sky
12. [x] Sample, `-level`
13. [x] Docs, roadmap

## Streams

The user asked for streams again on 2027-01-01, at most two implementers at once.

| Stream | Parts | Where | Waits for |
| --- | --- | --- | --- |
| B | part 1 of milestone 3 | worktree `Teleios-textures`, branch `stream/terrain` from `524c263` | nothing |
| A | 13 | main tree | 12 and 11c on `master` |

11, 12 and 13 follow when their parts are in. The worktree `Teleios-models` is free.

State: finished, everything is on `master`. Debug 602 of 602 tests, Release 599 of 600, without the network suites. The one which failed is the audio timing test, which fails now and then. `-level -check` passes in both configurations: client and headless server have the same level, and saving gives the bytes of the file.

Design of 6a, for its brief:

- `Importer/` is a static library, `AssetImporter/` the console program. The engine knows neither. The formats of the content are in `Src/Assets/`, since the engine reads them.
- Model: `ModelData` with descriptions for its structure and raw blocks for vertices, indices, influences and keys, which are too many for reading value by value in Debug. Texture: a few facts, then a DDS.
- Settings of textures: `usage=data`, `mips=no`, `compression=no`. Without settings it is a color image.
- Imported again only if source, settings, files it depends on or the version of the importer changed. Debug and Release build at the same time, so the tool holds a lock on the content folder.

Design of 6b, for its brief:

- One `AssetLibrary` for the process, opened when it is first used, from `ContentPaths::GetContentFolder`. Not owned by the applications as planned first: textures, animation sets and particles are loaded by functions which know no application, and headless programs without assets then need no content folder.
- Everything which reads sources moves to `Importer/`: `ModelReader`, `AnimationImporter`, `FbxImporter`, the glTF readers, ufbx, `TextureProcessor`. The DDS cache is deleted, imported textures take its place.
- `Sandbox` and `Tests` run the importer after they are built. Debug reads `Build/Content/`, Release a copy beside the executable.
- `Assets/` is still copied in Release for audio, until part 7.

Design of 7, for its brief:

- Imported audio is a few facts (channels, sample rate, length in frames), then the bytes of the source as they are. The importer decodes the whole file once, which checks it and counts the length. miniaudio can't tell the length of a streamed OGG (it returns 0), so the engine takes it from the facts, for all formats.
- `LoadClip` takes the path of the source and loads through the asset library, like models and textures. Streams read the imported file from the disk through file callbacks of miniaudio, which skip the headers.
- OGG through `stb_vorbis` of the vcpkg package `stb`, compiled in with miniaudio.
- The Release copy of `Assets/` ends. Tests which read sources use the source tree in both configurations.

Design of 8a, everything of a scene file which needs no GPU, for its brief:

- Components are saved through a table of component types: name, whether an entity has it, write, read. Plain ones need only a type description. Games register their own.
- The file: settings of the scene, materials, table of physics shapes, then all entities with id, name and children, then their components. Entities come first, so that references between components can be resolved in any order.
- Materials of a model are not saved, since the model brings them. Otherwise a changed model would keep its old materials. Materials made in code are kept as plain data beside the GPU object.
- Shapes are a table, since bodies share them. Parts of a compound are indices into it.
- The transform of a moving body is saved as the pose of the body, not the interpolated one. So saving a loaded scene gives the same bytes, which the tests check.
- Unknown components are skipped and reported. A damaged file throws, and the scene has no new entities afterwards.
- What can't be saved yet is reported by the save, never lost silently.

Design of 8b1, models, meshes and animation:

- A new component with plain data tells for each mesh of an entity where it comes from: a basic shape, a mesh of a node of a model, the ball of a light or the frustum of a camera. Importer and factories fill it. Levels of detail which mix meshes of several files need no special case then, and a server has it too, without meshes.
- Nodes are found by number if the name still fits, otherwise by name, so that a model which was exported again still works. What is gone is reported.
- `AddModelFromFile` also works without `Graphics` and gives the same entities with the same ids, without meshes.
- Skins are made again from the model. An animator saves its clips by name with times, fades, layers and overrides.
- Assets are saved with id and path. The id wins, the path is for files which aren't in the list.
- Shapes of `ModelShapes` are saved by their description.
- **A component whose values are refused is left out and reported, the rest of the scene is loaded.** Only a damaged structure throws. Found in 8a: one body which fell out of the world for hours would have made a whole save useless.

Design of 8b2: decal materials and foliage fields in tables like shapes, since they are shared, with their data as blocks. Render textures by size in a table, left out and reported without a GPU. Audio sources with path and mode of the clip, name of the bus and whether they play. Audio geometry keeps its triangles for saving. `.scene` files in the importer, and loading through the asset library.

8b adds what needs Graphics or audio: meshes of primitives, lights and cameras, models by node, levels of detail, animators, skins, attachments, decals, foliage, render textures, audio sources and geometry, and `.scene` files in the importer.

Design of 10b, prefabs, for its brief:

- A prefab is an entity with everything below it, in the format of scene files, as `AssetType::Prefab`. It takes only the materials, shapes and tables which its entities use, and no settings. References to entities outside become null and are reported.
- `Prefab` is loaded once and shared. It keeps its models, shapes and tables, so that another instance reads no file and makes no shape or clip again. Games spawn instances while they run.
- An instance is a copy with new ids. Bodies and sources are created at the place of the instance, never at the origin and moved then. It never changes settings or the active camera of the scene.
- The root of an instance has a component with the `AssetPath` of its prefab. It is saved with scenes, which save instances completely, so that a scene doesn't change when its prefab does. Overrides wait for the editor.
- `.prefab` files go through the importer like `.scene` files.
- The prefabs of `Src/Scene/Replication` are functions of the game and stay as they are.

Design of 12, the sample, for its brief:

- `Sandbox.exe -level` loads `Assets/Scenes/Level.scene`, a level made of models, prefabs, lights, bodies, sounds and decals. Everything in it comes from the file, the code only adds controls and the panel. `-level -build` makes level and prefabs from code and writes them to `Assets/`, as the editor will later.
- `-level -headless` is the server: it loads the same file without window, GPU and sound, steps the physics and prints a check of its colliders. The client prints the same check. Both must be equal, which is "Done when" of the milestone. No networking.
- Sounds are left out with an issue when the load has no audio system, since a server needs none. Bodies without a physics world still throw, they are part of the game.

Design of 9, for its brief:

- `ModelShapes` makes one physics shape of a whole model from its imported file, without a GPU, so a client and a server get the same one. One shape and not one for each node, since only entities without a parent can have a body.
- Three kinds: the triangles, for static and kinematic bodies, one convex hull, and one hull for each mesh of a node.
- The shape is in the space of the root entity and contains its scale, which bodies ignore.
- Shapes are shared by path, scale and kind, and can be asked for these. So 8b can save a reference to the model instead of its triangles.
- Skinned meshes are refused: they move, a capsule fits better.
- Cooking at import instead of at the first use is left for part 11, if the measurement asks for it.
- Entities of models without a GPU are part of 8b.

Design of 10a, definitions of the game, for its brief:

- A definition is an object of a described type in a `.data` file, such as the values of a weapon. The file has the name of the type, then the object. Games register their types by one call, so that the editor can list and create them later.
- `.data` files are sources in `Assets/` and in the list. They are in the container of imported files already, so the importer checks and passes them on. `.scene` and `.prefab` will go the same way.
- Loaded definitions are shared and constant.
- References to other assets are stored by id with the type of the asset, so that moving a file doesn't break them.

Design of 11a, what models and materials need is prepared on workers:

- Measured first, step by step, and again at the end. Times of the CPU, not frame rates.
- Shaders are cached on disk beside the executable. An entry names all files it was compiled from with their hashes, so a changed include is noticed. A folder which can't be written only means no cache.
- **Prepared resources:** a job does everything which needs no command list: compiling a shader, or reading a texture, creating its GPU resource and filling its upload buffer. The result is found by the same identifier as in `ResourceList`, and the constructor of `Texture` or `Shader` takes it instead of doing the work. Nothing changes for code which prepares nothing. Who asked for the load owns the results, `Graphics` only knows them weakly, so a cancelled load frees them.
- `Material` tells which textures and shaders it needs from its properties alone, and its constructor uses the same list, so both can't differ.
- Pipeline states are looked at after measuring.

Result of 11b (Release, chess set added while running): longest CPU frame 372 -> 17 ms, of that about 5 ms entities, 3 ms meshes and 3 to 6 ms buffers which grow. Start 1185 -> 947 ms. The 5 ms over an idle frame which were the goal were not reached, what is left is the creation itself. Single frames of 20 to 34 ms without CPU work appear at random places, the cause was not found.

Design of 11b, models, prefabs and scenes:

- **Prepare, then create at once.** A handle prepares all which is costly: reading and parsing, models, cooked shapes, clips, tables, vertices, textures and shaders in jobs, then the GPU objects on the main thread in small functions within the budget of `UpdateMainThread`. Creating the entities afterwards is the normal load, which finds everything there.
- So there is one way to load with the same ids and issues, and a level appears complete in one frame: with entities in steps, bodies would fall through a ground which isn't there yet. Dropping the handle cancels. Many entities at once are the matter of milestone 3, which loads a world in regions.
- Decided against loading into a second scene and moving the entities: ids, bodies and sounds belong to their scene.
- Normal loads use the same jobs and wait, if they are given a job system. This also makes the start shorter.
- Goal: no frame above about 20 ms in Release while the chess set is loaded and added, and the level of 12 too.
- 11c, the sky: BC6H needs 136 s with 14 threads in Release and hours in Debug, so it is `R9G9B9E5` (34 instead of 134 MB, 0.04 s, no different pixel).

Notes for later parts:

- **Merging 8b1:** it has its own helper for id and path, keep `Src/Assets/AssetPath.h`. Create `Material` objects after `renderTexture` of their properties is set. `SceneFile::CheckContent` has to follow every change of the format. Draw a loaded scene with a render texture, which was not seen yet.
- **12:** a scene with audio components throws without an `AudioSystem`, which a headless server doesn't have. It has to leave them out instead, without an issue for each.
- Older than this milestone, not fixed, tell the user: "A short one-shot lives until its reflections are over with the real worker" fails about every second run, also without 8b2 (11 of 20 runs in the worktree, 12 of 20 on `master`). A sound shorter than one block sometimes ends before the worker saw it, and loses its reflections.
- Found in 9: nodes with a mirroring scale are drawn inside out, since the winding is never turned. Older than this milestone, not fixed. Tell the user.
- Cooking the triangles of ABeautifulGame (1.5 million) takes 263 ms in Release, building the shape 63 ms, loading the model 31 ms. Both can run on a worker. Look at it in part 11.
- 8b: save references to assets with their id besides the path, since a moved file would break saved scenes otherwise. Save shapes of `ModelShapes` by their description.

- Release starts 0.1 to 0.17 s slower since 6b, Debug `-models` 1.2 s faster. The guess, not measured, is the sky picture, which is read, hashed and copied at each start. Measure it in part 11.
- FBX, OBJ and hand made `.dds` files were not tried with the importer on real files.
- The user said that OGG needs no test file: say in the final report that it was not tested with a real file.
- The sky picture is 134 MB of the 283 MB of imported files, since it isn't compressed. BC6H would make it 8 MB. Compare the picture before changing it.

