# refgen — glTF-Sample-Viewer reference images (spec K-B)

Renders the "truth" images that F3 reference mode (`r.ReferenceMode=1`) is compared against.
It drives the official Khronos sample renderer (`@khronosgroup/gltf-viewer`, WebGL2) in a
the machine's installed **Firefox** through Puppeteer (WebDriver BiDi, throw-away profile;
no browser is downloaded — user decision 2026-11-27: no Chrome on this machine). Output: `tests/golden/ref/sample-viewer/<Model>.png`
(8-bit RGB, 512x512) plus `settings.json`, which records every fixed parameter.

## Setup (once)

```powershell
cd tools/refgen
npm ci                                   # exact versions from package-lock.json
python ../../scripts/fetch_assets.py --only sample-assets   # models under tests/assets/
```

`.puppeteerrc.cjs` sets `skipDownload: true`, so `npm ci` downloads no browser. Firefox is found at
`C:\Program Files\Mozilla Firefox\firefox.exe` (override: `--firefox <exe>` or `REFGEN_FIREFOX`). `node_modules/` and `.cache/` are git-ignored.

## Run

```powershell
node tools/refgen/render.mjs --models DamagedHelmet,MetalRoughSpheres,NormalTangentTest,AlphaBlendModeTest,TextureCoordinateTest --out tests/golden/ref/sample-viewer
node tools/refgen/render.mjs --models all --out <dir>          # every model in tests/assets
node --test tools/refgen/test/                                 # unit tests for the pure helpers
```

Options: `--width/--height` (default 512), `--mode auto|firefox-headless|firefox-headed-offscreen`
(default `auto` tries them in that order and uses the first whose probe render passes all checks),
`--settings <file>` (default `<out>/settings.json`, merged by model name across runs), `--use-punctual`
(plan F3 Task 7: KHR_lights_punctual on, Sample-Viewer's own default; write those references into their own
directory, `tests/golden/ref/sample-viewer-punctual`, whose `settings.json` records `usePunctual: true`).

Timestamped references (plan F4 Task 6): `--times "<Model>=t1,t2;<Model>=t1"` renders those models at those times
instead of t = 0 (models without an entry keep the t = 0 render; every timed model must be in `--models`). Each time
must be a finite decimal number > 0: the timer is set with `AnimationTimer.setFixedTime(t)` and refgen asserts
`elapsedSec() === t` before and after the capture (1.1.0 returns `fixedTime || wallclock`, so t = 0 cannot be set this
way; the t = 0 render pauses the timer instead). Output `<Model>@<t>.png` with `t` as written; the `settings.json`
entry of that name records `time`, `timeText`, `animationIndices` and `timeMechanism: "setFixedTime"`. A timed render
whose two renders differ (`deterministicRerender` false) is a failure. The animated set:

```powershell
node tools/refgen/render.mjs --models "$(python scripts/gen_anim_subset.py --refgen-models)" `
  --times "$(python scripts/gen_anim_subset.py --refgen-times)" --out tests/golden/ref/sample-viewer-anim
```

The `sample-viewer/` and `sample-viewer-punctual/` references are not touched by it (a t = 0 re-render of
DamagedHelmet in the same build of refgen is byte-identical to `sample-viewer/DamagedHelmet.png`).

Splat references (plan F6b Task 3): `--renderer 1.2.0` serves `@khronosgroup/gltf-viewer` 1.2.0 (package alias
`gltf-viewer-1.2.0`), the first version that renders `KHR_gaussian_splatting`; the default stays 1.1.0, whose output did
not change (a new render of DamagedHelmet is byte-identical to `sample-viewer/DamagedHelmet.png`). `--models` also finds
`tests/assets/gltf-splat-tests/<name>.glb`. A model with splats renders until the sort worker of every splat primitive is
done (more than 10 s is a failure), and its two renders must be equal. `--background r,g,b` (display values) renders a
colour instead of the environment map. The splat set:

```powershell
node tools/refgen/render.mjs --renderer 1.2.0 --out tests/golden/ref/sample-viewer-f06b `
  --models Blending,Depths,RotationsX,RotationsY,RotationsZ,Scales,ScaledScales,ShGrid,MixedDegrees,Animated,MeshInSplats,SplatsInMesh
```

1.2.0 is a sanity reference for splats, not the truth: it multiplies the colour of the splat layer by its alpha twice,
cuts splats at a 3 sigma box and drops splats whose 3 sigma exceeds half the smaller viewport side.
`scripts/f06b_splat_model.py --sample-viewer` reproduces the splats of these images; the model without that option follows
the README of the extension and is what the golden phase f06b gates on. `scripts/f06b_sample_viewer_proof.py` (its header
has the two commands) renders and compares both with a colour background; its last output is
`tests/golden/f06b/sample_viewer_proof.txt`.

Exit codes: `0` all models written, `1` at least one model failed (nothing written for it),
`2` setup error (bad arguments, missing model, download/sha256 failure, no launch mode worked;
the last case also writes `<out>/refgen-failure.json` with every attempt's error output).

## Fixed settings (recorded in settings.json)

Values follow the glTF-Sample-Viewer app defaults (`KhronosGroup/glTF-Sample-Viewer@8be3925`,
`src/main.js`, `src/logic/viewer_store.js`), except punctual lights, which plan F0 Task 7 turns off.
Parity with the app is by value, not by code path: the app at that commit drives a newer renderer
than the 1.1.0 npm package (it calls `uniformEnvironmentColor` and
`AnimationTimer.setTimeOverride`/`clearTimeOverride`, which 1.1.0 does not have), so the same
values are applied through the 1.1.0 API.

| Setting | Value |
|---|---|
| Renderer | `@khronosgroup/gltf-viewer` 1.1.0 (= glTF-Sample-Renderer tag v1.1.0, `d59d1d6`), draco3d 1.5.7 |
| Browser | Firefox 161.0 (installed; `firefox.exe` ProductVersion 161.0, checked 2026-11-28) via Puppeteer 25.17.0; mode `firefox-headless`: headless Firefox works on this machine (`settings.json` `browser.launchMode` = `firefox-headless`, `launchAttempts` = `[{mode: firefox-headless, ok: true}]`, in both `sample-viewer/` and `sample-viewer-punctual/`). An earlier Firefox 160.0.1 run failed to start headless (exit code 0, `*** You are running in headless mode.`) and used `firefox-headed-offscreen`; `--mode auto` still falls back to it. Output is bit-identical to the earlier Chrome 157 render (same sha256 for all 5 PNGs, both via ANGLE D3D11 on the RTX 3070 Ti). Firefox reports a sanitised WebGL renderer string. |
| Environment | `Cannon_Exterior.hdr` (Sample-Viewer default, index 0) from glTF-Sample-Environments `low_resolution_hdrs` @ `3a030b5`, sha256-checked |
| Environment rotation | 90 deg ("+Z") |
| Background | environment map rendered and blurred (Sample-Viewer default) |
| Clear colour | `[0, 0, 0, 1]` float RGBA (app value when no colour is selected). Not visible while the environment map is rendered, which covers the whole background |
| Tonemap | Khronos PBR Neutral |
| Exposure | 1.0 |
| IBL | on, intensity 1.0 |
| Punctual lights | **off** |
| Camera | `applyTransformHierarchy`, then `UserCamera.resetView` default fit camera on the rest pose, yfov 45 deg, aspect width/height, no orbit |
| Scene | `gltf.scene ?? 0` |
| Animation | as the app: every animation that does not overlap an earlier one (`gltf.nonDisjointAnimations`), sampled at t = 0 (timer paused, `elapsedSec() == 0`; `setFixedTime(0)` is not used because `fixedTime \|\| wallclock` treats 0 as unset). Models without animations render in rest pose |
| Material variant | none |
| Context | WebGL2, `alpha: false`, `antialias: true` (as the app); 3 frames rendered before readback |
| Model file | `glTF-Binary/*.glb` if present, else `glTF/*.gltf` |

## Checks per model

A model counts as rendered only if: no page error, console error or failed/4xx request occurred;
`gatherStatistics` reports meshCount > 0 and faceCount > 0; pixel std-dev >= 2.0; the readback is
the expected size; and the model is visible. Visibility: after the reference capture, the same
camera renders the environment only (a copy of the scene object with no root nodes is swapped in,
because the renderer caches drawables per scene object). At least 1% of the pixels must differ from
that frame by more than 8 in some RGB channel (`modelCoverage` in settings.json). The environment
frame is taken after the capture, so it cannot change the reference pixels. Each model is rendered twice; `deterministicRerender` in settings.json says
whether both renders were byte-identical.

## Known observations

- The fit camera needs world transforms: like the app (`applyLoadedGltf` in `src/main.js`), the
  generator calls `scene.applyTransformHierarchy` before `UserCamera.resetView`. Without it, models
  with node transforms (e.g. `MetalRoughSpheres`) are framed from untransformed extents.
- `MetalRoughSpheres.png` was checked against the asset's own `screenshot/screenshot.png` at the
  pinned Sample-Assets commit (same layout: silver spheres in front, gold spheres behind).
- `DamagedHelmet.png` was checked visually against the Sample-Viewer's own Playwright snapshot
  `tests/__screenshots__/default-model-chromium-darwin.png` (same framing, orientation, background).
- The references above were produced on an RTX 3070 Ti via ANGLE/D3D11. Another GPU can differ in
  the last bits; F3 comparisons use FLIP thresholds, not byte equality.
