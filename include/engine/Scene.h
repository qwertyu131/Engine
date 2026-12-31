#pragma once
// Facade scene / asset information (spec K-D): what the host can read about a loaded asset and an instantiated scene. The
// scene graph itself stays inside the engine. Plain values: the functions of eng::Renderer that return them have the
// thread, error and handle rules. New members are appended, new enumerators can appear (engine/Version.h).
#include <engine/Result.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace eng {

// What the renderer does with one extensionsUsed entry of an asset.
struct ExtensionStatus {
    std::string name;
    bool loaded = false; // true: handled in this build; false: parsed and ignored
    std::string note;    // what it does, or why it is ignored (e.g. "unknown extension, ignored")
};

// The state of an asset (Renderer::assetStatus): Unknown = no such handle, Loading = loadAssetAsync is not done, Ready =
// instantiate can use it, Failed = the load failed or was cancelled. `error` is set for Failed only.
enum class AssetState : uint8_t { Unknown, Loading, Ready, Failed };
struct AssetStatus {
    AssetState state = AssetState::Unknown;
    std::optional<Error> error;
};

struct AssetInfo {
    std::string source;                      // UTF-8 path or "builtin:<name>"
    bool builtin = false;
    uint32_t sceneCount = 0;                 // glTF scenes (1 for a built-in scene)
    int defaultScene = -1;                   // gltf.scene, -1 when absent
    std::vector<std::string> extensionsUsed; // glTF extensionsUsed
    std::vector<ExtensionStatus> extensions; // one per extensionsUsed entry, same order
    std::vector<std::string> messages;       // loader / upload diagnostics: "[info] ..." / "[warning] ..."
    std::vector<std::string> materialVariants; // KHR_materials_variants names, file order
};

// A punctual light of a scene: a KHR_lights_punctual light of the asset (in the scene's node hierarchy, world space at the
// current pose) or one added by the host (Renderer::addLight). Units as KHR_lights_punctual:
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

// One glTF animation of an asset: its name, duration in seconds (Sample-Renderer gltfAnimation.maxTime: the largest last key
// time of its channels), its channels, and how many of them the renderer ignores: no target node, a property without a rest
// value, or a KHR_animation_pointer pointer it cannot animate ("cannot animate <pointer>", warned once at instantiate).
struct AnimationInfo {
    std::string name;
    double duration = 0.0;
    uint32_t channels = 0;
    uint32_t ignoredChannels = 0;
};

// How a renderer feature runs (the capability resolver of spec 6): On, Fallback (a documented substitute, spec 6.2) or Off;
// `detail` names the method or the reason (never empty for Fallback / Off). Logged at instantiate and after a pipeline
// rebuild.
enum class FeatureState : uint8_t { On, Fallback, Off };
struct FeatureStatus {
    // Resolver rows (spec 6.2), e.g. "core PBR", "skinning", "morph targets", "KHR_animation_pointer" (detail "node,
    // material, light, camera properties" as used), "KHR_lights_punctual", "shadows: directional CSM",
    // "KHR_texture_basisu", "TAA", and one Off row per used extension that this version does not render (feature = the
    // extension name). For display: the names, the details and the set of rows are not part of the versioned interface.
    std::string feature;
    FeatureState state = FeatureState::On;
    std::string detail;  // e.g. "storage buffer", "uniform array (<= 64 joints)", "CPU skinning: ..."
    std::string cvar;    // the cvar that switches it ("" = none)
    bool used = true;    // false = the asset does not use it (Renderer::capabilityTable device rows)
};

// A node of a glTF asset (glTF node order), for picking animation-layer masks and attachment points.
struct NodeInfo {
    std::string name;
    int32_t parent = -1; // -1 = a scene root (no parent node)
    // KHR_node_visibility `visible` of the node in the file (the rest value; default true). A node is
    // drawn when it and all its ancestors are visible at the current pose (KHR_animation_pointer can animate it).
    bool visible = true;
    // Plan F16 Task 6: KHR_node_hoverability `hoverable` and KHR_node_selectability `selectable` of the node in the file (the
    // rest values). A pointer passes through a node when it or an ancestor has the value false; a graph can change them.
    bool hoverable = true;
    bool selectable = true;
};

// One animation layer (Renderer::setAnimationLayers). Layers are applied bottom (index 0) to top on the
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

// A 4 x 4 matrix, column-major (element row r, column c = m[c * 4 + r]: the glTF layout).
using Mat4 = std::array<float, 16>;

// Where the time of an instantiate call went (Renderer::instantiateStats): wall-clock milliseconds of the calling thread.
// The parts do not overlap; their sum is the whole call. The pipelines of materials and shadows are made by the first
// frames that need them and are in no part.
struct InstantiateStats {
    double iblMs = 0.0;      // the environment: file, filtering and its pipelines, upload. The GPU also ends pending uploads here
    double textureMs = 0.0;  // the asset's textures: transcoding, mips, upload
    double geometryMs = 0.0; // vertex, index, material and per-draw buffers, splat data and its pipelines
    double pipelineMs = 0.0; // the pipelines of the environment background
    double otherMs = 0.0;    // everything else; the whole call for a built-in scene
};

// Timings of the last renderFrame (Renderer::frameStats).
struct FrameStats {
    // CPU time of the active scene's animation update: pose evaluation, CPU deformation, animated bounds and the
    // dynamic buffer writes (updateBuffer). 0 when the frame re-posed nothing (a static or built-in scene, or no
    // change since the last pose).
    double animationCpuMs = 0.0;
    // The pbr + shadow pipelines the active glTF scene holds after the frame (0 for a built-in scene); its
    // cache is keyed by draw state, so settings churn keeps it bounded (a pipeline rebuild starts a new cache).
    uint32_t pipelineCount = 0;
    // The glTF scenes rebuilt at the start of this frame (RequiresPipelineRebuild cvar changes).
    uint32_t sceneRebuilds = 0;
    // Where the frame time goes (the "frame_stats" line of headless --bench):
    double cpuRecordMs = 0.0;      // renderFrame CPU time up to the submit (rebuilds, environment, recording)
    double gpuWaitMs = 0.0;        // submit -> fence signalled (offscreen submitAndWait) / present returned (window)
    uint32_t drawCalls = 0;        // every draw of the frame (shadow tiles, tile clears, background and debug UI included)
    uint32_t shadowTiles = 0;      // shadow-atlas tiles in the frame's plan (twice with a caster that transmits light)
    uint32_t shadowTilesDrawn = 0; // tiles re-rendered this frame (the rest came from the r.Shadow.Cache cache)
    uint32_t shadowDraws = 0;      // caster draws over all drawn tiles
    // CPU milliseconds (wall clock) of one span of the active glTF scene's recording, taken only when
    // the transmission pass runs. The span starts after the draws are sorted into opaque / transmissive / blend and ends
    // when the pass and its mip generation are recorded. It holds the target (re)creation, the copy pass's pipelines,
    // bind groups and commands, and also work done in between that a frame without the pass does too: the shadow-atlas
    // recording and the main pass's pipelines and bind groups. So it is an upper bound of the pass's own CPU cost, and a
    // part of cpuRecordMs. No GPU time: gpuFrameMs has the whole frame's (the bench compares frames at each
    // r.Transmission.Quality). 0 when the pass did not run (no transmissive draw,
    // r.Transmission.Enable = 0, a built-in scene).
    double transmissionMs = 0.0;
    // GPU time in ms (timestamps, first to last command) of the last frame that has finished: offscreen the last
    // renderFrame, in a window an earlier frame. 0 = none yet, or no rhi::DeviceCaps::timestampQueries.
    double gpuFrameMs = 0.0;
    // Plan F6b Task 3 (KHR_gaussian_splatting): the splats drawn this frame (at most r.Splat.MaxSplats, on T0 also
    // r.Splat.T0MaxSplats) and the CPU milliseconds of their preparation (on the CPU path evaluation and sort; a part of
    // cpuRecordMs). Both 0 without splats or with r.Splat.Enable = 0.
    uint32_t splatsDrawn = 0;
    double splatCpuMs = 0.0;
    // Plan F8 Task 3: the size the active glTF scene was rendered at, before the upscale to the output (r.ScreenPercentage);
    // the output size at 100 and for a built-in scene.
    uint32_t renderWidth = 0, renderHeight = 0;
    // Plan F8 Task 3: the frame graph of the frame: its passes (debug UI included), the barriers it recorded and the
    // textures it made for this frame only (scene depth, HDR colour).
    uint32_t graphPasses = 0, graphBarriers = 0, graphTransients = 0;
    // Plan F8 Task 4: the frames of the active glTF scene in its temporal history before this one (0 = this frame started a new
    // one, see Renderer::resetTemporalHistory, or r.TAA.Enable is off or the device T0), and the draws that moved since the
    // last frame.
    uint64_t historyFrame = 0;
    uint32_t movedDraws = 0;
    // Plan F8 Task 13: passes that the frame graph left out because nothing uses what they write (not in graphPasses).
    uint32_t graphCulled = 0;
};

struct SceneInfo {
    uint32_t drawCount = 0;    // node-primitive instances (FrameStats::drawCalls: what they became)
    bool extentsValid = false; // false: nothing with bounds (empty scene)
    std::array<float, 3> extentMin{0, 0, 0};
    std::array<float, 3> extentMax{0, 0, 0};
    // The resolver rows the scene uses (FeatureStatus::used), resolved with the current cvars, core PBR, IBL and the render
    // features every glTF scene goes through included.
    std::vector<FeatureStatus> features;
    // The distinct pbr permutation keys the scene's draws use, sorted ("T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST0"; a
    // CPU-deformed primitive uses SKIN0 MORPH0; always INST0: which draws share an instanced one changes per frame). For display, as FeatureStatus::feature. Follows a RequiresPipelineRebuild
    // cvar after the rebuild.
    std::vector<std::string> permutations;
    // Plan F6b Task 3: KHR_gaussian_splatting primitives and splats the scene instantiates (nodes x instances, hidden
    // nodes included), whatever r.Splat.Enable says.
    uint32_t splatPrimitives = 0;
    uint64_t splatCount = 0;
};

} // namespace eng
