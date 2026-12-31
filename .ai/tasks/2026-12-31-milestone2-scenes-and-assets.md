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
2. [x] Type descriptions and binary serialization, `831b785`
3. [x] Asset ids, list, index, file container, library
4. [x] Meshes and materials from plain data instead of assimp, `04247f3`
5. [x] Processing of textures apart from their upload
6. [ ] Importer library and tool, model and texture files, engine without assimp
7. [ ] Audio assets, OGG
8. [ ] Saving and loading scenes
9. [ ] Colliders from models, also headless
10. [ ] Prefabs and definitions
11. [ ] Loading in the background, measured
12. [ ] Sample
13. [ ] Docs, roadmap

## Streams

| Stream | Parts | Where | Waits for |
| --- | --- | --- | --- |
| A | 2, 3, then 8 and 10 | main tree | nothing |
| B | 4, then 6 | worktree `Teleios-models` | 6 waits for 3 and 5 |
| C | 5, 7 | worktree `Teleios-textures` | nothing |

9, 11, 12 and 13 follow when their parts are in.

State: 1 to 5 and 6a are on `master` (506 tests in Debug, 504 in Release, without the network suites). 6b is written in the main tree. The worktrees are free.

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

Notes for later parts:

- The sky picture is 134 MB of the 283 MB of imported files, since it isn't compressed. BC6H would make it 8 MB. Compare the picture before changing it.

- Part 6: assimp is only in `ModelReader`, `AnimationImporter`, `FbxImporter` and three test files. rapidjson becomes a dependency of our own. What has to be in the first asset list is in [importer-project-setup.md](../research/importer-project-setup.md). `AddModelsFromFile` puts the folder of the model before texture paths.
- Geometry keys use the path as it was passed, so two spellings of a path load the geometry twice. Asset ids solve that.
