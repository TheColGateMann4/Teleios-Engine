# Milestone 3: large worlds

From `ROADMAP.md`. Goal: a camera and a physics body cross a map of several tiles without stalls and at a steady frame rate.

Started 2027-01-01 in the overnight session, so the rules of "Overnight session" in `2026-12-31-milestone2-scenes-and-assets.md` apply: decide and write it down, nothing related to networking, VSync on, no push.

## Known

- `.ai/research/terrain-and-large-worlds.md`: PhysX heightfields, passes and shadow cache, precision, ways of level of detail, sizes of Unturned.
- Loading in the background from milestone 2 (11b): a handle prepares a scene, prefab or model, creating it then takes one frame.

## Decisions

- **Terrain in tiles, CDLOD**: each tile has a quadtree, every node draws the same grid with instancing, heights come from a texture in the vertex shader and morph between levels by distance. One function of distance for all tiles, so there are no cracks inside of or between tiles, without skirts. Chunked LOD needs skirts and a mesh for each chunk, clipmaps don't fit tiles which are loaded around points, mesh shaders need a second path.
- **Holes are a mask of cells**, read by the shaders (`clip`) and as hole material of the heightfield. The same cells for both, so what is seen and what can be walked through agree.
- **Sizes are free for each terrain**: default 1024 m, 257 height samples (4 m), 256 texels of weights, 8 layers. Neighbours share their edge samples.
- Weights of 8 layers in two textures, the four strongest are sampled for a pixel. Textures of layers through the indices of the descriptor heap, like materials.
- Terrain draws itself (like `FoliagePass`), but also into depth and shadows. It is no set of `RenderJob`s, which would need one mesh for each node.
- **A tile is an asset** (`.terrain`), made from data by game or editor. A 16 bit heightmap picture can be turned into tiles.
- **World in regions**: a world file lists square regions, each with the path of its scene file, which may hold a terrain tile. `WorldStreaming` loads regions around given points with a radius to load and a larger one to unload, nearest first, with the handles of 11b. Without `Graphics` the same, for a server with several points.
- A region which is unloaded is given to a function of the game first, which can save its changes. Whether a game keeps them is its own matter.
- Positions stay float: 1 mm at 10 km. No floating origin.

## Parts

1. [x] Terrain data, asset, importer, heightfield collider, height and normal at a point. No GPU
2. [x] Drawing terrain: levels of detail, layers, holes, depth, shadows, velocity
3. [x] `TerrainComponent` in scene files, changing heights, weights and holes while running, foliage and decals on terrain
4. [x] World file and `WorldStreaming`
5. [ ] Sample which crosses several tiles, measured
6. [ ] Docs, roadmap

1 and 4 are independent, 2 and 3 need 1, 5 needs all.

State: 1 to 4 are on `master` (last `7497975`), built and tested together: 652 tests in Debug, 650 in Release, `-level -check` passed.
4 is committed on `master`. A world is a `.data` definition with regions, whose scenes hold world positions. `Release` gives an entity of a region to the game. Textures, constant buffers of materials and textures of decals now give their GPU space back when a region goes.
Measured in 4 (Release, regions of about 985 entities with 317 bodies): creating one takes 9 to 16 ms in a single frame and its new meshes up to 9 ms, unloading 0.3 ms plus 2.4 ms. Counts and memory stay the same over 19 loads and unloads. Twice a frame took about 30 ms to release GPU resources, cause unknown.

4b. [x] Creating a region spread over frames with a budget of time, since the goal is a steady frame rate.

Decided in 4b: groups of entities which belong together are created as a whole, with 1.5 ms of each frame for it. New meshes wait for a budget of their own, unless they have to show at once.
Measured in 4b (Release): a region takes 10 to 18 frames, the work of streaming 2 to 4 ms in a frame instead of up to 18, new meshes about 2.5 ms instead of 12. The picture is the same. Tested with everything on `master`: 670 tests in Debug, 668 in Release.
Open from 4b: one huge hierarchy is still one long frame. Two measured runs had spikes everywhere while other builds ran, so the longest whole frame is not proven.

4c. [ ] Releasing GPU resources without waiting on the main thread. A single buffer took 6, 22 and 30 ms.

Next: 4c, and 5 measured again with 4b and 4c, then 6.

On 2027-01-01 at 9:30 the user asked for more agents at once. Streams, each in `C:\Projects\worktrees`:

| Worktree | Branch | Part |
| --- | --- | --- |
| `Teleios-textures` | `stream/terrain` | 5: sample `-world` |
| `Teleios-models` | `stream/world` | 4b |
| `Teleios-ui` | `stream/ui` | milestone 5: open renderer (the game UI is on `master`) |
| `Teleios-navigation` | `stream/navigation` | milestone 6: navigation mesh, paths, crowds (Recast/Detour) |
| `Teleios-animation` | `stream/animation` | milestone 6: poses from code, events of clips, ragdolls |

The main tree is for bringing them together. Milestone 7 stays out: nothing related to networking.

Decided in 2: normals come from the height textures for each pixel, also across tile borders. Sun cascades draw one level everywhere. Settings of the levels are those of the scene, not of a tile. Left out: triplanar mapping, something against visible repetition, terrain in render textures.
Measured in 2 (Release, 1280x720, 4x4 tiles of 128 m): `TerrainPass` 0.7 ms GPU, terrain in the shadow maps 1.4 to 1.8 ms while the camera moves, which is the largest cost. A coarser level for the far cascades would lower it.
Not checked in 2: upscaling with terrain, more than four layers, shimmer in motion, neighbours with different height ranges in a picture.

Decided in 3: where a tile came from is kept in `TerrainAssets`. The first change copies the tile, a changed one is saved with its content. Brushes keep shared edges equal, the plain functions don't. Colliders follow before each physics step, only the body of the same entity.
Measured in 3 (Release): a stroke of 10 m radius 0.04 ms, textures of a new tile 1.3 ms, of a reused one 0.7 ms.
Open from 3: brush keys never used by hand, ground raised in one jump buries what rests on it, each upload of changes makes a staging buffer of its own, `TerrainSettings` are not saved with scenes.

Milestone 4 has its own file: [2027-01-01-milestone4-game-ui.md](2027-01-01-milestone4-game-ui.md).
