# Web build

The engine libraries compile to WebAssembly with a pinned Emscripten (plan F10 Task 11). The WebGPU and the
WebGL2 backend run in Firefox (their tests, Task 12b), and `headless` renders there with WebGPU (Tasks 13 and 15). The
renderer runs natively on OpenGL ES 3.2 and on 3.0, the version of WebGL2 (Task 13-G: `headless --backend gles --gles-version 300`),
and `headless --backend webgl2` renders in Firefox. `apps/web` is the viewer as a web page (Task 16).

## The viewer in a page

```
cmake --build build/web-webgpu --target web_site        # or build/web-webgl2
```

makes `build/<preset>/site`: `index.html`, `app.js`, `files.js`, `style.css`, `config/`, `environments/`, and `webgpu/` or `webgl2/` with the
program and its shader pack. Any web server can serve the directory; it needs no special headers. For a site with both backends copy the
two `site` directories into one: a user loads one program and one pack. The browser must have JSPI (`WebAssembly.Suspending`) and a secure
context for WebGPU (`https:` or `localhost`). Tested: Firefox 162 on Windows.

| Address | Meaning |
|---|---|
| `?backend=auto` | the default: WebGPU when the browser gives a device, else WebGL2. `webgpu`, `webgl2`: this one, or a message with a button for the other |
| `?model=<URL>` | a `.glb`, or a `.gltf` whose files lie beside it, of the same site. Another origin is refused |
| `?cvar=<name>=<value>` | a setting, any number of them. `r.Viewer.Validation=1` turns the checks of the backend on |

A model comes in by `?model=`, by the buttons Open and Folder, or by a drop: a `.glb`, or a `.gltf` with its files or its folder. Files of
several folders may be dropped together: a file that is not where the `.gltf` names it is looked for by its name. The files stay in the page.
A model that cannot be shown gives a message with its name, and the old one stays.

**Controls** (button Help): mouse as in the desktop viewer; one finger turns, two move and zoom, a double tap shows the whole model; keys of the
canvas: arrows, Shift + arrows, `+`, `-`, F, Space, and O, P, H for the buttons, N for the next panel and Escape out of it. A window of
1000 x 620 and more with a mouse has the panels of the desktop viewer; a smaller one, a touch screen and a high pixel density have the panel
of the Android app, beside the image or under it. "Save" in the section Scalability keeps the settings in the storage of the browser. The
first visit with a touch screen starts at Medium, on WebGL2 at Low.

**Loading** shows a bar: download, images, geometry, textures, environment, shader programs (`RendererDesc::onProgress`). The page stays alive
meanwhile: the program waits for the browser between two images, two textures, two filter passes, and while a program is linked. The 3D view
stands still, because all of a load is one call. A model that stands still is not drawn again, and a hidden page draws nothing.

**A lost device** (WebGPU) or context (WebGL2) gives a message with the reason. The viewer starts again once by itself with the same model,
camera, time, variant and lights; after that a button does it.

`ABeautifulGame` (glTF, 29 MB), Release, Firefox 162 headless with a new profile, RTX 3070 Ti, `tests/web/measure_viewer.mjs`, 3 runs:

| | WebGPU | WebGL2 |
|---|---|---|
| page opened to program running | 1.0 to 1.1 s | 1.8 s |
| page opened to model on the screen | 10.6 to 10.7 s | 32.8 to 34.0 s |
| longest frame while it loads | 9.5 to 9.6 s | 30.9 to 31.9 s |
| longest time without an answer of the page | 0.62 to 0.63 s | 0.62 to 0.70 s |
| `.wasm` raw / gzip / brotli | 4.95 / 2.17 / 1.76 MB | 4.96 / 2.17 / 1.75 MB |
| `.js` of the program | 131 / 33 / 29 KB | 144 / 35 / 31 KB |
| shader pack | 2.69 MB / 393 KB / 57 KB | 1.63 MB / 228 KB / 43 KB |

The longest frame is one call of `webFrame`; the page answers in it. Without the wait for the link (`GlesContextWeb.cpp`) the page would stand
still for 16.6 s on WebGL2. `Cannon_Exterior.hdr` is another 1.6 MB, the page itself 32 KB (10 KB with brotli).

**Test:** `ctest -R web.viewer` in both web builds (the site must be built), with a mouse, with the keyboard, and with the touch emulation of
Firefox as a phone, a phone on its side and a tablet. It has no skip. `ENG_WEB_SHOTS=<dir>` keeps pictures of the page.

## Time to the first frame

`ToyCar`, 512 x 512, Release, Firefox 162 headless with a new profile, RTX 3070 Ti, from the start of the page to the PNG (plan F10 Task 14b,
three runs): **WebGPU 4.9 to 5.0 s, WebGL2 18.3 to 18.6 s**. The target of 10 s is missed on WebGL2. About 16 s are the links of two
programs: Firefox compiles GLSL ES through ANGLE to D3D11 and links one program after the other (no `KHR_parallel_shader_compile`). One
lit program takes about 3 s without extensions, 6 s with clearcoat, sheen, specular, iridescence or anisotropy (LAYER), 9 s with transmission,
volume or diffuse transmission (TRANS), 15 s with both. A scene pays once per kind of material that it has.

An `.hdr` environment is filtered on the GPU (`ibl` in the log: 0.8 s). A WebGL2 context without `EXT_color_buffer_float` filters it on one CPU
thread, 111 s for the default environment; the log and the capability row `IBL` say so.

## Tools

```
python scripts/fetch_web_tools.py                         # into third_party/tools (git-ignored)
```

It unpacks Emscripten 7.0.5 (709 MB archive, 1.9 GB unpacked) and the emdawnwebgpu port (`webgpu.h` for the browser), both
pinned by SHA-256 in `third_party/tools/tools.lock.json`. For several source trees set the environment variable
`ENG_WEB_TOOLS_DIR` to one shared directory, for the fetch and for the first configure. `--archive-dir <dir>` takes the
archives from there after a hash check. Also needed on `PATH`: Python 3, Node (tested: 26.13, it runs the tests), Ninja.

The lock file has the Windows archive only. Linux (CI) comes with plan F10 Task 18.

## Build and test

```
cmake --preset web-webgl2                                 # or web-webgpu; Ninja, Release, build/<preset>
cmake --build build/web-webgl2
ctest --test-dir build/web-webgl2 -j 8                    # the CPU suites, under Node
```

On Windows start the tests through `python scripts/run_medium.py -- ctest ...`, as every test run of this repository. The
tests need the assets of `scripts/fetch_assets.py`.

CMake 4.2.0 to 4.2.5 and 4.3.0 to 4.3.2 print a warning of Emscripten about shared libraries. The build has none.

The presets set `ENG_RHI_WEBGPU` or `ENG_RHI_GLES`. Shaders are not compiled here: the web build takes them from a host build
with `ENG_WEB_SHADERS` ON (for WebGPU `ENG_RHI_WEBGPU` is enough). `ENG_HOST_BUILD_DIR` names it (default
`build/win-msvc`). The tests read its `shaders/wgsl.shaderpack` or `shaders/glsl-es300.shaderpack` and `shaders_rhi_test/` when
they run, so build the targets `shaders` and `rhi_test_shaders` of the host first; a missing file is a failure. Shaders that are
older than their sources are a line `web: warning: ... is older than ...` of the browser tests: the test still runs, with the
old shaders.

## How it is built

`cmake/Web.cmake` is the toolchain file. It finds the tools and sets the flags for all code, third-party libraries included:

| Flag | Why |
|---|---|
| `-fwasm-exceptions` (C and C++, compile and link) | C++ exceptions, and `setjmp` / `longjmp` in libjpeg-turbo |
| `-sJSPI` | C++ can wait for a JavaScript promise: `wgpuInstanceWaitAny` (`tools/webtest/await_probe`) |
| `-sALLOW_MEMORY_GROWTH -sMAXIMUM_MEMORY=4GB -sSTACK_SIZE=1MB` | large models; the default stack is 64 KB |
| `-O2 -DNDEBUG` | the only configuration (Release) |

All third-party libraries of the native build compile without a change of their sources: draco, KTX-Software (Basis
transcoder), libwebp, libjpeg-turbo, meshoptimizer, fastgltf, simdjson, simdutf, MikkTSpace, Dear ImGui. libjpeg-turbo has
its SIMD part off on every platform. No glTF extension is lost.

**There are no threads.** `eng::jobs::kThreads` is false. `JobSystem()` then has no workers: `submit()` queues a job and the
owner runs it with `pump(budgetMs)`. A job is never cut, so one large glTF file blocks for its whole load.
`AsyncLoader::wait()` runs the queued jobs itself, and `Renderer::pollAssets()` runs one of them per call. In the viewer the callback
`RendererDesc::onProgress` suspends such a call (JSPI) so that the page can react. The CPU image based lighting runs on the calling thread and gives
the same bytes.

## Tests under Node

`tests/unit/web_pre.js.in` mounts the source tree into the file system of each test program at its own path. Temporary files
stay in the memory file system.

| Tests | Need | Without threads or processes |
|---|---|---|
| `unit.asset.*`, `unit.scene.*`, `unit.settings.*`, `unit.interactivity.*` | asset files | the mounted source tree; every case runs |
| tests that write files (log, config, async loader) | a temporary directory | `/tmp` in memory |
| `unit.jobs`: 6 cases of worker threads (submitters, order with one worker, destructor, cancel, exception, `pump` with workers) | threads | skipped: `doctest::skip(!eng::jobs::kThreads)`; the inline cases run |
| `unit.asset.async`: 8 cases of parallel loads, a function on the worker, cancel in a running load and a job system that stops | threads | skipped in the same way; the inline case and the file cases run |
| `unit.scene.picking`: brute force comparison | threads for speed only | the same work, on the calling thread |
| `unit.renderer.ibl_cpu`: 1 thread against 8 | threads | both sides use the calling thread, so the bytes are equal by construction; the native run is the real check |
| `unit.install_paths` | the file of the running program | not registered |
| `unit.asset.conformance` | starts the glTF-Validator | not registered; the native run covers the loader |
| golden, shader compiler and renderer tests | processes, host tools, a GPU | not registered; in the browser: `run_golden.py --mirror`, see below |
| RHI suites | a GPU | `web.rhi.webgpu` and `web.rhi.webgl2` in Firefox, see below |

A test selector that matches nothing passes in CTest. Use `--no-tests=error`. The core suites are `unit.log`, `unit.assert`,
`unit.cvar`, `unit.jobs`, `unit.golden`, `unit.headless` and `unit.all`; there is no `unit.core`.

## Programs in Firefox

`tools/webtest/run.mjs` runs a program of the web build in the installed Firefox as if it were a native one: `main()` gets the
arguments, stdout and stderr are passed on line by line, and the exit code is the program's.

```
python scripts/run_medium.py --timeout 900 --temp build/f10/tmp -- node tools/webtest/run.mjs \
  --module build/web-webgpu/tests/unit/web_test_program.js --backend webgpu -- exit 0
```

- Link the program with `eng_web_program(<target>)` and register it with `eng_add_web_test(...)`, both in
  `cmake/WebTest.cmake`. The tests have the CTest label `browser`.
- `--assets <dir or file>` (more than once) copies files into the memory file system, `--out <dir>` copies the program's files back,
  both at their absolute host path. Paths in the program arguments have to be absolute.
- The first line on stderr, `web: {...}`, is the report: Firefox version, mode, `isFallbackAdapter`, WebGL2 renderer, limits.
- `--mode auto` takes the first mode of `launch.mjs` that has the hardware adapter.
- Exit codes of the harness: 77 = no Firefox or no hardware adapter, with the reason (CTest: Skipped); 124 = `--timeout`; 1 =
  a trap, an uncaught exception, an error in a callback, or a Firefox that ended or did not start; 2 = usage error.
- The program is entered once, through `main`. Each run has a new profile, which is deleted afterwards.
- `eng_add_web_test(... REQUIRED ...)` makes exit 77 a failure instead of Skipped.

## RHI suites in Firefox

```
python scripts/run_medium.py --timeout 1200 --temp build/f10/tmp -- ctest --test-dir build/web-webgpu -R web.rhi --no-tests=error -V
```

`-R web.rhi` runs `web.rhi.webgpu` in `build/web-webgpu` and `web.rhi.webgl2` in `build/web-webgl2`. Both are `REQUIRED`: without
Firefox, without the hardware adapter or without a device they fail. A case that ends without one assertion fails the run too.

### WebGPU

`web.rhi.webgpu` runs `rhi_unit_tests --rhi-backend=webgpu`: the same cases as the native `unit.rhi.webgpu`, and one more for
the browser. The window cases use the canvas of the page and read what it shows. What differs from the native Dawn, and what the
backend does about it:

| In the browser | In the code |
|---|---|
| WGSL has no `precise`; the compiler fuses and reorders float operations | `shaders/common/exact.hlsli`, only for `wgsl` |
| The port gives `WGPU_QUERY_SET_INDEX_UNDEFINED` to the browser as a number, a validation error | each timer pass writes both timestamps (`WgpuQueries.cpp`) |
| The validation error of a shader has no text of the compiler | `createShader` adds the messages of `getCompilationInfo`, in the browser only |
| The port sets `onuncapturederror` on a lost device again, and Firefox then never frees it: a page gets 64 devices | `engFreeWhenLost` (`WebGpuDevice.cpp`) |
| A surface texture is there or an error, never "Outdated" | the retry is tested with `failSurface` (`WgpuTesting.h`) |

A GPU time of 0 fails two cases (`gpuFrameMs ...`); Firefox 162 does not round the timestamps.

### WebGL2

`web.rhi.webgl2` runs `rhi_unit_tests --rhi-backend=gles-es300`, 47 cases: those of the native `unit.rhi.gles-es300` without the last
four rows of this table, and two for the browser (70 devices one after the other while the first one stays alive; a swapchain on a
canvas that is not the one of the device). These cases of the suites `rhi.device` and `rhi.gles` do not run there. The program
prints them at its start; the table is `kNotRun` in `tests/unit/rhi/test_main.cpp`.

| Not run | Why |
|---|---|
| `test_compute.cpp`, 7 cases: `compute: a dispatch with allocTransient uniforms`, `compute: a draw's vertex stage reads`, `compute probe`, `premultiplied blending`, three `compute errors` | compute shaders and storage buffers need OpenGL ES 3.2. Blending has the case `gles: straight and premultiplied blending` |
| `test_dynamic_buffer.cpp`, 2 cases: `dynamic buffers`, `updateBuffer contract` | the shader reads a storage buffer. `gles: transient ranges and the copies of dynamic buffers` and `gles: updateBuffer outside a frame` cover the rest |
| `gles es320 caps`, 3 cases | for OpenGL ES 3.2 |
| `gles: a texture that has the GL name of a destroyed one` | Emscripten never gives a name out again, so the case would show nothing |
| `gles: a window that has another size than the swapchain` | the swapchain sets the size of its canvas |
| `gles: two windows` | a WebGL2 context belongs to one canvas |
| `gles: the mips of an sRGB texture are those of D3D11` | no D3D11 in a browser |

WebGL2 has no debug output: errors come from `glGetError` at the end of a pass and of a frame. Firefox has no timer query, so
`gpuFrameMs` is 0; its case checks that. doctest also counts the cases of the other suites as skipped.

### Needed

Needed: Puppeteer in `tools/refgen` (`npm ci` there), or `ENG_REFGEN_DIR` with the `tools/refgen` of another tree. Tests of the
harness: CTest `web.harness` and `web.program`, or `node --test "tools/webtest/test_*.mjs"` with a built `web_test_program`.
`node --test tools/webtest/` finds no test and still passes. `tools/webtest/adapter_control.mjs` shows that
`isFallbackAdapter` tells the hardware adapter from the software one.

`web.renderer.splat_sort.webgpu` (plan F10 Task 13) runs `renderer_splat_sort_tests` in the same way: the GPU splat sort, and the
sort keys of `shaders/splat/prepare.hlsl` against the C++ ones, bit for bit.

## Golden images in Firefox

```
cmake --build build/web-webgpu --target headless
python scripts/run_medium.py --timeout 7200 --temp build/f10/tmp -- python scripts/run_golden.py --phase f02 \
  --build-dir build/win-msvc --mirror webgpu --partner-dir tests/golden/out/f02
```

`--mirror webgpu` and `--mirror webgl2` render the cases of a phase with `headless` of the web build (`--web-build-dir`, default
`build/web-<backend>`) and compare each with the accepted D3D11 render of the host build. The rules are in the docstring of
`scripts/run_golden.py`, "Web mirrors"; the bounds are in `tests/golden/f10/mirror_<backend>.json`. f02 passes with
`webgpu`; the other phases wait for plan F10 Tasks 14 and 17, and `webgl2` too (its bounds: Task 17).

`tools/webtest/webheadless.mjs` is the program behind it. It takes the arguments of `headless`, writes the same files and has the
same exit codes:

```
node tools/webtest/webheadless.mjs --module build/web-webgpu/apps/headless/headless.js -- \
  --backend cpu --scene builtin:test-pattern --out a.png
```

A GPU backend also needs `--shader-dir <host build>/shaders`. With `--serve` one Firefox renders many cases, each in a new page.
A browser that gives no report within `--report-timeout` (120 s) after its start ends the run with exit code 124.

## Audio

The presets build `engine::audio` (`docs/audio.md`, "In a browser"). Its JavaScript is `engine/audio/web/`, which every program that
links the library gets as a `--js-library`.

| Tests | Where | What runs |
|---|---|---|
| `unit.audio.*` (16 suites) | Node | the engine with the offline, null and scripted devices. Not there: miniaudio's own devices (`MA_NO_DEVICE_IO`), `audio_lab`; skipped: the cases of a second thread, and one of the processor's clock, because without threads a sleep is a busy loop; the case of the processor's denormal flag, which WebAssembly does not have |
| `web.audio` | Firefox | `tests/web/audio/test_audio.mjs`: gesture, sound, microphone, permission, errors |
| `web.audio.steady` | Firefox | 30 s of sound without a gap; it needs a quiet machine, so a default run does not have it. With no other work on the machine: `ctest --test-dir build/web-webgpu -C steady -L steady` |

No test makes a sound or opens a real microphone: `tests/web/audio/firefox.mjs` says how. A missing Firefox fails these tests, it does
not skip them. The library adds 0.58 MB to the `.wasm` (0.26 MB with gzip) and 15 KB to the JavaScript (Release, with Opus): measured once on
2026-12-29 against a small program that is not in the repository, so repeat it with a program of your own before you rely on it. Only
`web-webgpu` was built with audio; `web-webgl2` has the same setting and was not tried.

## Waiting for a promise

Rules with their measurements: plan F10 Task 11, "As built, Step 0". In short: a wait is legal only below `main` or a
promising export, never in a callback that JavaScript calls; wait in slices of 1 ms. While a call is suspended no other one may enter the
program: `apps/web/app.js` makes every call in one loop, and the listeners of the canvas only queue events (`WebWindow.cpp`).
