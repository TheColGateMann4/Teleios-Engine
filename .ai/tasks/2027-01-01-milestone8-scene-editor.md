# Milestone 8: editor

Status: done, 2027-01-02. Facts with file and line: [scene-editor.md](../research/scene-editor.md).

Goal: `Editor.exe`, a program in this repository, makes scene files and UI files without code. A game loads them, and listens to the named endpoints in them.

## Decisions of the user

- **One editor for all games**, an `.exe` which the engine provides. It is not built by each game. Objects are made from components with properties, which can be added and removed.
- **No Play and Stop.** The editor only makes files.
- **It edits the game UI too**, and writes UI files.
- **The files name endpoints** which a game can listen to, to be notified and get data: triggers, UI elements and so on.
- Windows dock, with the docking version of ImGui. Gizmos are our own, drawn with the debug lines.

## Decided from that, can still be changed

- **Components of a game without its code**: a game writes the descriptions of its registered types to a file (`.types`), the editor reads it and offers them. Their values are kept as data by field name, in the same format as today, so the game reads them with its own types. Rejected: a DLL of the game, since engine state would exist twice.
- A component which neither side knows is kept and saved again by the editor, never lost.
- **Endpoints are names in the files**, such as `cellar/door`. The game listens by name and gets the entity or element, who caused it and values. Several listeners for each name. A name which a game listens to and no file has is reported, as it is probably misspelt.
- Undo: one step for each change with the old and the new value. Created and deleted objects are kept as bytes and come back with their ids.
- Large worlds: one region at a time. Brushes come after the first usable version.
- Panels are made from the type descriptions, with hand-made ones where that isn't enough. Picking tests boxes first, then triangles where the geometry is kept. Importing runs `AssetImporter` as a program of its own.
- UI files: the source text is changed, never written from the loaded document, which would lose comments and bindings.

## Parts

Each is committed by itself.

| # | Part | State |
| --- | --- | --- |
| 1 | Engine: entities as bytes which keep their ids, duplicate | `928c90a` |
| 2 | Engine: types of components from a file, components kept as data | `2f83854` |
| 3 | Engine: update without simulation, ray from the mouse, picking, docking | `686cc42` |
| 4 | Engine: endpoints of triggers and UI elements, sample which listens | `1ed41a5` |
| 4b | Engine: bodies, triggers, sounds and decals which the inspector can edit, objects from a menu | `da1a1f2` |
| 5 | `Editor.exe`: window, object tree, inspector, components, undo, open and save | `6748592` |
| 6 | Editor: gizmos, create, duplicate, delete, copy, icons. First usable version | `257ab06` |
| 6b | Editor: endpoints, scene settings, camera, grid, autosave | `9f71c94` |
| 7 | Engine: changing `.rml` and `.rcss` as text. Editor: UI documents | `672f412`, `1f5647f` |
| 7b | UI screens in scene files, endpoints for hover, focus, show and hide. Decided by the user: the engine plays no UI sounds, games do from endpoints | `3733cb8` |
| 8 | Materials: replaced by name while the scene runs, and edited | `21ce5f0`, `aa09f01` |
| 9 | Assets: list with search, dragging into the scene, importing, prefabs | `aa09f01` |
| 10 | Terrain and foliage brushes with undo | `1cb34e5` |
| 11 | Regions of large worlds | in the commit "Added large worlds to the editor" |

## Found on the way

- Pictures have to be looked at as a level designer would. Textures were almost black in new scenes, which comparing names and even pixels didn't show: `srgbOutput` was off.
- `quiet.sh` and `gpu.sh` must never be nested: both take the graphics slot, and the queue of all sessions stood still for 50 minutes.
- The real mouse disturbed checks which post mouse messages: posted ones carry a mark now.
- A worktree counts as free only after `git status`, its branch and the owner were looked at, not by an older note.

## Left open

- UI: shadows, gradients and blur, which the drawing of the engine lacks. A switch to hide elements in the preview.
- A preview ball for materials. Loaded textures and models stay as they were after an import until the editor starts again.
- Painting plants on a large landscape uploads all of them again for each change, up to 50 MB a frame with 16 full tiles. The autosave takes about 24 ms of one frame there.
- A change of a material which needs new meshes takes about 0.15 s in Debug with 500 users, since each is made again on its own.
- A large world: several changed regions open at once. Where neighbours disagree at a corner, one edge stays marked.

Never operated with a real mouse, only by made-up input or posted messages: flying, orbit, pan and wheel, dragging in the tree, from the panels into the scene and with the brushes, file dialogs, double click and drag on the map of a world, questions about replaced materials and files changed by other programs, input methods in the preview of UI documents.
