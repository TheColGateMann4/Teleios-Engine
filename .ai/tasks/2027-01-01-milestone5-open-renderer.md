# Milestone 5: open renderer

Started 2026-12-31, finished 2027-01-01, in several worktrees at once.

**Done when:** a sample adds a material shader, a pass and a generated mesh without a change in `Src/`. That is `Sandbox.exe -renderer`.

## Parts

1. [x] Materials with shaders of the application (`SurfaceShader`, `Surface.hlsli`)
2. [x] Passes of the application at five places of the frame (`RenderStage`, `FullscreenEffectPass`, `Renderer::AddPass`)
3. [x] Tint and data of single instances (`InstancePropertiesComponent`)
4. [x] Meshes made in code (`MeshGeometry`, `EntityFactory::CreateMesh` and `SetMesh`)
5. [x] Lines and shapes for debugging (`DebugDraw`)
6. [x] Sample `-renderer`

## Decided

- A surface shader is one file with `ShadeSurface` and, if it moves vertices, `MoveVertex`. The engine keeps its own shaders around it, so that lighting, shadows, depth and motion vectors stay right.
- Its registers are in space 4, apart from those of the engine.
- `GeometryPass` is refused as a pass of the application: it depends on the job types of the engine.
- Effects of the application are not saved in scene files, materials with surface shaders are.
- Instance properties are public fields which are compared in each frame, without setters. Only entities with the component are visited.
- Geometry never changes. A changed mesh is a new one, so that entities can share buffers.
- Debug lines are drawn after post processing, so that their colors are those which were given.

## Measured (Release, VSync on, quiet machine)

| What | CPU | GPU |
| --- | --- | --- |
| Sample, 1600x900, all effects off | 0.84 ms | 1.19 ms |
| The same, all on | 0.87 ms | 2.26 ms |
| 10 000 cubes, without and with tints | 0.65, 0.74 ms | 0.76, 0.73 ms |
| The same, data which changes in every frame | 0.86 ms | 0.73 ms |
| 10 000 short debug lines | 0.19 ms for the calls | 0.65 ms |
| Mesh of 102 400 vertices | 20 to 31 ms to make the geometry, 2.4 to 6.3 ms to create the entity | |

The crowd of `-navigation` took 0.06 to 0.10 ms more GPU time with instance properties, cause not found.

## Not checked

- Transparent surface shaders with instance properties, instance properties with levels of detail and in render textures
- The motion vectors of moved vertices by themselves. Pictures with DLSS look right
- Debug lines of contact handlers with real contacts
- The launcher card, keys by hand and `-fullscreen`

## Open, found while writing the sample

- Constants of an effect are matched by hand between C++ and HLSL, nothing checks them.
- A surface shader on an imported model means copying each of its materials.
- A pass of one's own repeats about 40 lines of `FullscreenEffectPass`, and there is no helper for a picture of the last frame.
- A removed pass can't be added again, a new one has to be made.
- `SurfaceInput` has no direction of view.
- Passes can't write velocity, so trails smear with DLSS.
- `Effect.hlsli` fixes the inputs, a pass with others can't include it.
