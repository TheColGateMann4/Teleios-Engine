# Saved research

One line per report. Check here before starting new research, and use the freshness check in `.ai/README.md`.

| Report | Answers | Checked at |
| --- | --- | --- |
| [unturned-engine-requirements.md](unturned-engine-requirements.md) | What Unturned (U3-SDK) needs from an engine: assets, physics, terrain, rendering, animation, audio, UI, networking | U3-SDK `b54458b` |
| [steam-audio-pathing.md](steam-audio-pathing.md) | Steam Audio pathing: sound through doors and around corners, API sequence, baking, threading, bugs in 4.8.1 | `9a2960b`, with uncommitted audio files |
| [networking-api.md](networking-api.md) | Exact signatures, exceptions, limits and examples of networking and entity sync | `21defdb` |
| [skinning-render-path.md](skinning-render-path.md) | Vertex layouts, shader and PSO keys, buffers, instancing, culling and import, as needed for skinned meshes | `21defdb` |
| [animation-import-and-libraries.md](animation-import-and-libraries.md) | What assimp gives for skins and clips, skinning formula, ozz-animation, usable test models | `21defdb` |
| [dlss-sdk.md](dlss-sdk.md) | DLSS on D3D12: files, API order, inputs, modes, presets, measured times on a RTX 2070 Super | SDK `v310.9.16` |
| [upscaling-render-path.md](upscaling-render-path.md) | Passes, targets and everything that depends on the window size, resize chain, command list state, before upscaling | `29a687d` |
| [motion-and-camera-data.md](motion-and-camera-data.md) | Who may see jitter, missing data of the last frame, mip bias, camera cuts, before upscaling | `29a687d` |
| [physics-extension.md](physics-extension.md) | PhysX 5.5 rules for meshes, casts, events and joints, and physics before milestone 1 | `dac56d1` |
| [input-and-window.md](input-and-window.md) | Input, window, present and DPI before milestone 1, gamepad libraries compared | `dac56d1` |
| [model-geometry-and-import.md](model-geometry-and-import.md) | From a model file to GPU buffers, vertex layouts, animation types, `ResourceList` keys, before milestone 2 | `afacff3` |
| [material-texture-audio-sources.md](material-texture-audio-sources.md) | What materials, textures, clips, decals and particles are made from, what can't be read back, OGG | `afacff3` |
| [scene-state-for-saving.md](scene-state-for-saving.md) | What each component lacks for saving, ids, load order, state outside of components | `afacff3` |
| [threads-and-loading.md](threads-and-loading.md) | Threads, what blocks a frame while loading, what may run on a worker | `afacff3` |
| [importer-project-setup.md](importer-project-setup.md) | Project files and what a new library or tool has to repeat, where assimp is used, which assets the programs open, for the importer of milestone 2 | `856cba0` |
| [game-ui-options.md](game-ui-options.md) | Game UI for milestone 4: libraries and building blocks compared, licenses, what the engine already has, RmlUi 6.3 in detail from its source | `856cba0`, RmlUi part `87f443a` |
| [terrain-and-large-worlds.md](terrain-and-large-worlds.md) | Terrain for milestone 3: PhysX heightfields, how it fits the passes and shadows, float precision, ways of level of detail | `856cba0` |
| [scene-editor.md](scene-editor.md) | Before milestone 8, which is done: what a scene editor has, lacks and is blocked by: inspector, picking, undo, play and stop, game components, assets, large worlds, gizmos | `dd8a6ac` |
| [build-times.md](build-times.md) | Measured build times before and after the precompiled header, what made builds slow: project settings, which headers reach how many files and change how often, what a precompiled header has to watch out for | `cbb44bd` |
| [network-encryption.md](network-encryption.md) | For encryption (milestone 7): every packet of the handshakes, where to encrypt, what breaks, libsodium, proven protocols, hooks for admission | `19d1bc4` |
| [bodies-on-child-entities.md](bodies-on-child-entities.md) | Every place which relies on physics bodies being on entities without a parent, the order of world transforms in the frame, what allows only one root in a prefab | `3733cb88` |

General engine knowledge is in `ARCHITECTURE.md`.
