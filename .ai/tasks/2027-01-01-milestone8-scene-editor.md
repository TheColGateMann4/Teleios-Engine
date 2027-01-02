# Milestone 8: editor

Status: in work since 2027-01-01, 20:30. Facts with file and line: [scene-editor.md](../research/scene-editor.md).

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

| # | Part | Needs | State |
| --- | --- | --- | --- |
| 1 | Engine: entities as bytes which keep their ids, duplicate | | stream `Teleios-renderer`, `stream/editor-entities` |
| 2 | Engine: types of components from a file, components kept as data | | done, on `master` as `2f83854`. Debug 798 of 798, Release 796 of 796 |
| 3 | Engine: update without simulation, ray from the mouse, picking, docking | | stream `Teleios-debugdraw`, `stream/editor-view` |
| 4 | Engine: endpoints of triggers and UI elements, sample which listens | 2 | stream `Teleios-endpoints`, `stream/editor-endpoints` |
| 4b | Engine: bodies, triggers, sounds and decals which the inspector can edit, objects from a menu | 2 | stream `Teleios-animation`, `stream/editor-objects` |
| 5 | `Editor.exe`: window, object tree, inspector, add and remove components, undo, open and save | 1, 2, 3 | |
| 6 | Editor: gizmos, create, duplicate, delete, icons of what has no mesh, endpoints. **First usable version** | 4, 4b, 5 | |
| 7 | Editor: UI documents, preview, then texts, classes, styles and elements, endpoints | 4, 5 | |
| 8 | Materials: replaced by name while the scene runs, and edited | 5 | |
| 9 | Assets: list with search, dragging into the scene, importing | 5 | |
| 10 | Terrain and foliage brushes with undo | 6 | |
| 11 | Regions of large worlds | 6 | |
