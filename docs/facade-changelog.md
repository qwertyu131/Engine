# Facade changelog (spec K-D)

The library facade is `include/engine/*.h`. Hosts (`apps/headless`, `apps/viewer`, later other applications) use only
these headers and link only the CMake target `engine::facade`; `tests/unit/scripts/test_facade_includes.py` checks both
mechanically. The facade is versioned from 1.0.0 on (plan F7 Task 9): every version has an entry `## <x.y.z>` here, the
newest first. The changes before 1.0.0 are logged below it by phase, the oldest first.

To change a public header: edit it, raise `include/engine/Version.h` and `project(Engine VERSION ...)` as the rule below
says, add the entry here, then run `python scripts/facade_api.py --update`, which refuses a version that is too low.
`tests/unit/scripts/test_facade_api.py` fails until the four agree.

## 1.4.0 (plans F9, F10, F11, F12, F13): new platforms, upscalers

Declarations are only added. One version for the first merge of the four phases; what a phase adds is listed under it.

### F12 Task 1: window-handle contract (shared with F10 and F13)

| Change | Why |
|---|---|
| `rhi::WindowSystem` (`Default`, `Win32`, `Xcb`, `Wayland`, `MetalLayer`) with `toString` | says which API a native window handle belongs to |
| `NativeWindow::display`, `NativeWindow::system` | xcb and Wayland need two handles. `NativeWindow{hwnd}` of 1.3 keeps its meaning |
| `nativeWindowOf(const platform::Window&)` | fills `RendererDesc::window` from a `platform::Window` on every platform |
| `platform::Window::windowSystem()`, `nativeDisplay()` | the source of the two new members |
| `platform::WindowDesc::system` | the window system to use; on Windows any other than Win32 is Error{2} |
| comment of `rhi::Backend`: the numbers of `GLES`, `WebGPU` and `Metal` are reserved | the phases may finish in any order; a host must not use a `Backend` as a dense index |

### F11: Android and Vulkan 1.1

| Change | Why |
|---|---|
| `RendererDesc::vulkanVersionCap` (0 = highest, 11 = Vulkan 1.1) | tests on any device what a device with that version does; the Vulkan backend now accepts Vulkan 1.1 and uses render passes where dynamic rendering is missing |
| `rhi::WindowSystem::AndroidNative` ("android") | a surface on an `ANativeWindow*`; `Default` means it on Android |
| `Renderer::setWindow` | Android takes the window away while the app goes on; the device and the scenes stay |
| `Renderer::setImageSize` | the viewer's panel lies beside or under the image on a tablet and a phone, not over it (Task 8); the default changes nothing |
| `platform::WindowDesc::nativeApp`, `onWindowLost` | `platform::Window::create` on Android wraps the `android_app*` of the NDK's glue; the callback is the last moment to let go of a window |

### F12 Tasks 5 to 10: windows on Linux

No declaration differs from Task 1. What these calls do on Linux is new:

| Change | Why |
|---|---|
| `platform::Window::create` makes an X11 or a Wayland window. `WindowDesc::system` chooses, then the variable `ENG_WINDOW_SYSTEM` (`x11`, `wayland`), then the desktop; docs/linux.md has the rules | there was no window on Linux |
| `WindowDesc::markedMouseOnly` is Error{2} outside Windows | it filters Win32 messages |
| comments of `Window.h` name what Wayland cannot do: `position()` is {0, 0}, `restore()` has no effect, `minimized()` follows the compositor | the protocol has no such requests |
| `Renderer` presents to such a window (Vulkan), and `beginUi` works there | a frame that the compositor does not want has no back buffer, as one of a minimised window on Windows |

### F10 Task 2: the seam for WebGPU and OpenGL ES

| Change | Why |
|---|---|
| `rhi::Backend::GLES`, `rhi::Backend::WebGPU` ("gles", "webgpu") | the backends of plan F10. No build has them yet: `Renderer::create` returns Error{3} |
| `rhi::StorageLimits`, `DeviceCaps::maxStorageBuffers` | OpenGL ES limits storage buffers per kind of stage, and a device may have none in the vertex stage. `capsFromJson` accepts files without the field |

### F10 Task 13: OpenGL ES version cap

| Change | Why |
|---|---|
| `RendererDesc::glesVersionCap` (0, 300, 320) | selects the OpenGL ES 3.0 path (T0) on a driver that has ES 3.2, as `d3d11FeatureLevelCap` does for D3D11; `headless --gles-version` |
| `Renderer::create` hands `RendererDesc::window` to the device too | a WebGL2 context belongs to one canvas for its whole life |
| `DeviceCaps::maxStorageBuffers` of an OpenGL ES 3.2 driver with fewer than 3 storage buffers in the fragment stage keeps the numbers, though the device is T0 | the capability row "clustered lighting" gives the count as its reason |
| `rhi::Backend::GLES` and `rhi::Backend::WebGPU` render glTF scenes in a build with `ENG_RHI_GLES` / `ENG_RHI_WEBGPU` | at Task 2 no build had them |

### F13 Task 4: Metal

| Change | Why |
|---|---|
| `rhi::Backend::Metal` ("metal") | the backend of plan F13. A build without it returns Error{3} from `Renderer::create` |

### F13 Task 5: the Metal device

| Change | Why |
|---|---|
| `rhi::NativeHandles::metalDevice`, `metalQueue` | `id<MTLDevice>` and `id<MTLCommandQueue>` for upscalers and other third-party code. Not retained for the caller |
| `Renderer::compiledBackends()` holds `Metal` in a macOS build; `capsFromJson` accepts "metal" | the device exists. Pipelines follow in Task 6, so nothing is drawn yet |
| macOS: a host that wants validation sets `MTL_DEBUG_LAYER=1` before its first `MTLDevice` | Metal reads it only then. Without it, `RendererDesc::validation` is Error{4} |

### F13 Task 7: the macOS window

| Change | Why |
|---|---|
| `platform::Window::create` on macOS: `nativeHandle()` is a `CAMetalLayer*`, `nativeDisplay()` is null, `windowSystem()` is `MetalLayer`. Off the main thread, with `markedMouseOnly` or with another `WindowDesc::system` it is Error{2} | the window of the viewer. No declaration changed |
| macOS: `Key::Ctrl` stands for Control and Command; keys are places on a US keyboard | Command+C copies as users expect (plan F13, D7) |
| macOS: Quit in the Dock makes `shouldClose()` true, unless the host has its own `NSApplication` delegate | the default ends the process while the GPU may work on a frame |

### F13 Task 11: MetalFX

No declaration changed.

| Change | Why |
|---|---|
| `r.Upscaler.Mode=MetalFX` has an effect on Metal; elsewhere it stays off with the same reason. `UpscalerInfo::provider` is "MetalFX temporal" or "MetalFX spatial" | the framework is part of macOS and iOS (docs/upscalers.md, "MetalFX") |
| the capability row "upscaler" can be FALLBACK | a device without the temporal scaler gets the spatial one, which scales the output of TAA |

### F13 Task 12: numbers of `--layer`

| Change | Why |
|---|---|
| `LayerSpec.h`: on a standard library without `std::from_chars` for floating point (Xcode 16.4) `parseLayerSpec` reads numbers with `strtod_l` in the C locale (`layer_spec_detail::parseNumberFallback`) | a host with a decimal comma got `time=0.5` refused there. Nothing changes on the other systems |

### F9 Task 8: `r.Upscaler.Mode`

| Change | Why |
|---|---|
| `UpscalerInfo`, `Renderer::upscalers(bool checkAll = false)` | which upscalers work on this device, and why the others do not. Whether DLSS works is asked only when the mode is DLSS or Auto, or with `checkAll`, because the question makes NVIDIA's driver contact NVIDIA (docs/upscaler-sdks.md); until then its entry has `checked = false` |
| `RendererDesc::prepareUpscalers` (appended, false) | Vulkan: a device that can change to every upscaler later. Without it the device has what `r.Upscaler.Mode` needs when the renderer is created |
| `r.Upscaler.Mode` (None, FSR1, FSR, DLSS, XeSS, MetalFX, Auto) and `r.Upscaler.Quality` have an effect, read every frame; while an upscaler is active it sets the render size and `r.ScreenPercentage` has none; the capability rows "upscaler", "screen percentage" and "TAA" say so | the scene is rendered smaller; FSR1 scales the output of TAA, the SDKs take the place of TAA |
| cvars `r.Upscaler.Sharpness` (0.2), `r.Upscaler.MipBias` (1), `r.Upscaler.FrameTimeMs` (0 = measured), `r.Upscaler.DLSS.Preset` (`K`, `J`, `L`, `M`, `Default`), `r.Upscaler.FSR.Version` (`Analytic`, `Auto`, `2`) | docs/scalability.md |
| reference mode forces `r.Upscaler.Mode` None | Sample-Viewer renders at the canvas size |

The default is None: every image stays the same, and no SDK is started.

### F10 Task 16: the browser viewer

| Change | Why |
|---|---|
| `engine/Progress.h`: `LoadProgress` with `Stage` (`Images`, `Geometry`, `Textures`, `Environment`, `Programs`), `done` and `total`; `ProgressCallback` | a load takes seconds, and a user wants to see how far it is |
| `RendererDesc::onProgress` | called on the render thread by `instantiate`, by `renderFrame` (the environment and the shader programs) and, in a build without threads, by the load itself in `pollAssets`. In a browser the callback may wait, so the page reacts meanwhile |
| `platform::WindowDesc::canvas` | the canvas of a web page, a CSS selector; `platform::Window` exists in the web build now |
| `Renderer::pollAssets` in a build without threads runs at most one waiting load on the calling thread | nothing else ran it: `loadAssetAsync` finished only through `waitForAsset` |
| `Renderer::beginUi` and `RendererDesc::debugUi` work in the web build | they were for Windows only |

## 1.3.0 (plan F8): post effects

Declarations are only added.

### F8 Task 1: shared declarations

| Change | Why |
|---|---|
| `rhi::Format::R8_UNORM`, `rhi::Format::RG16_FLOAT` | render targets and textures of the F8 passes (ambient occlusion, motion vectors); appended, so the values of the other formats stay |
| reference mode (`r.ReferenceMode`) forces `r.TAA.Enable` 0, `r.Bloom.Quality` 0, `r.ScreenPercentage` 100, `r.AO.Mode` Material, `r.IBL.DiffuseMode` IrradianceMap, `r.Lighting.Clustered` 0; their capability rows then start with "reference mode:" | Sample-Viewer has none of these effects |

### F8 Task 3: HDR path, `r.ScreenPercentage`

| Change | Why |
|---|---|
| `FrameStats::renderWidth`, `renderHeight` | the size the glTF scene was rendered at; the target, `resize`, `pixelRay` and `pick` keep the output size |
| `FrameStats::graphPasses`, `graphBarriers`, `graphTransients` | what the frame graph recorded |
| `r.ScreenPercentage` (25..200) has an effect, read every frame; the capability row "screen percentage" is On and names the filter | the scene is rendered in linear HDR at that size, scaled to the output and tonemapped after that |
| cvars `r.Upscale.Filter` (`CatmullRom`, `Bilinear`; T0 always bilinear) and `r.HDR.Force` (0) | the filter below 100 %; the HDR path without an effect that needs it. Reference mode forces both to the defaults |

With the HDR path BLEND surfaces and splats are blended in linear light, before the tonemap; the direct path (every F8 effect off, 100 %) blends as before.

### F8 Task 4: motion vectors

| Change | Why |
|---|---|
| `Renderer::resetTemporalHistory()` | a host that cuts its camera says so; scene, size, time and settings changes are seen by the renderer |
| `FrameStats::historyFrame`, `movedDraws` | the frames in the temporal history before this one, and the draws that got motion vectors of their own |

### F8 Task 5: TAA

| Change | Why |
|---|---|
| `r.TAA.Enable` has an effect, read every frame; the capability row "TAA" is On, and Fallback (FXAA) on T0 | temporal anti-aliasing with motion vectors; docs/scalability.md, "Anti-aliasing" |
| cvars `r.TAA.Samples` (8, 1..64) and `r.TAA.HistoryWeight` (0.9, 0..0.98) | length of the jitter sequence, share of the frames before. Reference mode turns TAA off |

### F8 Task 6: bloom

| Change | Why |
|---|---|
| `r.Bloom.Quality` has an effect, read every frame; the capability row "bloom" is On | light around bright areas; docs/scalability.md, "Bloom" |
| cvar `r.Bloom.Intensity` (0.04, 0..1) | the share of the light that bloom spreads. Reference mode turns bloom off |

### F8 Task 7: hardware instancing

| Change | Why |
|---|---|
| cvar `r.Instancing.Enable` (bool, default 1): on tiers 1 and 2, opaque draws that differ in nothing but their matrices become one instanced draw, in the main pass and in the shadow atlases. No header change | `EXT_mesh_gpu_instancing` is ON there ("instanced draws (storage buffer)"); tier 0 has no vertex storage buffers and stays FALLBACK |
| `SceneInfo::drawCount` still counts every instance; `FrameStats::drawCalls` and `shadowDraws` count draw commands, so an instanced draw counts once | the first describes the scene, the others the work of a frame |
| `SceneInfo::permutations`: pbr keys end with `_INST0` (`T<t>_SKIN<s>_MORPH<m>_UNLIT<u>_LAYER<l>_TRANS<x>_INST<i>`). `_INST1` is never listed | the `FG_INSTANCED` axis; which draws share an instanced one changes per frame |

### F8 Task 8: clustered lighting, merged shadow casters

| Change | Why |
|---|---|
| `r.Lighting.Clustered = 1` has an effect on tiers 1 and 2: the lights of a pixel come from the list of its cell in a 16 x 9 x 24 grid of the view, up to 1024 lights in a scene, and `r.Lighting.MaxLights` limits the lights of a cell instead of those of an object. The default is 1 since F8 Task 13 | "clustered lighting" is ON there; tier 0 is FALLBACK "forward, 8 lights: no storage buffers" |
| cvar `r.Shadow.MergeCasters` (bool, default 1): on tiers 1 and 2 the shadow atlas draws the rigid opaque casters from one merged buffer | `FrameStats::shadowDraws` counts the draw commands, so it falls; the atlas is the same |
| reference mode also sets `r.Instancing.Enable` and `r.Shadow.MergeCasters` to 0 | it draws like Sample-Viewer, one draw per object; no pixel differs |

### F8 Task 9: diffuse light from spherical harmonics

| Change | Why |
|---|---|
| `r.IBL.DiffuseMode = SH` has an effect on every tier, read every frame; the capability row "IBL diffuse" is then On, "spherical harmonics, 9 coefficients". The default stays IrradianceMap | diffuse environment light without a cube texture; docs/scalability.md, "Diffuse environment light" |
| `EXT_lights_image_based` is rendered: a scene with such a light uses it in place of `r.IBL.Environment`, `r.IBL.Rotation` and `r.IBL.DiffuseMode`. An asset that requires the extension loads now | the light belongs to the asset; docs/gltf-extensions.md says how it is read |
| cvar `r.IBL.AssetLight` (1), read every frame; 0 ignores the extension. Reference mode forces 0 | glTF-Sample-Viewer ignores the extension |
| capability row `EXT_lights_image_based`; with such a light the rows "IBL" and "IBL diffuse" name it | which light the scene has |

### F8 Task 10: ambient occlusion from depth

| Change | Why |
|---|---|
| `r.AO.Mode = SSAO` has an effect on tiers 1 and 2, read every frame; the capability row "ambient occlusion" is then On, on tier 0 Fallback "glTF occlusion only: T0 budget, no depth prepass". The default is SSAO since F8 Task 13 | contact shadows of the environment light; docs/scalability.md, "Ambient occlusion" |
| cvars `r.AO.Radius` (0.5) and `r.AO.Intensity` (1). Reference mode forces both to the defaults | its reach in world units and its strength |

### F8 Task 11: splats through transmission

| Change | Why |
|---|---|
| cvar `r.Transmission.Splats` (bool, default 1), read every frame: `KHR_gaussian_splatting` shows through transmissive surfaces and is blurred by their roughness. No header change; on tiers 1 and 2 the capability row of the extension ends with "visible through transmission", or "not visible through transmission" at 0 (when every splat is within the budget) | the splats were missing in the copy of the scene that transmissive surfaces sample. Reference mode forces 0 |

A splat brighter than 1 in linear light is cut off in that copy, as every bright surface is.

### F8 Task 12: stages of `instantiate`

| Change | Why |
|---|---|
| `InstantiateStats`, `Renderer::instantiateStats()`: the time of the last `instantiate` by stage; headless prints them as `instantiate_ms=<f> ibl=<f> textures=<f> geometry=<f> pipelines=<f>` for a glTF scene | the call blocks the render thread; `scripts/bench_instantiate.py` compares two binaries with it |
| `loadAssetAsync` reads the behaviour graph of the asset on the worker thread, with the `r.Interactivity.*` values of the call | the graph was read later, on the render thread, with the values of that moment |

### F8 Task 13: levels

| Change | Why |
|---|---|
| the registered defaults of `r.Lighting.Clustered` (1, was 0) and `r.AO.Mode` (SSAO, was Material); both are the values of `sg.LightingQuality` 3 | the effects of F8 are on at the default level. A host that wants the image of 1.2 sets the six cvars of `tests/golden/f08/pins.json` |
| `sg.LightingQuality`: `r.Lighting.Clustered` 1 at the levels 2 to 4, `r.AO.Mode` SSAO at 3 and 4, `r.IBL.DiffuseMode` SH at 0 and 1 | the levels of the F8 effects; docs/scalability.md has the table |
| `FrameStats::graphCulled` | the passes that the frame graph left out; the viewer's Frame tab shows them |

## 1.2.1 (material gaps)

No declaration in `include/engine` changes; these change what a glTF scene looks like or reports.

| Change | Why |
|---|---|
| a variant (`setMaterialVariant`) whose material has a normal map is lit with MikkTSpace tangents of that map's UV set | the loader made tangents only for the primitive's own material |
| a punctual light keeps its highlight at roughness 0 (alpha is at least 0.045² in the punctual terms) | the GGX lobe was 0, or NaN at its centre. Sample-Viewer has no bound: a reference with punctual lights and a lower roughness differs |
| the clearcoat F0 is 0.04 whatever `KHR_materials_ior` is | the coat's ior is 1.5 in KHR_materials_clearcoat. Sample-Viewer uses the material's ior: a reference with both extensions and another ior differs |
| an object with `KHR_materials_transmission` / `_diffuse_transmission` and a factor above 0 does not shadow transmitted light, its own or that of another such object (limits: a factor texture is not looked at; transmitting objects do not darken each other's transmitted light); `FrameStats::shadowTiles` counts the second atlas in frames that have such a caster | its own lit side was the first surface in the shadow map |
| a minFilter without mipmapping reads level 0 even when the image has mips for another material | the sampler had no upper level limit |
| extension textures keep their own sampler, TEXCOORD_2 / 3 textures their own UV set; the "sampler differs" and "TEXCOORD_0 / 1 only" warnings are gone | new warnings name what is left: more than 5 (LAYER group) / 4 (TRANS) / 7 (both) different samplers, or more than 2 different UV sets, in one material's textures |
| COLOR_0 is clamped to [0, 1] after morphing | glTF 2.0, Morph Targets |

## 1.2.0 (merge of plans F6b and F16): Gaussian splatting, interactivity

Declarations are only added. The sections below are the change logs of the two phases, which were built next to F7.

### F6b (plan F6b Task 1): KHR_gaussian_splatting loader

| Change | Why |
|---|---|
| cvar `r.Asset.MaxSplats` (4194304, range 1..4194304) | loader cap per splat primitive, applied before any splat array is allocated: the first N splats are kept, with a warning (as `r.Asset.MaxInstances`) |
| a primitive with `KHR_gaussian_splatting` is checked against the README's MUST rules at load: a broken one fails the load (Error{2}, `mesh <i> primitive <j>: KHR_gaussian_splatting: <reason>`); a primitive whose data needs an unknown nested compression extension is skipped with a warning | hostile-input rules of plan F6b Task 1. The extension stays "renders from F6b" (LaterPhase) and a file that requires it is refused until the renderer draws splats (Task 3); until then the primitive renders as its POINTS fallback |

### F6b (plan F6b Task 2): compute, buffer barriers, premultiplied blending (not facade: `engine/rhi/RhiTypes.h`)

| Change | Why |
|---|---|
| `rhi::ComputePipelineDesc`, `rhi::BufferState { ShaderRead, ShaderWrite }`, `rhi::BufferBarrier` | the GPU splat sort (plan F6b Task 4). RHI: `IDevice::createComputePipeline`, `ICommandList::dispatch`, `ICommandList::barrier(std::span<const BufferBarrier>)`. A storage buffer that is neither `dynamic` nor `hostVisible` is compute-writable, starts in `ShaderRead`, and the caller tracks its state; D3D11 barriers are no-ops |
| `rhi::BlendState::premultiplied` (default false) | with `enable`, blend factors ONE, ONE_MINUS_SRC_ALPHA for rgb and alpha: splat compositing (plan F6b Task 3). `BlendState{true}` keeps its meaning (straight alpha) |

### F6b (plan F6b Task 3): KHR_gaussian_splatting renders

| Change | Why |
|---|---|
| `KHR_gaussian_splatting` Supported: a file requiring it loads, the primitive is drawn as splats instead of points | engine/renderer/Splats.h: sorted runs, blended premultiplied in the splat colour space, composited between the BLEND draws |
| cvars `r.Splat.Enable` (1; `RequiresPipelineRebuild`; 0 = the extension's point-cloud fallback), `r.Splat.MaxSplats` (4194304, 1..4194304), `r.Splat.SHDegree` (3, 0..3), `r.Splat.T0MaxSplats` (65536, 1..1048576), `r.Splat.ForceCpu` (0) | all but the first are read every frame; `r.ReferenceMode` forces MaxSplats 4194304 and SHDegree 3 |
| `FrameStats::splatsDrawn`, `FrameStats::splatCpuMs`; the headless `frame_stats` line ends with ` splats_drawn=<n> splat_cpu_ms=<f>` | 0 without splats or with `r.Splat.Enable = 0` |
| `SceneInfo::splatPrimitives`, `SceneInfo::splatCount` | what the scene instantiates (nodes x instances), independent of the budget |
| resolver row `KHR_gaussian_splatting`: FALLBACK "CPU sort, <n> splats, SH degree <d>, not visible through transmission", T0 FALLBACK "CPU sort, <n> of <total> splats", over budget FALLBACK "<n> of <total> splats (r.Splat.MaxSplats)", OFF "r.Splat.Enable = 0: point cloud" | spec 6.2 rule: every degradation is named |

### F6b (plan F6b Task 4): GPU splat sort, per-frame splat budgets

| Change | Why |
|---|---|
| T1 / T2 evaluate and sort splats in compute shaders (engine/renderer/SplatSort.h); `r.Splat.ForceCpu = 1` selects the CPU path; T0 keeps it | the same order on every backend: a stable radix sort by the float32 keys of the CPU path. Exception: the D3D12 version of WARP (software) contracts multiply-adds, so its keys differ in the last bit |
| scalability: `EffectsQuality` sets `r.Splat.MaxSplats` (262144, 524288, 1048576, 4194304, 4194304) and `r.Splat.SHDegree` (1, 2, 3, 3, 3) | both take effect at the next frame, without a scene rebuild |
| resolver row `KHR_gaussian_splatting` on T1 / T2: ON "GPU sort, <n> splats, SH degree <d>, not visible through transmission" (FALLBACK "CPU sort, ..." with `r.Splat.ForceCpu = 1`) | plan F6b Task 4 |

### F6b (plan F6b Task 5): viewer Splats tab, bench scene

| Change | Why |
|---|---|
| viewer (not facade): the CVar panel's Splats tab, only for a scene with `SceneInfo::splatPrimitives > 0`: the checkbox `r.Splat.Enable`, the sliders `r.Splat.SHDegree` and `r.Splat.MaxSplats` (Console source) and `<drawn> / <total> splats, <ms> ms CPU` from `FrameStats`; the load line `viewer: splats <n> primitives, <m> splats` | plan F6b Task 5 (ctest `viewer.splats.{vulkan,d3d11,d3d12}`) |
| no facade change; the CPU splat path evaluates the splats in file order instead of sorted order (the same image, fewer cache misses) | T0 frame time with a moving node (docs/scalability.md) |

### F16 (plan F16 Task 6): behaviour graphs

| Change | Why |
|---|---|
| `include/engine/Interactivity.h`: `GraphType`, `GraphRef`, `GraphValue`, `GraphEventArg`, `GraphEvent`, `GraphLog`, `PickRay`, `PickHit` | the types of the calls below, without internal ones |
| `Renderer::hasInteractivity`, `startInteractivity`, `stopInteractivity`, `tickInteractivity` | KHR_interactivity: the host starts the graph of a scene and gives it the time. Order per frame: `setCamera`, `setPointer` / `select`, `tickInteractivity`, `renderFrame` |
| `Renderer::setPointer`, `select`, `pixelRay`, `hoveredNode` | KHR_node_hoverability and KHR_node_selectability: pointer input of the active scene as world-space rays |
| `Renderer::pick` | the node under a ray, with or without a graph (CPU, no GPU readback) |
| `Renderer::sendGraphEvent`, `takeGraphEvents`, `takeGraphLog`, `graphVariable` | custom events in both directions, `debug/log` lines, variables; events whose id does not begin with `_` also go to the other running scenes |
| `NodeInfo::hoverable`, `NodeInfo::selectable` | the rest values of the two extensions (default true) |
| an asset with a valid graph starts with an empty set of active animations (`Renderer::activeAnimations`) and renders its rest pose | plan decision D3: only the graph starts animations. The host can still set animations while no graph runs. An asset with an invalid graph, or loaded with `r.Interactivity.Enable = 0`, behaves as before |
| `Renderer::setActiveAnimations`, `setAnimationLayers`: Error{2} while the graph of the scene runs | two owners of one pose |
| resolver rows `KHR_interactivity`, `KHR_node_hoverability`, `KHR_node_selectability`: ON, or OFF with "r.Interactivity.Enable = 0", "invalid graph: <first problem>", "the asset has no behaviour graph" (were OFF "renders from F16"); an invalid graph is a `[warning] KHR_interactivity: ...` message of `AssetInfo` | the asset renders without interactivity (plan decision D2) |
| files that list one of these three extensions or `KHR_materials_retroreflection` in `extensionsRequired` load (were exit 2) | fastgltf 1.0.1 refuses names that it does not know |
| headless: `--interact <script.json>` | tests without a window |

### F16 (plan F16 Task 7): the pointer leaves the window

| Change | Why |
|---|---|
| `platform::InputEvent::Type::MouseLeave` (appended, the earlier values keep their numbers); the Win32 window sends it for `WM_MOUSELEAVE`, `Renderer::beginUi` forgets the mouse position | the viewer's hover has to end when the pointer leaves the window; there was no event for it |
| viewer (not facade): the behaviour graph of a scene starts with it (`--no-interact`), pointer and click input, the Interact tab of the CVar panel, log lines `viewer: interact ...` | plan F16 Task 7 (ctest `viewer.interact.{vulkan,d3d11,d3d12}`), `docs/interactivity.md` |

## 1.1.0 (plan F7 Task 10): input of UI tests

| Change | Why |
|---|---|
| `platform::WindowDesc::markedMouseOnly` (appended, default false), `platform::kMarkedMouse`: the Win32 window ignores every mouse message without this bit in its `wParam`; viewer option `--marked-input` | the viewer tests post mouse messages, and moves of the real cursor over the window replaced the posted position |
| `loadAssetAsync` (comment): a host built with the Debug C runtime can see long frames while an asset loads | the runtime fills large blocks under its heap lock; Release hosts are not affected |
| the installed CMake package warns when the consumer does not build the package's configuration | the MSVC runtime of the library and the program must be the same |
| viewer (not facade): a backend switch loads the scene with `loadAssetAsync` too; the new window renders and can be closed meanwhile | the viewer stood still during the load |

## 1.0.0 (plan F7 Task 9): review and freeze

**The versioning rule.** Semantic versioning of the source interface: the declarations in `include/engine/**/*.h`, as
`docs/facade-api.txt` lists them.

| Change | Version |
|---|---|
| a declaration removed, changed or moved | MAJOR |
| declarations only added: functions, struct members, enumerators (members and enumerators are appended) | MINOR |
| no declaration differs (a comment, an inline body, a private member, a fix in the library) | PATCH |

- **A host must handle unknown enumerators** (a `default:` in a switch): `rhi::Backend`, `rhi::Format`, `AssetState`,
  `FeatureState`, `platform::Key` and the others can grow in a MINOR version.
- The binary interface is not covered. The library is static; a host is rebuilt with it, with the same toolchain.
- Not part of the versioned interface: texts for people (error and log messages, `FeatureStatus` rows, permutation names) and
  the rendered images. The cvars and their defaults are logged here, but the snapshot does not cover them.

**Review of the public headers.**

| Result | Header |
|---|---|
| new: `ENG_VERSION_MAJOR` / `MINOR` / `PATCH` and `eng::versionString()`, the version of the linked library | `Version.h` |
| new: `Renderer::nativeHandles()`: the device and queue of the backend, borrowed, valid until `finish()`; after it every pointer is null | `Renderer.h` |
| removed: the types hosts have no use for moved unchanged to `engine/rhi/RhiTypes.h` (internal): the resource handles, buffer, texture, sampler, shader, pipeline and bind-group descriptions, commands, swapchain, `rhi::Image`. `Backend`, `Format` and its helpers, `Error` / `Result` / the exit codes and `NativeHandles` stay (plan F7 D8) | `rhi/Types.h` |
| the stale "frozen from F7" and "additions before the F7 freeze" comments are gone; the header states the contract: the render thread, the errors, unknown handles, what stays valid after `finish()`. The functions are grouped by subject, no signature changed | `Renderer.h` |
| every function whose behaviour differs from that contract, or that needs more, says so: `create` (which exit code when), `readback`, `resize`, `setVsync`, `beginUi`, `setMaterialVariant` with -1, `capabilityTable` for an unknown scene, the static functions (any thread) | `Renderer.h` |
| corrected: comments of features that render since F6 ("supported from F6", "renders from F6", "rest pose in F3", light positions at t = 0) | `Scene.h`, `AssetHandle.h` |
| thread and errors stated: the thread that created the window, only `create` fails; hosts do not derive from `Window` | `Window.h` |
| thread and errors stated: the render thread, false / null for unknown names and rejected values; needs no `Renderer` | `Settings.h`, `CVar.h` |
| thread and errors stated: pure functions, any thread; only `capsFromJson` returns an error | `rhi/Types.h`, `rhi/DeviceCaps.h`, `Version.h` |
| thread and errors stated: messages, not `eng::Error`; unknown scene = no animations | `LayerSpec.h` |
| plain values; checked, comments only | `Camera.h`, `Result.h`, `AssetHandle.h` |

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

## F5 (plan F5 Task 2): settings, ini layers, scalability groups, restart / rebuild flags

| Change | Why |
|---|---|
| `CVar.h`: `CVarSource::ProjectIni` = 2, `CVarSource::PlatformIni` = 3 (swapped) | spec §8 priority, plan owner decision 2026-12-02 (Unreal order): the platform ini overrides the project defaults. Default < Scalability < ProjectIni < PlatformIni < UserIni < CommandLine < Code < Console. Source-compatible (names unchanged); the numeric values of the two changed |
| `CVar::pendingValue()` | a `RequiresRestart` cvar set after `CVarRegistry::markStarted()` keeps its start value; the new value waits here (no listener call), is listed by `Settings::pendingRestart()` and saved to the user ini; a later set from a lower source than that set is rejected, so the pending value survives a reload of the ini layers |
| `CVarRegistry::setOrDefer(name, value, source, origin)` | an ini may name a cvar before the renderer registers it: the value is kept (highest source wins, then the last one) and applied at registration; false for an empty name or a value a registered cvar rejects |
| `CVarRegistry::deferredNames()` | the ini names still unregistered, "name (origin)"; `Renderer::create` logs each once as "ini: unknown cvar <name> (<file>:<line>)" |
| `CVarRegistry::markStarted()`, `started()` | `Renderer::create` calls it last: the start of the `RequiresRestart` rule |
| `Settings.h`: `ScalabilityGroup` (Shadow, Lighting, PostProcess, Texture, Effects, AntiAliasing, Resolution), `kScalabilityGroupCount`, `scalabilityGroupName` | the seven `sg.*` groups of spec §8 / K-F (`sg.LightingQuality` included) |
| `Settings.h`: `ConfigPaths` (`configDir`, `platform` = "Windows", `userDir`), `ConfigReport` (`filesLoaded`, `warnings`) | the ini layers: `Config/Default*.ini` ProjectIni, `Config/<Platform>/<Platform>*.ini` PlatformIni, `<userDir>/Engine.ini` UserIni |
| `Settings::loadConfig(ConfigPaths)`, `Settings::loadIni(path, source)` (Error{2}: an existing file that cannot be read or is over 1 MiB; a NUL byte / invalid UTF-8 skips the file with a warning) | hosts load the layers explicitly (no implicit ini in headless or tests); headless `--config-dir`, `--user-dir`, `--ini` |
| `Settings::saveUserConfig(userDir)` (Error{2}: cannot create / write) | the viewer's "Save" (Task 7): every UserIni / Console cvar plus the pending restart values, sorted, temp file + rename |
| `Settings::scalability(g)`, `setScalability(g, level, source)` (false: not 0..4), `setAllScalability(level, source)`, `scalabilityRow(g, level)` | the groups without spelling cvar names; headless `--sg` |
| `Settings::pendingRestart()` | "name=value" of the values waiting for a restart (viewer Scalability panel, Task 7) |
| `Settings::execute(line)` | the console grammar (`<name>`, `<name> <value>`, `find`, `sg`, `pending`, `help`) for the viewer console (Task 7) |
| `Renderer.h`: `create` documentation (deferred warnings, `markStarted`); the "job system comes in F5" comments now say "asynchronous loading: not in F5; scheduled before the F7 facade freeze (worklist open item)" | the plan moved asynchronous loading out of F5 |

New cvars (registered by `engine/settings`, final names and value sets; level 3 of each group = the default):
`sg.PostProcessQuality`, `sg.TextureQuality`, `sg.EffectsQuality`, `sg.AntiAliasingQuality`, `sg.ResolutionQuality`
(0..4, default 3), `r.Shadow.MaxPointLights` (0..64, 16) and `r.Shadow.Cache` (0) (implemented in Task 5),
`r.Lighting.Clustered` (0, effect from F8), `r.IBL.DiffuseMode` (IrradianceMap | SH), `r.AO.Mode` (Material | SSAO),
`r.Transmission.Quality` (0..3, effect from F6), `r.Bloom.Quality` (0..3, F8), `r.TAA.Enable` (F8),
`r.ScreenPercentage` (25..200, 100; F8, upscalers F9), `r.Texture.MaxAnisotropy` (1..16, 8; F6), `r.Upscaler.Mode` /
`r.Upscaler.Quality` (F9, no group), `r.RHI.PreferredBackend` (string, `RequiresRestart`), `r.Scalability.AutoDetected`
(0). Flag `RequiresPipelineRebuild` on `r.Deform.ForceCpu`, `r.Skin.T0MaxJoints`, `r.Morph.T0MaxTargets` (Task 3
acts on it).

## F5 (plan F5 Task 3): capability resolver, runtime re-resolve

| Change | Why |
|---|---|
| `Scene.h`: `FeatureStatus::cvar` (the switching cvar, "" = none), `FeatureStatus::used` (false = the asset does not use the row) | spec 6: every resolver row names the cvar that switches it; the device x settings table lists rows no asset uses |
| `Renderer::capabilityTable(SceneHandle)` | every resolver row of a glTF scene (used and unused), or the device x settings table (every row unused) for a built-in / unknown scene; resolved at the call from the caps, the cvars and the scene's asset use (`engine/renderer/CapabilityTable.cpp`, the executable form of the spec 6.2 table); the viewer's capability table (Task 7) |
| `SceneInfo::features`: the resolver rows with `used == true` | the F4 rows (`skinning`, `morph targets`, `KHR_animation_pointer`, `KHR_animation_pointer: <extension>`) keep their names and detail strings; a glTF scene now also lists core PBR, IBL, the lights / shadow rows its lights use, the decoders / KTX2 its extensions use, the render features from later phases (Off "from F<n>") and one Off "renders from F<n>" row per used later-phase extension (a static scene is no longer empty). Resolved at the call: a per-frame cvar (`r.Shadow.Enable`) shows at once |
| `FrameStats::pipelineCount`, `FrameStats::sceneRebuilds` | pbr + shadow pipelines the active glTF scene holds, and the scenes rebuilt at the start of the frame (Review Focus 3: a bounded pipeline cache under settings churn) |
| Runtime re-resolve (`Renderer.h` `capabilityTable` documentation) | a cvar flagged `RequiresPipelineRebuild` (`r.Deform.ForceCpu`, `r.Skin.T0MaxJoints`, `r.Morph.T0MaxTargets`) rebuilds every glTF scene's GPU model at the next `renderFrame` (after the GPU is idle); the active animations, layers, lights (asset and added, enabled flags) and environment are kept. F4 read these cvars only at `instantiate` |

`AssetInfo::messages` gets one `[info] feature <id>: ON|FALLBACK|OFF (<detail>)` line per used row at `instantiate`
(F4: only the deformation / pointer rows); a rebuild logs its rows instead of appending to `messages`. `headless`
prints `SceneInfo::features` as before (more lines now).

## F5 (plan F5 Task 4): permutation keys, `.shaderpack`

| Change | Why |
|---|---|
| `Scene.h`: `SceneInfo::permutations` | the distinct pbr permutation keys the scene's draws use, sorted (`T2_SKIN1_MORPH0_UNLIT0`; a CPU-deformed primitive uses SKIN0 MORPH0); follows a `RequiresPipelineRebuild` cvar after the rebuild (the F5 gate test: a cvar change selects the right permutation) |
| `RendererDesc::shaderDir` rule | `<shaderDir>/<target>.shaderpack` (spirv for Vulkan, dxbc for D3D11; `scripts/pack_shaders.py`, written by the `shaders` build step next to the loose tree) is used when present, else the loose `<shader>/<target>/<key>/` files; a pack that exists but is invalid is Error{2}, never a silent fallback |

Engine-internal: `renderer::PermutationKey` (tier + feature-group bits; `name()` = the `compile_shaders.py` key) replaces
the `std::format` key sites of `Passes.cpp`; `rhi::ShaderPack` reads the v1 format with bounds checks (spec 5.4).

## F5 (plan F5 Task 5): shadow tile cache, point-shadow budget, bench stats

| Change | Why |
|---|---|
| `Scene.h`: `FrameStats::cpuRecordMs`, `gpuWaitMs`, `drawCalls`, `shadowTiles`, `shadowTilesDrawn`, `shadowDraws` | the K-E bench breakdown (headless `--bench` prints them as the `frame_stats` line): CPU time of `renderFrame` up to the submit, submit -> fence (offscreen) / present returned (window), every draw of the frame (counted on the frame's command list: shadow tiles, tile clears, background, lit pass, debug UI), the plan's shadow tiles, the tiles re-rendered (the rest came from the cache) and the caster draws over them |
| `r.Shadow.MaxPointLights` implemented; registered default 16 -> 10 (rows 0 / 0 / 4 / 10 / 10) | only the N point lights with the largest `intensity / max(distance to the camera, 0.1)^2` (ties by index, enabled lights only) cast; the others light without a shadow; logged once per renderer when it keeps fewer. 10 x 6 point tiles + 4 cascades = the 64-tile atlas limit, so no row truncates; level 3 stays >= every f02 / f03 / f04 case's point-light count (1) and the Sponza bench's 8 |
| `r.Shadow.Cache` implemented (rows 1, 2, 4 = 1; default 0) | a shadow tile is re-rendered only when its key (light view-projection, tile rect, casters with their world matrix and pose version) changes; a changed tile is cleared inside its rect (`shaders/shadow/tile_clear.hlsl`); the first frame and an atlas resize render every tile. A cached frame is byte-identical to an uncached one (`unit.renderer.shadow.*`) |
| Resolver row "shadows: point" | Off "r.Shadow.MaxPointLights = 0" when the budget is 0 |

Hosts: headless `--no-validation` (only with `--bench`, otherwise exit 2; prints `bench: validation off (diagnostic)`;
`run_golden.py` never passes it) and the `frame_stats` bench line.

## F5 (plan F5 Task 6): scalability auto-detect

| Change | Why |
|---|---|
| `Settings.h`: `AutoDetectInput` (`tier`, `software`, `gpuMsPerFrame`), `AutoDetectResult` (`level`, `gpuMsPerFrame`, `reason`) | the value types of the spec 8 auto preset; the mapping (`settings::suggestLevel`, engine-internal) is PI = reference ms / measured ms x 100: >= 80 -> 3, >= 50 -> 2, >= 25 -> 1, else 0; an invalid timing -> 1; tier 0 -> at most 1, WARP -> 0; 4 is never suggested |
| `Renderer::autoDetectScalability()` -> `Result<AutoDetectResult>` | renders builtin:pbr-spheres into its own 1920 x 1080 target (10 warm-up + 30 timed frames; also on a windowed renderer), maps the median submit -> fence time of the timed frames (F5 Task 6 review: was the mean); does not apply the level (the host calls `Settings::setAllScalability(level, CVarSource::UserIni)`); the host's scenes, camera, time and target are untouched |

Hosts: headless `--autodetect` (prints `autodetect: level=<n> gpu_ms=<f> reason=<text>`, applies the level at UserIni
before rendering). `Config/DefaultScalability.ini` rows and their measured frame times: `docs/scalability.md`.

## F5 (plan F5 Task 7): viewer debug UI

| Change | Why |
|---|---|
| `Window.h`: `Key::F1` (appended; the earlier values keep their numbers) | the viewer's console focus key (F1 selects the Console tab and focuses its input) |

Host (apps/viewer, no further facade change): the CVar panel's tabs Console (`Settings::execute`), Scalability
(`Settings::setScalability` / `setAllScalability` at Console, `saveUserConfig`, `pendingRestart`,
`Renderer::autoDetectScalability`), Capabilities (`Renderer::capabilityTable`) and Frame (`Renderer::frameStats`);
the options `--config-dir`, `--user-dir`, `--ini`, `--sg`, `--no-autodetect`; `--backend` defaults to
`r.RHI.PreferredBackend`; the first interactive run auto-detects and saves the user ini.

## F6 (plan F6 Task 1): shadow cache default

| Change | Why |
|---|---|
| `r.Shadow.Cache` registered default 0 -> 1, `[ShadowQuality@3]` row 0 -> 1 | the F5 sg 3 vs sg 4 diagnosis (plan F6 Task 1): without the cache, level 3 re-rendered all 63 shadow tiles of the animated reference scene every frame (18.40 ms vs 15.44 ms with the cache, vulkan, validation off; `docs/scalability.md`). The cache is pixel-neutral (F5 `unit.renderer.shadow.*`), so every f02..f05 render hash stays identical |

## F6 (plan F6 Task 2): material extension data, KHR_texture_transform, anisotropic filtering

| Change | Why |
|---|---|
| `rhi/Types.h`: `SamplerDesc::maxAnisotropy` (default 1; > 1 = anisotropic, clamped to the caps) | `r.Texture.MaxAnisotropy` for glTF samplers with LINEAR mag and `*_MIPMAP_LINEAR` min (Sample-Viewer `gltfWebGl.setSampler`); D3D11 `D3D11_FILTER_ANISOTROPIC`, Vulkan `anisotropyEnable` |
| `rhi/DeviceCaps.h`: `maxSamplerAnisotropy` (after `maxUniformBufferBytes`; `capsToJson` / `capsFromJson`, `docs/caps/*.json` = 16) | D3D11 16 at every feature level; Vulkan `limits.maxSamplerAnisotropy` when the device has `samplerAnisotropy` (the RHI then enables the feature), else 1 |
| `r.Texture.MaxAnisotropy` implemented (default 8; reference mode forces 16 = refgen's recorded `maxAnisotropy`) | applied when a scene is instantiated (not `RequiresPipelineRebuild`: no scalability row triggers a rebuild); resolver row "texture anisotropy" ON "<n>x, LINEAR mag + MIPMAP_LINEAR min" / OFF "r.Texture.MaxAnisotropy = 1" / OFF "device has no anisotropic filtering". Changes textured renders (accepted plan-owner decision; per-case evidence in the f06.t02 worklist row) |
| `r.Asset.MaxInstances` (int, default 65536) | an `EXT_mesh_gpu_instancing` node keeps its first N instances, with a warning (Review Focus 1; rendering in Task 3) |
| `KHR_texture_transform` Supported; resolver row "KHR_texture_transform" ON (shader-only UV matrix) | base texture slots; the pointer kinds `.../KHR_texture_transform/{offset,rotation,scale}` of the base slots animate (`SceneInfo::features` "material properties"); a material extension's own texture-transform pointer stays Off with that extension until its task |
| `EXT_lights_image_based` now "supported from F8" | moved with the IBL work (plan F6 Global Constraints) |
| `CVar.h`: `CVarRegistry::reset(name)` (Task 2 review) | puts a cvar back to its default value at `CVarSource::Default` and clears a pending `RequiresRestart` value with its source floor; a test that forced a value at Code (reference mode) can restore the process-wide registry, so later lower-source sets work again. Listeners fire only on a value change; false for an unknown name. A `RequiresRestart` cvar after `markStarted()` keeps its running value and fires no listener (the restart rule of `set()`); only its pending value and source floor are cleared (Task 2 review round 3). Accepted by the plan owner (plan F6 decision answer 3, 2026-12-04) |
| "texture anisotropy" row of a glTF scene (Task 2 review) | reports the anisotropy the scene's samplers were built with; when `r.Texture.MaxAnisotropy` differs, the detail adds " (r.Texture.MaxAnisotropy = <n> applies when the scene is instantiated again)". The device table (built-in / unknown scene) shows the cvar at once |
| `SamplerDesc::maxAnisotropy` > 1 is linear in min, mag and mip on every backend (Task 2 review) | D3D11_FILTER_ANISOTROPIC has no nearest variant; Vulkan now forces LINEAR / LINEAR / LINEAR with `anisotropyEnable`, so e.g. glTF LINEAR mag + NEAREST_MIPMAP_LINEAR min samples the same on both |

## F6 (plan F6 Task 3): unlit, emissive_strength, ior, node visibility, GPU-instancing expansion

| Change | Why |
|---|---|
| `Scene.h`: `NodeInfo::visible` (default true) | the node's `KHR_node_visibility` `visible` in the file (the rest value); a node is drawn when it and every ancestor are visible at the current pose (README at `da88a3b`) |
| `KHR_materials_unlit`, `KHR_materials_emissive_strength`, `KHR_materials_ior`, `KHR_node_visibility`, `EXT_mesh_gpu_instancing` Supported (no "parsed and ignored" info line; a file requiring one of them loads) | they render: unlit as the `UNLIT1` key (pbrShader `MATERIAL_UNLIT`), emissive strength and ior as base-key uniforms (`f_emissive *= u_EmissiveStrength`, `getIorInfo`), visibility per frame (hidden subtrees skip their draws, shadow casters and punctual lights), instancing as one draw per instance |
| cvars `r.Material.Unlit`, `r.Material.EmissiveStrength`, `r.Material.Ior` (bool, default 1, `RequiresPipelineRebuild`, no scalability group, not forced by reference mode) | spec §8 "one cvar per optional extension"; 0 renders the material as without the extension (Sample-Viewer `enabledExtensions`); the resolver row is then Off "<cvar> = 0" |
| resolver rows `KHR_materials_unlit` (ON "shader-only (UNLIT key)"), `KHR_materials_emissive_strength`, `KHR_materials_ior` (ON "shader-only (uniform)"), `KHR_node_visibility` (ON "per-frame: hidden subtrees skip draws, shadow casters and lights"), `EXT_mesh_gpu_instancing` (FALLBACK "per-instance draws: instanced draw from F8", every tier; spec §6.2 row updated) | the per-extension rows (ids = the extension names, as plan Task 4 extends them) |
| `SceneInfo::drawCount` counts every instance of an `EXT_mesh_gpu_instancing` node (instances x primitives); `SceneInfo::permutations` lists `UNLIT1` keys | one draw item per instance until F8 hardware instancing; the unlit key is a real permutation now |
| KHR_animation_pointer: `/materials/{m}/extensions/KHR_materials_emissive_strength/emissiveStrength`, `.../KHR_materials_ior/ior` and `/nodes/{n}/extensions/KHR_node_visibility/visible` animate (were Off "renders from F6"); a material without the extension has no rest value: the channel is ignored with the "cannot animate" warning (Sample-Renderer) | `SceneInfo::features` lists them under "material" / "node" properties; a bool is sampled as a float, 0 = false, any other value = true (KHR_animation_pointer README); an animation layer assigns it at weight >= 0.5 |

## F6 (plan F6 Task 4): feature-group permutations, MaterialExt bindings, per-extension cvars, resolver rows

| Change | Why |
|---|---|
| `SceneInfo::permutations`: pbr keys are `T<t>_SKIN<s>_MORPH<m>_UNLIT<u>_LAYER<l>_TRANS<x>` (were `..._UNLIT<u>`) | the LAYER (`FG_CLEARCOAT_SHEEN_SPEC`) and TRANS (`FG_TRANSMISSION_VOLUME`) feature groups (spec K-A); a material with clearcoat / sheen / specular / iridescence / anisotropy / retroreflection uses LAYER1, one with transmission / volume / dispersion / diffuse transmission TRANS1, an unlit one neither (`permutations.json` "exclusive"). Their bodies are stubs until plan F6 Tasks 5-8: every render is unchanged |
| cvars `r.Material.Clearcoat`, `.Sheen`, `.Specular`, `.Iridescence`, `.Anisotropy`, `.Retroreflection`, `.Volume`, `.Dispersion`, `.DiffuseTransmission`, `r.Transmission.Enable` (bool, default 1, `RequiresPipelineRebuild`, no scalability group, not forced by reference mode) | spec §8 "one cvar per optional extension" (with Task 3's three: thirteen); 0 clears the extension's bit, and a group whose bits are all off leaves the key |
| resolver: the F5 "transmission" row is replaced by one row per material extension (ids = the extension names: clearcoat, sheen, specular, iridescence, anisotropy, retroreflection, transmission, volume, dispersion, diffuse_transmission, variants) | each is OFF "renders from F6, Task <n>" until its task renders it (this text wins over the cvar's "= 0"); a device with too few samplers per stage drops a group: FALLBACK "base PBR: <LAYER\|TRANS> group dropped (<n> samplers > <limit>)" (LAYER first; 8 base + 5 LAYER + 3 TRANS samplers). The device table has 42 rows |

## F6 (plan F6 Task 5): clearcoat, specular, sheen (Charlie IBL)

| Change | Why |
|---|---|
| `KHR_materials_clearcoat`, `KHR_materials_sheen`, `KHR_materials_specular` Supported (no "parsed and ignored" info line; a file requiring one of them loads) | they render in the LAYER group: the Sample-Viewer 1.1.0 ports `getClearCoatInfo`, `getSheenInfo`, `getSpecularInfo`, `getIBLRadianceCharlie`, `getPunctualRadianceClearCoat` / `Sheen` and pbrShader's layering (shaders/pbr/material_info.hlsli, brdf_ext.hlsli, pbr.hlsl `layerColor`, lights.hlsli `punctualLightingLayer`) |
| resolver rows `KHR_materials_clearcoat`, `KHR_materials_sheen`, `KHR_materials_specular` ON "shader-only (LAYER group)"; with the extension's cvar at 0, OFF "r.Material.<X> = 0" | the rows' task is done (no "renders from F6, Task 5" text) |
| KHR_animation_pointer: `/materials/{m}/extensions/KHR_materials_clearcoat/{clearcoatFactor, clearcoatRoughnessFactor, clearcoatNormalTexture/scale}`, `.../KHR_materials_sheen/{sheenColorFactor, sheenRoughnessFactor}`, `.../KHR_materials_specular/{specularFactor, specularColorFactor}` and `.../<extension>/<texture>/extensions/KHR_texture_transform/{offset, rotation, scale}` of their textures animate (were Off "renders from F6") | `SceneInfo::features` lists them under "material properties"; the material must have the extension (Sample-Renderer's rest value), a texture property its texture, a transform its `KHR_texture_transform`, else the channel is ignored with the "cannot animate" warning. A posed value outside its schema range is clamped where it enters the cbuffer (NaN: the schema default), with one warning per material and property |
| cvar `r.IBL.SheenAlbedoLut` (bool, default 1, `RequiresPipelineRebuild`, no scalability group; reference mode forces 0). Named `r.Material.SheenAlbedoLut` in commit 797cd95; renamed in the Task 5 / 6 review because it is no per-extension switch (the plan's 13 `r.Material.*` / `r.Transmission.Enable` cvars stay "default 1, not forced by reference mode") | 1: the sheen albedo scaling reads Sample-Renderer's `lut_sheen_E.png` (embedded, `engine/renderer/data/`); 0: `u_SheenELUT` samples 0 (albedoSheenScaling = 1). glTF-Sample-Viewer 1.1.0 never uploads that PNG (its environment loader sets `sheenELut.initialized = true`, module l. 20322, so `webGl.setTexture` skips the upload, l. 2181, and the incomplete texture samples 0); reference mode reproduces that. SheenChair mean FLIP vs the reference, reference mode: 0.0842 (vulkan) / 0.0841 (d3d11) with the LUT, measured with the reference-mode row temporarily set to 1; 0.0199 / 0.0196 without (build/f6_t6r/sheen/). Accepted by the plan owner (plan F6 f06.t05 / f06.t06 decision answer 2, 2026-12-05) |
| the sheen IBL (Charlie cube, Charlie LUT, sheen-E LUT frame bindings) is built only for a scene with a LAYER key | iblSampler cubeMapToSheen / sampleCharlieLut on the GPU (T1 / T2) or the CPU twin (T0, the builtin environment) |

## F6 (plan F6 Task 6): iridescence, anisotropy, retroreflection

| Change | Why |
|---|---|
| `KHR_materials_iridescence`, `KHR_materials_anisotropy`, `KHR_materials_retroreflection` Supported (no "parsed and ignored" info line; a file requiring one of them loads) | they render in the LAYER group: the Sample-Viewer 1.1.0 ports `evalIridescence`, `evalSensitivity`, `getIridescenceInfo`, `getAnisotropyInfo`, `D_GGX_anisotropic`, `V_GGX_anisotropic`, `BRDF_specularGGXAnisotropy`, `getIBLRadianceAnisotropy` and pbrShader's iridescence mix (shaders/pbr/iridescence.hlsli, material_info.hlsli, brdf_ext.hlsli); retroreflection follows the registry README at KhronosGroup/glTF da88a3b (the metal / dielectric BRDFs blended with their V_retro variants, punctual and image-based; the image-based term applies the README's f(L, V_retro) rule to the split-sum lookup, which the README does not name: derived, accepted by the plan owner as Option A, plan F6 f06.t05 / f06.t06 decision answer 1, 2026-12-05; checked by own goldens and the isolating `retroreflection_ibl.gltf` test) |
| resolver rows `KHR_materials_iridescence`, `KHR_materials_anisotropy`, `KHR_materials_retroreflection` ON "shader-only (LAYER group)"; with the extension's cvar at 0, OFF "r.Material.<X> = 0" | the rows' task is done |
| KHR_animation_pointer: `/materials/{m}/extensions/KHR_materials_iridescence/{iridescenceFactor, iridescenceIor, iridescenceThicknessMinimum, iridescenceThicknessMaximum}`, `.../KHR_materials_anisotropy/{anisotropyStrength, anisotropyRotation}` and the `KHR_texture_transform` of their textures animate (were Off "renders from F6"); `.../KHR_materials_retroreflection/*` is Unsupported ("cannot animate", the README marks no property animatable and Sample-Renderer has no retroreflection) | Sample-Renderer's `animatedProperties` of the two extensions; posed values are clamped to the schema range with one warning per material and property, as Task 5. Task 6 review (Review Focus 1): `iridescenceIor` and `iridescenceThicknessMinimum` / `Maximum` also have a finite maximum of 1e6 (static file values and posed values; `scene::kMaxIridescenceIor` / `kMaxIridescenceThickness`): 3e38 is valid per schema but overflowed float in evalIridescence (a black surface). The warning reads `material <i>: <extension>.<property> <value> outside [<min>, <max>], clamped to <value> (warned once per material and property)` |
| `KHR_materials_retroreflection.retroreflectionTexture` shares the anisotropy sampler (one warning "sampler differs, uses <first slot>'s" when their glTF samplers differ) | the LAYER1_TRANS1 key already binds the D3D11 maximum of 16 samplers per stage; the plan's Task 4 slot list had no retroreflection texture (slot 14, `MaterialExtCB` 704 bytes / 15 slots; accepted by the plan owner, decision answer 4, 2026-12-05) |

Later change to the last row (see 1.2.1 above): the textures of one extension no longer share a sampler when their glTF samplers differ. The
material's distinct samplers take the registers its key has (LAYER 5, TRANS 4, both 7; the 16-sampler maximum stays) and
the shader picks one by index, so "sampler differs, uses ..." is gone; a material whose extension textures use more
different samplers than that warns "needs a sampler beyond the <n> different ones ..." and uses the first.

## F6 (plan F6 Task 7): transmission pass, volume, dispersion, T0 fallback

| Change | Why |
|---|---|
| `KHR_materials_transmission`, `KHR_materials_volume`, `KHR_materials_dispersion` Supported (no "parsed and ignored" info line; a file requiring one of them loads, e.g. ChronographWatch) | they render in the TRANS group with the transmission pass: the Sample-Viewer 1.1.0 ports `getTransmissionInfo`, `getVolumeInfo`, `getIBLVolumeRefraction` (three-ray dispersion), `getTransmissionSample`, `getPunctualRadianceTransmission`, `getVolumeTransmissionRay`, `applyVolumeAttenuation`, `applyIorToRoughness` and pbrShader's `mix(f_diffuse, f_specular_transmission, transmissionFactor)` / punctual order (shaders/pbr/volume.hlsli, material_info.hlsli, pbr.hlsl, lights.hlsli) |
| transmission pass (engine/renderer/Transmission.h): with a transmissive draw (TRANS group kept and the transmission bit), the environment, the opaque draws and (quality 3) the blend draws render with linear output into a square RGBA8 target whose mips are generated; the main pass then draws background, opaque, transmissive back to front, blend | Sample-Renderer drawScene (module l. 4227-4296). A scene without a transmissive draw records the F5 commands and allocates no target. Known difference (a `thresholdReason` where it matters): Sample-Viewer renders the target with 4x MSAA, this renderer without (F8) |
| `r.Transmission.Quality` takes effect (0: 512² copy without mips, approximate blur; 1: 512² + mips; 2: 1024² + mips; 3: 1024² + mips + blend draws in the copy = Sample-Viewer); reference mode forces 3; T0 always uses the 1024² single-level copy with the approximate blur | read every frame, not `RequiresPipelineRebuild` (implementer's record; the plan's Architecture lists it on the rebuild path): every `sg.EffectsQuality` row sets it, and the F5 settings invariant (`test_settings_churn`) is that no scalability row rebuilds a scene. A change recreates the target at the next frame |
| resolver rows: `KHR_materials_transmission` ON "transmission pass: <size>², mips, <environment + opaque[ + blend]>", FALLBACK "512² copy without mips (r.Transmission.Quality = 0)", T0 FALLBACK "single-level screen copy, approximate blur (no mips)", OFF "r.Transmission.Enable = 0"; `KHR_materials_volume` / `KHR_materials_dispersion` follow it (ON "shader-only (TRANS group)", the transmission row's FALLBACK as "with the transmission pass: ...", OFF "r.Transmission.Enable = 0", their own cvar at 0, or OFF "needs KHR_materials_transmission" for a material with the extension but no transmission) | plan F6 Task 7 rows |
| `FrameStats::transmissionMs` | CPU milliseconds (wall clock) from the split of the draws into opaque / transmissive / blend to the end of the recorded transmission pass (mip generation included); 0 when the pass did not run. The span holds the target (re)creation and the copy pass's pipelines, bind groups and commands, and also the shadow-atlas recording and the main pass's pipelines and bind groups, which run in between: an upper bound of the pass's own CPU cost, part of `cpuRecordMs` (documented as measured, plan owner answer 2 of f06.t10, 2026-12-22). The RHI has no GPU timer queries, so the GPU cost of the pass shows in `gpuWaitMs` (the bench compares quality levels) |
| KHR_animation_pointer: `/materials/{m}/extensions/KHR_materials_transmission/transmissionFactor`, `.../KHR_materials_volume/{thicknessFactor, attenuationDistance, attenuationColor}`, `.../KHR_materials_dispersion/dispersion` and the `KHR_texture_transform` of `transmissionTexture` / `thicknessTexture` animate (were Off "renders from F6") | Sample-Renderer's `animatedProperties` of the three extensions (`KHR_materials_ior/ior` animates since Task 3). Review Focus 1: `dispersion` and `thicknessFactor` have a finite maximum of 1e6 (`scene::kMaxDispersion` / `kMaxThickness`, static and posed, one warning per material and property): an infinite dispersion with ior 1 gave NaN iors, an infinite thickness NaN refraction coordinates |
| RHI: `TextureUsage::GenerateMips`, `ICommandList::generateMips(texture)`, `FormatCaps::mipGen` (docs/caps regenerated: `mipGen` per format) | the transmission target's mip chain (Sample-Renderer `generateMipmap`): D3D11 `GenerateMips`, Vulkan a linear `vkCmdBlitImage` chain; `createTexture` refuses `GenerateMips` without `RenderTarget | Sampled` or on a format without `mipGen` |

## F6 (plan F6 Task 8): diffuse transmission, KHR_materials_variants

| Change | Why |
|---|---|
| `KHR_materials_diffuse_transmission`, `KHR_materials_variants` Supported (no "parsed and ignored" info line; no F6 extension is LaterPhase any more) | diffuse transmission renders in the TRANS group: Sample-Viewer 1.1.0 `getDiffuseTransmissionInfo`, pbrShader's IBL term `getDiffuseLight(-n) * diffuseTransmissionColorFactor` (volume-attenuated over thickness x the mean model scale) mixed into `f_diffuse`, and the punctual `diffuse_btdf` mixed into `l_diffuse`, both by `diffuseTransmissionFactor`. The module multiplies by the diffuse-transmission colour only, not by the base colour as the plan's interface text says; the port follows the module (K-B, implementer's record) |
| `AssetInfo::materialVariants`; `Renderer::materialVariants(scene)`, `setMaterialVariant(scene, int)` (-1 = the glTF default materials; Error{2, "no material variant <i> (scene has <n>)"}), `materialVariant(scene)` | KHR_materials_variants: the selection takes effect at the next renderFrame through the F5 rebuild path (`ModelRenderer::create` takes the variant: draw keys, pipelines, material groups, the draw-list class and the shadow casters follow the new materials, exactly as a scene instantiated with them); the active animations, layers, lights and time are kept; selecting the current variant does nothing |
| headless `--variant <name|index>` (unknown: exit 2 `--variant: no variant <x> (have: <names>)`; prints `[info] variant <i>: <name>`) | the golden cases' `variant` key (plan F6 Task 1) |
| resolver rows: `KHR_materials_diffuse_transmission` ON "shader-only (TRANS group)" (OFF "r.Material.DiffuseTransmission = 0"); `KHR_materials_variants` ON "<n> variants, active <name|default>" (`ResolveInput::activeVariant`, `AssetUsage::variants`); `KHR_materials_volume` on a material with diffuse transmission but no transmission is ON (it attenuates the diffuse transmission) instead of "needs KHR_materials_transmission" | plan F6 Task 8 rows. `AssetUsage::materialExtensions` keeps every material a primitive can draw (its own and every variant's), so the group-drop row covers every selection |
| KHR_animation_pointer: `/materials/{m}/extensions/KHR_materials_diffuse_transmission/{diffuseTransmissionFactor, diffuseTransmissionColorFactor}` and the `KHR_texture_transform` of its two textures animate (were Off "renders from F6") | the plan's pointer kinds (Sample-Renderer 1.1.0 lists no animated property for the extension: "TODO: define animated properties"); posed values clamped to the schema range with one warning per material and property |

## F6 (plan F6 Task 9): no Off pointer, viewer Material tab

| Change | Why |
|---|---|
| KHR_animation_pointer: the F4 Off rule is gone (internal `scene::PointerTarget::Kind::Off` removed). A pointer to a `KHR_materials_*` extension without animatable properties (`KHR_materials_unlit`, or one outside the registry such as `KHR_materials_scatter`) or to a `KHR_texture_transform` outside the base and extension texture slots is Unsupported: warning "KHR_animation_pointer: cannot animate <pointer>; the channel is ignored", counted in `AnimationInfo::ignoredChannels` (was Off: an info line "<extension> renders from F6") | plan F6 Task 9: every extension F4 deferred renders now; the remaining forms have no property the renderer can animate (Sample-Renderer: "Cannot animate") |
| the resolver no longer writes "KHR_animation_pointer: <extension>" OFF rows (`SceneInfo::features`, `Renderer::capabilityTable`) | they came from Off pointers only |
| viewer (not facade): the CVar panel's Material tab: the KHR_materials_variants combo (logs `viewer: variant <name|default>`), one checkbox per `r.Material.*` switch and `r.Transmission.Enable`, the `r.Transmission.Quality` slider, all at the Console source | plan F6 Task 9 viewer Material tab (ctest `viewer.material.{vulkan,d3d11}`) |

## F7 (plan F7 Task 1): D3D12 backend id, DXIL shader target

| Change | Why |
|---|---|
| `rhi::Backend::D3D12` appended (the values of `Vulkan` and `D3D11` do not change), `toString` "d3d12"; accepted by `capsFromJson` | the D3D12 backend's id |
| `<shaderDir>/dxil.shaderpack` next to `spirv` / `dxbc`: `.shaderpack` stays at version 1, target field 2 = dxil. Internal: `rhi::shaderTarget(Backend)` / `backendOfShaderTarget(name)` (engine/rhi/ShaderLibrary.h) replace the per-place backend / target conditions | the D3D12 backend loads the T2 permutations as DXIL |

## F7 (plan F7 Task 2): D3D12 device

| Change | Why |
|---|---|
| `Renderer::compiledBackends()` lists `Backend::D3D12` in Windows builds (CMake `ENG_RHI_D3D12`, default ON), after Vulkan and D3D11. Built-in scenes render from plan F7 Task 3 on; a glTF scene fails until plan F7 Task 5 (exit 2, a T1 shader key that the dxil pack does not have) | the D3D12 device, resources, upload and readback exist |
| `rhi::NativeHandles` gains `d3d12Device` (`ID3D12Device*`) and `d3d12Queue` (`ID3D12CommandQueue*`, direct queue), null on the other backends | plan F7 Task 2 |
| `rhi::DeviceCaps` comments: D3D12 `mipGen` = render + filter, `maxBindingsPerStage` follows the resource binding tier | documentation only |

## F7 (plan F7 Task 4): GPU frame time

| Change | Why |
|---|---|
| `FrameStats::gpuFrameMs` (appended) | GPU milliseconds from the first to the last command of the last finished frame, from timestamp queries (`rhi::DeviceCaps::timestampQueries`; 0 without them or before the first finished frame). Offscreen it is the last `renderFrame`; in a window an earlier frame, because reading never waits. Uploads and readbacks are not part of a frame |
| headless `--bench`: the `frame_stats` line ends with `gpu_frame_ms=<f>` (average over the timed frames) | the K-E cross-backend table (`scripts/bench_compare.py --cross`) |

## F7 (plan F7 Task 5): D3D12 renders the goldens

| Change | Why |
|---|---|
| glTF scenes render on `Backend::D3D12` (tier 2: the shader key's tier comes from `rhi::DeviceCaps::tier`, not from the backend id) | plan F7 Task 5 |
| `RendererDesc::gpuValidation` (default true, D3D12 only): GPU-based validation together with `validation` | plan F7 D6: on in headless and tests; an interactive host may turn it off. Two live D3D12 devices of one process need the same `validation` / `gpuValidation` values (Error{2}) |
| `Renderer::finish()` destroys the device after it released everything. On D3D12 with validation an object that outlives the device is a validation message: Error{4} "d3d12: <n> live object(s) at device teardown; first: <text>", counted in `validationErrorCount()`. A second call returns the first call's result; `instantiate` after it is Error{2}, `resize` / `setVsync` do nothing | the debug layer reports live objects only at the device's destruction; hosts keep one rule (finish, then the count) for their exit code |
| headless `--dump-caps` / `--dump-cvars` without a scene also calls `finish()`, so a message of the device's own teardown is exit 4 | the same rule for every device headless creates |

## F7 (plan F7 Task 6): D3D12 swapchain, runtime backend switch

| Change | Why |
|---|---|
| `Renderer::create` with a window works on `Backend::D3D12` (DXGI flip model, three buffers) | the D3D12 swapchain |
| `platform::WindowDesc` gains `std::optional<int32_t> x, y` (outer top-left corner, screen pixels; the OS chooses the place unless both are set), `platform::Window` gains `Position` and `position()` | a host that changes the backend creates a new window at the old place: a DXGI flip-model swapchain ties its window to DXGI, so another API cannot reuse it (plan F7 D11) |

A backend switch needs no new `Renderer` call: the host reads its state from the old renderer (`activeAnimations`,
`materialVariant`, `lights`), calls `finish()`, destroys the renderer and the window, and creates both again
(`apps/viewer/Session.{h,cpp}` is the example). The cvars are process-wide and stay.

## F7 (plan F7 Task 7): asynchronous loading

| Change | Why |
|---|---|
| `Renderer::loadAssetAsync(path)`, `assetStatus(asset)`, `pollAssets()`, `waitForAsset(asset)`; `AssetState { Unknown, Loading, Ready, Failed }` and `AssetStatus { state, error }` in `Scene.h` (which now includes `Result.h`) | a host keeps rendering while a file is read and decoded on worker threads (at most 4, made by the first call). Every call still belongs to the render thread; the state changes only in `pollAssets`, `waitForAsset`, `renderFrame` (it polls first) and `finish` |
| `instantiate` of a Loading asset is Error{2} "asset <id> is still loading", of a Failed one its load error; `assetInfo` is null until the asset is Ready | the rules of the asynchronous path; nothing changes for `loadAsset`, which keeps its result, its messages and their order |
| `releaseAsset` of a Loading asset cancels the load without waiting; `finish()` and the destructor cancel every load, and `finish()` leaves those assets Failed ("load cancelled") | no load outlives the renderer |

Creating the GPU objects stays in `instantiate`, on the render thread. Warnings of a load that fails go to the log only, as
with `loadAsset`.

## F7 (plan F7 Task 8): install package

| Change | Why |
|---|---|
| `cmake --install <build> --config <cfg> --prefix dist` writes the library as a package: `find_package(Engine 1.0 CONFIG)` gives the target `engine::facade` (one merged `engine.lib`, the public headers, Dear ImGui's `imgui.h` / `imconfig.h`, the system libraries, C++23, `/utf-8`) | a host builds without the source tree (`tests/install/consumer` is the example). The package holds one configuration: a Debug host needs a Debug install |
| the installed `headless` and `viewer` take shaders and `Config` from `<exe dir>/..`; an explicit option still wins. Without `assets/environments` they set `r.IBL.Environment=builtin` and log it | the test environment map is not shipped. A host passes `RendererDesc::shaderDir` itself, as before |
