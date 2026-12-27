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
| `unit.asset.async`: 7 cases of parallel loads, cancel in a running load and a job system that stops | threads | skipped in the same way; the inline case and the file cases run |
| `unit.scene.picking`: brute force comparison | threads for speed only | the same work, on the calling thread |
| `unit.renderer.ibl_cpu`: 1 thread against 8 | threads | both sides use the calling thread, so the bytes are equal by construction; the native run is the real check |
| `unit.asset.conformance` | starts the glTF-Validator | not registered; the native run covers the loader |
| golden, shader compiler, RHI and renderer tests | processes, host tools, a GPU | not registered; in the browser from plan F10 Tasks 12 and 15 |

A test selector that matches nothing passes in CTest. Use `--no-tests=error`. The core suites are `unit.log`, `unit.assert`,
`unit.cvar`, `unit.jobs`, `unit.golden`, `unit.headless` and `unit.all`; there is no `unit.core`.

## Waiting for a promise

Rules with their measurements: plan F10 Task 11, "As built, Step 0". In short: a wait is legal only below `main` or a
promising export, never in a callback that JavaScript calls; wait in slices of 1 ms.
