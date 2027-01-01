#pragma once
// eng::Renderer, the library facade (spec K-D). Hosts (apps/headless, apps/viewer, other applications) use only the headers
// of include/engine. The interface is versioned from 1.0.0 on: the rules are in engine/Version.h, the history of every
// change is in docs/facade-changelog.md.
//
// The contract of every member function, unless its comment says otherwise:
//   Thread    One thread, the render thread, creates the Renderer, makes every call and destroys it (no internal locking).
//             The library's own worker threads only read and decode files (loadAssetAsync); they never call the host.
//   Errors    A call that can fail returns Result: eng::Error has an exit code and a message. Codes: 2 usage, IO or
//             malformed asset; 3 backend not available; 4 validation error; 5 device lost or GPU error. After 2
//             the renderer stays usable; after 4 or 5 call finish(). A call without a Result has no error to report: its
//             comment says what it does with bad input.
//   Handles   0 is never a valid handle and an id is never used twice in one Renderer, so a released handle stays unknown.
//             An unknown handle is never undefined behaviour: Error{2} from a function with a Result, an empty / default
//             value from any other query, no effect from any other command (exceptions are stated). A built-in scene has no
//             glTF data; the glTF functions (animations, layers, nodes, cameras, lights, variants) treat it as an unknown
//             one.
//   Settings  The cvars (engine/Settings.h) belong to the process, not to one Renderer.
//
// Targets:
//   offscreen (RendererDesc::window null): renderFrame() renders into an RGBA8 target of the current size, submits
//     and waits; readback() returns that frame (RGBA8, rows top-down). glTF scenes and builtin:triangle /
//     builtin:pbr-spheres use RGBA8_UNORM with the shader's gamma 2.2 output encode (as Sample-Viewer),
//     builtin:textured-cube RGBA8_SRGB;
//   window: renderFrame() draws into the swapchain (BGRA8_SRGB) and presents; requestCapture() makes the next
//     renderFrame() read its back buffer before presenting, readback() then returns it.
// Scenes: instantiate() makes the new scene the active one; renderFrame() draws the active scene with the camera of
// setCamera() (built-in scenes keep their own fixed cameras), then the debug UI when one is open (beginUi()).
#include <engine/AssetHandle.h>
#include <engine/Camera.h>
#include <engine/Interactivity.h>
#include <engine/Progress.h>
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
#include <string>
#include <string_view>
#include <vector>

namespace eng {

namespace platform {
class Window; // engine/Window.h
}

// A host window. handle null = offscreen. What the handles are: rhi::WindowSystem (HWND and no display on Windows).
struct NativeWindow {
    void* handle = nullptr;
    void* display = nullptr;
    rhi::WindowSystem system = rhi::WindowSystem::Default;
};

// The handles of a platform::Window, for RendererDesc::window.
NativeWindow nativeWindowOf(const platform::Window& w);

// RGBA8, rows top-down, tightly packed.
struct Image {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint8_t> rgba8;
};

struct RendererDesc {
    rhi::Backend backend = rhi::Backend::Vulkan;
    bool validation = true;       // validation layers / debug layer (a missing layer is exit 4)
    // D3D12 GPU-based validation with `validation`. It costs a large part of the frame time, so an interactive host may
    // turn it off. Two live D3D12 renderers of one process need the same `validation` / `gpuValidation` values (Error{2}).
    // Ignored by the other backends.
    bool gpuValidation = true;
    bool warp = false;            // D3D11 / D3D12 WARP
    int adapterIndex = -1;        // -1 = the backend's default adapter
    int d3d11FeatureLevelCap = 0; // 0 = highest; 0xa000 = FL10_0 (T0)
    NativeWindow window;          // null = offscreen; it must outlive the renderer (or its finish(), setWindow())
    uint32_t width = 256, height = 256; // pixels. 0: offscreen 1; window: nothing is drawn until resize()
    bool vsync = true;            // window only
    bool debugUi = false;         // window only: Dear ImGui overlay (beginUi)
    // The compiled shaders: <shaderDir>/<target>.shaderpack (spirv for Vulkan, dxbc for D3D11, dxil for D3D12, wgsl for
    // WebGPU, glsl-es300 (T0) or glsl-es320 (T1) for OpenGL ES) when present, else the loose <shader>/<target>/<key>/ files of
    // a build tree. A pack that exists but is invalid is an error (Error{2}), never a fallback.
    std::filesystem::path shaderDir;
    std::filesystem::path assetDir;  // textures of the built-in scenes, environments/<name>.hdr of r.IBL.Environment
    // Vulkan only: use nothing newer than this version, as on a device that has no more. 0 = no limit, 11 = Vulkan 1.1
    // (render passes in place of dynamic rendering), 12, 13; another value is Error{2}.
    int vulkanVersionCap = 0;
    // OpenGL ES: 0 = the highest version of the driver; 300 = ES 3.0 (T0); 320 = ES 3.2 (T1), Error{3} when the device has not
    // got it; another value is Error{2}. Ignored by the other backends.
    int glesVersionCap = 0;
    // Vulkan: creates the device with what every upscaler of this build needs, so that r.Upscaler.Mode can be changed later.
    // Without it the device gets what the mode at this moment needs (Auto: all of them). It starts no upscaler. The other
    // backends do not need it.
    bool prepareUpscalers = false;
    // Called while instantiate, renderFrame and, in a build without threads, the load itself (in pollAssets) are at work: for
    // a progress bar, and in a browser for the pause that lets the page react. On the render thread. It must not call this
    // renderer. Null = not wanted.
    ProgressCallback onProgress;
};

// One upscaler on the device of a renderer (Renderer::upscalers).
struct UpscalerInfo {
    std::string name; // the value of r.Upscaler.Mode
    bool available = false;
    bool active = false;  // the last frame used it
    bool checked = true;  // false: `available` is not known, `reason` is "not checked"
    std::string reason;   // why it is not available
    std::string provider; // e.g. "FSR 1.0.2", "DLSS 310.9.16 preset K"; empty when it is not available
};

class Renderer {
public:
    // --- lifetime ----------------------------------------------------------------------------------------------------
    // Creates the device, and the swapchain for a window. Load the ini layers (Settings::loadConfig / loadIni) before it:
    // it logs every ini cvar that no part of the library registered ("ini: unknown cvar <name> (<file>:<line>)", once) and
    // calls CVarRegistry::markStarted() last, after which a RequiresRestart cvar keeps its value and a new one is pending.
    // Error: 3 the backend is not in this build or not on this machine (the message names a missing feature), 4 a missing
    // validation layer, 2 / 5 the swapchain or the shaders of the debug UI.
    static Result<std::unique_ptr<Renderer>> create(const RendererDesc& desc);
    // Releases everything and waits for the GPU. Its validation messages reach only the log: call finish() to count them.
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    // Ends rendering: cancels running loads (their assets become Failed, "load cancelled"), releases every GPU object
    // (scenes, debug UI, target / swapchain), waits for the GPU and destroys the device, so validation messages of work in
    // flight and of the teardown are counted (validationErrorCount) before the host picks its exit code. On D3D12 with
    // validation an object that outlives the device counts as a validation message: Error{4} names the first one.
    // Afterwards every scene handle is unknown; caps, validationErrorCount, assetInfo and assetStatus can still be read;
    // renderFrame, instantiate, loadAssetAsync and autoDetectScalability are Error{2}. A second call returns the first one's
    // result.
    Result<void> finish();

    // The backends of this build; one of them can still be missing on the machine (create: Error{3}). Any thread.
    static std::span<const rhi::Backend> compiledBackends();
    // The built-in scenes, each as loadAsset takes it ("builtin:<name>"). Any thread.
    static std::span<const std::string_view> builtinScenes();

    // --- device and settings -------------------------------------------------------------------------------------------
    // What the device supports. The reference is valid as long as the renderer, also after finish().
    const rhi::DeviceCaps& caps() const;
    // The device and the queue of the backend (rhi::NativeHandles says which members are set), for upscalers and other
    // libraries that need them. Borrowed: no reference is added; valid until finish(), after it every pointer is null. Use
    // the queue / the immediate context only on the render thread and between two calls of this class. The renderer sets all
    // state of its frames itself, so a host may leave the immediate context in any state.
    rhi::NativeHandles nativeHandles() const;
    // The cvars. The object is valid as long as the renderer; a host may also make its own Settings.
    Settings& settings();
    // Messages of severity warning or above so far (0 without RendererDesc::validation); after finish() with those of the
    // teardown.
    uint32_t validationErrorCount() const;
    // Suggests a scalability level (spec 8): renders builtin:pbr-spheres into its own 1920 x 1080 offscreen target (also on
    // a windowed renderer), 10 warm-up + 30 timed frames, and maps the median GPU time per frame (submit -> fence, the
    // FrameStats::gpuWaitMs measure) with the device tier and WARP flag to a level (AutoDetectResult::reason names the
    // rule). It blocks for those frames and does not apply the level: the host calls
    // Settings::setAllScalability(level, UserIni). The active scene, camera, time, target and size are untouched (the next
    // renderFrame draws the same image). Error: after finish(), or a GPU error of the benchmark frames (its exit code).
    Result<AutoDetectResult> autoDetectScalability();

    // --- assets ----------------------------------------------------------------------------------------------------------
    // A .gltf / .glb file, or "builtin:<name>" (builtinScenes()). Blocks while it reads and decodes; the asset is Ready. The
    // r.Asset.* cvars are read at this call. Error{2}: an unknown built-in scene, a file that cannot be read, a malformed
    // asset or one that requires an extension the renderer does not have. No GPU work.
    Result<AssetHandle> loadAsset(const std::filesystem::path& path);
    // Starts the load on a worker thread and returns at once; the asset is Loading. A built-in scene is Ready at once, an
    // unknown one is loadAsset's error. The r.Asset.* cvars are read at this call. A load that fails makes the asset
    // Failed with loadAsset's error; release it as any other asset. Error{2} after finish().
    // Frames stay short while a load runs, except in a host built with the Debug C runtime: that runtime fills large blocks
    // while it holds its heap lock, so a worker that allocates pixels can stop a frame for tenths of a second.
    Result<AssetHandle> loadAssetAsync(const std::filesystem::path& path);
    // AssetState::Unknown for an unknown handle. The state changes only in pollAssets, waitForAsset, renderFrame (which polls
    // first) and finish.
    AssetStatus assetStatus(AssetHandle asset) const;
    // Takes the finished loads over; never blocks. A load that failed shows in assetStatus. In a build without threads (a web
    // page) it also runs one waiting load, whole.
    void pollAssets();
    // Blocks until the asset is Ready or Failed (then its error). Error{2} for an unknown asset.
    Result<void> waitForAsset(AssetHandle asset);
    // Null for an unknown handle, and until the asset is Ready. The pointer is valid until releaseAsset; instantiate appends
    // to AssetInfo::messages.
    const AssetInfo* assetInfo(AssetHandle asset) const;
    // Releases an asset and its scenes (as destroyScene). Releasing a Loading asset cancels its load without waiting for it.
    // An unknown handle is ignored.
    void releaseAsset(AssetHandle asset);

    // --- scenes ----------------------------------------------------------------------------------------------------------
    // Creates the GPU objects of one scene of the asset, on this thread; the new scene becomes the active one. sceneIndex:
    // a glTF scene, -1 = gltf.scene ?? 0; ignored for a built-in scene. Error{2}: an unknown asset, "asset <id> is still
    // loading" for a Loading one, the load's error for a Failed one, a scene that does not exist, shaders that are missing,
    // after finish(); 5: a GPU error.
    Result<SceneHandle> instantiate(AssetHandle asset, int sceneIndex = -1);
    // The stages of the last instantiate call that succeeded; zeros before the first one. A scene that is rebuilt later
    // (a cvar or variant change) does not change them. The reference stays valid as long as the renderer.
    const InstantiateStats& instantiateStats() const;
    // Releases a scene after the GPU is idle. If it was the active one, no scene is active. An unknown handle is ignored.
    void destroyScene(SceneHandle scene);
    // The scene renderFrame draws. An unknown handle is ignored (the active scene stays).
    void setActiveScene(SceneHandle scene);
    // Draw count, bounds, features and shader permutations. A default SceneInfo for a built-in or unknown scene.
    SceneInfo sceneInfo(SceneHandle scene) const;
    // The capability resolver (spec 6): every row for a glTF `scene` (used and unused, FeatureStatus::used), or the
    // device x settings table (every row used = false) for a built-in or unknown scene; resolved now from the
    // caps, the cvars and the scene's asset use. A cvar flagged RequiresPipelineRebuild (r.Deform.ForceCpu,
    // r.Skin.T0MaxJoints, r.Morph.T0MaxTargets) rebuilds every glTF scene at the next renderFrame (the active
    // animations, layers, lights and environment are kept), and the rows follow it.
    std::vector<FeatureStatus> capabilityTable(SceneHandle scene) const;
    // Which upscalers work on this device: FSR1, FSR, DLSS, XeSS, MetalFX. Asking whether DLSS works makes NVIDIA's driver
    // contact NVIDIA; that happens only when r.Upscaler.Mode is DLSS or Auto, or with `checkAll`. Otherwise its entry has
    // checked = false, unless the reason is known without it. An upscaler that failed in a frame is not available any more. Not
    // inside a frame. After finish() what was known by then: checked = false for the others.
    std::vector<UpscalerInfo> upscalers(bool checkAll = false) const;

    // --- frames -----------------------------------------------------------------------------------------------------------
    // The camera of the glTF scenes, for every following frame. The values are not checked (engine/Camera.h).
    void setCamera(const Camera& camera);
    // Sample-Viewer resetView fit camera of the scene (rest pose), for `aspect` = width / height. A default Camera for a
    // built-in or unknown scene.
    Camera fitCamera(SceneHandle scene, float aspect) const;
    // Animation time in seconds: every scene is posed at `seconds` on the next renderFrame (glTF scenes: their active
    // animations, r.Animation.Loop; built-in scenes: the viewer's spinning cube). A non-finite value is ignored with a
    // warning.
    void setTime(double seconds);
    // The next frame does not continue the last one: the temporal history (r.TAA.Enable) starts again with it. Call it for a
    // camera cut. The renderer does it by itself when the active scene, the size, r.ScreenPercentage or an r.TAA cvar changes,
    // when a scene is rebuilt (its variant changed, or a cvar that needs it), when setTime steps back or by more than
    // 0.25 s, and when setAnimationLayers gives another set of layers (count, animation, loop mode or masks; not the
    // weights) or a layer's time steps back or by more than 0.25 s.
    void resetTemporalHistory();
    // Draws the active scene (no active scene: the background colour) to the window or the offscreen target. It polls the
    // loads first (pollAssets) and rebuilds the scenes whose cvars or variant changed. Error{2}: after finish(), or a rebuild
    // that failed (the scene keeps its old objects); 4: validation messages were counted, in this frame or before it;
    // 5: device lost.
    Result<void> renderFrame();
    // The last frame (offscreen), or the captured one (window, requestCapture; returned once). Waits for the GPU. Error{2}:
    // there is no such frame (offscreen also after a resize until the next renderFrame, and after finish()).
    Result<Image> readback();
    // Window: the next renderFrame reads its back buffer for readback(). No effect offscreen.
    void requestCapture();
    // The size of the target or of the swapchain in pixels; 0 is taken as 1. The same size does nothing, and
    // neither does a call after finish(). A GPU error is logged.
    void resize(uint32_t width, uint32_t height);
    // Window: vertical synchronization. Does nothing offscreen and after finish(). Error: the swapchain cannot be changed.
    Result<void> setVsync(bool vsync);
    // Window: another native window, for systems that take the window away while the app goes on (Android). handle null: lets go
    // of the window; every asset, scene and setting stays, and renderFrame() draws nothing until there is a window again. When
    // the call returns, the old window is no longer in use. width and height: as resize(). Error{2}: offscreen or after
    // finish(). Another error: the renderer has no window then, and the call can be made again.
    Result<void> setWindow(const NativeWindow& window, uint32_t width, uint32_t height);
    // The scene is drawn into the first width x height pixels (from the top left corner) of the target or the window; the rest is
    // black, for panels of the debug UI beside the image. 0 x 0, the default: all of it. It stays through resize(), and what is
    // larger than the target counts as its size. Cameras without an aspect ratio of their own, and pixelRay(), take the image's
    // size. The same size does nothing.
    void setImageSize(uint32_t width, uint32_t height);
    // Window + RendererDesc::debugUi: starts a Dear ImGui frame (ImGui:: calls follow until renderFrame(), which draws it).
    // A second call before renderFrame() drops the frame that is open. Without debugUi it does nothing, there is no ImGui
    // context, and the host must not make ImGui:: calls.
    void beginUi(float deltaSeconds, float dpiScale, std::span<const platform::InputEvent> events);
    // Timings of the last renderFrame (FrameStats; zeros before the first frame).
    FrameStats frameStats() const;

    // --- lights -----------------------------------------------------------------------------------------------------------
    // Punctual lights of a glTF scene (empty for a built-in or unknown scene): the asset's KHR_lights_punctual lights in
    // Sample-Renderer's getVisibleLights order, then the added ones. World space at the current pose: the pose of the last
    // renderFrame (node transforms, and colour / intensity / range / cones animated by KHR_animation_pointer); before the
    // first frame, the t = 0 pose of the default set.
    std::vector<LightInfo> lights(SceneHandle scene) const;
    // False for a built-in or unknown scene or a bad index. A disabled light neither lights nor casts a shadow.
    bool setLightEnabled(SceneHandle scene, uint32_t index, bool enabled);
    // Adds a light in world space (name, type, colour, intensity, range, cones, position, direction; `enabled`
    // honoured). Returns its index in lights(). Error{2} for a built-in / unknown scene or a non-finite value.
    Result<uint32_t> addLight(SceneHandle scene, const LightInfo& light);

    // --- animation --------------------------------------------------------------------------------------------------------
    // The asset's glTF animations (empty for a built-in / unknown scene).
    std::vector<AnimationInfo> animations(SceneHandle scene) const;
    // The animations the scene plays, in this order (a later one overrides the same property). Error{2} for an index
    // >= animations().size() or a built-in / unknown scene; the set is then unchanged. An empty set = the rest pose.
    Result<void> setActiveAnimations(SceneHandle scene, std::span<const uint32_t> indices);
    // Default: the Sample-Viewer set (every animation not overlapping an earlier one, in index order); for an asset with a
    // behaviour graph (hasInteractivity) the empty set: only its graph starts animations. Empty for a built-in / unknown scene.
    std::vector<uint32_t> activeAnimations(SceneHandle scene) const;

    // Animation layers. The asset's nodes in glTF order (empty for a built-in / unknown scene).
    std::vector<NodeInfo> nodes(SceneHandle scene) const;
    // The first node (index order) named `name`. Error{2} when there is none, or for a built-in / unknown scene.
    Result<uint32_t> findNode(SceneHandle scene, std::string_view name) const;
    // Layered mode: the layers are applied bottom (index 0) to top on the rest pose (AnimationLayer). While the list is
    // non-empty it replaces the setActiveAnimations / setTime evaluation for this scene (each layer has its own time;
    // r.Animation.Loop is not used); an empty list returns to it. The masks are resolved once per call. Error{2}, with the
    // layers unchanged: a built-in / unknown scene, an animation or node index that does not exist, a non-finite time, a
    // weight outside [0, 1] or non-finite.
    Result<void> setAnimationLayers(SceneHandle scene, std::span<const AnimationLayer> layers);
    // The layers as given (empty for none or a built-in / unknown scene).
    std::vector<AnimationLayer> animationLayers(SceneHandle scene) const;
    // World matrix of `node` at the current pose: the pose of the last renderFrame, before it the t = 0 pose of the
    // default set (for attaching objects to a bone). Error{2}: a bad index, or a built-in / unknown scene.
    Result<Mat4> nodeWorldMatrix(SceneHandle scene, uint32_t node) const;

    // --- glTF cameras ------------------------------------------------------------------------------------------------------
    // The asset's camera count (0 for a built-in / unknown scene), and camera `index` at the current pose: the time of
    // setTime, the active animations and r.Animation.Loop (node world matrix: position, -Z view direction, +Y up;
    // KHR_animation_pointer camera values). The camera's node is the first node (index order) that references it
    // (Sample-Renderer gltfCamera.initGl). Error{2} for a bad index, a camera no node references, or a built-in / unknown
    // scene. Pass it to setCamera to render through it.
    // The projection values are returned as sampled and are not checked: KHR_animation_pointer can animate them past the
    // loader's static camera checks, and Sample-Renderer does not check them either. A degenerate value (yfov <= 0,
    // znear <= 0, a non-zero zfar <= znear, orthographic xmag or ymag 0, or a non-finite value) gives an Inf / NaN
    // projection: the image content of frames rendered through that camera is not defined.
    uint32_t sceneCameraCount(SceneHandle scene) const;
    Result<Camera> sceneCamera(SceneHandle scene, uint32_t index) const;

    // --- material variants (KHR_materials_variants) ------------------------------------------------------------------------
    // The scene's variant names in file order (AssetInfo::materialVariants); empty for none or a built-in / unknown scene.
    std::vector<std::string> materialVariants(SceneHandle scene) const;
    // Selects variant `variant` (an index into materialVariants) or, with -1, the glTF default materials. Error{2,
    // "no material variant <i> (scene has <n>)"} for any other index (nothing changes); an unknown scene has 0 variants, so
    // -1 succeeds there and does nothing. Takes effect at the next renderFrame through the pipeline-rebuild path (draw keys,
    // pipelines, the draw-list class and the shadow casters follow the new materials); the active animations, layers, lights
    // and time are kept. Selecting the current variant does nothing.
    Result<void> setMaterialVariant(SceneHandle scene, int variant);
    int materialVariant(SceneHandle scene) const; // -1 when none is selected, and for a built-in / unknown scene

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
