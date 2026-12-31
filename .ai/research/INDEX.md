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

General engine knowledge is in `ARCHITECTURE.md`.
