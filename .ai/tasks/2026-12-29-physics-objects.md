# Physics on scene objects, with a sample scene

Status: done

## Goal

Let any `SceneObject` take part in physics, and show the current physics features in a Sandbox scene. Requested by the user on 2026-12-29.

## Decisions

- `PhysicsBody` is a component owned by a `SceneObject`, not a subclass, so loaded models can use it too. It lives in `Src/Scene/`; `Src/Physics/` stays independent of the scene.
- Poses are interpolated between fixed steps. `Application::OnFixedUpdate` runs before each step.
- `Primitive` (box, sphere, capsule) is drawn from the same `PhysicsShapeDescription` as its collider.
- `physics` is declared before `scene` in `Application`, so bodies are destroyed before their world.
- `Cube`, `Sphere`, `Pyramid`, `Capsule` and `Quad` (`Plane` was already taken) are thin classes over `Primitive`, using the same PBR `Material` as models, coloured or textured (user, 2026-12-29). The old emissive `Sphere` becomes `LightSphere`.
- Needed renderer fixes: untextured materials, normal encoding in the G-buffer, shadows that follow moving objects.
- The physics sample is Sandbox's default scene; `-models` starts the user's model scene.

## Status

- [x] Implementation
- [x] Review, builds and visual check
- [x] Docs
