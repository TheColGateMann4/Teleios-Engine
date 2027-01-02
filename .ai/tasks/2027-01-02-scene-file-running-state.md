# Running state in scene files

Status: done on 2027-01-02, apart from the open points

Goal: a loaded scene or prefab goes on without code of the game which makes things again. Before, `SceneFile` left out joints, sleep, timers, coroutines and playback positions.

## Decisions

- **Joints** tell their whole state as plain data, with their frames in the bodies. So angle 0 stays where it was, also for a door which is saved half open. `PhysicsJointsComponent` on the entity of body A owns them, made with `PhysicsJoints::Add`. Joints which the game makes with `PhysicsWorld` still belong to the game, and saving reports them.
- **Sleep** is kept by scene files and undo. Instances of prefabs and copies are awake, since nothing may be below them at their new place.
- **Timers**: a function can't be written to a file, a name can. The game registers actions by name, and timers with an action are saved with the time that is left. `Scene::DestroyAfter` is one of them.
- **Coroutines**: their frame can't be saved. One which is registered by name is started again with the step it had reached and the rest of its wait. The coroutine has to go to that step itself.
- An action which isn't registered is reported, kept and saved again, so that the editor loses nothing.
- **Playback position** is kept by scene files and undo, also of paused sources. Sounds of prefabs start from the beginning, as before.

- **Rules of the format**, agreed with the session of milestone 8: loading and saving gives the same bytes, also without simulation. A scene which has none of the new state keeps its bytes, so each part is a component type of its own (sleep and playback position too, not fields of the body and the source). `SceneFragment` brings joints back between a restored body and one which stayed. `Editor.exe -check` runs in each tree.
- **The audio system pauses while nothing is simulated** (`AudioSystem::SetPaused`, called by `SetSimulating` of both applications instead of muting the master bus): positions stand still, so reopening a scene gives the same bytes, and a short sound doesn't run out while the editor is open. A position which was set is given back exactly until the voice has played on from it.
- `master.sh`: this session is A, milestone 8 is B.

## Result

| Part | Branch | State |
| --- | --- | --- |
| Joints | `stream/joints` | done |
| Timers and coroutines | `stream/timers` | done |
| Sleep | `stream/joints` | done. A loaded body is awake for one step, since PhysX wakes a sleeping one only from touches it has found |
| Playback position | `stream/audio-position` | done |
| Facts: bodies on child entities | | [report](../research/bodies-on-child-entities.md) |

## Open

- Only entities without a parent can have a body, so a prefab has at most one, on its root. A door which hangs on the world works, a prop of two jointed bodies doesn't fit into a prefab.
- Recommended for that, the user decides: prefabs with several roots, which are placed together, as scene files and fragments have them already. Bodies on children would change the physics system, editor, navigation, ragdolls and replication, which all take the local transform of a body for its place in the world.
- A game has to use `PhysicsJoints::Add` and `SceneActions`. The playground of the Sandbox still makes its joints with `PhysicsWorld`.
- Undoing a change of the clip of a source in the editor brings the clip back at position 0.
- Not heard with a real device: pausing and resuming, and a stream which is still decoding after a seek.
