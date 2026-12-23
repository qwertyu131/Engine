#pragma once
// eng::Renderer, the library facade (spec K-D, plan F3 Task 4). Hosts (apps/headless, apps/viewer, later other
// applications) use only include/engine/*.h. Frozen from F7; every change before then is logged in
// docs/facade-changelog.md.
//
// Threading: one render thread owns the Renderer (no internal locking). loadAsset is synchronous (asynchronous
// loading: not in F5; scheduled before the F7 facade freeze (worklist open item)).
//
// Targets:
//   offscreen (RendererDesc::window null): renderFrame() renders into an RGBA8 target of the current size, submits
//     and waits; readback() returns that frame (RGBA8, rows top-down). glTF scenes and builtin:triangle /
//     builtin:pbr-spheres use RGBA8_UNORM with the shader's gamma 2.2 output encode (as Sample-Viewer),
//     builtin:textured-cube RGBA8_SRGB (the F2 golden cases, unchanged);
//   window: renderFrame() draws into the swapchain (BGRA8_SRGB) and presents; requestCapture() makes the next
//     renderFrame() read its back buffer before presenting, readback() then returns it.
// Scenes: instantiate() makes the new scene the active one; renderFrame() draws the active scene with the camera of
// setCamera() (built-in scenes keep their own fixed cameras), then the debug UI when one is open (beginUi()).
//
// Errors are eng::Error with the exit codes of the F2 Global Constraints: 2 usage / IO / malformed asset, 3 backend not
// available, 4 validation error, 5 device lost / GPU error.
#include <engine/AssetHandle.h>
#include <engine/Camera.h>
#include <engine/Interactivity.h>
#include <engine/Result.h>
#include <engine/Scene.h>
#include <engine/Settings.h>
#include <engine/Window.h>
#include <engine/rhi/DeviceCaps.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace eng {

// A host window handle (HWND on Windows). Null = offscreen.
struct NativeWindow {
    void* handle = nullptr;
};

// RGBA8, rows top-down, tightly packed.
struct Image {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba8;
};

struct RendererDesc {
    rhi::Backend backend = rhi::Backend::Vulkan;
    bool validation = true;       // validation layers / debug layer (a missing layer is exit 4)
    bool warp = false;            // D3D11 WARP
    int adapterIndex = -1;        // -1 = the backend's default adapter
    int d3d11FeatureLevelCap = 0; // 0 = highest; 0xa000 = FL10_0 (T0)
    NativeWindow window;          // null = offscreen
    uint32_t width = 256, height = 256;
    bool vsync = true;            // window only
    bool debugUi = false;         // window only: Dear ImGui overlay (beginUi)
    // The shader library of the `shaders` build step. Plan F5 Task 4: <shaderDir>/<target>.shaderpack (spirv for Vulkan,
    // dxbc for D3D11; scripts/pack_shaders.py) is used when present, else the loose <shader>/<target>/<key>/ files; a
    // pack that exists but is invalid is an error (Error{2}), never a fallback.
    std::filesystem::path shaderDir;
    std::filesystem::path assetDir;  // tests/assets (built-in scenes' textures)
};

class Renderer {
public:
    // Plan F5 Task 2: load the ini layers (Settings::loadConfig / loadIni) before create. create logs every ini cvar
    // still unregistered ("ini: unknown cvar <name> (<file>:<line>)", once) and calls CVarRegistry::markStarted() last:
    // from then on a RequiresRestart cvar (r.RHI.PreferredBackend) keeps its value and the new one is pending.
    static Result<std::unique_ptr<Renderer>> create(const RendererDesc& desc);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // A .gltf / .glb file, or "builtin:<name>" (builtinScenes()). Synchronous; asynchronous loading: not in F5; scheduled before the F7 facade freeze (worklist open item).
    Result<AssetHandle> loadAsset(const std::filesystem::path& path);
    // -1 = gltf.scene ?? 0. The new scene becomes the active one.
    Result<SceneHandle> instantiate(AssetHandle asset, int sceneIndex = -1);
    void setActiveScene(SceneHandle scene);
    // Sample-Viewer resetView fit camera of the scene (rest pose), for `aspect` = width / height.
    Camera fitCamera(SceneHandle scene, float aspect) const;
    void setCamera(const Camera& camera);
    // Animation time in seconds (plan F4 Task 3; was float and built-in scenes only): every scene is posed at `seconds`
    // on the next renderFrame (glTF scenes: their active animations, r.Animation.Loop; built-in scenes: the viewer's
    // spinning cube). A non-finite value is ignored with a warning.
    void setTime(double seconds);
    Result<void> renderFrame(); // to the window or the offscreen target
    Result<Image> readback();   // the last frame (offscreen), or the captured one (window, requestCapture)
    Settings& settings();       // cvar access (CVarSource::Code / Console)
    void resize(uint32_t width, uint32_t height);
    const rhi::DeviceCaps& caps() const;

    // --- additions before the F7 freeze (docs/facade-changelog.md) ---------------------------------------------
    static std::span<const rhi::Backend> compiledBackends();
    static std::span<const std::string_view> builtinScenes();
    const AssetInfo* assetInfo(AssetHandle asset) const; // null for an unknown handle
    SceneInfo sceneInfo(SceneHandle scene) const;
    uint32_t validationErrorCount() const;
    void requestCapture();                       // window: read the next frame's back buffer (readback())
    Result<void> setVsync(bool vsync);           // window
    // Window + debugUi: starts a Dear ImGui frame (ImGui:: calls follow until renderFrame(), which draws it).
    void beginUi(float deltaSeconds, float dpiScale, std::span<const platform::InputEvent> events);
    // Releases a scene (its GPU objects, after the GPU is idle) / an asset and its scenes (plan F3 Task 8: the viewer
    // replaces the scene on drag-and-drop). Unknown handles are ignored; the active scene becomes none.
    void destroyScene(SceneHandle scene);
    void releaseAsset(AssetHandle asset);
    // Punctual lights of a glTF scene (plan F3 Task 7; empty for a built-in scene or an unknown handle): the asset's
    // KHR_lights_punctual lights in Sample-Renderer's getVisibleLights order, then the added ones. World space at the
    // current pose (plan F4 Task 5): the pose of the last renderFrame (node transforms, and colour / intensity / range /
    // cones animated by KHR_animation_pointer); before the first frame, the t = 0 pose of the default set.
    std::vector<LightInfo> lights(SceneHandle scene) const;
    // False for an unknown scene / index. A disabled light neither lights nor casts a shadow.
    bool setLightEnabled(SceneHandle scene, uint32_t index, bool enabled);
    // Adds a light in world space (name, type, colour, intensity, range, cones, position, direction; `enabled`
    // honoured). Returns its index in lights(). Error{2} for a built-in / unknown scene or a non-finite value.
    Result<uint32_t> addLight(SceneHandle scene, const LightInfo& light);
    // Ends rendering: releases every GPU object (scenes, debug UI, target / swapchain) and waits for the GPU, so
    // validation messages of work in flight and of the teardown are counted (validationErrorCount) before the host
    // picks its exit code. Only validationErrorCount / caps / assetInfo are meaningful afterwards.
    Result<void> finish();

    // Animation (plan F4 Task 3). The asset's glTF animations (empty for a built-in / unknown scene).
    std::vector<AnimationInfo> animations(SceneHandle scene) const;
    // The animations the scene plays, in this order (a later one overrides the same property). Error{2} for an index
    // >= animations().size() or a built-in / unknown scene; the set is then unchanged. An empty set = the rest pose.
    Result<void> setActiveAnimations(SceneHandle scene, std::span<const uint32_t> indices);
    // Default: the Sample-Viewer set (every animation not overlapping an earlier one, in index order); for an asset with a
    // behaviour graph (hasInteractivity) the empty set: only its graph starts animations.
    std::vector<uint32_t> activeAnimations(SceneHandle scene) const;

    // glTF cameras (plan F4 Task 5): the asset's camera count (0 for a built-in / unknown scene), and camera `index` at
    // the current pose: the time of setTime, the active animations and r.Animation.Loop (node world matrix: position,
    // -Z view direction, +Y up; KHR_animation_pointer camera values). The camera's node is the first node (index order)
    // that references it (Sample-Renderer gltfCamera.initGl). Error{2} for a bad index, a camera no node references,
    // or a built-in / unknown scene. Pass it to setCamera to render through it.
    // The projection values are returned as sampled and are not checked (Task 5 review): KHR_animation_pointer can
    // animate them past the loader's static camera checks, and Sample-Renderer does not check them either. A degenerate
    // value (yfov <= 0, znear <= 0, a non-zero zfar <= znear, orthographic xmag or ymag 0, or a non-finite value) gives
    // an Inf / NaN projection, and the frames rendered through that camera are undefined (measured in the Task 5
    // review: no crash, no hang, no validation error on Vulkan / D3D11; the image content is not defined).
    uint32_t sceneCameraCount(SceneHandle scene) const;
    Result<Camera> sceneCamera(SceneHandle scene, uint32_t index) const;

    // Animation layers (plan F4 Task 7). The asset's nodes in glTF order (empty for a built-in / unknown scene).
    std::vector<NodeInfo> nodes(SceneHandle scene) const;
    // The first node (index order) named `name`. Error{2} when there is none, or for a built-in / unknown scene.
    Result<uint32_t> findNode(SceneHandle scene, std::string_view name) const;
    // Layered mode: the layers are applied bottom (index 0) to top on the rest pose (blend rules: scene::applyLayers,
    // engine/scene/Animation.h). While the list is non-empty it replaces the setActiveAnimations / setTime evaluation
    // for this scene (each layer has its own time; r.Animation.Loop is not used); an empty list returns to it. The
    // masks are resolved once per call. Error{2}, with the layers unchanged: a built-in / unknown scene, an animation
    // or node index that does not exist, a non-finite time, a weight outside [0, 1] or non-finite.
    Result<void> setAnimationLayers(SceneHandle scene, std::span<const AnimationLayer> layers);
    std::vector<AnimationLayer> animationLayers(SceneHandle scene) const;
    // World matrix of `node` at the current pose: the pose of the last renderFrame, before it the t = 0 pose of the
    // default set (for attaching objects to a bone). Error{2}: a bad index, or a built-in / unknown scene.
    Result<Mat4> nodeWorldMatrix(SceneHandle scene, uint32_t node) const;
    // Plan F4 Task 7: timings of the last renderFrame (FrameStats; zeros before the first frame).
    FrameStats frameStats() const;

    // Plan F5 Task 3 (spec 6, capability resolver): every row for a glTF `scene` (used and unused, FeatureStatus::used),
    // or the device x settings table (every row used = false) for a built-in or unknown scene; resolved now from the
    // caps, the cvars and the scene's asset use. A cvar flagged RequiresPipelineRebuild (r.Deform.ForceCpu,
    // r.Skin.T0MaxJoints, r.Morph.T0MaxTargets) rebuilds every glTF scene at the next renderFrame (the active
    // animations, layers, lights and environment are kept), and the rows follow it.
    std::vector<FeatureStatus> capabilityTable(SceneHandle scene) const;

    // Plan F6 Task 8 (KHR_materials_variants): the scene's variant names in file order (AssetInfo::materialVariants);
    // empty for none or an unknown handle.
    std::vector<std::string> materialVariants(SceneHandle scene) const;
    // Selects variant `variant` (an index into materialVariants) or, with -1, the glTF default materials. Error{2,
    // "no material variant <i> (scene has <n>)"} for any other index (nothing changes). Takes effect at the next
    // renderFrame through the pipeline-rebuild path (draw keys, pipelines, the draw-list class and the shadow casters
    // follow the new materials); the active animations, layers, lights and time are kept. Selecting the current
    // variant does nothing.
    Result<void> setMaterialVariant(SceneHandle scene, int variant);
    int materialVariant(SceneHandle scene) const; // -1 when none is selected (or an unknown handle)

    // Plan F5 Task 6 (spec 8 auto preset): renders builtin:pbr-spheres into its own 1920 x 1080 offscreen target (also on
    // a windowed renderer), 10 warm-up + 30 timed frames, and maps the median GPU time per frame (submit -> fence, the
    // FrameStats::gpuWaitMs measure) with the device tier and WARP flag to a level (AutoDetectResult; the rule is in
    // engine/settings/AutoDetect.h). Does not apply it: the host calls Settings::setAllScalability(level, UserIni).
    // The active scene, camera, time, target and size are untouched (the next renderFrame draws the same image).
    // Error: after finish(), or a GPU error of the benchmark frames (its exit code).
    Result<AutoDetectResult> autoDetectScalability();

    // Behaviour graphs (plan F16 Task 6: KHR_interactivity, KHR_node_hoverability, KHR_node_selectability). Each scene runs
    // the graph of its asset for itself: variables, node transforms, animations and so on are its own.
    //
    // The host calls, once per frame and in this order: setCamera, setPointer / select, tickInteractivity, renderFrame. The
    // graph then sees the camera of this frame, and the frame shows what the graph did. While the graph of a scene runs, it
    // is the only owner of the pose: setTime, the active animations and the layers have no effect on that scene.
    //
    // The calls without a result do nothing for an unknown or built-in scene and for one whose graph does not run. A
    // material variant change and a pipeline rebuild keep the state of the graph.
    //
    // True when the asset has a valid graph. An invalid one is a "[warning] KHR_interactivity: ..." message of
    // AssetInfo; the asset renders without interactivity.
    bool hasInteractivity(SceneHandle scene) const;
    // Starts the graph from its beginning; it does nothing before the first tick. Error{2}: no valid graph (with the
    // reason), r.Interactivity.Enable = 0, or the graph runs already.
    Result<void> startInteractivity(SceneHandle scene);
    // Ends the graph and drops its events and log lines: the scene has the pose again that it had without it.
    void stopInteractivity(SceneHandle scene);
    // Ticks every running graph, then passes each event it sent, unless the id begins with '_', to the other running
    // scenes, which receive it in the next tick. `seconds` is on any clock that does not go backwards; the first tick of a
    // graph is its start time. Error{2} when it is not finite. r.Interactivity.Enable = 0: does nothing.
    Result<void> tickInteractivity(double seconds);
    // The pointer in the active scene, used by the next ticks until it is changed; nullopt = no pointer. A scene that stops
    // being the active one loses its pointer. `controller` is the number that the hover and select events report.
    void setPointer(std::optional<PickRay> ray, int controller = 0);
    // One click or tap in the active scene, handled in the next tick.
    void select(const PickRay& ray, int controller = 0);
    // The ray through a point of the image, in pixels from its top left corner (the centre of the first pixel is 0.5, 0.5),
    // with the camera of setCamera and the current size. From the camera position; orthographic: from its plane.
    PickRay pixelRay(float x, float y) const;
    // The nearest triangle along the ray, for any glTF scene. Invisible and transparent surfaces are hit too, points and
    // lines are not. At the current pose of a running graph, else at the pose of the last renderFrame. Error{2}: a built-in /
    // unknown scene, a value that is not finite, a zero direction.
    Result<std::optional<PickHit>> pick(SceneHandle scene, const PickRay& ray);
    // The node under the pointer at the last tick, without the ones that are not hoverable.
    std::optional<uint32_t> hoveredNode(SceneHandle scene) const;
    // Received by the graph in the next tick; a value that is left out has the initial one of the asset. Error{2}: the graph
    // does not run, has no such event, or the event has no such value or one of another type.
    Result<void> sendGraphEvent(SceneHandle scene, const GraphEvent& event);
    // What the graph sent since the last call. A host that does not take them loses the ones after
    // r.Interactivity.MaxEventsPerTick (a line in the log says so).
    std::vector<GraphEvent> takeGraphEvents(SceneHandle scene);
    std::vector<GraphLog> takeGraphLog(SceneHandle scene); // debug/log lines and messages about the graph
    std::optional<GraphValue> graphVariable(SceneHandle scene, std::string_view name) const; // the first with this name

private:
    struct Impl;
    explicit Renderer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace eng
