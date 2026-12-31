# Terrain and large worlds

Checked at: 856cba0 (2026-12-31)
Covers: Src/Physics/PhysicsShape.h Src/Physics/PhysicsTypes.h Src/Physics/PhysX/PhysXGeometry.cpp Src/Physics/PhysX/PhysXGeometry.h Src/Physics/PhysX/PhysXWorld.cpp Src/Graphics/RenderGraph/RenderGraph.cpp Src/Graphics/RenderGraph/RenderPass/FoliagePass.cpp Src/Graphics/RenderGraph/RenderPass/FoliageVelocityPass.cpp Src/Graphics/RenderGraph/RenderPass/WaterPass.cpp Src/Scene/Scene.cpp Src/Scene/Systems/ShadowViewCache.cpp Src/Scene/Systems/LightSystem.cpp Src/Scene/Systems/LodSelection.h Src/Scene/Components/LodComponent.h Src/Scene/Components/CameraComponent.h Src/Scene/Components/TransformComponent.h Src/Scene/SceneLimits.h Src/Scene/Replication/ReplicationProtocol.h Src/Audio/AudioPathfinder.h .ai/research/unturned-engine-requirements.md ROADMAP.md
Uncommitted at the time: `Teleios Engine.sln` (modified), `Src/Serialization/` and `Tests/Src/SerializationTests.cpp` (untracked). None of them is in the files above.

Sources for section 1 and section 4 are PhysX headers in `vcpkg_installed/x64-windows/x64-windows/include/physx` and NVIDIA's public PhysX docs. The PhysX headers are 5.x; the web pages found were 3.3.4, 5.3.1, 5.4 and 5.6 docs, so exact constants should be checked against the installed headers before use.

## Answer

1. **Heightfields (PhysX).** The engine has no heightfield shape. `PhysicsShapeType` has seven values: Box, Sphere, Capsule, Pyramid, Convex, Mesh, Compound (`Src/Physics/PhysicsShape.h:6-15`). Adding one means a new class, an enum value, a case in `PhysXGeometry::GetSimplePart`, and a rule in `CreateBody`. PhysX facts: the sample is `PxHeightFieldSample` (int16 height, scaled by `heightScale`; a material byte whose low 7 bits are the material index of the lower triangle and whose top bit is the tessellation flag; `PxHeightFieldMaterial::eHOLE = 127` marks a hole). Samples are `nbRows * nbColumns`, copied at creation, and `(rows-1)*(columns-1)` cells are used. Scales are `rowScale`, `columnScale` (XZ) and `heightScale` (Y), all must be positive and above the `PX_MIN_HEIGHTFIELD_*_SCALE` minimums. The only format is `eS16_TM`. Flag `eNO_BOUNDARY_EDGES` exists. Heightfields and triangle meshes cannot be simulation shapes on a dynamic actor unless the actor is kinematic (PhysX 5.3.1 Rigid Body Collision docs). Trigger on a triangle mesh is already refused by the engine (`PhysXWorld.cpp:344-349`); the same rule is likely wanted for heightfields. Cooking is done once per shape and cached in `PhysicsShape::GetCookedShape` (`Src/Physics/PhysicsShape.h:37-39`), which is documented as safe from several threads. Cost of cooking a large heightfield and the thread safety of `PxCooking` itself: unknown (no official figure found). NVIDIA forum advice (not official) is to split large heightfields into smaller ones, which the engine's tiles would do anyway.

2. **Render passes.** `FoliagePass` and `WaterPass` draw without jobs. Both are created in `RenderGraph::Initialize` by hand and do their own draw lists (`RenderGraph.cpp:88-98` foliage, `:163-170` water). Foliage writes rt0, rt1, rt2 with its own `LessEqual` depth test and writes depth (`FoliagePass.cpp:63-68`), culling off (`:80`). It needs no depth draw of its own. Its velocity is `FoliageVelocityPass`: `Equal` depth test, no depth write, and it is active only when upscaled and the foliage has wind draws (`FoliageVelocityPass.cpp:13-15`, `:29-32`, `RenderGraph.cpp:230`). Water renders its depth prepass with `LessEqual` and depth write on, and the colour pass with no depth write (`WaterPass.cpp:120-123`). It copies the scene target to a second texture to sample it (`WaterPass.cpp:31`, `:248-250`). Neither foliage nor water is in the shadow passes: `ShadowPass` only consumes `JobType::Depth` (ARCHITECTURE section 5), and nothing in `FoliagePass` adds to shadow maps (confirmed by grep, no match in `ShadowPass.cpp`). Foliage has no culling of its own in `FoliagePass.cpp` (grep for `Cull|Frustum|Bounds` found only the rasterizer line).
   - Shadow cache: `ShadowViewCache::Update` redraws (visibility resize, `revision++`) when a view's frustum changes or it is not valid (`ShadowViewCache.cpp:7-27`). Changes come from `m_changedCasters`, filled when a mesh with a depth draw moves, is added or removed (`Scene.cpp:914`, `:1170`), and `m_changedIndices` (`Scene.cpp:1126`, `:1262`). Terrain would need to add its own entries here if it casts shadows, or be drawn as a depth-only job of its own. Shadow cascade far distance is `camera.settings.farZ` (`LightSystem.cpp:230`), and point and spot lights use `GetShadowFarZ(range)` clamped to 400 m (`LightSystem.cpp:43-45`, `LightSystem.h:33-34`).
   - Terrain could copy: a pass with its own pipeline state and a depth-equal velocity pass (the foliage pattern), and the `LodSelection` mechanism below. It cannot copy: the G-buffer `Equal` rule (ARCHITECTURE section 5), unless it writes its own depth draw. Terrain as a `GBuffer` job needs a `Depth` job too.

3. **Precision.** Positions are `DirectX::XMFLOAT3` floats (`TransformComponent.h:37`); replication writes them as raw floats (`ReplicationProtocol.h:16-21`), and it rejects values above 1e9 (`SceneEntityReplicator.cpp:139`). Float32 has 24 bits of mantissa: at 1 km the step is about 0.06 mm, at 10 km about 1 mm, at 100 km about 8 mm, at 1000 km about 6 cm (computed; not from a source). The render path is float32 everywhere. Nothing in the engine rebases the origin. Camera far is 400 m (`CameraComponent.h:10-11`), so the depth buffer and cascades are not stressed at tile scale. Culling, shadow cascades and the camera are set for a small world: the far plane, `shadowFarZ` 400 m, cascade count 4 at 2048 (`SceneLimits.h:15-17`). The audio pathfinder grid spacing is 1.5 m (`AudioPathfinder.h:43`), so a world of several kilometres means a grid of many cells, but the search is local around the listener (`AudioPathfinder.h` comments, read only partly). Networking sends floats (see above). The ROADMAP asks for "several tiles" and "a server with several players". A tile of 1024 m at float32 keeps sub-cm precision, which is enough for the first tiles; a multi-tile world of tens of km would need a floating origin (inferred).

4. **Terrain LOD options (sources below).**
   - Chunked LOD (Ulrich 2002): a quadtree of chunks, each a small regular grid, with skirts or flanges to hide cracks between chunks of different level. Needs no GPU features. Skirts are the simplest seam fix; they also hide holes poorly (inferred).
   - CDLOD (Strugar 2010): a quadtree of regular grids, one LOD function over the whole mesh based on 3D distance, with vertex morphing between levels, so no cracks between levels. It draws one grid instance per node. Holes are not specified in the paper summary; a hole would need a mask or a skipped node (inferred). Works with a fixed collider resolution, since the collider is a separate heightfield of its own.
   - Geometry clipmaps (Losasso & Hoppe 2004): nested rings of regular grids around the viewer, refilled as the viewer moves. Fixed vertex count, but the seams between rings need a transition strip, and it is awkward for holes and for tiles loaded around points (inferred).
   - Mesh shaders (DX12 Ultimate): an amplification shader culls and chooses detail per meshlet, and the mesh shader emits up to 256 vertices and 256 primitives per group (community tutorial, not Microsoft). The engine has no mesh shader path; `DispatchMesh` is in the docs above. Needs hardware support and a fallback path (Microsoft notes conversion to index buffers).
   - Fixed collider resolution: every option above varies the drawn resolution while the collider stays at one resolution. The Unturned report gives the terrain collider per tile (`LandscapeTile.cs:99`, `:804`, see section 5), so the same split fits. PhysX has no LOD for heightfields (inferred from the API, not from a doc page), so the collider is one heightfield per tile.
   - The engine already has per-object discrete LOD: `LodSelection` picks a level per mesh by screen size with hysteresis (`LodSelection.h:37-60`, `LodComponent.h:4-19`, `LevelOfDetail::GetScreenSize` at `LodSelection.cpp:13-16`). It is reusable for terrain tiles as whole objects, not for vertices inside a tile.

5. **Unturned report.** The report (`.ai/research/unturned-engine-requirements.md`) states the terrain facts below. Tile is 1024 m horizontal and 2048 m vertical. Heightmap is 257 samples (4 m step). Splatmap is 256 texels, 2 splat textures of 4 channels, so 8 layers per tile. Holes are 256x256 bits per tile. Tiles are saved as `Landscape/Heightmaps/*.heightmap` and `Landscape/Holes/*.bin`. The terrain collider is `TerrainCollider` per tile, and holes change at run time (`LandscapeHoleVolumeManager.cs`). Foliage is drawn in instanced batches of up to 1023 instances per call. Those are the numbers to target. The report has no section on streaming or on how tiles load around players (the streaming part of the report was not read).

## Findings

- No heightfield type in the engine: `Src/Physics/PhysicsShape.h:6-15`, `Src/Physics/PhysX/PhysXGeometry.cpp:194-240` (switch over types), `Src/Physics/PhysX/PhysXGeometry.cpp:299-341` (triangle mesh cooking, cached).
- Dynamic bodies can't have a triangle mesh, and triggers can't either: `Src/Physics/PhysX/PhysXWorld.cpp:344-349`. Inertia of a body with a triangle mesh is taken from a box around its shapes: `Src/Physics/PhysX/PhysXGeometry.cpp:168-170`.
- Body creation: `PhysXWorld::CreateBody` at `Src/Physics/PhysX/PhysXWorld.cpp:330`, static/dynamic actor creation at `:364-366`.
- Parts of a shape: `PhysXGeometry::GetParts` in `Src/Physics/PhysX/PhysXGeometry.h:35`.
- Shape cache is per shape and mutexed: `Src/Physics/PhysicsShape.h:37-39` and `:125-135` (triangle mesh is a separate class).
- Passes: `FoliagePass.cpp:63-68,80`, `FoliageVelocityPass.cpp:13-15,29-32`, `WaterPass.cpp:120-123,31,248-250`, `RenderGraph.cpp:88-98,163-170,230`.
- Shadow cache: `Src/Scene/Systems/ShadowViewCache.cpp:7-27`, `Scene.cpp:914,1126,1170,1249,1262`.
- Far planes: `CameraComponent.h:10-11` (near 0.1, far 400), `LightSystem.h:33-34`, `LightSystem.cpp:43-45,230`, `SceneLimits.h:15-17`.
- Positions: `TransformComponent.h:37`, `ReplicationProtocol.h:16-21`, `SceneEntityReplicator.cpp:139`.
- LOD per object: `LodSelection.h:37-60`, `LodComponent.h:4-19`, `LodSelection.cpp:13-16,132-188`.

## Inferred

- A heightfield shape would be a `PhysXHeightField` case in `GetSimplePart`-style dispatch, with its own sample format, and triggers should be refused the same way as triangle meshes (the PhysX restriction is documented for dynamic actors; the trigger rule is the engine's own, extended by analogy).
- Terrain as a plain object needs either a new `JobType` and pass, or a `FoliagePass`-style pass with its own `Depth` draw if it must cast shadows. Shadow redraws need the `m_changedCasters` path (`Scene.cpp:1170`).
- Tile seams: visual seams are handled by skirts or morphing; physics seams come from neighbouring heightfields sharing edge samples. The flag `eNO_BOUNDARY_EDGES` is the PhysX tool to remove boundary contacts at tile edges (inferred from its name and the header, not from a guide page).
- Floating origin is needed once a world is many km across; below that, float32 is enough.

## Unknown

- Official PhysX 5.5 heightfield cooking cost and whether `PxCooking` is thread-safe for concurrent cooks (not found in the docs read).
- Whether PhysX 5.5 allows heightfield triggers, and whether `GetPenetrations` (`PhysicsWorld`) works with heightfields (not checked in headers in this pass).
- Whether vehicles and character controllers in the playground sample use queries that work with heightfields (`PlayerCharacter`, `Vehicle`, not read).
- Holes in CDLOD: not in the paper summary found; the method for holes in the terrain renderer is unknown.
- What the Unturned report says about streaming tiles around players (not in the report sections read).
- Foliage/water in the G-buffer: whether `FoliagePass` needs a depth draw of its own to match `GBufferPass` (only the depth setting was read).

## Sources

- PhysX headers used: `vcpkg_installed/x64-windows/x64-windows/include/physx/geometry/PxHeightFieldSample.h`, `PxHeightFieldDesc.h`, `PxHeightFieldGeometry.h`, `PxHeightFieldFlag.h`, `PxGeometry.h`.
- PhysX heightfield sample: https://docs.nvidia.com/gameworks/content/gameworkslibrary/physx/apireference/files/structPxHeightFieldSample.html
- PhysX heightfield material (hole = 127): https://docs.nvidia.com/gameworks/content/gameworkslibrary/physx/apireference/files/structPxHeightFieldMaterial.html
- PhysX 5.3.1 rigid body collision (dynamic actor restriction): https://nvidia-omniverse.github.io/PhysX/physx/5.3.1/docs/RigidBodyCollision.html
- PhysX best practices (scene-query flag, BVH34): https://docs.nvidia.com/gameworks/content/gameworkslibrary/physx/guide/Manual/BestPractices.html
- Strugar, CDLOD paper and code: https://github.com/fstrugar/CDLOD (paper DOI 10.1080/2151237X.2009.10129287)
- Losasso & Hoppe, Geometry Clipmaps (SIGGRAPH 2004): https://hhoppe.com/proj/geomclipmap/ ; GPU Gems 2 chapter 2: https://developer.nvidia.com/gpugems/gpugems2/part-i-geometric-complexity/chapter-2-terrain-rendering-using-gpu-based-geometry
- Ulrich, Chunked LOD (SIGGRAPH 2002), no free copy found; secondary description only.
- Microsoft DirectX 12 mesh shaders: https://microsoft.github.io/DirectX-Specs/d3d/MeshShader.html and https://devblogs.microsoft.com/directx/coming-to-directx-12-mesh-shaders-and-amplification-shaders-reinventing-the-geometry-pipeline

## Added by the main agent

Checked in the installed headers (PhysX 5.5, `vcpkg_installed/x64-windows/x64-windows/include/physx`). These answer two points of "Unknown":

- Heightfields can't be triggers, like triangle meshes (`PxShape.h:90`).
- `PxGeometryQuery::computePenetration` works with heightfields against everything but planes, meshes and other heightfields (`geometry/PxGeometryQuery.h:150-157`), so `GetPenetrations` of a capsule or box can find them.
- The hole material is 127 in this version too (`geometry/PxHeightFieldSample.h:49`).
- Cooking cost and its thread safety are still unknown. The headers say nothing about it: measure it.
