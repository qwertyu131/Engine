# F11 spike: the engine in the Android emulator (2026-12-27)

Plan F11 Task 2. Workflow `.github/workflows/android-emulator.yml`, runs 52166330309, 52167562064 and 52168622651 (green) on GitHub's `ubuntu-24.04`.
**No Android phone was used.** The processor is x86_64, and the GPU is Mesa's CPU driver behind the emulator's gfxstream layer.

| What | Value |
|---|---|
| Emulator | revision 37.3.10 (build 16970787), pinned in `scripts/ci/android_sdk_pins.json` since 2026-12-31, KVM, `-gpu software`, boots in 22 s |
| System | `system-images;android-35;default;x86_64` revision 2: Android 15, `AE3A.240806.019`, userdebug, 4 KB pages |
| Vulkan | llvmpipe (LLVM 21.1.8), Mesa 26.2.0-devel, API 1.3.0, loader 1.3.0 |
| Validation | layer 1.4.341 from `/data/local/debug/vulkan` (needs `adb root`), with `VK_EXT_layer_settings` and `VK_EXT_debug_utils` |
| OpenGL ES | ES 3.1 through ANGLE on SwiftShader; ES 3.2: `EGL_BAD_CONFIG`, "no ES 3.2 support" |
| OpenGL ES, the guest's own ANGLE (`adb shell setprop persist.graphics.egl angle`; added 2027-01-01, run 53057922655) | EGL 1.5, ES 3.2 on llvmpipe, with debug output; the driver of the engine's tests and goldens; `docs/caps/gles-android-emulator.json` |
| Engine | `headless` (Debug, API 29, dynamic) in the shell: tier 2, sync validation on; `docs/caps/vulkan-android-emulator.json` |

## Render cases

The 12 smoke cases of plan F12 Task 8 with their own references and thresholds, compared by `golden` on the device. In the
second and third run every `headless` ended with 0, so the validation layer reported nothing; in the first the texture of `textured-cube`
was not on the device (the script's fault). All runs gave the same FLIP values to the last digit.

| Phase | Case | FLIP | Limit | Within |
|---|---|---|---|---|
| f02 | `triangle.vulkan` | 0.0263 | 0.01 | **no**, see below |
| f02 | `textured-cube.vulkan` | 0.0024 | 0.01 | yes |
| f02 | `pbr-spheres.vulkan` | 0.0054 | 0.03 | yes |
| f03 | `DamagedHelmet.vulkan` | 0.0252 | 0.05 | yes |
| f03 | `AlphaBlendModeTest.vulkan` | 0.0243 | 0.05 | yes |
| f04 | `anim.AnimatedColorsCube.t0.900.vulkan` | 0.0222 | 0.05 | yes |
| f04 | `anim.BrainStem.t24.416.vulkan` | 0.0233 | 0.05 | yes |
| f06 | `CubeVisibility.t0.000.vulkan` | 0.0057 | 0.01 | yes |
| f06b | `MixedDegrees.sanity` | 0.0999 | 0.1 | yes |
| f08 | `hdr.force.DamagedHelmet.vulkan` | 0.0085 | 0.01 | yes |
| f08 | `taa.DamagedHelmet.n16.vulkan` | 0.0075 | 0.01 | yes |
| f08 | `cluster.512.shadow.vulkan` | 0.0048 | 0.01 | yes |

`triangle.vulkan`: 3053 of 4096 pixels differ, each by exactly 1 of 255. The clear colour 0.1 is 25.5 of 255; llvmpipe rounds it
to 26, the hardware of the reference to 25, and the case's probes allow both. That points to the driver and not to Android (inferred: not
compared with lavapipe on Linux yet), so F12 Task 8 should meet it too, and it has the rule for it (an override with the found cause). Until then `scripts/ci/android_smoke.py` lists
the case as known and allows only a difference of 1 per pixel. No reference, hash or threshold was changed.

`MixedDegrees.sanity` has 0.0001 left to its limit.

## Answers for the plan

- **Finding 11:** the emulator filters `RGBA32_FLOAT`, so it cannot test the fallback for GPUs that do not.
- **Finding 14, now verified:** `supportedCompositeAlpha` is 8 (`INHERIT` only), and the surface formats are `RGBA8` (UNORM and
  sRGB), `R5G6B5`, `RGBA16_FLOAT` and `A2B10G10R10`: no `BGRA8`. The swapchain of today would fail on both. Task 3 changes both.
- **Swapchain:** at least 6 images, present modes mailbox and FIFO.
- **Finding 10:** BC, ETC2 and ASTC are all reported (the emulator decodes ASTC itself), and the engine takes BC first. Task 6 has
  to switch BC off to test ASTC and ETC2.
- **Finding 19, now verified:** ES 3.1 at most by default. The guest's own ANGLE, tried for Task 9, has ES 3.2.
- **`VK_KHR_maintenance5` is missing,** and the engine ran without it.
- **CI time:** 12 cases take about 2 minutes with validation in Debug; the whole job about 5 minutes with cached downloads.

## Not run

arm64 on Android (only the CPU tests on an arm64 Linux machine), a window or swapchain, OpenGL ES code of the engine (it comes
with F10), ASTC / ETC2 textures, audio, the 37 GPU entries of ctest (Task 4), Vulkan 1.1 and 1.2 devices, and any real GPU.
