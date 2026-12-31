# DLSS Super Resolution SDK (NGX) on D3D12

Checked at: NVIDIA/DLSS tag `v310.9.16`, programming guide of 31 March 2026 (`doc/DLSS_Programming_Guide_Release.pdf`), headers in `include/`.
No engine files covered.

## Getting it

- vcpkg has no DLSS, NGX or Streamline port (checked 2026-12-31 on `master`). We need an overlay port. The repository archive is 718 MB (all platforms), so download single files from `raw.githubusercontent.com` at a fixed tag.
- Windows x64: `lib/Windows_x86_64/x64/nvsdk_ngx_d.lib` (/MD), `nvsdk_ngx_d_dbg.lib` (/MDd). DLL: `lib/Windows_x86_64/rel/nvngx_dlss.dll` (59 MB). `dev/nvngx_dlss.dll` has a watermark and a debug overlay and **must not be shipped**.
- The DLL is signed: never modify it. It has to be beside the executable, or in a folder given in `NVSDK_NGX_FeatureCommonInfo::PathListInfo`.
- The licence (LICENSE.txt, NVIDIA RTX SDKs) and section 9.5 of the guide ask shipped products to include the third-party notices.

## API order

1. `NVSDK_NGX_D3D12_Init_with_ProjectID(guid-like project id, NVSDK_NGX_ENGINE_TYPE_CUSTOM, engine version, writable path, device, &featureInfo)`
2. `NVSDK_NGX_D3D12_GetCapabilityParameters`, then read `SuperSampling_Available`, `SuperSampling_NeedsUpdatedDriver`, `SuperSampling_FeatureInitResult`. The optimal settings callback only exists in capability parameters, not in those of `AllocateParameters`.
3. `NGX_DLSS_GET_OPTIMAL_SETTINGS(params, output size, quality, ...)` gives optimal, minimum and maximum render size. Optimal width 0 = this mode is not available.
4. `NGX_D3D12_CREATE_DLSS_EXT(command list, 1, 1, &handle, params, &create)` records work on the command list. Create with exactly the optimal size. Recreate when output size, quality, flags or preset change.
5. `NGX_D3D12_EVALUATE_DLSS_EXT` every frame. It changes the command list state (heaps, root signatures, PSO): restore ours.
6. `ReleaseFeature` only when no submitted command list uses it. Then `DestroyParameters` and `Shutdown1(device)`.

Not thread safe. Minimum output is 64 x 32: don't call it for smaller windows.

## Inputs

| Input | Rule |
| --- | --- |
| Colour | before tonemapping, linear HDR with flag `IsHDR`; `NON_PIXEL_SHADER_RESOURCE` |
| Depth | any depth format, D24S8 is allowed; 0 near and 1 far unless `DepthInverted`; `NON_PIXEL_SHADER_RESOURCE` |
| Motion vectors | RG16F, current pixel + vector = previous position, render resolution with flag `MVLowRes`, multiplied by `InMVScaleX/Y` to become pixels (0,0 = top left). Without jitter, or flag `MVJittered` |
| Output | `ALLOW_UNORDERED_ACCESS`, in `UNORDERED_ACCESS` |
| Jitter | -0.5..0.5 render pixels, same axes as motion vectors, Halton. Phases = 8 * (output / render)^2 |
| Exposure | 1x1 texture (R16F or R32F) or flag `AutoExposure`. Presets L and M always use auto exposure. Factor on the CPU: `InExposureScale`, `InPreExposure` |
| Reset | `InReset = 1` for the first frame after a cut |
| Mip bias | log2(render width / output width) - 1 |

States are the same after evaluation as before. `InSharpness` is not supported any more. The bias mask (`pInBiasCurrentColorMask`) only works with preset F and should not be used.

## Modes and presets

| Mode | Scale | Default preset |
| --- | --- | --- |
| DLAA | 1.0 | K |
| Quality | 1.5 | K |
| Balanced | 1.724 | K |
| Performance | 2.0 | M |
| Ultra Performance | 3.0 | L |

`UltraQuality` exists in the enum but returns no size. Presets are set per mode with `DLSS.Hint.Render.Preset.<Mode>` before creation. A to D are removed, E and F are deprecated, G, H, I, N and O fall back to the default. J, K are the first transformer; L and M are newer and slower on cards before RTX 40.

Dynamic resolution: `InRenderSubrectDimensions` may be anything from the minimum to the maximum of the optimal settings call. The aspect ratio must stay that of the output.

## What a RTX 2070 Super supports

Super Resolution and DLAA with all presets. Ray Reconstruction (`nvngx_dlssd.dll`) runs on it too, but needs noisy ray traced lighting, which the engine doesn't have. Frame Generation needs RTX 40 or newer.

### Measured on it

Standalone test on 2026-12-31, driver 595.97, output 2560x1440, HDR, auto exposure, empty textures, best of 12 evaluations. Each of the 5 modes worked with each of the presets, D24S8 depth is accepted as it is, and the debug layer reported nothing.

| Mode | Optimal | Range | K (and J) | M | L | E, F |
| --- | --- | --- | --- | --- | --- | --- |
| DLAA | 2560x1440 | 2534x1426 to 2560x1440 | 2.5 ms | 14.1 ms | 19.2 ms | 1.0 ms |
| Quality | 1707x960 | 1280x720 to 2560x1440 | 2.5 ms | 7.1 ms | 9.5 ms | 0.9 ms |
| Balanced | 1485x835 | 1280x720 to 2560x1440 | 2.5 ms | 5.8 ms | 7.6 ms | 0.9 ms |
| Performance | 1280x720 | 1280x720 to 2560x1440 | 2.5 ms | 4.4 ms | 6.3 ms | 0.9 ms |
| Ultra Performance | 853x480 | fixed | 2.4 ms | 2.7 ms | 3.3 ms | 1.0 ms |

- The default preset of Performance is M, so on this card Performance with K is about 2 ms faster than with the default.
- `UltraQuality` gives 0x0.
- Memory stays allocated after `ReleaseFeature` unless `FreeMemOnReleaseFeature` is set: it grew from 207 to 875 MB over all combinations.
