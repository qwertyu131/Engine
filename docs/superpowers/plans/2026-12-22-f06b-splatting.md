# F6b: Gaussian Splatting (KHR_gaussian_splatting) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Load and render `KHR_gaussian_splatting` primitives as the ratified README defines them, on Vulkan and D3D11: GPU radix sort on T1 / T2, CPU sort with a reduced splat count on T0, composed correctly with meshes, transparent draws, node animation and visibility.

**Architecture:**
- **Loader.** `engine/asset/Splats.cpp` turns a splat primitive into `asset::SplatCloud` (position, local covariance, opacity, SH). The base POINTS data stays available for the README point-cloud fallback (`r.Splat.Enable=0`).
- **Renderer.** `engine/renderer/Splats.{h,cpp}` owns everything splat: buffers, budget, sort, pipelines, isolation target and composite. `Passes.cpp` only asks it for "runs" and calls it between blend draws. Splats are drawn premultiplied into an RGBA16_FLOAT target that tests against the main depth, then composited with the colour-space conversion.
- **Sort.** Key = bit pattern of the exactly rounded squared camera distance, stable by element index. The CPU and the GPU implement the same function, so the order is identical on every backend. The GPU sort is a 4-bit LSD radix without wave ops (D3D11 SM 5.0 has none).
- **RHI.** Three additive changes: compute pipelines + `dispatch`, buffer barriers, premultiplied blend.

**Tech Stack:** C++20/23 (`std::expected`), the RHI (Vulkan, D3D11), HLSL through `shaderc`, fastgltf v1.0.1, nlohmann/json, Python 3 stdlib scripts, refgen (installed Firefox + Puppeteer 25.17.0) with an added pin of `@khronosgroup/gltf-viewer` 1.2.0.

**Spec:** `docs/superpowers/specs/2026-11-27-cross-platform-gltf-renderer-design.md`: §5.3, §5.4, §6 / §6.1 / §6.2, §7.2 (F6b), §7.3, §8, §10, §11 row F6b, §14 K-A..K-G. Also read:
- the extension README and schema at KhronosGroup/glTF `da88a3bbbe168cc728eddf71fa5e1915cc2c0629`, `extensions/2.0/Khronos/KHR_gaussian_splatting/` ("the README" below; status **Ratified**);
- `docs/superpowers/plans/2026-12-03-f06-materials.md` (Global Constraints, byte identity, bench protocol), `CLAUDE.md`, `docs/worklist.md` f06.t07 (transmission pass) and f06.t10 (bench).

## Findings that shape the plan (checked 2026-12-22)

- **Compression.** The registry at the pin has only the base extension. SPZ (`KHR_gaussian_splatting_compression_spz_2`, PR #2531), L-GSC (#2551) and EGSC (#2605) are open PRs. They are **not ratified, so out of scope** and stay `Unknown` in `Extensions.cpp`: exit 2 when required, a warning when used.
- **Sample assets.** glTF-Sample-Assets has no splat model at our pin or on main (PRs #322 and #332 are open). glTF-Sample-Renderer (Apache-2.0) has 12 small regression GLBs in `tests/regression/test-assets/gaussian-splatting-tests/` (added in commit `04efbce54665ce2f31bbbb3112403ce5e426f57d`): Animated, Blending, Depths, MeshInSplats, MixedDegrees, RotationsX, RotationsY, RotationsZ, ScaledScales, Scales, ShGrid, SplatsInMesh. All are float32, `srgb_rec709_display`, without cameras.
- **Reference renderer.** npm `@khronosgroup/gltf-viewer` 1.2.0 (2026-11-25) renders splats. Our pinned 1.1.0 does not. 1.2.0 departs from the README in ways that change pixels (`dist/gltf-viewer.module.js`):
  - the composite blends an already premultiplied colour with `SRC_ALPHA` and decodes sRGB before un-premultiplying, so soft edges come out too dark;
  - it sorts by view depth in 32768 bins, not by camera distance;
  - it drops a splat whose 3σ size exceeds half the smaller viewport side, caps α at 0.99, and drops α < 1/255.

  So 1.2.0 is a **sanity** reference. The gate is an analytic Python renderer of the README equations.
- **RHI today.** No compute pipeline or `dispatch`; `D3D11Device::createShader` refuses compute; barriers are texture-only; `BlendState` is straight alpha only. D3D11 storage buffers are raw views. `shaderc` and `pack_shaders.py` already know stage `cs`.
- **Main depth** is stored with `StoreOp::DontCare` today, so a later pass cannot test against it.

## Global Constraints

- All F0-F6 Global Constraints apply:
  - `/W4 /WX` on our targets; validation always on (`--no-validation` only with `--bench`);
  - exit codes 0 ok, 2 usage / IO / malformed input, 3 no backend, 4 validation, 5 device lost;
  - pinned versions; no browser download (installed Firefox only); no process kills;
  - only redistributable assets committed (the repo is public);
  - CI and Metal are PENDING-CI (billing lock f00.t08, K2);
  - commit trailer `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`;
  - never push main, never force-push. Branch `f06b-splat`, tree `C:\tmp\eng-f06b`, review trees `C:\tmp\eng-rev-f06b-<n>`.
- **Byte identity.** Every f02-f06 render stays sha256-identical to its `render_hashes.txt`. There are **no exceptions** in this phase: no asset of those sets uses the extension. A scene without splats records the same commands, creates no splat object and keeps depth at `DontCare`.
- **README rules, by value:**
  - Σ = M·C·Cᵀ·Mᵀ (M = upper 3×3 of the node world matrix), Σ′ = J·W·Σ·Wᵀ·Jᵀ in pixels;
  - α = opacity · exp(−½·d²), cut at d > 3 (Mahalanobis); no α cap and no α threshold;
  - SH constants and signs of the README section "Calculating color from Spherical Harmonics", + 0.5, then negative components clamped to 0;
  - SH direction = normalize(splat mean − camera) in world space, rotated by the inverse of the node's world rotation;
  - lights, shadows, exposure and tonemap do not affect splats; they cast no shadow; the primitive's material is ignored.
- **One addition to the README equations:** Σ′ gets + 0.3 px² on its diagonal. The README asks for "the same forward pass algorithm used during training"; the original 3DGS rasterizer and Sample-Viewer 1.2.0 both add it, and without it sub-pixel splats alias or vanish.
- **Sort order** (`sortingMethod = cameraDistance`): farthest first by `d2 = dx·dx + dy·dy + dz·dz`, computed in float32 with correctly rounded operations in this order:
  - world position per axis `((m0·x + m1·y) + m2·z) + m3`, then the difference to the camera, then `(dx·dx + dy·dy) + dz·dz`;
  - HLSL: `precise`, written out per component (no `mul` / `dot`, no `mad`); C++: `/fp:precise`, no contraction;
  - `d2 < 1.17549435e-38` counts as 0 (denormal flush differs between APIs);
  - key = `0x7FFFFFFF - asuint(d2)`, ascending; an element with a non-finite `d2` has key `0xFFFFFFFF`. The key depends on nothing else: a culled element (near plane, zero scale) keeps its key and gets opacity 0 in its view;
  - ties keep ascending element index (instance order, then file index).
- **Tiers.** The GPU path needs `caps.tier >= 1`. FL10_x reports optional CS 4.x, but stays on the CPU path (§6.2 "T0: CPU sort").
- **Cvars** (registered in `Splats.cpp`, except the loader cap):

  | Cvar | Default | Meaning |
  |---|---|---|
  | `r.Splat.Enable` | 1, `RequiresPipelineRebuild`, no group | 0 = the README fallback: a POINTS primitive with COLOR_0 and its material |
  | `r.Splat.MaxSplats` | 4194304, range 1..4194304, EffectsQuality | splats drawn per scene, read every frame |
  | `r.Splat.SHDegree` | 3, range 0..3, EffectsQuality | highest evaluated SH degree, read every frame (README: "MAY ignore higher-degree coefficients") |
  | `r.Splat.T0MaxSplats` | 65536, range 1..1048576, no group | the T0 budget (with `MaxSplats`, the smaller wins) |
  | `r.Splat.ForceCpu` | 0, no group | the CPU path on T1 / T2 (tests, diagnosis) |
  | `r.Asset.MaxSplats` | 4194304, range 1..4194304 | loader cap per primitive: the first N, with a warning (as `r.Asset.MaxInstances`) |

  `[EffectsQuality@0..4]`: `MaxSplats` 262144 / 524288 / 1048576 / 4194304 / 4194304, `SHDegree` 1 / 2 / 3 / 3 / 3. Row 3 equals the registered defaults. Reference mode forces `MaxSplats` 4194304 and `SHDegree` 3.
- **Shaders.** New files under `shaders/splat/` only (plus the three RHI test shaders of Task 2). Targets: spirv (T2), dxbc (T1; `tier0Variant` where noted), dxil (T2, so the F7 merge needs no shader work) and msl (T2, PENDING-CI). GLSL ES and WGSL belong to F10 / F11. Budget: ≤ 64 keys per shader per target (K-A). Each task that adds shaders records the new library totals (406 / 358 / 0 / 48 before F6b).
- **Performance budget.** 1,000,000 splats, SH degree 3, 2560 × 1440, High (`sg.EffectsQuality=2`), Release, validation off, this machine: median `frame_ms` **≤ 8.33 ms** (K-E ≥ 120 fps) on vulkan and d3d11. T0: 65,536 of the same splats ≤ 33.3 ms (K-E ≥ 30 fps). Existing bench scenes: ≤ 10 % against the F6 binary (`c0b4099`).
- **Golden thresholds:**
  - vs the Python model: mean FLIP ≤ 0.01, plus the model's own probes (tolerance ± 3). Probes are mandatory: small splats on a flat background make mean FLIP insensitive;
  - T0 own golden ≤ 0.01; cross-backend and CPU-vs-GPU path ≤ 0.005;
  - vs Sample-Viewer 1.2.0: the sanity rule of Task 3.
- **Bench lock.** Benches run alone: `mkdir C:\tmp\eng-bench.lock` acquires (failure = wait), then wait until no `cl`, `link`, `MSBuild`, `ctest`, `headless`, `viewer`, `*_tests` or `golden` process runs. Remove only your own lock, also after a failure. Nobody starts a build or test while the lock exists.

## Parallel lanes: file ownership and merge points

F7 (D3D12) and F16 (interactivity) are built at the same time and merged with this branch later. New code goes into new files; the edits below are the whole list of shared-file edits. An edit to any other shared file needs a reason in the worklist row and a new line here, in the same commit.

| Shared file | Edit here | At the merge |
|---|---|---|
| `engine/rhi/Rhi.h`, `include/engine/rhi/Types.h` | `createComputePipeline`, `dispatch`, `barrier(BufferBarrier)`, `ComputePipelineDesc`, `BufferState`, `BlendState::premultiplied`, `kStageCompute` | F7 must implement them in the D3D12 backend: compute PSO + root signature, UAV barrier for ShaderWrite → ShaderWrite, state transition for ShaderWrite → ShaderRead (non-pixel + pixel) |
| `engine/rhi/BindGroupLayout.cpp` | a compute overload of `deriveBindGroupLayouts`; `stages[]` grows to 3 | F7 code that loops over `kGraphicsStages` is unaffected |
| `engine/renderer/Passes.{h,cpp}` | one member, one branch around the final render pass | manual merge if F7 / F16 touch `record()` |
| `DrawList.cpp`, `GpuModel.cpp` | skip primitives that are drawn as splats (no point vertices; bounds kept for the fit camera and sorting) | small |
| `CapabilityTable.cpp`, `RenderSettings.cpp` | one row + one `Detail`; two reference-mode entries | append-only |
| `Renderer.cpp`, `include/engine/Scene.h`, `docs/facade-changelog.md` | fields filled in `sceneInfo` / `frameStats` | F7 freezes the facade: these additions belong to the frozen version, or to its first minor version if F7 merges first |
| `Extensions.cpp`, `GltfLoader.cpp`, `Primitives.cpp`, `ModelData.h` | one table entry, one call, one member | F16 edits neighbouring table rows |
| `shaders/library.json`, `Config/DefaultScalability.ini`, `scripts/bench_scenes.json`, `docs/worklist.md`, CMake lists | appended entries | textual |
| `engine/rhi/vulkan/*`, `engine/rhi/d3d11/*` | compute bodies in new files; stage loops, blend state and barriers edited in place | F7 edits few of these lines |
| `apps/viewer/*`, `apps/headless/main.cpp`, `tests/viewer/*`, `scripts/{fetch_assets,bench_compare}.py`, spec, docs, tests named in the tasks | one tab, one output line, one asset list, one scene key | textual |
| `engine/renderer/Renderer.cpp` `CountingCommandList` (added by Task 2) | forwards the two new pure virtuals `dispatch` and `barrier(BufferBarrier)` (a dispatch is not counted as a draw) | a D3D12 command list, or any other `ICommandList` wrapper, must implement both |
| `scripts/run_medium.py`, `tests/unit/scripts/test_run_medium.py` (new files, added by Task 3 Step 0) | the medium-integrity runner for the machine fault of Q1 | another lane that wants it copies it unchanged |
| `tests/unit/scripts/test_compile_shaders.py` (added by Task 2) | the expected job count of `shaders/library.json` (+ 18) and two directory checks; every task that adds library shaders changes it | sum both lanes' additions |
| `.gitattributes` (added by Task 1) | one line: `tests/assets/f06b/** -text`, so a checkout with `core.autocrlf` keeps the fixture bytes that `make_f06b_assets.py --check` compares (as the f03..f06 lines) | textual |
| `tools/refgen/{package.json,render.mjs,lib.mjs}` | alias dependency for 1.2.0 | F16 may want 1.2.0 too: keep one alias |

| `engine/settings/Scalability.cpp` (added by Task 3) | `r.Splat.MaxSplats` and `r.Splat.SHDegree` registered with the other scalability cvars: `test_scalability` checks the ini rows in a registry without a renderer | append-only |
| `engine/asset/GltfLoader.cpp` (Task 3: a second edit) | the JSON copy given to fastgltf does not list `KHR_gaussian_splatting` in `extensionsRequired` (fastgltf refuses a required extension that it does not know); `ModelData::extensionsRequired` comes from the file's JSON | F16 needs the same for `KHR_interactivity` if fastgltf refuses it: add its name to the same loop |
| `engine/renderer/Capabilities.h`, `docs/facade-changelog.md` (added by Task 3) | the splat fields of the resolver usage | append-only |
| `tests/unit/renderer/test_capabilities.cpp` (Task 4: a second edit) | the expected texts of the `KHR_gaussian_splatting` row (GPU sort, ON) and `r.Splat.ForceCpu` in the property test | textual |
| `scripts/gen_extension_list.py`, `tests/unit/scripts/test_gen_extension_list.py` (added by Task 5) | `KHR_gaussian_splatting` in the spec 7.2 target list; `docs/gltf-extensions.md` is its output | F16 adds its own names; regenerate the document after the merge |
| `scripts/bench_compare.py`, `tests/unit/scripts/test_bench_compare.py` (Task 5) | the key `generated` and `skip_missing()`, called where `main` loads the scenes, so F7's `--cross` can use it too (its bench function needs no change) | textual; F7 drops the `baseline` of DragonAttenuation, the splat scene keeps its own |
| `tests/unit/scripts/test_scalability_doc.py` (Task 5) | one new test: the splat rows of spec 6.2 / 8 and of docs/scalability.md | append-only |

**After the merge with F7:** the f06b cases run with `--backend d3d12` too. The model, cross-backend, SH, ordering and node cases must pass on D3D12 with the same thresholds, `test_splat_sort` must give the same permutation there, and the compute tests of Task 2 must pass. **After the merge with F16:** picking ignores splat primitives (they have no triangles).

## Review Focus

1. **Hostile or odd splat data.** NaN / Inf, negative scale, zero or non-unit quaternion, opacity outside [0, 1], partial SH degrees, count mismatch, a huge count without data. Expected: exit 2 or a warning with a defined result; never a crash, a NaN pixel or a broken sort. Task 1 (ASan).
2. **Camera inside or close to the cloud.** Splats behind the near plane vanish. A close, screen-filling splat stays visible (Sample-Viewer drops it). A degenerate or edge-on ellipse gives no NaN. Task 3.
3. **Several splat nodes and transparent meshes.** Two interleaved clouds blend per splat, not per node; a glass pane between two clouds covers only the far one; both colour spaces work in one scene. Task 3.
4. **Too many splats.** Many nodes or `EXT_mesh_gpu_instancing` instances of one cloud (splats × instances ≫ budget, uint32 overflow) stay inside the budget; budget changes every frame leak nothing. Task 4.
5. **Node transforms outside the README's conditions.** Zero scale (nothing drawn), mirrored or sheared nodes (defined image, one warning), a node animated or hidden while the camera stands still (re-sorted at once). Task 3.

---

## Batch A: Loader and RHI groundwork

### Task 1: Loader, hostile input, fixtures, Python model

**Files:**
- Create: `engine/asset/Splats.cpp`, `tests/unit/asset/test_splats.cpp`, `scripts/make_f06b_assets.py`, `scripts/f06b_splat_model.py`, `tests/unit/scripts/{test_make_f06b_assets.py,test_f06b_splat_model.py}`, `tests/assets/f06b/*` (generated fixtures, `bad/` included)
- Modify: `engine/asset/{ModelData.h,Internal.h,Primitives.cpp,GltfLoader.h,GltfLoader.cpp,CMakeLists.txt}`, `tests/unit/CMakeLists.txt`, `scripts/fetch_assets.py`, `tests/assets/assets.lock.json`, `tests/unit/scripts/test_fetch_assets.py`, `.gitignore`

**Interfaces:**
- Produces (`engine/asset/ModelData.h`):
```cpp
enum class SplatColorSpace : uint8_t { SrgbRec709Display, LinRec709Display };
struct SplatCloud {                       // one per splat primitive, file order, every array `count` long
    uint32_t count = 0;
    int shDegree = 0;                     // 0..3
    SplatColorSpace colorSpace = SplatColorSpace::SrgbRec709Display;
    std::vector<Vec3> position;
    std::vector<std::array<float, 6>> covariance; // C * C^T, local space: xx, xy, xz, yy, yz, zz
    std::vector<float> opacity;           // [0, 1]; 0 = dropped at load
    std::vector<float> importance;        // opacity * (sx*sy + sy*sz + sz*sx)
    std::vector<Vec3> sh;                 // count * (shDegree + 1)^2, splat-major, coefficients in README order
};
// Primitive gains: std::shared_ptr<const SplatCloud> splats;   // null = not a splat primitive
// LoadOptions gains: uint32_t maxSplats = 4194304;             // r.Asset.MaxSplats
```
- `Internal.h`: `Result<void> convertSplats(const Context&, const fastgltf::Primitive&, const nlohmann::json* ext, Primitive& out, const std::string& what);` called from the primitive conversion when the JSON primitive has the extension (raw JSON through `c.json`, as the material extensions).
- `Extensions.cpp` stays `LaterPhase "F6b"` in this task. Task 3 flips it with the renderer, so a used extension is never silently Supported. Tests that need `extensionsRequired` to pass wait for Task 3.
- **Structural errors: exit 2**, message `<mesh i primitive j>: KHR_gaussian_splatting: <reason>`:
  - `kernel` or `colorSpace` missing or not a string; `mode` not POINTS;
  - POSITION, ROTATION, SCALE, OPACITY or SH_DEGREE_0_COEF_0 missing; a partly defined SH degree; a degree without the lower ones;
  - an accessor type or component type outside the README's table; attribute counts that differ.

  The one exception: when required attributes are missing **and** the extension object has a nested `extensions` entry (a compression extension we do not know), the primitive is dropped with the warning `<what>: splat data needs <nested name>, primitive skipped`.
- **Unknown strings: warning and the default**, as Sample-Viewer: kernel → `ellipse`, projection → `perspective`, sortingMethod → `cameraDistance`, colorSpace → `lin_rec709_display`.
- **Values: clamp or drop, one warning per primitive and kind with the count:**
  - a non-finite position, scale, rotation, opacity or SH value → that splat is dropped (opacity 0, position (0,0,0), covariance 0, SH 0);
  - negative scale → 0; opacity clamped to [0, 1]; |q| off by more than 1e-2 (4e-2 for snorm8) → normalized, |q| < 1e-6 → identity;
  - |scale| and |position| clamped to 1e15, |SH| to 65504 (half range).
- ROTATION float / snorm8 / snorm16; SCALE float / uint8 / uint16 with and without `normalized`; OPACITY float / unorm8 / unorm16; indices honoured; sparse accessors through the existing accessor code.
- Morph targets, JOINTS and a skin on a splat primitive are ignored with a warning.
- `r.Asset.MaxSplats` is applied before any splat array is allocated.
- `fetch_assets.py`: a file list `gltf-splat-tests` in `assets.lock.json` (raw URL at commit `04efbce5…`, sha256 per file) → `tests/assets/gltf-splat-tests/` (git-ignored, part of the default fetch), as the environment files. They are not committed: the fetch keeps their provenance pinned.
- **Fixtures** (`make_f06b_assets.py`, stdlib, deterministic, `--check`; each ≤ 64 KiB except as noted), each with an own camera node:
  - `one_splat` (anisotropic, rotated), `sh1`, `sh2`, `sh3` (a 5 × 5 grid with distinct coefficients), `quantized` (snorm16 / unorm16 / uint8), `lin_colorspace`, `srgb_and_lin`, `two_clouds_interleaved`, `cloud_glass_cloud` (a BLEND quad between two clouds), `opaque_overlap` (an opaque box halfway inside a cloud), `node_anim` (translation + rotation + non-uniform scale + animated visibility), `instanced` (EXT_mesh_gpu_instancing, 5 instances), `required` (`extensionsRequired`), `close_splat` (a splat filling the view), `many_10k` (10,000 random splats, ≤ 1 MiB);
  - `bad/`: one file per error and value rule above, plus `count_4e9_no_data` and `unknown_compression` (nested unknown extension, attributes absent);
  - `--bench <dir>` writes `bench_1m.glb` (1,000,000 splats, SH 3, seed 6: log-normal σ on the surfaces of 40 spheres, its own camera node). The script computes the average overdraw at that camera (sum of the 3σ quad areas / 2560 × 1440), scales σ until it is in **20..30**, and fails otherwise, so the budget is measured on a fixed load. The file has about 236 MB and is **never committed**; target directory `build/f06b_bench/`.
- **`scripts/f06b_splat_model.py`** (stdlib, float64): `render(gltf, width, height, camera, background, time=0, sample_viewer=False) -> rows` implements the README over the whole image, with the sort of the Global Constraints, the composite rule of Task 3 and a colour background; CLI `--case <name> --out <png> --probes <json>`. `sample_viewer=True` reproduces the 1.2.0 deviations listed under Findings. The camera is the fixture's own camera node; for the Khronos files, which have none, a port of `engine/scene/FitCamera.cpp` (Task 3 checks it against `Renderer::fitCamera`, 1e-4).
  - **8-bit target (Batch B review).** The model does not composite in exact arithmetic: it emulates a fixed-function blend into the renderer's RGBA8_UNORM target. Source colour, source alpha, background and result are each rounded to 8 bits, and a tie rounds down, as measured on the RTX 3070 Ti (127.5 is stored as 127). The README does not ask for this, and neither API fixes the tie rule: on a GPU that rounds a tie up, the model and the renderer can differ by 1 / 255 where a value ends in .5. The committed model images carry this rule; the probe tolerance (3) and the FLIP threshold (0.01) are wider than it. Without the rounding `close_splat` has FLIP 0.023.

- [ ] **Step 1: Write the failing tests:**
  - `test_f06b_splat_model.py`: a centred isotropic splat gives α = opacity · exp(−r²/2σ²) at 5 radii (1e-6) and 0 beyond 3σ; SH constants equal the README table; Σ′ of a rotated ellipsoid on the optical axis equals the hand-computed 2 × 2 matrix; two splats swap colour order when the camera moves to the other side;
  - `test_make_f06b_assets.py`: `--check` clean, every file ≤ its limit;
  - `test_splats.cpp`, suite `asset.splat`: `one_splat` covariance equals R·S²·Rᵀ (1e-6); `quantized` equals its float twin (1e-3); each `sh*` degree and coefficient order; every `bad/` file gives the listed exit code or warning text; `r.Asset.MaxSplats=3` keeps the first 3 with a warning; every fetched Khronos file loads with the splat count from its accessor.
- [ ] **Step 2: Run them to verify they fail:** `python -m unittest tests.unit.scripts.test_f06b_splat_model tests.unit.scripts.test_make_f06b_assets`; build `asset_unit_tests`.
- [ ] **Step 3: Implement.** Record in the worklist what the pinned glTF-Validator reports for the fixtures. Whatever it reports, the README's MUST rules above decide (this replaces the F3 validator-parity rule, for this extension only).
- [ ] **Step 4: Run the checks:** `ctest --test-dir build/win-msvc -C Debug -R "unit.asset"`; the same suites `asset.bad` and `asset.splat` in `build/asan`: 0 reports; the Python tests.
- [ ] **Step 5: Commit** `feat(asset): KHR_gaussian_splatting loader, hostile-input rules, fixtures, analytic model`.

### Task 2: RHI compute, buffer barriers, premultiplied blend

Independent of Task 1.

**Files:**
- Create: `engine/rhi/vulkan/VkCompute.cpp`, `engine/rhi/d3d11/D3D11Compute.cpp`, `tests/unit/rhi/test_compute.cpp`, `shaders/test/{compute_fill,compute_probe,buffer_view}.hlsl` + `.permutations.json`
- Modify: `engine/rhi/{Rhi.h,BindGroupLayout.cpp,CMakeLists.txt}`, `include/engine/rhi/Types.h`, the two backends' `*Common.h`, `*BindGroups.cpp`, `*Resources.cpp`, `*CommandList.cpp`, `shaders/library.json`, `docs/facade-changelog.md` (Types.h is a facade header), `tests/unit/CMakeLists.txt`

**Interfaces:**
- Produces:
```cpp
namespace eng::rhi {
struct ComputePipelineDesc { ShaderHandle cs; std::string debugName; };          // Types.h
enum class BufferState : uint8_t { ShaderRead, ShaderWrite };                    // ShaderRead: vertex, fragment, compute
struct BufferBarrier { BufferHandle buffer; BufferState before, after; };        // write -> write = UAV barrier
struct BlendState { bool enable = false; bool premultiplied = false; };          // true: ONE, ONE_MINUS_SRC_ALPHA (rgb + a)
inline constexpr uint32_t kStageCompute = 2;                                     // Rhi.h
inline constexpr uint32_t kShaderStages = 3;                                     // BindGroupLayoutEntry::stages size
Result<std::vector<BindGroupLayout>> deriveBindGroupLayouts(const ShaderReflection& cs);
// IDevice: Error{2} for a non-compute shader or caps().computeShaders == false. Returned handles go to setPipeline,
// createBindGroup and destroy like graphics pipelines.
virtual Result<PipelineHandle> createComputePipeline(const ComputePipelineDesc& desc) = 0;
// ICommandList: outside a render pass, a compute pipeline bound, every count in 1..65535.
virtual void dispatch(uint32_t x, uint32_t y, uint32_t z) = 0;
virtual void barrier(std::span<const BufferBarrier> barriers) = 0;               // D3D11: no-op
}
```
- A buffer with `BufferUsage::Storage` that is neither `dynamic` nor `hostVisible` may be written by compute. Its state after `createBuffer` is `ShaderRead`. The caller tracks states, as for textures.
- Vulkan: compute bind point; descriptor stage flags from the reflection; barrier stages `COMPUTE | VERTEX | FRAGMENT`; synchronization validation stays on.
- D3D11: `CSSet*`. `dispatch` flushes transient uniforms first and unbinds the CS UAVs and SRVs after it, so a buffer written by compute can be read by the next pass without a debug-layer warning. Before a dispatch the VS / PS SRV slots are cleared when the group has a read-write buffer.
- `compute_probe.hlsl` settles the two shader constructs Task 4 depends on, which this repo has not used yet, for spirv, dxbc, dxil and msl:
  - `precise` scalar float code (the `d2` expression of the Global Constraints) must survive DXC → SPIRV-Cross → FXC. If it does not, that shader alone is compiled with IEEE strictness (`-Gis` for DXC, `D3DCOMPILE_IEEE_STRICTNESS` for FXC) through an optional `"ieeeStrict": true` in its permutation file (`shaderc --ieee-strict`; then `scripts/compile_shaders.py`, `tools/shaderc/` and their tests join the merge table);
  - groupshared `InterlockedOr`. If a target breaks it, Task 4 uses the variant without atomics.

  Record the outcome in the worklist row.
- `buffer_view.hlsl`: a full-screen pixel shader that writes `StructuredBuffer<uint>` element `y·width + x` into RGBA8. Tests read GPU buffers this way, so the RHI needs no buffer readback.

- [ ] **Step 1: Write the failing tests** (`test_compute.cpp`, vulkan and d3d11 in `unit.rhi.<backend>`, validation 0 in each):
  - `compute_fill` writes `i * 2654435761u` into 100,000 elements; `buffer_view` shows every value;
  - two dispatches write then read-modify-write the same buffer with a barrier between; the result is exact;
  - compute write → vertex-stage read in the same frame, repeated for 10 frames with 2 frames in flight;
  - `compute_probe`: `d2` of 100,000 random inputs equals the C++ value bit for bit, and a 1024-element groupshared mask equals the CPU mask;
  - a uniform buffer from `allocTransient` reaches the compute shader;
  - `premultiplied`: (0.25, 0, 0, 0.5) over (0, 1, 0, 1) gives (64, 128, 0, 255) ± 1;
  - errors: a vertex shader in `createComputePipeline` gives exit code 2; on `d3d11-fl10_0` an SM 5.0 compute blob gives the existing required-tier error.
- [ ] **Step 2: Run them to verify they fail** (build of `rhi_unit_tests` fails on the missing members).
- [ ] **Step 3: Implement.** Every existing `BlendState{true}` keeps its meaning.
- [ ] **Step 4: Run the checks** (concurrently, each with its own `--out-dir`): `ctest -R "unit.rhi|unit.renderer"`; `run_golden --phase f02`; `run_golden --phase f03`. Hashes unchanged.
- [ ] **Step 5: Commit** `feat(rhi): compute pipelines, buffer barriers, premultiplied blending`.

---

## Batch B: Rendering and sorting

### Task 3: Splat pass with CPU sort, compositing, resolver, goldens

**Files:**
- Create: `engine/renderer/{Splats.h,Splats.cpp,SplatMath.h,SplatMath.cpp}`, `shaders/splat/{splat_common.hlsli,splat.hlsl,composite.hlsl}` + `splat.permutations.json`, `composite.permutations.json`, `tests/unit/renderer/{test_splat_math.cpp,test_splats.cpp}`, `tests/golden/f06b/{cases.json,render_hashes.txt}`, `tests/golden/ref/f06b/*`, `tests/golden/ref/sample-viewer-f06b/*`
- Modify: `engine/renderer/{Passes.h,Passes.cpp,DrawList.cpp,GpuModel.cpp,CapabilityTable.cpp,RenderSettings.cpp,Renderer.cpp,CMakeLists.txt}`, `engine/asset/Extensions.cpp`, `include/engine/Scene.h`, `docs/facade-changelog.md`, `apps/headless/main.cpp` (the `frame_stats` line), `shaders/library.json`, `tests/unit/asset/test_conformance.cpp`, `tests/unit/renderer/test_capabilities.cpp`, `tools/refgen/{package.json,package-lock.json,render.mjs,lib.mjs,README.md,test/lib.test.mjs}`

**Interfaces:**
- Consumes: Task 1 `asset::SplatCloud`, Task 2 `BlendState::premultiplied`.
- Produces:
```cpp
namespace eng::renderer {
// SplatMath.h: no RHI; the reference implementation of the shaders and the whole T0 path.
struct SplatView {            // 48 bytes; per-instance vertex data on the CPU path, a storage buffer on the GPU path
    float center[3];          // NDC xy, depth z
    float opacity;            // 0 = culled
    float axes[4];            // the two ellipse axes for 1 sigma, NDC units (major xy, minor xy)
    float color[4];           // splat colour space, >= 0; w unused
};
struct SplatCamera { scene::Mat4 view, proj; scene::Vec3 position; float width, height, znear; bool orthographic; };
uint32_t splatKey(const scene::Mat4& world, const asset::Vec3& position, const scene::Vec3& camera);
SplatView splatView(const asset::SplatCloud&, uint32_t index, const scene::Mat4& world, const SplatCamera&, int shDegree);
void sortByKey(std::span<const uint32_t> keys, std::span<uint32_t> order);   // stable LSD radix, 4 x 8 bit
// Budget: per-instance quotas floor(budget * count / total), the remainder one by one from instance 0; a primitive's
// quota keeps the highest importance (ties: lower index). Result: (instance, splat) in instance then file order.
struct SplatRef { uint32_t instance, splat; };
std::vector<SplatRef> selectSplats(std::span<const asset::SplatCloud* const> instances, uint32_t budget);

struct SplatItem { uint32_t draw, primitive; float distance; asset::SplatColorSpace colorSpace; };  // as DrawItem
class SplatRenderer {          // one per ModelRenderer; created only when a visible-able splat primitive exists
public:
    static Result<std::unique_ptr<SplatRenderer>> create(rhi::IDevice&, const std::filesystem::path& shaderDir,
                                                         rhi::Format color, const asset::ModelData&, const scene::SceneInstance&);
    Result<void> resize(uint32_t width, uint32_t height);                    // the RGBA16_FLOAT target
    // Outside a render pass: the visible items, merged into runs against the sorted blend list; sorts every run.
    Result<void> prepare(rhi::ICommandList&, const SplatCamera&, std::span<const DrawItem> blend);
    struct Run { uint32_t afterBlend; uint32_t first, count; asset::SplatColorSpace colorSpace; };
    std::span<const Run> runs() const;                                       // drawn after `afterBlend` blend items
    // Called between render passes; opens its own two: splats -> target (depth test), target -> color. `color` and
    // `depth` are in RenderTarget / DepthWrite on entry and exit.
    Result<void> record(rhi::ICommandList&, const Run&, rhi::TextureHandle color, rhi::TextureHandle depth, bool gammaEncode);
};
}
// include/engine/Scene.h
// SceneInfo:  uint32_t splatPrimitives = 0;  uint64_t splatCount = 0;   // instantiated (nodes x instances)
// FrameStats: uint32_t splatsDrawn = 0;      // budgeted elements sorted this frame
//             double   splatCpuMs = 0.0;     // CPU time of prepare() (T0: evaluation + sort)
```
- **Runs.** Splat primitives join the back-to-front list by the same rule as BLEND draws (distance to the world bounds centre; on a tie the mesh first). Adjacent splat items of the same colour space form one run, sorted globally per splat, so interleaved clouds blend correctly. A blend mesh between two items splits the run. Hidden nodes and `EXT_mesh_gpu_instancing` instances follow the existing draw-item rules.
- **`Passes.cpp`**, only when `runs()` is not empty: depth is stored; the final pass draws background, opaque, transmissive and the blend items up to the first run; then `record(run)`; then the pass continues with `LoadOp::Load`. The frame without runs takes the unchanged old path.
- **Rendering.** Quad = ± 3 along both 1σ axes; the pixel shader discards `dot(uv, uv) > 9`, outputs `(color·α, α)` with the premultiplied blend; depth test LessEqual against the splat centre's depth, no depth write. Culled: view depth in front of the near plane, zero-length world columns, non-finite results. A large splat is not dropped.
- **Projection.** J is the README's Jacobian for the perspective projection. An orthographic camera (undefined by the README) uses the constant J, view-axis SH direction and view depth as distance.
- **SH rotation.** The inverse of the world matrix's normalized columns. A determinant that differs from + 1 by more than 1e-3 warns once per node ("not a rotation with positive scale: splat rendering undefined by KHR_gaussian_splatting").
- **Composite** (full-screen, premultiplied blend, no depth), per pixel with accumulated (C, A), A > 0: `c = C / A`, convert `c` from the splat space to the space the target blends in, output `(c·A, A)`. Without a conversion the output is (C, A) unchanged. The UNORM target clamps the final sum, which is the README's clamp of C:
  - offscreen RGBA8_UNORM (gamma-encoded values): `srgb_rec709_display` unchanged; `lin_rec709_display` through `linearTosRGB` (`shaders/post/tonemap.hlsl`);
  - BGRA8_SRGB swapchain (the hardware encodes and blends linear): `srgb_rec709_display` decoded with the exact sRGB function; `lin_rec709_display` unchanged.

  All blending between splats therefore happens in the splat colour space (README MUST). For an sRGB cloud offscreen, the blend over the background also happens there.
- **Transmission.** Splats are not drawn into the transmission copy. Sample-Viewer 1.2.0 draws them there as points, which is no reference. The resolver detail says so; F8 (frame graph) may add them.
- **Shader keys.** No permutation axes, so `compile_shaders.py` needs no change: `splat.hlsl` (views as per-instance vertex attributes, CPU path) and `composite.hlsl` have the keys `default` and `default-t0` (`tier0Variant`); Task 4 adds `splat_gpu.hlsl` (views from storage buffers) with `default` only. The pixel shader lives in `splat_common.hlsli`.
- **CPU path** (T0, and T1 / T2 until Task 4): `prepare` computes keys and views, sorts, and writes one `dynamic` vertex buffer in sorted order. Skipped when camera, worlds, visibility, budget and SH degree are unchanged.
- **Resolver row** `KHR_gaussian_splatting` (cvar `r.Splat.Enable`, 0 → OFF "r.Splat.Enable = 0: point cloud"):
  - T1 / T2 ON "GPU sort, <n> splats, SH degree <d>, not visible through transmission" (this task: "CPU sort, ..." FALLBACK until Task 4);
  - T0 FALLBACK "CPU sort, <n> of <total> splats";
  - budget below the total on T1 / T2: FALLBACK "<n> of <total> splats (r.Splat.MaxSplats)".
- `Extensions.cpp` flips to `Supported "F6b"`. Required and used files both render.
- **refgen.** `package.json` adds `"gltf-viewer-1.2.0": "npm:@khronosgroup/gltf-viewer@1.2.0"`; `render.mjs --renderer 1.2.0` serves it (with an import map for its bare `gl-matrix` import). 1.1.0 stays the default and its references are not re-rendered. For a model with splats: the geometry check counts splat primitives instead of faces; before capture it renders until no primitive has `sortPending` (limit 10 s = failure), then 3 more frames; `deterministicRerender` must be true.
- **Golden cases** (`tests/golden/f06b/cases.json`, 512 × 512):
  - *model*: `one_splat`, `sh1`, `sh2`, `sh3`, `quantized`, `lin_colorspace`, `srgb_and_lin`, `two_clouds_interleaved`, `close_splat`, and the mesh-free Khronos files (Blending, Depths, RotationsX / Y / Z, Scales, ScaledScales, ShGrid, MixedDegrees), with `r.Background=Color`, `r.Background.Color=0.25,0.5,0.75`, on vulkan and d3d11 vs the committed model PNG, with ≥ 4 generated probes each;
  - *scene* (own goldens + probes): MeshInSplats, SplatsInMesh, `opaque_overlap`, `cloud_glass_cloud`, `instanced`, `required`; `node_anim` and Animated at two times each; one `differsFrom` pair for the hidden node;
  - *cross*: every case vulkan vs d3d11;
  - *T0*: d3d11 FL10_0 own golden of `sh3`, ShGrid, `cloud_glass_cloud`, `many_10k` with `r.Splat.T0MaxSplats=2000`;
  - *sanity*: the 12 Khronos files in reference mode vs Sample-Viewer 1.2.0.
- **Sanity rule (no owner decision needed).** The threshold is the measured mean FLIP + 25 %, rounded up to 0.01, and at most 0.10, with the 1.2.0 deviation named in `thresholdReason`. For a case above 0.10, the model with `sample_viewer=True` must match the 1.2.0 reference (rendered with a colour background) at ≤ 0.02: that proves the listed deviations are the only difference, and the case is recorded as a known reference difference without a gate. If 1.2.0 cannot render deterministically in the installed Firefox, the sanity cases are dropped and the exact error goes into the worklist; the model cases remain the gate.

- [ ] **Step 0: Batch A review carry-overs** (own commit `fix(f6b): Batch A review findings`, before Step 1):
  - commit the medium-integrity runner as `scripts/run_medium.py` (Q1 below): usage `run_medium.py [--log <file>] [--cwd <dir>] [--temp <dir>] -- <command...>`; no fixed path in it; it creates its own empty layer directory and passes the child's exit code on. A unittest covers argument handling and the exit code. Name it in the gate commands of Task 6;
  - `engine/rhi/Rhi.h`: state the rule "after any `setPipeline`, set the compute bind groups again", and make Vulkan report the same validation error as D3D11 when a dispatch lacks them. Test: compute, graphics, the same compute pipeline without `setBindGroup`;
  - the f06b.t01 worklist row says that the temporary decode arrays are bounded by `r.Asset.MaxVertices`, and only the `SplatCloud` arrays by `r.Asset.MaxSplats`. No code change.
- [ ] **Step 1: Write the failing tests:**
  - `test_splat_math`: `splatKey` gives the committed values for 20 hand-computed inputs (0, denormal, overflow and NaN included), and for 10,000 random points its order equals `std::stable_sort` by descending float `d2`; `sortByKey` equals `std::stable_sort` for 0, 1, 255, 65,537 elements and all-equal keys; `splatView` equals the Python model's committed values for 20 splats (1e-4); `selectSplats` quotas, ties and `65536 × 4194304` without overflow;
  - `test_splats` (vulkan, d3d11, d3d11-fl10_0), validation 0 in each case: Review Focus 2, 3 and 5; `Renderer::fitCamera` of the 12 Khronos files equals the model's camera; an sRGB-swapchain-format target gives the UNORM result within 2 / 255 at probes with A = 1; a mesh-only scene has the F6 command count and `splatsDrawn = 0`; animating the node with a fixed camera changes the order; `r.Splat.Enable=0` equals the point-cloud render of the same file without the extension;
  - `test_capabilities` rows for all tiers; the golden manifest; refgen's `lib.test.mjs` cases for the splat check.
- [ ] **Step 2: Run them to verify they fail.**
- [ ] **Step 3: Implement.** Render the references (`node tools/refgen/render.mjs --renderer 1.2.0 ... --out tests/golden/ref/sample-viewer-f06b`), and look at `tests/golden/out/f06b/report.html`.
- [ ] **Step 4: Run the checks** (concurrent groups, own `--out-dir` each): `ctest -j 8`; `run_golden --phase f06b --update-hashes`, then again without the flag; `run_golden` f02 + f05; f03; f04; f06 (all hashes unchanged); `python -m unittest discover tests` and `node --test tools/refgen/test/`.
- [ ] **Step 5: Commit** `feat(renderer): KHR_gaussian_splatting pass, CPU sort, colour-space compositing`.

### Task 4: GPU radix sort and per-frame budgets

**Files:**
- Create: `engine/renderer/{SplatSort.h,SplatSort.cpp}`, `shaders/splat/{splat_gpu.hlsl,prepare.hlsl,sort_count.hlsl,sort_scan.hlsl,sort_scatter.hlsl}` + permutation files, `tests/unit/renderer/test_splat_sort.cpp`
- Modify: `engine/renderer/{Splats.h,Splats.cpp,CapabilityTable.cpp,CMakeLists.txt}`, `shaders/splat/splat_common.hlsli`, `shaders/library.json`, `Config/DefaultScalability.ini`, `docs/scalability.md`, `tests/unit/settings/test_scalability.cpp`, `tests/golden/f06b/cases.json`

**Interfaces:**
- Consumes: Task 2 compute, Task 3 `SplatRenderer`, `splatKey`, `selectSplats`.
- Produces:
```cpp
namespace eng::renderer {
inline constexpr uint32_t kMaxSortElements = 4194304;   // 4096 blocks x 1024 elements
class SplatSorter {                                      // generic uint32 key / uint32 value, stable, ascending
public:
    static Result<std::unique_ptr<SplatSorter>> create(rhi::IDevice&, const std::filesystem::path& shaderDir);
    Result<void> reserve(uint32_t elements);             // grows the scratch buffers
    // keys / values: Storage buffers in state ShaderRead on entry and exit; sorts [first, first + count) in place.
    Result<void> record(rhi::ICommandList&, rhi::BufferHandle keys, rhi::BufferHandle values, uint32_t first, uint32_t count);
};
}
```
- **Algorithm.** 8 passes of 4 bits (even, so the result ends in the input buffers). Per pass:
  1. *count*: one group of 256 threads per block of 1024 elements writes 16 digit counts, laid out digit-major (`digit · blocks + block`);
  2. *scan*: two-level exclusive prefix sum with groups of 256 (65,536 counters at the maximum = 256 × 256);
  3. *scatter*: per block, a groupshared bit mask per digit (32 uints × 16) filled with `InterlockedOr`; an element's local rank is the number of set bits before it, so the result does not depend on thread order (without atomics if Task 2 found them broken: 32 threads × 32 elements, each thread owning one word per digit); destination = scanned offset + rank.

  No wave ops and no float atomics. Every count comes from the CPU, so no indirect dispatch is needed.
- **`prepare.hlsl`** (one dispatch per run range): `splatKey` + `splatView` per element into the key, value and view buffers; the same maths as `SplatMath.cpp`, in `splat_common.hlsli`.
- **GPU data, built once per scene:** geometry 64 B per splat (position, opacity, covariance, SH0), SH 1-3 as packed halves (5 / 12 / 23 uints for degree 1 / 2 / 3); per scene and budget: `SplatRef` buffer; per frame: a `dynamic` instance table (world, rotation, offsets, degree). `splat_gpu.hlsl` reads `views[order[SV_InstanceID + first]]` with `first` from a cbuffer (never `firstInstance`: D3D and Vulkan disagree about it).
- `r.Splat.MaxSplats` and `r.Splat.SHDegree` are read every frame. A budget change replaces only the `SplatRef` buffer (deferred destroy), without a scene rebuild. A `createBuffer` failure is returned with the message suffix "(lower r.Splat.MaxSplats or r.Asset.MaxSplats)".
- The GPU path is the T1 / T2 default; `r.Splat.ForceCpu=1` selects Task 3's path. The resolver row becomes ON.

- [ ] **Step 1: Write the failing tests:**
  - `test_splat_sort` (vulkan, d3d11): for 1, 1023, 1024, 1025, 65,537 and 1,000,000 elements with random, all-equal, ascending, descending and `0xFFFFFFFF` keys, the GPU order read through `buffer_view` equals `sortByKey`; a sub-range leaves its neighbours untouched; ten sorts in one frame give validation 0;
  - keys from `prepare.hlsl` equal `splatKey` bit for bit for `many_10k` under 5 cameras and a non-uniform world matrix;
  - `test_compile_shaders`-side check: the dxbc disassembly of `prepare` has no `mad` in the key computation (shaderc `cross` path keeps `precise`), the SPIR-V has `NoContraction` there;
  - `test_splats`, added cases: Review Focus 4 (a 3-splat cloud × 65,536 instances × 2 nodes with `r.Splat.MaxSplats=1000`; the budget and `SHDegree` changed every frame for 30 frames, validation 0, `FrameStats::sceneRebuilds` 0);
  - scalability: row 3 equals the defaults; reference mode forces both values;
  - goldens: each model case also with `r.Splat.ForceCpu=1` vs the GPU render (≤ 0.005); `many_10k` at `r.Splat.SHDegree=0` `differsFrom` the default.
- [ ] **Step 2: Run them to verify they fail.**
- [ ] **Step 3: Implement.** If a backend's keys differ because of `precise` handling, fix the shader so that they match. The CPU order is the definition; a tolerance is not allowed.
- [ ] **Step 4: Run the checks:** the groups of Task 3 Step 4. The f06b renders that changed because T1 / T2 now use the GPU path get new hashes in this commit, with the CPU-vs-GPU FLIP as evidence.
- [ ] **Step 5: Commit** `feat(renderer): deterministic GPU radix sort for splats, per-frame splat budgets`.

---

## Batch C: Viewer, docs and phase gate

### Task 5: Viewer, bench scene, documentation (small)

**Files:** `apps/viewer/{Panels.h,Panels.cpp,main.cpp}`, `tests/viewer/{run_viewer.py,CMakeLists.txt}`, `scripts/{bench_scenes.json,bench_compare.py}`, `tests/unit/scripts/test_bench_compare.py`, spec §6.2 / §7.2 / §8, `docs/{scalability.md,gltf-extensions.md,facade-changelog.md}`, `README.md`

- **Viewer.** A "Splats" tab next to Material, shown when `SceneInfo::splatPrimitives > 0`: the checkbox `r.Splat.Enable`, sliders `r.Splat.SHDegree` and `r.Splat.MaxSplats` (both at the Console source), and the text `<drawn> / <total> splats, <splatCpuMs> ms CPU`. Log lines `viewer: splats <primitives> primitives, <count> splats` at load, and the existing cvar line on a change.
- **Bench.** `bench_scenes.json` gains `splats-1m-sg2` (vulkan, d3d11, `"baseline": "F6b"`, `build/f06b_bench/bench_1m.glb`, `--cvar sg.EffectsQuality=2`). A missing generated file is skipped by name with the command that creates it, and only for scenes with the new key `"generated": "<command>"`. `test_bench_compare.py` covers this.
- **Docs.** §6.2 gets the row `KHR_gaussian_splatting` (T0 FALLBACK, T1 / T2 ON) with measured T0 numbers; §7.2 records that the compression extensions are not ratified; §8 lists the six cvars; the EffectsQuality table in `docs/scalability.md` gets both columns.

- [ ] **Step 1: Write the failing tests:** ctest `viewer.splats.{vulkan,d3d11}`: on `sh3.gltf` the load line appears; dragging the SH slider to 0 logs `r.Splat.SHDegree = 0 (Console)` and changes a probe pixel; unticking Enable logs `r.Splat.Enable = 0 (Console)`; `test_scalability_doc` and `test_bench_compare` cases.
- [ ] **Step 2: Run them to verify they fail.**
- [ ] **Step 3: Implement.** Open Blending.glb and `bench_1m.glb` in the viewer on both backends, orbit, and record what was seen.
- [ ] **Step 4: Run the checks:** `ctest -R "viewer|settings"`; `python -m unittest discover tests`; `run_golden --phase f06b`.
- [ ] **Step 5: Commit** `feat(viewer): splat panel, 1 M splat bench scene, F6b docs` and push.

### Task 6: Phase gate, bench, worklist

**Files:** `docs/worklist.md`

- [ ] **Step 1: Prepare.** Fresh origin clone at `C:\tmp\f06bg` (CLAUDE.md final-gate rule, deleted afterwards): fetch tools and assets, configure, build Debug, then Release: 0 warnings in our targets. In its own clone `C:\tmp\f6b0`: the F6 baseline Release headless at `c0b4099`.
- [ ] **Step 2: Gate groups.** Each group is one command with its own output directory. Groups may run concurrently, and each result is recorded separately. While the stale implicit-layer registry value exists (Q1), every command that creates a Vulkan device (G1 to G9) runs through the medium-integrity runner: `python scripts/run_medium.py --log build/gate/<group>.log --temp build/gate/<group>_temp -- <command>`; its exit code is the command's:

  | Group | Command | Pass |
  |---|---|---|
  | G1 | `ctest --test-dir build/win-msvc -C Debug -j 8 -LE slow -E viewer` | 0 failed, 0 skipped |
  | G2 | `ctest ... -L slow` | 0 failed, 0 skipped |
  | G3 | `ctest ... -R viewer -LE slow` (needs the desktop: no other windowed test at the same time) | 0 failed, 0 skipped |
  | G4..G9 | `python scripts/run_golden.py --phase f02 \| f03 \| f04 \| f05 \| f06 \| f06b --build-dir build/win-msvc --out-dir build/gate/<phase>` | exit 0, no "not compared" line |
  | G10 | `python -m unittest discover tests` | OK |
  | G11 | `node --test tools/refgen/test/` | OK |
  | G12 | `python scripts/compile_shaders.py --library shaders/library.json --out build/gate/shaders` | 0 failed, the counts Task 4 recorded, msl PENDING-CI |
  | G13 | `python scripts/pack_shaders.py` on G12's spirv and dxbc output | every shader ≤ 64 keys per target; pbr spirv 20 / dxbc 40 |
  | G14 | ASan: `cmake -S . -B build/asan -DENG_ASAN=ON`, `cmake --build build/asan --config Debug`, `ctest --test-dir build/asan -C Debug -R "unit.asset.(bad\|splat)\|unit.settings.ini\|unit.rhi.shader_pack"` | 0 reports |
  | G15 | `python scripts/make_f06b_assets.py --check`; the model re-renders every committed model PNG byte-identically | clean |

  G1 + G2 + G3 together must list every test of `ctest -N`; compare the counts. Record the conformance counts from G1 (`unit.asset.conformance`): 0 unexpected.
- [ ] **Step 3: Bench, alone, under the lock** (Global Constraints), Release, 2560 × 1440:
  - `scripts/bench_compare.py` with A = F6, B = the gate binary, 5 × 300 frames: every F6 scene ≤ 10 %; a noisy pass (max / min > 1.25) is rerun whole;
  - `splats-1m-sg2` with validation off: ≤ 8.33 ms on vulkan and d3d11; also with validation on, at sg 0, 3 and 4, and with `r.Splat.ForceCpu=1` (reported, not gated);
  - `bench_1m.glb` on `--d3d11-feature-level 10_0`: ≤ 33.3 ms, with `splatCpuMs`.

  **Over the 8.33 ms budget:** first profile by elimination (`SHDegree=0`; a tiny viewport, which leaves prepare + sort; budget halved) and fix the dominant part inside `shaders/splat/` or `SplatSort.cpp`. Allowed: larger digits, culled elements removed before the sort, tighter quads. Not allowed: a changed order, image or budget number. If it is still over, the phase is BLOCKED (the only stop this plan foresees) with these numbers in the worklist.
- [ ] **Step 4: Worklist.** Rows f06b.t01..t06 and the f06b phase row, with the open items:
  - CI and Metal PENDING-CI (K2);
  - D3D12 goldens and compute backend at the F7 merge; F16 picking ignores splats;
  - splats in the transmission copy (F8); GLSL ES / WGSL splat shaders (F10 / F11: T1 WebGPU and GLES 3.2 need the GPU path, K-C);
  - compression extensions when ratified; the Khronos sample assets of PRs #322 / #332 when merged;
  - the Sample-Viewer 1.2.0 deviations and the sanity numbers.

  Copy the gate's `report.html` path into the row. Commit `docs(worklist): F6b gate evidence` and push `f06b-splat`.

---

## Open questions for the plan owner (Batch A, 2026-12-22)

**Q1. The Vulkan tests fail on this machine when they run elevated.** `HKLM\SOFTWARE\Khronos\Vulkan\ImplicitLayers` names `C:\Program Files (x86)\Epic Games\Epic Online Services\managedArtifacts\98bc04bc842e4906993fd6d6644ffb8d\EOSOverlayVkLayer-Win64.json`, and that file does not exist. The loader reports `loader_get_json: Failed to open JSON file ...` through the debug messenger, so `createDevice` exits 4. Evidence: the plain Task 1 gate `ctest --test-dir build/win-msvc -C Debug -j 8` gave 116 / 165; the 49 failures all use Vulkan (`build/f06b_t1/ctest_full.log`). It concerns every lane and every reviewer tree. The Task 2 gate (165 / 165) ran as medium-integrity processes with `VK_IMPLICIT_LAYER_PATH` = an empty directory (`build/f06b_t2/run_medium.py`, not committed; the loader ignores its variables in elevated processes). The plain command was not run on the Task 2 tree. Options:

- A: the owner of the machine removes the stale registry value (or reinstalls the overlay); every gate command then works as written. Recommended. No agent changed the registry.
- B: accept gates run through the medium-integrity runner; the helper then goes into `scripts/`.
- C: leave the machine as it is and report the Vulkan tests as failing.

**ANSWERED (plan owner, 2026-12-22): B.** Results from the medium-integrity runner are valid gate evidence: only a layer that is not installed is left out, and the validation layer stays on. The runner goes into `scripts/` (Task 3 Step 0). The registry value belongs to the user, who was told about it; agents do not change it.

**Q2. The viewer tests of two lanes disturb each other.** `tests/viewer/run_viewer.py` posts its input to the first window of class `eng.Window`, whichever process owns it. Evidence: `viewer.orbit` lost a different input in each of three runs, with an f07 `viewer.exe` seen running at two of the checks, and passed when no other viewer ran (`build/f06b_t1/ctest_rerun_*.log`). Input from this lane may also have reached f07's viewer. Options:

- A: `run_viewer.py` picks the window by the process id it started. Recommended; it is a shared file, so one lane should own the change.
- B: the lanes run `viewer.*` one at a time, under a lock like the bench lock.

**ANSWERED (plan owner, 2026-12-22): A, owned by F7** (its Task 3 Step 0, on `f07-d3d12`). Once F7 has pushed that change, copy its version of `tests/viewer/run_viewer.py` unchanged, so the later merge has no conflict. Until then a `viewer.*` test that fails while another lane's `viewer.exe` runs is rerun when none is open; report both runs.

**Q3. Windows runs the gate's windowless processes on the 8 efficiency cores only (2026-12-23, Tasks 5 and 6).** Evidence: a Python loop of 1.2 s CPU time took 8 to 9 s while about 15 cores were idle; `build/f06b_t5/qos.py` ran only on processors 16 to 23 (2.07 s for 0.28 s CPU) and, after opting out of the execution-speed throttling (`SetProcessInformation`, per process), on a performance core (0.25 s). `unit.renderer.settings.vulkan` took 537 s without the opt-out and 53 s with it, and the viewer tests ran into their 60 s limits. The Task 6 gate and bench therefore ran `scripts/run_medium.py` inside `build/f06b_t5/qosrun.py`, which opts out the processes it starts. That wrapper is not committed, so a reviewer's tree does not have it. A and B of every bench ran under it alike. No setting of the machine was changed. Options:

- A: `scripts/run_medium.py` does the opt-out itself (a shared file, so one lane should own the change); the gate results with the wrapper stand. Recommended.
- B: the owner of the machine finds what causes the throttling; the runner stays as it is.
- C: the runner stays as it is, and time limits that fail under throttling are reported.

**ANSWERED (plan owner, 2026-12-24): A.** `scripts/run_medium.py` opts every process of its job out of the throttling (per process, normal priority, no machine setting changed); the same file goes to every lane. The gate results that ran under `qosrun.py` stand. Do not use the wrapper any more.

**Before the final gate review (plan owner, 2026-12-24), Step 5 of Task 6:** F6 (accepted, `f198c16`) is merged into this branch; it changes the viewer, the viewer test driver, asset tests and docs, no engine code besides comments.
1. Build Debug incrementally; run every `viewer.*` test, `unit.asset.*` and `python -m unittest discover tests`. `viewer.captable` must pass without a rerun; keep its output.
2. Batch B review, minor findings: row f06b.t03 names MeshInSplats (FLIP 0.078, the model draws no mesh) as a deviation from the sanity rule (accepted); the Sample-Viewer 1.2.0 colour-background proof can be repeated from the repo (commit a script and its log, or the renders); the plan says that the model emulates an 8-bit fixed-function blend with the tie rule of the RTX 3070 Ti.
3. One more pass of `DamagedHelmet` and `reference-sg2` (F6 against F6b) under the lock, at most 2 hours of waiting in total. If no idle window comes, record the attempts. The passes already recorded that met the noise rule count, because both binaries ran interleaved under the same load; the final reviewer judges them.
