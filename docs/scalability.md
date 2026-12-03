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

Reference scene `tests/assets/f05/reference_scene.gltf` (Sponza + 10 skinned Fox playing Survey + 64 point lights + a sun), glTF camera 0, 2560x1440, Release headless `--bench 300 --sg <n>`, medians of 5 runs interleaved over every configuration (bench_t5.py, build/f5_fix2/bench_levels.{log,json}), NVIDIA GeForce RTX 3070 Ti, 2026-12-03: one pass of all 24 configurations on the binary with the D3D11 ID3D11Fence GPU wait. The earlier D3D11 numbers were measured with a GetData poll whose one blocking call per frame ended on the 15.6 ms system timer tick (F5 Task 6 review, build/f5_fix2/diag_wait.log); this pass passes the 15.6 ms step check (scripts/bench_compare.py timer_floor_suspects). Validation off = headless `--no-validation` (the K-E absolute check; gate numbers keep validation on). frame = record + submit + GPU wait; cpu / gpu = FrameStats cpuRecordMs / gpuWaitMs; tiles = shadow tiles re-rendered / planned per frame. frame ms is the median of the 5 runs' averages; p95 is the frame_ms_p95 of the median run (not a median of p95 values), so a p95 can be below the frame ms of its row.

| Backend | Validation | Level | frame ms (median) | p95 ms (median run) | cpu record ms | gpu wait ms | draws | tiles drawn / planned | K-E |
|---|---|---|---|---|---|---|---|---|---|
| vulkan | on | 0 | 9.146 | 8.925 | 6.523 | 2.622 | 114 | 0 / 0 |  |
| vulkan | on | 1 | 12.573 | 14.263 | 9.138 | 3.434 | 227 | 1 / 1 |  |
| vulkan | on | 2 | 18.896 | 20.928 | 12.523 | 6.372 | 491 | 6 / 26 |  |
| vulkan | on | 3 | 54.565 | 58.705 | 35.223 | 19.341 | 2110 | 63 / 63 |  |
| vulkan | on | 4 | 32.637 | 33.278 | 18.132 | 14.504 | 909 | 13 / 64 |  |
| vulkan | off | 0 | 3.175 | 2.951 | 1.119 | 2.055 | 114 | 0 / 0 |  |
| vulkan | off | 1 | 3.725 | 3.991 | 1.315 | 2.410 | 227 | 1 / 1 |  |
| vulkan | off | 2 | 5.936 | 6.259 | 1.645 | 4.291 | 491 | 6 / 26 | High >= 120 fps (<= 8.33 ms): met |
| vulkan | off | 3 | 18.593 | 19.834 | 2.610 | 15.982 | 2110 | 63 / 63 |  |
| vulkan | off | 4 | 15.677 | 16.319 | 2.032 | 13.644 | 909 | 13 / 64 |  |
| d3d11 | on | 0 | 4.803 | 4.965 | 2.675 | 2.127 | 114 | 0 / 0 |  |
| d3d11 | on | 1 | 5.820 | 5.813 | 3.235 | 2.585 | 227 | 1 / 1 |  |
| d3d11 | on | 2 | 8.938 | 9.298 | 4.796 | 4.141 | 491 | 6 / 26 |  |
| d3d11 | on | 3 | 31.178 | 31.885 | 13.713 | 17.464 | 2110 | 63 / 63 |  |
| d3d11 | on | 4 | 23.981 | 24.559 | 7.245 | 16.735 | 909 | 13 / 64 |  |
| d3d11 | off | 0 | 3.359 | 3.415 | 1.015 | 2.344 | 114 | 0 / 0 |  |
| d3d11 | off | 1 | 3.517 | 3.432 | 1.110 | 2.407 | 227 | 1 / 1 |  |
| d3d11 | off | 2 | 5.552 | 5.931 | 1.399 | 4.153 | 491 | 6 / 26 | High >= 120 fps (<= 8.33 ms): met |
| d3d11 | off | 3 | 19.600 | 20.292 | 2.159 | 17.441 | 2110 | 63 / 63 |  |
| d3d11 | off | 4 | 19.286 | 19.840 | 1.736 | 17.549 | 909 | 13 / 64 |  |
| d3d11 FL10_0 | on | 0 | 5.375 | 5.032 | 2.670 | 2.705 | 114 | 0 / 0 | T0 (recorded; the device is the same RTX 3070 Ti) |
| d3d11 FL10_0 | on | 1 | 6.299 | 5.861 | 3.244 | 3.055 | 227 | 1 / 1 | T0 (recorded; the device is the same RTX 3070 Ti) |
| d3d11 FL10_0 | off | 0 | 3.548 | 3.240 | 0.986 | 2.561 | 114 | 0 / 0 | T0 (recorded; the device is the same RTX 3070 Ti) |
| d3d11 FL10_0 | off | 1 | 4.159 | 3.774 | 1.205 | 2.954 | 227 | 1 / 1 | T0 (recorded; the device is the same RTX 3070 Ti) |

K-E targets (spec 14): `High` (2) >= 120 fps at 1440p on this RTX 3070 Ti, validation off (the row marked above); `Low` (0) is the integrated-GPU target (1080p >= 60 fps), not measurable on this machine (no integrated GPU); the mobile / web targets need their backends (later phases). Level 4 may be slower than level 3.

## Auto-detect (Renderer::autoDetectScalability)

builtin:pbr-spheres at 1920 x 1080 in the renderer's own target, 10 warm-up + 30 timed frames, the median submit -> fence time of the timed frames (settings::benchmarkMs; the earlier mean moved a level with one hiccup). Performance index PI = 0.1897 ms / measured x 100 (0.1897 ms = this machine, Release, validation on, the median of 20 runs, 10 per backend, on the binary with the D3D11 fence wait: engine/settings/AutoDetect.cpp). Repeat check (build/f5_fix2/autodetect_repeat{,2}.log), 2 passes of 20 Release runs per backend: pass 1 39 of 40 at level 3 (one D3D11 run 0.2408 ms, PI 78.8 -> 2), pass 2 40 of 40 (PI 91.0 .. 125.1). At about 0.2 ms the benchmark measures submit / fence latency more than shading, so the margin to the level-2 threshold is small (a larger benchmark load is a plan-owner decision). PI >= 80 -> 3, >= 50 -> 2, >= 25 -> 1, else 0; an invalid timing (0, negative, NaN, Inf) -> 1; then tier 0 -> at most 1, a software device (WARP) -> 0. 4 is never suggested. A Debug build measures about 1.1 ms here (level 0): the constant is for Release hosts.
