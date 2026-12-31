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

## Parts

Each is one or more commits.

1. [ ] Job system
2. [ ] Type descriptions and binary serialization
3. [ ] Asset ids, list, index, file container, library
4. [ ] Meshes and materials from plain data instead of assimp
5. [ ] Processing of textures apart from their upload
6. [ ] Importer library and tool, model and texture files, engine without assimp
7. [ ] Audio assets, OGG
8. [ ] Saving and loading scenes
9. [ ] Colliders from models, also headless
10. [ ] Prefabs and definitions
11. [ ] Loading in the background, measured
12. [ ] Sample
13. [ ] Docs, roadmap
