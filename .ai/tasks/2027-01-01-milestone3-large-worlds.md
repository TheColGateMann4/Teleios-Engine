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
3. [ ] `TerrainComponent` in scene files, changing heights, weights and holes while running, foliage and decals on terrain
4. [x] World file and `WorldStreaming`
5. [ ] Sample which crosses several tiles, measured
6. [ ] Docs, roadmap

1 and 4 are independent, 2 and 3 need 1, 5 needs all.

State: 1 and 2 are committed on `stream/terrain` (`825351c`, `7452fa7`, on top of `87f443a`), built and tested there, worktree `Teleios-textures`. 3 is being written in the same worktree.
4 is committed on `master`. A world is a `.data` definition with regions, whose scenes hold world positions. `Release` gives an entity of a region to the game. Textures, constant buffers of materials and textures of decals now give their GPU space back when a region goes.
Measured in 4 (Release, regions of about 985 entities with 317 bodies): creating one takes 9 to 16 ms in a single frame and its new meshes up to 9 ms, unloading 0.3 ms plus 2.4 ms. Counts and memory stay the same over 19 loads and unloads. Twice a frame took about 30 ms to release GPU resources, cause unknown.

4b. [ ] Creating a region spread over frames with a budget of time, since the goal is a steady frame rate.

Next: 4b in the main tree, 3 on `stream/terrain`, then 5 with both.

Decided in 2: normals come from the height textures for each pixel, also across tile borders. Sun cascades draw one level everywhere. Settings of the levels are those of the scene, not of a tile. Left out: triplanar mapping, something against visible repetition, terrain in render textures.
Measured in 2 (Release, 1280x720, 4x4 tiles of 128 m): `TerrainPass` 0.7 ms GPU, terrain in the shadow maps 1.4 to 1.8 ms while the camera moves, which is the largest cost. A coarser level for the far cascades would lower it.
Not checked in 2: upscaling with terrain, more than four layers, shimmer in motion, neighbours with different height ranges in a picture.

Notes for 3, from the agent which wrote 1: change the height field of the collider with `PxHeightField::modifySamples` (0.05 ms for 257 samples with new bounds) and `PxShape::setGeometry`, and wake the bodies which rest on it. A new shape costs 0.4 to 7 ms. Shapes are immutable and shared now, so a changed tile needs one of its own. Preparing in the background (`PreparationNeeds`) has to learn about tiles and their colliders.

## For milestone 4 (game UI), decided on 2027-01-01

RmlUi behind an engine interface, with a `RenderInterface` of our own. Its D3D12 backend owns device, queue, swap chain and heaps, so it is only a reference. Gamepad navigation, drag events, scaling (`dp`), fonts from memory and a handler for IME are there.
To write: the render interface, input and IME messages of the window, lists with many rows, tooltips, and line breaks for Japanese and Chinese, which break only at spaces: an overlay port with a patch of `BuildToken` in `ElementText.cpp`, or break points put in by us.
Our vcpkg baseline has 6.2, 6.3 needs an overlay port in `VcpkgPorts/`, which the patch needs anyway. The own way (FreeType, HarfBuzz, own layout) was not taken: text editing, IME and layout would all be ours.
