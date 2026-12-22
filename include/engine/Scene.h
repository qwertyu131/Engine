#pragma once
// Facade scene / asset information (spec K-D, plan F3 Task 4): what the host can read about a loaded asset and an
// instantiated scene. The scene graph itself stays inside the engine.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace eng {

// What the renderer does with one extensionsUsed entry of an asset (plan F3 Task 8: the viewer's asset panel).
struct ExtensionStatus {
    std::string name;
    bool loaded = false; // true: handled in this build; false: parsed and ignored
    std::string note;    // what it does, or why it is ignored (e.g. "material extension, supported from F6")
};

struct AssetInfo {
    std::string source;                      // UTF-8 path or "builtin:<name>"
    bool builtin = false;
    uint32_t sceneCount = 0;                 // glTF scenes (1 for a built-in scene)
    int defaultScene = -1;                   // gltf.scene, -1 when absent
    std::vector<std::string> extensionsUsed; // glTF extensionsUsed
    std::vector<ExtensionStatus> extensions; // one per extensionsUsed entry, same order
    std::vector<std::string> messages;       // loader / upload diagnostics: "[info] ..." / "[warning] ..."
    std::vector<std::string> materialVariants; // plan F6 Task 8: KHR_materials_variants names, file order
};

// A punctual light of a scene (plan F3 Task 7): a KHR_lights_punctual light of the asset (in the scene's node
// hierarchy, world space at t = 0) or one added by the host (Renderer::addLight). Units as KHR_lights_punctual:
// intensity in lux (directional) or candela (point / spot), range 0 = infinite, cone angles in radians.
enum class LightType : uint8_t { Directional, Point, Spot };

struct LightInfo {
    std::string name;
    LightType type = LightType::Point;
    std::array<float, 3> color{1.0f, 1.0f, 1.0f}; // linear
    float intensity = 1.0f;
    float range = 0.0f;
    float innerConeAngle = 0.0f;
    float outerConeAngle = 0.785398163f;          // pi / 4
    std::array<float, 3> position{0.0f, 0.0f, 0.0f};
    std::array<float, 3> direction{0.0f, 0.0f, -1.0f}; // the way the light points (the node's -Z), normalized
    bool enabled = true;
    bool fromAsset = true; // false: added with Renderer::addLight (ignored by addLight)
};

// One glTF animation of an asset (plan F4 Task 3): its name, duration (Sample-Renderer gltfAnimation.maxTime: the
// largest last key time of its channels), its channels, and how many of them the renderer ignores (plan F4 Task 5: no
// target node or property without a rest value, a KHR_animation_pointer pointer it cannot animate ("cannot animate
// <pointer>", warned once at instantiate). Plan F6 Task 9: no pointer is "rendered from a later phase" (the F4 Off
// rule and its "KHR_animation_pointer: <extension>" feature row are gone).
struct AnimationInfo {
    std::string name;
    double duration = 0.0;
    uint32_t channels = 0;
    uint32_t ignoredChannels = 0;
};

// How a renderer feature runs (plan F4 Task 4; plan F5 Task 3: the spec 6 capability resolver,
// engine/renderer/CapabilityTable.cpp): On, Fallback (a documented substitute, spec 6.2) or Off; `detail` names the
// method or the reason (never empty for Fallback / Off). Logged at instantiate and after a pipeline rebuild.
enum class FeatureState : uint8_t { On, Fallback, Off };
struct FeatureStatus {
    // Resolver rows (spec 6.2, CapabilityTable.cpp order), e.g. "core PBR", "skinning", "morph targets" (F4 Task 4),
    // "KHR_animation_pointer" (F4 Task 5: On, detail "node, material, light, camera properties" as used),
    // "KHR_animation_pointer: <extension>" (Off, "renders from F6") per extension a recognised pointer needs,
    // "KHR_lights_punctual", "shadows: directional CSM", "KHR_texture_basisu", "TAA", and one Off row per used
    // extension that renders from a later phase (feature = the extension name, detail "renders from F<n>").
    std::string feature;
    FeatureState state = FeatureState::On;
    std::string detail;  // e.g. "storage buffer", "uniform array (<= 64 joints)", "CPU skinning: ..."
    std::string cvar;    // plan F5: the cvar that switches it ("" = none)
    bool used = true;    // plan F5: false = the asset does not use it (Renderer::capabilityTable device rows)
};

// Plan F4 Task 7: a node of a glTF asset (glTF node order), for picking animation-layer masks and attachment points.
struct NodeInfo {
    std::string name;
    int32_t parent = -1; // -1 = a scene root (no parent node)
    // Plan F6 Task 3: KHR_node_visibility `visible` of the node in the file (the rest value; default true). A node is
    // drawn when it and all its ancestors are visible at the current pose (KHR_animation_pointer can animate it).
    bool visible = true;
};

// Plan F4 Task 7: one animation layer (Renderer::setAnimationLayers). Layers are applied bottom (index 0) to top on the
// rest pose; a layer drives only the nodes inside its mask and blends with the layers below it by `weight`.
struct AnimationLayer {
    uint32_t animation = 0;            // index into Renderer::animations()
    double time = 0.0;                 // this layer's own clip time in seconds (the host advances it)
    bool loop = true;                  // true: time % duration (as r.Animation.Loop 1); false: clamped to the duration
    float weight = 1.0f;               // [0, 1]; 1 = replaces the layers below on the masked nodes, 0 = no effect
    std::vector<uint32_t> maskRoots;   // node indices: the layer drives these nodes and all their descendants;
                                       // empty = every node (a full-body layer)
    std::vector<uint32_t> maskExclude; // node indices whose subtrees are removed from the mask
};

// Plan F4 Task 7: a 4 x 4 matrix, column-major (element row r, column c = m[c * 4 + r]: the glTF layout).
using Mat4 = std::array<float, 16>;

// Plan F4 Task 7 (Renderer::frameStats): timings of the last renderFrame.
struct FrameStats {
    // CPU time of the active scene's animation update: pose evaluation, CPU deformation, animated bounds and the
    // dynamic buffer writes (updateBuffer). 0 when the frame re-posed nothing (a static or built-in scene, or no
    // change since the last pose).
    double animationCpuMs = 0.0;
    // Plan F5 Task 3: pbr + shadow pipelines the active glTF scene holds after the frame (0 for a built-in scene); its
    // cache is keyed by draw state, so settings churn keeps it bounded (a pipeline rebuild starts a new cache).
    uint32_t pipelineCount = 0;
    // Plan F5 Task 3: glTF scenes rebuilt at the start of this frame (RequiresPipelineRebuild cvar changes).
    uint32_t sceneRebuilds = 0;
    // Plan F5 Task 5 (the K-E bench breakdown, headless --bench "frame_stats" line):
    double cpuRecordMs = 0.0;      // renderFrame CPU time up to the submit (rebuilds, environment, recording)
    double gpuWaitMs = 0.0;        // submit -> fence signalled (offscreen submitAndWait) / present returned (window)
    uint32_t drawCalls = 0;        // every draw of the frame (shadow tiles, tile clears, background and debug UI included)
    uint32_t shadowTiles = 0;      // shadow-atlas tiles in the frame's plan
    uint32_t shadowTilesDrawn = 0; // tiles re-rendered this frame (the rest came from the r.Shadow.Cache cache)
    uint32_t shadowDraws = 0;      // caster draws over all drawn tiles
    // Plan F6 Task 7: CPU milliseconds (wall clock) of one span of the active glTF scene's recording, taken only when
    // the transmission pass runs. The span starts after the draws are sorted into opaque / transmissive / blend and ends
    // when the pass and its mip generation are recorded. It holds the target (re)creation, the copy pass's pipelines,
    // bind groups and commands, and also work done in between that a frame without the pass does too: the shadow-atlas
    // recording and the main pass's pipelines and bind groups. So it is an upper bound of the pass's own CPU cost, and a
    // part of cpuRecordMs. No GPU time: the RHI has no GPU timer queries, the GPU cost shows in gpuWaitMs (the bench
    // compares frames at each r.Transmission.Quality). 0 when the pass did not run (no transmissive draw,
    // r.Transmission.Enable = 0, a built-in scene).
    double transmissionMs = 0.0;
    // Plan F6b Task 3 (KHR_gaussian_splatting): the splats drawn this frame (at most r.Splat.MaxSplats, on T0 also
    // r.Splat.T0MaxSplats) and the CPU milliseconds of their preparation (on the CPU path evaluation and sort; a part of
    // cpuRecordMs). Both 0 without splats or with r.Splat.Enable = 0.
    uint32_t splatsDrawn = 0;
    double splatCpuMs = 0.0;
};

struct SceneInfo {
    uint32_t drawCount = 0;    // node-primitive draws
    bool extentsValid = false; // false: nothing with bounds (empty scene)
    std::array<float, 3> extentMin{0, 0, 0};
    std::array<float, 3> extentMax{0, 0, 0};
    // Plan F4 Task 4 / F5 Task 3: the resolver rows the scene uses (FeatureStatus::used), resolved with the current
    // cvars; the F4 rows keep their names and detail strings. F5: also core PBR, IBL and the render features every
    // glTF scene goes through (a static scene is no longer empty).
    std::vector<FeatureStatus> features;
    // Plan F5 Task 4: the distinct pbr permutation keys the scene's draws use, sorted ("T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0" since plan F6 Task 4; a
    // CPU-deformed primitive uses SKIN0 MORPH0). Follows a RequiresPipelineRebuild cvar after the rebuild.
    std::vector<std::string> permutations;
    // Plan F6b Task 3: KHR_gaussian_splatting primitives and splats the scene instantiates (nodes x instances, hidden
    // nodes included), whatever r.Splat.Enable says.
    uint32_t splatPrimitives = 0;
    uint64_t splatCount = 0;
};

} // namespace eng
