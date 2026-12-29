# Engine as a library, with PhysX

Status: done

## Goal

Make Teleios Engine a static library that an application links, so that Unturned (`C:\Projects\U3-SDK`, Unity C#) can be rewritten in C++ on top of it. Requested by the user on 2026-12-29, together with a build guide and a roadmap.

## Decisions

- `Teleios Engine.vcxproj` builds `TeleiosEngine.lib`. `Sandbox` is the application that links it and owns the demo scene.
- `Application` stays in the engine as a base class with hooks for the scene and per-frame logic.
- Physics is NVIDIA PhysX (the user's choice), from vcpkg at the existing baseline (5.5.0). Public engine headers do not expose PhysX types.
- Fixed physics step is 0.02 s.
- The engine is fully independent of Unity, in code, tools and assets (user, 2026-12-29). Wrap good libraries behind Teleios headers.
- Audio is a priority: strong environment effects (tunnels) and precise 3D positioning. Libraries: Steam Audio with miniaudio (confirmed by the user).
- Networking is postponed; notes only for now, and Velox itself is not to be changed. It will start from the Velox files in `C:\Projects\Velox\src\lib`. Known problems are listed in `ROADMAP.md`, milestone 9.
- No game code goes into this repository.

## Status

- [x] Library and Sandbox split
- [x] First `PhysicsWorld`: basic shapes, forces, queries, layers
- [x] `BUILDING.md`
- [x] `ROADMAP.md`
- [x] `ARCHITECTURE.md`, `AGENTS.md`, `CLAUDE.md` and `README.md` updated

## Left for later

See `ROADMAP.md`.
