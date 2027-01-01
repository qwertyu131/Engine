# Android

The engine builds for Android 10 (API 29) and newer with the NDK, for `arm64-v8a` (phones) and `x86_64` (emulator). It draws with
Vulkan, or with OpenGL ES 3.0 to 3.2 where Vulkan does not start.

**No Android phone was used.** Everything below was checked on Google's emulator (Android 15, the app
also on Android 10), whose GPU is Mesa's CPU driver.
Frame rates, the drivers of real phones, heat and the cost of a rotated screen are not verified, nor is any sound: the emulator runs
without sound and without a microphone.

## Build

You need NDK r29 (`ANDROID_NDK_ROOT`), CMake, Ninja, Python 3 and the shaders of a Linux or Windows build: the Android build never
compiles shaders, and the shader packs are the same on every platform.

```sh
cmake --build --preset linux-clang --config Debug --target shaders   # or win-msvc: <build dir>/shaders
cmake --preset android-vulkan -DENG_BUILD_TESTS=OFF -DENG_RHI_GLES=ON  # x86_64: android-vulkan-x64
cmake --build --preset android-vulkan --config Release --target eng_viewer
```

The presets `android-gles` and `android-gles-x64` build only OpenGL ES. A Linux build makes the GLSL packs for it with
`-DENG_GLES_SHADERS=ON`.

| CMake variable | Meaning |
|---|---|
| `ENG_PREBUILT_SHADER_DIR` | a directory with `shaders/` and `shaders_rhi_test/` of another build; the tests and `headless` need it |
| `ENG_ANDROID_STATIC_PROGRAMS` | links the test programs statically, so that the CPU tests run on a Linux kernel without Android |

## The app

`apps/android` is the viewer for phones and tablets: one finger turns the model, two move it, a pinch zooms, a double tap goes
back to the start view. The button "Open" shows a `.glb` file of the device; other apps can hand one over ("Open with").

The button "Panel" opens the panels of the desktop viewer for fingers, one section at a time: Asset, Scalability, Lights,
Animation (if there is one), Material, Frame, Capabilities, Device, Splats or Interact for a model that has them, and Audio. Everything to tap has at
least 48 dp. In a window of 600 dp or more the panel lies beside the image, else under it, never over it. It follows a turned
screen, split screen, a fold and another density without a restart.

The first start sets the scalability groups to Medium, or to Low on a tier 0 device; "Save" in the section Scalability keeps other
choices. The app takes the first backend of the build that starts, Vulkan before OpenGL ES; if that is not the first one, the
reason is in the log and in the panel. A file that cannot be shown leaves the model on the screen, and the reason stays in the panel.

The section Audio starts the sound system when it is opened for the first time, not before. It plays a computed
test sound at the model and up to a minute of what the microphone recorded, and it switches HRTF, echo cancellation, noise suppression
and gain control. `RECORD_AUDIO` is the app's only
permission. It is asked for when the user taps "Start the microphone", and everything else works without it. While the
microphone is open a mark stays on the image, with the panel closed too. In the background the app is silent, and the microphone is
closed for good: it opens again only by another tap. How a program of your own does this is in [audio.md](audio.md).

`scripts/build_apk.py` packs it with the tools of the SDK and a JDK, without Gradle; its help text has every option.

```sh
python3 scripts/build_apk.py --lib arm64-v8a=<build dir>/.../libeng_viewer.so --shaders <dir with spirv, glsl-es300 and glsl-es320.shaderpack> \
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

| no usable Vulkan, OpenGL ES 3.2 | tier 1, started with the scalability groups at Medium |
| no usable Vulkan, OpenGL ES 3.0 or 3.1 | tier 0: reduced shaders, started at Low |
| OpenGL ES without `GL_KHR_debug` or 3.2 | works, but validation stops with exit code 4 |

`RendererDesc::vulkanVersionCap = 11` (`headless --vulkan-version 1.1`) tries the 1.1 path on any device.

## Tests

| Workflow | When | What |
|---|---|---|
| `android.yml` | changes of code or tests on `lane/f11-*` and `lane/f17-*` | both builds, the CPU tests on Linux servers |
| `android-emulator.yml` | changes of engine, app or shaders | the app on Android 15 and 10 (start, touch, panel, audio with a refused microphone, open, from another app, home, rotate, a tablet's screen, reopen), 12 render cases and the tests of the audio library |
| `android-gpu.yml` | a commit with `[ci android-gpu]` in its message | every GPU test and golden case, Vulkan and OpenGL ES 3.0 and 3.2 |
| `android-gpu.yml` | a commit with `[ci android-gles]` in its message | the same, only OpenGL ES |

The OpenGL ES tests use the ANGLE of the emulator's Android on its Vulkan driver (`adb shell setprop persist.graphics.egl angle`),
because the emulator's own OpenGL ES ends at 3.1 and has no debug output. The app runs on both.

`scripts/android_run.py` runs one program of an Android build on the connected device, with the arguments and the exit code that it
has everywhere else. `tests/golden/f11/emulator.json` lists the golden cases that are over their limit on the emulator, each with
its cause; `emulator-gles.json` those of OpenGL ES.
