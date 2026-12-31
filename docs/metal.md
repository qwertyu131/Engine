# Metal: macOS and iOS

The library, `headless` and `viewer` build for macOS with a Metal backend; for iPhone and iPad there are the library and a small
app, `apps/ios_smoke` (plan F13, `docs/superpowers/plans/2026-12-27-f13-metal.md`).

## What is tested

**No Mac, iPhone or iPad was used.** Every result comes from GitHub Actions (`.github/workflows/metal.yml`): macOS runs on the
`Apple Paravirtual device` of a hosted arm64 runner, iOS in the simulator. GitHub does not promise that device. These words are used,
and no others:

| Word | Meaning |
|---|---|
| COMPILED | Apple's compiler accepted it; nothing ran |
| PASS (paravirtual, CI) | ran on the paravirtual device with API validation on |
| PASS (simulator, CI) | ran in the iPhone and in the iPad simulator |
| NOT VERIFIED (hardware) | nobody has run it on a device of Apple |

| Part | Result |
|---|---|
| Unit tests of the CPU part, the RHI and the renderer; Cocoa window, viewer | PASS (paravirtual, CI) |
| Golden images: every Vulkan case of f02 to f09 and f16 | PASS (paravirtual, CI). The numbers of the last full run are in `docs/worklist.md`, "F13 gate evidence" |
| `ios_smoke` for a device | COMPILED |
| `ios_smoke` on an iPhone and an iPad simulator: one model, several sizes | PASS (simulator, CI), with the option `ENG_METAL_SIMULATOR` (below) |
| MetalFX spatial | macOS: PASS (paravirtual, CI). iOS: COMPILED |
| MetalFX temporal | COMPILED, runtime NOT VERIFIED: the paravirtual device does not support it |
| Everything on a real Mac, iPhone or iPad | NOT VERIFIED (hardware), phase F15 |

Not measured or not tried at all: frame times, a screen with a scale of 2 or a wide gamut, a second screen, Split View and Stage
Manager on an iPad. Shader validation (`MTL_SHADER_VALIDATION=1`) runs for two test programs, `unit.rhi.metal` and
`unit.reference.metal`; its result is an annotation of the job `cpu` and fails nothing.

**Golden images.** Metal has no hash baseline. A case is compared with the reference image and the probes of its Vulkan case; the
thresholds are the same. 62 cases ignore differences of one step of 255 (`tests/golden/f13/metal.json`, each with its measured
reason): 0.5 is stored as 128 here and as 127 on the RTX 3070 Ti of the references. Three of them are the FSR1 cases, whose larger
differences come from the mip bias that Metal does not have before macOS 26. In `sg.0`, `sg.2`, `sg.3` and `sg.4` of f08 the
anisotropic filter explains most of the larger differences; without it 605 to 879 of 230400 pixels still differ by more than 2, and
their cause is not known.

## Requirements

- macOS 13.3 or iOS 16.3. `std::format` of a floating-point number needs them.
- A GPU of the family Mac2 or Apple4. Another one is refused with exit code 3: `metal: '<name>' has neither family Mac2 nor Apple4`.
- Xcode 16.4 or newer. With Xcode 26 the Metal compiler may be a separate component: `xcodebuild -downloadComponent MetalToolchain`.

## Build for macOS

The shaders are HLSL, and their compiler DXC has no macOS build. So the MSL text is made on Linux or Windows, and Apple's compiler
makes the libraries on the Mac. The artifact `msl` of a `metal` run on GitHub holds both trees; or, on Linux or Windows with a built
`shaderc`:

```sh
for list in shaders tests/unit/rhi/shaders; do
  python3 scripts/compile_shaders.py --library "$list/library.json" --targets msl --msl-platform macos \
      --shaderc <path of shaderc> --out "msl/macos/${list//\//_}"
done
```

Then on the Mac:

```sh
python3 scripts/fetch_assets.py
cmake --preset macos-clang "-DENG_PREBUILT_MSL_DIR=$PWD/msl/macos/shaders" -DENG_REQUIRE_RHI_BACKENDS=metal
cmake --build --preset macos-clang --config Debug
ctest --preset macos-clang -C Debug -j 1
build/macos-clang/apps/headless/Debug/headless --backend metal --scene tests/assets/glTF-Sample-Assets/Models/Box/glTF-Binary/Box.glb --out box.png
build/macos-clang/apps/viewer/Debug/viewer
```

Without `ENG_PREBUILT_MSL_DIR` the configure step says `metal: no MSL tree (ENG_PREBUILT_MSL_DIR); GPU tests are not built`; with
`ENG_REQUIRE_RHI_BACKENDS=metal` that is an error. The directory `tests_unit_rhi_shaders` has to be next to the one that is named.

## Build for iOS

`bash scripts/ci/build_ios.sh ios-device` or `ios-simulator`, with the trees in `msl/ios/`. Nothing is signed: to install the app on an
iPhone or iPad, a developer account and a signature are needed, which this project does not have.

- The device of the simulator reports no family above Apple2. `ENG_METAL_SIMULATOR=ON` accepts it, in simulator builds only (plan F13,
  D11); its limits are assumed. A pass there says something about the app and the layer, not about a device.
- There is no `platform::Window` on iOS. A host brings its own layer: `NativeWindow{layer, nullptr, WindowSystem::MetalLayer}`.

## In a host

- **Validation.** Metal reads `MTL_DEBUG_LAYER=1` when the process creates its first device. With `RendererDesc::validation` and
  without the variable, creation fails with exit code 4. Our programs set it themselves (`apps/common/MetalValidation.h`). A wrong call
  then aborts the process; the handler turns that into exit code 4.
- **The window** (`platform::Window`) belongs to the main thread. Keys are places on a US keyboard, and Control and Command are both
  `Key::Ctrl`. A dead key types nothing.
- **Swapchains** are BGRA8, UNORM or SRGB.
- **`r.Upscaler.MipBias`** needs macOS 26 or iOS 26 (docs/upscalers.md, "MetalFX").
- **GPU time of a frame:** the paravirtual device gives 0 for some very small frames.
- **Known difference:** a filter tap past the corner of a cube face goes to one texel here, where D3D and Vulkan take the mean of
  three. Measured on the paravirtual device; NOT VERIFIED (hardware).

## What a push starts

`metal.yml` runs for a push to `main`, to a phase branch (`f*`) and to a lane of any phase (`lane/**`), and for a pull request into
`main`, when a file of its `paths` list changed. `[skip ci]` in the message of the last commit starts nothing. A new push cancels the
run of the older push to the same branch.

| Job | Machine | When | Measured |
|---|---|---|---|
| `msl` | Ubuntu 26.04 | always | about 20 minutes |
| `cpu`: build, all tests, the smoke set of 12 images | `macos-15` | always | 32 to 40 minutes |
| `build-macos-26`: build only, newer Xcode | `macos-26` | not on a gate branch | 7 to 8 minutes |
| `ios` | `macos-15` | when a file changed that iOS builds use, and on a gate branch | 23 to 26 minutes |
| `golden`, 4 parts: all golden images | `macos-15` | on `main` and on `lane/f13-gate-*` | see the worklist |
| `probe`: what the device can do | `macos-15`, `macos-26` | by hand only | |

- The account has at most 5 macOS jobs at a time, for all branches together. A job that gets no machine within about 15 minutes is
  cancelled by GitHub, and the run is red: that is NOT RUN, not a failure of the code.
- The triggers for `main` and for pull requests, and the start by hand, cannot run before the file is on `main`: NOT VERIFIED.

## Not there yet

`cmake --install` has no rules for macOS, and there is no framework for iOS and no `.app` of the viewer.
