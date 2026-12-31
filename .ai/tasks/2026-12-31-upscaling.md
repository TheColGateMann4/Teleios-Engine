# Upscaling, first DLSS

Status: in progress

**Goal.** The scene can be drawn at a lower render resolution and upscaled to the window by an exchangeable upscaler. DLSS Super Resolution and DLAA are the first and only one for now. All its settings can be changed at runtime. Without an upscaler nothing changes, in picture or cost. Test card: RTX 2070 Super.

Facts: [dlss-sdk.md](../research/dlss-sdk.md), [upscaling-render-path.md](../research/upscaling-render-path.md), [motion-and-camera-data.md](../research/motion-and-camera-data.md).

## Decisions

- **Two sizes.** `Graphics::GetWidth/GetHeight` stay the window (output). `GetRenderWidth/GetRenderHeight` are what the scene is drawn at. Back buffer, main depth, G-buffer, ambient occlusion, water copy and view model depth have the render size. Bloom, debug lines, post-processing and GUI work at the output size.
- **`GetOutputBuffer()`** is the scene colour after upscaling: a texture of its own (UAV) while an upscaler is active, otherwise the back buffer itself. Same for `GetOutputDepthStencil()`, which debug lines test against: the main depth, or a copy at output size made with nearest sampling.
- **Order:** ... ViewModelPass, OutputDepthPass, CameraVelocityPass, VelocityPass, ViewModelVelocityPass, UpscalePass, BloomPass, debug passes, PostProcessPass, GuiPass. New passes do nothing without an upscaler.
- **Velocity is drawn in passes of its own**, not as a fourth G-buffer target: pipeline states of jobs are never rebuilt, so a target could not be switched off, and only objects which moved have to be drawn. Camera motion of all other pixels comes from the depth. Format R16G16_FLOAT, in UV, from the current to the previous position, without jitter.
- **Jitter** only goes into the matrices for drawing (`CameraComponent::jitteredProjection`, equal to `projection` without an upscaler) and the view model. `projection`, frustum, culling, levels of detail and shadows stay without it, or visibility would be tested again every frame. Debug lines use a camera slot without jitter.
- **Interface:** `Src/Graphics/Upscaling/`: abstract `Upscaler`, `UpscalerSettings` (common part and one struct for each upscaler), `UpscalingSystem` (applies settings between frames, jitter, history reset, fallback). `Src/Graphics/Upscaling/DLSS/` is the only folder which may include NGX headers, only the factory includes it.
- Changes of settings are applied between frames, like a resize.
- Not included: dynamic resolution (every fullscreen shader would have to handle a part of its input), Ray Reconstruction (no ray tracing), Frame Generation (not on this card), sharpening (removed from DLSS).

## Parts, one commit each

- [ ] 1. DLSS port for vcpkg
- [ ] 2. Render resolution apart from the window
- [ ] 3. Motion vectors and jitter
- [ ] 4. Upscaler interface and settings, with tests
- [ ] 5. DLSS
- [ ] 6. Inspector
- [ ] 7. Sandbox arguments and self test of all modes and presets
- [ ] 8. Documentation
