# Web build

The engine libraries compile to WebAssembly with a pinned Emscripten (plan F10 Task 11). There is no web backend and no
browser viewer yet: plan F10 Tasks 7 to 16.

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

The presets set `ENG_RHI_WEBGPU` or `ENG_RHI_GLES`. CMake reports them as unused until the backends exist. Shaders are not
compiled here: the web build takes its shader packs from a host build.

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
`AsyncLoader::wait()` runs the queued jobs itself. `Renderer::pollAssets()` does not call `pump()` yet (plan F10 Task 16),
so `loadAssetAsync` finishes only through `waitForAsset`. The CPU image based lighting runs on the calling thread and gives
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
| golden, shader compiler, RHI and renderer tests | processes, host tools, a GPU | not registered; in the browser from plan F10 Tasks 12b and 15 |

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
- `--assets <dir>` (more than once) copies files into the memory file system, `--out <dir>` copies the program's files back,
  both at their absolute host path. Paths in the program arguments have to be absolute.
- The first line on stderr, `web: {...}`, is the report: Firefox version, mode, `isFallbackAdapter`, WebGL2 renderer, limits.
- `--mode auto` takes the first mode of `launch.mjs` that has the hardware adapter.
- Exit codes of the harness: 77 = no Firefox or no hardware adapter, with the reason (CTest: Skipped); 124 = `--timeout`; 1 =
  a trap, an uncaught exception, an error in a callback, or a Firefox that ended or did not start; 2 = usage error.
- The program is entered once, through `main`. Each run has a new profile, which is deleted afterwards.

Needed: Puppeteer in `tools/refgen` (`npm ci` there), or `ENG_REFGEN_DIR` with the `tools/refgen` of another tree. Tests of the
harness: CTest `web.harness` and `web.program`, or `node --test "tools/webtest/test_*.mjs"` with a built `web_test_program`.
`node --test tools/webtest/` finds no test and still passes. `tools/webtest/adapter_control.mjs` shows that
`isFallbackAdapter` tells the hardware adapter from the software one.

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
promising export, never in a callback that JavaScript calls; wait in slices of 1 ms.
