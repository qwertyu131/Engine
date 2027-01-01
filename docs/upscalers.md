# Upscalers

How `r.Upscaler.Mode` works inside, for people who change an upscaler or add one. How to use the settings: docs/scalability.md,
"Upscalers". How to get an SDK, licences, network use: docs/upscaler-sdks.md. Where the passes are in a frame: docs/frame-graph.md.

FSR1 is a pass of the renderer (`engine/renderer/Fsr1.cpp`) and scales the output of TAA. FSR, DLSS and XeSS are SDKs behind
`eng::upscale::IUpscaler` (`engine/upscale/Upscaler.h`) and take the place of TAA. That code knows only the RHI, not the renderer.
MetalFX is a framework of macOS and iOS behind the same interface: section "MetalFX".

## Status table

The reasons are the literal texts of `engine/upscale/Resolve.cpp`. Without the SDK every cell of its row that is not refused by the
API or the GPU says "built without the <name> SDK".

| | D3D12 | D3D11 | Vulkan |
|---|---|---|---|
| FSR1 | yes, every tier | yes, also feature level 10_0 | yes |
| FSR | yes | "the AMD FSR SDK 2.4 has no D3D11 backend" | yes, checked on NVIDIA only (below) |
| DLSS | NVIDIA RTX | NVIDIA RTX, feature level 11_0 | NVIDIA RTX |
| XeSS | yes | "XeSS on D3D11 needs an Intel Arc GPU"; not implemented, also on such a GPU | yes |
| MetalFX | "MetalFX exists only on Apple platforms" | the same | the same |

Other reasons: "software rasterizer" (WARP, all three SDKs), "DLSS needs an NVIDIA RTX GPU", "DLSS needs driver <n> or newer",
"<dll> not found next to the executable", "the Vulkan device was created without the extensions of <name>: ...",
"<name> failed to start: ..." and "<name> failed: ..." (in a frame; it stays off after that).

**OpenGL ES and WebGPU:** FSR1 on both tiers, in an app and in a browser. The SDKs need native access to the device, which these
backends do not give. They have no mip bias either (OpenGL ES 3.x and WebGPU know none for a sampler), so `r.Upscaler.MipBias` has no
effect there and textures are blurrier than on the other backends. FSR1 was tested with OpenGL ES on a desktop driver; its WGSL is
compiled by every build with the web shaders.

**What was tested:** one machine, an NVIDIA RTX 3070 Ti. There FSR runs its analytic version (the machine learning one needs an AMD
GPU), and XeSS runs with DP4a (XMX needs an Intel GPU). FSR on Vulkan was checked on NVIDIA only: its shaders declare 32-bit
formats for storage images that have 16-bit formats, and other drivers may do something else with them (docs/upscaler-sdks.md).

## MetalFX

`engine/upscale/metalfx/`. Nothing is fetched: the framework is part of macOS 13 and iOS 16. A mode, `MetalFX`, stands for two scalers;
`metalFxStatus` (`MetalFxChoice.cpp`, tested on every platform) takes one by what the device says to `supportsDevice:`.

| Device has | Used | Capability row "upscaler" |
|---|---|---|
| the temporal scaler | temporal, in the place of TAA | ON: "MetalFX temporal, Quality (1.5x)" |
| only the spatial scaler | spatial: it scales the output of TAA, as FSR1 does | FALLBACK: "MetalFX spatial, Quality (1.5x); temporal scaler not supported by '<device>'" |
| neither | none | OFF: "MTLFXSpatialScalerDescriptor supportsDevice is false on '<device>'" |
| the iOS simulator | none; its SDK has no MetalFX | OFF: "the iOS simulator has no MetalFX" |

**Status.** No Mac, iPhone or iPad was used; the runs are those on the Apple Paravirtual device of a GitHub runner, which has the
spatial scaler and not the temporal one.

| Part | macOS | iOS |
|---|---|---|
| Spatial | PASS (paravirtual, CI); NOT VERIFIED (hardware) | COMPILED, runtime NOT VERIFIED |
| Temporal | COMPILED, runtime NOT VERIFIED | COMPILED, runtime NOT VERIFIED |

- **Quality.** MetalFX does not name a render size, so ours is the ratio of the quality. The temporal scaler has a largest ratio per
  device (`supportedInputContentMaxScaleForDevice:`); above it the mode is off with that reason, it does not change to spatial.
- **Not for `Auto`,** as the order of the spec does not have it.
- **The spatial scaler sharpens,** as FSR1 does, and has no setting for it. Edges are nearer to a render of the output size than with the
  bilinear filter, but the values next to them go beyond (0.83 beside an edge of 0.75). By the mean FLIP against a native render it is
  farther away than the bilinear filter in most scenes: DamagedHelmet at half size 0.046 against 0.029, FSR1 0.044 (plan F13, "Task 11,
  as built").
- **Reactive mask:** from macOS 14.4 and iOS 17.4. The scaler is made again when the mask comes or goes.
- **Mip bias** on Metal needs `MTLSamplerDescriptor.lodBias`, which exists from macOS 26 and iOS 26 and in a build with that SDK. For
  macOS it is COMPILED (job `build-macos-26`), runtime NOT VERIFIED: every test runs on macOS 15. For iOS it was not even compiled, as
  the CI builds with an older SDK. Elsewhere `r.Upscaler.MipBias` has no effect on Metal, for FSR1 too: textures are blurrier than on
  the other backends.

## Which one runs

- A named mode runs that upscaler or none. The reason is logged once, and it is in the capability row "upscaler".
- `Auto` takes the first one that works: DLSS, XeSS on XMX, FSR with machine learning, FSR analytic, XeSS on DP4a, FSR1.
  An upscaler without the chosen quality is passed over, so `Auto` with UltraQuality never gives DLSS.
- `Renderer::upscalers()` lists all five. Its first call starts FSR and XeSS to ask them. DLSS is asked only when the mode is `DLSS`
  or `Auto`, or with `upscalers(true)`, because NVIDIA's driver then contacts NVIDIA (decision D14 of plan F9). Until then it is
  "not checked".

**The viewer** shows this in the tab "Frame", section "upscaler". The section is closed at first, and nothing is asked while it is
closed. Opening it asks FSR and XeSS, the button "Check DLSS" asks DLSS. While DLSS is in use the section shows the attribution to
NVIDIA. `viewer --compare` with a mode writes the upscaler of each side, or the reason, below its name.

## Quality

The ratio is output / render size per axis; the render size is rounded up. An SDK may ask for a size of its own near it.

| `r.Upscaler.Quality` | Ratio | FSR1 | FSR SDK | DLSS (NGX) | XeSS SDK |
|---|---|---|---|---|---|
| UltraPerformance | 3.0 | no | Ultra Performance | Ultra Performance | Ultra Performance |
| Performance | 2.0 | yes | Performance | Performance (`MaxPerf`) | **Balanced** |
| Balanced | 1.7 | yes | Balanced | Balanced | **Quality** |
| Quality | 1.5 | yes | Quality | Quality (`MaxQuality`) | **Ultra Quality** |
| UltraQuality | 1.3 | yes | no name; the size is given | no | **Ultra Quality Plus** |
| Native | 1.0 | no | Native AA | DLAA | Native Anti-Aliasing |

The names of XeSS are one step off since its version 1.3. We go by the ratio, so a change of the mode does not change the render size.

## Conventions

`upscale::Frame` has one meaning for all; each adapter translates it.

| Input | Ours | FSR | DLSS | XeSS | MetalFX temporal (not run) |
|---|---|---|---|---|---|
| Colour | linear HDR, before the tonemap, render size, moved by the jitter | HDR flag | HDR flag | HDR | as it is |
| Depth | D32, 0 near to 1 far | not inverted | not inverted | not inverted | `depthReversed` = NO |
| Motion | uv(current) - uv(previous), y down, without the jitter, render size | scale -width, -height | scale -width, -height | scale -width, -height | scale -width, -height |
| Jitter | how far the image was moved: render pixels, x right, y down, at most 0.5 | as it is | as it is | as it is | as it is |
| Reactive mask | 0 to 0.9, more = less history; may be missing | reactive | not given | responsive pixel mask | reactive mask |
| Exposure | the colour is without `r.Exposure`; `Frame::exposure` has the value | auto exposure | auto exposure | auto exposure | auto exposure |

- **Signs.** A wrong sign of jitter or motion still gives an image, only a worse one. So the tests of each adapter render with each
  sign turned round (`Options::signs`) and want the right one to win (`tests/unit/upscale/UpscaleHarness.h`).
- **States.** The inputs come and go in `ComputeRead`, the output in `ComputeWrite`; `record()` runs outside a render pass. It gives
  the native command list to the SDK through `rhi::IForeignAccess`. Afterwards no pipeline or bind group counts as set.
- **Release.** What the GPU may still use is freed through `IForeignAccess::defer()`.
- **History.** `reset` is set with the first frame, after a change of size, scene or mode, and by
  `Renderer::resetTemporalHistory()`.
- **Number of offsets.** 8 x ratio x ratio. **Mip bias:** log2(render / output), and 1 less for DLSS, FSR and temporal MetalFX.
- **Vulkan.** Extensions and features have to be there when the device is made: `Provider::vulkanNeeds`.

## Add an upscaler

1. **Fetch and build.** An entry in `scripts/upscaler_sdks.lock.json` with version, hashes and licence id; an option
   `ENG_UPSCALE_<NAME>` and a target `eng_sdk_<name>` in `cmake/Upscalers.cmake`. The build without it must stay whole. A file of the
   SDK is never committed nor installed; `tests/install/run_install.py` takes the names from the lock file.
2. **Adapter.** `engine/upscale/<name>/<Name>.cpp` with a `Provider`: `probe`, `create`, `vulkanNeeds` and, if a probe has an effect
   outside the process, `quickReason`. A second body for the build without the SDK answers `reason::builtWithout`. Add it to
   `Registry.cpp`; the tests that count the providers have to change with it. One that only scales says so with `IUpscaler::spatial()`:
   it gets colour and output, and TAA stays.
3. **Resolver.** A new one needs a name in `Kind` and `Mode`, in `r.Upscaler.Mode` and in `UpscalerInfo`. Then its reasons, its missing qualities and its place in `Auto` (`Resolve.cpp`).
4. **Tests.** `tests/unit/upscale/test_<name>.cpp` with the shared contract, `unit.renderer.upscaler_sdks` for the changes at run
   time, cases in `scripts/upscaler_cases.json` for the look on real scenes, and the rows of this page.

**Frame generation (F14)** is not an `IUpscaler`: it makes extra images after the user interface and works together with the
swapchain. It can use the same depth, motion, `IForeignAccess` and SDK fetching.
