# Physics: PhysX 5.5 facts for shapes, queries, events and joints

Checked at: dac56d1 (2026-12-31), before the work of milestone 1
Covers: Src/Physics/PhysicsWorld.h Src/Physics/PhysicsBody.h Src/Physics/PhysicsTypes.h Src/Physics/PhysicsShape.h Src/Physics/PhysX/PhysXWorld.cpp Src/Physics/PhysX/PhysXBody.cpp
Uncommitted at the time: Teleios Engine.sln

Shortened by the main agent. PhysX headers are in `vcpkg_installed/x64-windows/x64-windows/include/physx/`, version 5.5.0. Facts come from the comments in these headers.

## Engine before the change

- One shape for each body. `userData` of an actor is its `PhysXBody`, shapes have none.
- Filter data: `word0` is the layer, `word1` of the query data marks triggers. Trigger pairs are suppressed in the filter shader, and there is no event callback.
- Mass comes only from `description.mass`, with `PxRigidBodyExt::setMassAndUpdateInertia(body, mass, nullptr, true)`. With `nullptr` the center of mass is calculated from the shapes.
- `Scene::DestroyEntity` only marks. Bodies go in `Scene::Update`, so entities can be destroyed from anywhere.
- Users which count results of overlaps: `PhysicsSampleApplication.cpp` (`CountBodiesInTrigger`), `NetworkSampleCheckTools.cpp` (`CountBodies`).

## Queries

- `PxGeometryQuery::computePenetration` (`geometry/PxGeometryQuery.h:179`): all pairs except mesh with mesh, heightfield or plane. `direction * depth` moves the first object out of the second.
- `PxScene::sweep` and `overlap` (`PxSceneQuerySystem.h:213`, `:241`) take box, sphere, capsule and convex only, against everything.
- Results are for each shape, so a body with several shapes can come several times (inferred).

## Events (`PxSimulationEventCallback.h`)

- Sent inside `fetchResults`, on the calling thread. Nothing may be created, destroyed or changed there (`:837`): store them and act afterwards.
- Actor and shape pointers of removed objects dangle. `eREMOVED_ACTOR_*`, `eREMOVED_SHAPE_*` mark them.
- `onTrigger` gives touch found and lost, never persists. Triggers don't notice other triggers. Pair flags: `eTRIGGER_DEFAULT`.
- Ignored before the filter shader: static with static, and static or kinematic with kinematic, unless one is a trigger (`PxFiltering.h:568`).
- `onConstraintBreak`: the constraint may not be released inside.

## Meshes (`cooking/`)

- `PxCreateConvexMesh`: at most 255 vertices and polygons. `ePOLYGONS_LIMIT_REACHED` still gives a hull, which doesn't contain all points.
- `PxCreateTriangleMesh`: only for static and kinematic bodies, and not for triggers.
- Negative scale only works for triangle meshes (`geometry/PxMeshScale.h:56`).

## Bodies and joints

- `PxRigidBodyExt::addForceAtPos` (`extensions/PxRigidBodyExt.h:186`), `PxRigidBody::addTorque`, `setLinearDamping`, `setAngularDamping`, `PxRigidDynamic::setRigidDynamicLockFlags` (`PxRigidDynamic.h:310`).
- Joint functions take `(physics, actor0, localFrame0, actor1, localFrame1)`, a null actor is the world, at most one. Limits are in `extensions/PxJointLimit.h`, breaking is `PxJoint::setBreakForce`.
- `PxD6Joint` covers hinge, slider and ball with limits and drives. `PxSphericalJoint` has no twist limit, `PxPrismaticJoint` no drive.
- **Release joints before their actors.** A joint keeps a dangling pointer otherwise.
