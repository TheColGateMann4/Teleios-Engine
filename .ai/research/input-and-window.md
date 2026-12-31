# Input, window and present, and gamepad libraries

Checked at: dac56d1 (2026-12-31), before the work of milestone 1
Covers: Src/System/Input.cpp Src/System/Window.cpp Src/System/Time.cpp Src/Application.cpp Src/Scene/Systems/CameraSystem.cpp Src/Graphics/Core/Graphics.cpp Src/Graphics/Core/DeviceResources.cpp Src/Graphics/Imgui/ImguiManager.cpp
Uncommitted at the time: Teleios Engine.sln

Shortened by the main agent.

## Input before the change

- `Input::Update` runs at the start of a frame, then the messages. A key is `Pressed` for one frame, then `Held`, and `Released` for one frame.
- A key which is pressed and released within one frame only reported `Released` (`Input.cpp:109`).
- The mouse movement was overwritten by each report, not added up (`Input.cpp:146`).
- ImGui gets every message first, but never keeps one from the engine. Nothing in `Src/` reads `WantTextInput` or `WantCaptureMouse`.
- Raw input is only registered for the mouse. The window was an ANSI window, so `WM_CHAR` could not carry Japanese or Korean.
- The free camera moved by a fixed distance for each frame, so its speed followed the frame rate (`CameraSystem.cpp:55`).

## Present and window

- `FLIP_DISCARD`, 2 buffers, no flags, `Present(1, 0)`. Without VSync, tearing needs `DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING` at creation and in `ResizeBuffers`, and `DXGI_PRESENT_ALLOW_TEARING`: [variable refresh rate displays](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/variable-refresh-rate-displays).
- Alt+Enter belonged to DXGI, since `MakeWindowAssociation` was never called (inferred).
- The process wasn't aware of the DPI. Only the launcher window was.
- Resize: `Window::ConsumeResize`, `UpscalingSystem::Resize`, `Graphics::Resize`, `Scene::OnResize`.
- `deltaTime` has no lower limit, and divisions by it are guarded.

## Gamepad libraries

| Library | State |
| --- | --- |
| XInput | in the Windows SDK, 4 pads, Xbox compatible ones only. **Chosen by the user** |
| GameInput | NuGet package with a part to install on older systems, Windows 10 19H1 or newer. Support of PlayStation and Switch not confirmed |
| Windows.Gaming.Input | in the Windows SDK, Xbox compatible ones only |
| SDL3 | vcpkg port. Not confirmed whether pads work without a window of SDL |
