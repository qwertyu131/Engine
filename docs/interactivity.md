# Interactivity (glTF behaviour graphs)

The engine runs the behaviour graph of a glTF asset: `KHR_interactivity` with all of its operations, and pointer input
through `KHR_node_hoverability` and `KHR_node_selectability`. Everything runs on the CPU (`engine/interactivity/`,
`engine/scene/Picking.*`). A scene whose graph does not run costs nothing extra.

## Extensions and pins

| Extension | What it gives | Source |
|---|---|---|
| `KHR_interactivity` | the graph: 135 core operations, custom variables and events, Object Model pointers, animation control | KhronosGroup/glTF `da88a3bbbe168cc728eddf71fa5e1915cc2c0629` (Ratified) |
| `KHR_node_selectability` | `event/onSelect`, the `selectable` property | same commit |
| `KHR_node_hoverability` | `event/onHoverIn`, `event/onHoverOut`, the `hoverable` property | same commit |

Conformance assets: KhronosGroup/glTF-Test-Assets-Interactivity `2df474fc6754b4882d4bea99ca305a2d6ff50b81` (CC-BY-4.0, not
in this repository).

An operation of an extension that the engine does not know does nothing, and its outputs have the default value of their
type, as the specification asks.

## Host API

The types are in `include/engine/Interactivity.h`, the calls are the last block of `include/engine/Renderer.h`.

```cpp
auto asset = renderer.loadAsset("door.glb");
auto scene = renderer.instantiate(*asset);
if (renderer.hasInteractivity(*scene)) {
    renderer.startInteractivity(*scene);              // the graph does not start by itself
}
while (running) {
    renderer.setCamera(camera);                       // 1. the graph sees the camera of this frame
    renderer.setPointer(renderer.pixelRay(x, y));     // 2. pixels, the centre of the first one is (0.5, 0.5)
    if (clicked) {
        renderer.select(renderer.pixelRay(x, y));     //    std::nullopt in setPointer = the pointer left
    }
    renderer.tickInteractivity(seconds);              // 3. any clock that does not go backwards
    for (const eng::GraphEvent& e : renderer.takeGraphEvents(*scene)) {
        // what the graph sent with event/send
    }
    renderer.renderFrame();                           // 4. shows what the graph did
}
renderer.sendGraphEvent(*scene, {"open", {}});        // host -> graph, received in the next tick
auto count = renderer.graphVariable(*scene, "count");
renderer.stopInteractivity(*scene);                   // back to the pose without the graph
```

- Time comes only from `tickInteractivity`. The first tick is the start time of the graph. The same calls with the same
  `r.Interactivity.Seed` give the same result.
- While the graph runs it is the only owner of the pose: `setActiveAnimations` and `setAnimationLayers` return an error, and
  `setTime` has no effect on the scene.
- An asset with a valid graph has no autoplay, also when the graph is never started: only the graph starts its animations.
- A material variant change or a pipeline rebuild keeps variables, delays and everything that the graph wrote.
- An event whose id does not begin with `_` also goes to the other running scenes of the same `Renderer`.
- `pointer/get` returns exactly the number that the graph wrote with `pointer/set`, as long as nothing else changed the
  property. The renderer itself keeps single precision, so other values read as `double(float(x))`.
- `Renderer::pick` returns the node under a ray for any glTF scene, with or without a graph.

## Viewer

The viewer starts the graph with the scene. `--no-interact` and `--layer` do not start it; the Interact tab still can.

- The pointer over the image hovers, a left click selects. A press and a release with more than 4 pixels of movement at any
  time between them is the orbit drag, not a click. A pointer over a panel or outside the
  window is no pointer for the graph, and the graph has none while the camera is dragged.
- The Interact tab of the CVars panel is there when the scene has a valid graph: Start, Stop, Restart, the node under the
  pointer, the named variables, the last 100 events and log lines, and a field that sends an event without arguments (its
  values are the initial ones of the asset).
- The graph's clock is the animation clock. When the viewer is paused (Space) the time of the graph stands still, but clicks
  and hover still work. When the time slider goes back, the graph goes on from the time it had.
- While the graph runs, the active set and the layers of the Animation panel are disabled.
- A backend switch starts a running graph again from its beginning, in the new renderer; a stopped graph stays stopped.
- A graph that reaches a work cap (see Limits) is stopped as with the Stop button: the scene has the pose again that it has
  without the graph, the tab shows the reason, and Start begins again.

## Scripted input: `headless --interact`

`headless --backend vulkan --scene door.glb --interact script.json --out door.png` starts the graph, ticks it at `0, step,
2 * step, ... <= duration`, and renders the frame after the last tick.

```json
{ "step": 0.0166666667, "duration": 2.0, "variables": ["count"],
  "actions": [ {"t": 0.1, "pointer": [128, 128]}, {"t": 0.5, "select": [128, 128]}, {"t": 0.6, "pointer": null},
               {"t": 0.7, "send": {"id": "reset", "args": {"amount": {"type": "float", "value": 1.5}}}} ],
  "expect": [ {"variable": "count", "equals": 1}, {"event": "opened", "count": 1}, {"noEvent": "failed"}, {"hovered": null} ] }
```

Every key is optional. An action runs before the first tick at or after its `t`. Events, log lines and the listed variables
are lines on stdout. A malformed script, an asset without a valid graph and a failed expectation are exit code 2; after a
failed expectation the image is still written. `--interact` excludes `--animations`, `--layer`, `--time` and `--bench`. The
header of `apps/headless/main.cpp` has every detail.

## Settings

| CVar | Default | Meaning |
|---|---|---|
| `r.Interactivity.Enable` | 1 | see below |
| `r.Interactivity.Seed` | 1 | seed of `math/random` and the random flow operations |
| `r.Interactivity.MaxNodes` | 65536 | nodes of a graph |
| `r.Interactivity.MaxDeclarations` | 4096 | operation declarations |
| `r.Interactivity.MaxTypes` | 1024 | types |
| `r.Interactivity.MaxVariables` | 65536 | custom variables |
| `r.Interactivity.MaxEvents` | 4096 | custom events |
| `r.Interactivity.MaxSocketsPerNode` | 1024 | sockets of one kind on a node, and values of an event |
| `r.Interactivity.MaxWorkPerTick` | 5000000 | flow activations and value evaluations in one tick |
| `r.Interactivity.MaxEventsPerTick` | 100000 | custom events in one tick |
| `r.Interactivity.MaxActiveDelays` | 65536 | pending delays |
| `r.Interactivity.MaxActiveAnimations` | 1024 | animations that play at the same time |
| `r.Interactivity.MaxActiveVariableInterpolations` | 4096 | running `variable/interpolate` |
| `r.Interactivity.MaxActivePropertyInterpolations` | 4096 | running `pointer/interpolate` |

`r.Interactivity.Enable = 0`:
- when an asset is loaded: as if the engine did not have the extension. The graph is not parsed, `hasInteractivity` is false,
  and the default animations play as for an asset without a graph. Setting it to 1 later does not change this asset; load it
  again.
- while a graph runs: a pause. `tickInteractivity` does nothing and the pose stays. `startInteractivity` is an error.

## Limits

- **Invalid graph.** The asset loads and renders without interactivity, also when it lists the extension in
  `extensionsRequired`. `AssetInfo::messages` has one warning per problem with its JSON path, and `startInteractivity` returns
  the first one.
- **Too large.** A graph above one of the static limits (`MaxNodes` to `MaxSocketsPerNode`) is treated as an invalid one. One
  more limit has no cvar: all nodes together may have at most 16 sockets of one kind per node of `MaxNodes`, and not less than
  1048576. JSON of the extension that is nested deeper than 128 levels is not read.
- **Too much work.** The two limits per tick count operations, not time, so the result does not depend on the machine. A graph
  that reaches one is stopped for good, with one error in `takeGraphLog`; the scene still renders, and `stopInteractivity`
  followed by `startInteractivity` begins again. The four `MaxActive...` limits activate the `err` flow of the operation.
- **Hits ignore the appearance.** An invisible node (`KHR_node_visibility`), a transparent or alpha-tested surface and a back
  face are hit. Only `hoverable` and `selectable` (of the node and its ancestors) let the ray pass through.
- **Triangles only.** Points and lines cannot be picked: they have no area, and the extensions define no tolerance.
- **XR controllers** are only the number that `setPointer` and `select` take.

## Tests

```powershell
python scripts/fetch_assets.py --only interactivity-assets
ctest --test-dir build/win-msvc -C Debug -j 8 -R unit.interactivity
```

`unit.interactivity.conformance.<0..3>` run the Khronos assets without a GPU: 162 files with 1156 sub-tests; `unit.interactivity.invalid`
has the 187 invalid graphs. One run with a single report:
`build\win-msvc\tests\unit\interactivity\Debug\interactivity_conformance.exe --report=conformance.json`. The images are
`python scripts/run_golden.py --phase f16`, the viewer `ctest -R viewer.interact`, the CPU cost
`interactivity_perf` (built next to `interactivity_conformance`).
