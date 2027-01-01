# Milestone 6: animation and navigation

Started 2027-01-01 from `ROADMAP.md`, in two streams. Rules of the night are in [2026-12-31-milestone2-scenes-and-assets.md](2026-12-31-milestone2-scenes-and-assets.md), "Overnight session".

**Done when:** a crowd finds its way around an obstacle which appears at runtime, and an animated character falls as a ragdoll.

## Parts

1. [x] Poses from code, events of clips, ragdolls (`stream/animation`)
2. [ ] Navigation mesh from colliders and terrain, paths, crowds, with Recast/Detour (`stream/navigation`)
3. [ ] Docs, roadmap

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
