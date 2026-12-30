# Sound through doorways and around corners

Status: in progress

## Goal
When a wall blocks the straight line, a sound comes from the direction of the opening, quieter and duller with a longer and more bent way. Reflections stay as audible as the sound, now counting this way too. Asked for by the user on 2026-12-30: "I want very good 3d audio feeling".

## Decision: our own search, not Steam Audio pathing
A prototype compared both. Direction errors at ordinary spots: ours 2 to 8 degrees, Steam Audio 3 to 30. Steam Audio jumps by up to 48 degrees when the direct line appears, repeats old results, does not count bends next to source and listener, and needs a bake whose size grows with the square of the probes, so 1024 m maps are out of reach. Ours needs no bake and movable doors work at once. Figures and bugs: `.ai/research/steam-audio-pathing.md`.

## Design
- New module in `Src/Audio/`, without Steam Audio types: triangles with bounds and a tree for each mesh, ray test, grid of points around the listener snapped to the world, one Dijkstra from the listener for all sources, then tightening of the way around corners.
- The two best clearly different ways of a source are blended, so ties do not make the direction jump.
- Heard = direct * occlusion + way * (1 - occlusion), smoothed over about 0.15 s. The loss depends on the bend, so it is zero where the direct line appears.
- The voice renders the way with a second binaural or panning effect and a 3-band filter.
- The audibility of reflections is the best of direct and way.

## Also in this task
The default HRTF is lopsided: straight ahead is 2.1 dB louder on the right, 2.6 dB above 6 kHz. A patch in the port makes the right ear the mirror image of the left.
