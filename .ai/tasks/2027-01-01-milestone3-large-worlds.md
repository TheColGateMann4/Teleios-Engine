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

1. [ ] Terrain data, asset, importer, heightfield collider, height and normal at a point. No GPU
2. [ ] Drawing terrain: levels of detail, layers, holes, depth, shadows, velocity
3. [ ] `TerrainComponent` in scene files, changing heights, weights and holes while running, foliage and decals on terrain
4. [ ] World file and `WorldStreaming`
5. [ ] Sample which crosses several tiles, measured
6. [ ] Docs, roadmap

1 and 4 are independent, 2 and 3 need 1, 5 needs all.

State: 1 is being written in the worktree `Teleios-textures`, branch `stream/terrain`.
