# F16: Interactivity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Run glTF behaviour graphs: the complete `KHR_interactivity` operation set, `KHR_node_selectability` and `KHR_node_hoverability`, with CPU picking, a deterministic tick API, scripted input in headless and mouse input in the viewer, proven by the Khronos interactivity test assets.

**Architecture:**
- **New CPU library `engine_interactivity`** (`engine/interactivity/`, C++23, links `engine::scene`, `engine::asset`, nlohmann/json; no RHI, no renderer). It parses and validates the extension JSON into a compiled `Graph`, and a `Runtime` executes it. Everything it does is testable without a GPU, so the conformance run is a doctest that also runs under ASan.
- **One persistent pose.** `ModelRenderer::update` today rebuilds the pose from the rest pose each time. A graph needs values that stay (`pointer/set`, `animation/stop`). The `Runtime` therefore owns one `scene::Pose` that it changes in place. `ModelRenderer` gets one small hook that takes this pose instead of evaluating animations itself. The hook is used only for a scene with a running graph, so other scenes record exactly the same commands as before.
- **Time is injected.** `Runtime::tick(seconds)` is the only clock. No wall clock and no unseeded random number is read. The same calls give the same results.
- **Picking** is in `engine/scene/Picking.{h,cpp}`: per-primitive BVHs in mesh space, a position-only CPU skin / morph for deformed meshes, and one hit test shared by hover and select.
- **Facade:** a new header `include/engine/Interactivity.h` for the types and one appended block of methods in `Renderer.h`.

**Tech Stack:** C++23, nlohmann/json, doctest (all already in the repo), Python 3 stdlib scripts. No new third-party library.

**Spec:** `docs/superpowers/specs/2026-11-27-cross-platform-gltf-renderer-design.md` §7.2 (extension list), §8 (one cvar per optional extension), §11 row F16 (gate: Khronos interactivity test assets; picking / hover unit tests), §12, §14 K-D (facade changes logged), K-E (performance), K-G (report).

Normative documents, all pinned to KhronosGroup/glTF `da88a3bbbe168cc728eddf71fa5e1915cc2c0629` (status: Ratified):
- `extensions/2.0/Khronos/KHR_interactivity/Specification.adoc` (called "the KHR spec" below);
- `extensions/2.0/Khronos/KHR_node_selectability/README.md`, `KHR_node_hoverability/README.md`, `KHR_node_visibility/README.md`;
- `specification/2.0/ObjectModel.adoc` (called "the Object Model" below).

Implementers read the section of the KHR spec for each operation they write. This plan does not repeat it; it lists the decisions and the places that are easy to get wrong.

## Plan owner decisions (taken in this plan, each with its reason)

| # | Decision | Reason |
|---|---|---|
| D1 | An invalid graph or extension object gives one warning per rejection, naming the JSON path and the rule. The asset loads and renders without interactivity (exit 0), also when the extension is in `extensionsRequired`. | The KHR spec lets an implementation treat the asset as not having interactivity. The geometry is still valid. A host that needs the graph sees the error from `startInteractivity`. |
| D2 | `headless --interact` on an asset without a valid graph is exit 2. | The user asked for a graph, so a silent no-op would hide the problem. |
| D3 | An asset with a valid graph starts with an empty active animation set (no autoplay), also when the graph is never started. An explicit `--animations` still works while no graph runs. | KHR spec: such animations must not start automatically. |
| D4 | Starting a graph is a host call. The viewer starts it by default (`--no-interact` turns it off); headless starts it only with `--interact`. | Headless renders stay reproducible and independent of graph execution. |
| D5 | Graph `float` is a C++ `double`. Conversion to the pose's `float` happens only in `pointer/set` / interpolate, and back only in `pointer/get`; a value that a graph itself wrote reads back as the double it wrote while the pose still holds its float (Q1). | The KHR spec requires double precision; the `Float_Precision` test checks it. |
| D6 | Node visibility does not affect picking: an invisible mesh can be hit unless `hoverable` / `selectable` is false. Opacity, alpha mode and back faces do not matter either. | `KHR_node_visibility`: visibility does not affect selectability or hoverability. The hover / select READMEs: the test ignores appearance. |
| D7 | Only triangle topologies are pickable. Points and lines are not. | A zero-area primitive needs a pixel tolerance the extensions do not define. Documented as a limit. |
| D8 | InterGlb is implemented: a custom event whose id does not start with `_` is forwarded to the other running scenes of the same `Renderer`. | The two InterGlb cases are part of the conformance suite, and a skipped case is not a pass. |
| D9 | Work caps count operations, not milliseconds. A cap that is reached stops the graph for good with one error message. | A time limit would make results depend on the machine. A runaway graph would run away again in the next tick. |
| D10 | Test assets are fetched by commit and not committed to the repo. | CC-BY-4.0 allows redistribution, but the tests are about 53 MB of binaries and carry a trademark file. |

### Open questions for the plan owner

**Q1 (Task 4): what does `pointer/get` return after a `pointer/set` of a value that is not a float?** Two requirements of Task 4 exclude each other:

- D5 and the test `object_model.double`: `pointer/set` of 0.1, then `pointer/get` gives `double(float(0.1))`.
- "All 158 self-running cases (1135 sub-tests) pass": eight sub-tests of `pointer/set_and_get` set 1.2, 2.2 or 2.3 and compare the result with `math/eq`, which is exact (for example node 1337, `KHR_materials_volume/thicknessFactor`). With D5 they read 1.2000000476837158 and fail: iridescenceFactor, iridescenceIor, iridescenceThicknessMaximum, sheenRoughnessFactor, specularFactor, transmissionFactor, thicknessFactor, attenuationDistance. The README of the assets speaks of an epsilon for floats, and the graph has one for `anisotropyRotation` (difference < 0.0001), but not for these eight.

| Option | Effect |
|---|---|
| A (implemented, provisional) | The pose stays float. `ObjectModel` also keeps the last double that was set per property, and `pointer/get` returns it while the pose still holds its float. Values of the asset and of animations read as `double(float)`. All 1135 sub-tests pass; `object_model.double` tests this behaviour. |
| B | D5 as written. `pointer/set_and_get` fails 8 of its 82 sub-tests, so the gate needs an exception for this case. |

**ANSWERED (plan owner, 2026-12-22): A.** The Khronos sub-tests are the conformance target, and a graph that reads back exactly what it wrote is what an author expects. D5 and `object_model.double` are changed to match.

**Also accepted from the Batch A and B reviews:** the derived limit `Limits::maxSockets` without its own cvar (Task 7 documents it in `docs/interactivity.md`); `ValueSource::refLiteral` and memoisation per output; `RuntimeState`, `PropertyId`, the four extra `PropertyAccess` virtuals, `Runtime::workOfLastTick` / `scheduledWork`, `effectiveTime`, the public `scene::localMatrix`, the evaluator cost per 16 inputs, `/scene` readable as int; `scene::applyAnimations` calling `applyAnimationAt` (guarded by `unit.scene.guard` and the f04 hashes). Tasks 5 and 6 build on these interfaces.

**Hostile tests under ASan:** `TIMEOUT` stays 120 s in normal builds and is 300 s when `ENG_ASAN` is on. The bound that matters is the work counter, not the wall time.

**Q2 (Task 6): do the animations of an asset with a graph play by themselves when `r.Interactivity.Enable` is 0 at load?** D3 says that an asset with a valid graph has no autoplay, "also when the graph is never started". Task 1 says that Enable = 0 "keeps the text but parses nothing", so the renderer cannot know whether the graph is valid.

| Option | Effect |
|---|---|
| A (implemented, provisional) | Enable = 0 at load means "as if the engine had no interactivity": the asset plays its first animation like an asset without a graph, and like one with an invalid graph. The capability rows say "r.Interactivity.Enable = 0", or, when the cvar is 1 again, "r.Interactivity.Enable was 0 when the asset was loaded". |
| B | An asset that has the extension object gets no autoplay when Enable is 0, valid or not. The renderer needs one more condition in `instantiate` and `ModelRenderer::init`. |
| C | Enable = 0 still parses the graph on load and only refuses to start it. D3 holds as written, but the cvar no longer protects from the cost of parsing. |

Enable = 0 while a graph runs is a pause: `tickInteractivity` does nothing and the pose stays; `startInteractivity` is an error.

**ANSWERED (plan owner, 2026-12-23): A.** Enable = 0 at load means that the engine does not support the extension, as `r.Material.* = 0` does for its extension; a viewer without the extension plays the animation. D3 holds for assets loaded with Enable = 1. The pause rule above is accepted too. Task 7 documents both in `docs/interactivity.md`.

**Also accepted from the Batch C review:** the case keys `interact` and `hashOnly` of `run_golden.py` (a missing hash is a FAIL); `<nlohmann/json.hpp>` as the only extra include that `test_facade_includes.py` allows in the apps.

**Q3 (Task 8 review): may the commit messages of this branch end with a second line, `Claude-Session: <url>`, after the `Co-Authored-By` trailer?** The Global Constraints name only the `Co-Authored-By` line. Every F16 commit since the start of Batch D has both, and so have the accepted F6 commits (for example `f198c16`, `f668162`, `00e703c`).

| Option | Effect |
|---|---|
| A (as committed, provisional) | Both lines stay; the constraint reads "ends with `Co-Authored-By`, then `Claude-Session`". No history change. |
| B | New commits have only `Co-Authored-By`. The pushed commits stay as they are, because a rewrite would need a force-push. |

**ANSWERED (plan owner, 2026-12-24): A.** The constraint below is changed.

**Final gate (plan owner, 2026-12-24): F16 is accepted at `b4312a0`.** The re-review verdict was FAIL for one reason: Task 8 Step 3 had no valid bench pass of the reviewer at that head, because other lanes kept the machine busy. Everything else passed in the reviewer's fresh clone. The bench item is accepted on the reviewer's valid passes at `c0ca137` (six scenes and K-E, all within 10 %) and the implementer's valid Sponza pass at `9b69b3b` (-3.5 % / +2.8 %): `git diff c0ca137..b4312a0` touches the viewer, its tests, the window input and documents, and headless renders without a window. F6 was accepted by the same rule. Step 3 is repeated on a quiet machine with the gate of the merged branch.

**Open after the acceptance:** (1) CI: the jobs start again (run 51593107838 of `b4312a0`: macos-metal passed, linux fails at "Build (Debug)", windows at "Unit tests"). The branch `fix-ci-build` repairs the shared causes; after it is merged, every clang or runner failure in F16 code is fixed. (2) One viewer check without `--marked-input`. (3) A facade query for "graph stopped, reason", instead of the text comparison in `InteractPanel.cpp`, when the facade is opened next.

## Global Constraints

- Work on branch `f16-interactivity`. Never push `main`, never force-push. Do not edit `CLAUDE.md` (the F7 lane does). The repo is public: no user names, tokens or local paths outside `C:\tmp` in committed files.
- Commit trailer: `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`, then `Claude-Session: <url>` (Q3).
- Build and test rules of `CLAUDE.md`: incremental builds, only the needed target while iterating, one full build + full `ctest -j 8` before the commit that closes a task.
- Warnings are errors on our targets (`/W4 /WX /permissive- /utf-8`). Validation layers stay on in every test. Exit codes stay 0 / 2 / 3 / 4 / 5 with their present meaning.
- Every existing `tests/golden/*/render_hashes.txt` line stays byte-identical. No f02..f06 asset uses these extensions, so a changed hash is a bug, not an accepted change.
- Pinned: test assets `https://github.com/KhronosGroup/glTF-Test-Assets-Interactivity` at `2df474fc6754b4882d4bea99ca305a2d6ff50b81`, licence CC-BY-4.0. Local path `tests/assets/glTF-Test-Assets-Interactivity/` (in `.gitignore`).
- **Review trees** are `C:\tmp\eng-rev-f16-<n>`. They are persistent and reused by later batches (incremental builds); a second number exists only when two reviews of this lane run at the same time. The sync command's `git clean` needs one more exclusion in this lane, otherwise each sync deletes the fetched assets: `-e tests/assets/glTF-Test-Assets-Interactivity/`. (Merge point: the F7 lane adds the same exclusion to `CLAUDE.md`.)
- No browser is installed. Firefox only. This phase needs no browser reference: Sample-Viewer 1.1.0 (the pinned reference) contains no interactivity code.
- CI and Metal: the billing lock is gone since 2026-12-24; see "Open after the acceptance".
- Reviews are pipelined: batch N+1 is implemented while batch N is reviewed at its commit. A review fix is a new commit on top, never a rewrite.
- **Benches run alone** under the lock `C:\tmp\eng-bench.lock`: `mkdir` acquires it, then wait until no other build or test process runs, and remove only your own lock afterwards. Tasks 1-7 run no bench whose number is a gate.
- Do not kill processes you did not start.

### Expected merge points with F7 and F6b

Keep each of these edits to an appended block or a single line. Resolution is "keep both sides" unless noted.

| File | Edit in this lane |
|---|---|
| `engine/CMakeLists.txt`, `tests/unit/CMakeLists.txt` | one `add_subdirectory(interactivity)` each |
| `engine/asset/Extensions.cpp` (`kTable`) | three rows change status (F6b changes `KHR_gaussian_splatting`) |
| `engine/asset/ModelData.h`, `GltfLoader.cpp`, `Materials.cpp` | `Node::hoverable`, `Node::selectable`, `ModelData::interactivityJson`; one call. F7's async loading may move the call site |
| `engine/scene/Animation.{h,cpp}` | two public accessors, no change of existing functions |
| `engine/renderer/Passes.{h,cpp}` | `setExternalPose` and the dynamic flags. F6b adds a pass in the same class |
| `engine/renderer/Renderer.cpp`, `include/engine/Renderer.h`, `Scene.h` | one session member, one appended API block, two `NodeInfo` fields. F7 freezes the facade: re-log the block as a post-freeze entry if F7 merges first |
| `engine/renderer/CapabilityTable.cpp` | three rows |
| `apps/headless/main.cpp`, `apps/viewer/main.cpp` | one option / one event hook, the logic in new files |
| `include/engine/Window.h`, `engine/platform/win32/Win32Window.cpp` | `WindowDesc::markedMouseOnly`, `kMarkedMouse`: the same text is on both sides, keep one copy; log it as a post-freeze facade entry |
| `scripts/fetch_assets.py`, `tests/assets/assets.lock.json`, `.gitignore`, `scripts/run_golden.py` | one item / one case key |
| `scripts/make_f03_assets.py` and its fixture, `test_loader.cpp`, `test_conformance.cpp`, `test_capabilities.cpp` | the "later phase" example becomes `EXT_lights_image_based` (F8). Not `KHR_gaussian_splatting`: F6b flips that one |
| `docs/worklist.md`, `docs/facade-changelog.md`, `docs/gltf-extensions.md`, the design spec §7.2 | appended rows; regenerate `gltf-extensions.md` after the merge |

## Review Focus

1. **A small graph that explodes.** A chain of 40 `math/add` nodes whose two inputs both read the node before it is 2^40 evaluations without memoisation. Expected: each node is evaluated once per flow activation (Task 2 test `value.diamond`).
2. **A graph that never ends:** `flow/while` with a constant true condition, `flow/for` over the full int range, two custom events that send each other, a chain of 60000 flow nodes. Expected: no hang, no stack overflow, one error message, the scene still renders (Task 3 test `runtime.hostile`).
3. **The object moves, not the mouse.** An animated node slides under a resting pointer, or its `hoverable` changes. Expected: hover-in / hover-out events fire on the next tick (Task 5 test `hover.stationary_pointer`).
4. **A click at the end of a drag.** The user orbits the camera with the left button. Expected: no select event; a press and release within 4 pixels does select (Task 7 check `viewer.interact`).
5. **Settings change while a graph runs.** A cvar that rebuilds the pipelines, or a material variant switch, happens in the middle of an interaction. Expected: variables, delays, node positions and materials written by the graph are kept (Task 6 test `interactivity.rebuild_keeps_state`).

## File structure

| File | Responsibility |
|---|---|
| `engine/interactivity/Value.h` | `Type`, `Ref`, `Value` |
| `engine/interactivity/Operations.{h,cpp}` | the operation table: sockets, type overloads, configuration rules |
| `engine/interactivity/Graph.{h,cpp}` | JSON -> validated, compiled `Graph`; static limits |
| `engine/interactivity/MathOps.cpp` | math, type and ref operations (pure functions) |
| `engine/interactivity/Pointer.{h,cpp}` | JSON pointer template syntax; binding of parameters |
| `engine/interactivity/ObjectModel.{h,cpp}` | typed get / set of Object Model properties on a `Pose` |
| `engine/interactivity/Runtime.{h,cpp}` | executor, events, variables, delays, interpolation |
| `engine/interactivity/AnimationControl.{h,cpp}` | animation start / stop / stopAt state |
| `engine/interactivity/Hover.{h,cpp}` | hover / select state machine and event bubbling |
| `engine/interactivity/Session.{h,cpp}` | one running scene: object model, runtime, picker, posed instance |
| `engine/interactivity/Cvars.{h,cpp}` | `r.Interactivity.*` |
| `engine/scene/Picking.{h,cpp}` | rays, BVH, CPU position deform |
| `include/engine/Interactivity.h` | facade types |
| `apps/headless/InteractScript.{h,cpp}` | `--interact` script parser and player |
| `tests/unit/interactivity/` | unit tests, hostile fixtures, conformance runner, `interactivity_perf` |

---

## Batch A: data and pure functions

### Task 1: Test assets, operation table, graph parser and validator

**Files:**
- Modify: `tests/assets/assets.lock.json`, `scripts/fetch_assets.py`, `tests/unit/scripts/test_fetch_assets.py`, `.gitignore`, `engine/CMakeLists.txt`, `tests/unit/CMakeLists.txt`, `engine/asset/ModelData.h`, `engine/asset/GltfLoader.cpp`, `engine/asset/Materials.cpp` (`convertNodeExtensions`)
- Create: `engine/interactivity/{CMakeLists.txt,Value.h,Operations.h,Operations.cpp,Graph.h,Graph.cpp,Pointer.h,Pointer.cpp,Cvars.h,Cvars.cpp}`
- Test: `tests/unit/interactivity/{CMakeLists.txt,test_main.cpp,test_operations.cpp,test_graph.cpp,test_invalid_assets.cpp,test_pointer_syntax.cpp}`, `tests/unit/asset/test_loader.cpp`

**Interfaces — Produces** (namespace `eng::interactivity`):
```cpp
enum class Type : uint8_t { Bool, Int, Float, Float2, Float3, Float4, Float2x2, Float3x3, Float4x4, Ref, Custom };
struct Ref {                       // opaque to graphs; equality = all fields
    enum class Kind : uint8_t { Null, Node, Mesh, Primitive, Material, Camera, Scene, Skin, Light, Animation, Delay, Event };
    Kind kind = Kind::Null; uint32_t session = 0; uint32_t index = 0; uint32_t sub = 0; uint64_t serial = 0;
    bool operator==(const Ref&) const = default;
};
struct Value { Type type = Type::Float; int32_t i = 0; bool b = false; Ref ref; std::array<double, 16> f{}; };
Value defaultValue(Type);          // false, 0, NaN in every component, null ref

struct SocketDef { std::string_view id; uint16_t types; };          // bit set of Type
struct OpDef { std::string_view name; std::string_view extension; OpCode code; /* sockets, configuration rule */ };
std::span<const OpDef> operationTable();                             // 138 entries

struct Limits { uint32_t maxNodes, maxDeclarations, maxTypes, maxVariables, maxEvents, maxSocketsPerNode; };
struct Graph;                                                        // compiled, immutable, index-based
struct ParseResult { std::shared_ptr<const Graph> graph; std::vector<std::string> problems; };
ParseResult parseInteractivity(std::string_view json, const Limits&); // graph is null when rejected

struct PointerTemplate { /* literal segments and parameters: id, isRef, byte position */ };
std::expected<PointerTemplate, std::string> parsePointerTemplate(std::string_view text);
```
In `eng::asset`: `Node::hoverable`, `Node::selectable` (`bool`, default true), `ModelData::interactivityJson` (`std::string`, empty when absent).

**Decisions:**
- `fetch_assets.py --only interactivity-assets` (and the default run) checks out the pin with a sparse list: `README.md`, `LICENSES/**`, `Tests/Interactivity/**` without `Overview.glb` and the merged `mathtests.glb` (both only repeat other cases), and the glb files of `Models/{ABeautifulGameInteractivity,ActiveCamera,Events,Flocking,MagicBall,PerformanceTest}`. (Checked at the pin: no test or model lists an F16 extension in `extensionsRequired`, so all of them load before Task 6 changes the extension table.) Move the checkout code of `sample_assets` into one helper used by both items; do not copy it.
- The loader stores `extensions.KHR_interactivity` as text. `dump()` recurses, so the loader first measures the nesting depth of that object with an explicit stack; more than 128 levels is a warning and the text stays empty.
- `hoverable` / `selectable` follow the existing `visible` precedent: not a boolean = warning + default true.
- The table has 135 core operations (math 102, flow 11, type 6, event 5, variable 3, pointer 3, animation 3, ref 1, debug 1), plus `event/onSelect` from `KHR_node_selectability` and `event/onHoverIn`, `event/onHoverOut` from `KHR_node_hoverability`.
- Validation follows the KHR spec's normative text. Points where readers go wrong:
  - a value socket may reference only a node with a **lower** index, and a flow may target only a **higher** index. This makes every cycle an index error, so no separate cycle search exists;
  - an index is a number that is integral and in `[0, 2147483647]`; `1.0` is valid, `0.5` and `"0"` are not;
  - declarations are unique by op + extension + input value sockets; a core operation must not carry socket lists;
  - an operation of an unknown extension is valid: the node does nothing and its outputs have the type default;
  - an unknown core operation, a wrong socket type, a missing input, a duplicate event id, an event value named `event`, or a reserved pointer parameter id (`value`; also `duration`, `p1`, `p2` for interpolate) rejects the graph;
  - operations without a default configuration (`variable/*`, `pointer/*`, `event/receive`, `event/send`) reject on a bad configuration. The others fall back to the default one;
  - `ref` is a valid type signature although the informative validation section does not list it;
  - an invalid default graph, or a `graph` index out of range, rejects the whole extension. An invalid other graph does not matter;
  - `flow/sequence` and `flow/multiGate` outputs are ordered by UTF-16 code units (`"10"` before `"9"`), which differs from UTF-8 byte order for surrogate pairs.
- Static limits, all cvars with the "loads without interactivity" result: `r.Interactivity.MaxNodes` 65536, `MaxDeclarations` 4096, `MaxTypes` 1024, `MaxVariables` 65536, `MaxEvents` 4096, `MaxSocketsPerNode` 1024. The largest Khronos showcase graph has 2192 nodes, 164 variables and 66 values on one node. `r.Interactivity.Enable` (default 1) set to 0 keeps the text but parses nothing.

- [ ] **Step 1: Write the failing tests:**
  - `test_fetch_assets.py`: the new item uses its own directory, `--verify` reports a wrong commit, the shared helper keeps every sample-assets test green;
  - `operations.table`: 138 unique names; the per-group counts above; every overload of `math/add` is `{float, float2..4, float2x2..4x4, int}`;
  - `invalid.khronos`: all **187** entries of `invalid/invalid-index.json` (the README table says 179, the index is right) give a null graph and at least one problem text; the test fails when the entry count is not 187;
  - `graph.valid`: every `Tests/Interactivity/**` glb of the two test indexes and the six showcase models parse with 0 problems;
  - `graph.hostile`: node references to itself, `2147483648`, `-1`, `1e300`; 65537 nodes; 1 MiB of nested arrays; an empty `graphs`; each returns a null graph; the ctest entry has TIMEOUT 120;
  - `pointer.syntax`: the valid and invalid examples of the KHR spec section "JSON Pointer Template Parsing", as one table each;
  - `test_loader.cpp`: `hoverable: "no"` warns and stays true; an asset that lists the three extensions in `extensionsUsed` has the text; 200 nested levels leave it empty with a warning.
- [ ] **Step 2: Run them to verify they fail:** `cmake --build build/win-msvc --config Debug --target interactivity_unit_tests`, expected: missing target.
- [ ] **Step 3: Implement** the fetch item, the loader fields, the table, the template parser and `parseInteractivity`. Problem texts start with the JSON path (`graphs[0].nodes[12].values.a: ...`).
- [ ] **Step 4: Run the checks:** `ctest --test-dir build/win-msvc -C Debug -R "unit.interactivity|unit.asset"` and `python -m unittest tests.unit.scripts.test_fetch_assets`; the same `unit.interactivity` tests in `build/asan`. Then the full `ctest -j 8`.
- [ ] **Step 5: Commit** `feat(f16): interactivity test assets, operation table, graph validation`.

### Task 2: Value evaluation, math, type and ref operations

**Files:**
- Create: `engine/interactivity/MathOps.cpp`, `engine/interactivity/Evaluator.{h,cpp}`
- Test: `tests/unit/interactivity/{test_math.cpp,test_evaluator.cpp}`

**Interfaces:**
- Consumes: `Graph`, `OpCode`, `Value` (Task 1).
- Produces:
```cpp
// Pure operations. `out` has one entry per output value socket, in table order.
void evalPure(OpCode op, std::span<const Value> in, std::span<Value> out);
class Rng { public: explicit Rng(uint64_t seed); double next01(); uint32_t below(uint32_t n); }; // SplitMix64
// Resolves value sockets of a graph. Stateful nodes (events, loops, pointers, variables) answer through the source.
struct ValueSource { virtual ~ValueSource() = default; virtual Value read(uint32_t node, uint32_t output) = 0; };
class Evaluator {
public:
    Evaluator(const Graph&, ValueSource&, Rng&);
    Value input(uint32_t node, uint32_t socket);   // memoised until invalidate()
    void invalidate();                             // called at every flow activation
    uint64_t evaluations() const;                  // counted against the tick budget (Task 3)
};
```

**Decisions:**
- `Evaluator` walks the inputs with an explicit stack and memoises per node with an epoch number, so invalidation is one increment. This also gives `math/random` its rule: equal values until the next flow activation.
- Semantics that differ from C++:
  - `math/pow` follows ECMAScript: `pow(1, NaN)`, `pow(±1, ±inf)` are NaN (C++ gives 1);
  - `math/round` rounds halves away from zero, `-0.3` gives `-0`, and `0.49999999999999994` gives 0 (not `floor(x + 0.5)`);
  - `math/min` / `math/max` order `-0` below `+0` and return NaN when an input is NaN;
  - int `div` truncates, `x / 0 = 0`, `INT_MIN / -1 = INT_MIN`, `rem` by 0 is 0; int `add` / `sub` / `mul` / `neg` / `abs` wrap (use unsigned arithmetic, not signed overflow);
  - shifts use the low 5 bits of the count;
  - `type/floatToInt` is ECMAScript `ToInt32`: `1e20` gives 1661992960, NaN and infinities give 0.
- `math/matDecompose`, `inverse`, `normalize`, `quatFromUpForward` and the other operations with an `isValid` output return exactly the invalid values the KHR spec names for degenerate input.
- The OkLab constants are taken from the KHR spec text.

- [ ] **Step 1: Write the failing tests:**
  - `math.coverage`: every math, type and ref operation of the table has at least one row in the test's value table (the test compares the two name sets, so a missing operation fails);
  - `math.values`: that table; each operation with an ordinary value, plus the special values above and those its KHR spec section states;
  - `math.overloads`: component-wise operations agree with the scalar form for every vector and matrix overload;
  - `value.diamond` (Review Focus 1): 40 chained `add(x, x)` nodes give 2^40 with `evaluations() <= 41`;
  - `value.deep`: a chain of 60000 `math/neg` nodes evaluates without stack overflow;
  - `value.random`: `eq(random, random)` of the same node is true, two values with an `invalidate()` between them differ, and the same seed gives the same sequence.
- [ ] **Step 2: Run them to verify they fail.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run the checks:** the `unit.interactivity` tests in Debug, Release and `build/asan` (Release because `/fp` and vectorisation can change NaN and signed-zero results); then the full `ctest -j 8`.
- [ ] **Step 5: Commit** `feat(f16): value evaluation, math, type and ref operations`.

---

## Batch B: runtime

### Task 3: Executor, events, variables, delays, conformance runner

**Files:**
- Create: `engine/interactivity/Runtime.{h,cpp}`
- Modify: `engine/interactivity/Cvars.{h,cpp}`
- Test: `tests/unit/interactivity/{test_runtime.cpp,test_runtime_hostile.cpp,ConformanceRunner.h,ConformanceRunner.cpp,test_conformance.cpp,conformance_pending.json}`

**Interfaces:**
- Consumes: Tasks 1-2.
- Produces:
```cpp
struct EventArg { std::string id; Value value; };
struct CustomEvent { std::string id; std::vector<EventArg> args; };
struct LogLine { int32_t severity = 0; std::string text; };
struct RuntimeLimits { uint64_t maxWorkPerTick; uint32_t maxEventsPerTick, maxDelays, maxAnimations,
                       maxVariableInterpolations, maxPropertyInterpolations; uint64_t seed; };
// A template (Task 1) and the values of its parameters. A ref parameter stays a Ref, so a ref of another session is
// seen and does not resolve; it must never be turned into a local index.
struct BoundPointer { const PointerTemplate* pointer; std::span<const Value> params; };
// Object Model access (implemented by ObjectModel in Task 4). nullopt / false = the pointer does not resolve.
struct PropertyAccess {
    virtual ~PropertyAccess() = default;
    virtual std::optional<Value> get(const BoundPointer&, Type expected) = 0;
    virtual bool set(const BoundPointer&, const Value&) = 0;
    virtual std::optional<Type> writableType(const BoundPointer&) = 0;
};
class Runtime {
public:
    Runtime(std::shared_ptr<const Graph>, PropertyAccess&, const RuntimeLimits&, uint32_t sessionId);
    void tick(double seconds);                 // absolute; the first call is the start time and fires onStart
    void send(const CustomEvent&);             // host -> graph, delivered in the next tick, in call order
    std::vector<CustomEvent> takeEvents();     // graph -> host
    std::vector<LogLine> takeLog();            // debug/log and runtime errors
    std::optional<Value> variable(std::string_view name) const;
    std::optional<Value> variable(uint32_t index) const;
    bool stopped() const;                      // a work cap was reached (D9)
};
void forwardPublicEvents(std::span<Runtime* const> sessions, std::span<const std::vector<CustomEvent>> sent);
```

**Decisions:**
- **Executor.** Flow activations run on an explicit stack, not by C++ recursion. Loop nodes push a continuation. `event/send` queues the event; receivers run after the current activation chain ends, in JSON order.
- **Order inside one tick:** (1) on the first tick only, all `event/onStart` nodes; (2) host events in call order; (3) time-driven work due at or before `seconds`, ordered by due time, then by creation number: delays, interpolation and animation completions; (4) `event/onTick`; the custom event queue is drained after each part. Hover and select (Task 5) run between (2) and (3).
- **Time:** a `seconds` smaller than the last one, or not finite, is ignored with one warning. `timeSinceLastTick` is NaN and `timeSinceStart` is 0 on the first tick. Work that becomes due while the tick runs (a zero delay) runs in the same tick, within the caps.
- **Caps:** `r.Interactivity.MaxWorkPerTick` 5000000 (flow activations + value evaluations; PerformanceTest at its highest level needs 12800 loop iterations per tick), `MaxEventsPerTick` 100000, `MaxActiveDelays` 65536, `MaxActiveAnimations` 1024, `MaxActiveVariableInterpolations` 4096, `MaxActivePropertyInterpolations` 4096. The last four are the values the `limits/*` pointers report; reaching one activates the operation's `err` flow, as the KHR spec says. `r.Interactivity.Seed` 1.
- Log lines are kept up to 1000 per `takeLog` call; more are counted in one closing line, so a log inside a loop cannot use all memory. The same bound applies to `takeEvents` through `MaxEventsPerTick`.
- Easy to get wrong: `flow/setDelay` `cancel` removes only this node's delays; `flow/cancelDelay` with a null or unknown ref does nothing and is not an error; `flow/throttle` starts with `lastRemainingTime` NaN; `variable/set` ends a running interpolation of that variable without `done`; `event/stopPropagation` compares event refs; an event from the host resets the outputs of argument sockets it does not send.
- **Conformance runner** (`interactivity_conformance`, a doctest executable without GPU). For each index entry it loads the glb, ticks at 1/60 s, waits for `test/onStart` and its `expectedDuration` plus 1 s, and passes only when all of these hold: `test/onSuccess` arrived, `test/onFailed` did not, and the variable `successResultVarId` of each oracle sub-test is true. It writes one JSON report with a line per sub-test. The success variable is the README's own rule (the comparison with epsilon is done inside the graph); the actual and expected values are only reported. The two UserInteractions and two InterGlb files are in neither index, so the runner lists these four paths itself and fails when one is missing.
- `conformance_pending.json` lists the cases that cannot pass yet, each with the owning task. A listed case that passes is a failure (so the list only shrinks). In this task it may contain only cases that read pointers or control animations (Task 4) and the UserInteractions and InterGlb cases (Task 5).

- [ ] **Step 1: Write the failing tests:**
  - `runtime.flow`: one case per flow operation, including `flow/for` with start > end, `flow/doN` reset, `flow/waitAll` with 0 and 64 inputs, `flow/multiGate` with every random / loop combination, `flow/switch` with duplicate cases;
  - `runtime.events`: JSON order of handlers, first-tick values, a host event round trip with every type, `stopPropagation` with and without `stopImmediate`;
  - `runtime.time`: two delays due in the same tick run in due order; ticks of 1/60 s and one tick of 10 s activate the same delays in the same order; time going backwards;
  - `runtime.hostile` (Review Focus 2): the four graphs named there, a delay that sets itself with duration 0, and 100000 pending delays. The work counter ends at the cap (not above it by more than one activation), `stopped()` or the `err` flow is as specified, and one error line is logged. No wall-clock assertion (it would fail under `ctest -j 8` and ASan); the ctest entry has TIMEOUT 120 and the test lowers `maxWorkPerTick` to 200000;
  - `runtime.deterministic`: two runs of a graph with random nodes give equal variables, events and logs;
  - `conformance`: counts 42 cases / 586 sub-tests (`test-index.json`) and 116 / 549 (`mathtests-index.json`); 0 unexpected results; no pending case in `mathtests-index.json`.
- [ ] **Step 2: Run them to verify they fail.**
- [ ] **Step 3: Implement.** Start with what `prerequisites/Tests_required_operations` uses; when it passes, the runner's own verdicts can be trusted.
- [ ] **Step 4: Run the checks:** `ctest -R unit.interactivity` in Debug and ASan. The conformance run is split into four ctest entries by case index modulo 4, so it finishes quickly in parallel. Then the full `ctest -j 8`.
- [ ] **Step 5: Commit** `feat(f16): behaviour graph runtime and conformance runner`.

### Task 4: Object Model pointers, property interpolation, animation control

**Files:**
- Create: `engine/interactivity/ObjectModel.{h,cpp}`, `engine/interactivity/AnimationControl.{h,cpp}`
- Modify: `engine/interactivity/Runtime.cpp`, `engine/scene/Animation.{h,cpp}`
- Test: `tests/unit/interactivity/{test_object_model.cpp,test_animation_control.cpp}`, `conformance_pending.json`

**Interfaces:**
- Consumes: `PropertyAccess`, `Runtime` (Task 3), `scene::Pose`, `scene::restPose`, `scene::resolvePointer`, `scene::ChannelTargets`.
- Produces:
```cpp
// engine/scene/Animation.h
std::span<float> poseValues(Pose&, const PointerTarget&);        // today's internal poseField, made public
void applyAnimationAt(const asset::ModelData&, const ChannelTargets&, uint32_t animation, double effectiveTime, Pose&);

// engine/interactivity/ObjectModel.h
struct ActiveCamera { bool valid = false; std::array<double, 3> position; std::array<double, 4> rotation;
                      bool orthographic = false; double aspectRatio, yfov, xmag, ymag, znear, zfar; };
class ObjectModel final : public PropertyAccess {
public:
    ObjectModel(const asset::ModelData&, uint32_t sessionId);
    const scene::Pose& pose() const;  uint64_t poseVersion() const;  // changes when a value changes
    void setActiveCamera(const ActiveCamera&);
    bool hoverable(uint32_t node) const; bool selectable(uint32_t node) const;  // own value AND all ancestors'
    const std::vector<scene::Mat4>& worldMatrices();                 // of the current pose, computed on demand
};
// What the graph can write, for the renderer's dynamic buffers (Task 6).
struct WriteSet { std::vector<uint8_t> nodes, meshWeights, materials, lights, cameras; bool visibility = false; };
WriteSet writeSet(const Graph&, const asset::ModelData&);
```

**Decisions:**
- Mutable properties use `scene::resolvePointer` and `poseValues`; there is no second table of material pointers. `ObjectModel` adds only what that function does not cover:
  - `/nodes/{}/weights/[]`, the `hoverable`, `selectable` and `visible` booleans;
  - every read-only pointer of the Object Model core and `KHR_lights_punctual` tables (`*.length`, `parent`, `children`, `mesh`, `skin`, `camera`, `matrix`, `globalMatrix`, ...);
  - every KHR spec pointer under `/extensions/KHR_interactivity/...` and `/animations/{}/extensions/KHR_interactivity/...`;
  - optional values that animation treats as unsupported but the Object Model defines through defaults (light `range`, camera `aspectRatio` / `zfar` when absent).
- `/nodes/{}/weights` as a whole array has no graph type: `isValid` false, `err` on set. A type mismatch, a read-only pointer, an index out of range or an undefined property gives the same result. An out-of-range **value** (metallic 2) is not an error; the renderer clamps as it does for animations.
- A node with a `matrix`: rotation and scale are undefined; translation reads and writes the last matrix column.
- Spot pointers exist only for spot lights. `/nodes/{}/parent` of a root is undefined.
- `.../asset/extensions/<NAME>/enabled` is true when the asset uses the extension and the engine supports it. Until Task 6 changes the extension table, the three F16 extensions count as supported here.
- `ObjectModel` resolves a `BoundPointer` and caches the result by template and parameter values, so a repeated `pointer/set` does no string work. Only the first resolution builds the text for `scene::resolvePointer`. A null ref, a ref of the wrong kind or a ref of another session does not resolve.
- `applyAnimationAt` samples at the given time without `wrapTime`: that function maps `t == duration` to 0 when looping, but the KHR spec maps the requested time `r = T` to `T`. `AnimationControl` computes the effective time itself: `s = ceil((r - T) / T)` for `r > 0`, else `floor(r / T)`; `t = r - s * T`; 0 when `T = 0`.
- Running animations are applied in start order once per tick, before events run, and again before a `pointer/get` or `pointer/set` that touches one of their targets after an `animation/*` operation in the same tick. `animation/stop` leaves the values as they are.
- Interpolation: cubic Bézier easing with x solved by bisection to 1e-12 after Newton steps; the rotation property uses slerp; duration 0 sets the target and fires `done` in the same tick.
- `writeSet` is conservative: a template parameter covers all objects of that kind; one `animation/start` node covers the targets of all animations, because the animation ref is a runtime value.

- [ ] **Step 1: Write the failing tests:**
  - `object_model.pointers`: a table with every pointer template of the Object Model tables named above; each row has a type, mutable or read-only, and an expected value on a small in-memory model. The test also checks that every template occurs in the table's source list, so none is forgotten;
  - `object_model.foreign_ref`: a node ref of session 2 used in session 1 gives `isValid` false, although node index and count would fit;
  - `object_model.double`: `pointer/set` of 0.1 then `pointer/get` gives 0.1; after an animation or another write changes the float, and for a value of the asset, it gives `double(float(x))` (Q1);
  - `object_model.inheritance`: `hoverable` / `selectable` for own false, parent false, parent toggled at run time;
  - `animation.time`: effective times for `r` in {-1.25 T, -T, 0, T, 1.25 T, 2 T} and `T = 0`; reverse play; restart without `done`; `stopAt` before, at and after the current time;
  - `animation.identical`: `applyAnimationAt(t)` equals `applyAnimations(..., loop = false)` bit for bit at five times for every animation of the f04 subset;
  - `write_set`: a literal pointer marks one node, a `{ref}` parameter marks all, `animation/start` marks the animated nodes;
  - conformance: the pending list contains only the UserInteractions and InterGlb cases, so all 158 self-running cases (1135 sub-tests) pass.
- [ ] **Step 2: Run them to verify they fail.**
- [ ] **Step 3: Implement.** The runner injects a perspective `ActiveCamera` that looks at the scene bounds, because the `pointer/activeCamera` case expects a camera.
- [ ] **Step 4: Run the checks:** `ctest -R "unit.interactivity|unit.scene"` in Debug and ASan (`unit.scene.guard` proves the existing animation path did not change); then the full `ctest -j 8`.
- [ ] **Step 5: Commit** `feat(f16): object model pointers and animation control`.

---

## Batch C: input and rendering

### Task 5: Picking, hover and select

**Files:**
- Create: `engine/scene/Picking.{h,cpp}`, `engine/interactivity/Hover.{h,cpp}`, `engine/interactivity/Session.{h,cpp}`
- Modify: `engine/scene/CMakeLists.txt`, `engine/interactivity/Runtime.{h,cpp}`
- Test: `tests/unit/scene/test_picking.cpp`, `tests/unit/renderer/test_picking_parity.cpp`, `tests/unit/interactivity/{test_hover.cpp,interactivity_perf.cpp}`, `ConformanceRunner.cpp`, `conformance_pending.json`

**Interfaces:**
- Consumes: `ObjectModel` (Task 4), `scene::SceneInstance`, `scene::updatePose`.
- Produces:
```cpp
// engine/scene/Picking.h
struct Ray { Vec3 origin; Vec3 direction; };                 // world space, direction normalised by the callee
struct Hit { uint32_t node; uint32_t primitive; uint32_t triangle; double distance; Vec3 point; };
class Picker {
public:
    explicit Picker(const asset::ModelData&);                // BVHs are built on the first ray that reaches a mesh
    // skipNode[n] != 0: the ray passes through node n. poseVersion: deformed data is reused while it is unchanged.
    std::optional<Hit> pick(const SceneInstance&, uint64_t poseVersion, const Ray&, std::span<const uint8_t> skipNode);
};
// engine/interactivity: Runtime additions
struct PointerRay { scene::Ray ray; int32_t controller = 0; };
void Runtime::setPointer(std::optional<PointerRay>);          // nullopt = the pointer left; kept until changed
void Runtime::select(const PointerRay&);                      // one select gesture, handled in the next tick
enum class HitFilter : uint8_t { Hover, Select };
using HitTest = std::function<std::optional<scene::Hit>(const scene::Ray&, HitFilter)>;
void Runtime::setHitTest(HitTest);                            // called inside tick; unset = nothing is ever hit
std::optional<uint32_t> Runtime::hoveredNode() const;

// engine/interactivity/Session.h: one running scene; the renderer and the conformance runner both use this class.
class Session {
public:
    static Result<std::unique_ptr<Session>> create(const asset::ModelData&, int sceneIndex,  // the model must outlive it
                                                   std::shared_ptr<const Graph>, const RuntimeLimits&, uint32_t sessionId);
    Runtime& runtime(); ObjectModel& model();
    std::optional<scene::Hit> pick(const scene::Ray&, std::optional<HitFilter>);  // nullopt filter = every node
};
```

**Decisions:**
- **`Session` owns** the `ObjectModel`, the `Runtime`, the `Picker` and its own `scene::SceneInstance`, and connects the hit test. It calls `updatePose` on that instance when the pose version changed and a ray is tested. It does not use the renderer's instance, because that one is updated only while a frame is recorded, after the tick, and would be one frame behind. The model is a reference into the renderer's asset entry, as for the other scene objects; it is not copied.
- **Acceleration:** one binned-SAH BVH per primitive (leaf size 4, iterative traversal), a linear pass over world AABBs of the draws above it. A scene has at most some thousand draws, and the linear pass is far below the budget.
- **Deformed meshes:** the ray first meets a conservative box: the rest bounds of each joint's vertices moved by the joint matrices, widened by the weighted morph extents. Only a ray that hits this box deforms the positions, refits the BVH and tests triangles; the result is kept for the pose version.
- `engine/scene` must not use `renderer/CpuDeform.h` (wrong direction of dependency), so `Picking.cpp` has its own position-only deform. A parity test in `tests/unit/renderer` compares it with `deformCpu`.
- Triangle lists and strips, double-sided, watertight edge rule (a ray through a shared edge hits at least one triangle). `EXT_mesh_gpu_instancing` draws are tested per instance and report their node. Equal distances: the lower node index, then the lower primitive wins, so the result does not depend on traversal order.
- A NaN or zero direction, a singular world matrix or a NaN vertex gives no hit, never a crash.
- **One function decides hover and select** (the hover and select READMEs require equal conditions); only the skip list differs. An unhoverable object does not block the ray: objects behind it can be hit.
- **Hover** is evaluated in each tick while a pointer ray is set, because objects can move under it. It is skipped when the graph has no hover node and the host did not turn on hover reports; this keeps the cost at zero for graphs without hover. Order: `onHoverOut` from the old target up to, but not including, the lowest common ancestor, then `onHoverIn` for the new target in the same way.
- `onSelect` bubbles from the hit node to the root. `event/stopPropagation` ends the bubbling. Sockets before the first event: null ref, controller -1, NaN points.
- **`interactivity_perf`** is a CPU-only executable that prints JSON: mean and p95 of `tick` and `pick` on named scenes. Here it is built and smoke-tested; Task 8 gates its numbers.

- [ ] **Step 0: Batch A and B review carry-overs** (own commit `fix(f16): Batch A and B review findings`, before Step 1):
  - `TIMEOUT` 300 under `ENG_ASAN` for `unit.interactivity.hostile`, `unit.interactivity.runtime_hostile` and `unit.scene.hostile`;
  - `test_loader.cpp` `deepbool`: count the depth measurements instead of checking elapsed time;
  - `test_math.cpp`: colinear up and forward give a unit quaternion whose rotated +Z equals forward;
  - `test_runtime_hostile.cpp`: the "two events that send each other" case checks the work counter and exactly one error line, as the others do; a comment gives the reason of the +10 tolerance;
  - `Runtime.cpp`: `pointer/interpolate` on a property that already has a running interpolation skips the cap check (it replaces, it does not add), with a test; range 0 of a light: the graph reads back 0 after it wrote 0, with a test;
  - `object_model_pointers.inl`: the "Not listed" comment also names `ADOBE_materials_clearcoat_tint`;
  - `.github/workflows/ci.yml`: `python scripts/fetch_assets.py --only interactivity-assets` before ctest in both jobs (PENDING-CI);
  - worklist: mark "545 of 549" in row f16.t02 as informal; add the abort exit codes to rows f16.t03 / f16.t04.
- [ ] **Step 1: Write the failing tests:**
  - `picking.static`: nearest of two boxes; a hit through a hole; back face; edge and vertex rays; triangle strip; negative and non-uniform scale; instanced nodes; a node invisible through `KHR_node_visibility` is hit (D6); points and lines are not (D7);
  - `picking.brute_force`: 2000 seeded rays per model on Fox, BrainStem, AnimatedMorphCube and Sponza give the same hit as a test of all triangles;
  - `picking.parity`: deformed positions equal `deformCpu` within 1e-5 of the model size;
  - `hover.transitions`: siblings, parent to child, child to parent, target to nothing; the exact event lists with their node refs;
  - `hover.stationary_pointer` (Review Focus 3): a node animated under a fixed ray; `hoverable` set to false while hovered;
  - `hover.skip`: an unhoverable quad in front of a hoverable one;
  - conformance: `UserInteractions` 2 cases / 18 sub-tests, with gestures built from `requiredInteractions` of the oracle JSON (its `targetNodeId`, not the ids in the README example) as rays at the node's bounds centre; each case also runs with a gesture on the `mustNotFire` nodes. `InterGlb` 3 sub-tests with both files in one session through `forwardPublicEvents`. The pending list is empty and is deleted: **162 files, 1156 sub-tests, 187 invalid cases, 0 unexpected**.
- [ ] **Step 2: Run them to verify they fail.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run the checks:** `ctest -R "unit.interactivity|unit.scene|picking_parity"` in Debug and ASan; then the full `ctest -j 8`.
- [ ] **Step 5: Commit** `feat(f16): CPU picking, hover and select events, full interactivity conformance`.

### Task 6: Renderer and facade integration, headless `--interact`, f16 golden

**Files:**
- Create: `include/engine/Interactivity.h`, `apps/headless/InteractScript.{h,cpp}`, `scripts/make_f16_assets.py`, `tests/assets/f16/`, `tests/golden/f16/{cases.json,render_hashes.txt}`
- Modify: `engine/renderer/{Passes.h,Passes.cpp,Renderer.cpp,CapabilityTable.cpp,CMakeLists.txt}`, `include/engine/{Renderer.h,Scene.h}`, `engine/asset/{Extensions.cpp,GltfLoader.cpp}`, `engine/interactivity/ObjectModel.cpp`, `apps/headless/{main.cpp,CMakeLists.txt}`, `scripts/{run_golden.py,make_f03_assets.py,gen_extension_list.py}`, `tests/golden/CMakeLists.txt`, `docs/{facade-changelog.md,gltf-extensions.md}`, the design spec §7.2
- Test: `tests/unit/renderer/{test_interactivity_facade.cpp,test_capabilities.cpp}`, `tests/unit/asset/{test_loader.cpp,test_conformance.cpp}`, `tests/unit/scripts/{test_make_f16_assets.py,test_gen_extension_list.py,test_run_golden.py}`

**Interfaces:**
- Consumes: `Session` (Task 5), `parseInteractivity` (Task 1), `writeSet` (Task 4), `scene::Picker` for `pick` on a scene without a graph.
- Produces:
```cpp
// include/engine/Interactivity.h (namespace eng). GraphValue mirrors Value without internal types.
enum class GraphType : uint8_t { Bool, Int, Float, Float2, Float3, Float4, Float2x2, Float3x3, Float4x4, Ref };
struct GraphRef { std::array<uint64_t, 3> opaque{}; bool operator==(const GraphRef&) const = default; };
struct GraphValue { GraphType type = GraphType::Float; bool b = false; int32_t i = 0; std::array<double, 16> f{}; GraphRef ref; };
struct GraphEventArg { std::string id; GraphValue value; };
struct GraphEvent { std::string id; std::vector<GraphEventArg> args; };
struct GraphLog { int32_t severity = 0; std::string text; };
struct PickRay { std::array<float, 3> origin; std::array<float, 3> direction; };
struct PickHit { uint32_t node = 0; std::array<float, 3> point{}; float distance = 0.0f; };

// include/engine/Renderer.h, appended block
bool hasInteractivity(SceneHandle) const;                              // the asset has a valid graph
Result<void> startInteractivity(SceneHandle);
void stopInteractivity(SceneHandle);                                   // back to the rest pose
Result<void> tickInteractivity(double seconds);                        // all running scenes, then public event forwarding
void setPointer(std::optional<PickRay> ray, int controller = 0);       // active scene
void select(const PickRay& ray, int controller = 0);
PickRay pixelRay(float x, float y) const;                              // current camera and target size, pixel centres at .5
Result<std::optional<PickHit>> pick(SceneHandle, const PickRay&);      // independent of a graph
std::optional<uint32_t> hoveredNode(SceneHandle) const;
Result<void> sendGraphEvent(SceneHandle, const GraphEvent&);
std::vector<GraphEvent> takeGraphEvents(SceneHandle);
std::vector<GraphLog> takeGraphLog(SceneHandle);
std::optional<GraphValue> graphVariable(SceneHandle, std::string_view name) const;

// engine/renderer/Passes.h
void ModelRenderer::setExternalPose(const scene::Pose* pose, uint64_t version);  // null = the F4 evaluation again
```
`NodeInfo` gets `hoverable`, `selectable` (rest values, default true).

**Decisions:**
- **Dynamic buffers.** `ModelRenderer::create` marks buffers dynamic from the animations' targets. It gets the `WriteSet` as an additional source of the same flags. `loadAsset` parses the graph once and keeps it in the asset entry; `instantiate` computes the `WriteSet`, before any graph is started. The `WriteSet` is empty for an asset without a valid graph, so such scenes keep their static buffers.
- `update` re-poses when the external version changed and then follows the existing path (`updatePose`, buffer writes, bounds, lights). `adoptState` copies the pointer and forces one re-pose, so a rebuild keeps the state. The `Session` lives in `SceneEntry`, not in `ModelRenderer`, and is not touched by a rebuild.
- `setActiveAnimations` and `setAnimationLayers` return an error while the scene's graph runs: two owners of one pose would fight.
- `tickInteractivity` passes the camera of `setCamera` to `ObjectModel::setActiveCamera` before the tick. A graph sees the camera of the current frame if the host calls `setCamera`, `setPointer`, `tickInteractivity`, `renderFrame` in this order; the header documents it.
- `GraphRef` values can be stored, compared and sent back, nothing else.
- Capability rows: the three extensions are `Native` when the graph is valid, `Off (r.Interactivity.Enable)`, or `Off (invalid graph: <first problem>)`.
- **Required extensions.** fastgltf v1.0.1 returns `UnknownRequiredExtension` for a required name it does not know (`src/parser.cpp` l. 598-620), so changing `kTable` is not enough. The loader already parses a patched copy of the JSON for a non-boolean `visible`. The same copy now also leaves out of `extensionsRequired` every name that `kTable` marks Supported and fastgltf does not know: the three F16 extensions and `KHR_materials_retroreflection` (it has the same gap today). `ModelData::extensionsRequired` is then filled from the original JSON. The policy check in `checkExtensions` runs before this and stays the only judge.
- **`--interact <script.json>`** (documented in the header comment of `main.cpp`):
```json
{ "step": 0.0166666667, "duration": 2.0, "variables": ["count"],
  "actions": [ {"t": 0.1, "pointer": [128, 128]}, {"t": 0.5, "select": [128, 128]}, {"t": 0.6, "pointer": null},
               {"t": 0.7, "send": {"id": "reset", "args": {"amount": {"type": "float", "value": 1.5}}}} ],
  "expect": [ {"variable": "count", "equals": 1}, {"event": "opened", "count": 1}, {"noEvent": "failed"}, {"hovered": null} ] }
```
  The graph ticks at `0, step, 2*step, ... <= duration`; an action runs before the first tick at or after its `t`; the frame is rendered after the last tick. Each graph event, log line and listed variable is one stdout line. Unknown keys, wrong types, a non-positive step or more than 1000000 ticks are exit 2. A failed `expect` prints `interact: expect failed: <entry>` for each one and is **exit 2** (5 means device lost, and no new code is added); the frame is still written, for the report. `--interact` excludes `--animations`, `--layer`, `--time` and `--bench`.
- **f16 golden without an external reference:** each case renders an interactive asset after a script, and a second asset that has the expected end state written into its JSON and no graph. The two images must be **byte-identical** (`sameAs`). Cases on vulkan and d3d11: click changes a material factor; hover scales a node, hover-out restores it; a started animation stopped at 0.5 s; a graph-set morph weight on a skinned mesh; visibility toggled by a variable; two delays; a light colour interpolated to its end. One T0 case (`d3d11FeatureLevel` 10_0 in the case). MagicBall and Events are own-hash cases for the report. Only their hashes are committed, no image: the models carry a trademark file (`LicenseRef-LegalMark-NeedleTools`).
- `make_f16_assets.py` writes the pairs and the `bad/` fixtures with `expected.json` (invalid graph: exit 0 + warning; `--interact` on it: exit 2), with `--check`, as `make_f06_assets.py` does.
- The "later phase" examples in `make_f03_assets.py`, `test_loader.cpp`, `test_conformance.cpp` and `test_capabilities.cpp` change to `EXT_lights_image_based` ("supported from F8"). `gen_extension_list.py` drops `SPEC_OUT_OF_SCOPE` for `KHR_interactivity` and lists the three as targets; design spec §7.2 gets one line "re-phased: Ratified, implemented in F16".

- [ ] **Step 1: Write the failing tests:**
  - `interactivity.facade`: start / tick / events / variables on a fixture; the error of each call on an unknown handle, on a scene without a graph and on a scene that is not started;
  - `interactivity.no_autoplay` (D3): an asset with graph and animation renders its rest pose at `setTime(0.5)`;
  - `interactivity.rebuild_keeps_state` (Review Focus 5): change `r.Material.Clearcoat` and the variant between two ticks; variables, a pending delay and the moved node are kept; the image equals the run without the change after the cvar is restored;
  - `interactivity.stop`: the frame after `stopInteractivity` equals the frame before the start;
  - `interactivity.pixel_ray`: perspective, orthographic, off-centre pixels; a ray through a projected point hits that point;
  - headless ctest entries: ok, failed expect, bad script, no graph, excluded options;
  - `test_loader.cpp`: four files, each with one of those names in `extensionsRequired` (one as glb), load, and `ModelData::extensionsRequired` still lists the name;
  - the f16 cases; the capability and fixture changes above.
- [ ] **Step 2: Run them to verify they fail.**
- [ ] **Step 3: Implement** in two commits: renderer + facade, then headless + golden.
- [ ] **Step 4: Run the checks** (concurrently, each golden phase with its own `--out-dir`): full `ctest -j 8`; `run_golden --phase f02`, `f03`, `f04`, `f05`, `f06`, `f16` with every hash compared and no change in f02..f06; `python -m unittest discover tests`; ASan `unit.interactivity` and `unit.asset.bad`.
- [ ] **Step 5: Commit** `feat(f16): interactivity in the renderer and facade` and `feat(f16): headless --interact and f16 golden cases`.

---

## Batch D: viewer and gate

### Task 7: Viewer wiring and documentation (small)

**Files:**
- Create: `apps/viewer/InteractPanel.{h,cpp}`, `docs/interactivity.md`
- Modify: `apps/viewer/{main.cpp,CMakeLists.txt}`, `tests/viewer/{run_viewer.py,CMakeLists.txt}`, `README.md`

**Interfaces:** Consumes the facade block of Task 6. Produces no API.

**Decisions:**
- Mouse move sets the pointer ray unless ImGui captures the mouse or a drag is active; leaving the window or entering a panel sends `setPointer(nullopt)`. A left press and release with at most 4 pixels of movement (at any time between them) is a select; more is the existing orbit drag.
- The graph clock is the viewer's animation clock: it stops when the viewer is paused and is 1/60 s per frame with `--frames`.
- The "Interact" tab: start / stop / restart, the hovered node, the last 100 events and log lines, the variables, a field to send a custom event without arguments. `--no-interact` (D4).
- Every user-visible action writes one `viewer: interact ...` line, as the other panels do for the tests.
- `docs/interactivity.md`: supported extensions and pins, host API with a short example, script format, cvars, limits (D1, D6, D7, D9), and how to run the conformance suite.

- [ ] **Step 0: Batch C review carry-overs** (own commit, before Step 1). F6 (accepted, `f198c16`) is merged into this branch, so rebuild incrementally first.
  1. `.gitattributes` has the line `tests/assets/f16/** -text` (plan owner's commit). Check it in a fresh checkout of the pushed commit under `C:\tmp`: `git ls-files --eol tests/assets/f16` shows `w/lf`, `make_f16_assets.py --check` exits 0, `python -m unittest discover tests` passes. Delete that checkout afterwards. Correct the unittest statement in row f16.t06 and say where it was run.
  2. Review Focus 5: a fixture graph also writes a material factor of a material that a variant swaps. Assert after the cvar rebuild and after `setMaterialVariant` that the image still shows the written value. If it does not, fix the renderer.
  3. The header of `tests/golden/f16/render_hashes.txt` names a commit that holds the cases (`4654ee8` or later). The hash lines do not change.
- [ ] **Step 1: Write the failing check** `viewer.interact.{vulkan,d3d11}` on the f16 click fixture, with scripted mouse events: hover logs the node; a click logs the select and changes a probe pixel; a drag of 40 pixels over the same node logs no select (Review Focus 4) and orbits; a click on the panel reaches no graph.
- [ ] **Step 2: Run it to verify it fails.**
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run the checks:** `ctest -R "^viewer"`, then the full `ctest -j 8`. Check by hand MagicBall, Events and ABeautifulGameInteractivity on both backends and record what was seen in the worklist.
- [ ] **Step 5: Commit** `feat(f16): viewer hover, click and Interact panel; interactivity guide`.

### Task 8: Phase gate, performance budgets, worklist

**Files:** `docs/worklist.md`

- [ ] **Step 1: Fresh clone.** `git clone` origin at `C:\tmp\f16g`, check out the pushed commit, run the fetch scripts, build Debug, Release and ASan from scratch. 0 warnings in our targets. Delete the clone after the review of the gate.
- [ ] **Step 2: Gate groups.** Start these at the same time; each writes its own log, and one failure does not stop the others:

  | Group | Commands | Pass |
  |---|---|---|
  | G1 | `ctest --test-dir build/win-msvc -C Debug -j 8 -E "^viewer"`, then `-R "^viewer"` (the viewer entries need the desktop, so they run after the rest) | all pass, 0 skipped |
  | G2 | `run_golden --phase <p> --out-dir <own dir>`, one process per phase f02, f03, f04, f05, f06, f16 | exit 0, every hash compared, f02..f06 unchanged, f16 `report.html` written |
  | G3 | `python -m unittest discover tests`; `node --test tools/refgen/test/` | all pass |
  | G4 | ASan: `unit.asset.bad`, `unit.settings.ini`, `unit.rhi.shader_pack`, every `unit.interactivity.*`, `unit.scene.picking` | no report |
  | G5 | the Release conformance run with its JSON report | 162 files, 1156 sub-tests, 187 invalid cases, 0 unexpected, 0 pending |
  | G6 | `compile_shaders.py`, `pack_shaders.py` budget lines | the F6 counts (406 / 358 / 0 / 48): this phase adds no shader |

  If the GPU groups time out under load, run G2 again alone and record both runs. A timeout is not a pass.
  `run_golden --phase f06` needs about 75 minutes alone on this machine: start it after the other golden phases and give it `--timeout 14400`. Record both runs if one times out.
- [ ] **Step 3: Performance, alone, under `C:\tmp\eng-bench.lock`** (Release, 5 runs, median of the means):
  - `interactivity_perf`, budgets on this machine: `tick` ≤ 1.0 ms mean on Flocking and on PerformanceTest at its start state; `pick` ≤ 0.1 ms mean on static ABeautifulGameInteractivity and Sponza (1000 seeded rays); hover on an animated BrainStem including deform and refit ≤ 2.0 ms per tick. Reason: together at most a quarter of the 8.33 ms frame of the K-E 120 fps goal in the common static case;
  - `bench_compare.py` against the F6 gate binary (the gate commit that the f06 row of `docs/worklist.md` names as ACCEPTED, built in its own clone `C:\tmp\f6gate`): every existing scene within 10 %;
  - the K-E reference scene at High ≥ 120 fps on vulkan and d3d11.
  - On a miss: profile and fix in this order: string work per pointer access, `Value` copies, BVH refit of untouched meshes. If the number still misses, the row is FAIL with the profile attached. Do not change the budget to fit the measurement.
- [ ] **Step 4: Worklist.** Rows f16.t01..t08 and the phase row with commit, evidence and open items: CI PENDING-CI; Metal PENDING-CI (K2); D3D12 and Web run the f16 cases after the merge of those lanes; points and lines not pickable (D7); XR controllers are only an index in the API; the merge points above.
- [ ] **Step 5: Commit** `docs(worklist): F16 gate evidence`, push `f16-interactivity`.
