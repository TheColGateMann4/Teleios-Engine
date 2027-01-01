# Milestone 8: scene editor, plan

Status: planned, no code. The decisions below are open until the user has answered them. Facts with file and line: [scene-editor.md](../research/scene-editor.md).

Goal from `ROADMAP.md`: a new map is built, saved and played without writing code.

## What is missing in the engine

The hard parts are not the windows, but five things below them:

1. **An update without simulation.** `Application::Update` always steps physics, systems and timers.
2. **Ids which stay.** Ids only survive a load into an empty scene. Everything else, prefabs included, gives new ones, so deleting can't be undone and references break.
3. **Picking.** Only bodies can be hit by rays. Lights, decals, cameras and meshes without a body can't, and there is no ray from the mouse.
4. **Materials can't be changed** once they have a name: `Scene::AddMaterial` keeps the first.
5. **Components of a game which are not registered are lost** when a map is saved, without a word.

## Decisions for the user

| # | Question | Recommended | Instead |
| --- | --- | --- | --- |
| 1 | How do components and tools of a game get into the editor? | The editor is a library. Each game builds its own small editor program from it and registers its types, as it does for the game | A DLL which the editor loads: reloading while it runs, but engine state would exist twice. Needs the engine as a DLL first |
| 2 | How does undo work? | One step for each change with the old and the new value. Created and deleted objects are kept as bytes and come back with their ids | A copy of the whole scene for each step: simple, but too slow and too large for big maps |
| 3 | What does Stop do? | The scene is saved to memory at Play and loaded at Stop | A second scene beside it: nothing to restore, but twice the memory, and two scenes at once were never tried |
| 4 | How do the windows look? | Panels which dock, with the scene in the free middle. Uses the docking version of ImGui | Loose windows over the scene as today: no work, but messy with many panels |
| 5 | Gizmos from a library? | Our own, drawn with the debug lines of milestone 5. No new library, and the matrices are ours | ImGuizmo (MIT): faster to have, but its fit with our matrices and ImGui version is not confirmed |
| 6 | How are large worlds edited? | One region at a time first, its neighbours only shown | The whole world at once: nicer, but needs streaming which saves |
| 7 | What belongs to the first version? | Parts 1 to 5 below, which already meet the goal | Also terrain and foliage brushes before the first usable version |

Small ones, decided unless the user objects: panels are made from the type descriptions, with hand-made ones where that isn't enough. Picking tests the boxes of objects first, then their triangles where the geometry is kept. Importing runs `AssetImporter` as a program of its own.

## Parts

Each can be committed by itself. None of the sizes is measured.

1. **Engine: edit mode.** An update which draws and moves the camera, but runs no physics, systems, timers or animation. Hides the built-in inspector.
2. **Engine: entities as bytes with ids.** Writes some entities and restores them with the same ids, also into a scene with others. Duplicate gives new ids, with references inside of the copy translated. Needs tests for references from outside.
3. **Engine: ray from the mouse and picking** of everything with a place, icons for what has no mesh.
4. **Editor: window, object tree, inspector, undo.** Adds, removes and changes components, warns of types which are not registered.
5. **Editor: gizmos, create, duplicate, delete, save, play and stop.** The goal is met here.
6. **Materials**: replaced by name while the scene runs, and edited.
7. **Assets**: a list with search, dragging into the scene, importing.
8. **Terrain and foliage brushes** at the mouse, with undo by rectangles.
9. **Regions of large worlds.**

1, 2 and 3 don't depend on each other. 4 needs 1 and 2, 5 needs all of them and the debug lines. 6 to 9 come after 5 in any order.

## To find out first

- How long saving and loading of a real map takes, since Play and Stop depend on it
- Whether ray casts hit terrain
- What the docking version of ImGui changes for the existing windows
