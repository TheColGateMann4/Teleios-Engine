# Milestone 4: game UI

Started 2027-01-01, in the worktree `Teleios-ui`. Research: [game-ui-options.md](../research/game-ui-options.md).

1. [x] RmlUi 6.3 behind `Src/Ui/`, own drawing, sample `-ui`
2. [ ] Tried by hand: mouse, drag and drop, a gamepad, an input method for Japanese or Korean. The user has to do this
3. [ ] Roadmap: milestone 4 removed once 2 is done

## Decided

- RmlUi instead of an own library: text editing, input methods and layout would all have been ours.
- Own `RenderInterface`, since the D3D12 backend of the library owns device and swap chain.
- Own port `VcpkgPorts/rmlui`, 6.3 with a patch: Japanese and Chinese lines broke only at spaces.
- The library starts with the first document, so applications without one pay nothing.
- Fonts come from Windows (Segoe UI, Yu Gothic UI, Malgun Gothic, YaHei), none is in the repo. A game adds its own with `LoadFont`.
- Scale is the output height / 1080 times the setting of the player, without the DPI of the monitor.
- Gamepads only navigate modal documents.

## Measured (Release, 1080p, VSync on, other builds may have run meanwhile)

| Screen | CPU | GPU | Draws |
| --- | --- | --- | --- |
| HUD which changes every frame | 0.45 ms | 0.22 ms | 21 |
| Inventory | 1.11 ms | 1.41 ms | 676 |

GPU times vary between runs more than the draws explain, cause unknown.

## Open

- No `box-shadow`, `filter`, `mask-image` and gradients: they need layers and shaders in the render interface.
- `UiImeWin32.cpp` never ran with an input method, 1440p was only tested without a window (the monitor is smaller).
- An image by path is looked up with the likely import settings, others are reported as not imported.
