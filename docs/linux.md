# Linux

The library, `headless` and `viewer` build and run on Linux with the Vulkan backend. The viewer opens an X11 or a Wayland
window (plan F12, `docs/superpowers/plans/2026-12-27-f12-linux.md`).

## What is tested

Everything below passes on lavapipe, Mesa's Vulkan driver for the CPU, in GitHub
Actions (`.github/workflows/linux-gfx.yml`, Ubuntu 26.04, clang 20): the unit tests, the golden images, and the window and
viewer tests on Xvfb, with and without the window manager openbox, and on a headless weston.

`sg.1` to `sg.4` of phase f08 are compared with the common references `ref/f08/sg.<n>.png`, because their Vulkan references show the
filter of the NVIDIA driver.

`sg.0.vulkan` renders with `r.Texture.MaxAnisotropy=1` on lavapipe and is compared with an RTX 3070 Ti render with the same setting
(`tests/golden/f12/anisotropy`), without the differences of one step. The threshold is 0.01, as everywhere; the measured value is
0.0051. The case differs there for three reasons, and none that was found is a fault of the renderer:

- *The anisotropic filter.* Vulkan leaves its samples to the driver. The setting takes it out, so this case does not test the filter
  on lavapipe. f05 `sg.all.2` to `.4`, f06 `TransmissionTest.q0` and f08 `sg.1` to `sg.4` still use it.
- *One step of 255 in 52 % of the pixels.* Mesa decodes sRGB texels with a cubic polynomial and filters 8-bit textures with 8-bit
  weights, the two sample textures at slightly different places or levels, and the last pass of the RTX (its curve or the write to
  8 bits, not separated) rounds up later than at one half. The plan, Task 12, has the numbers.
- *3928 pixels that differ by more than 2.* With one colour per texture 47 are left, so they come from sampling textures on steep,
  distant and alpha-masked surfaces. WARP, the software device of D3D11, differs from the RTX at 2712 pixels, nearly all of them also
  here.

`scripts/ci/golden_mutants.py` runs in the full set and proves that the case still finds a wrong render: exposure 5 % higher, shadows
on, specular on, a bilinear upscale, 52 % in place of 50 % and SSAO each FAIL. Two small changes stay below the threshold (measured
on the RTX): `r.IBL.Resolution=16`, and the diffuse light from the irradiance map in place of spherical harmonics.

**NOT VERIFIED:** a Linux GPU driver, a desktop compositor (GNOME, KDE), WSL, another distribution or compiler.

## What a push starts

`linux-gfx.yml` runs for a push to `main`, to a phase branch (`f*`) and to a lane of any phase (`lane/**`), and for a pull request
into `main`, when a file of its `paths` list changed: engine, apps, headers, shaders, `shaderc`, tests, CMake files, scripts. A
push of documents only does not start it, but `ci.yml` has no such list: on `main` and `f*` it runs for every push without
`[skip ci]`. GitHub takes the workflow from the pushed commit, so a branch without this version of the
file keeps its old rule until it merges it.

- A lane starts 10 jobs: `window`, `build` in 8 shards (every ctest entry without a window) and `golden` with the smoke set of 12
  images. That takes about 30 to 36 minutes. The first run of a branch may take longer: it downloads the Ubuntu packages, unless
  `main` has them in its cache.
- A phase branch and `main` start `ci.yml` as well. A lane does not. GitHub ran 20 jobs of this repository at a time, and later ones
  waited: with `ci.yml` next to it a full golden set took 51 minutes (run 52652315917).
- `main`, the branches `lane/f12-gate-*` and `[golden full]` run the full golden set: 8 jobs more.
- A new push cancels the run of the older push to the same branch. Runs of other branches go on.

Markers in the message of the last commit of the push, the only message that counts:

| Marker | Effect |
|---|---|
| `[skip ci]` | starts no workflow and cancels none |
| `[ci window]` | only the job `window`; a full run of an earlier push goes on |
| `[golden full]` | the full golden set |
| `[ci window] [golden smoke]`, `[ci window] [golden full]` | the job `window` and that golden set, no `build` |

The markers work for pushes; a pull request always gets the 10 jobs (but `[skip ci]` holds there too). The triggers for `main` and
for pull requests have not run yet: NOT VERIFIED before the first merge to `main`.

## Build

Packages of Ubuntu 26.04, as far as the CI image does not have them already (`scripts/ci/setup_linux_gfx.sh` installs them, with the test tools, from the package snapshot of one
day; it is for a CI machine, because it may downgrade packages):

```sh
sudo apt install git python3 cmake ninja-build clang-20 libvulkan-dev vulkan-validationlayers spirv-tools pkg-config \
    libxcb1-dev libxcb-xkb-dev libxkbcommon-dev libxkbcommon-x11-dev libwayland-dev wayland-protocols
```

```sh
python3 scripts/fetch_shader_tools.py   # the pinned DXC, into third_party/tools
python3 scripts/fetch_assets.py         # sample models and environments; the viewer's default environment is one of them
cmake --preset linux-clang -DCMAKE_C_COMPILER=clang-20 -DCMAKE_CXX_COMPILER=clang++-20 -DENG_REQUIRE_RHI_BACKENDS=vulkan
cmake --build --preset linux-clang --config Debug
ctest --preset linux-clang -C Debug -LE window
```

The configure step leaves out what it has no tools for, and says so. A complete build has none of these messages:

| Message | Missing | Without it |
|---|---|---|
| `Vulkan headers not found` | `libvulkan-dev` | no Vulkan backend. With `ENG_REQUIRE_RHI_BACKENDS=vulkan` this is an error |
| `shaderc and the shaders are not built: no DXC` | `scripts/fetch_shader_tools.py` | no shaders, so no renderer tests |
| `engine_platform (windows) is not built` | a window library, `wayland-protocols` or `pkg-config` | no viewer; `headless` works |

The Vulkan headers should be 1.4.341, as on Windows; another version gives a warning about the licence files. Ubuntu 24.04 has
1.3.275 and is used in CI only for the build without Vulkan.

`shaderc` on Linux compiles the targets `spirv` and `msl`. The other targets end with exit code 2.

## Window system

`eng::platform::Window::create` (and so the viewer) chooses in this order:

1. `WindowDesc::system`, set by the host.
2. The environment variable `ENG_WINDOW_SYSTEM`: `x11` or `wayland`. Another value is an error.
3. Wayland, when `WAYLAND_DISPLAY` is set and the compositor draws title bars (`xdg-decoration`); else X11, when `DISPLAY` is
   set. The log says why: `window: wayland unavailable (<reason>), using x11`.

A choice by 1 or 2 has no fallback. On a compositor without title bars of its own a chosen Wayland window has none either.

Differences between the two (`include/engine/Window.h` has the details):

| | X11 | Wayland |
|---|---|---|
| Position of the window | as on Windows | always 0, 0 |
| Minimise and restore | need a window manager | restore has no effect; `minimized()` only when the compositor tells it |
| Hidden window with vsync | draws on (seen on Xvfb) | the frame has no back buffer; the viewer draws the frame of a screenshot again, for at most 10 s |
| Window of `viewer --compare` | X11 | X11, through XWayland |

The window libraries are linked dynamically. `headless` links none of them.

## Run

```sh
build/linux-clang/apps/headless/Debug/headless --backend vulkan --scene tests/assets/glTF-Sample-Assets/Models/Box/glTF-Binary/Box.glb --out box.png
ENG_WINDOW_SYSTEM=x11 build/linux-clang/apps/viewer/Debug/viewer --backend vulkan
```

- `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json` selects lavapipe (package `mesa-vulkan-drivers`; the name of the file
  can differ, `dpkg -L mesa-vulkan-drivers` lists it).
- The platform layer of the ini files is `Config/Linux/Linux*.ini`. The repository has none: the defaults hold.
- The window tests need a display and are left out above (label `window`). On a machine without one:
  `xvfb-run -a -s "-screen 0 1280x720x24 -noreset" ctest --preset linux-clang -C Debug -L window` (packages `xvfb`, `xdotool`,
  `x11-utils`). `unit.platform.x11_wm` and `viewer.resize.vulkan` need a window manager in that display as well.
- Golden images on lavapipe have rules of their own, `tests/golden/f12/lavapipe.json`; `scripts/ci/golden_lavapipe.py` applies
  them.

WSL 2 can show X11 and Wayland windows on Windows 11, so the steps above should work there; nobody has tried it.

## Not there yet

`cmake --install` has no rules on Linux, so there is no package of the library for other projects.
