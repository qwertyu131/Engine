# Scalability: the Low..Cinematic table (spec 14 K-F, plan F5 Task 6)

Every `sg.<Group>` cvar (0 Low, 1 Medium, 2 High, 3 Epic, 4 Cinematic) sets the cvars of its row of `Config/DefaultScalability.ini` at `CVarSource::Scalability`; an ini / command-line / code / console value of one cvar still wins (spec 8). Level 3 equals every cvar's registered default (byte identity at default settings). `tests/unit/scripts/test_scalability_doc.py` checks that the table below equals the ini. Cvars marked "effect from F<n>" are registered with their final names and change no image yet.

## Table

| Group | Cvar | 0 Low | 1 Medium | 2 High | 3 Epic | 4 Cinematic |
|---|---|---|---|---|---|---|
| ShadowQuality | `r.Shadow.Enable` | `0` | `1` | `1` | `1` | `1` |
| ShadowQuality | `r.Shadow.CascadeCount` | `1` | `1` | `2` | `3` | `4` |
| ShadowQuality | `r.Shadow.MapResolution` | `512` | `1024` | `1024` | `2048` | `4096` |
| ShadowQuality | `r.Shadow.Filter` | `Hard` | `PCF` | `PCF` | `PCF` | `PCF` |
| ShadowQuality | `r.Shadow.PointLights` | `0` | `0` | `1` | `1` | `1` |
| ShadowQuality | `r.Shadow.Distance` | `20` | `30` | `50` | `100` | `200` |
| ShadowQuality | `r.Shadow.MaxPointLights` | `0` | `0` | `4` | `10` | `10` |
| ShadowQuality | `r.Shadow.Cache` | `0` | `1` | `1` | `0` | `1` |
| LightingQuality | `r.Lighting.MaxLights` | `8` | `8` | `16` | `64` | `64` |
| LightingQuality | `r.Lighting.Specular` | `0` | `1` | `1` | `1` | `1` |
| LightingQuality | `r.Lighting.Clustered` | `0` | `0` | `0` | `0` | `0` |
| LightingQuality | `r.IBL.Resolution` | `64` | `128` | `256` | `256` | `512` |
| LightingQuality | `r.IBL.SpecularSamples` | `128` | `256` | `512` | `1024` | `2048` |
| LightingQuality | `r.IBL.DiffuseMode` | `IrradianceMap` | `IrradianceMap` | `IrradianceMap` | `IrradianceMap` | `IrradianceMap` |
| LightingQuality | `r.AO.Mode` | `Material` | `Material` | `Material` | `Material` | `Material` |
| PostProcessQuality | `r.Bloom.Quality` | `0` | `1` | `2` | `3` | `3` |
| TextureQuality | `r.Texture.MaxAnisotropy` | `2` | `4` | `8` | `8` | `16` |
| EffectsQuality | `r.Transmission.Quality` | `0` | `1` | `2` | `3` | `3` |
| AntiAliasingQuality | `r.TAA.Enable` | `0` | `1` | `1` | `1` | `1` |
| ResolutionQuality | `r.ScreenPercentage` | `50` | `71` | `87` | `100` | `100` |

Notes: `r.Lighting.Clustered` effect from F8; `r.IBL.DiffuseMode` SH from F8; `r.AO.Mode` SSAO from F8; `r.Bloom.Quality` effect from F8; `r.Texture.MaxAnisotropy` effect from F6; `r.Transmission.Quality` effect from F6; `r.TAA.Enable` effect from F8; `r.ScreenPercentage` effect from F8. `r.Shadow.MaxPointLights` stays <= 10 (10 x 6 point tiles + 4 cascades = the 64-tile atlas); `r.Shadow.Cache` is pixel-neutral (a cached frame is byte-identical), so rows 1, 2 and 4 use it and row 3 keeps the default 0. T0 devices cap `r.Lighting.MaxLights` at 8 (Renderer::create, PlatformIni).

## Measured frame times (all groups at one level)

Reference scene `tests/assets/f05/reference_scene.gltf` (Sponza + 10 skinned Fox playing Survey + 64 point lights + a sun), glTF camera 0, 2560x1440, Release headless `--bench 300 --sg <n>`, medians of 5 runs interleaved over every configuration (bench_t5.py, build/f5_t6/bench_levels.{log,json}), NVIDIA GeForce RTX 3070 Ti, 2026-12-03. Validation off = headless `--no-validation` (the K-E absolute check; gate numbers keep validation on). frame = record + submit + GPU wait; cpu / gpu = FrameStats cpuRecordMs / gpuWaitMs; tiles = shadow tiles re-rendered / planned per frame.

| Backend | Validation | Level | frame ms (median) | p95 ms | cpu record ms | gpu wait ms | draws | tiles drawn / planned | K-E |
|---|---|---|---|---|---|---|---|---|---|
| vulkan | on | 0 | 9.759 | 17.186 | 5.827 | 3.931 | 114 | 0 / 0 |  |
| vulkan | on | 1 | 11.997 | 13.995 | 8.699 | 3.297 | 227 | 1 / 1 |  |
| vulkan | on | 2 | 19.386 | 21.272 | 12.793 | 6.592 | 491 | 6 / 26 |  |
| vulkan | on | 3 | 55.294 | 59.348 | 36.039 | 19.254 | 2110 | 63 / 63 |  |
| vulkan | on | 4 | 33.122 | 33.575 | 18.711 | 14.410 | 909 | 13 / 64 |  |
| vulkan | off | 0 | 3.275 | 3.197 | 1.153 | 2.122 | 114 | 0 / 0 |  |
| vulkan | off | 1 | 3.845 | 3.900 | 1.262 | 2.583 | 227 | 1 / 1 |  |
| vulkan | off | 2 | 5.964 | 6.316 | 1.682 | 4.281 | 491 | 6 / 26 | High >= 120 fps (<= 8.33 ms): met |
| vulkan | off | 3 | 18.610 | 19.723 | 2.601 | 16.008 | 2110 | 63 / 63 |  |
| vulkan | off | 4 | 15.699 | 16.433 | 2.047 | 13.652 | 909 | 13 / 64 |  |
| d3d11 | on | 0 | 4.809 | 4.807 | 2.634 | 2.175 | 114 | 0 / 0 |  |
| d3d11 | on | 1 | 5.961 | 5.834 | 3.309 | 2.652 | 227 | 1 / 1 |  |
| d3d11 | on | 2 | 9.112 | 9.364 | 4.922 | 4.189 | 491 | 6 / 26 |  |
| d3d11 | on | 3 | 31.181 | 31.820 | 13.893 | 17.287 | 2110 | 63 / 63 |  |
| d3d11 | on | 4 | 24.089 | 24.797 | 7.391 | 16.696 | 909 | 13 / 64 |  |
| d3d11 | off | 0 | 3.252 | 3.231 | 0.950 | 2.302 | 114 | 0 / 0 |  |
| d3d11 | off | 1 | 3.456 | 3.544 | 1.060 | 2.396 | 227 | 1 / 1 |  |
| d3d11 | off | 2 | 5.570 | 5.853 | 1.407 | 4.163 | 491 | 6 / 26 | High >= 120 fps (<= 8.33 ms): met |
| d3d11 | off | 3 | 19.884 | 20.691 | 2.246 | 17.637 | 2110 | 63 / 63 |  |
| d3d11 | off | 4 | 19.441 | 20.271 | 1.800 | 17.641 | 909 | 13 / 64 |  |
| d3d11 FL10_0 | on | 0 | 5.254 | 4.862 | 2.512 | 2.742 | 114 | 0 / 0 | T0 (recorded; the device is the same RTX 3070 Ti) |
| d3d11 FL10_0 | on | 1 | 6.439 | 5.833 | 3.293 | 3.146 | 227 | 1 / 1 | T0 (recorded; the device is the same RTX 3070 Ti) |
| d3d11 FL10_0 | off | 0 | 3.730 | 3.254 | 1.020 | 2.709 | 114 | 0 / 0 | T0 (recorded; the device is the same RTX 3070 Ti) |
| d3d11 FL10_0 | off | 1 | 4.136 | 3.534 | 1.167 | 2.968 | 227 | 1 / 1 | T0 (recorded; the device is the same RTX 3070 Ti) |

K-E targets (spec 14): `High` (2) >= 120 fps at 1440p on this RTX 3070 Ti, validation off (the row marked above); `Low` (0) is the integrated-GPU target (1080p >= 60 fps), not measurable on this machine (no integrated GPU); the mobile / web targets need their backends (later phases). Level 4 may be slower than level 3.

## Auto-detect (Renderer::autoDetectScalability)

builtin:pbr-spheres at 1920 x 1080 in the renderer's own target, 10 warm-up + 30 timed frames, mean submit -> fence time. Performance index PI = 0.1547 ms / measured x 100 (0.1547 ms = this machine, Release, validation on, median of 10 runs over Vulkan and D3D11: engine/settings/AutoDetect.cpp). PI >= 80 -> 3, >= 50 -> 2, >= 25 -> 1, else 0; an invalid timing (0, negative, NaN, Inf) -> 1; then tier 0 -> at most 1, a software device (WARP) -> 0. 4 is never suggested. A Debug build measures about 1.1 ms here (level 0): the constant is for Release hosts.
