# Android

The engine builds for Android 10 (API 29) and newer with the NDK, for `arm64-v8a` (phones) and `x86_64` (emulator). It draws with
Vulkan. OpenGL ES comes with phase F10 (plan F11 Tasks 9 and 10).

**No Android phone was used.** Everything below was checked on Google's emulator (Android 15, the app
also on Android 10), whose GPU is Mesa's CPU driver.
Frame rates, the drivers of real phones, heat and the cost of a rotated screen are not verified.

## Build

You need NDK r29 (`ANDROID_NDK_ROOT`), CMake, Ninja, Python 3 and the shaders of a Linux or Windows build: the Android build never
compiles shaders, and the SPIR-V is the same on every platform.

```sh
cmake --build --preset linux-clang --config Debug --target shaders   # or win-msvc: <build dir>/shaders
cmake --preset android-vulkan -DENG_BUILD_TESTS=OFF                  # x86_64: android-vulkan-x64
cmake --build --preset android-vulkan --config Release --target eng_viewer
```

| CMake variable | Meaning |
|---|---|
| `ENG_PREBUILT_SHADER_DIR` | a directory with `shaders/` and `shaders_rhi_test/` of another build; the tests and `headless` need it |
| `ENG_ANDROID_STATIC_PROGRAMS` | links the test programs statically, so that the CPU tests run on a Linux kernel without Android |

## The app

`apps/android` is a small viewer: one finger turns the model, two move it, a pinch zooms, a double tap goes
back to the start view, and "Open" shows a `.glb` file of the phone.
`scripts/build_apk.py` packs it with the tools of the SDK and a JDK, without Gradle; its help text has every option.

```sh
python3 scripts/build_apk.py --lib arm64-v8a=<build dir>/.../libeng_viewer.so --shaders <dir with spirv.shaderpack> \
    --model <file.glb> --deps <build dir>/_deps --ndk "$ANDROID_NDK_ROOT" --sdk "$ANDROID_HOME" --work build/apk --out engine-viewer.apk
adb install engine-viewer.apk
```

The key that signs it is made on the spot: good for installing by hand, not for a store. CI keeps an APK of every run of the
workflow `android-emulator` (artifact `engine-viewer-apk`).

A host of its own passes its `android_app*` as `WindowDesc::nativeApp`, and gives the renderer a new window with
`Renderer::setWindow` when Android takes the old one away. `apps/android/main.cpp` shows both.

## Devices

| Device | What the engine does |
|---|---|
| Vulkan 1.3, or 1.2 with `VK_KHR_dynamic_rendering` | the same path as on a desktop |
| Vulkan 1.1 or 1.2 | render passes; the same images |
| no `VK_KHR_maintenance5` (most phones) | a point list gets a vertex shader that writes `PointSize` |
| no BC textures (phones) | KTX2 textures become ASTC 4x4, else ETC2, else RGBA8 |
| Google's emulator | objects get no debug names: its driver can crash on them |

`RendererDesc::vulkanVersionCap = 11` (`headless --vulkan-version 1.1`) tries the 1.1 path on any device.

## Tests

| Workflow | When | What |
|---|---|---|
| `android.yml` | changes of code or tests on `claude/f11-*` | both builds, the CPU tests on Linux servers |
| `android-emulator.yml` | changes of engine, app or shaders | the app (start, touch, open, home, rotate, reopen; on Android 10 all but open) and 12 render cases |
| `android-gpu.yml` | a commit with `[ci android-gpu]` in its message | every GPU test and every Vulkan golden case |

`scripts/android_run.py` runs one program of an Android build on the connected device, with the arguments and the exit code that it
has everywhere else. `tests/golden/f11/emulator.json` lists the golden cases that are over their limit on the emulator, each with
its cause.
