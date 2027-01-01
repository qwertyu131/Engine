# Frame graph

Every frame is recorded through a frame graph (`engine/renderer/FrameGraph.h`). A pass declares the textures it reads and
writes; the graph then leaves out passes that feed nothing, creates the textures that live for one frame, derives the texture
barriers and the store ops, and records the passes. It uses only the RHI (`engine/rhi/Rhi.h`), so it is the same on every
backend.

This guide says how to add a pass, which rules the graph has, and what a new backend must provide. The header has the exact
contract of every call.

## A frame

`Renderer::renderFrame` makes one graph, imports the target (offscreen) or the back buffer, adds the passes and runs the graph.
The passes of a glTF scene, in this order; most frames have only some of them:

| Pass | Kind | Made by | When |
|---|---|---|---|
| `shadow`, `shadow.opaque` | raw | `ModelRenderer::addShadowPass` | a light with a shadow; the second one for casters that transmit light |
| `ssao.depth`, `ssao`, `ssao.blur` | raster | `ModelRenderer::addAmbientOcclusion`, `SsaoPass` | `r.AO.Mode` SSAO |
| `transmission`, `transmission.mips` | raster, raw | `TransmissionPass` | a transmissive draw |
| `splats.sort` | raw, `sideEffect()` | `ModelRenderer::addPasses` | splats sorted on the GPU |
| `main.<n>`, `opaque color`, `splats.<n>` | raster, raster, raw | `ModelRenderer::addPasses` | always `main.0`; the others split it at TAA's copy of the opaque colour and at each splat run |
| `motion.camera`, `motion.draws` | raster | `VelocityPass` | TAA or an SDK upscaler |
| `reactive`, `taa` | raster | `ReactivePass`, `TaaPass` | TAA; the mask, also for an SDK upscaler, when transparent draws exist |
| `upscale <name>` | raw, `ComputeRead` / `ComputeWrite` | `UpscalePass` | `r.Upscaler.Mode` is an SDK that works: in place of `taa`, `fsr1 *` and `upscale` |
| `fsr1 easu`, `fsr1 rcas` | raster | `Fsr1Pass` | `r.Upscaler.Mode` FSR1; `rcas` when `r.Upscaler.Sharpness` is above 0 |
| `upscale` | raster | `PostChain` | no upscaler, and `r.ScreenPercentage` other than 100 |
| `bloom.down.<n>`, `bloom.up.<n>` | raster | `BloomPass` | `r.Bloom.Quality` above 0; reads the image at output size, with FSR1 the one before `fsr1 easu` |
| `tonemap` | raster | `PostChain` | the HDR path: TAA, bloom, an upscaler, a screen percentage other than 100, or `r.HDR.Force` |
| `fxaa` | raster | `PostChain` | `r.TAA.Enable` on a T0 device |
| `debug ui` | raw | `Renderer::renderFrame` | the viewer's panels |

Without the HDR path the `main` passes write the target directly and the pixel shaders tonemap. A built-in scene is one raw pass
(`builtin scene`), and a frame without a scene one raster pass (`background`).

`FrameStats::graphPasses`, `graphCulled`, `graphBarriers`, `graphTransients` and `renderWidth` / `renderHeight` have the numbers
of the last frame. The viewer shows them in the Frame tab of its CVar panel.

## Textures

- `graph.create(name, desc)`: a **transient** texture. It has contents only inside this graph, comes from the `TransientPool`,
  and is destroyed after 8 frames without use. Give it every usage it needs, `Sampled` included. Two transient textures of one
  graph never share memory, also when their passes do not overlap.
- `graph.import(name, handle, &state, finalState, size)`: a texture that somebody owns: the target, the shadow atlases, the TAA
  history, the ambient occlusion. `state` is the owner's variable: the graph reads it, and writes it while it records. Start it
  with `ResourceState::Undefined` when the texture is made. `finalState` is the state after the last pass, if it matters.
- Whatever must survive the frame is imported. A transient texture is never a history.
- Import a texture once per graph: the graph takes two imports of the same texture for two textures.

An `FgTexture` is a number that is valid for the graph that returned it, until its `execute()`. Do not keep it for the next
frame. The null value (`FgTexture{}`) means "this frame does not have it"; check for it before declaring a use.

## Add a pass

### A full-screen pass

Most post effects are one pixel shader over the whole target. `PostPass` (`PostPass.h`) loads the shader, makes the pipeline of
each target format, and declares the uses:

```cpp
// once
auto pass = std::make_unique<PostPass>(device);
if (auto r = pass->load(shaderDir, "vignette"); !r) {
    return r;
}
// each frame
const FgTexture out = graph.create("vignette", postTexture(size, Format::RGBA16_FLOAT));
const VignetteCB cb{...};
if (auto r = pass->add(graph, "vignette", out, Format::RGBA16_FLOAT, "Vignette", std::as_bytes(std::span(&cb, 1)),
                       {{"sceneColor", color}, {"linearClamp", sampler}});
    !r) {
    return std::unexpected(r.error());
}
color = out; // what the next pass reads
```

1. Write `shaders/post/vignette.hlsl` with `VSMain` from `fullscreen.hlsli`, and `vignette.permutations.json` beside it
   (copy the one of `bloom_down`: the targets, and `tier0Variant` when T0 devices run the pass). Add the file to
   `shaders/library.json`.
2. All resources are in space 0. The names given to `add` are the names in the shader; the constant buffer has one, too.
3. Declare the pass where its input is ready. `PostChain::addPasses` holds the order of the post effects.
4. A setting that turns the pass on is a field of `PostSettings`, filled by `resolvePostSettings`. When the pass needs linear
   colour, `PostSettings::hdrPath()` must know the setting. A pass that is off declares nothing.
5. A new cvar that changes pixels also belongs into the list of reference mode (`kReference[]` in `RenderSettings.cpp`), and its
   feature into the capability table.

The object must live until the graph has run; `PostChain` owns the ones of today and makes each at its first use.

### A pass that draws

```cpp
graph.raster("motion.draws", [f, size](FgContext& c) -> Result<void> {
         ICommandList& cmd = c.cmd();
         cmd.setViewport({0.0f, 0.0f, float(size.width), float(size.height), 0.0f, 1.0f});
         cmd.setScissor({0, 0, size.width, size.height});
         ... // draws of f
         return {};
     })
    .color(out, FgLoad::Load)
    .depth(depth, FgLoad::Load);
```

- The graph begins and ends the render pass. The callback sets viewport and scissor.
- `FgLoad::Clear` clears, `Load` keeps, `DontCare` promises that the pass writes every pixel.
- Every texture that a bind group of the pass holds needs a `read()`, also one that the shader reads only in a branch.
- Pipelines, bind groups and buffer updates may fail. Do that work while you declare the passes, so that an error comes before
  anything is recorded, and keep the results in a `std::shared_ptr` that the callback copies.

### A pass that records by itself

`graph.raw()` is for work that is not one render pass: compute, `generateMips`, several render passes into parts of a texture
(the shadow atlas), or code with its own command list (the debug UI).

```cpp
graph.raw("transmission.mips", [this, target](FgContext& c) -> Result<void> {
         c.cmd().generateMips(c.texture(target));
         return {};
     })
    .use(target, FgAccess::Color)                // the state the callback finds
    .leaves(target, ResourceState::ShaderRead);  // the state it leaves, when that is another one
```

Barriers of buffers, and barriers between two render passes of the same raw pass, are the callback's work.

## Rules

- **Order.** Passes run in the order of their declaration. The graph never moves one.
- **Lifetime.** A callback runs in `execute()`, after the function that declared the pass has returned. Capture by value, or by a
  pointer to something that outlives the graph. `execute()` destroys all callbacks and empties the graph, also after an error.
- **Declaration.** Declare one pass completely before the next one: an `FgPassBuilder` is valid until then.
- **Culling.** A pass is left out when it has no `sideEffect()`, writes no imported texture, and no later pass reads what it
  writes. An attachment with `Clear` or `DontCare` is not a read of the earlier contents. A raw pass that writes only buffers
  needs `sideEffect()`: the graph does not see buffers.
- **Barriers.** One batch before each pass. No barrier when the state stays the same, with one exception: the first use of a
  texture in a graph, when it is a write. The frame before may still write that texture (two frames are in flight), so this one
  is needed and is counted.
- **Store ops.** An attachment is stored when it is imported or a later pass uses it, else its store op is `DontCare`. On
  tile-based GPUs this saves the bandwidth of the scene depth.
- **Whole textures.** A state holds for all mips and layers. A pass cannot read one mip of a texture and write another.
- **Read-only depth.** There is no such state: a pass that tests against the scene depth has it as an attachment and cannot
  sample it.
- **Errors.** These end the frame with exit code 4 before anything is recorded: a transient texture that is read or loaded before
  a pass wrote it, one texture as attachment and input of the same pass, a null texture, `leaves()` without `use()`, a raster pass
  without an attachment. An error of a callback ends its render pass, stops the graph and is returned.

## Tests of a pass

- `tests/unit/renderer/FakeDevice.h` records the RHI calls without a GPU: order, barriers, load and store ops
  (`test_frame_graph.cpp`).
- `FrameStats::graphPasses` shows that a pass is there when its setting is on, and only then (`test_post_chain.cpp`).
- The image tests run on every backend with validation, so a missing `read()` is a failure on Vulkan and D3D12. D3D11 ignores
  barriers and does not show it.
- With the effect off, the earlier goldens must keep their hashes.
- `viewer --compare <backendA>,<backendB> <file>` shows two backends next to each other with their FLIP value; `--compare-out`
  writes the picture.

## What a new backend must provide (F10 to F13)

The graph itself needs no change. It relies on these parts of `Rhi.h`:

| The graph or its passes use | The backend must |
|---|---|
| `barrier(TextureBarrier)` with the states `Undefined`, `RenderTarget`, `DepthWrite`, `ShaderRead`, `CopySrc`, `CopyDst`, `Present` | translate them, or do nothing where the API tracks textures itself, as D3D11 does. `Undefined` as the state before means: the contents may be lost. `RenderTarget -> RenderTarget` and `DepthWrite -> DepthWrite` come at a first use and order two frames |
| `LoadOp`, `StoreOp` | honour `Load`, `Clear` and `Store`. `DontCare` may do anything; where the API has no such load op, clear instead of load. On tile-based GPUs map the store op `DontCare` to the API's discard or invalidate, otherwise the graph saves nothing |
| textures with `RenderTarget` and `Sampled`, or `DepthStencil` and `Sampled` | support both for `RGBA16_FLOAT`, `RG16_FLOAT`, `R8_UNORM`, `D32_FLOAT` and the output formats (`RGBA8_UNORM`, `RGBA8_SRGB`, `BGRA8_SRGB`), and report it truthfully in `DeviceCaps::formatSupport`. The passes never filter depth. Bloom, FXAA, TAA and tonemap filter `RGBA16_FLOAT` or the output format linearly |
| `generateMips` inside a raw pass | fill mips 1 to n-1 and leave every mip in `ShaderRead` |
| `destroy` of a texture, bind group or buffer in use | wait until the GPU is done with it: the pool and `PostPass` destroy right after recording |
| `allocTransient` | give each frame its own memory: each pass writes its constants there while it is recorded |
| clip space and origin | follow the conventions at the top of `RhiTypes.h` (Z 0 to 1, origin top left, UV 0,0 = first row). No pass corrects for a backend |
| validation | count each message of severity warning or above (`validationErrorCount`), so that a wrong declaration fails a test |

Beyond the RHI:

- **Shaders.** `shaders/post` and `shaders/velocity` are compiled for SPIR-V, DXBC, DXIL and MSL. OpenGL ES and WebGPU need their
  targets added to the `permutations.json` files of these passes first.
- **Tier.** T0 devices have no TAA, motion vectors or SSAO; they run tonemap, upscale, bloom and FXAA from the
  `tier0Variant` shaders. The tier decides this (`resolvePostSettings`), never the backend.
- **Checks.** Render the f08 goldens on the new backend, run `test_frame_graph`, `test_post_chain`, `test_taa` and `test_bloom`,
  and look at the scene next to a finished backend with `viewer --compare` where both run on one machine.
