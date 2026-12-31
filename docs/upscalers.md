# Upscalers

How `r.Upscaler.Mode` works inside, for people who change an upscaler or add one. How to use the settings: docs/scalability.md,
"Upscalers". How to get an SDK, licences, network use: docs/upscaler-sdks.md. Where the passes are in a frame: docs/frame-graph.md.

FSR1 is a pass of the renderer (`engine/renderer/Fsr1.cpp`) and scales the output of TAA. FSR, DLSS and XeSS are SDKs behind
`eng::upscale::IUpscaler` (`engine/upscale/Upscaler.h`) and take the place of TAA. That code knows only the RHI, not the renderer.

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

**What was tested:** one machine, an NVIDIA RTX 3070 Ti. There FSR runs its analytic version (the machine learning one needs an AMD
GPU), and XeSS runs with DP4a (XMX needs an Intel GPU). FSR on Vulkan was checked on NVIDIA only: its shaders declare 32-bit
formats for storage images that have 16-bit formats, and other drivers may do something else with them (docs/upscaler-sdks.md).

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

| Input | Ours | FSR | DLSS | XeSS |
|---|---|---|---|---|
| Colour | linear HDR, before the tonemap, render size, moved by the jitter | HDR flag | HDR flag | HDR |
| Depth | D32, 0 near to 1 far | not inverted | not inverted | not inverted |
| Motion | uv(current) - uv(previous), y down, without the jitter, render size | scale -width, -height | scale -width, -height | scale -width, -height |
| Jitter | how far the image was moved: render pixels, x right, y down, at most 0.5 | as it is | as it is | as it is |
| Reactive mask | 0 to 0.9, more = less history; may be missing | reactive | not given | responsive pixel mask |
| Exposure | the colour is without `r.Exposure`; `Frame::exposure` has the value | auto exposure | auto exposure | auto exposure |

- **Signs.** A wrong sign of jitter or motion still gives an image, only a worse one. So the tests of each adapter render with each
  sign turned round (`Options::signs`) and want the right one to win (`tests/unit/upscale/UpscaleHarness.h`).
- **States.** The inputs come and go in `ComputeRead`, the output in `ComputeWrite`; `record()` runs outside a render pass. It gives
  the native command list to the SDK through `rhi::IForeignAccess`. Afterwards no pipeline or bind group counts as set.
- **Release.** What the GPU may still use is freed through `IForeignAccess::defer()`.
- **History.** `reset` is set with the first frame, after a change of size, scene or mode, and by
  `Renderer::resetTemporalHistory()`.
- **Number of offsets.** 8 x ratio x ratio. **Mip bias:** log2(render / output), and 1 less for DLSS and FSR.
- **Vulkan.** Extensions and features have to be there when the device is made: `Provider::vulkanNeeds`.

## Add an upscaler

1. **Fetch and build.** An entry in `scripts/upscaler_sdks.lock.json` with version, hashes and licence id; an option
   `ENG_UPSCALE_<NAME>` and a target `eng_sdk_<name>` in `cmake/Upscalers.cmake`. The build without it must stay whole. A file of the
   SDK is never committed nor installed; `tests/install/run_install.py` takes the names from the lock file.
2. **Adapter.** `engine/upscale/<name>/<Name>.cpp` with a `Provider`: `probe`, `create`, `vulkanNeeds` and, if a probe has an effect
   outside the process, `quickReason`. A second body for the build without the SDK answers `reason::builtWithout`. Add it to
   `Registry.cpp`; the code that says "always three" has to change with it.
3. **Resolver.** `Kind` and `Mode` already have `MetalFX`; anything else needs a name there, in `r.Upscaler.Mode` and in `UpscalerInfo`.
   Then its reasons, its missing qualities and its place in `Auto` (`Resolve.cpp`).
4. **Tests.** `tests/unit/upscale/test_<name>.cpp` with the shared contract, `unit.renderer.upscaler_sdks` for the changes at run
   time, cases in `scripts/upscaler_cases.json` for the look on real scenes, and the rows of this page.

**MetalFX (F13).** It becomes a fourth provider and replaces the fixed reason in `Resolve.cpp`. It needs `IForeignAccess` on Metal. The
spatial kind is a scaler like FSR1, the temporal kind fits `IUpscaler`.

**Frame generation (F14)** is not an `IUpscaler`: it makes extra images after the user interface and works together with the
swapchain. It can use the same depth, motion, `IForeignAccess` and SDK fetching.
