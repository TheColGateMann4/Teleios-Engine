# Scene state for saving

Checked at: afacff3 (2026-12-31)
Covers: Src/Scene/Components Src/Scene/Scene.h Src/Scene/Scene.cpp Src/Scene/EntityFactory.cpp Src/Scene/ModelImporter.cpp Src/Scene/Systems Src/Ecs Src/Physics/PhysicsTypes.h Src/Physics/PhysicsShape.h Src/Physics/PhysicsBody.h Src/Physics/PhysicsJoint.h Src/HeadlessApplication.cpp Src/Networking/PacketWriter.h Src/Networking/PacketReader.h
Uncommitted at the time: none

Shortened by the main agent from the reply of the researcher. The headers of the components mark saved and runtime data. Line numbers were not all checked again.

## What the marked fields are not enough for

| Component | Missing |
| --- | --- |
| `MaterialComponent` | Only names. Colors and paths are in `Material`, which needs `Graphics` |
| `ModelComponent` | One node can't be rebuilt alone, only the whole file |
| `PhysicsComponent` | `description` is a copy from the creation. Velocities, mass, damping, locks and gravity have to be read from the body |
| `AudioSourceComponent` | Path and load mode of the clip. `description.bus` is a raw pointer, and buses can't be found by name |
| `AudioGeometryComponent` | All triangles |
| `SkinComponent` | Weights of the vertices, which only the file has |
| `AnimatorComponent` | No marks. The `AnimationSet`, and progress of fades, which is private. The rest can be restored with `Play`, `SetTime`, `AddLayer`, `SetJointOverride` and so on |
| `DecalComponent` | Material, whose images can be made in code |
| `FoliageComponent` | The whole field. It is plain data, made with a callback |
| `CameraRenderTargetComponent` | The texture is a GPU target without a source |
| `LodComponent` | Which files or shapes the other levels came from |

Everything else is complete: transform, name, hierarchy, all lights, camera, free camera, water, particles, primitive, light sphere, reverb volume. Meshes of primitives, light spheres and camera frustums can be rebuilt from their component.

## Order on load

- `Registry::Add` throws for a component which exists.
- Set parents before adding bodies: a child can't get a body (`Scene.cpp:431`), and an entity with a body can't get a parent (`:102`).
- `LodComponent` and `ViewModelComponent` have to be there before the meshes are initialized.

## Ids

- `IdComponent::id` counts up from 0 in `CreateEntity` (`Scene.cpp:63`). It stands for age: root order, `GetEntitiesByAge`, shadow slots, draw order. **It has to be unique, and larger for newer entities.** A loader has to move `m_nextId` past the largest loaded one.
- `NameComponent::index` comes from `m_nameCounters`, which has to be moved in the same way.
- `NetworkEntityId` is independent of it.

## References to entities

`HierarchyComponent` (parent, children), `JointAttachmentComponent::animator`, `SkinComponent::animator`, the active camera, and the owners of timers and coroutines. `PhysicsBodyDescription::userData` is set from the entity in `AddPhysicsBody`.

Joints are not components. The application owns them, and anchor, axis, limits and motors can't be read back.

## Physics

- All shapes can be read back: half extents, radius, height, points, vertices and indices, parts of a compound.
- Bodies give pose, velocities, mass, center of mass, damping, locks, gravity and sleeping, but not friction, restitution or `reportsContacts`, which are in the description. Sleep can't be set, only `WakeUp`.

## State outside of components

`SceneEnvironment` and `PostProcessSettings` (plain data), active camera, materials by name, time scale. Not possible to save: systems, timers, coroutines. Not part of the scene: physics options, audio buses, `DayNightCycle`. The sky picture is a fixed path in `SkyboxPass.cpp:46`.

## Emptying a scene

- There is no `Clear`. Destroying all roots works, at the next update. Timers and coroutines without an owner stay, and materials stay forever. `AddMaterial` with a known name is ignored silently (`Scene.cpp:296`).
- Without an active camera, `Scene::Update` takes the oldest one or creates one.

## Headless

- `UpdateHeadless` throws for a `MeshComponent` (`Scene.cpp:774`). `Material` needs `Graphics`. All other components can exist, lights and particles just do nothing.

## Existing tools

- `PacketWriter` and `PacketReader`: raw little endian values, strings and arrays with 32 bit counts. The reader never throws or reads past the end, and an error stays. No versions.
- No reflection. The inspector asks for each component by hand.
