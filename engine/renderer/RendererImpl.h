#pragma once
// Renderer::Impl, the state behind the facade (include/engine/Renderer.h), shared by Renderer.cpp and RendererAssets.cpp
// (plan F7 Task 7).
#include <engine/Renderer.h>

#include "Capabilities.h"
#include "GraphValues.h"
#include "Lights.h"
#include "Passes.h"
#include "PostChain.h"
#include "RenderSettings.h"
#include "UpscalePass.h"
#include "asset/AsyncLoader.h"
#include "asset/GltfLoader.h"
#include "builtin/Scenes.h"
#include "compat/FromChars.h"
#include "core/JobSystem.h"
#include "core/Log.h"
#include "interactivity/Cvars.h"
#include "interactivity/Session.h"
#if defined(ENG_RHI_HAS_D3D12)
#include "rhi/d3d12/D3D12Teardown.h"
#endif
#include "scene/Animation.h"
#include "scene/Picking.h"
#include "scene/Scene.h"
#if defined(ENG_HAS_PLATFORM_WINDOW)
#include "ui/ImGuiRenderer.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <optional>

namespace eng {

// RHI names used below (using-declarations, not a using-directive: eng::Image and rhi::Image both exist).
using rhi::Backend;
using rhi::ColorAttachment;
using rhi::DeviceCaps;
using rhi::DeviceDesc;
using rhi::Format;
using rhi::ICommandList;
using rhi::IDevice;
using rhi::RenderPassDesc;
using rhi::ResourceState;
using rhi::SwapchainDesc;
using rhi::SwapchainHandle;
using rhi::TextureBarrier;
using rhi::TextureDesc;
using rhi::TextureHandle;
using rhi::TextureUsage;
using rhi::createDevice;
using rhi::kExitValidation;
using rhi::isSrgbFormat;

namespace facade_impl {

inline float srgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

inline std::string u8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

// "r,g,b" with each component in [0, 1]; nullopt otherwise.
inline std::optional<std::array<float, 3>> parseColor(std::string_view s) {
    std::array<float, 3> c{};
    size_t pos = 0;
    for (int k = 0; k < 3; ++k) {
        const size_t end = k < 2 ? s.find(',', pos) : s.size();
        if (end == std::string_view::npos) {
            return std::nullopt;
        }
        std::string_view part = s.substr(pos, end - pos);
        while (!part.empty() && part.front() == ' ') {
            part.remove_prefix(1);
        }
        while (!part.empty() && part.back() == ' ') {
            part.remove_suffix(1);
        }
        const auto [p, ec] = compat::fromChars(part.data(), part.data() + part.size(), c[k]);
        if (ec != std::errc() || p != part.data() + part.size() || !(c[k] >= 0.0f && c[k] <= 1.0f)) {
            return std::nullopt;
        }
        pos = end + 1;
    }
    return c;
}

// r.IBL.Environment -> EnvironmentDesc::source: "builtin", a path (has a directory part or an extension), or a name
// under <assetDir>/environments/<name>.hdr (scripts/fetch_assets.py --only environments).
inline std::string environmentSource(const std::string& value, const std::filesystem::path& assetDir) {
    if (value == "builtin") {
        return value;
    }
    const std::filesystem::path p = std::filesystem::path(std::u8string(value.begin(), value.end()));
    if (p.has_parent_path() || p.has_extension()) {
        return u8(p);
    }
    return u8(assetDir / "environments" / (p.u8string() + u8".hdr"));
}

// r.IBL.* -> the iblSampler parameters (the other Params fields keep Sample-Renderer's constants).
inline renderer::ibl::Params iblParams() {
    const renderer::RenderCVars& c = renderer::renderCVars();
    renderer::ibl::Params p;
    const auto res = static_cast<uint32_t>(std::max(16, c.resolution->getInt()));
    uint32_t pow2 = 16;
    while (pow2 * 2 <= res) {
        pow2 *= 2;
    }
    if (pow2 != res) {
        ENG_LOG_WARN("r.IBL.Resolution {} is not a power of two; {} is used", res, pow2);
    }
    p.textureSize = pow2;
    p.ggxSampleCount = static_cast<uint32_t>(std::max(1, c.specularSamples->getInt()));
    p.lambertianSampleCount = static_cast<uint32_t>(std::max(1, c.diffuseSamples->getInt()));
    return p;
}

struct ParsedGraph { // plan F16 Task 6, F8 Task 12: the behaviour graph of an asset
    std::shared_ptr<const interactivity::Graph> graph;
    std::string off;                   // why `graph` is null
    std::vector<std::string> problems; // of an invalid graph, for the messages
};

} // namespace facade_impl
using namespace facade_impl;

struct Renderer::Impl {
    RendererDesc desc;
    std::unique_ptr<IDevice> dev;
    std::unique_ptr<renderer::TransientPool> pool; // plan F8 Task 2: the textures of the frame graph; goes before `dev`
    std::unique_ptr<renderer::PostChain> post; // plan F8 Task 3: made by the first frame of the HDR path
    std::unique_ptr<renderer::UpscalerChoice> upscaler; // plan F9 Task 8; goes before `dev`, null after finish()
    std::vector<UpscalerInfo> finalUpscalers;           // what upscalers() returns after finish()
    std::optional<std::chrono::steady_clock::time_point> lastFrame; // the start of the last renderFrame()
    float frameMs = 1000.0f / 60.0f;                                // between two of them, see newFrameTime()
    Settings settings;
    CVar* background = nullptr;
    CVar* backgroundColor = nullptr;
    std::vector<std::string> referenceLog; // applyReferenceMode lines of this renderer (also logged)
    uint32_t width = 1, height = 1;
    renderer::FgSize imagePart; // setImageSize; 0 x 0 = the whole target
    // Offscreen target.
    TextureHandle target;
    Format targetFormat = Format::RGBA8_UNORM;
    ResourceState targetState = ResourceState::Undefined;
    bool rendered = false;
    // Window.
    SwapchainHandle swapchain;
    Format swapchainFormat = Format::BGRA8_SRGB;
    bool captureNext = false;
    std::optional<Image> captured;
#if defined(ENG_HAS_PLATFORM_WINDOW)
    std::unique_ptr<ui::ImGuiRenderer> ui;
#endif
    bool uiOpen = false;
    bool finished = false; // finish() released the GPU objects and the device (dev is null)
    std::optional<Error> finishError; // what finish() returned
    DeviceCaps caps;                  // of dev, valid after finish() too
    uint32_t finalValidationErrors = 0; // after finish(): the device's count + its live objects

    struct Asset {
        AssetInfo info;
        std::unique_ptr<asset::ModelData> model; // null for a built-in scene
        std::string builtin;
        renderer::AssetUsage usage; // plan F5 Task 3: the capability resolver's asset use (glTF assets)
        std::shared_ptr<const interactivity::Graph> graph; // plan F16 Task 6; null: usage.graphOff says why
        // Plan F7 Task 7: loadAssetAsync.
        AssetState state = AssetState::Ready;
        std::optional<Error> error; // Failed
        uint64_t ticket = 0;        // Loading: the AsyncLoader's
        std::shared_ptr<ParsedGraph> parsed; // Loading: the load's worker writes it before the load can be taken over
    };
    struct SceneEntry {
        uint32_t asset = 0;
        Format format = Format::RGBA8_UNORM;
        std::unique_ptr<scene::SceneInstance> instance;
        std::unique_ptr<renderer::ModelRenderer> model;
        std::unique_ptr<scenes::Scene> builtin;
        std::vector<AnimationLayer> layers; // plan F4 Task 7: setAnimationLayers (as given)
        bool dirty = false; // plan F5 Task 3: a RequiresPipelineRebuild cvar changed; rebuilt at the next renderFrame
        int variant = -1;   // plan F6 Task 8: setMaterialVariant (applied by the next rebuild)
        // Plan F16 Task 6. The session exists while the graph runs; a pipeline rebuild does not touch it.
        std::optional<interactivity::WriteSet> writes; // of the asset's graph
        std::unique_ptr<interactivity::Session> session;
        std::vector<GraphEvent> events; // for takeGraphEvents
        uint32_t maxEvents = 0;         // of `events`
        bool eventsDropped = false;
        std::unique_ptr<scene::Picker> picker; // of `instance`, for pick() without a session

        const interactivity::WriteSet* writeSet() const { return writes ? &*writes : nullptr; }
    };
    std::map<uint32_t, Asset> assets;
    std::map<uint32_t, SceneEntry> scenes;
    uint32_t nextAsset = 1, nextScene = 1, active = 0;
    Camera camera;
    double time = 0.0; // setTime (plan F4 Task 3)
    renderer::HistoryGuard history; // plan F8 Task 4
    uint32_t nextSession = 1; // plan F16 Task 6: marks the refs of one run of a graph
    FrameStats stats;  // plan F4 Task 7: the last renderFrame
    InstantiateStats instantiateStats; // plan F8 Task 12: the last instantiate
    uint64_t cvarListener = 0; // plan F5 Task 3: marks the glTF scenes dirty on a RequiresPipelineRebuild change

    // Plan F7 Task 7: made by the first loadAssetAsync, so a host without it has no worker thread. The loader goes first.
    std::unique_ptr<jobs::JobSystem> jobs;
    std::unique_ptr<asset::AsyncLoader> loader;

    // RendererAssets.cpp: a finished load -> the asset's data (Ready) or its error (Failed). Render thread.
    static void publish(Asset& a, Result<asset::LoadedAsset> loaded, ParsedGraph parsed);
    void pollAssets();
    void cancelLoads(); // finish(): ends the worker threads; Loading assets become Failed

    bool onWindow = false; // created with a window; it may have none for a while (setWindow)
    bool windowed() const { return onWindow; }

    // Android's surfaces have the RGBA order (every device has RGBA8_SRGB), the desktop's the BGRA order.
    static Format windowFormat(const NativeWindow& w) {
#if defined(__ANDROID__)
        return w.system == rhi::WindowSystem::Default || w.system == rhi::WindowSystem::AndroidNative ? Format::RGBA8_SRGB
                                                                                                    : Format::BGRA8_SRGB;
#else
        (void)w;
        return Format::BGRA8_SRGB;
#endif
    }

    // desc.window -> swapchain.
    Result<void> makeSwapchain(uint32_t w, uint32_t h) {
        SwapchainDesc sd;
        sd.nativeWindow = desc.window.handle;
        sd.nativeDisplay = desc.window.display;
        sd.windowSystem = desc.window.system;
        sd.width = w;
        sd.height = h;
        sd.format = swapchainFormat;
        sd.vsync = desc.vsync;
        auto sc = dev->createSwapchain(sd);
        if (!sc) {
            return std::unexpected(sc.error());
        }
        swapchain = *sc;
        return {};
    }
    void resizeScenes(); // to imageSize()

    // Plan F8 Task 9: the scene's EXT_lights_image_based light, -1 = none.
    static int sceneLight(const asset::ModelData& model, const scene::SceneInstance& scene) {
        return scene.sceneIndex >= 0 && size_t(scene.sceneIndex) < model.scenes.size()
                   ? model.scenes[size_t(scene.sceneIndex)].imageBasedLight
                   : -1;
    }

    // Reference mode first (it may change the cvars below), then the scene's environment.
    renderer::EnvironmentDesc environmentDesc(const asset::ModelData& model, const scene::SceneInstance& scene) {
        for (std::string& line : renderer::applyReferenceMode()) {
            referenceLog.push_back(std::move(line));
        }
        renderer::EnvironmentDesc e;
        if (const int light = sceneLight(model, scene); light >= 0 && renderer::renderCVars().iblAssetLight->getBool()) {
            e.assetLight = light; // r.IBL.Environment is not read: its file need not exist
            e.params.textureSize = iblParams().textureSize;
            return e;
        }
        e.source = environmentSource(renderer::renderCVars().environment->getString(), desc.assetDir);
        e.params = iblParams();
        return e;
    }

    // Plan F16 Task 6.
    SceneEntry* gltfScene(SceneHandle handle) {
        auto it = scenes.find(handle.id);
        return it == scenes.end() || !it->second.model ? nullptr : &it->second;
    }
    SceneEntry* running(uint32_t id) {
        auto it = scenes.find(id);
        return it == scenes.end() || !it->second.session ? nullptr : &it->second;
    }
    renderer::FgSize imageSize() const { // of the scene in the target
        return imagePart.width == 0 || imagePart.height == 0
                   ? renderer::FgSize{width, height}
                   : renderer::FgSize{std::min(imagePart.width, width), std::min(imagePart.height, height)};
    }
    double targetAspect() const { return double(imageSize().width) / double(imageSize().height); }
    void makeActive(uint32_t id) {
        if (SceneEntry* old = id != active ? running(active) : nullptr) {
            old->session->runtime().setPointer(std::nullopt);
        }
        active = id;
    }
    static void showGraphPose(SceneEntry& s) {
        const interactivity::ObjectModel& m = s.session->model();
        s.model->setExternalPose(&m.pose(), m.poseVersion());
    }

    ~Impl() {
        if (cvarListener) {
            CVarRegistry::get().removeListener(cvarListener);
        }
        if (dev) {
            (void)dev->submitAndWait();
        }
        releaseGpuObjects();
    }

    void releaseGpuObjects() {
        scenes.clear();
        upscaler.reset(); // what the GPU may still use is released by the device (rhi::IForeignAccess::defer)
        post.reset();
        pool.reset();
#if defined(ENG_HAS_PLATFORM_WINDOW)
        ui.reset();
#endif
        if (dev) {
            if (target) {
                dev->destroy(target);
            }
            if (swapchain) {
                dev->destroy(swapchain);
            }
        }
        target = {};
        swapchain = {};
    }

    // Plan F7 Task 5: destroys the device (every object of it is released) and returns the number of live objects the
    // D3D12 debug layer reported, `first` = the text of the first. 0 on the other backends and without validation.
    uint32_t destroyDevice(std::string& first) {
        finalValidationErrors = dev->validationErrorCount();
#if defined(ENG_RHI_HAS_D3D12)
        const uint32_t before = rhi::d3d12::lastTeardown().teardowns;
#endif
        dev.reset();
#if defined(ENG_RHI_HAS_D3D12)
        const rhi::d3d12::TeardownReport t = rhi::d3d12::lastTeardown();
        if (caps.backend == Backend::D3D12 && t.teardowns != before) {
            finalValidationErrors = t.validationErrors + t.liveObjects;
            first = t.first;
            return t.liveObjects;
        }
#else
        (void)first;
#endif
        return 0;
    }

    // Colour format a scene renders into: the swapchain's, or per scene kind offscreen (builtin:textured-cube RGBA8_SRGB,
    // as its F2 golden; every other scene RGBA8_UNORM + the shader's gamma 2.2 encode, as Sample-Viewer).
    Format formatFor(const Asset& a) const {
        if (windowed()) {
            return swapchainFormat;
        }
        return a.builtin == scenes::kTexturedCube ? Format::RGBA8_SRGB : Format::RGBA8_UNORM;
    }

    Result<void> ensureTarget(Format f) {
        if (windowed()) {
            return {};
        }
        if (target && targetFormat == f) {
            return {};
        }
        if (target) {
            (void)dev->submitAndWait();
            dev->destroy(target);
            target = {};
        }
        TextureDesc td;
        td.width = width;
        td.height = height;
        td.format = f;
        td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
        td.debugName = "renderer offscreen target";
        auto t = dev->createTexture(td);
        if (!t) {
            return std::unexpected(t.error());
        }
        target = *t;
        targetFormat = f;
        targetState = ResourceState::Undefined;
        return {};
    }

    void clearValue(Format f, float out[4]) const {
        out[0] = out[1] = out[2] = 0.0f;
        out[3] = 1.0f;
        if (background->getString() == "Color") {
            auto c = parseColor(backgroundColor->getString());
            if (!c) {
                c = std::array<float, 3>{0.0f, 0.0f, 0.0f};
            }
            for (int k = 0; k < 3; ++k) {
                // r.Background.Color is a display (sRGB-encoded) colour: an sRGB target stores it after the hardware
                // encode of the linear value; an UNORM target stores it as is (the shader encodes gamma itself).
                out[k] = isSrgbFormat(f) ? srgbToLinear((*c)[k]) : (*c)[k];
            }
        }
    }

    // Plan F5 Task 3: the resolver rows of a scene (the device table for a built-in / unknown one), resolved now.
    std::vector<FeatureStatus> resolve(uint32_t sceneId) const {
        auto it = scenes.find(sceneId);
        const upscale::StatusSet* const status = upscaler ? &upscaler->status() : nullptr;
        if (it == scenes.end() || !it->second.model) {
            renderer::ResolveInput device{caps};
            device.upscalers = status;
            return renderer::resolveCapabilities(device);
        }
        const std::vector<renderer::DeformPlan> plans = it->second.model->deformPlans();
        renderer::ResolveInput in{caps, &assets.at(it->second.asset).usage, plans};
        in.sceneAnisotropy = it->second.model->samplerAnisotropy();
        in.upscalers = status;
        in.activeVariant = it->second.variant; // plan F6 Task 8
        const renderer::SplatTotals splats = // plan F6b Task 3
            renderer::splatTotals(*assets.at(it->second.asset).model, *it->second.instance);
        in.splatCount = splats.splats;
        in.splatDegree = splats.shDegree;
        in.sceneLight = sceneLight(*assets.at(it->second.asset).model, *it->second.instance) >= 0;
        return renderer::resolveCapabilities(in);
    }

    // "feature <id>: <STATE> (<detail>)" for the rows the scene uses (plan F4 Task 4 log lines).
    std::vector<std::string> featureLines(uint32_t sceneId) const {
        std::vector<std::string> lines;
        for (const FeatureStatus& f : resolve(sceneId)) {
            if (f.used) {
                lines.push_back(std::format("feature {}: {} ({})", f.feature, renderer::featureStateName(f.state), f.detail));
            }
        }
        return lines;
    }

    // Plan F5 Task 3: every dirty glTF scene gets a new ModelRenderer from its asset (after the GPU is idle: the old one's
    // GPU objects are released as destroyScene does). The scene keeps its instance, active set, layers, lights and
    // environment; on failure the old one stays and the error is returned. Returns the number of rebuilt scenes.
    Result<uint32_t> rebuildDirty() {
        bool any = false;
        for (const auto& [id, s] : scenes) {
            any = any || (s.dirty && s.model);
        }
        if (!any) {
            return 0u;
        }
        if (auto r = dev->submitAndWait(); !r) {
            return std::unexpected(r.error());
        }
        uint32_t rebuilt = 0;
        for (auto& [id, s] : scenes) {
            if (!s.dirty || !s.model) {
                continue;
            }
            s.dirty = false;
            const Asset& a = assets.at(s.asset);
            std::vector<asset::Diagnostic> diags;
            auto mr = renderer::ModelRenderer::create(*dev, desc.shaderDir, s.format, *a.model, *s.instance,
                                                      s.model->environment(), diags, s.variant, s.writeSet());
            for (const asset::Diagnostic& d : diags) {
                if (d.level == asset::Diagnostic::Warning) {
                    ENG_LOG_WARN("{}: {}", a.info.source, d.message);
                }
            }
            if (!mr) {
                return std::unexpected(mr.error());
            }
            (*mr)->adoptState(*s.model);
            s.model = std::move(*mr);
            ++rebuilt;
            ENG_LOG_INFO("{}: pipeline rebuild (RequiresPipelineRebuild cvar or material variant changed)", a.info.source);
            for (const std::string& line : featureLines(id)) {
                ENG_LOG_INFO("{}: {}", a.info.source, line);
            }
        }
        return rebuilt;
    }

    // Plan F9 Task 8: r.Upscaler.FrameTimeMs, else the time since the last renderFrame() within 1 .. 100 ms.
    void newFrameTime() {
        const auto now = std::chrono::steady_clock::now();
        if (lastFrame) {
            frameMs = std::clamp(std::chrono::duration<float, std::milli>(now - *lastFrame).count(), 1.0f, 100.0f);
        }
        lastFrame = now;
        if (const float fixed = renderer::renderCVars().upscalerFrameTimeMs->getFloat(); fixed > 0.0f) {
            frameMs = fixed;
        }
    }

    // Plan F9 Task 8: r.Upscaler.* for the coming frame, outside of it. No SDK is started for a scene that is not glTF.
    void updateUpscaler() {
        newFrameTime();
        const auto it = scenes.find(active);
        if (it != scenes.end() && it->second.model) {
            upscaler->update(imageSize()); // not the target: the panel of a touch screen has its part (setImageSize)
        } else {
            upscaler->idle();
        }
    }

    std::vector<UpscalerInfo> upscalerInfos(bool checkAll) const {
        if (!upscaler) {
            return finalUpscalers;
        }
        std::array<bool, 6> checked{};
        const upscale::StatusSet set = upscaler->report(checkAll, checked);
        return upscalerInfos(set, checked);
    }
    std::vector<UpscalerInfo> upscalerInfos(const upscale::StatusSet& set, const std::array<bool, 6>& checked) const {
        std::vector<UpscalerInfo> out;
        for (const upscale::Kind k : {upscale::Kind::Fsr1, upscale::Kind::Fsr, upscale::Kind::Dlss, upscale::Kind::Xess,
                                      upscale::Kind::MetalFx}) {
            const upscale::Status& s = set[size_t(k)];
            out.push_back({std::string(upscale::kindName(k)), s.available, upscaler->kind() == k, checked[size_t(k)], s.reason, s.provider});
        }
        return out;
    }

    // Adds the active scene's passes into `color`, whose format is `f`. The scene stays as it is until the graph has run.
    Result<void> addScene(renderer::FrameGraph& graph, renderer::FgTexture color, Format f) {
        const renderer::FgSize size = imageSize();
        if (size == renderer::FgSize{width, height}) {
            return addImage(graph, color, f, size);
        }
        const renderer::FgTexture image = graph.create("image", renderer::postTexture(size, f));
        if (auto r = addImage(graph, image, f, size); !r) {
            return r;
        }
        if (!post) {
            auto p = renderer::PostChain::create(*dev, desc.shaderDir);
            if (!p) {
                return std::unexpected(p.error());
            }
            post = std::move(*p);
        }
        return post->addPart(graph, image, color, size, f);
    }

    // The same into `color`, a texture of `size`.
    Result<void> addImage(renderer::FrameGraph& graph, renderer::FgTexture color, Format f, renderer::FgSize size) {
        stats.renderWidth = size.width;
        stats.renderHeight = size.height;
        renderer::PostSettings settingsNow = renderer::resolvePostSettings(caps);
        upscaler->apply(settingsNow);
        const bool cut = history.changed({active, size.width, size.height, settingsNow.taa, settingsNow.screenPercentage,
                                          settingsNow.taaSamples, settingsNow.taaHistoryWeight, settingsNow.upscaler,
                                          settingsNow.quality}, time);
        auto it = scenes.find(active);
        if (it == scenes.end()) {
            // No scene: the background colour only.
            std::array<float, 4> clear;
            clearValue(f, clear.data());
            graph.raster("background", [](renderer::FgContext&) -> Result<void> { return {}; })
                .color(color, renderer::FgLoad::Clear, clear);
            return {};
        }
        SceneEntry& s = it->second;
        if (s.builtin) {
            s.builtin->setTime(static_cast<float>(time));
            graph.raw("builtin scene", [&s, color](renderer::FgContext& c) { return s.builtin->record(c.cmd(), c.texture(color)); })
                .use(color, renderer::FgAccess::Color);
            return {};
        }
        if (auto r = s.model->enableMotion(settingsNow.needsMotion()); !r) { // plan F8 Task 4
            return r;
        }
        if (cut) {
            s.model->resetHistory();
        }
        const uint64_t historyFrame = s.model->historyFrame();
        // Plan F4 Task 3: the pose at `time` (inside the frame: updateBuffer), before the frame's draw lists.
        if (auto r = s.model->update(time, renderer::renderCVars().animationLoop->getBool()); !r) {
            return r;
        }
        stats.animationCpuMs = s.model->lastUpdateMs(); // plan F4 Task 7
        renderer::FrameParams fp;
        const scene::Vec3 eye{camera.position[0], camera.position[1], camera.position[2]};
        fp.view = scene::lookAt(eye, {camera.target[0], camera.target[1], camera.target[2]},
                                {camera.up[0], camera.up[1], camera.up[2]});
        // Plan F4 Task 5 (glTF cameras): a perspective camera's own aspectRatio when set (Sample-Renderer
        // gltfCamera.getProjectionMatrix: aspectRatio ?? the viewport's), zfar 0 = infinite; orthographic: 1 / xmag,
        // 1 / ymag (glTF 2.0 section 3.10.3; the viewport's aspect is not applied, as Sample-Renderer).
        fp.aspect = camera.aspectRatio > 0.0f ? camera.aspectRatio : float(size.width) / float(size.height);
        fp.yfov = camera.yfov;
        if (camera.projection == Camera::Projection::Orthographic) {
            fp.proj = scene::orthoRhZo(-camera.xmag, camera.xmag, -camera.ymag, camera.ymag, camera.znear, camera.zfar);
            // The shadow cascades fit a perspective frustum: one whose cross-section at znear already holds the
            // orthographic view (it over-covers farther slices: coarser shadows, never missing ones).
            fp.yfov = std::min(3.0f, 2.0f * std::atan(std::abs(camera.ymag) / std::max(camera.znear, 1e-4f)));
            fp.aspect = camera.ymag != 0.0f ? std::abs(camera.xmag / camera.ymag) : 1.0f;
        } else if (camera.zfar <= 0.0f) {
            fp.proj = scene::perspectiveInfiniteRhZo(camera.yfov, fp.aspect, camera.znear);
        } else {
            fp.proj = scene::perspectiveRhZo(camera.yfov, fp.aspect, camera.znear, camera.zfar);
        }
        fp.cameraPosition = eye;
        fp.gammaEncode = !isSrgbFormat(f);
        fp.environmentBackground = background->getString() != "Color";
        const renderer::RenderCVars& rc = renderer::renderCVars();
        fp.exposure = rc.exposure->getFloat();
        fp.intensity = rc.intensity->getFloat();
        fp.shDiffuse = rc.iblDiffuseMode->getString() == "SH";
        fp.ssao = rc.aoMode->getString() == "SSAO";
        fp.aoRadius = rc.aoRadius->getFloat();
        fp.aoIntensity = rc.aoIntensity->getFloat();
        fp.rotationDeg = rc.rotation->getFloat();
        fp.backgroundBlur = rc.backgroundBlur->getFloat();
        fp.tonemap = static_cast<uint32_t>(renderer::tonemapFromCVar());
        fp.znear = camera.znear;
        // An infinite far plane: the shadow cascades get the fit camera's near / far ratio (MaxNearFarRatio 10000).
        fp.zfar = camera.zfar > 0.0f ? camera.zfar : camera.znear * 10000.0f;
        fp.infiniteFar = camera.projection == Camera::Projection::Perspective && camera.zfar <= 0.0f;
        fp.frameMs = frameMs;
        fp.lighting = renderer::effectiveLighting();
        fp.deltaSeconds = static_cast<float>(history.step());
        clearValue(f, fp.clear);
        auto at = renderer::addScenePasses(graph, *s.model, post, desc.shaderDir, color, f, size, fp, settingsNow,
                                           upscaler->pass());
        if (!at) {
            return std::unexpected(at.error());
        }
        stats.renderWidth = at->width;
        stats.renderHeight = at->height;
        stats.historyFrame = historyFrame;
        stats.movedDraws = s.model->lastMovedDraws();
        return {};
    }

    // FrameStats of the active glTF scene, once its passes are recorded.
    void sceneStats() {
        const auto it = scenes.find(active);
        if (it == scenes.end() || !it->second.model) {
            return;
        }
        const renderer::ModelRenderer& model = *it->second.model;
        stats.pipelineCount = model.pipelineCount(); // plan F5 Task 3
        stats.shadowTiles = model.lastShadowTiles(); // plan F5 Task 5
        stats.shadowTilesDrawn = model.lastShadowTilesDrawn();
        stats.shadowDraws = model.lastShadowDraws();
        stats.transmissionMs = model.lastTransmissionMs(); // plan F6 Task 7
        stats.splatsDrawn = model.lastSplatsDrawn(); // plan F6b Task 3
        stats.splatCpuMs = model.lastSplatMs();
    }

    // Runs the frame's graph (`added` = the result of adding its passes). `state` is the tracked state of the output, which
    // ends in `last` also after an error.
    Result<void> runGraph(renderer::FrameGraph& graph, ICommandList& cmd, Result<void> added, TextureHandle output,
                          ResourceState& state, ResourceState last) {
        Result<void> r = added ? graph.execute(cmd) : std::move(added);
        pool->endFrame();
        upscaler->frameDone();
        stats.graphPasses = graph.stats().passes;
        stats.graphCulled = graph.stats().culled;
        stats.graphBarriers = graph.stats().barriers;
        stats.graphTransients = graph.stats().transients;
        sceneStats();
        if (state != last) {
            const TextureBarrier b{output, state, last};
            cmd.barrier({&b, 1});
            state = last;
        }
        return r;
    }
};

} // namespace eng
