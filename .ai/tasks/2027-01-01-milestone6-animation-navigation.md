# Milestone 6: animation and navigation

Started 2027-01-01 from `ROADMAP.md`, in two streams. Rules of the night are in [2026-12-31-milestone2-scenes-and-assets.md](2026-12-31-milestone2-scenes-and-assets.md), "Overnight session".

**Done when:** a crowd finds its way around an obstacle which appears at runtime, and an animated character falls as a ragdoll.

## Parts

1. [x] Poses from code, events of clips, ragdolls (`stream/animation`)
2. [x] Navigation mesh from colliders and terrain, paths, crowds, with Recast/Detour (`stream/navigation`)
3. [x] Docs, roadmap

## Part 1

Decided:
- A pose from code comes last, over clips, layers and joint overrides. It is not part of the saved state, whoever gives it owns it.
- Events belong to the clip. They come from `<model file>.events` beside the model or from `AnimationSets::AddEvent`. A clip fires with a weight of at least 0.5, so one of two cross-faded clips does.
- A ragdoll is a component and functions, not a system of the game. Its description is made from the skin and can be changed by hand or saved as a definition.
- Only rotations come from the bodies, except for the root, so the mesh is never stretched.
- Getting up is a blend into a clip. There is no get-up animation in the assets.

Measured (Release, by the implementer): starting one 0.16 to 0.20 ms, 50 falling at once 2.0 to 2.6 ms of physics, the sample 1.5 ms CPU and 1.75 ms GPU.

Not checked: the keys of the sample by hand, its panel, ragdolls on terrain.

Open:
- 1000 foxes took 2.0 ms while other builds ran, the documented value is 1.4 ms. Measure again on a quiet machine.
- Ragdoll bodies are not swept. Scene files don't save `sleepThreshold` and `maxDepenetrationVelocity` of bodies.

## Part 2

Decided:
- Jobs never read a height field. The main thread copies the cells of a tile, since `TerrainEditing` changes the samples in place.
- The first edit gives a body a new shape. The old and the new samples are compared, so that one edit still builds one tile and not the whole terrain.
- An outdated tile is taken on the fourth in a row, so that a brush which is held down shows its work.
- A goal in a region which is not loaded is unreachable. The game gives goals within what is loaded.

Measured (Release, quiet machine, `-navigation -demo`, 300 agents, ground edited for 2 x 3 s, VSync at 143 Hz): frame 6.95 ms on average, longest 10.22 ms. Navigation 0.99 ms on average, longest 3.73 ms, of which looking for changes 0.003 ms. A tile of 48 m takes up to 25 ms in a job. The single updates of 48 and 59 ms seen earlier under load did not come back.

Not checked: the keys of the sample by hand, edited height fields which are rotated or inside of a compound, ground which rises right under an agent.

Limits: no jumps or ladders, agents are entities without a parent, `maxTiles` 4096 is about 9.4 km² loaded at once.
