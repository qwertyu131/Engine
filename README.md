# Engine

Cross-platform, native-API glTF 2.0 renderer (C++20, CMake).

Design: `docs/superpowers/specs/2026-11-27-cross-platform-gltf-renderer-design.md`
Plans: `docs/superpowers/plans/`
Behaviour graphs (KHR_interactivity) in a host, the viewer and headless: `docs/interactivity.md`
Audio (`engine::audio`, optional, separate from the renderer) and the test program `audio_lab`: `docs/audio.md`

## Build (Windows, plain PowerShell)

Requirements: Visual Studio 18 2026 (MSVC), git, CMake >= 3.28 (the `Visual Studio 18 2026`
generator itself needs a CMake release that knows it; verified with CMake 4.3.2).

```powershell
cmake --preset win-msvc
cmake --build --preset win-msvc --config Debug
ctest --preset win-msvc -C Debug --output-on-failure
```

Linux / macOS (Ninja Multi-Config, clang):

```sh
cmake --preset linux-clang        # or macos-clang
cmake --build --preset linux-clang --config Debug
ctest --preset linux-clang -C Debug --output-on-failure
```

Linux needs some packages first, and has X11 and Wayland windows: `docs/linux.md`.

## Use as a library

```powershell
cmake --build build/win-msvc --config Release --target headless viewer engine_facade engine_audio
cmake --install build/win-msvc --config Release --prefix dist
```

`dist/` then holds the public headers (`include/engine`, plus Dear ImGui's `imgui.h`), one static library
(`lib/engine.lib`, every dependency inside), the CMake package, the shader packs, the two programs, the default ini files
and the licences of the dependencies. The audio library is a second library (`lib/engine_audio.lib`) with its own headers
(`include/engine/audio`); it is missing when the build has `-DENG_AUDIO=OFF`, and then the target `engine_audio` is not built either.
In your project:

```cmake
cmake_minimum_required(VERSION 3.28)
project(my_app LANGUAGES CXX)
find_package(Engine 1.0 REQUIRED CONFIG)          # -DCMAKE_PREFIX_PATH=<path to dist>
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE engine::facade)
```

`tests/install/consumer/main.cpp` is a complete small program: create a `eng::Renderer`, `loadAssetAsync`, `renderFrame`
until the asset is ready, `instantiate`, `readback`. Notes:

- `RendererDesc::shaderDir` is the folder of the `.shaderpack` files (`Engine_SHADER_DIR` in CMake); ship it with your
  program.
- A package holds one configuration. A Debug program needs a package installed with `--config Debug` (the MSVC runtime must
  match). Programs need C++23 and the Visual C++ runtime.
- Audio: `find_package(Engine 1.0 REQUIRED CONFIG COMPONENTS audio)` and `engine::audio`, see `docs/audio.md` and
  `tests/install/audio_consumer`. A program that does not ask for it gets nothing of it.
- The environment of the tests (`Cannon_Exterior.hdr`) is not installed. The installed programs use
  `r.IBL.Environment=builtin`; set the cvar to your own `.hdr` file.
- `docs/facade-changelog.md` (installed as `CHANGELOG.md`) lists every change of the public headers and the versioning rule:
  semantic versioning of the source interface, `engine/Version.h`. Handle unknown enumerators: they are MINOR additions.
  `python scripts/facade_api.py --check` compares the headers with the snapshot `docs/facade-api.txt`.

## Layout

| Path | Content |
|---|---|
| `engine/core/` | log, assert, cvar registry |
| `tools/golden/` | `golden` image diff CLI (NVIDIA FLIP + PSNR) and `golden_core` library |
| `apps/headless/` | `headless` offscreen render -> PNG (F0: `cpu` backend, `builtin:test-pattern` only) |
| `scripts/` | `run_golden.py` (headless -> golden -> report driver), `fetch_assets.py`, `gen_extension_list.py` |
| `tests/assets/` | `assets.lock.json` pins (sample assets commit, validator sha256, registry commit); fetched content is git-ignored |
| `tests/unit/` | doctest unit tests (one CTest entry per suite: `unit.<suite>`, plus `unit.all`) |
| `tests/golden/` | golden / headless CLI exit-code tests (`golden.cli.*`, `headless.cli.*`), fixtures (`fixtures/make_fixtures.py`), per-phase manifests (`<phase>/manifest.json`), committed references (`ref/<phase>/`) |
| `cmake/Dependencies.cmake` | pinned FetchContent dependencies |
| `cmake/Install.cmake` | `cmake --install` (see "Use as a library"); tests in `tests/install/` |

Options: `ENG_BUILD_TESTS` (ON), `ENG_ENABLE_ASSERTS` (`DEBUG_ONLY` default, `ON`, `OFF`).

## Golden image diff

```powershell
build\win-msvc\tools\golden\Debug\golden.exe compare --test a.png --ref b.png --out-diff diff.png [--threshold-flip 0.05] [--json r.json]
build\win-msvc\tools\golden\Debug\golden.exe batch --manifest manifest.json --out outdir
```

Exit codes: `0` all PASS, `1` at least one FAIL, `2` usage / IO error (in `compare`, also a size or
channel-count mismatch). `batch` writes `outdir/results.json` (schema in `tools/golden/Batch.h`;
paths relative to `results.json`) and one `<case>.diff.png` FLIP heatmap per compared case.
Visual report (self-contained HTML, images embedded, works offline):
`python tools/golden/report.py --results outdir/results.json --out outdir/report.html`.
Python tests: `python -m unittest discover tests`.
The golden targets are compiled as C++23 (`std::expected`); `engine` stays C++20.

## Headless render + golden run

```powershell
build\win-msvc\apps\headless\Debug\headless.exe --backend cpu --scene builtin:test-pattern --width 256 --height 256 --out tp.png [--cvar name=value]... [--bench N]
python scripts/run_golden.py --phase f00 --build-dir build/win-msvc --config Debug
```

`headless` exit codes: `0` ok, `2` usage / IO error (also unknown `--cvar` or rejected value),
`3` backend not available in this build (F0 has only `cpu`). `--bench N` prints
`frame_ms_avg=<ms> frame_ms_p95=<ms>`. `run_golden.py` renders every case of
`tests/golden/<phase>/manifest.json`, runs `golden batch` and `report.py`, and writes
`tests/golden/out/<phase>/{results.json,report.html}`; its exit code is golden's.

## Gaussian splatting

`KHR_gaussian_splatting` files render on every backend (GPU sort on T1 / T2, CPU sort of at most 65,536 splats on T0).
The viewer has a Splats tab for them; the settings are listed in spec section 8. The bench scene with 1,000,000 splats
(236 MB) is generated, not committed:

```powershell
python scripts/make_f06b_assets.py --bench build/f06b_bench
build\win-msvc\apps\viewer\Release\viewer.exe --backend vulkan build\f06b_bench\bench_1m.glb
```

`scripts/bench_compare.py` skips the scene `splats-1m-sg2`, by name, while that file is missing.

## Test assets and glTF-Validator

```powershell
python scripts/fetch_assets.py [--only sample-assets|interactivity-assets|validator|environments|splat-tests] [--verify]
python scripts/gen_extension_list.py   # regenerates docs/gltf-extensions.md
```

`fetch_assets.py` makes a shallow, blob-filtered, sparse checkout of KhronosGroup/glTF-Sample-Assets
at the commit pinned in `tests/assets/assets.lock.json` (`Models/` without screenshots: 1.3 GB working tree, 2.2 GB on disk with `.git`)
into `tests/assets/glTF-Sample-Assets/`, a second one of KhronosGroup/glTF-Test-Assets-Interactivity (the
KHR_interactivity conformance tests and six showcase models, used by the `unit.interactivity` tests) into
`tests/assets/glTF-Test-Assets-Interactivity/`, and downloads the pinned glTF-Validator release
(sha256-checked) into `tests/assets/tools/`. Re-running is idempotent (`up to date`, no download);
`--verify` checks the pins offline. The verified extension list is `docs/gltf-extensions.md`.
