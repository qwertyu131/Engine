# Facade changelog (spec K-D)

The library facade is `include/engine/*.h`. Hosts (`apps/headless`, `apps/viewer`, later other applications) use only
these headers and link only the CMake target `engine::facade`; `tests/unit/scripts/test_facade_includes.py` checks both
mechanically. The facade is frozen from F7 (semver; every change after that is a versioned entry here). Changes before
the freeze are logged below.

## F3 (plan F3 Task 4): first version

Headers:

| Header | Content |
|---|---|
| `Renderer.h` | `eng::Renderer`, `RendererDesc`, `NativeWindow`, `Image` |
| `AssetHandle.h` | `AssetHandle`, `SceneHandle` |
| `Scene.h` | `AssetInfo`, `SceneInfo` (read-only information; the scene graph stays inside the engine) |
| `Camera.h` | `Camera` (look-at + perspective, world space, +Y up) |
| `Settings.h` | `Settings` (the cvar registry: `set` / `find` / `forEach` / `registry`) |
| `CVar.h` | the cvar system (moved from `engine/core`; spec §8 settings are part of the public API) |
| `Result.h` | `eng::Error`, `eng::Result` (moved from `engine/core`) |
| `rhi/Types.h`, `rhi/DeviceCaps.h` | RHI value types (`Backend`, `Format`, ...) and `DeviceCaps` (moved from `engine/rhi`; `Renderer::caps()` returns them, as the plan's interface says) |
| `Window.h` | `eng::platform::Window` (moved from `engine/platform`; the viewer's window) |

The moved headers keep forwarding headers at their old paths, so engine-internal code is unchanged.

The plan's interface (`create`, `loadAsset`, `instantiate`, `fitCamera`, `setCamera`, `renderFrame`, `readback`,
`settings`, `resize`, `caps`) is implemented as written. Additions, each needed by a host that moved to the facade:

| Addition | Why |
|---|---|
| `RendererDesc::vsync`, `debugUi`, `shaderDir`, `assetDir` | the viewer's present mode and ImGui overlay; the shader library of the `shaders` build step; the built-in scenes' assets |
| `loadAsset("builtin:<name>")`, `static builtinScenes()` | the F2 built-in scenes stay available behind the facade (plan F3 Task 4) |
| `static compiledBackends()` | `--help` and backend checks of both apps |
| `setActiveScene(SceneHandle)` | `instantiate` makes its scene active; a host with several scenes can switch |
| `setTime(float)` | the viewer's spinning cube (built-in scenes); glTF scenes stay at rest until F4 |
| `assetInfo(AssetHandle)`, `sceneInfo(SceneHandle)` | extensions used / diagnostics (viewer asset panel, Task 8) and scene extents (tests) |
| `validationErrorCount()`, `finish()` | exit code 4 of both apps: `finish()` releases every GPU object and waits, so teardown validation messages are counted before the exit code (as the F2 apps did) |
| `requestCapture()` | viewer screenshots: the back buffer is read before present, `readback()` returns it |
| `setVsync(bool)` | the viewer's `r.VSync` cvar at run time |
| `beginUi(dt, dpiScale, events)` | the viewer's Dear ImGui panels; Dear ImGui (`<imgui.h>`) is a public dependency of `engine::facade` |

Renderer cvars registered by `Renderer::create`: `r.Background` (`Environment` | `Color`) and `r.Background.Color`
(`r,g,b` display values). Their names are the plan's Task 5 names; Task 4 registers them early because its probes need
a known background. `r.Asset.MaxTextureSize`, `r.Asset.MaxVertices`, `r.Asset.MaxFileBytes` (plan F3 Task 2) are also
registered there, so hosts can set them before `loadAsset`.

## F3 (plan F3 Task 5): reference mode

| Change | Why |
|---|---|
| `rhi::ColorAttachment::mipLevel`, `arrayLayer` (`rhi/Types.h`, appended after `clear` so existing aggregate initialisers keep their meaning) | the GPU IBL prefilter renders each face / mip of a cube (glTF-Sample-Renderer `iblSampler.applyFilter`) |

Renderer cvars (`engine/renderer/RenderSettings.h`, registered by `Renderer::create`): `r.ReferenceMode`,
`r.IBL.Environment`, `r.IBL.Rotation`, `r.IBL.Intensity`, `r.IBL.Resolution`, `r.IBL.SpecularSamples`,
`r.IBL.DiffuseSamples`, `r.Exposure`, `r.Tonemap` (`PbrNeutral` | `Aces` | `None`), `r.Background.Blur`, beside the
Task 4 `r.Background` / `r.Background.Color`. `r.ReferenceMode=1` forces the `tests/golden/ref/sample-viewer/settings.json`
values at `CVarSource::Code` (each change logged). The engine-internal `rhi::IDevice` gained
`readbackSubresource(texture, mip, layer)` (raw texels; not part of the facade).

## F3 (plan F3 Task 7): punctual lights

| Addition | Why |
|---|---|
| `Scene.h`: `LightType`, `LightInfo` | a scene's punctual lights as the host sees them (world space) |
| `lights(SceneHandle)`, `setLightEnabled(SceneHandle, index, bool)` | the viewer's lights panel (list + toggles, plan F3 Task 8) |
| `addLight(SceneHandle, const LightInfo&)` | lights for an asset without any: the Task 8 bench (Sponza, 1 directional + 8 point lights through `headless --light`) and the viewer |

## F3 (plan F3 Task 8): viewer `.glb`

| Addition | Why |
|---|---|
| `Scene.h`: `ExtensionStatus`, `AssetInfo::extensions` | the viewer's asset panel: each extension used, loaded or ignored with the reason (engine/asset extension table) |
| `destroyScene(SceneHandle)`, `releaseAsset(AssetHandle)` | drag-and-drop replaces the viewer's scene without keeping the previous one's GPU objects |
| `Window.h`: `Window::takeDroppedFiles()`, `Key::F` | drag-and-drop of a file onto the viewer window; `F` = fit camera |

## F4 (plan F4 Task 3): animation playback

| Change | Why |
|---|---|
| `setTime(float)` -> `setTime(double seconds)`: every scene is posed at `seconds` on the next `renderFrame` (was: built-in scenes only); a non-finite value is ignored with a warning | animation playback at an explicit time (headless `--time`, the viewer timeline in Task 7); `double` because the plan's time arithmetic is in double (Sample-Renderer semantics). Callers passing a `float` still compile |
| `Scene.h`: `AnimationInfo` (`name`, `duration`, `channels`, `ignoredChannels`) | what the host lists per animation (viewer checkboxes, Task 7) |
| `animations(SceneHandle)` | the asset's glTF animations |
| `setActiveAnimations(SceneHandle, std::span<const uint32_t>)` (Error{2} for a bad index or a non-glTF scene, the set is then unchanged) | the played set (headless `--animations`, viewer checkboxes); an empty set = the rest pose |
| `activeAnimations(SceneHandle)` | the current set; starts as the Sample-Viewer default set (`nonDisjointAnimations`) |

Renderer cvar `r.Animation.Loop` (bool, default 1: `t % duration` as Sample-Viewer; 0: clamped to the duration). The
engine-internal RHI gained `BufferDesc::dynamic` and `IDevice::updateBuffer` (per-frame buffers; not part of the facade).

## F4 (plan F4 Task 4): skinning / morph completeness, feature status

| Addition | Why |
|---|---|
| `Scene.h`: `FeatureState` (`On`, `Fallback`, `Off`), `FeatureStatus` (`feature`, `state`, `detail`), `SceneInfo::features` | how skinning and morph targets run for a scene (GPU storage buffer, T0 uniform array / vertex attributes, or the CPU fallback with its reason); the viewer lists it (Task 7); F5's resolver absorbs it |

Renderer cvars `r.Skin.T0MaxJoints` (default / max 64), `r.Morph.T0MaxTargets` (default / max 8; values above clamp
with a warning) and `r.Deform.ForceCpu` (Cheat, default 0: the CPU deformer on every tier). Read when a scene is
instantiated. `headless` prints the features as `[info] feature <name>: ON|FALLBACK|OFF (<detail>)`.

## F4 (plan F4 Task 5): KHR_animation_pointer targets, glTF cameras

| Change | Why |
|---|---|
| `Camera.h`: `Camera::Projection` (`Perspective`, `Orthographic`), `projection`, `xmag`, `ymag`, `aspectRatio` (0 = the target's) | glTF cameras: orthographic (glTF 2.0 section 3.10.3, `1 / xmag`, `1 / ymag` as Sample-Renderer's `getProjectionMatrix`), a perspective camera's own aspect ratio, `zfar = 0` = infinite far plane. Defaults keep the F3 camera (perspective, target aspect) |
| `sceneCameraCount(SceneHandle)` | how many glTF cameras the asset has |
| `sceneCamera(SceneHandle, uint32_t)` (Error{2}: bad index, a camera no node references, a built-in scene) | the glTF camera at the current pose (`setTime`, the active animations, `r.Animation.Loop`): headless `--gltf-camera <index>`, the pointer_camera tests |
| `sceneCamera` / `Camera.h` documentation (Task 5 review) | the projection values are not validated: an animated degenerate value (yfov or znear <= 0, a non-zero zfar <= znear, orthographic xmag or ymag 0, non-finite) gives an Inf / NaN projection and undefined frames, no error (as Sample-Renderer; KHR_animation_pointer bypasses the loader's static camera checks) |
| `lights(SceneHandle)` documentation | world space at the current pose, with the colour / intensity / range / cones KHR_animation_pointer animates |
| `AnimationInfo::ignoredChannels` documentation | counts the channels the renderer cannot animate (Unsupported pointers) or renders from a later phase (Off), no longer every pointer channel |
| `SceneInfo::features`: `KHR_animation_pointer` (On, the animated property kinds) and `KHR_animation_pointer: <extension>` (Off, "renders from F6") | which pointer targets play and which wait for F6 |

Animated materials get a per-scene-instance dynamic Material cbuffer; the shared GPU model stays immutable.

## F4 (plan F4 Task 7 Part A): animation layers with bone-subtree masks

| Addition | Why |
|---|---|
| `Scene.h`: `NodeInfo` (`name`, `parent`) | the host lists the asset's nodes (glTF order) to pick layer masks and attachment points |
| `Scene.h`: `AnimationLayer` (`animation`, `time`, `loop`, `weight`, `maskRoots`, `maskExclude`) | one layer: an animation at its own clip time on a node subtree mask, blended by weight over the layers below (user requirement 2026-12-02: walk on the legs while attacking with the upper body) |
| `Scene.h`: `Mat4` (`std::array<float, 16>`, column-major) | the return type of `nodeWorldMatrix` |
| `nodes(SceneHandle)` | the asset's nodes (empty for a built-in / unknown scene) |
| `findNode(SceneHandle, std::string_view)` (Error{2}: no such name, built-in / unknown scene) | a mask root by name (headless / viewer `--layer root=<name>`) |
| `setAnimationLayers(SceneHandle, std::span<const AnimationLayer>)` (Error{2}, layers unchanged: built-in / unknown scene, bad animation or node index, non-finite time, weight outside [0, 1] or non-finite) | layered mode: replaces the `setActiveAnimations` / `setTime` evaluation while the list is non-empty; an empty list returns to it |
| `animationLayers(SceneHandle)` | the current layers, as given |
| `nodeWorldMatrix(SceneHandle, uint32_t)` (Error{2}: bad index, built-in / unknown scene) | a bone's world matrix at the current pose (the last `renderFrame`; before it the t = 0 pose), to attach objects to a bone |
| `LayerSpec.h` (header-only): `LayerSpec`, `parseLayerSpec`, `resolveLayerSpec` | the `--layer anim=<i|name>[,time=<s>][,weight=<w>][,root=<node>]...[,exclude=<node>]...[,loop=0|1]` syntax, shared by headless and the viewer through the facade only (K-D: the apps cannot share an app-local header) |

Blend rules (engine-internal `scene::applyLayers`): translation, scale, morph weights and material / light / camera
values lerp, rotation slerps (shortest path, normalized); weight 1 assigns the sampled value exactly, weight 0 skips
the layer; a property a layer does not animate keeps the value of the layers below. A light / camera pointer channel is
masked by the node that references the light / camera; targets bound to no node (materials, `/meshes/*/weights`) are
applied only by a layer without mask roots.

## F4 (plan F4 Task 7 Part B): frame statistics

| Addition | Why |
|---|---|
| `Scene.h`: `FrameStats` (`animationCpuMs`) | the CPU cost of the last frame's animation update (pose, CPU deformation, animated bounds, dynamic buffer writes); 0 when nothing was re-posed |
| `frameStats()` | headless `--bench` prints `anim_cpu_ms_avg` on an animated scene (the K-E animated baseline, Task 8) |
