# F8: Frame Graph, TAA, Post Processing, Instancing and Lighting Scale Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Record every frame through a frame graph that derives barriers and transient targets, add TAA with motion vectors, bloom, a tonemap pass and a working `r.ScreenPercentage` on top of it, and finish the work earlier phases handed to F8: hardware instancing, shadow-pass cost, clustered lighting, SSAO, SH irradiance, `EXT_lights_image_based` and splats in the transmission copy. Reference mode stays hash-identical.

**Architecture:**
- **Frame graph.** `engine/renderer/FrameGraph.{h,cpp}` holds pass and resource declarations, culls unused passes, derives texture barriers and store ops, and takes transient textures from a pool. It knows only the RHI, so a backend added in F10 to F13 needs no graph change.
- **Two output paths.** The *direct path* is today's: scene shaders tonemap into the target. The *HDR path* renders linear colour (the existing `LINEAR_OUTPUT` flag, `frameFlags.w`) into RGBA16_FLOAT, then runs TAA, upscale, bloom and tonemap as graph passes. The HDR path runs when TAA, bloom or a screen percentage other than 100 is active. Otherwise the direct path records the same commands as before F8.
- **Motion vectors.** A separate pass, so the pbr shaders keep their outputs: camera motion from depth for the whole screen, then only the draws that moved are drawn again with their previous transforms.
- **Lighting and geometry.** Clustered lights, SH, SSAO are uniform branches of the existing pbr keys. Instancing is one new permutation axis.

**Tech Stack:** C++20/23 (`std::expected`), the RHI (Vulkan, D3D11, D3D12), HLSL through `shaderc`, Python 3 stdlib scripts, refgen (installed Firefox) for existing references only.

**Spec:** `docs/superpowers/specs/2026-11-27-cross-platform-gltf-renderer-design.md`: §5.2, §5.4, §6 / §6.1 / §6.2, §7.2, §8, §9 (upscaler inputs), §10, §11 row F8, §14 K-A..K-G, §15. Also read:
- `docs/superpowers/plans/2026-12-03-f06-materials.md` (byte identity, transmission), `2026-12-22-f06b-splatting.md`, `2026-12-22-f07-d3d12.md` and `2026-12-22-f16-interactivity.md` as merged;
- `CLAUDE.md`, `docs/scalability.md`, `docs/facade-changelog.md`.

## Findings that shape the plan (checked 2026-12-24)

Read from `C:\tmp\eng-f06b` (55618d6), `C:\tmp\eng-f07` and `C:\tmp\eng-f16`. F7 and F16 were not merged yet: facts marked **[merge]** are rechecked by Task 1 Step 0.

- **Barriers are tracked by hand** in `ModelRenderer::record` (`engine/renderer/Passes.cpp`), `Shadows`, `Transmission`, `Splats` and `Renderer::renderFrame`. Order today: draw lists, shadow plan, shadow atlas, transmission copy + mips, splat prepare, main pass (split around each splat run).
- **RHI limits.** Barriers cover whole textures. `ResourceState` has no read-only depth state. There is no storage texture, no `sampleCount` and no memory aliasing. So post passes are full-screen pixel passes, transient memory is saved by pooling and not by aliasing, and MSAA does not exist although `DeviceCaps::msaaSampleCounts` is reported.
- **Missing formats:** `R8_UNORM` and `RG16_FLOAT`. `Format` is part of the public facade, so adding values is an additive change (MINOR bump).
- **`depth_`** is D32_FLOAT without `Sampled` usage and is stored as `DontCare` unless a splat run needs it.
- **Dynamic buffers** hold the current frame only. Previous transforms, joints and weights need their own copies.
- **The F8 defaults are already registered as "on".** `r.TAA.Enable` = true and `r.Bloom.Quality` = 3 are registered defaults and level 3 values since F5; they have no effect yet. As soon as they work, every golden, unit test and bench scene without `r.ReferenceMode=1` changes: f03 lights, f04, f05, f06 and f06b cases, and the bench scenes Sponza, fox-x10 and reference-sg2. See "Pins" below and decision D1.
- **Unknown cvars.** `headless --cvar <unknown>` is exit 2, also in the F6 baseline binary (`c0b4099`, `apps/headless/main.cpp` line 535). The six pinned cvars exist in that binary; cvars added by F8 do not.
- **Built-in scenes** (`builtin:*`) do not use `ModelRenderer`. They stay on the direct path without the F8 effects, so f02 and the bench scene pbr-spheres change only through shared shaders. `PbrSpheresScene.cpp` keeps its own copy of `FrameCB`: a layout change must update both.
- **Cvar sources.** `Default < Scalability < ProjectIni < PlatformIni < UserIni < CommandLine < Code < Console` (`include/engine/CVar.h`). A pin at `CommandLine` therefore wins over an `sg.*` row, and a case's own `--cvar` that follows it wins over the pin.
- **pbr keys.** Per tier 4 deform × 5 feature combinations = 20 keys: spirv 20, dxbc 40, dxil 20. An instancing axis that excludes `SKIN` adds 10 per tier for T1 / T2: spirv 30, dxil 30, **dxbc 50 of 64** (K-A). A second new axis does not fit. Every other pixel-shader feature of this phase is a uniform branch.
- **A new branch can change old pixels.** In F6 a non-constant f0 changed the FXC result of TextureCoordinateTest; the fix was a uniform branch with the lighting in both arms (worklist f06.t03).
- **T0 sampler limit.** `T0_*_LAYER1_TRANS1` uses 16 samplers, the D3D11 limit. New scene textures reuse the existing `shadowSampler` (nearest, clamp) with `SampleLevel`, so they need no sampler, and are compiled out at T0.
- **Sponza shadow cost.** 51 tiles and 2307 caster draws, about 45 *different* primitives per tile. Instancing cannot merge different primitives, so this cost needs merged caster geometry (Task 8). `r.Shadow.Cache` already hides it on static frames.
- **Lit pass cost.** Reference scene, 1440p, validation off: High 5.855 ms (vulkan) / 5.450 ms (d3d11); level 3 15.5 / 19.4 ms. The difference is the 64-light forward loop.
- **`ResolutionQuality@2` is 87 %.** Today it does nothing, so the High numbers above are at 100 % of the pixels.
- **`EXT_lights_image_based` has no reference renderer.** The pinned Sample Renderer does not implement it. The README (KhronosGroup/glTF `da88a3bbbe168cc728eddf71fa5e1915cc2c0629`) does not say whether the RGB part of RGBD is sRGB encoded, nor whether the coefficients include the 1/π factor. The `EnvironmentTest/glTF-IBL` asset has both the images and the coefficients, so the answers can be measured (Task 9 Step 1).
- **`instantiate`** of ABeautifulGame takes 9.3 (d3d11) / 10.0 (vulkan) / 11.2 s (d3d12) in Release on the render thread (F7 Task 7). Its split over IBL, textures and geometry is unknown.

## Global Constraints

- All F0-F7, F6b and F16 Global Constraints apply:
  - `/W4 /WX` on our targets; validation always on (`--no-validation` only with `--bench`);
  - exit codes 0 ok, 2 usage / IO / malformed input, 3 no backend, 4 validation, 5 device lost;
  - pinned versions; no browser download (installed Firefox only); no closed-source SDK in the repository;
  - never kill a process you did not start; only redistributable assets committed (the repository is public);
  - CI and Metal are PENDING-CI (billing lock f00.t08, K2);
  - commit trailer `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`;
  - never push main, never force-push. Branch `f08-frame-graph`, tree `C:\tmp\eng-f08`, review trees `C:\tmp\eng-rev-f08-<n>` (persistent, synchronised as `CLAUDE.md` says).
- **Process rules.** Every build, test, golden and bench command runs through `python scripts/run_medium.py [--log <file>] [--timeout <s>] -- <command>`. Below, `RM` stands for `python scripts/run_medium.py --log build/f8/<name>.log --`. No process may remain after a step. Build only the target you need; full build and full `ctest -j 8` once before the closing commit of a task. Never `--clean-first`, `--fresh` or deleting `build/`.
- **Test first.** Step 1 of each task writes failing tests, Step 2 shows them failing for the expected reason.
- **Byte identity.** With the pins applied, every render of f02 to f06b, f06n, f16 and the d3d12 mirror stays sha256-identical to the committed hashes. Old manifests and hash files are not edited. A task that touches `shaders/pbr`, `shaders/common` or `shaders/shadow` runs all these phases on all three backends before its commit. If a pbr change alters an old render:
  1. isolate the statement (as `tct.sh` did in F6);
  2. use a uniform branch whose old arm is textually the old code;
  3. if that fails, put the feature behind its own key only if the K-A budget holds, otherwise stop and ask the plan owner. Never accept a new hash silently.
- **Pins.** `tests/golden/f08/pins.json` holds the six settings that existed without effect before F8:
  `r.TAA.Enable=0`, `r.Bloom.Quality=0`, `r.ScreenPercentage=100`, `r.AO.Mode=Material`, `r.IBL.DiffuseMode=IrradianceMap`, `r.Lighting.Clustered=0`.
  `run_golden.py` passes them for phases f02 to f07 and f16, before the case's own cvars (Task 1). Every other test driver that renders a glTF scene with default cvars gets the same list: the renderer test executables (at `CommandLine`, in their `main`), `tests/viewer/run_viewer.py` and the headless ctests of `tests/golden/CMakeLists.txt` (as `--cvar`). Without it `viewer.anim`, which compares `--play --frames 6` with one frame at `--time 0.1`, would fail on TAA history. The file has two lists: `legacy` (these six, given to every binary) and `added` (cvars F8 registers, empty at first, given only to binaries of this phase, because the older ones exit 2 on them). A cvar joins `added` only when a render proves it is needed, with the case and both hashes as evidence.
- **Reference mode.** `kReference[]` in `engine/renderer/RenderSettings.cpp` forces the six pins plus every F8 cvar that can change pixels.
- **New cvars** (all others exist):

  | Cvar | Default | Task | Meaning |
  |---|---|---|---|
  | `r.HDR.Force` | 0 | 3 | HDR path with every effect off (tests, diagnosis) |
  | `r.Upscale.Filter` | `CatmullRom` (or `Bilinear`) | 3 | filter from render to output resolution, T0 always bilinear |
  | `r.TAA.Samples` | 8, range 1..64 | 5 | length of the jitter sequence |
  | `r.TAA.HistoryWeight` | 0.9, range 0..0.98 | 5 | weight of the history sample |
  | `r.Bloom.Intensity` | 0.04, range 0..1 | 6 | lerp factor of bloom into the scene |
  | `r.Instancing.Enable` | 1 | 7 | 0 = one draw per instance |
  | `r.Shadow.MergeCasters` | 1 | 8 | 0 = one draw per caster and tile |
  | `r.IBL.AssetLight` | 1 | 9 | 1 = use the scene's `EXT_lights_image_based` light |
  | `r.AO.Radius`, `r.AO.Intensity` | 0.5 m, 1.0 | 10 | SSAO radius and strength |
  | `r.Transmission.Splats` | 1 | 11 | splats in the transmission copy |

- **Scalability rows** (Task 13 writes them; a row that names a value before its feature works is a review finding). Row 3 equals the registered defaults, so `r.Lighting.Clustered` and `r.AO.Mode` get new registered defaults in the same commit. No row value may trigger a scene rebuild.

  | Cvar | 0 | 1 | 2 | 3 | 4 | T0 |
  |---|---|---|---|---|---|---|
  | `r.TAA.Enable` | 0 | 1 | 1 | 1 | 1 | FALLBACK "FXAA: T0 budget, no motion vector pass" |
  | `r.Bloom.Quality` | 0 | 1 | 2 | 3 | 3 | ON, at most 1 |
  | `r.ScreenPercentage` | 50 | 71 | 87 | 100 | 100 | ON, bilinear |
  | `r.Lighting.Clustered` | 0 | 0 | 1 | 1 | 1 | FALLBACK "forward, 8 lights: no storage buffers" |
  | `r.AO.Mode` | Material | Material | Material | SSAO | SSAO | FALLBACK "glTF occlusion only: T0 budget, no depth prepass" |
  | `r.IBL.DiffuseMode` | SH | SH | IrradianceMap | IrradianceMap | IrradianceMap | ON |
  | `r.Instancing.Enable` | not in a group | | | | | FALLBACK "per-instance draws: no vertex storage buffers" |

  Two reasons name a capability that `docs/caps/d3d11-fl10_0-*.json` shows as missing (`vertexStorageBuffers`, `storageBuffers`). TAA and SSAO are left out at T0 by choice: both draw geometry a second time, which the T0 budget (K-E) does not allow for. Nothing in FL10_x forbids them, so the text says "budget". The spec's "no compute" is not the reason, because both are pixel passes here.
- **Shaders.** `shaders/pbr` and `shaders/shadow` also compile for GLSL ES 3.20, GLSL ES 3.00, WGSL and MSL; these jobs stay green (MSL PENDING-CI), so new code in them follows their limits: no `Load` in a pixel shader of these files (the GLSL targets have no sampler-less fetch, see the note in `bindings.hlsli`), structured buffers only at T1 / T2.
  - New files under `shaders/post` and `shaders/velocity` target spirv, dxbc, dxil and msl. GLSL ES and WGSL variants belong to F10 / F11.
  - With a T0 dxbc variant (`tier0Variant`): tonemap_pass, upscale, bloom_down, bloom_up, fxaa. Without one: taa, reactive, ssao, ssao_blur, camera, velocity, shadow_merged.
  - Each task that adds shaders records the new library totals in its row (406 / 358 / 0 / 48 before F6b; the base is the count of Task 1 Step 0).
- **Performance.**
  - High: `--sg 2` with every feature of its row, reference scene, 2560 × 1440, Release, validation off, RTX 3070 Ti: median `frame_ms` **≤ 8.33 ms** on vulkan, d3d11 and d3d12. The gate value is measured with `r.ScreenPercentage=100`, the pixel count of the F5 measurement; the shipped 87 % is recorded next to it.
  - Existing scenes with pins: ≤ 10 % slower than the F6 binary.
  - Targets for new passes at 1440p, High (a guide for implementers, the sum is the gate): velocity 0.35 ms, TAA 0.45, bloom 0.35, upscale + tonemap 0.25; at level 3 SSAO 0.7.
- **Baselines.** "F6" is built from `c0b4099`. It has no D3D12 and no splats:

  | Scene | vulkan, d3d11 | d3d12 |
  |---|---|---|
  | DamagedHelmet, Sponza, Sponza-noshadow, pbr-spheres, fox-x10, reference-sg2, DragonAttenuation | F6 binary | F8 start binary |
  | splats-1m-sg2 | F6b gate binary | F8 start binary |

  The **F8 start binary** is built from the merge commit in Task 1. It is also measured once against F6, so a loss that came with the F6b, F7 or F16 merge is known before F8 begins and is not charged to F8.
- **Bench protocol on the shared machine.**
  - Acquire with `mkdir C:\tmp\eng-bench.lock` and write `owner.txt` (lane, task, start time) into it. Remove only your own lock, also after a failure. A lock of somebody else is never removed; if its `owner.txt` is older than 4 hours, report it.
  - One scene per pass (`bench_compare.py --only <scene>`), at most 10 minutes per lock, then release it.
  - Quiet check before the pass: no `cl`, `link`, `MSBuild`, `ctest`, `headless`, `viewer`, `*_tests` or golden process. A and B runs are interleaved.
  - A pass is valid when `bench_compare.py` does not return 3 (noisy, max / min > 1.25) or 4 (timer floor). At most 3 attempts per scene and at most 2 hours of waiting per task.
  - **No quiet window:** log every attempt (time, reason, numbers) and give the scene the status `BENCH-DEFERRED` in the worklist. This is not PASS. The task may close, the phase gate may close only when the plan owner signs the open item, and the scene is measured at the next quiet window. A valid pass that exceeds a budget is a real failure and never becomes `BENCH-DEFERRED`.
- **Facade.** Additive changes only. Each one: `docs/facade-changelog.md`, `python scripts/facade_api.py --update` **[merge]**, one MINOR bump for the phase in `include/engine/Version.h` **[merge]**. New struct fields are appended.
- **Golden thresholds:** own goldens ≤ 0.01 mean FLIP and exact hashes per backend; d3d12 vs d3d11 ≤ 0.01, vs vulkan ≤ 0.02. New own goldens of f08 are rendered by d3d12 (F7 rule) **[merge]**.

## Handoffs to F8

Found by searching "F8" in `docs/`, `engine/`, `shaders/`, `scripts/` and `tests/` of the three trees.

| # | Handoff | Source | Outcome |
|---|---|---|---|
| 1 | Hardware instancing for `EXT_mesh_gpu_instancing` | F6 Task 3, spec §6.2, §7.2 | Task 7 |
| 2 | Sponza / reference scene shadow cost | f03.t08, F4, f05.t05 | Task 8 (merged casters); instanced casters in Task 7 |
| 3 | `r.Lighting.Clustered`, ≤ 1024 lights | F5, K-E | Task 8 |
| 4 | `r.AO.Mode=SSAO` | F5 | Task 10 |
| 5 | `r.IBL.DiffuseMode=SH` | F5 | Task 9 |
| 6 | `EXT_lights_image_based` | F6, spec §7.2 | Task 9 |
| 7 | `r.TAA.Enable`, `r.Bloom.Quality`, `r.ScreenPercentage` take effect | F5 | Tasks 5, 6, 3 |
| 8 | Tonemap as its own pass | `shaders/post/tonemap.hlsl`, `Tonemap.cpp` | Task 3 (HDR path; the direct path keeps in-shader tonemap for byte identity) |
| 9 | Splats in the transmission copy | F6b | Task 11 |
| 10 | MSAA difference to Sample-Viewer's 4x transmission target | F6 | **Re-phased to F11** (D4): needs `sampleCount`, resolve and per-sample pipelines in the RHI on every backend. Tile-based GPUs need the same feature in F11, where it is cheap. The accepted F6 thresholds already include this difference. Task 13 writes the reason into spec and `Transmission.h` |
| 11 | `instantiate` blocks the render thread | F7 Task 7 | Task 12 (measure, remove the largest cost); full incremental creation **re-phased** (D5) |
| 12 | `--compare` viewer mode | K-G, F7 | Task 13 |
| 13 | Scenes where d3d12 is over 1.25 × the slower other backend | F7 Task 10 **[merge]** | Task 1 Step 0 lists them, Task 12 diagnoses them; none listed = no work |
| 14 | Vulkan per-draw cost with validation | F4 | Tasks 7 and 8 reduce the draws; measured in Task 14 |

Not an F8 handoff but found on the way: `r.Shadow.Filter=PCSS` (K-F) is still a warning plus PCF and has no phase. Task 13 adds it to the worklist's open items.

## File ownership and parallel lanes

Batches run in the order A, B, then **C and D in parallel**, then E, F, G. C and D are the only pair with (almost) separate files. E follows D because both change `Passes.cpp` and the pbr pixel shader. F follows E because Task 12 changes `Ibl.cpp`.

| File | A | B | C | D | E | F |
|---|---|---|---|---|---|---|
| `FrameGraph.*` | 2 | | | | | |
| `PostChain.*`, `shaders/post/*` | | 3 | 5, 6 | | | |
| `Velocity.*`, `shaders/velocity/*` | | 4 | | | | |
| `Passes.*` | 2 | 3, 4 | | 7, 8 | 9, 10 | 11 |
| `shaders/common/bindings.hlsli`, `GpuModel.h` | 1 | | | 7, 8 | 9, 10 | |
| `shaders/pbr/*` | | | | 7, 8 | 9, 10 | |
| `Shadows.*`, `shaders/shadow/*` | 2 | | | 7, 8 | | |
| `Ibl.*` | | | | | 9 | 12 |
| `Splats.*`, `Transmission.*` | 2 | 3 | | | | 11 |

Shared files of the parallel batches C and D, and what to do at the merge:

| Shared file | C may edit | D may edit | At the merge |
|---|---|---|---|
| `CapabilityTable.cpp`, `test_capabilities.cpp` | rows TAA, bloom | rows clustered lighting, EXT_mesh_gpu_instancing | keep both |
| `RenderSettings.cpp` (`kReference[]`) | `r.TAA.*`, `r.Bloom.*` | `r.Instancing.*`, `r.Shadow.MergeCasters` | keep both |
| `engine/settings/Scalability.cpp` | help texts of TAA, bloom | help text of clustered | keep both; values and defaults change only in Task 13 |
| `shaders/library.json` | `post/*` lines | `shadow/shadow_merged` | keep both, add up the totals, rebuild packs |
| `tests/unit/CMakeLists.txt`, `engine/renderer/CMakeLists.txt` | own block at the end | own block at the end | keep both |
| `tests/golden/f08/cases.json`, `render_hashes.txt` | cases `taa.*`, `bloom.*`, `fxaa.*` | cases `inst.*`, `cluster.*` | sort by name, regenerate nothing, check all |
| `docs/worklist.md` | rows t05, t06 | rows t07, t08 | keep both |

If one lane is enough, run C before D; nothing depends on the parallel order.

## Review Focus

1. **Byte identity with pins.** Old manifests and hash files unchanged in the diff, all phases on all three backends identical, and no unlisted pin. Check that a run *without* pins really differs in a default-cvar case (the pins do something).
2. **Graph correctness.** Derived barriers are complete (Vulkan synchronisation validation and D3D12 debug layer silent), culling never drops a pass with an external effect, a resize or scene change leaves no stale transient texture.
3. **Motion vectors.** Skinned, morphed, node-animated, graph-driven (F16) and CPU-deformed draws, first frame, camera cut, `setTime` jump, scene rebuild, layer change. A wrong case shows as ghosting, which a static golden does not catch.
4. **Fallback reasons are true.** Each T0 row names a capability that `docs/caps/` shows as missing, or says "budget", and the T0 golden runs the fallback.
5. **Honest performance evidence.** Baseline per scene as in the table, no mixed locks, `BENCH-DEFERRED` never written as PASS, budget measured with all row 2 features on.

---

## Batch A: baseline and frame graph

### Task 1: Merge baseline, pins, bench modes, shared declarations

**Files:**
- Create: `tests/golden/f08/pins.json`, `tests/golden/f08/cases.json` (no cases yet), `tests/unit/scripts/test_golden_pins.py`
- Modify: `scripts/run_golden.py`, `scripts/bench_compare.py`, `scripts/bench_scenes.json`, `tests/unit/renderer/RendererTestMain.h` **[merge]** and the renderer tests with their own `main` (the F6b and F16 ones), `tests/viewer/run_viewer.py`, `tests/golden/CMakeLists.txt`, `engine/renderer/RenderSettings.cpp`, `engine/rhi/RhiTypes.h` or `include/engine/rhi/Types.h` (wherever `Format` lives) **[merge]**, `engine/rhi/{vulkan,d3d11,d3d12}/*` (format tables), `docs/caps/*.json`, `shaders/common/bindings.hlsli` (`Frame`), `engine/renderer/GpuModel.h` (`FrameCB`), `engine/renderer/builtin/PbrSpheresScene.cpp` (its own copy of `FrameCB`, checked against the shader reflection), `docs/facade-changelog.md`
- Test: `tests/unit/rhi/*` (format cases), `tests/unit/renderer/test_reference_mode.cpp`, `tests/unit/scripts/test_bench_compare.py`

**Interfaces:**
- Produces, Python: `load_pins(path, added: bool) -> list[str]`; `run_golden.py --no-pins` (diagnosis only, refuses `--update-hashes`); `bench_compare.py --only <scene>` (repeatable), `--only-backend <vulkan|d3d11|d3d12>` (repeatable; F7's `--backend` belongs to `--cross` and keeps its meaning), `--absolute` (no `--a`: measures side B alone against the scene's `"budgetMs"`, exit 1 when the median is over it; 3 and 4 as before), `--no-validation` (passed to the binaries, only with `--absolute`), scene key `"pins": true` (A gets `legacy`, B gets `legacy` + `added`), scene key `"argsB": [...]` (only side B, for cvars the baseline does not know).
- Produces, C++: `Format::R8_UNORM`, `Format::RG16_FLOAT` (appended at the end of the enum).
- Produces, shared `FrameCB` tail (appended after `frameFlags`, all zero until used), so parallel lanes do not each change the layout:

```cpp
struct FrameCB {
    // ... viewProj, envRotation, cameraPosition, iblParams, frameFlags (176 bytes, unchanged)
    float shIrradiance[9][4]; // Task 9: rgb per coefficient
    uint32_t featureFlags[4]; // x bit 0 SH, bit 1 SSAO, bit 2 clustered; yzw 0
    float clusterScale[4];    // Task 8: tile size in px (x, y), depth slice scale, bias
    uint32_t clusterDim[4];   // Task 8: 16, 9, 24, lights in the scene list
    float aoScale[4];         // Task 10: 1 / render width, 1 / render height, 0, 0
};
static_assert(sizeof(FrameCB) == 176 + 144 + 64);
```

- [ ] **Step 0: Recheck the facts marked [merge].** Record each result in the worklist row. A difference changes the named task before it starts.

  | Fact | Command (in the merged tree) | Expected | If different |
  |---|---|---|---|
  | `Renderer::Impl` split | `ls engine/renderer/RendererImpl.h engine/renderer/RendererAssets.cpp` (F7 only today) | both exist | use the real file in Tasks 2, 3, 12 |
  | non-host RHI types moved | `grep -rn "enum class ResourceState" engine/rhi include/engine` | `engine/rhi/RhiTypes.h` | adjust include paths |
  | `Format` public | `grep -rn "enum class Format" include/engine` | `include/engine/rhi/Types.h` | no facade entry needed when private |
  | facade version and check | `ls include/engine/Version.h scripts/facade_api.py docs/facade-api.txt` | exist (F7 Task 9) | ask whether F7 is really merged |
  | tier from caps, D3D12 = T2 | `grep -n "tier_" engine/renderer/Passes.cpp` | `caps.tier` | use caps in every new resolver call |
  | D3D12 has compute, buffer barriers, premultiplied blend | `grep -rln "createComputePipeline\|BufferBarrier\|Premultiplied" engine/rhi/d3d12` | hits for all three | finish them first, F6b does not run on d3d12 otherwise |
  | F16 pose input | `grep -n "setExternalPose\|poseVersion\|WriteSet" engine/renderer/Passes.h` (F16 only today) | all three | adjust Task 4 |
  | mirror covers f06b and f16 | `grep -n "phases" tests/golden/f07/mirror.json` | f02..f06 today; f06b and f16 only if the merge added them | say in the row which phases d3d12 compares |
  | hash counts | `wc -l tests/golden/f*/render_hashes.txt` | record | the numbers used by every later "all identical" check |
  | shader totals | `RM python scripts/compile_shaders.py ...` summary line | record | base for the new totals |
  | d3d12 over 1.25 × | F7 gate row in `docs/worklist.md` | list or none | input of Task 12 |
  | `LaterPhase` examples | `grep -n "LaterPhase" engine/asset/Extensions.cpp` | only `EXT_lights_image_based` | Task 9 test uses a synthetic entry when none is left |
  | cases that set a pinned cvar | `grep -nE "TAA\|Bloom\|ScreenPerc\|AO.Mode\|DiffuseMode\|Clustered" tests/golden/*/cases.json` | none | that case keeps its own value; note it |
  | tests that render with default cvars | `grep -L RendererTestMain.h tests/unit/renderer/test_*.cpp`; `grep -n "ARGS" tests/golden/CMakeLists.txt`; `grep -n "def cmd\|run(" tests/viewer/run_viewer.py`; the autodetect tests | F7 has 12 tests on the shared main, F6b's splat tests are not among them | every driver found gets the pins or is named in the row as an accepted change |
  | runner | `python scripts/run_medium.py --help` | `--log`, `--timeout`, `--cwd` | adjust `RM` |

- [ ] **Step 1: Write the failing tests.**
  - `test_golden_pins.py`: the command of a f05 case holds the six pins before the case's own `--cvar` and after nothing of the case; a case value for a pinned cvar comes last; the f08 phase gets no pins; `--no-pins --update-hashes` is an error; a pin with an unknown shape is a `DriverError`; `legacy` lists exactly the six cvars and `added` is empty; the viewer driver and every renderer test executable read the same file.
  - `test_bench_compare.py`: `--only` with an unknown scene is a usage error; `"pins": true` gives A the legacy pins and B both lists; `argsB` reaches only B; `--only-backend` filters; `--absolute` needs no `--a`, returns 1 over the budget and refuses a scene without `budgetMs`.
  - `test_reference_mode.cpp`: `r.ReferenceMode=1` after setting each of the six cvars to another value resolves to the pinned value, and its row in the capability table gives the reference-mode reason.
  - RHI tests per backend: a texture of each new format is rendered, copied back and equals the written value (R8 ± 1/255, RG16F exact for halves); `formatInfo` size 1 and 4 bytes.
- [ ] **Step 2: Run them and see them fail** (`RM ctest --test-dir build/win-msvc -C Debug -R "unit.rhi|unit.reference"`, `RM python -m unittest discover -s tests/unit/scripts`).
- [ ] **Step 3: Implement.** Mark the existing bench scenes `"pins": true`; add the scene `reference-high`: reference scene, camera 0, all seven groups at 2, `r.ScreenPercentage=100`, `"budgetMs": 8.33`, no pins, for `--absolute` only (a comparison run skips it and says so); and `reference-high-87`, the same at 87. Add `d3d12` to the `backends` of the existing scenes. Keep `reference-sg2` as it is, so the F6 comparison stays like for like.
- [ ] **Step 4: Run the checks.**
  - All phases f02..f06b, f16 on their backends, and the d3d12 mirror: all hashes identical to the committed files.
  - One f05 default case with `--no-pins`: identical today (the features do not exist). Record it; Task 5 repeats it and expects a difference.
  - Build the F6, F6b and F8 start binaries (Release) into `C:\tmp\f8-baselines\{f6,f6b,f8start}`; keep them until the phase gate. Measure f8start against F6 (and F6b for splats), one scene per pass.
- [ ] **Step 5: Commit** `feat(f8): pins for the F8 effects, bench one scene per pass, R8 and RG16F formats`.

### Task 2: Frame graph core, existing passes ported

**Files:**
- Create: `engine/renderer/FrameGraph.{h,cpp}`, `tests/unit/renderer/test_frame_graph.cpp`, `tests/unit/renderer/FakeDevice.h`
- Modify: `engine/renderer/Passes.{h,cpp}`, `engine/renderer/Transmission.{h,cpp}`, `engine/renderer/Splats.{h,cpp}`, `engine/renderer/Shadows.{h,cpp}`, `engine/renderer/Renderer.cpp`, `engine/renderer/CMakeLists.txt`, `tests/unit/CMakeLists.txt`

**Interfaces:**
- Consumes: `rhi::IDevice`, `rhi::ICommandList`, `rhi::TextureDesc`, `rhi::ResourceState`.
- Produces:

```cpp
namespace eng::renderer {
struct FgTexture { uint32_t index = UINT32_MAX; explicit operator bool() const { return index != UINT32_MAX; } };

enum class FgAccess : uint8_t { Color, Depth, Sampled, CopySrc, CopyDst };
enum class FgLoad : uint8_t { Load, Clear, DontCare };
struct FgSize { uint32_t width = 0, height = 0; };

class FrameGraph; // forward

class FgPassBuilder {
public:
    FgPassBuilder& color(FgTexture t, FgLoad load, std::array<float, 4> clear = {});
    FgPassBuilder& depth(FgTexture t, FgLoad load, float clear = 1.0f);
    FgPassBuilder& read(FgTexture t);                 // Sampled
    FgPassBuilder& use(FgTexture t, FgAccess access); // Raw passes: the state the pass finds the texture in
    FgPassBuilder& leaves(FgTexture t, rhi::ResourceState after); // Raw pass that changes it (generateMips)
    FgPassBuilder& sideEffect();                      // never culled
};

class FgContext {
public:
    rhi::ICommandList& cmd() const;
    rhi::TextureHandle texture(FgTexture t) const;
    FgSize size(FgTexture t) const;
};
using FgExecute = std::function<Result<void>(FgContext&)>;

// Transient textures by description. A texture unused for 8 frames is destroyed (deferred by the device).
class TransientPool {
public:
    explicit TransientPool(rhi::IDevice& device);
    ~TransientPool();
    Result<rhi::TextureHandle> acquire(const rhi::TextureDesc& desc);
    void endFrame();
    void clear();
    uint32_t textureCount() const;
};

class FrameGraph {
public:
    FrameGraph(rhi::IDevice& device, TransientPool& pool);
    // `state` is the tracked state of the owner: read at compile, written back after execute.
    FgTexture import(std::string_view name, rhi::TextureHandle texture, rhi::ResourceState* state,
                     std::optional<rhi::ResourceState> finalState = std::nullopt);
    FgTexture create(std::string_view name, const rhi::TextureDesc& desc);
    // Raster: the graph begins and ends one render pass with the declared attachments.
    FgPassBuilder raster(std::string_view name, FgExecute execute);
    // Raw: the callback records its own render passes, dispatches and copies.
    FgPassBuilder raw(std::string_view name, FgExecute execute);
    Result<void> execute(rhi::ICommandList& cmd); // compile + record; the graph is empty afterwards
    struct Stats { uint32_t passes = 0, culled = 0, barriers = 0, transients = 0; };
    const Stats& stats() const;
};
} // namespace eng::renderer
```

- Rules of the graph:
  - passes run in declaration order; there is no reordering;
  - a pass is culled when nothing later reads what it writes, it writes no imported texture and it has no `sideEffect()`;
  - one barrier batch per pass; no barrier when the state does not change, except on a texture's first use in a graph when that use is a write (the previous frame may still write it; `Stats::barriers` counts this one); a texture written twice with the same state (Color then Color) gets none, as today;
  - store op = `Store` when a later pass or an import uses the texture, else `DontCare`. On tile-based GPUs of F10 to F13 this is what saves bandwidth;
  - reading a transient texture nobody wrote, or using one texture as attachment and input of the same pass, is Error{4} with both names;
  - buffer barriers stay inside the raw pass that owns the buffers (splat sort). No other pass shares buffers today.

- [ ] **Step 1: Write the failing tests** (`test_frame_graph.cpp`, `FakeDevice` records calls, no GPU):
  - write then sample gives one barrier `RenderTarget -> ShaderRead` before the reader; two readers give one barrier;
  - an unread transient pass is culled, and so is the pass that only fed it; a pass with `sideEffect()` or an imported output is kept;
  - store op `DontCare` for depth without a later reader, `Store` with one;
  - import state is read and written back; `finalState` adds the last barrier;
  - `leaves()` changes the state seen by the next pass;
  - pool: same description in the next frame returns the same handle, two live textures of one description are different, unused for 8 frames destroyed, `clear()` empties it;
  - the two error cases; an error of an execute callback ends the render pass, stops the graph and is returned.
- [ ] **Step 2: Run** `RM ctest --test-dir build/win-msvc -C Debug -R unit.renderer.frame_graph`; it fails to build (no header).
- [ ] **Step 3: Implement the graph, then port one pass at a time**, running f02 and f06 goldens after each: shadow atlas (raw, tile cache kept, imported atlas), transmission copy (raster) and its mips (raw, `leaves`), main pass and splat runs (`main.0`, `splats.0`, `main.1`, ...), final state of the target. Then delete `depthState_`, `atlasState_`, `targetState_` bookkeeping that the import pointers replace. `SplatRenderer::record` takes the `FgContext`; its own buffers keep their barriers.
- [ ] **Step 4: Run the checks.**
  - Before the port, `FrameStats` draw calls of one case per phase are recorded; after it they are equal.
  - All phases on all backends hash-identical; validation 0 (Vulkan synchronisation validation is on, D3D12 debug layer with GPU validation).
  - Existing renderer suites (`-R unit.renderer`) and ASan for `unit.renderer.frame_graph` and one renderer suite.
  - Bench DamagedHelmet and reference-sg2 against f8start: ≤ 3 % (graph overhead); CPU record time of an empty-ish scene grows by ≤ 0.05 ms.
- [ ] **Step 5: Commit** `feat(renderer): frame graph with derived barriers, existing passes ported`.

**Batch A review:** Tasks 1 and 2 from an origin sync, while Batch B starts.

## Batch B: HDR path and motion

### Task 3: HDR path, tonemap pass, screen percentage

**Files:**
- Create: `engine/renderer/PostChain.{h,cpp}`, `shaders/post/fullscreen.hlsli`, `shaders/post/tonemap_pass.hlsl`, `shaders/post/tonemap_pass.permutations.json`, `shaders/post/upscale.hlsl`, `shaders/post/upscale.permutations.json`, `tests/unit/renderer/test_post_chain.cpp`
- Modify: `engine/renderer/Passes.{h,cpp}`, `engine/renderer/Renderer.cpp`, `engine/renderer/RenderSettings.{h,cpp}`, `engine/renderer/Splats.{h,cpp}`, `shaders/splat/composite.hlsl`, `shaders/common/tonemap.hlsli`, `engine/renderer/CapabilityTable.cpp`, `include/engine/Scene.h` (`FrameStats`), `shaders/library.json`, `tests/golden/f08/cases.json`

**Interfaces:**
- Consumes: `FrameGraph`, `TransientPool` (Task 2); `FrameParams`, `frameFlags.w` (`LINEAR_OUTPUT`).
- Produces:

```cpp
struct PostSettings {
    bool taa = false, fxaa = false, forceHdr = false;
    uint32_t bloomQuality = 0;      // 0 = off
    float bloomIntensity = 0.04f;
    uint32_t screenPercentage = 100;
    bool catmullRom = true;
    bool hdrPath() const { return taa || bloomQuality != 0 || screenPercentage != 100 || forceHdr; }
};
// FXAA alone (T0) works on the display-referred image after either path and does not force the HDR path.
PostSettings resolvePostSettings(const rhi::DeviceCaps& caps);           // cvars + tier limits
FgSize renderSize(FgSize output, uint32_t screenPercentage);             // rounded up, at least 1 x 1, at most 16384

// What an upscaler of F9 needs (spec §9). TAA consumes the same struct.
struct UpscalerInputs {
    FgTexture color;        // linear HDR, jittered, render size, RGBA16_FLOAT
    FgTexture depth;        // D32_FLOAT, render size, 0 near .. 1 far
    FgTexture motion;       // RG16_FLOAT, uv(current) - uv(previous), unjittered, render size (Task 4)
    FgTexture reactive;     // R8_UNORM, 0 = trust history (Task 5); may be null
    std::array<float, 2> jitterPixels{}; // offset of this frame in render pixels, x right, y down
    FgSize renderSize, outputSize;
    float exposure = 1.0f;  // linear factor of r.Exposure, not yet applied to color
    float znear = 0, zfar = 0, yfov = 0, deltaSeconds = 0;
    bool reset = false;     // history is invalid
};

class PostChain {
public:
    static Result<std::unique_ptr<PostChain>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    // Adds the passes from linear scene colour to `target` (display-referred, output size).
    Result<void> addPasses(FrameGraph& graph, const UpscalerInputs& in, FgTexture target,
                           rhi::Format targetFormat, const PostSettings& settings, const FrameParams& frame);
};
```

- `FrameStats` gains (appended) `uint32_t renderWidth, renderHeight, graphPasses, graphBarriers, graphTransients`, filled from `FrameGraph::stats()` (Task 2).
- Order in the HDR path: scene (linear) -> splats -> TAA (Task 5) -> upscale to output size -> bloom (Task 6) -> tonemap and output encode -> `target`; ImGui stays on top at output size.
- **Splats** are display-referred and must look the same in both paths. In the HDR path `composite.hlsl` gets a mode that writes `inverseToneMap(color) / exposure`; `tonemap.hlsli` gains `float3 inverseToneMapOutput(float3 display, float exposure, uint op)` for the three operators, with the input clamped to 0.995 where the operator has no finite inverse. Blending over a soft edge happens in linear space there, which is the one accepted difference.
- The same holds for BLEND materials: they blend in linear HDR in the HDR path, in display space in the direct path. `docs/scalability.md` states it.
- Screen percentage above 100 renders larger and the upscale pass becomes a box filter (area average).
- `pick` and `pixelRay` (F16) take output pixels; they use the output size, never the render size.

- [ ] **Step 1: Write the failing tests** (`test_post_chain.cpp`, on every backend):
  - `renderSize`: 2560x1440 at 87 gives 2228x1253, at 100 the same size, 1x1 at 25 gives 1x1;
  - with the pins, no post pass is recorded: `FrameStats::graphPasses` equals the number of scene passes, and `drawCalls` equals the value recorded in Task 2;
  - `r.HDR.Force=1` against the direct path for an opaque scene (DamagedHelmet) and a MASK scene: per-pixel difference ≤ 2/255, for all three tonemap operators and the UNORM and the sRGB target;
  - CPU test of `inverseToneMapOutput`: round trip ≤ 1e-3 on a grid 0..0.995 for each operator;
  - an opaque splat probe in the HDR path differs from the direct path by ≤ 3/255;
  - `r.ScreenPercentage` 50 / 100 / 200: `renderWidth/Height` match, output size unchanged, a constant colour image stays constant, resize between frames works;
  - a cvar change of any of these triggers no scene rebuild (`test_settings_churn.cpp`), and 100 random switches leave the pool's `textureCount()` bounded;
  - `resolvePostSettings` on FL10_0: bilinear, bloom ≤ 1, `taa` false.
- [ ] **Step 2: Run** `-R unit.renderer.post_chain`: fails to build.
- [ ] **Step 3: Implement.** Render-size targets (`depth_`, HDR colour) come from the pool; `depth_` gets `Sampled` usage only on the HDR path or when SSAO asks for it, so the direct path allocates as before. Capability row "screen percentage": ON at every tier (T0: "bilinear"). Update the expected rows in `test_capabilities.cpp`.
- [ ] **Step 4: Run the checks.** The suites above, the byte-identity phases (`tonemap.hlsli` and `composite.hlsl` changed), validation 0. New goldens `hdr.force.<scene>` and `sp.50 / sp.200`, two scenes, three backends, plus FL10_0. Look at the images before the hashes are written.
- [ ] **Step 5: Commit** `feat(renderer): HDR path, tonemap pass, r.ScreenPercentage`.

### Task 4: Jitter, previous poses, motion vectors

**Files:**
- Create: `engine/renderer/Velocity.{h,cpp}`, `engine/renderer/Jitter.h`, `shaders/velocity/camera.hlsl`, `shaders/velocity/velocity.hlsl`, their `permutations.json` files, `tests/unit/renderer/test_velocity.cpp`, `tests/unit/renderer/test_jitter.cpp`
- Modify: `engine/renderer/Passes.{h,cpp}`, `engine/renderer/Renderer.cpp`, `apps/headless/main.cpp`, `scripts/run_golden.py` (case key `frames`), `shaders/library.json`, `docs/facade-changelog.md`

**Interfaces:**
- Consumes: `UpscalerInputs` (Task 3), `ModelRenderer::update`, `setExternalPose` / `poseVersion` **[merge]**, `DrawResources`.
- Produces:

```cpp
// Jitter.h: Halton (2, 3), index 1..n, minus 0.5. No random numbers, no clock.
std::array<float, 2> jitterOffset(uint32_t frameIndex, uint32_t sequenceLength);
uint32_t jitterLength(uint32_t samples, FgSize render, FgSize output); // samples * (output / render)^2, rounded up
void applyJitter(std::array<float, 16>& proj, std::array<float, 2> pixels, FgSize render);

// Velocity.h
struct MotionFrame {
    std::array<float, 16> viewProj, prevViewProj; // both unjittered
    std::array<float, 2> jitterPixels;
    bool reset = false;
};
class VelocityPass {
public:
    static Result<std::unique_ptr<VelocityPass>> create(rhi::IDevice&, const std::filesystem::path& shaderDir);
    // Called from ModelRenderer::update() before the current pose is overwritten.
    Result<void> keepPrevious(uint32_t draw, const ObjectCB& object, std::span<const float> joints,
                              std::span<const float> weights, rhi::BufferHandle cpuVertices);
    void resetHistory();
    // Camera motion for every pixel, then every draw that moved since the previous frame.
    Result<FgTexture> addPasses(FrameGraph&, FgTexture depth, const MotionFrame&, std::span<const DrawItem> opaque);
    uint32_t lastMovedDraws() const;
};
// ModelRenderer
void resetHistory();              // camera cut, setTime jump, rebuild, resize, scene switch
uint64_t historyFrame() const;    // frames since the last reset; selects the jitter
// Linear scene colour before the first BLEND, transmissive or splat draw (a copy, only made when such draws exist and
// somebody asks for it): the input of the reactive pass. Null otherwise.
FgTexture opaqueColor() const;
```

- `Renderer::resetTemporalHistory()` is a public, additive facade call for a host that cuts its camera. The renderer resets by itself on: scene instance change, rebuild, resize of the output, change of `r.ScreenPercentage` or `r.TAA.*`, a time step below 0 or above 0.25 s, and a layer or variant change.
- `headless --frames <n>` renders n frames, with time advancing 1/60 s per frame when `--time-step 0.0166667` is given (default 0: a still scene), and writes the last one. Both options also exist as case keys of `run_golden.py`.
- **Object motion.** `velocity.hlsl` takes the current and the previous world, joints and weights. Axes: `TIER` {1, 2} × `FG_SKIN` × `FG_MORPH`; T0 has no velocity pass. The depth test is LessEqual against the scene depth, with the vertex moved toward the viewer by 1e-6 · w so equal surfaces pass. MASK materials discard as in `shadow.hlsl`. Only draws whose world, joints, weights or CPU vertices changed between the two frames are drawn.
- Previous data: one storage buffer pair per moving draw, swapped at `update()`. A frame without an update has previous = current. BLEND, transmissive draws and splats write no motion (they are covered by the reactive mask of Task 5).
- `opaqueColor()` splits the main pass before the first transparent draw. Without a request for it (pins, T0) the pass is not split and the commands are those of Task 2.
- Shadows, clusters, culling, `pick` and `pixelRay` use unjittered matrices.

- [ ] **Step 1: Write the failing tests.**
  - `test_jitter.cpp`: the first eight offsets equal the literal Halton values; mean of a full sequence within 0.07 px of 0; the same index gives the same offset; `applyJitter` moves a projected point by exactly the pixel offset (perspective and orthographic).
  - `test_velocity.cpp`, on every backend, reads the motion texture back. Expected value from a CPU projection of the same vertex, tolerance 0.05 px at 256 x 256:
    static scene and camera = 0; camera pan (background and geometry); node animation; `SimpleSkin`; `SimpleMorph`; a skinned **and** morphed asset; `r.Deform.ForceCpu=1`; pose layers; an F16 graph that moves a node; a node that becomes visible (no history, motion 0 and `reset` false);
  - first frame, after `resetHistory()` and after a rebuild: all zero and `reset` true; two `renderFrame` calls at one time give zero motion on the second;
  - `opaqueColor()` is null without transparent draws and otherwise equals the frame rendered without them;
  - `lastMovedDraws()` = 0 for a static scene and equals the number of moved draws in `fox-x10`.
- [ ] **Step 2: Run** `-R "unit.renderer.(jitter|velocity)"`: fails to build.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run the checks.** The suites, validation 0, ASan on both suites, byte-identity phases (the pass must not run with the pins), `test_settings_churn`. Record the CPU cost of `keepPrevious` for fox-x10.
- [ ] **Step 5: Commit** `feat(renderer): deterministic jitter, motion vectors for animated geometry`.

**Batch B review**, then C and D may start in two lanes.

## Batch C: temporal and post effects (lane 1)

### Task 5: TAA, FXAA fallback, reactive mask

**Files:**
- Create: `engine/renderer/Taa.{h,cpp}`, `shaders/post/taa.hlsl`, `shaders/post/fxaa.hlsl`, `shaders/post/reactive.hlsl`, their `permutations.json` files, `tests/unit/renderer/test_taa.cpp`
- Modify: `engine/renderer/PostChain.{h,cpp}`, `engine/renderer/RenderSettings.cpp`, `engine/renderer/CapabilityTable.cpp`, `engine/settings/Scalability.cpp` (help text), `tests/unit/renderer/test_capabilities.cpp`, `shaders/library.json`, `tests/golden/f08/cases.json`

**Interfaces:**
- Consumes: `UpscalerInputs` with motion (Task 4), `PostChain::addPasses`.
- Produces:

```cpp
class TaaPass {
public:
    static Result<std::unique_ptr<TaaPass>> create(rhi::IDevice&, const std::filesystem::path& shaderDir);
    // Returns the resolved colour (render size, linear). Owns two RGBA16_FLOAT history textures.
    Result<FgTexture> addPass(FrameGraph&, const UpscalerInputs&, float historyWeight);
    void releaseHistory(); // r.TAA.Enable = 0 frees the memory
};
// Difference between the colour before and after the transparent draws, R8_UNORM.
FgTexture addReactivePass(FrameGraph&, FgTexture opaqueColor, FgTexture finalColor);
```

- TAA rules: take the motion of the nearest depth in a 3x3 neighbourhood; history with a 5-tap Catmull-Rom filter; clip it to the mean ± 1.25 σ of the 3x3 neighbourhood in YCoCg; blend in `c / (1 + luma)` space; weight `r.TAA.HistoryWeight * (1 - reactive)`, 0 outside the screen or after a reset. No sharpening.
- The reactive pass runs only when BLEND, transmissive or splat draws exist. Its input is `ModelRenderer::opaqueColor()` (Task 4), so this task does not touch `Passes.cpp`.
- TAA resolves at render size, the upscale of Task 3 follows. Temporal upscaling belongs to F9.
- FXAA is an own implementation of the published algorithm (luma edge search on the tonemapped image). It runs only where TAA is a FALLBACK (T0), never next to TAA.

- [ ] **Step 1: Write the failing tests** (`test_taa.cpp`, golden cases):
  - 32 frames of a still scene: frame 32 and frame 40 differ by ≤ 1/255; two runs are byte-identical; `--frames 32` after an earlier scene equals a fresh process;
  - against a 64-sample average of jittered frames (rendered in the test with `r.HDR.Force=1`): mean FLIP of frame 32 is lower than that of the frame without TAA;
  - **ghosting:** a bright box moving 8 px per frame over a dark floor: pixels uncovered two or more frames ago are within 3/255 of a frame without history. The same for a moving skinned asset and for a moving BLEND quad (reactive mask);
  - after `resetHistory()` the next frame equals the first frame of a new process;
  - `r.TAA.Enable=0` allocates no history; toggling it 20 times leaks nothing;
  - T0: the row is FALLBACK with the reason of Global Constraints, FXAA changes an edge pixel and leaves a flat area byte-identical.
- [ ] **Step 2: Run** `-R unit.renderer.taa`: fails to build.
- [ ] **Step 3: Implement.** Row "TAA": T1 / T2 ON. Repeat the `--no-pins` run of Task 1: the f05 default case now differs, which shows the pins work.
- [ ] **Step 4: Run the checks.** Goldens `taa.<scene>.n16` (16 frames, fixed step): DamagedHelmet, fox-x10 animated, a BLEND scene, MeshInSplats, at 100 % and 71 %, on three backends; `fxaa.*` on FL10_0. Hashes twice identical. This is the spec's F8 gate item "TAA golden (deterministic jitter)". Byte-identity phases, validation 0.
- [ ] **Step 5: Commit** `feat(renderer): TAA with reactive mask, FXAA fallback at T0`.

### Task 6: Bloom

**Files:**
- Create: `engine/renderer/Bloom.{h,cpp}`, `shaders/post/bloom_down.hlsl`, `shaders/post/bloom_up.hlsl`, their `permutations.json` files, `tests/unit/renderer/test_bloom.cpp`
- Modify: `engine/renderer/PostChain.{h,cpp}`, `shaders/post/tonemap_pass.hlsl`, `engine/renderer/RenderSettings.cpp`, `engine/renderer/CapabilityTable.cpp`, `engine/settings/Scalability.cpp` (help text), `tests/unit/renderer/test_capabilities.cpp`, `shaders/library.json`, `tests/golden/f08/cases.json`

**Interfaces:**
- Produces:

```cpp
struct BloomPlan { uint32_t levels; bool karis; }; // quality 1: 3 levels, 2: 5, 3: 6; 0 levels when the image is too small
BloomPlan bloomPlan(uint32_t quality, FgSize output);
// Adds the chain; returns the half-size bloom texture, or a null texture for 0 levels.
class BloomPass {
public:
    static Result<std::unique_ptr<BloomPass>> create(rhi::IDevice&, const std::filesystem::path& shaderDir);
    Result<FgTexture> addPasses(FrameGraph&, FgTexture linearColor, const BloomPlan&);
};
```

- Method: 13-tap downsample and 3x3 tent upsample in RGBA16_FLOAT, starting at half size, first step weighted by `1 / (1 + luma)` against fireflies. No threshold. The tonemap pass computes `lerp(color, bloom, r.Bloom.Intensity)`, so energy is kept. Splats are part of the input (they are bright only up to the display white of the inverse tonemap).

- [ ] **Step 1: Write the failing tests:** a constant image stays constant (≤ 1/255); a single bright pixel spreads symmetrically and the sum of the linear image changes by ≤ 2 %; `bloomPlan` for 1x1, 3x3 and 2560x1440 never makes an empty level; quality 0 records no pass; quality 3 costs exactly 1 + 11 passes at 1440p (downsamples, upsamples); NaN and Inf in the input do not spread (they are clamped to 0 and 65504).
- [ ] **Step 2: Run** `-R unit.renderer.bloom`: fails to build.
- [ ] **Step 3: Implement.** Row "bloom": ON at all tiers, T0 limited to quality 1 ("quality 1: T0 budget").
- [ ] **Step 4: Run the checks.** Goldens `bloom.q1 / q3` for an emissive asset, three backends and FL10_0. Byte-identity phases, validation 0. Measure TAA, bloom, tonemap by switching them one by one on `reference-high` (gpu_frame_ms) and write the table into the worklist row.
- [ ] **Step 5: Commit** `feat(renderer): bloom pass`.

**Batch C review.**

## Batch D: geometry and lights (lane 2, parallel to C)

### Task 7: Hardware instancing

**Files:**
- Create: `engine/renderer/InstanceBatches.{h,cpp}`, `tests/unit/renderer/test_instancing.cpp`, `tests/assets/f08/instances_grid.gltf`, `scripts/make_f08_assets.py`
- Modify: `engine/renderer/Permutation.{h,cpp}`, `engine/renderer/Passes.{h,cpp}`, `engine/renderer/DrawList.{h,cpp}`, `engine/renderer/CapabilityTable.cpp`, `shaders/common/bindings.hlsli`, `shaders/common/vertex.hlsli`, `shaders/pbr/pbr.hlsl` (`VSMain` only), `shaders/pbr/permutations.json`, `shaders/shadow/shadow.hlsl`, `shaders/shadow/permutations.json`, `scripts/compile_shaders.py` (`KEY_NAMES`), `tests/unit/renderer/test_permutation.cpp`, `test_binding_budget.cpp`, `test_capabilities.cpp`, spec §6.2 row, `include/engine/Scene.h` (comment)

**Interfaces:**
- Produces:

```cpp
enum FeatureGroup : uint8_t { /* existing bits 1..16 */ FG_INSTANCED = 32 };
using BatchKeyFn = std::function<uint64_t(const DrawItem&)>; // equal keys may share one draw
struct InstanceBatch {
    uint32_t firstDraw;     // DrawItem that supplies material, geometry and pipeline state
    uint32_t firstInstance; // index into the instance buffer
    uint32_t count;
};
// Consecutive opaque / MASK draws with the same primitive, material, front face, permutation and light set.
std::vector<InstanceBatch> buildInstanceBatches(std::span<const DrawItem> draws, const BatchKeyFn& key);
```

- HLSL, only with `FG_INSTANCED`: `StructuredBuffer<float4x4> instanceMatrices : register(t5, space3)` with `[2 * i]` = world and `[2 * i + 1]` = normal matrix (the `ObjectCB` values, so the arithmetic is the same), and `cbuffer Instance : register(b6, space3) { uint4 instanceInfo; }` with x = first instance. The index is `instanceInfo.x + SV_InstanceID`; `firstInstance` of the draw stays 0, because Vulkan adds it to `SV_InstanceID` and D3D does not.
- Key suffix `_INST<n>`, `FG_INSTANCED` excluded with `FG_SKIN` and at T0. Old key names keep their form with `_INST0`; pack and test names change accordingly. Totals: pbr spirv 30, dxbc 50, dxil 30; shadow spirv 6, dxbc 10, dxil 6.
- A batch has one light set. In the forward path objects may select different lights, so the set is part of the key; with clustered lighting (Task 8) all draws share one.
- BLEND and transmissive instances stay single draws, because their order matters. A group of one instance uses the old key.
- `SceneInfo::drawCount` still counts each instance (documented as "node-primitive instances"); `FrameStats::drawCalls` falls. No facade break.
- Instances under an animated node are drawn one by one in the velocity pass.

- [ ] **Step 1: Write the failing tests:** batches split by front face (mirrored instance), light set and material; `SimpleInstancing`: `drawCalls` falls from 125 + n to 1 + n on T1 / T2, stays on FL10_0 with the reason; `r.Instancing.Enable=0` against 1: byte-identical image on each backend, else ≤ 1/255 with the case listed as evidence; an animated instanced node; `KHR_node_visibility` on an instanced node; every key fits `test_binding_budget`; dxbc ≤ 64 keys; 10,000 instances with validation: 0 messages.
- [ ] **Step 2: Run** `-R "unit.renderer.(instancing|permutation|binding_budget)"`: fails.
- [ ] **Step 3: Implement.** First check that the DXBC and SPIR-V blobs of the `_INST0` keys equal those before the change (this holds for this task only, later tasks edit the shaders).
- [ ] **Step 4: Run the checks.** Byte-identity phases on all backends including `SimpleInstancing` in f06 and f07; new goldens `inst.grid.*`; validation 0. Record CPU record time and frame time of 10,000 instances, on and off.
- [ ] **Step 5: Commit** `feat(renderer): hardware instancing for EXT_mesh_gpu_instancing`.

### Task 8: Clustered lighting, merged shadow casters

**Files:**
- Create: `engine/renderer/Clusters.{h,cpp}`, `shaders/shadow/shadow_merged.hlsl`, `shaders/shadow/shadow_merged.permutations.json`, `tests/unit/renderer/test_clusters.cpp`, `tests/assets/f08/lights_512.gltf`
- Modify: `engine/renderer/Lights.{h,cpp}`, `engine/renderer/Passes.{h,cpp}`, `engine/renderer/Shadows.{h,cpp}`, `shaders/pbr/lights.hlsli`, `shaders/common/bindings.hlsli`, `engine/renderer/CapabilityTable.cpp`, `engine/settings/Scalability.cpp` (help text), `engine/renderer/RenderSettings.cpp`, `scripts/make_f08_assets.py`, `scripts/bench_scenes.json`, `shaders/library.json`, tests as in Task 7

**Interfaces:**
- Produces:

```cpp
inline constexpr uint32_t kClusterX = 16, kClusterY = 9, kClusterZ = 24, kMaxClusteredLights = 1024;
struct ClusterView { std::array<float, 16> view, proj; float znear, zfar; FgSize renderSize; };
struct ClusterGrid {
    std::vector<std::array<uint32_t, 2>> cells; // offset, count
    std::vector<uint32_t> indices;              // light indices, ascending inside a cell
    uint32_t droppedLights = 0;                 // over perCell in some cell
};
// Conservative: a light is in every cell its sphere touches; range <= 0 and directional lights are in all cells.
void buildClusters(const ClusterView&, std::span<const SceneLight>, uint32_t perCell, ClusterGrid& out);

struct MergedCasters { rhi::BufferHandle vertices, indices; std::vector<uint32_t> firstIndex, indexCount; };
```

- HLSL, `#if TIER >= 1`, a uniform branch on `featureFlags.x` bit 2: `clusterLights` (t7), `clusterCells` (t8), `clusterIndices` (t10), all in space1 as structured buffers (as built: t6 of space1 is `shadowAtlasOpaque` since phase f06n, and t9 stays free for the SSAO texture of Task 10; confirmed by the plan owner 2026-12-26). `MergedCasters` as built also has the fields `matrices`, `worlds`, `source` and `bytes` (`engine/renderer/Shadows.h`; confirmed by the plan owner 2026-12-26). The light loop body is one function used by both arms.
- Meaning of `r.Lighting.MaxLights` with clusters: the most lights per *cell* (brightest first, as `selectLights`), so the levels keep their cost. Lights beyond 1024 are dropped with one warning. `r.Lighting.Clustered=0` keeps the per-object selection.
- Lights in a cell keep ascending order, so the sum runs in the same order as in the forward loop.
- **Merged casters.** All static, opaque, unskinned, unmorphed caster primitives of the scene go into one vertex buffer (object-space position + caster index) and one index buffer. The vertex shader reads the caster's world matrix from a storage buffer and multiplies as `shadow.hlsl` does. Per tile the renderer draws the casters inside it as ranges; neighbouring ranges join. MASK, skinned, morphed and animated casters keep their draws. T0 keeps today's path. Memory is recorded in the row; a scene with more than 4 M caster indices keeps single draws.

- [ ] **Step 1: Write the failing tests** (`test_clusters.cpp`):
  - for 1000 pseudo-random points and lights (fixed seed) no light that reaches a point is missing from its cell; perspective and orthographic cameras; a light behind the camera, one that contains the camera, range 0;
  - `perCell` keeps the brightest and counts the dropped;
  - forward against clustered with ≤ 64 lights: image difference ≤ 1/255, on T1 and T2, with point shadows, spots and an added light that is switched off;
  - 512 lights: clustered renders all (probe under light 400), forward drops them;
  - jittered and unjittered camera give the same grid;
  - merged casters: shadow atlas read back is byte-equal with `r.Shadow.MergeCasters` 0 and 1 on Sponza; `shadowDraws` falls from 2307 to at most half on the first frame (casters are stored in Morton order, so ranges join); the cache of `test_shadow_cache.cpp` still works; a caster that starts to animate leaves the merged set.
- [ ] **Step 2: Run** `-R "unit.renderer.(clusters|shadow)"`: fails.
- [ ] **Step 3: Implement**, clusters first, then casters. Rows "clustered lighting": T1 / T2 ON.
- [ ] **Step 4: Run the checks.** Byte-identity phases on all backends: this task changes the light loop, so follow the three-step rule of Global Constraints if a hash changes. Shadow atlas not byte-equal: pin `r.Shadow.MergeCasters=0` for the old phases with the evidence, difference ≤ 1/255. Goldens `cluster.512.*`. New bench scenes: `sponza-nocache` (`argsB`: merged on; both: `r.Shadow.Cache=0`) and `lights-512`. Targets: Sponza with cold shadows at least 30 % faster on Vulkan with validation than f8start; level 3 of the reference scene faster than 15.5 / 19.4 ms. A missed target gets a measured cause in the row, it is not the gate.
- [ ] **Step 5: Commit** `feat(renderer): clustered lighting up to 1024 lights, merged shadow casters`.

**Batch D review**, then merge C and D as the table above says; after the merge run the full `ctest`, all golden phases and a `reference-high` pass once.

## Batch E: ambient light

### Task 9: SH irradiance and EXT_lights_image_based

**Files:**
- Create: `engine/asset/ImageBasedLights.cpp`, `engine/renderer/IblSh.{h,cpp}`, `scripts/f08_ibl_model.py`, `tests/unit/renderer/test_ibl_sh.cpp`, `tests/unit/asset/test_image_based_lights.cpp`, `tests/assets/f08/ibl_bad/*.gltf`
- Modify: `engine/asset/ModelData.h`, `engine/asset/Internal.h`, `engine/asset/GltfLoader.cpp`, `engine/asset/Extensions.cpp`, `engine/renderer/Ibl.{h,cpp}`, `engine/renderer/Passes.{h,cpp}`, `engine/renderer/RenderSettings.cpp`, `engine/renderer/CapabilityTable.cpp`, `shaders/pbr/pbr.hlsl` (diffuse IBL function), `shaders/common/bindings.hlsli` (comment), `scripts/gen_extension_list.py`, `scripts/gen_material_subset.py`, their tests, `tests/unit/asset/test_loader.cpp`, `test_conformance.cpp`, `docs/gltf-extensions.md`, spec §6.2 / §7.2

**Interfaces:**
- Produces:

```cpp
// asset/ModelData.h
struct ImageBasedLight {
    std::string name;
    float intensity = 1.0f;
    std::array<float, 4> rotation{0, 0, 0, 1};
    std::array<Vec3, 9> irradiance{};
    uint32_t specularSize = 0;                   // mip 0 edge
    std::vector<std::array<int, 6>> specular;    // image index per mip and face (+X -X +Y -Y +Z -Z)
};
// ModelData: std::vector<ImageBasedLight> imageBasedLights; scene: int imageBasedLight = -1;

// renderer/IblSh.h
using ShIrradiance = std::array<std::array<float, 4>, 9>;  // evaluates directly to irradiance / pi
ShIrradiance projectIrradiance(uint32_t size, std::span<const float> faces); // l <= 2, texel solid angles, cosine lobe applied
Result<ShIrradiance> irradianceOf(const std::filesystem::path& hdr, uint32_t size); // through a cube, cached per process
std::array<float, 3> evaluateIrradiance(const ShIrradiance&, std::array<float, 3> n); // the CPU twin of the HLSL
```

- `faces` = 6 · size · size RGBA32F texels, +X -X +Y -Y +Z -Z, the layout of `ibl::Cube::levels`. (Accepted as built, 2026-12-27; the plan had a type `CpuCube`.)
- HLSL: `diffuseIrradiance(n)` with a uniform branch on `featureFlags.x` bit 0; the other arm is the old cube sample, unchanged. Available at every tier (no texture, no sampler).
- Loader errors as in the other extensions: a light index out of range, not 9 x 3 coefficients, a mip without 6 faces, a non-square or wrongly sized image, a non-finite number: exit 2 when the extension is required, otherwise a warning and no asset light. `Extensions.cpp`: Supported, "F8".
- With `r.IBL.AssetLight=1` and a scene light, the asset's light replaces `r.IBL.Environment` for lighting and background. `intensity` multiplies `r.IBL.Intensity`, `rotation` replaces `r.IBL.Rotation`. The specular cube goes to `GpuIbl::specular` with its own mip count; sheen (Charlie) is prefiltered from mip 0. Diffuse always uses the coefficients.
- Reference mode forces `r.IBL.AssetLight=0`, because the reference renderer ignores the extension.

- [ ] **Step 1: Measure the open format questions first** with `scripts/f08_ibl_model.py` on `EnvironmentTest/glTF-IBL`: decode mip 0 with rgb linear and with rgb sRGB, each divided by alpha; with and without the vertical flip the README asks for; project to SH and compare with `irradianceCoefficients`, with and without 1/π. Exactly one combination must fit clearly best (relative error ≤ 5 % and at least 4 times better than the next). Write the numbers into the worklist row. If none fits, stop and ask the plan owner; do not guess.

  **Result (2026-12-26): none fits. Question to the plan owner.** `python scripts/f08_ibl_model.py`, mip 0 of
  `EnvironmentTest/glTF-IBL`, relative error against the nine coefficients. "Mirror" is about the usual cube layout; the
  PNGs have no `gAMA`, `sRGB` or `iCCP` chunk.

  | Decode, scale | mirror none | horizontal | vertical |
  |---|---|---|---|
  | linear(rgb) / a, E / π | 0.685 | 0.703 | **0.558** (best) |
  | rgb / a, E / π | 0.778 | 0.788 | 0.692 |
  | linear(rgb) / a, E | 1.558 | 1.578 | 1.467 |
  | rgb / a, E | 2.616 | 2.624 | 2.563 |

  The rule asks for at most 0.05. So the file differs from the listed readings in more than the two points the plan names.
  Outside the list, tried after these numbers were known: with the vertical mirror, coefficients = 2 · K · A · L (K = the
  constants of the harmonics, A = the cosine lobe) and rgb decoded from sRGB twice, the error is 0.033 to 0.063 at mip 0 and
  0.003 to 0.008 at mip 2, depending on whether alpha divides before or after the second decode (at mip 0 the two such rows
  have 0.0627 and 0.0340, so the 4 x margin fails too). The factor 2 has no derivation and the form was chosen with the data in view:
  a hint about this file, not a rule of the extension. Babylon.js 8.0.0, the implementation the README names, decodes
  linear(rgb) / a once, takes the coefficients as irradiance (E, K applied by the shader), and divides by π; that is the row
  with 1.467, so in Babylon.js the diffuse and the specular part of this file do not belong to one environment.
  The vertical mirror is safe: face borders are continuous only with it (or an equivalent axis swap), and it has the least
  error with every decode.

  Which convention shall the engine use?
  - **A: as the README and Babylon.js.** linear(rgb) / a, irradiance = Σ coefficient · K · P(n). Interoperable by the only
    known implementation; the parts of the sample do not match each other.
  - **B: as measured on this file.** Two sRGB decodes, coefficients / 2 without K. Self-consistent for this exporter, but
    fitted to one file, and probes from the same model would prove nothing.
  - **C: read and check only** (what the code does now): the registry keeps "from F8", the renderer ignores the light, and
    the phase ends with the extension OFF.

  **ANSWERED (plan owner, 2026-12-27): A.** Checked in the sources, not taken from memory:
  - The README of the extension calls the coefficients irradiance and says that rgb is divided by alpha. It gives no colour
    space of rgb, no basis constants, no 1/π, no order and no axes. So A follows Babylon.js where the README is silent.
  - Babylon.js 8.0.0: `fromRGBD` decodes sRGB once and then divides by alpha (its default is pow 2.2; use the exact sRGB
    curve, as everywhere in this engine). The loader divides the coefficients by π and applies no cosine lobe; the shader
    path `SPHERICAL_HARMONICS` gets them times K (`preScaleForRendering`, bound in `pbrBaseMaterial.ts`).
  - So diffuse = Σ coefficient · K · P(n) / π, with the order l00, l1-1, l10, l11, l2-2, l2-1, l20, l21, l22.
  - **Signs and axes:** K is positive for all nine, and the cube is read with the vertical mirror. Babylon.js has a minus at
    l1-1, l11, l2-1 and l21, which belongs to its own axis conventions; do not copy it. Measured without regard to scale on the sample
    (mip 2, coefficients K-weighted, two decodes): 0.006 with positive signs and the vertical mirror, 0.99 with Babylon's
    signs. Every other mirror has at least 0.62.
  - **Handedness (Batch F review; answer A said nothing about it):** world direction d looks the cube, the background and the
    coefficients up at Mz · R(rotation) · d, Mz = z negated after the rotation. This is Babylon.js 8.0.0 in a right-handed
    scene, which answer A follows where the README is silent. Without Mz the environment is mirrored. Plan owner, 2026-12-28:
    Q3 below = A, this rule. It changes the picture of `ibl.asset.EnvironmentTest` (4 hashes, 2 reference pictures), so it is on
    the branch `lane/f08-ibl-frame`, which is merged since the user approved that picture (2026-12-28).
  - Known limit, to be written into `docs/gltf-extensions.md` and the worklist row: in the sample the brightness of the diffuse and of the specular
    part do not match under A. The directions do.
  - `r.IBL.AssetLight` is on by default and 0 in reference mode. `EnvironmentTest` has the extension only in its `glTF-IBL`
    variant: when it leaves the exclusion list, no case may join or leave f03 or f06; the new cases go to f08. If a generator
    would add one to an old phase, keep the model out there with a new reason that names f08.
  - The 18 bad fixtures also run in a variant that requires the extension: exit code 2.

  Recommended was: A, with the RGBD texture and the coefficients each converted in one function, so another answer changes one
  place. Until the answer there was no `r.IBL.AssetLight`, no `ibl.asset.*` golden and no change of the registry.
- [ ] **Step 2: Write the failing tests:** SH of a constant cube, of a cosine lobe and of a single-axis gradient against closed forms (≤ 1e-3); CPU and shader evaluation equal ≤ 1e-3; SH against the irradiance cube for Cannon_Exterior (record the maximum error, expected below 10 %); every bad fixture; the asset light is chosen, turned off by the cvar and by reference mode; scene without the extension creates no new object; `r.IBL.DiffuseMode` switches without a rebuild of the scene. The "later phase" tests use a synthetic registry entry, because no real one is left.
- [ ] **Step 3: Implement.** Rows "IBL diffuse" (SH: ON) and `EXT_lights_image_based` (ON at all tiers). `EnvironmentTest` keeps its entry in the exclusion list of `gen_material_subset.py`, with its old reason, which names F8 (changed after the Batch F review: without the entry a file of f06 changes, and Task 14 Step 2 wants none to); both generators `--check` clean.
- [ ] **Step 4: Run the checks.** Goldens: `ibl.sh.*` (DamagedHelmet, SH) and `ibl.asset.*` (EnvironmentTest) on three backends and FL10_0. `ibl.asset` also against the Python model's probes (irradiance on the matte sphere, mirror sphere direction), ± 4/255, since no reference renderer supports the extension. Byte-identity phases, ASan on `unit.asset`, `unittest discover`.
- [ ] **Step 5: Commit** `feat(ibl): SH irradiance, EXT_lights_image_based`.

### Task 10: SSAO

**Files:**
- Create: `engine/renderer/Ssao.{h,cpp}`, `shaders/post/ssao.hlsl`, `shaders/post/ssao_blur.hlsl`, their `permutations.json` files, `tests/unit/renderer/test_ssao.cpp`
- Modify: `engine/renderer/Passes.{h,cpp}`, `shaders/pbr/pbr.hlsl` (the `ao` value), `shaders/common/bindings.hlsli`, `engine/renderer/RenderSettings.cpp`, `engine/renderer/CapabilityTable.cpp`, `shaders/library.json`, tests as before

**Interfaces:**
- Consumes: `FrameGraph`, shadow pipelines (`shadowPipeline(item)`) as the depth-only pipelines, `InstanceBatch` (Task 7).
- Produces:

```cpp
class SsaoPass {
public:
    static Result<std::unique_ptr<SsaoPass>> create(rhi::IDevice&, const std::filesystem::path& shaderDir);
    // Half-size AO from a depth prepass, blurred and upsampled to render size, R8_UNORM, 1 = open.
    // Accepted as built (2026-12-27): the size, and texture(), which bind groups of space 1 need before the graph runs.
    Result<FgTexture> addPasses(FrameGraph&, FgTexture prepassDepth, FgSize, const FrameParams&, float radius, float intensity);
    rhi::TextureHandle texture() const;
};
```

- The prepass draws opaque and MASK items with the camera's (jittered) matrix into a D32 texture of render size, with instancing. It is separate from the main depth: the main pass keeps its own clear and test, so equal-depth problems between two shaders cannot appear.
- AO: 8 samples with a fixed 4x4 rotation pattern by pixel position (no frame index, so it is deterministic and TAA smooths it), normals from depth, 4x4 depth-aware blur, depth-aware upsample.
- In `pbr.hlsl`, `#if TIER >= 1`: `if ((featureFlags.x & 2u) != 0u) ao = min(ao, ssaoTexture.SampleLevel(shadowSampler, input.position.xy * aoScale.xy, 0.0).r);` with `ssaoTexture : register(t9, space1)`; `aoScale` = 1 / render size is the last field of the `FrameCB` tail (Task 1). AO affects IBL only, as the glTF occlusion does. UNLIT, BLEND and the transmission copy do not read it.

- [ ] **Step 1: Write the failing tests:** a plane is ≥ 0.98 everywhere, also at the image border and at a grazing angle; a box on a plane darkens the contact line and not the area farther than the radius; the sky is 1; an unlit asset is unchanged; MASK holes do not occlude; two runs byte-identical; `r.AO.Mode=Material` records no prepass; render size 71 % works; FL10_0 falls back with the reason; `test_binding_budget` for every key.
- [ ] **Step 2: Run** `-R unit.renderer.ssao`: fails to build.
- [ ] **Step 3: Implement.** Row "ambient occlusion": T1 / T2 ON.
- [ ] **Step 4: Run the checks.** Goldens `ssao.sponza`, `ssao.box`, three backends. Byte-identity phases on all backends (pbr PS changed). Cost at level 3 on `reference-high` with `r.AO.Mode` 0 / 1.
- [ ] **Step 5: Commit** `feat(renderer): SSAO`.

**Batch E review.**

## Batch F: remaining handoffs

### Task 11: Splats in the transmission copy

**Files:**
- Modify: `engine/renderer/Splats.{h,cpp}`, `engine/renderer/Transmission.{h,cpp}`, `engine/renderer/Passes.cpp`, `engine/renderer/CapabilityTable.cpp` (splat row detail), `engine/renderer/RenderSettings.cpp`, `shaders/splat/composite.hlsl`, `tests/unit/renderer/test_splats.cpp`, `test_transmission.cpp`, `scripts/make_f08_assets.py`, `tests/golden/f08/cases.json`

**Interfaces:**
- Consumes: `inverseToneMapOutput` (Task 3), `SplatRenderer::runs()`.
- Produced (as built; the plan had `recordIntoCopy` without `layer` and `output`, and nothing else; accepted by the plan owner on 2026-12-28, Q4 below):

```cpp
// Splats.h
Result<void> SplatRenderer::prepare(const SplatCamera&, std::span<const DrawItem> blend, FgSize copySize = {});
FgTexture SplatRenderer::createLayer(FrameGraph&, FgSize size) const;
Result<void> SplatRenderer::recordIntoCopy(FgContext&, const Run&, FgTexture copy, FgTexture copyDepth, FgTexture layer, FgSize size,
                                           const Output& output); // the output of the main pass

// Transmission.h
Result<FgTexture> TransmissionPass::addPasses(FrameGraph&, const std::array<float, 4>& clear, const std::array<FgTexture, 2>& shadowAtlases,
                                              FgExecute drawScene, const std::function<void(FgTexture target, FgTexture depth)>& more = {});
void TransmissionPass::markRecorded(); // by the last pass of `more`
```

- `shaders/splat/composite.hlsl` and `test_transmission.cpp` did not change: modes 3 to 5 of the shader already invert the tonemap, and
  the tests are in `test_splats.cpp`.

- The copy holds linear colour, so the splats go through the same inverse tonemap as in the HDR path. All runs are drawn, in order, behind the opaque depth of the copy. Splats are projected at the copy's size; the sort result of `prepare` is reused (same camera).
- The copy is RGBA8_UNORM: a splat brighter than 1 after the inverse tonemap clips there. This limit exists for every bright surface today and is noted in the row.
- Reference mode forces 0: Sample-Viewer 1.2.0 shows no splats through glass.

- [ ] **Step 1: Write the failing tests:** a red splat cloud behind a glass pane is red through the pane (probe) with the cvar on and absent with it off; splats in front of the pane do not appear in the copy twice; opaque geometry between cloud and pane hides it; roughness blurs it (mip levels); a scene with splats and no transmissive draw records the same commands as before; CPU path (T0) and GPU path differ by ≤ 0.005 FLIP.
- [ ] **Step 2: Run** `-R "unit.renderer.(splats|transmission)"`: the new cases fail.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run the checks.** Golden `splat.glass.*` on three backends and FL10_0. f06 and f06b identical (no asset there has both; if one has, pin the cvar with evidence). Validation 0.
- [ ] **Step 5: Commit** `feat(renderer): splats visible through transmission`.
- **Open item (plan owner, 2026-12-28):** the frame time of splats through transmission (`tests/assets/f08/splat_glass.gltf`,
  `r.Transmission.Splats` 0 / 1, bench lock) is measured with the long measurements at the end of all work, not before; see
  "Standing notes" of the worklist.

### Task 12: `instantiate` time, d3d12 outliers

**Files:**
- Modify (after measuring): `engine/renderer/RendererAssets.cpp` **[merge]**, `engine/renderer/GpuModel.cpp`, `engine/renderer/TextureUpload.cpp`, `engine/renderer/Ibl.cpp`, `include/engine/Scene.h` (`InstantiateStats`), `apps/headless/main.cpp`, `scripts/bench_instantiate.py` (new), files of the d3d12 cause

**Interfaces:**
- Produces: `struct InstantiateStats { double iblMs, textureMs, geometryMs, pipelineMs, otherMs; };` and `const InstantiateStats& Renderer::instantiateStats() const` (additive facade); headless prints `instantiate_ms=<f> ibl=<f> textures=<f> geometry=<f> pipelines=<f>`.

- [ ] **Step 1: Write the failing test:** the five parts are ≥ 0 and their sum is within 5 % of the measured call; headless prints the line.
- [ ] **Step 2: Measure** ABeautifulGame, Sponza and DamagedHelmet, Release, three backends, under the bench lock, three runs each. Write the split into the row.
- [ ] **Step 3: Remove the largest part.** Candidates, to be chosen by the numbers: reuse one IBL result per environment across scenes (`frameResources_` map), one submit for many uploads in place of one wait per texture, mip generation in batches, pipelines created on worker threads. Target: ABeautifulGame ≤ 50 % of today's time on each backend, image byte-identical. If the largest part cannot be halved, record why and keep what helps.
- [ ] **Step 4: d3d12 outliers.** For every scene Task 1 Step 0 listed: find the cause by elimination (features off one by one, upload heap placement, descriptor and barrier counts), fix it if the fix stays inside `engine/rhi/d3d12`. Target ≤ 1.25 × the slower other backend; otherwise the cause goes into the row as an open item. Without a listed scene this step is "nothing listed".
- [ ] **Step 5: Checks and commit.** `unit.renderer.async`, `-R unit.renderer`, byte-identity phases, validation 0. Commit `perf(renderer): shorter instantiate, measured stages`.

**Batch F review.**

## Batch G: levels, viewer, gate

### Task 13: Scalability levels, viewer, documents

**Split (plan owner, 2026-12-27): Task 13 runs as 13a and 13b.** Task 13a starts at once on the branch `f08-viewer` (tree `C:\tmp\eng-f08`), parallel to Batch F on `f08-ambient`. Task 13b follows after Batch F, on the merged branch.

- **13a:** `viewer --compare` with `--compare-out` (`apps/viewer/Compare.{h,cpp}` and its tests), the viewer panels (post effects, graph statistics, render size), `docs/frame-graph.md`. The panels show the current cvar values and change no default. 13a edits only `apps/viewer/*`, `tests/viewer/*` and the new document. If the facade lacks something that a panel needs, 13a leaves it out and names it as an open point for 13b.
- **13b:** everything else of Task 13: scalability rows, registered defaults and help texts, `docs/scalability.md`, the spec corrections, `Transmission.h`, facade changelog and version, `sg.<n>` goldens, bench tables, worklist rows. It needs the user's decision about TAA.
- **13b, plan owner, 2026-12-28.** Tasks 9, 11, 12 and 13a are merged. The user moved every long frame-time measurement to the end of all work: 13b writes the tables of `docs/scalability.md` without numbers ("NOT MEASURED, end of all work") and runs no bench. It first closes the small findings, as one commit:
  1. 13a: `Compare.h` in `GOLDEN_TOOLS` of `test_facade_includes.py`; a test of exit 3 for a backend that is in the build but not on this machine; the number of culled passes in `FrameStats`; the lock note; one run of `drive_debug_ui.py`.
  2. Task 12: a test that fails when `D3D12CommandList::dispatch` no longer marks the root arguments as stale (a counter for tests is allowed); a file name of its own per process in `test_async_load.cpp`; the comment of `FrameStats` in `Scene.h` back above that struct; the third open item in the status column of row f08.t12.
  3. Row f08.t11: say how the sha256 values of the Release renders were compared (`run_golden.py` compares hashes of Debug renders only). The reviewer's Debug runs compared every hash.
- **Time limits under load.** `unit.renderer.scene_ext.d3d12` (1741 s) and `velocity.d3d12` miss their ctest limit when other lanes fill the CPU and pass alone. The limits stay; a gate run on the loaded machine uses `ENG_TEST_TIMEOUT_SCALE=2` in its build directory and says so.
- **EnvironmentTest.** The mirrored environment of `EXT_lights_image_based` is fixed on `lane/f08-ibl-frame`. It changes 4 hashes and 2 references; the user approved them on 2026-12-28, and the plan owner merges the branch after Task 13b.
- **ANSWERED (c) by the user on 2026-12-29: the bound of `sg.<0..4>.vulkan` stays 0.01, and vulkan gets references of its own for these five cases (`ref/f08/sg.<n>.vulkan.png`, renders with the recorded hashes); 0.02 was not approved. All hashes, the other references and the bound 0.02 of the pairs `sg.<n>.vulkan_vs_d3d11` stay. The question was:** The references are d3d12 renders; the own-golden bound is 0.01, d3d12 against vulkan is 0.02 (Global Constraints). The five vulkan cases are at 0.0155, 0.0125, 0.0142, 0.0123 and 0.0122, so they FAIL and `run_golden.py --phase f08` ends with exit 1; the pairs against d3d11 and d3d12 pass at 0.02, d3d11 passes at 0.01 (at most 0.0005). It is anisotropic filtering, not F8 (both backends ask for the same sampler, linear and 8x; `f05/sg_cases.json` already has 0.02 for `sg.all.<n>.vulkan` with this cause: the NVIDIA drivers filter differently; d3d11 and d3d12 agree within 1 of 255): with the six pins, thus without any effect of F8, the same view is at 0.0113 to 0.0148 between vulkan and d3d12, and with `r.Texture.MaxAnisotropy=1` and all effects of F8 on it is at 0.000005 to 0.00035. Options: (a) 0.02 for these five cases, as accepted on 2026-12-27 for `ssao.sponza.vulkan` (same scene and camera); (b) `r.Texture.MaxAnisotropy=1` in the `sg.<n>` cases: 0.01 holds, but the renders no longer show the `TextureQuality` row, and their references and hashes are made again; (c) a vulkan reference of its own for vulkan, against the d3d12 rule. Nothing was raised.
- **13b accepted (plan owner, 2026-12-29) but for that bound;** the review at e0348df found no fault in the code, and CI run 52403332354 is green, 13 of 13 jobs. `unit.renderer.async.*` has run serially since 6b9e16b (its check of smooth frames depends on the load; the limit stays). The merge of `lane/f08-ibl-frame` is accepted too: review PASS at 66f788b, CI run 52478545009 green, 13 of 13 jobs. `r.Shadow.Filter=PCSS` stays registered with its warning and goes to the list "after all other work".

- 13a does not edit `docs/worklist.md`: its evidence goes into the commit messages and the final report, and the plan owner writes the row at the merge.

**Files:**
- Create: `apps/viewer/Compare.{h,cpp}`, `tests/viewer/*` cases for it, `docs/frame-graph.md`
- Modify: `Config/DefaultScalability.ini`, `engine/settings/Scalability.cpp` (registered defaults, help texts), `tests/unit/settings/test_scalability.cpp`, `docs/scalability.md`, `apps/viewer/{main,Panels}.cpp`, `apps/viewer/Session.*` **[merge]**, `engine/renderer/Transmission.h` (comment: MSAA in F11), spec §5.2, §6.2, §7.2, §8, §11, `docs/facade-changelog.md`, `docs/facade-api.txt` and `include/engine/Version.h` **[merge]**

**Interfaces:**
- Produces: `viewer --compare <backendA>,<backendB>` with `--compare-out <png>`: one window, both backends render the same scene, time and camera offscreen; the images are shown next to each other with the FLIP value and an optional difference view. Two `Renderer` objects live in one process; F7's teardown rules for a second D3D12 device apply **[merge]**. The interactive viewer keeps one backend as today.

- [ ] **Step 1: Write the failing tests:** `test_scalability.cpp`: the rows of Global Constraints and row 3 = registered defaults; no value change triggers a rebuild; the help texts no longer say "from F8" (`grep -rn "from F8" engine docs Config` gives no active status text). Viewer test: `--compare vulkan,d3d11 --compare-out` writes a PNG of twice the width and prints the FLIP value, exit 0; one unknown backend is exit 2, an unavailable one exit 3.
- [ ] **Step 2: Run** `-R "unit.settings|viewer.compare"`: fails.
- [ ] **Step 3: Implement.** Viewer panels: post effects (TAA, bloom, screen percentage, AO), graph statistics (passes, barriers, transient textures), render size. `docs/frame-graph.md`: how to add a pass, the rules of the graph, and what a new backend must provide (F10 to F13). The spec changes are the corrections listed under "Code and spec".
- [ ] **Step 4: Run the checks.** Goldens `sg.<n>` for the reference scene at every level with everything on, three backends, and level 1 on FL10_0; look at each image. `RM python scripts/bench_levels.py ...` for the tables of `docs/scalability.md` under the lock. `reference-high`: if the median is over 8.33 ms, find the dominant pass by switching features off and fix it; changing a row 2 value or the budget is a decision of the plan owner. `python scripts/facade_api.py --check`, all generators `--check`.
- [ ] **Step 5: Commit** `feat(settings): F8 levels, viewer --compare, frame graph guide`.

### Task 14: Phase gate, bench, worklist

**Files:** `docs/worklist.md`

- [ ] **Step 1: Prepare.** Push. Fresh origin clone at `C:\tmp\f08g` (final-gate rule of `CLAUDE.md`, deleted after the review): fetch tools and assets, configure, build Debug and Release, 0 warnings in our targets. Baselines in `C:\tmp\f8-baselines`.
- [ ] **Step 2: Gate groups.** Each group is one command through `scripts/run_medium.py --log build/gate/<group>.log --temp build/gate/<group>_temp -- <command>`, with its own output directory:

  | Group | Command | Pass |
  |---|---|---|
  | G1 | `ctest --test-dir build/win-msvc -C Debug -j 8 -LE slow -E viewer` | 0 failed, 0 skipped |
  | G2 | `ctest --test-dir build/win-msvc -C Debug -j 8 -L slow` | 0 failed, 0 skipped |
  | G3 | `ctest --test-dir build/win-msvc -C Debug -R viewer -LE slow` (alone on the desktop) | 0 failed, 0 skipped |
  | G4..G11 | `python scripts/run_golden.py --phase f02 \| f03 \| f04 \| f05 \| f06 \| f06b \| f06n \| f16 \| f08 --build-dir build/win-msvc --out-dir build/gate/<phase>` | exit 0; every hash compared; counts as recorded in Task 1; no pin besides the listed ones |
  | G12 | the d3d12 mirror (`run_golden.py --mirror d3d12` as F7 defines it) **[merge]** | exit 0 |
  | G13 | `python -m unittest discover tests` | OK |
  | G14 | `node --test tools/refgen/test/` | OK |
  | G15 | `python scripts/compile_shaders.py --library shaders/library.json --out build/gate/shaders` | 0 failed, recorded totals, msl PENDING-CI |
  | G16 | `python scripts/pack_shaders.py` on that output | ≤ 64 keys per shader and target; pbr 30 / 50 / 30 (spirv / dxbc / dxil) |
  | G17 | ASan build, `ctest --test-dir build/asan -C Debug -R "unit.asset\|unit.settings.ini\|unit.renderer.(frame_graph\|velocity\|taa\|clusters\|instancing)"` | 0 reports |
  | G18 | `make_f08_assets.py --check`, `gen_extension_list.py`, `gen_material_subset.py`, `facade_api.py --check` **[merge]** | clean |

  G1 + G2 + G3 together list every test of `ctest -N`. `git diff <merge commit> -- tests/golden/f0[2-7]* tests/golden/f16` is empty.
- [ ] **Step 3: Bench** under the protocol of Global Constraints, one scene per pass, Release, 2560 × 1440:
  - every existing scene against its baseline (table in Global Constraints), 5 × 300 frames, pins on: ≤ 10 %. With `B` = the gate's Release headless and `S` = `--scenes scripts/bench_scenes.json`:

    ```
    python scripts/bench_compare.py --a C:/tmp/f8-baselines/f6/headless.exe --b %B% %S% --only <scene> --only-backend vulkan --only-backend d3d11
    python scripts/bench_compare.py --a C:/tmp/f8-baselines/f6b/headless.exe --b %B% %S% --only splats-1m-sg2 --only-backend vulkan --only-backend d3d11
    python scripts/bench_compare.py --a C:/tmp/f8-baselines/f8start/headless.exe --b %B% %S% --only <scene> --only-backend d3d12
    ```

    Each baseline directory is a complete binary directory with its shaders and `Config`, not the single file;
  - the budget on vulkan, d3d11 and d3d12, median ≤ 8.33 ms at 100 %, and the number at 87 %:

    ```
    python scripts/bench_compare.py --absolute --no-validation --b %B% %S% --only reference-high
    python scripts/bench_compare.py --absolute --no-validation --b %B% %S% --only reference-high-87
    ```

  - reported, not gated: `lights-512`, `sponza-nocache`, 10,000 instances, level 3 and 4, FL10_0 at level 1, validation on.

  A valid pass over a limit: diagnose by elimination, fix, repeat the scene. Without a quiet window: `BENCH-DEFERRED` as defined, never PASS.
- [ ] **Step 4: Worklist.** Rows f08.t01..t14 and the f08 phase row with the handoff table's outcomes, the numbers, the report paths and the open items: CI and Metal PENDING-CI; MSAA for transmission (F11); incremental instantiate (D5); temporal upscaling with `UpscalerInputs` (F9); storage textures for upscalers that need them (F9); GLSL ES / WGSL variants of the new shaders (F10 / F11); `r.Shadow.Filter=PCSS` without a phase; every `BENCH-DEFERRED` scene. Commit `docs(worklist): F8 gate evidence` and push `f08-frame-graph`.

---

## Decisions for the plan owner

**ANSWERED (plan owner, 2026-12-24).** D1 = B, D2 = A, D3 = A, D4 = A, D5 = A, D6 = A, D7 = A, D8 = A. Additions:

- **`BENCH-DEFERRED` is accepted** as defined in Global Constraints: never PASS, and the phase closes only with a signed open item. A deferred scene needs at least one noisy pass whose medians are inside the limit; a noisy pass far over the limit on every attempt is investigated, not deferred. `reference-high` (the 8.33 ms budget) cannot be deferred: the phase waits for one valid pass per backend.
- **Golden runs of the single tasks may use the Release `headless`.** Task 1 Step 4 also renders all old phases with Release and compares them with the committed hashes. If every hash is equal, Tasks 2 to 13 check byte identity with Release (validation stays on) and only the phase gate uses Debug. If a phase differs, that phase stays on Debug; no hash file changes.
- **Merge first.** The phase starts when F6b, F7 and F16 are accepted and merged. The merge also brings the private PDB server of `scripts/run_medium.py` (`17b7727`) and gives the viewer test driver clicks that do not depend on the real mouse cursor and are confirmed by a log line or probe.
- **Start of the phase (2026-12-25).** F6b, F7 and F16 are accepted and merged (worklist row f08.m01). Task 1 Step 0 is done there; Task 1 only checks the row. `claude/glb-material-gaps` is merged after Batch A (worklist row f08.m02): there are now two shadow atlases, `shadow` and `shadow.opaque`, and the golden phase f06n joins the byte-identity checks (74 renders, 37 d3d12 mirrors). `claude/glb-material-tests` and `fix-ci-build` are not merged: do not merge them and do not repeat their work.
- **Task 1 also closes three minor findings of the F7 final gate,** as a separate commit with tests where a test is possible: (1) a load job that `JobSystem::stop()` or a cancelled token drops must still store a "load cancelled" result, so that `wait()` returns; (2) `Error{2, e.what()}` in the handler of `engine/asset/AsyncLoader.cpp` can throw: fall back to a text that needs no allocation; (3) configure warns when the installed Vulkan SDK does not match the tag of the pinned Vulkan-Headers licence.
- **After Batch A (2026-12-25), answers to its five questions.**
  1. A noisy median over the limit is NOT MEASURED, never PASS. A scene meets the deferral rule only when one single pass has the medians of all its backends inside the limit; values from separate passes per backend do not add up to one. So DamagedHelmet of Task 2 is `BENCH-DEFERRED`; reference-sg2 of Task 2, and Sponza and Sponza-noshadow of Task 1, are NOT MEASURED. All stay open items. The plan owner measures them with a runner that waits for a quiet window; the tasks do not wait for it.
  2. Vulkan against F6 comes first, Sponza before the others. A valid pass over 10 % is a real failure of the merge and gets its own fix before the phase gate.
  3. Accepted: a barrier on a texture's first use in a graph when that use is a write, also without a state change. The rule in Task 2 now says so; expected values of `graphBarriers` use it.
  4. Accepted: no `finalState` barrier after an error of a callback; the owner of the imported texture brings it into its final state.
  5. Accepted: the optional `FgSize` parameter of `FrameGraph::import`, and the extra Error{4} cases (null texture, `leaves()` without `use()`, raster pass without an attachment).
- **Batch B first closes the findings of the Batch A review,** as a separate commit, tests first: (1) `FrameGraph::recordPass` applies `leaves()` only when the callback succeeded, with a FakeDevice test; (2) `lastTransmissionMs()` returns 0 when the graph of this frame did not run; (3) row f08.t02 names the pass `shadow.opaque`, the port in one step and the two bench passes that held the lock for 16 and 20 minutes. A pass holds the lock for at most 10 minutes; split it by backend, and repeat all backends when a deferral needs one complete pass. Also (4) the three missing tests with two shadow atlases and the repeated ASan PATH block, both named in worklist row f08.m02.
- **Task 12 also closes the two open items of the merge review (row f08.m01):** (1) the behaviour graph of an async load is parsed with the cvars of the `loadAssetAsync` call, away from the render thread, with tests for a cancelled and a failed load of an asset with a graph; (2) `DATA_VOLATILE` on storage-buffer root SRVs of graphics pipelines: measure on d3d12, and remove it where the data is static while the command list runs.
- **Task 12, d3d12 outliers:** the valid F7 passes show none (0.77 to 0.96). Only the `instantiate` part and the higher d3d12 frame time during an asynchronous load (Release, median 91.6 ms against 39.8 ms on vulkan) remain.


**D1. What happens to old goldens and tests when TAA and bloom become active?** They are registered as on by default.
- A: set the registered defaults and level 3 to off. Old results stay without pins, but level 3 gets worse than level 2 or all levels lose the effects.
- B: keep the defaults on, and pin the six settings off for the phases f02 to f07 and f16 and for the renderer tests. **Recommended:** old manifests and hashes stay untouched, users see the effects, f08 goldens cover them.
- C: one master cvar, off by default. The features then ship unused.

**D2. How are the existing bench scenes compared with F6?**
- A: with the same pins on both sides, plus `reference-high` with all effects as an absolute budget. **Recommended:** DamagedHelmet takes about 0.5 ms, so any post chain would exceed 10 % by definition; the pinned comparison finds regressions of the old work.
- B: with the new defaults on. The 10 % limit then fails for every light scene.

**D3. At which pixel count does High have to meet 8.33 ms?** `ResolutionQuality@2` = 87 % takes effect in F8.
- A: gate at `r.ScreenPercentage=100`, and record 87 %. **Recommended:** the same pixels as the F5 measurement, and the shipped level has reserve.
- B: gate at the shipped 87 %. Easier by about 24 % of the pixels, but not comparable.

**D4. MSAA for the transmission copy.**
- A: re-phase to F11. **Recommended:** it needs new RHI features on all backends for a small difference that the accepted F6 thresholds already contain; TAA smooths edges seen through glass; tile-based GPUs need MSAA in F11 anyway.
- B: add `sampleCount` and resolve now, for this one target. About one more batch.
- C: accept the difference for good and drop the item.

**D5. `instantiate` on the render thread.**
- A: Task 12 measures and halves the largest part; creation in slices per frame becomes its own item before a phase with interactive hosts (F10). **Recommended.**
- B: full incremental creation in F8. It touches `GpuModel`, `Ibl` and the scene lifecycle, about one more batch.
- C: leave everything to a later phase.

**D6. SSAO and clustered lighting in the levels.**
- A: clustered at levels 2 to 4, SSAO at 3 and 4, SH at 0 and 1 (table in Global Constraints). **Recommended:** High keeps its budget; clustered lighting makes levels 2 to 4 faster.
- B: SSAO at level 2 as well, if Task 13 measures at least 1 ms of reserve at 100 %.
- C: change no row; the features stay opt-in.

**D7. T0 without TAA.** Spec §6.2 allows OFF or FXAA.
- A: own FXAA as FALLBACK. **Recommended:** one cheap pixel pass, and mobile / web T0 gets some edge smoothing.
- B: OFF.

**D8. An asset light by default.** With `r.IBL.AssetLight=1` an asset that carries `EXT_lights_image_based` replaces the chosen environment.
- A: on by default, off in reference mode. **Recommended:** the author's intent; no old golden uses such an asset.
- B: off by default.

## Open questions for the plan owner (Batch B review, 2026-12-26)

**ANSWERED (plan owner, 2026-12-26).** Q1 = A, Q2 = A. The code of Batches B and C is the accepted form; where the interface blocks of Tasks 3 to 6 differ from the lists below, the lists below win. Also accepted:

- Q1 covers the whole surface: also `FrameParams::linearOutput`, `ModelRenderer::device()` and `lastMovedDraws()`, `Reprojection` / `reprojection()`, `continuousStep()`, and the CPU `toneMap` / `inverseToneMap` in RenderSettings.h.
- The history continues when only layer weights change or layer times advance by 0 to 0.25 s (Task 4 said: reset).
- `UpscalerInputs::deltaSeconds` is the step of `setTime`. F9 decides about a wall-clock step; Batch E adds the missing facade test (two `setTime` calls, read the step).
- TAA: history weight min(r.TAA.HistoryWeight, n/(n+1)) after a reset, clip per YCoCg axis, `ReactivePass` as a class. Bloom: the size argument, and 4 % instead of 2 % energy error for a pixel of brightness 1000.
- Task 8: registers t7 / t8 / t10 and the larger `MergedCasters` struct.

**DEFERRED by the user on 2026-12-27 ("leave it for now, mark it to be checked when the work is finished"): F8 closes with TAA as it is, Task 13b does not wait for this, no TAA hash or test limit changes; see "Standing notes" of the worklist.** Background, a still image under TAA: a still image flickers under TAA (DamagedHelmet, 512x512: consecutive frames differ by up to 93/255, 547 pixels vary by more than 16/255 over one jitter period; the 1.25 sigma clip causes it). An anti-flicker term changes the f08 `taa.*` renders, so their hashes need the user's approval.

**Q1. Are the interfaces of Tasks 3 and 4 accepted as built?** The review found the code right and the reasons true, but the signatures are not those of the plan, and later batches read the plan.

```cpp
// Velocity.h, in place of keepPrevious(draw, object, joints, weights, cpuVertices) and addPasses(graph, depth, motion, opaque)
struct PreviousPose {
    ObjectCB object;
    std::vector<float> joints, weights;
    std::vector<PbrVertex> vertices; // stream 0 of a CPU-deformed draw
};
struct VelocityDraw { PermutationKey key; rhi::VertexLayout layout; rhi::CullMode cull; std::map<std::string, Resource> resources; };
void VelocityPass::keepPrevious(uint32_t draw, uint32_t primitive, PreviousPose pose);
Result<FgTexture> VelocityPass::addPasses(FrameGraph&, FgTexture depth, FgSize size, const MotionFrame&, std::span<const DrawItem> opaque,
                                          const std::function<VelocityDraw(const DrawItem&)>& describe);
class HistoryGuard; // the resets that the facade sees: scene, size, settings, time; step() = the time step of the frame

// Passes.h
std::array<float, 2> FrameParams::jitterPixels;
float FrameParams::deltaSeconds;                                        // step of the animation time, 0 when unknown
std::function<Result<FgTexture>(FgTexture)> FrameParams::copyColor;     // makes opaqueColor()
Result<void> ModelRenderer::enableMotion(bool on);
FgTexture ModelRenderer::motion() const;
bool ModelRenderer::motionReset() const;
FgTexture ModelRenderer::sceneDepth() const;

// PostChain.h
bool PostSettings::opaqueColor;
Result<FgTexture> PostChain::addCopy(FrameGraph&, FgTexture source, FgSize size, const char* name, FgTexture target = {});
const UpscalerInputs& PostChain::lastInputs() const;                    // of the last addPasses(), for tests
Result<FgSize> addScenePasses(...);                                     // the scene and its post passes, by the direct or the HDR path

// include/engine/Scene.h (public, appended)
uint64_t FrameStats::historyFrame;
uint32_t FrameStats::movedDraws;
```

- Why: a CPU-deformed draw has one vertex buffer per primitive, so the draw alone does not name it. The RHI has no buffer copy, so the previous data is kept by value and uploaded once, in `addPasses`. The graph does not give the size of a texture before it runs. `describe` keeps the pipeline state and bindings of a draw in `ModelRenderer`.
- Batch C added in the same way: `PostSettings::taaSamples` and `taaHistoryWeight`, the size argument of `BloomPass::addPasses`, the class `ReactivePass` in place of the function `addReactivePass`, `PostPass`, and `PostChain::addFxaa`, `addReactive`, `releaseHistory`, `historyTextures`.
- A: accept as built, and copy these signatures into the interface blocks of Tasks 3 to 6. **Recommended:** Batch C is built on them, and the tests of both batches pass.
- B: change the code to the plan's text. It needs a buffer copy in the RHI on three backends (or a second set of vertex buffers per draw), and changes Tasks 5 and 6 with it.

**Q2. The diff check of Task 14 Step 2.** `git diff <merge commit> -- tests/golden/f0[2-7]* tests/golden/f16` cannot be empty: the d3d12 mirror of f08 needs `f08` in `phases` of `tests/golden/f07/mirror.json` (plus its comment), and the new file `tests/golden/f07/render_hashes.f08.txt`. No old hash, threshold or override changed.
- A: the check leaves out `render_hashes.f08.txt` and expects in `mirror.json` only the change of `phases` and `comment`. **Recommended.**
- B: move the mirror configuration of f08 into a file of its own; `run_golden.py` then reads two configurations.

## Questions of the Batch F review (2026-12-27), answered by the plan owner on 2026-12-28: Q3 = A, Q4 = A

**Q3. How does the cube of `EXT_lights_image_based` sit in the scene?** Task 9 Step 1, answer A, fixed decode, row order, constants and
signs, but not this. The first version looked the cube up at R(q) · d and showed the environment mirrored. The review found it.

- The README gives a cube cross (−X, +Z, +X, −Z from left to right, +Y above +Z) and calls `rotation` the "rotation of the IBL
  environment". Seen from inside, that cross is a left-handed frame. glTF is right-handed, so one axis of the lookup must be
  negated. The text does not say which one.
- Measured on the sample, q = 90° about y, luminance of the metal spheres 0 to 7 of `screenshot_large.png` (glTF-Sample-Assets at
  the pinned commit) against the cube, correlation of the logarithms per sphere:

  | Lookup of world direction d | correlation | highlight of spheres 4 / 5, radii right of the centre |
  |---|---|---|
  | screenshot | | +0.08 / +0.16 |
  | R(q) · d (first version) | 0.70 to 0.85 | −0.16 / −0.12 |
  | **Mz · R(q) · d** | 0.84 to 0.97 | +0.07 / +0.12 |
  | Mx · R(q)⁻¹ · d | the same picture | the same |
  | R(q)⁻¹ · Mx · d (Babylon.js in its default left-handed scene) | 0.65 to 0.74 | −0.07 / −0.09 |

- So the mirroring is settled, and the sample cannot decide the rest: its quarter turn makes the second and the third candidate equal.
  Without a rotation they differ by half a turn about y; no other file with this extension is in the pinned assets.
- A: Mz · R(q) · d. **Chosen.** Built on `lane/f08-ibl-frame`, whose changed picture the user approved on 2026-12-28. What Babylon.js 8.0.0 computes in a right-handed scene
  (`REFLECTIONMAP_OPPOSITEZ`), so diffuse, specular and rotation all follow one implementation. The environment turns by the
  inverse of `rotation`, and the +Z face of an unrotated light stands at −Z of the scene. In its default, left-handed scene the
  same Babylon.js version gets another picture for this sample (last row), so "as Babylon.js" holds for one of its two modes.
- B: Mx · R(q)⁻¹ · d. The literal reading of the README: the environment turns by `rotation`, the +Y and +Z faces stand where
  their labels say, only ±X change places. No known implementation does it.
- Changing from A to B is one line in `assetRotation()` and one in `lookup()` of `scripts/f08_ibl_model.py`, plus the expected
  directions of two cases in `test_ibl_sh.cpp`; the picture of the golden stays, its hashes are checked again.

**Q4. Are the interfaces of Task 11 accepted as built?** Yes. They are in the interface block of Task 11 now. The layer of a run is a
texture of the graph, so its owner passes it in; the inverse tonemap needs exposure, operator and encoding of the main pass; the
splats must be drawn between the pass and the mips of the copy.
- A: accept as built. **Chosen.**
- B: `recordIntoCopy` creates its layer and reads the settings itself: a second path to the frame settings inside `SplatRenderer`.

The third finding of this kind needs no decision: `tests/golden/f06/material_subset.json` is as it was before Task 9, so the check of
Task 14 Step 2 needs no further exception.

## Code and spec: contradictions found

Task 13 corrects the spec text; the plan owner decides where the code should change instead.

1. `r.TAA.Enable` = true and `r.Bloom.Quality` = 3 are defaults without effect, while spec §8 ties level 3 to byte identity with the defaults. Both cannot stay true once F8 works without pins (D1).
2. Spec §6.2 says KHR_lights_punctual is "ON (clustered)" at T1 / T2; the code is forward with at most 64 lights per object (FALLBACK). Task 8 makes the text true.
3. Spec §6.2 gives "no compute" as the reason for TAA being off at T0. A pixel-pass TAA needs none; leaving it out at T0 is a budget choice.
4. Spec §5.2 lists a depth prepass. None exists. Task 10 adds one only for SSAO.
5. `ResolutionQuality@2` = 87 %, but the published High numbers were measured at 100 %. The bench scene reference-sg2 sets two of the seven groups, so "High" was never measured as a whole.
6. `DeviceCaps::msaaSampleCounts` is reported although the RHI has no MSAA.
7. K-F lists `r.Shadow.Filter=PCSS`; the code warns and uses PCF. No phase owns it.
8. The spec puts Metal in F13. The order for this plan named F10 to F12 for GLES3, WebGL2, WebGPU and Metal; the graph makes no difference between them.

## Self-check

| Request | Where |
|---|---|
| Frame graph: declarations, transients, derived barriers, three backends, open for later ones | Task 2, `docs/frame-graph.md` in Task 13 |
| TAA, jitter, motion vectors for skinned, morphed, animated geometry | Tasks 4, 5 |
| Tonemap, bloom, `r.ScreenPercentage` | Tasks 3, 6 |
| Upscaler inputs for F9 | `UpscalerInputs` in Task 3, filled by Tasks 4 and 5 |
| Instancing, shadow cost, clustered lighting, SSAO, SH, EXT_lights_image_based, splats in the copy | Tasks 7 to 11 |
| MSAA for transmission | D4, re-phased to F11 |
| Spec §11 gate "TAA golden (deterministic jitter)" | Task 5 Step 4, G11 |
| Reference mode hash-identical | pins, `kReference[]`, G4 to G10, G12 |
| 8.33 ms, 10 % | Task 13 Step 4, Task 14 Step 3 |
| Shared machine | bench protocol in Global Constraints |
