# Scalability: the Low..Cinematic table (spec 14 K-F, plan F5 Task 6)

Every `sg.<Group>` cvar (0 Low, 1 Medium, 2 High, 3 Epic, 4 Cinematic) sets the cvars of its row of `Config/DefaultScalability.ini` at `CVarSource::Scalability`; an ini / command-line / code / console value of one cvar still wins (spec 8). Level 3 equals every cvar's registered default (byte identity at default settings). `tests/unit/scripts/test_scalability_doc.py` checks that the table below equals the ini. No row names a cvar that rebuilds a scene, so a level can change between two frames.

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
| ShadowQuality | `r.Shadow.Cache` | `0` | `1` | `1` | `1` | `1` |
| LightingQuality | `r.Lighting.MaxLights` | `8` | `8` | `16` | `64` | `64` |
| LightingQuality | `r.Lighting.Specular` | `0` | `1` | `1` | `1` | `1` |
| LightingQuality | `r.Lighting.Clustered` | `0` | `0` | `1` | `1` | `1` |
| LightingQuality | `r.IBL.Resolution` | `64` | `128` | `256` | `256` | `512` |
| LightingQuality | `r.IBL.SpecularSamples` | `128` | `256` | `512` | `1024` | `2048` |
| LightingQuality | `r.IBL.DiffuseMode` | `SH` | `SH` | `IrradianceMap` | `IrradianceMap` | `IrradianceMap` |
| LightingQuality | `r.AO.Mode` | `Material` | `Material` | `Material` | `SSAO` | `SSAO` |
| PostProcessQuality | `r.Bloom.Quality` | `0` | `1` | `2` | `3` | `3` |
| TextureQuality | `r.Texture.MaxAnisotropy` | `2` | `4` | `8` | `8` | `16` |
| EffectsQuality | `r.Transmission.Quality` | `0` | `1` | `2` | `3` | `3` |
| EffectsQuality | `r.Splat.MaxSplats` | `262144` | `524288` | `1048576` | `4194304` | `4194304` |
| EffectsQuality | `r.Splat.SHDegree` | `1` | `2` | `3` | `3` | `3` |
| AntiAliasingQuality | `r.TAA.Enable` | `0` | `1` | `1` | `1` | `1` |
| ResolutionQuality | `r.ScreenPercentage` | `50` | `71` | `87` | `100` | `100` |

Notes: `r.Shadow.MaxPointLights` stays <= 10 (10 x 6 point tiles + 4 cascades = the 64-tile atlas). `r.Shadow.Cache` is pixel-neutral (a cached frame is byte-identical), so rows 1..4 use it; plan F6 Task 1 made 1 its registered default and the row 3 value (see "sg 3 vs sg 4" below). `r.Lighting.MaxLights` is per object, with `r.Lighting.Clustered` per cell of the view. `r.Texture.MaxAnisotropy` is read when a scene is instantiated (F6 Task 2; cost below), every other cvar of the table each frame. `r.Transmission.Quality`: F6 Task 7; `r.Splat.*`: F6b Task 4, `r.ReferenceMode` forces 4194304 and 3 (costs below).

The effects of F8 (plan F8, Tasks 3 to 10) in the levels, and what a T0 device (D3D11 FL10_x) does with them:

| Cvar | Section | T0 |
|---|---|---|
| `r.TAA.Enable` | Anti-aliasing | FALLBACK "FXAA: T0 budget, no motion vector pass" |
| `r.Bloom.Quality` | Bloom | ON, at most quality 1 |
| `r.ScreenPercentage` | The HDR path | ON, bilinear |
| `r.Lighting.Clustered` | Clustered lighting | FALLBACK "forward, 8 lights: no storage buffers" |
| `r.AO.Mode` | Ambient occlusion | FALLBACK "glTF occlusion only: T0 budget, no depth prepass" |
| `r.IBL.DiffuseMode` | Diffuse environment light | ON |
| `r.Instancing.Enable` | no group, on | FALLBACK "per-instance draws: no vertex storage buffers" |

T0 also caps `r.Lighting.MaxLights` at 8 (Renderer::create, PlatformIni) and applies `r.Splat.T0MaxSplats`. Reference mode turns every effect of F8 off, whatever the level.

Levels 0 and 1 are darker in a scene with many lights: an object keeps the 8 strongest of them (`r.Lighting.MaxLights`), and the reference scene has 64 point lights. At level 1 the mean of its `sg.1` render is 104 of 255 (red), with `r.Lighting.MaxLights=64` it is 145, with `r.IBL.DiffuseMode=IrradianceMap` it stays 104.

The goldens `sg.<n>` of phase f08 show the reference scene at each level with all of its row on (`tests/golden/f08/cases.json`: 16 frames, no pins).

## Frame times with the effects of F8

**NOT MEASURED.** The long frame-time measurements of F8 come at the end of all work (user decision, 2026-12-27; `docs/worklist.md`, "Standing notes"). They replace this table: reference scene, 2560x1440, Release, validation off, all groups at one level. The K-E budget (`High` >= 120 fps, <= 8.33 ms) is open for these levels until then; it is judged at `r.ScreenPercentage` = 100 (bench scene `reference-high`), with the 87 % of the level next to it (`reference-high-87`).

| Backend | Level 0 | Level 1 | Level 2 | Level 2 at 100 % | Level 3 | Level 4 |
|---|---|---|---|---|---|---|
| vulkan | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work |
| d3d11 | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work |
| d3d12 | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work | NOT MEASURED, end of all work |
| d3d11 FL10_0 | NOT MEASURED, end of all work | NOT MEASURED, end of all work | not a T0 level | not a T0 level | not a T0 level | not a T0 level |

**The upscalers (plan F9 Task 10), not measured yet.** `reference-high-{fsr1,fsr,dlss,xess}` in `scripts/bench_scenes.json` are the
same scene at the levels of `High` with an upscaler at the quality Quality (1.5 per axis); `reference-high-67` has the same number of
pixels without one. FSR and XeSS have no D3D11. Every cell is NOT MEASURED until the frame-time pass at the end of all work.

## Frame times before F8 (all groups at one level)

**These numbers are from before F8:** 100 % of the pixels at every level, forward lighting, no TAA, bloom or SSAO. They say nothing about the levels as they are now.

Reference scene `tests/assets/f05/reference_scene.gltf` (Sponza + 10 skinned Fox playing Survey + 64 point lights + a sun), glTF camera 0, 2560x1440, Release headless `--bench 300 --sg <n>`, medians of 5 runs interleaved over every configuration (`scripts/bench_levels.py`, build/f6_t1/levels_pass1.{log,json}), NVIDIA GeForce RTX 3070 Ti, 2026-12-04, plan F6 Task 1 re-measure after `r.Shadow.Cache` became 1 at level 3: one pass of all 24 configurations, idle machine, every configuration max / min <= 1.25 (no noisy pass) and the 15.6 ms timer-floor check passed. Validation off = headless `--no-validation` (the K-E absolute check; gate numbers keep validation on). frame = record + submit + GPU wait; cpu / gpu = FrameStats cpuRecordMs / gpuWaitMs; tiles = shadow tiles re-rendered / planned per frame. frame ms is the median of the 5 runs' averages; p95 is the frame_ms_p95 of the median run (not a median of p95 values), so a p95 can be below the frame ms of its row. The F5 table (2026-12-03, level 3 without the cache) is in git history (`de75f1d`).

| Backend | Validation | Level | frame ms (median) | p95 ms (median run) | cpu record ms | gpu wait ms | draws | tiles drawn / planned | K-E |
|---|---|---|---|---|---|---|---|---|---|
| vulkan | on | 0 | 9.060 | 15.374 | 5.433 | 3.626 | 114 | 0 / 0 |  |
| vulkan | on | 1 | 11.411 | 12.880 | 8.095 | 3.316 | 227 | 1 / 1 |  |
| vulkan | on | 2 | 18.209 | 20.017 | 11.957 | 6.251 | 491 | 6 / 26 |  |
| vulkan | on | 3 | 31.350 | 31.788 | 17.047 | 14.302 | 878 | 13 / 63 |  |
| vulkan | on | 4 | 31.849 | 32.268 | 17.450 | 14.399 | 909 | 13 / 64 |  |
| vulkan | off | 0 | 3.228 | 11.527 | 1.118 | 2.110 | 114 | 0 / 0 |  |
| vulkan | off | 1 | 3.495 | 3.747 | 1.249 | 2.245 | 227 | 1 / 1 |  |
| vulkan | off | 2 | 5.855 | 6.209 | 1.586 | 4.268 | 491 | 6 / 26 | High >= 120 fps (<= 8.33 ms): met before F8 |
| vulkan | off | 3 | 15.527 | 16.264 | 1.925 | 13.602 | 878 | 13 / 63 |  |
| vulkan | off | 4 | 15.615 | 16.213 | 1.966 | 13.649 | 909 | 13 / 64 |  |
| d3d11 | on | 0 | 4.767 | 4.719 | 2.489 | 2.277 | 114 | 0 / 0 |  |
| d3d11 | on | 1 | 5.409 | 5.500 | 3.109 | 2.300 | 227 | 1 / 1 |  |
| d3d11 | on | 2 | 8.815 | 9.111 | 4.689 | 4.126 | 491 | 6 / 26 |  |
| d3d11 | on | 3 | 24.070 | 24.889 | 6.853 | 17.216 | 878 | 13 / 63 |  |
| d3d11 | on | 4 | 23.894 | 24.666 | 7.210 | 16.682 | 909 | 13 / 64 |  |
| d3d11 | off | 0 | 3.321 | 3.080 | 0.949 | 2.372 | 114 | 0 / 0 |  |
| d3d11 | off | 1 | 3.428 | 3.418 | 1.057 | 2.370 | 227 | 1 / 1 |  |
| d3d11 | off | 2 | 5.450 | 5.842 | 1.320 | 4.129 | 491 | 6 / 26 | High >= 120 fps (<= 8.33 ms): met before F8 |
| d3d11 | off | 3 | 19.416 | 19.926 | 1.656 | 17.760 | 878 | 13 / 63 |  |
| d3d11 | off | 4 | 19.224 | 19.718 | 1.664 | 17.559 | 909 | 13 / 64 |  |
| d3d11 FL10_0 | on | 0 | 5.218 | 5.923 | 2.516 | 2.702 | 114 | 0 / 0 | T0 (recorded; the device is the same RTX 3070 Ti) |
| d3d11 FL10_0 | on | 1 | 5.904 | 5.731 | 3.164 | 2.740 | 227 | 1 / 1 | T0 (recorded; the device is the same RTX 3070 Ti) |
| d3d11 FL10_0 | off | 0 | 3.636 | 3.373 | 0.965 | 2.671 | 114 | 0 / 0 | T0 (recorded; the device is the same RTX 3070 Ti) |
| d3d11 FL10_0 | off | 1 | 3.827 | 3.468 | 1.070 | 2.757 | 227 | 1 / 1 | T0 (recorded; the device is the same RTX 3070 Ti) |

K-E targets (spec 14): `High` (2) >= 120 fps at 1440p on this RTX 3070 Ti, validation off (the row marked above); `Low` (0) is the integrated-GPU target (1080p >= 60 fps), not measurable on this machine (no integrated GPU); the mobile / web targets need their backends (later phases). Level 4 may be slower than level 3.

## TextureQuality and EffectsQuality cost (plan F6 Task 9)

Both groups are implemented since F6: TextureQuality sets `r.Texture.MaxAnisotropy` (F6 Task 2; read when a scene is instantiated), EffectsQuality sets `r.Transmission.Quality` (F6 Task 7; read every frame). Measured with `scripts/bench_levels.py --runs 5 --frames 300 --size 2560x1440` (Release headless, validation off, idle machine, one pass of 14 configurations, every configuration max / min <= 1.25, timer-floor check passed; build/f6_t9/bench/texeff.{log,json}), 2026-12-06, RTX 3070 Ti. frame ms = the median of the 5 runs' frame_ms_avg.

| Scene | Backend | Setting | frame ms | transmission ms (CPU) |
|---|---|---|---|---|
| reference scene, all groups at 2, TextureQuality 0 (AF 2) | vulkan | `--sg 2 --sg TextureQuality=0` | 5.770 | 0 |
| reference scene, all groups at 2 (AF 8) | vulkan | `--sg 2` | 5.797 | 0 |
| reference scene, all groups at 2, TextureQuality 4 (AF 16) | vulkan | `--sg 2 --sg TextureQuality=4` | 5.800 | 0 |
| reference scene, TextureQuality 0 | d3d11 | as above | 5.626 | 0 |
| reference scene, all at 2 | d3d11 | as above | 5.558 | 0 |
| reference scene, TextureQuality 4 | d3d11 | as above | 5.614 | 0 |
| DragonAttenuation, EffectsQuality 0 (512², no mips, approximate blur) | vulkan | `--sg EffectsQuality=0` | 0.508 | 0.041 |
| DragonAttenuation, EffectsQuality 1 (512² + mips) | vulkan | `--sg EffectsQuality=1` | 0.540 | 0.057 |
| DragonAttenuation, EffectsQuality 2 (1024² + mips) | vulkan | `--sg EffectsQuality=2` | 0.589 | 0.057 |
| DragonAttenuation, EffectsQuality 3 (1024² + mips + blend draws) | vulkan | `--sg EffectsQuality=3` | 0.588 | 0.059 |
| DragonAttenuation, EffectsQuality 0 | d3d11 | as above | 0.403 | 0.030 |
| DragonAttenuation, EffectsQuality 1 | d3d11 | as above | 0.418 | 0.030 |
| DragonAttenuation, EffectsQuality 2 | d3d11 | as above | 0.455 | 0.030 |
| DragonAttenuation, EffectsQuality 3 | d3d11 | as above | 0.455 | 0.030 |

TextureQuality costs nothing measurable on this GPU (vulkan +0.5 % from AF 2 to AF 16; d3d11 within run-to-run spread, AF 8 the fastest of the three). EffectsQuality: the 1024² target costs about 0.05 ms per frame over the 512² one on both backends; level 3 equals level 2 on DragonAttenuation, which has no blend draw. The reference scene has no transmissive draw, so EffectsQuality changes neither its pixels (f05 `sg.EffectsQuality0` stays `sameAs` all 3) nor its cost (no target is allocated).

## Splat cost of EffectsQuality (plan F6b Task 5)

EffectsQuality also sets `r.Splat.MaxSplats` and `r.Splat.SHDegree` (F6b Task 4; both read every frame). Scene: `bench_1m.glb` (`python scripts/make_f06b_assets.py --bench build/f06b_bench`): 1,000,000 splats with SH degree 3 and an average overdraw of 25, seen by its own camera at 2560x1440. Release headless of the F6b gate (code of `d72156e`), validation off, 300 frames after 30 warm-up frames (the first frame uploads the splats), RTX 3070 Ti, 2026-12-23 22:59 to 23:06, under the bench lock. frame ms = the median of five runs' frame_ms_avg. During the first of the five rounds another build ran beside seven of the runs at levels 0, 1, 3 and 4 and the two extra settings; the runs at level 2 and on T0 were alone.

| Scene | Backend | Setting | frame ms | splat CPU ms |
|---|---|---|---|---|
| 1 M splats, EffectsQuality 0 (262,144 splats, SH 1) | vulkan | `--cvar sg.EffectsQuality=0` | 1.559 | 0.123 |
| 1 M splats, EffectsQuality 0 (262,144 splats, SH 1) | d3d11 | `--cvar sg.EffectsQuality=0` | 1.572 | 0.098 |
| 1 M splats, EffectsQuality 1 (524,288 splats, SH 2) | vulkan | `--cvar sg.EffectsQuality=1` | 2.276 | 0.130 |
| 1 M splats, EffectsQuality 1 (524,288 splats, SH 2) | d3d11 | `--cvar sg.EffectsQuality=1` | 2.260 | 0.101 |
| 1 M splats, EffectsQuality 2 (1,000,000 splats, SH 3) | vulkan | `--cvar sg.EffectsQuality=2` | 3.288 | 0.129 |
| 1 M splats, EffectsQuality 2 (1,000,000 splats, SH 3) | d3d11 | `--cvar sg.EffectsQuality=2` | 3.224 | 0.098 |
| 1 M splats, EffectsQuality 3 (1,000,000 splats, SH 3) | vulkan | `--cvar sg.EffectsQuality=3` | 3.315 | 0.133 |
| 1 M splats, EffectsQuality 3 (1,000,000 splats, SH 3) | d3d11 | `--cvar sg.EffectsQuality=3` | 3.254 | 0.108 |
| 1 M splats, EffectsQuality 4 (1,000,000 splats, SH 3) | vulkan | `--cvar sg.EffectsQuality=4` | 3.326 | 0.138 |
| 1 M splats, EffectsQuality 4 (1,000,000 splats, SH 3) | d3d11 | `--cvar sg.EffectsQuality=4` | 3.232 | 0.109 |
| 1 M splats, level 2, validation on | vulkan | as level 2 | 4.267 | 0.798 |
| 1 M splats, level 2, validation on | d3d11 | as level 2 | 3.443 | 0.258 |
| 1 M splats, level 2, CPU sort, still camera (no sort in it) | vulkan | `--cvar r.Splat.ForceCpu=1` | 1.938 | 0.001 |
| 1 M splats, level 2, CPU sort, still camera (no sort in it) | d3d11 | `--cvar r.Splat.ForceCpu=1` | 2.339 | 0.001 |
| 65,536 of 1 M splats, still camera (T0, no sort in it) | d3d11 FL10_0 | as level 2 | 0.575 | 0.000 |
| 65,536 of 1 M splats, turning node (T0, sorts every frame) | d3d11 FL10_0 | `bench_1m_spin.gltf` | 24.437 | 16.623 |

The K-E budget is 8.33 ms on T1 / T2 at EffectsQuality 2 and 33.3 ms on T0. T1 / T2 meet it with a wide margin. T0 with a sort every frame meets it only with a small margin and only on a machine that is otherwise idle: 24.4 ms in the gate, 30.2 ms (26.0 to 31.2) in the final review on a partly loaded machine, 59.0 ms while another build was running. T0 sorts on the CPU and keeps the sorted buffer while the camera, the nodes and the settings stand still; `bench_1m_spin.gltf` (the same splats on a turning node) makes it sort every frame.

## The HDR path (plan F8 Task 3)

A glTF scene takes one of two paths to the output. The **direct path** tonemaps in the scene's fragment shaders and writes the output, as before F8. The **HDR path** renders linear colour into an RGBA16_FLOAT target, scales it to the output size and tonemaps in a pass of its own. It is used when TAA, bloom, an upscaler or `r.HDR.Force` is on, or when `r.ScreenPercentage` is not 100. Both are chosen every frame; no scene is rebuilt.

- **Same image without effects.** Opaque and MASK surfaces, the background and opaque splats look the same in both paths (at most 2/255, splats 3/255). `tests/unit/renderer/test_post_chain.cpp` checks this.
- **BLEND and splats with partial coverage differ.** The HDR path blends linear light before the tonemap; the direct path blends display values. The first is what light does, the second what Sample-Viewer does.
- **`r.Background.Color`** is a display colour and goes through the inverse of the tonemap in the HDR path. PbrNeutral never makes a bright saturated colour, so such a background comes out darker with the same hue: `1,0,1` becomes 225,0,225. Aces and None show it unchanged.
- **Filters.** Below 100 %: `r.Upscale.Filter` CatmullRom (default) or Bilinear; T0 always uses bilinear. Above 100 %: a box filter, so 200 is supersampling with 4 samples per pixel.
- The render size is rounded up and never larger than the device's texture limit. `pick` and `pixelRay` use output pixels.

## Anti-aliasing (plan F8 Task 5)

`r.TAA.Enable` (AntiAliasingQuality 1 and higher) turns on temporal anti-aliasing on T1 / T2 and FXAA on T0. Never both.

- **TAA** renders each frame with another subpixel offset and blends it with the frames before. `r.TAA.Samples` (8) is the length of the sequence of offsets at 100 %; a smaller render size gets proportionally more. `r.TAA.HistoryWeight` (0.9) is the share of the frames before; after a restart the history is a plain mean until it has that share. Motion vectors carry the history along with animated, skinned and morphed geometry and with the camera.
- **Reactive mask.** BLEND, transmissive and splat draws have no motion vectors. Where they change the image, the history counts less: such pixels follow a moving object, and they are smoothed less.
- **One image is one sample.** A renderer that draws a single frame gets the image without smoothing; `headless --frames <n>` draws n. The same frame number after a restart always has the same offset, so the images repeat byte for byte.
- **Restart.** The history starts again with another scene, size, `r.ScreenPercentage` or `r.TAA.*` value, after a time step below 0 or above 0.25 s, and by `Renderer::resetTemporalHistory()`, which a host calls when it cuts its camera.
- **Memory.** Two RGBA16_FLOAT textures of the render size; `r.TAA.Enable=0` frees them.
- **FXAA** smooths the edges of the finished image in one pass. It needs neither the HDR path nor motion vectors.

## Bloom (plan F8 Task 6)

`r.Bloom.Quality` (PostProcessQuality 1 and higher) spreads a share of the light around bright areas, `r.Bloom.Intensity` (0.04) of it. There is no threshold: every pixel gives the same share, so the sum of the light stays and a constant image does not change. The linear image at output size is scaled down 3 (quality 1), 5 (2) or 6 times (3) by 2, less often when a level would have no texel, and up again; the tonemap pass mixes the result in. The first step down holds back single very bright pixels, which would flicker. T0 draws quality 1 at most.

## Upscalers (plan F9 Task 8)

How each upscaler works inside, and which one runs where: docs/upscalers.md.

`r.Upscaler.Mode` renders the scene smaller and scales it up: `FSR1`, `FSR`, `DLSS`, `XeSS`, `MetalFX` or `Auto`. The default is `None`, and no scalability group sets it. FSR1 is part of the engine and runs on every tier; MetalFX is part of macOS and iOS; the others need an SDK (docs/upscaler-sdks.md).

- **Quality.** `r.Upscaler.Quality` sets the render size; `r.ScreenPercentage` has no effect while an upscaler is active. The output is 3.0 (UltraPerformance), 2.0 (Performance), 1.7 (Balanced), 1.5 (Quality), 1.3 (UltraQuality) or 1.0 (Native) times as large per axis. FSR1 has neither UltraPerformance nor Native, DLSS no UltraQuality.
- **FSR1** scales the output of TAA and sharpens it. It does not smooth edges itself, so without TAA (T0, or `r.TAA.Enable=0`) its input has jagged ones. Bloom reads the image before FSR1, which takes the light of small highlights away. **The SDKs** take the place of TAA and of its jitter and need its motion vectors, also with `r.TAA.Enable=0`. **MetalFX** does the same where the device has the temporal scaler. Where it has only the spatial one, that scales the output of TAA like FSR1, and the row "upscaler" says FALLBACK. MetalFX temporal: COMPILED, runtime NOT VERIFIED (docs/upscalers.md, "MetalFX").
- **A mode that cannot run** behaves as `None`, with TAA and `r.ScreenPercentage`; the reason is logged once and is in the row "upscaler" of the capability table and in `Renderer::upscalers()`. Only `Auto` takes another one. An upscaler that fails in a frame gives one black frame and is off after that.
- **Vulkan** devices get the extensions of an SDK only when they are made: set the mode before `Renderer::create`, or `RendererDesc::prepareUpscalers`.
- `r.Upscaler.Sharpness` (0.2): FSR1 and FSR; 0 turns it off. `r.Upscaler.MipBias` (1): the factor on the mip bias that the upscaler asks for, log2(render / output), and 1 less for DLSS, FSR and temporal MetalFX; it counts for material textures, not for shadow maps and environments, and has no effect on OpenGL ES, on WebGPU, and on Metal before macOS 26 and iOS 26. From macOS 26 on it is COMPILED, runtime NOT VERIFIED (docs/upscalers.md, "MetalFX"). `r.Upscaler.FrameTimeMs` (0): the frame time that an SDK gets; 0 measures it. `r.Upscaler.DLSS.Preset` (`K`, `J`, `L`, `M`, or `Default` for the choice of the SDK) and `r.Upscaler.FSR.Version`: the model of DLSS, the version of the FSR SDK.

## Clustered lighting (plan F8 Task 8)

`r.Lighting.Clustered` (LightingQuality 2 and higher, the registered default) cuts the view into 16 x 9 x 24 cells and gives each cell the list of the lights that reach it, at most `r.Lighting.MaxLights`; a scene can have 1024 lights. Without it each object has a list of its own. The image is the same as long as no list is full. It is read every frame. T0 has no storage buffers and always uses a list per object, with 8 lights.

## Diffuse environment light (plan F8 Task 9)

`r.IBL.DiffuseMode=SH` (LightingQuality 0 and 1) takes the diffuse light of the environment from nine spherical harmonics coefficients in the frame's constants instead of a prefiltered cube. They are projected on the CPU from the environment itself, once per environment (`r.IBL.Resolution` is the size of the cube in between), so the first frame with SH takes longer. Against the prefiltered cube of Cannon_Exterior the largest difference is 1.6 % of the brightest value. The irradiance cube is still made; the mode only decides which of the two the shader reads. Reference mode uses the cube.

A scene with an `EXT_lights_image_based` light has its own coefficients and its own prefiltered cube: with `r.IBL.AssetLight` = 1 (the default) neither the mode nor `r.IBL.SpecularSamples` matters to it, and `r.IBL.Resolution` only limits the cube of KHR_materials_sheen.

## Ambient occlusion (plan F8 Task 10)

`r.AO.Mode = SSAO` darkens the environment light where the depth of the scene shows an occluder within `r.AO.Radius` (0.5 world units); `r.AO.Intensity` 0 turns it off without removing its cost. Both are read every frame. It costs one more depth pass over the opaque and MASK triangles, eight depth samples per pixel at half size and one pass at render size that averages 4 x 4 of them within a surface. The smaller of this value and the glTF occlusion texture counts, scaled by the material's `occlusionTexture.strength` (1 without a texture). Punctual lights, unlit and BLEND surfaces, splats and what is seen through transmission do not change. Tier 0 has no depth pass: the row "ambient occlusion" is then FALLBACK. Levels 3 and 4 use it, and it is the registered default.

## Splats through transmission (plan F8 Task 11)

With `r.Transmission.Splats = 1` (default, no scalability group, read every frame) a scene that has both splats and transmissive draws records every splat run a second time, into the copy of the scene that transmissive surfaces sample (`r.Transmission.Quality`: 512 or 1024 pixels wide). The sort is shared; the projection is computed once more at the size of the copy. A scene without a transmissive draw records what it did before. Frame time: NOT MEASURED.

## sg 3 vs sg 4 (plan F6 Task 1, F5 carry-over)

F5 measured level 3 (Epic) slower than level 4 (Cinematic) on the reference scene (18.3 vs 15.5 ms, vulkan, validation off). Hypothesis: `r.Shadow.Cache` was 0 in `[ShadowQuality@3]` (the registered default) and 1 in `@4`, so level 3 re-rendered every shadow tile of the animated scene each frame. Test (`scripts/bench_levels.py --runs 5 --frames 300 --configs ref.vulkan.off.sgall3,ref.vulkan.off.sgall3.cache,ref.vulkan.off.sgall4`, Release, idle machine, build/f6_t1/sg34_pass1.{log,json}): level 3 18.399 ms with 63 / 63 tiles drawn per frame (2110 draws), level 3 + `r.Shadow.Cache=1` 15.440 ms with 13 / 63 tiles (878 draws), level 4 15.561 ms with 13 / 64 tiles (909 draws). Confirmed: the cache alone accounts for the gap. Since the cache is pixel-neutral, its registered default and row 3 are now 1 (level 3 = the registered defaults stays true; every f02..f05 render hash is unchanged). With it, level 3 and level 4 are within 0.6 % on vulkan validation off (15.527 vs 15.615 ms) and within 1 % on d3d11 (level 4 19.224 vs level 3 19.416 ms; a 1 % difference, not investigated further).

## Auto-detect (Renderer::autoDetectScalability)

builtin:pbr-spheres at 1920 x 1080 in the renderer's own target, 10 warm-up + 30 timed frames, the median submit -> fence time of the timed frames (settings::benchmarkMs; the earlier mean moved a level with one hiccup). Performance index PI = 0.1897 ms / measured x 100 (0.1897 ms = this machine, Release, validation on, the median of 20 runs, 10 per backend, on the binary with the D3D11 fence wait: engine/settings/AutoDetect.cpp). Repeat check (build/f5_fix2/autodetect_repeat{,2}.log), 2 passes of 20 Release runs per backend: pass 1 39 of 40 at level 3 (one D3D11 run 0.2408 ms, PI 78.8 -> 2), pass 2 40 of 40 (PI 91.0 .. 125.1). At about 0.2 ms the benchmark measures submit / fence latency more than shading, so the margin to the level-2 threshold is small (a larger benchmark load is a plan-owner decision). PI >= 80 -> 3, >= 50 -> 2, >= 25 -> 1, else 0; an invalid timing (0, negative, NaN, Inf) -> 1; then tier 0 -> at most 1, a software device (WARP) -> 0. 4 is never suggested. A Debug build measures about 1.1 ms here (level 0): the constant is for Release hosts.
