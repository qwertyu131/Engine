// eng::Renderer facade (plan F3 Task 4, spec K-D). See include/engine/Renderer.h and docs/facade-changelog.md.
#include <engine/Renderer.h>

#include "Capabilities.h"
#include "GraphValues.h"
#include "Lights.h"
#include "Passes.h"
#include "RenderSettings.h"
#include "asset/Extensions.h"
#include "asset/GltfLoader.h"
#include "builtin/Scenes.h"
#include "core/Log.h"
#include "interactivity/Cvars.h"
#include "interactivity/Session.h"
#include "scene/Animation.h"
#include "scene/Picking.h"
#include "scene/Scene.h"
#include "settings/AutoDetect.h"
#if defined(_WIN32)
#include "ui/ImGuiRenderer.h"
#include <imgui.h>
#endif

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <utility>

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
using rhi::isSrgbFormat;

namespace {

// Plan F5 Task 5 (FrameStats::drawCalls): forwards every call to the frame's command list and counts the draws, so
// every pass of the frame (shadow tiles, tile clears, background, lit pass, built-in scenes, the debug UI) is counted.
class CountingCommandList final : public ICommandList {
public:
    explicit CountingCommandList(ICommandList& inner) : in_(inner) {}
    uint32_t draws() const { return draws_; }
    void barrier(std::span<const TextureBarrier> b) override { in_.barrier(b); }
    void beginRenderPass(const RenderPassDesc& d) override { in_.beginRenderPass(d); }
    void endRenderPass() override { in_.endRenderPass(); }
    void setPipeline(rhi::PipelineHandle p) override { in_.setPipeline(p); }
    void setBindGroup(uint32_t space, rhi::BindGroupHandle g) override { in_.setBindGroup(space, g); }
    void setVertexBuffer(uint32_t slot, rhi::BufferHandle b, uint64_t offset) override {
        in_.setVertexBuffer(slot, b, offset);
    }
    void setIndexBuffer(rhi::BufferHandle b, rhi::IndexType t, uint64_t offset) override {
        in_.setIndexBuffer(b, t, offset);
    }
    void setViewport(const rhi::Viewport& v) override { in_.setViewport(v); }
    void setScissor(const rhi::Rect& r) override { in_.setScissor(r); }
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) override {
        ++draws_;
        in_.draw(vertexCount, instanceCount, firstVertex, firstInstance);
    }
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                     uint32_t firstInstance) override {
        ++draws_;
        in_.drawIndexed(indexCount, instanceCount, firstIndex, baseVertex, firstInstance);
    }
    void generateMips(rhi::TextureHandle t) override { in_.generateMips(t); } // plan F6 Task 7 (not a draw)

private:
    ICommandList& in_;
    uint32_t draws_ = 0;
};

double msSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

float srgbToLinear(float c) {
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

std::string u8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

// "r,g,b" with each component in [0, 1]; nullopt otherwise.
std::optional<std::array<float, 3>> parseColor(std::string_view s) {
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
        const auto [p, ec] = std::from_chars(part.data(), part.data() + part.size(), c[k]);
        if (ec != std::errc() || p != part.data() + part.size() || !(c[k] >= 0.0f && c[k] <= 1.0f)) {
            return std::nullopt;
        }
        pos = end + 1;
    }
    return c;
}

// r.IBL.Environment -> EnvironmentDesc::source: "builtin", a path (has a directory part or an extension), or a name
// under <assetDir>/environments/<name>.hdr (scripts/fetch_assets.py --only environments).
std::string environmentSource(const std::string& value, const std::filesystem::path& assetDir) {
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
renderer::ibl::Params iblParams() {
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

} // namespace

struct Renderer::Impl {
    RendererDesc desc;
    std::unique_ptr<IDevice> dev;
    Settings settings;
    CVar* background = nullptr;
    CVar* backgroundColor = nullptr;
    std::vector<std::string> referenceLog; // applyReferenceMode lines of this renderer (also logged)
    uint32_t width = 1, height = 1;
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
#if defined(_WIN32)
    std::unique_ptr<ui::ImGuiRenderer> ui;
#endif
    bool uiOpen = false;
    bool finished = false; // finish() released the GPU objects

    struct Asset {
        AssetInfo info;
        std::unique_ptr<asset::ModelData> model; // null for a built-in scene
        std::string builtin;
        renderer::AssetUsage usage; // plan F5 Task 3: the capability resolver's asset use (glTF assets)
        std::shared_ptr<const interactivity::Graph> graph; // plan F16 Task 6; null: usage.graphOff says why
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
    uint32_t nextSession = 1; // plan F16 Task 6: marks the refs of one run of a graph
    FrameStats stats;  // plan F4 Task 7: the last renderFrame
    uint64_t cvarListener = 0; // plan F5 Task 3: marks the glTF scenes dirty on a RequiresPipelineRebuild change

    bool windowed() const { return desc.window.handle != nullptr; }

    // Reference mode first (it may change the cvars below), then the scene's environment.
    renderer::EnvironmentDesc environmentDesc() {
        for (std::string& line : renderer::applyReferenceMode()) {
            referenceLog.push_back(std::move(line));
        }
        renderer::EnvironmentDesc e;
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
    double targetAspect() const { return double(width) / double(height); }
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
        scenes.clear();
#if defined(_WIN32)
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
        if (it == scenes.end() || !it->second.model) {
            return renderer::resolveCapabilities(renderer::ResolveInput{dev->caps()});
        }
        const std::vector<renderer::DeformPlan> plans = it->second.model->deformPlans();
        renderer::ResolveInput in{dev->caps(), &assets.at(it->second.asset).usage, plans};
        in.sceneAnisotropy = it->second.model->samplerAnisotropy();
        in.activeVariant = it->second.variant; // plan F6 Task 8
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
            if (auto r = (*mr)->resize(width, height); !r) {
                return std::unexpected(r.error());
            }
            s.model = std::move(*mr);
            ++rebuilt;
            ENG_LOG_INFO("{}: pipeline rebuild (RequiresPipelineRebuild cvar or material variant changed)", a.info.source);
            for (const std::string& line : featureLines(id)) {
                ENG_LOG_INFO("{}: {}", a.info.source, line);
            }
        }
        return rebuilt;
    }

    Result<void> recordScene(ICommandList& cmd, TextureHandle color, Format f) {
        auto it = scenes.find(active);
        if (it == scenes.end()) {
            // No scene: the background colour only.
            RenderPassDesc rp;
            ColorAttachment ca;
            ca.texture = color;
            clearValue(f, ca.clear);
            rp.colors.push_back(ca);
            cmd.beginRenderPass(rp);
            cmd.endRenderPass();
            return {};
        }
        SceneEntry& s = it->second;
        if (s.builtin) {
            s.builtin->setTime(static_cast<float>(time));
            return s.builtin->record(cmd, color);
        }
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
        fp.aspect = camera.aspectRatio > 0.0f ? camera.aspectRatio : float(width) / float(height);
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
        fp.rotationDeg = rc.rotation->getFloat();
        fp.backgroundBlur = rc.backgroundBlur->getFloat();
        fp.tonemap = static_cast<uint32_t>(renderer::tonemapFromCVar());
        fp.znear = camera.znear;
        // An infinite far plane: the shadow cascades get the fit camera's near / far ratio (MaxNearFarRatio 10000).
        fp.zfar = camera.zfar > 0.0f ? camera.zfar : camera.znear * 10000.0f;
        fp.lighting = renderer::effectiveLighting();
        clearValue(f, fp.clear);
        Result<void> r = s.model->record(cmd, color, fp);
        stats.pipelineCount = s.model->pipelineCount(); // plan F5 Task 3
        stats.shadowTiles = s.model->lastShadowTiles(); // plan F5 Task 5
        stats.shadowTilesDrawn = s.model->lastShadowTilesDrawn();
        stats.shadowDraws = s.model->lastShadowDraws();
        stats.transmissionMs = s.model->lastTransmissionMs(); // plan F6 Task 7
        return r;
    }
};

Renderer::Renderer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Renderer::~Renderer() = default;

Result<std::unique_ptr<Renderer>> Renderer::create(const RendererDesc& desc) {
    auto impl = std::make_unique<Impl>();
    impl->desc = desc;
    impl->width = std::max(1u, desc.width);
    impl->height = std::max(1u, desc.height);
    // Renderer cvars (RenderSettings.h: r.ReferenceMode, r.IBL.*, r.Exposure, r.Tonemap, r.Background*).
    const renderer::RenderCVars& rc = renderer::renderCVars();
    impl->background = rc.background;
    impl->backgroundColor = rc.backgroundColor;
    (void)asset::loadOptionsFromCVars(); // registers r.Asset.* so hosts can set them before loading
    (void)interactivity::limitsFromCVars(); // plan F16 Task 6: the same for r.Interactivity.*
    (void)interactivity::runtimeLimitsFromCVars();
    DeviceDesc dd;
    dd.backend = desc.backend;
    dd.validation = desc.validation;
    dd.warp = desc.warp;
    dd.adapterIndex = desc.adapterIndex;
    dd.d3d11FeatureLevelCap = desc.d3d11FeatureLevelCap;
    auto dev = createDevice(dd);
    if (!dev) {
        return std::unexpected(dev.error());
    }
    impl->dev = std::move(*dev);
    // Plan F4 Task 1 (spec K-E): a T0 device defaults r.Lighting.MaxLights to its light-loop limit (8) at
    // CVarSource::PlatformIni, so it outranks the sg.LightingQuality row (Scalability) while a user ini / command-line
    // / Code / Console value still wins (set only when nothing above PlatformIni set it: no rejection warning). Values
    // above 8 still clamp to 8 in the T0 light loop with a warning (Passes.cpp).
    if (impl->dev->caps().tier == 0 && rc.maxLights->source() <= CVarSource::PlatformIni) {
        (void)rc.maxLights->set(int32_t(renderer::kMaxLightsT0), CVarSource::PlatformIni);
    }
    if (impl->windowed()) {
        SwapchainDesc sd;
        sd.nativeWindow = desc.window.handle;
        sd.width = desc.width;
        sd.height = desc.height;
        sd.format = impl->swapchainFormat;
        sd.vsync = desc.vsync;
        auto sc = impl->dev->createSwapchain(sd);
        if (!sc) {
            return std::unexpected(sc.error());
        }
        impl->swapchain = *sc;
#if defined(_WIN32)
        if (desc.debugUi) {
            auto ui = ui::ImGuiRenderer::create(*impl->dev, desc.shaderDir, impl->swapchainFormat);
            if (!ui) {
                return std::unexpected(ui.error());
            }
            impl->ui = std::move(*ui);
        }
#endif
    }
    // Plan F5 Task 2: an ini cvar still unregistered now names nothing (logged once per name and origin), and from
    // here on a RequiresRestart cvar keeps its start value (CVar::pendingValue).
    {
        static std::set<std::string> logged;
        for (const std::string& d : CVarRegistry::get().deferredNames()) {
            if (logged.insert(d).second) {
                ENG_LOG_WARN("ini: unknown cvar {}", d);
            }
        }
    }
    // Plan F5 Task 3: a RequiresPipelineRebuild cvar (r.Deform.ForceCpu, r.Skin.T0MaxJoints, r.Morph.T0MaxTargets)
    // marks every glTF scene for a rebuild at the next renderFrame (the listener is removed in ~Impl).
    {
        Impl* p = impl.get();
        impl->cvarListener = CVarRegistry::get().onChanged([p](const CVar& c) {
            if (hasFlag(c.flags(), CVarFlags::RequiresPipelineRebuild)) {
                for (auto& [id, s] : p->scenes) {
                    s.dirty = s.dirty || s.model != nullptr;
                }
            }
        });
    }
    CVarRegistry::get().markStarted();
    return std::unique_ptr<Renderer>(new Renderer(std::move(impl)));
}

std::span<const Backend> Renderer::compiledBackends() {
    return rhi::compiledBackends();
}

std::span<const std::string_view> Renderer::builtinScenes() {
    return scenes::sceneNames();
}

Result<AssetHandle> Renderer::loadAsset(const std::filesystem::path& path) {
    Impl& m = *impl_;
    Impl::Asset a;
    const std::string src = u8(path);
    a.info.source = src;
    if (src.rfind("builtin:", 0) == 0) {
        const auto names = scenes::sceneNames();
        if (std::find(names.begin(), names.end(), std::string_view(src)) == names.end()) {
            return std::unexpected(Error{2, "unknown scene " + src});
        }
        a.builtin = src;
        a.info.builtin = true;
        a.info.sceneCount = 1;
    } else {
        std::vector<asset::Diagnostic> diags;
        auto model = asset::loadGltf(path, asset::loadOptionsFromCVars(), &diags);
        for (const asset::Diagnostic& d : diags) {
            a.info.messages.push_back((d.level == asset::Diagnostic::Warning ? "[warning] " : "[info] ") + d.message);
            if (d.level == asset::Diagnostic::Warning) {
                ENG_LOG_WARN("{}: {}", src, d.message);
            }
        }
        if (!model) {
            return std::unexpected(model.error());
        }
        a.info.sceneCount = static_cast<uint32_t>(model->scenes.size());
        a.info.defaultScene = model->defaultScene;
        a.info.extensionsUsed = model->extensionsUsed;
        a.info.materialVariants = model->variants; // plan F6 Task 8
        for (const std::string& name : model->extensionsUsed) {
            const asset::ExtensionInfo e = asset::extensionInfo(name);
            ExtensionStatus st;
            st.name = name;
            st.loaded = e.status == asset::ExtensionInfo::Status::Supported;
            st.note = e.status == asset::ExtensionInfo::Status::Supported ? std::string(e.purpose)
                      : e.status == asset::ExtensionInfo::Status::LaterPhase
                          ? std::format("{}, supported from {}", e.purpose, e.phase)
                          : std::string("unknown extension, ignored");
            a.info.extensions.push_back(std::move(st));
        }
        a.model = std::make_unique<asset::ModelData>(std::move(*model));
        a.usage = renderer::assetUsage(*a.model); // plan F5 Task 3: once per asset
        // Plan F16 Task 6: the behaviour graph, parsed once per asset.
        if (!a.model->interactivityProblem.empty()) { // a loader warning already
            a.usage.graphOff = "invalid graph: " + a.model->interactivityProblem;
        } else if (a.model->interactivityJson.empty()) {
            a.usage.graphOff = "the asset has no behaviour graph";
        } else if (!interactivity::enabledFromCVars()) {
            a.usage.graphOff = "r.Interactivity.Enable was 0 when the asset was loaded";
        } else {
            interactivity::ParseResult parsed = interactivity::parseInteractivityWithCVars(a.model->interactivityJson);
            a.graph = std::move(parsed.graph);
            if (!a.graph) {
                a.usage.graphOff = "invalid graph: " + parsed.problems.front();
                for (const std::string& problem : parsed.problems) {
                    a.info.messages.push_back("[warning] KHR_interactivity: " + problem);
                    ENG_LOG_WARN("{}: KHR_interactivity: {}", src, problem);
                }
            }
        }
    }
    const uint32_t id = m.nextAsset++;
    m.assets[id] = std::move(a);
    return AssetHandle{id};
}

Result<SceneHandle> Renderer::instantiate(AssetHandle handle, int sceneIndex) {
    Impl& m = *impl_;
    auto it = m.assets.find(handle.id);
    if (it == m.assets.end()) {
        return std::unexpected(Error{2, std::format("instantiate: unknown asset {}", handle.id)});
    }
    Impl::Asset& a = it->second;
    Impl::SceneEntry s;
    s.asset = handle.id;
    s.format = m.formatFor(a);
    if (!a.builtin.empty()) {
        scenes::SceneDesc sd;
        sd.shaderDir = m.desc.shaderDir;
        sd.assetDir = m.desc.assetDir;
        sd.colorFormat = s.format;
        sd.width = m.width;
        sd.height = m.height;
        auto b = scenes::createScene(*m.dev, a.builtin, sd);
        if (!b) {
            return std::unexpected(b.error());
        }
        s.builtin = std::move(*b);
    } else {
        auto inst = scene::instantiate(*a.model, sceneIndex);
        if (!inst) {
            return std::unexpected(inst.error());
        }
        s.instance = std::make_unique<scene::SceneInstance>(std::move(*inst));
        if (a.graph) { // plan F16 Task 6: no animation plays by itself
            s.writes = interactivity::writeSet(*a.graph, *a.model);
            scene::updatePose(*a.model, scene::restPose(*a.model), *s.instance);
        }
        // IBL and pipelines are made here, on the first glTF scene, not at Renderer::create (a run with only
        // built-in scenes does the same GPU work as before the facade).
        std::vector<asset::Diagnostic> diags;
        const renderer::EnvironmentDesc env = m.environmentDesc();
        auto mr = renderer::ModelRenderer::create(*m.dev, m.desc.shaderDir, s.format, *a.model, *s.instance, env, diags, -1,
                                                  s.writeSet());
        for (const asset::Diagnostic& d : diags) {
            a.info.messages.push_back((d.level == asset::Diagnostic::Warning ? "[warning] " : "[info] ") + d.message);
            if (d.level == asset::Diagnostic::Warning) {
                ENG_LOG_WARN("{}: {}", a.info.source, d.message);
            }
        }
        if (!mr) {
            return std::unexpected(mr.error());
        }
        s.model = std::move(*mr);
        if (auto r = s.model->resize(m.width, m.height); !r) {
            return std::unexpected(r.error());
        }
    }
    const uint32_t id = m.nextScene++;
    m.scenes[id] = std::move(s);
    m.makeActive(id);
    if (m.scenes[id].model) { // plan F4 Task 4 / F5 Task 3: the rows the scene uses, logged as info lines
        for (const std::string& line : m.featureLines(id)) {
            a.info.messages.push_back("[info] " + line);
        }
    }
    return SceneHandle{id};
}

void Renderer::setActiveScene(SceneHandle scene) {
    if (impl_->scenes.count(scene.id)) {
        impl_->makeActive(scene.id);
    }
}

Camera Renderer::fitCamera(SceneHandle handle, float aspect) const {
    Camera c;
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.instance) {
        return c;
    }
    const scene::FitCamera f = scene::fitCamera(*it->second.instance, aspect);
    c.position = f.position;
    c.target = f.target;
    c.up = f.up;
    c.yfov = f.yfov;
    c.znear = f.znear;
    c.zfar = f.zfar;
    return c;
}

void Renderer::setCamera(const Camera& camera) {
    impl_->camera = camera;
}

void Renderer::setTime(double seconds) {
    if (!std::isfinite(seconds)) {
        ENG_LOG_WARN("setTime: non-finite time ignored (the time stays {} s)", impl_->time);
        return;
    }
    impl_->time = seconds;
}

std::vector<AnimationInfo> Renderer::animations(SceneHandle handle) const {
    std::vector<AnimationInfo> out;
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return out;
    }
    const asset::ModelData& model = *impl_->assets.at(it->second.asset).model;
    const scene::ChannelTargets& targets = it->second.model->channelTargets();
    for (size_t ai = 0; ai < model.animations.size(); ++ai) {
        const asset::Animation& a = model.animations[ai];
        AnimationInfo i;
        i.name = a.name;
        i.duration = scene::animationDuration(a);
        i.channels = static_cast<uint32_t>(a.channels.size());
        for (const scene::PointerTarget& t : targets[ai]) {
            // scene::applyAnimations skips the channels channelTarget does not resolve (plan F4 Task 5): no target node
            // and Unsupported pointers (resolved once per asset; plan F6 Task 9: no Off kind any more).
            if (t.kind == scene::PointerTarget::Kind::Unsupported) {
                ++i.ignoredChannels;
            }
        }
        out.push_back(std::move(i));
    }
    return out;
}

Result<void> Renderer::setActiveAnimations(SceneHandle handle, std::span<const uint32_t> indices) {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return std::unexpected(Error{2, std::format("setActiveAnimations: scene {} is not a glTF scene", handle.id)});
    }
    if (it->second.session) { // plan F16 Task 6: the graph is the only owner of the pose
        return std::unexpected(Error{2, "setActiveAnimations: the behaviour graph of the scene runs"});
    }
    const size_t count = impl_->assets.at(it->second.asset).model->animations.size();
    for (const uint32_t i : indices) {
        if (i >= count) {
            return std::unexpected(
                Error{2, std::format("setActiveAnimations: animation {} does not exist ({} animations)", i, count)});
        }
    }
    it->second.model->setActiveAnimations(std::vector<uint32_t>(indices.begin(), indices.end()));
    return {};
}

std::vector<uint32_t> Renderer::activeAnimations(SceneHandle handle) const {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return {};
    }
    return it->second.model->activeAnimations();
}

uint32_t Renderer::sceneCameraCount(SceneHandle handle) const {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return 0;
    }
    return static_cast<uint32_t>(impl_->assets.at(it->second.asset).model->cameras.size());
}

Result<Camera> Renderer::sceneCamera(SceneHandle handle, uint32_t index) const {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return std::unexpected(Error{2, std::format("sceneCamera: scene {} is not a glTF scene", handle.id)});
    }
    const asset::ModelData& model = *impl_->assets.at(it->second.asset).model;
    if (index >= model.cameras.size()) {
        return std::unexpected(
            Error{2, std::format("sceneCamera: camera {} does not exist ({} cameras)", index, model.cameras.size())});
    }
    // gltfCamera.initGl: the camera's node is the first node that references it.
    int node = -1;
    for (size_t n = 0; n < model.nodes.size() && node < 0; ++n) {
        if (model.nodes[n].camera == static_cast<int>(index)) {
            node = static_cast<int>(n);
        }
    }
    if (node < 0) {
        return std::unexpected(Error{2, std::format("sceneCamera: camera {} is not used by any node", index)});
    }
    // The pose at the current time (the scene's own pose changes only inside renderFrame).
    const scene::Pose pose = it->second.model->poseAt(impl_->time, renderer::renderCVars().animationLoop->getBool());
    const scene::Mat4 w = scene::worldMatrices(pose.nodes)[static_cast<size_t>(node)];
    // gltfCamera.getPosition / getLookDirection: the world translation; the world rotation applied to (0, 0, -1)
    // (= -column 2 without the scale); up = the rotated +Y (column 1).
    const scene::Vec3 pos{w.at(0, 3), w.at(1, 3), w.at(2, 3)};
    scene::Vec3 fwd = scene::normalize({-w.at(0, 2), -w.at(1, 2), -w.at(2, 2)});
    scene::Vec3 up = scene::normalize({w.at(0, 1), w.at(1, 1), w.at(2, 1)});
    if (!(scene::dot(fwd, fwd) > 0.0f)) {
        fwd = {0.0f, 0.0f, -1.0f};
    }
    if (!(scene::dot(up, up) > 0.0f)) {
        up = {0.0f, 1.0f, 0.0f};
    }
    const asset::Camera& c = pose.cameras[index];
    Camera out;
    out.position = pos;
    out.target = {pos[0] + fwd[0], pos[1] + fwd[1], pos[2] + fwd[2]};
    out.up = up;
    out.znear = c.znear;
    out.zfar = c.zfar;
    if (c.type == asset::Camera::Type::Orthographic) {
        out.projection = Camera::Projection::Orthographic;
        out.xmag = c.xmag;
        out.ymag = c.ymag;
    } else {
        out.projection = Camera::Projection::Perspective;
        out.yfov = c.yfov;
        out.aspectRatio = c.aspectRatio;
    }
    return out;
}

// --- animation layers (plan F4 Task 7) -------------------------------------------------------------------------------

std::vector<NodeInfo> Renderer::nodes(SceneHandle handle) const {
    std::vector<NodeInfo> out;
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return out;
    }
    const asset::ModelData& model = *impl_->assets.at(it->second.asset).model;
    out.reserve(model.nodes.size());
    for (const asset::Node& n : model.nodes) {
        // The rest values of KHR_node_visibility (plan F6 Task 3), _hoverability and _selectability (plan F16 Task 6).
        out.push_back(NodeInfo{n.name, n.parent, n.visible, n.hoverable, n.selectable});
    }
    return out;
}

Result<uint32_t> Renderer::findNode(SceneHandle handle, std::string_view name) const {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return std::unexpected(Error{2, std::format("findNode: scene {} is not a glTF scene", handle.id)});
    }
    const asset::ModelData& model = *impl_->assets.at(it->second.asset).model;
    for (size_t n = 0; n < model.nodes.size(); ++n) {
        if (model.nodes[n].name == name) {
            return static_cast<uint32_t>(n);
        }
    }
    return std::unexpected(Error{2, std::format("findNode: no node named '{}'", name)});
}

Result<void> Renderer::setAnimationLayers(SceneHandle handle, std::span<const AnimationLayer> layers) {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return std::unexpected(Error{2, std::format("setAnimationLayers: scene {} is not a glTF scene", handle.id)});
    }
    if (it->second.session) { // plan F16 Task 6
        return std::unexpected(Error{2, "setAnimationLayers: the behaviour graph of the scene runs"});
    }
    Impl::SceneEntry& s = it->second;
    const asset::ModelData& model = *impl_->assets.at(s.asset).model;
    for (size_t i = 0; i < layers.size(); ++i) {
        const AnimationLayer& l = layers[i];
        if (l.animation >= model.animations.size()) {
            return std::unexpected(Error{2, std::format("setAnimationLayers: layer {}: animation {} does not exist ({} "
                                                        "animations)",
                                                        i, l.animation, model.animations.size())});
        }
        for (const auto* list : {&l.maskRoots, &l.maskExclude}) {
            for (const uint32_t n : *list) {
                if (n >= model.nodes.size()) {
                    return std::unexpected(Error{2, std::format("setAnimationLayers: layer {}: node {} does not exist "
                                                                "({} nodes)",
                                                                i, n, model.nodes.size())});
                }
            }
        }
        if (!std::isfinite(l.time)) {
            return std::unexpected(Error{2, std::format("setAnimationLayers: layer {}: time must be finite", i)});
        }
        if (!(l.weight >= 0.0f && l.weight <= 1.0f)) {
            return std::unexpected(Error{2, std::format("setAnimationLayers: layer {}: weight must be in [0, 1]", i)});
        }
    }
    // The masks are resolved once per call; a layer whose roots / excludes equal the previous call's layer at the same
    // index keeps its resolved mask (a host advancing the layer times every frame does not rebuild them).
    const std::vector<scene::ResolvedLayer>& previous = s.model->layers();
    std::vector<scene::ResolvedLayer> resolved;
    resolved.reserve(layers.size());
    for (size_t i = 0; i < layers.size(); ++i) {
        const AnimationLayer& l = layers[i];
        if (i < s.layers.size() && i < previous.size() && s.layers[i].maskRoots == l.maskRoots &&
            s.layers[i].maskExclude == l.maskExclude) {
            scene::ResolvedLayer r = previous[i];
            r.animation = l.animation;
            r.time = l.time;
            r.loop = l.loop;
            r.weight = l.weight;
            resolved.push_back(std::move(r));
        } else {
            resolved.push_back(scene::resolveLayer(model, l.animation, l.time, l.loop, l.weight, l.maskRoots,
                                                   l.maskExclude));
        }
    }
    s.layers.assign(layers.begin(), layers.end());
    s.model->setLayers(std::move(resolved));
    return {};
}

std::vector<AnimationLayer> Renderer::animationLayers(SceneHandle handle) const {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return {};
    }
    return it->second.layers;
}

FrameStats Renderer::frameStats() const {
    return impl_->stats;
}

std::vector<FeatureStatus> Renderer::capabilityTable(SceneHandle handle) const {
    return impl_->resolve(handle.id);
}

std::vector<std::string> Renderer::materialVariants(SceneHandle handle) const {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return {};
    }
    return impl_->assets.at(it->second.asset).model->variants;
}

// Plan F6 Task 8: the selection is applied by the F5 rebuild path (rebuildDirty passes SceneEntry::variant to
// ModelRenderer::create; adoptState keeps the active set, layers and lights), so the keys, material groups, draw lists
// and shadow casters of the new materials are built exactly as for a scene instantiated with them.
Result<void> Renderer::setMaterialVariant(SceneHandle handle, int variant) {
    auto it = impl_->scenes.find(handle.id);
    const size_t count = it == impl_->scenes.end() || !it->second.model
                             ? 0
                             : impl_->assets.at(it->second.asset).model->variants.size();
    if (variant < -1 || (variant >= 0 && static_cast<size_t>(variant) >= count)) {
        return std::unexpected(Error{2, std::format("no material variant {} (scene has {})", variant, count)});
    }
    if (it == impl_->scenes.end() || !it->second.model) {
        return {}; // -1 on a scene without variants (a built-in or unknown handle): nothing to select
    }
    Impl::SceneEntry& s = it->second;
    if (s.variant != variant) {
        s.variant = variant;
        s.dirty = true; // rebuilt at the next renderFrame
    }
    return {};
}

int Renderer::materialVariant(SceneHandle handle) const {
    auto it = impl_->scenes.find(handle.id);
    return it == impl_->scenes.end() ? -1 : it->second.variant;
}

// Plan F5 Task 6: the auto-detect benchmark. A private builtin:pbr-spheres scene and its own RGBA8 target (the host's
// scenes, active scene, camera, time, target and size are not touched), 10 warm-up + 30 timed frames, each
// beginFrame + record + submitAndWait (scenes::renderFrameInto); the timed value is submit -> fence (as
// FrameStats::gpuWaitMs), the median of the timed frames (settings::benchmarkMs; F5 Task 6 review: the mean of ~0.15 ms
// frames moved a level with one 3 ms hiccup).
Result<AutoDetectResult> Renderer::autoDetectScalability() {
    Impl& m = *impl_;
    if (m.finished) {
        return std::unexpected(Error{2, "autoDetectScalability after finish()"});
    }
    constexpr uint32_t kW = 1920, kH = 1080;
    constexpr int kWarmup = 10, kTimed = 30;
    scenes::SceneDesc sd;
    sd.shaderDir = m.desc.shaderDir;
    sd.assetDir = m.desc.assetDir;
    sd.colorFormat = Format::RGBA8_UNORM;
    sd.width = kW;
    sd.height = kH;
    auto scene = scenes::createScene(*m.dev, scenes::kPbrSpheres, sd);
    if (!scene) {
        return std::unexpected(scene.error());
    }
    TextureDesc td;
    td.width = kW;
    td.height = kH;
    td.format = Format::RGBA8_UNORM;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    td.debugName = "autodetect benchmark target";
    auto target = m.dev->createTexture(td);
    if (!target) {
        return std::unexpected(target.error());
    }
    std::vector<double> gpuMs;
    double frameMs = 0.0;
    gpuMs.reserve(kTimed);
    Result<void> status; // ok until a frame fails
    for (int i = 0; i < kWarmup + kTimed && status; ++i) {
        const auto t0 = std::chrono::steady_clock::now();
        ICommandList& cmd = m.dev->beginFrame();
        const TextureBarrier toRt{*target, i == 0 ? ResourceState::Undefined : ResourceState::CopySrc,
                                  ResourceState::RenderTarget};
        cmd.barrier({&toRt, 1});
        Result<void> rec = (*scene)->record(cmd, *target);
        const TextureBarrier toCopy{*target, ResourceState::RenderTarget, ResourceState::CopySrc};
        cmd.barrier({&toCopy, 1});
        const auto t1 = std::chrono::steady_clock::now();
        Result<void> sub = m.dev->submitAndWait();
        if (i >= kWarmup) {
            gpuMs.push_back(msSince(t1));
            frameMs += msSince(t0);
        }
        status = !rec ? rec : sub;
    }
    (void)m.dev->submitAndWait();
    m.dev->destroy(*target);
    scene->reset();
    if (auto r = m.dev->submitAndWait(); !r && status) { // runs the deferred destruction
        status = r;
    }
    if (!status) {
        return std::unexpected(status.error());
    }
    AutoDetectInput in;
    in.tier = m.dev->caps().tier;
    in.software = m.dev->caps().software;
    in.gpuMsPerFrame = settings::benchmarkMs(gpuMs);
    AutoDetectResult res = settings::suggestLevel(in);
    ENG_LOG_INFO("autodetect: builtin:pbr-spheres {}x{}, {} timed frames: gpu_ms {:.4f} (median; mean frame_ms {:.4f}) -> level {} ({})",
                 kW, kH, kTimed, in.gpuMsPerFrame, frameMs / kTimed, res.level, res.reason);
    return res;
}

Result<Mat4> Renderer::nodeWorldMatrix(SceneHandle handle, uint32_t node) const {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model || !it->second.instance) {
        return std::unexpected(Error{2, std::format("nodeWorldMatrix: scene {} is not a glTF scene", handle.id)});
    }
    const std::vector<scene::Mat4>& world = it->second.instance->world; // the pose of the last update (renderFrame)
    if (node >= world.size()) {
        return std::unexpected(
            Error{2, std::format("nodeWorldMatrix: node {} does not exist ({} nodes)", node, world.size())});
    }
    return world[node].m;
}

Result<void> Renderer::renderFrame() {
    Impl& m = *impl_;
    if (m.finished) {
        return std::unexpected(Error{2, "renderFrame after finish()"});
    }
    m.stats = {};
    const auto frameStart = std::chrono::steady_clock::now(); // plan F5 Task 5: FrameStats::cpuRecordMs
    // Plan F5 Task 3: scenes marked by a RequiresPipelineRebuild cvar are rebuilt before the frame.
    auto rebuilt = m.rebuildDirty();
    if (!rebuilt) {
        return std::unexpected(rebuilt.error());
    }
    m.stats.sceneRebuilds = *rebuilt;
    Format f = m.windowed() ? m.swapchainFormat : Format::RGBA8_UNORM;
    if (auto it = m.scenes.find(m.active); it != m.scenes.end()) {
        f = it->second.format;
        if (it->second.model) {
            // Reference mode / r.IBL.* changes since the last frame: rebuilt outside the frame.
            if (auto r = it->second.model->setEnvironment(m.environmentDesc()); !r) {
                return r;
            }
        }
    }
    if (!m.windowed()) {
        if (auto r = m.ensureTarget(f); !r) {
            return r;
        }
        CountingCommandList cmd(m.dev->beginFrame());
        const TextureBarrier toRt{m.target, m.targetState, ResourceState::RenderTarget};
        cmd.barrier({&toRt, 1});
        Result<void> rec = m.recordScene(cmd, m.target, f);
        const TextureBarrier toCopy{m.target, ResourceState::RenderTarget, ResourceState::CopySrc};
        cmd.barrier({&toCopy, 1});
        m.targetState = ResourceState::CopySrc;
        m.stats.drawCalls = cmd.draws();
        m.stats.cpuRecordMs = msSince(frameStart);
        const auto submitStart = std::chrono::steady_clock::now();
        Result<void> sub = m.dev->submitAndWait();
        m.stats.gpuWaitMs = msSince(submitStart);
        if (!rec) {
            return rec;
        }
        if (!sub) {
            return sub;
        }
        m.rendered = true;
        return {};
    }
    // Window.
    CountingCommandList cmd(m.dev->beginFrame());
    auto bb = m.dev->acquireNextImage(m.swapchain);
    if (!bb) {
        (void)m.dev->present(m.swapchain);
        return std::unexpected(bb.error());
    }
    if (!*bb) { // nothing to draw (zero size / swapchain being rebuilt)
#if defined(_WIN32)
        if (m.uiOpen) {
            ImGui::EndFrame();
            m.uiOpen = false;
        }
#endif
        return m.dev->present(m.swapchain);
    }
    const TextureBarrier toTarget{*bb, ResourceState::Undefined, ResourceState::RenderTarget};
    cmd.barrier({&toTarget, 1});
    Result<void> rec = m.recordScene(cmd, *bb, f);
#if defined(_WIN32)
    if (m.uiOpen) {
        if (rec) {
            rec = m.ui->render(cmd, *bb, m.width, m.height);
        } else {
            ImGui::EndFrame();
        }
        m.uiOpen = false;
    }
#endif
    Result<void> pres;
    m.stats.drawCalls = cmd.draws();
    m.stats.cpuRecordMs = msSince(frameStart);
    const auto submitStart = std::chrono::steady_clock::now(); // FrameStats::gpuWaitMs: until present returned
    if (rec && m.captureNext) {
        m.captureNext = false;
        const TextureBarrier toCopy{*bb, ResourceState::RenderTarget, ResourceState::CopySrc};
        cmd.barrier({&toCopy, 1});
        pres = m.dev->submitAndWait();
        if (pres) {
            auto img = m.dev->readback(*bb);
            if (!img) {
                pres = std::unexpected(img.error());
            } else {
                m.captured = Image{img->width, img->height, std::move(img->rgba8)};
            }
        }
        ICommandList& cmd2 = m.dev->beginFrame();
        (void)m.dev->acquireNextImage(m.swapchain); // the same, still acquired image
        const TextureBarrier toPresent{*bb, ResourceState::CopySrc, ResourceState::Present};
        cmd2.barrier({&toPresent, 1});
        const Result<void> p2 = m.dev->present(m.swapchain);
        if (pres) {
            pres = p2;
        }
    } else {
        const TextureBarrier toPresent{*bb, ResourceState::RenderTarget, ResourceState::Present};
        cmd.barrier({&toPresent, 1});
        pres = m.dev->present(m.swapchain);
    }
    m.stats.gpuWaitMs = msSince(submitStart);
    if (!rec) {
        return rec;
    }
    return pres;
}

Result<Image> Renderer::readback() {
    Impl& m = *impl_;
    if (m.windowed()) {
        if (!m.captured) {
            return std::unexpected(Error{2, "readback: no captured frame (requestCapture before renderFrame)"});
        }
        Image out = std::move(*m.captured);
        m.captured.reset();
        return out;
    }
    if (!m.rendered || !m.target) {
        return std::unexpected(Error{2, "readback: no frame rendered"});
    }
    auto img = m.dev->readback(m.target);
    if (!img) {
        return std::unexpected(img.error());
    }
    return Image{img->width, img->height, std::move(img->rgba8)};
}

Settings& Renderer::settings() {
    return impl_->settings;
}

void Renderer::resize(uint32_t width, uint32_t height) {
    Impl& m = *impl_;
    width = std::max(1u, width);
    height = std::max(1u, height);
    if (width == m.width && height == m.height) {
        return;
    }
    m.width = width;
    m.height = height;
    if (m.windowed()) {
        if (auto r = m.dev->resizeSwapchain(m.swapchain, width, height); !r) {
            ENG_LOG_ERROR("resize: {}", r.error().message);
        }
    } else if (m.target) {
        (void)m.dev->submitAndWait();
        m.dev->destroy(m.target);
        m.target = {};
        m.rendered = false;
    }
    for (auto& [id, s] : m.scenes) {
        Result<void> r = s.builtin ? s.builtin->resize(width, height) : s.model->resize(width, height);
        if (!r) {
            ENG_LOG_ERROR("resize: {}", r.error().message);
        }
    }
}

const DeviceCaps& Renderer::caps() const {
    return impl_->dev->caps();
}

const AssetInfo* Renderer::assetInfo(AssetHandle asset) const {
    auto it = impl_->assets.find(asset.id);
    return it == impl_->assets.end() ? nullptr : &it->second.info;
}

SceneInfo Renderer::sceneInfo(SceneHandle handle) const {
    SceneInfo info;
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.instance) {
        return info;
    }
    const scene::SceneInstance& s = *it->second.instance;
    const asset::ModelData& model = *impl_->assets.at(it->second.asset).model;
    for (const scene::DrawNode& d : s.draws) {
        info.drawCount += static_cast<uint32_t>(model.meshes[d.mesh].primitives.size());
    }
    info.extentsValid = s.extentsValid;
    info.extentMin = s.extentMin;
    info.extentMax = s.extentMax;
    info.permutations = it->second.model->permutationNames(); // plan F5 Task 4
    for (FeatureStatus& f : impl_->resolve(handle.id)) { // plan F4 Task 4 / F5 Task 3: the rows the scene uses
        if (f.used) {
            info.features.push_back(std::move(f));
        }
    }
    return info;
}

void Renderer::destroyScene(SceneHandle handle) {
    Impl& m = *impl_;
    auto it = m.scenes.find(handle.id);
    if (it == m.scenes.end()) {
        return;
    }
    (void)m.dev->submitAndWait(); // frames in flight may still use its buffers / groups
    m.scenes.erase(it);
    if (m.active == handle.id) {
        m.active = 0;
    }
}

void Renderer::releaseAsset(AssetHandle handle) {
    Impl& m = *impl_;
    if (!m.assets.count(handle.id)) {
        return;
    }
    std::vector<uint32_t> owned;
    for (const auto& [id, s] : m.scenes) {
        if (s.asset == handle.id) {
            owned.push_back(id);
        }
    }
    for (const uint32_t id : owned) {
        destroyScene(SceneHandle{id});
    }
    m.assets.erase(handle.id);
}

std::vector<LightInfo> Renderer::lights(SceneHandle handle) const {
    std::vector<LightInfo> out;
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return out;
    }
    for (const renderer::SceneLight& l : it->second.model->lights()) {
        LightInfo i;
        i.name = l.name;
        i.type = l.type == asset::Light::Type::Directional ? LightType::Directional
                 : l.type == asset::Light::Type::Spot      ? LightType::Spot
                                                           : LightType::Point;
        i.color = l.color;
        i.intensity = l.intensity;
        i.range = l.range > 0.0f ? l.range : 0.0f;
        i.innerConeAngle = l.innerConeAngle;
        i.outerConeAngle = l.outerConeAngle;
        i.position = l.position;
        i.direction = l.direction;
        i.enabled = l.enabled;
        i.fromAsset = l.fromAsset;
        out.push_back(std::move(i));
    }
    return out;
}

bool Renderer::setLightEnabled(SceneHandle handle, uint32_t index, bool enabled) {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return false;
    }
    std::vector<renderer::SceneLight>& lights = it->second.model->lights();
    if (index >= lights.size()) {
        return false;
    }
    lights[index].enabled = enabled;
    return true;
}

Result<uint32_t> Renderer::addLight(SceneHandle handle, const LightInfo& light) {
    auto it = impl_->scenes.find(handle.id);
    if (it == impl_->scenes.end() || !it->second.model) {
        return std::unexpected(Error{2, std::format("addLight: scene {} is not a glTF scene", handle.id)});
    }
    const auto finite3 = [](const std::array<float, 3>& v) {
        return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
    };
    if (!finite3(light.color) || !finite3(light.position) || !finite3(light.direction) ||
        !std::isfinite(light.intensity) || !std::isfinite(light.range) || !std::isfinite(light.innerConeAngle) ||
        !std::isfinite(light.outerConeAngle)) {
        return std::unexpected(Error{2, "addLight: non-finite light value"});
    }
    renderer::SceneLight l;
    l.name = light.name;
    l.type = light.type == LightType::Directional ? asset::Light::Type::Directional
             : light.type == LightType::Spot      ? asset::Light::Type::Spot
                                                  : asset::Light::Type::Point;
    l.color = light.color;
    l.intensity = light.intensity;
    l.range = light.range > 0.0f ? light.range : -1.0f;
    l.innerConeAngle = light.innerConeAngle;
    l.outerConeAngle = light.outerConeAngle;
    l.position = light.position;
    const scene::Vec3 d = scene::normalize(light.direction);
    l.direction = (d[0] == 0.0f && d[1] == 0.0f && d[2] == 0.0f) ? scene::Vec3{0.0f, 0.0f, -1.0f} : d;
    l.enabled = light.enabled;
    l.fromAsset = false;
    std::vector<renderer::SceneLight>& lights = it->second.model->lights();
    lights.push_back(std::move(l));
    return static_cast<uint32_t>(lights.size() - 1);
}

uint32_t Renderer::validationErrorCount() const {
    return impl_->dev->validationErrorCount();
}

void Renderer::requestCapture() {
    impl_->captureNext = true;
}

Result<void> Renderer::setVsync(bool vsync) {
    if (!impl_->windowed()) {
        return {};
    }
    return impl_->dev->setSwapchainVsync(impl_->swapchain, vsync);
}

void Renderer::beginUi(float deltaSeconds, float dpiScale, std::span<const platform::InputEvent> events) {
#if defined(_WIN32)
    Impl& m = *impl_;
    if (!m.ui) {
        return;
    }
    if (m.uiOpen) {
        ImGui::EndFrame();
    }
    m.ui->newFrame(deltaSeconds, m.width, m.height, dpiScale, events);
    m.uiOpen = true;
#else
    (void)deltaSeconds;
    (void)dpiScale;
    (void)events;
#endif
}

// --- behaviour graphs (plan F16 Task 6) ------------------------------------------------------------------------------

bool Renderer::hasInteractivity(SceneHandle handle) const {
    const Impl::SceneEntry* s = impl_->gltfScene(handle);
    return s && impl_->assets.at(s->asset).graph;
}

Result<void> Renderer::startInteractivity(SceneHandle handle) {
    Impl& m = *impl_;
    Impl::SceneEntry* s = m.gltfScene(handle);
    if (!s) {
        return std::unexpected(Error{2, std::format("startInteractivity: scene {} is not a glTF scene", handle.id)});
    }
    const Impl::Asset& a = m.assets.at(s->asset);
    if (!a.graph) {
        return std::unexpected(Error{2, "startInteractivity: " + a.usage.graphOff});
    }
    if (!interactivity::enabledFromCVars()) {
        return std::unexpected(Error{2, "startInteractivity: r.Interactivity.Enable is 0"});
    }
    if (s->session) {
        return std::unexpected(Error{2, std::format("startInteractivity: the graph of scene {} runs already", handle.id)});
    }
    const interactivity::RuntimeLimits limits = interactivity::runtimeLimitsFromCVars();
    auto session = interactivity::Session::create(*a.model, s->instance->sceneIndex, a.graph, limits, m.nextSession++);
    if (!session) {
        return std::unexpected(session.error());
    }
    s->session = std::move(*session);
    s->session->runtime().setHoverReports(true); // hoveredNode()
    s->maxEvents = limits.maxEventsPerTick;
    Impl::showGraphPose(*s);
    return {};
}

void Renderer::stopInteractivity(SceneHandle handle) {
    if (Impl::SceneEntry* s = impl_->running(handle.id)) {
        s->model->setExternalPose(nullptr, 0);
        s->session.reset();
        s->events.clear();
        s->eventsDropped = false;
    }
}

Result<void> Renderer::tickInteractivity(double seconds) {
    Impl& m = *impl_;
    if (!std::isfinite(seconds)) {
        return std::unexpected(Error{2, "tickInteractivity: the time is not finite"});
    }
    if (!interactivity::enabledFromCVars()) {
        return {};
    }
    const interactivity::ActiveCamera camera = renderer::activeCamera(m.camera, m.targetAspect());
    std::vector<interactivity::Runtime*> runtimes;
    std::vector<std::vector<interactivity::CustomEvent>> sent;
    for (auto& [id, s] : m.scenes) {
        if (!s.session) {
            continue;
        }
        interactivity::Runtime& runtime = s.session->runtime();
        s.session->model().setActiveCamera(camera);
        runtime.tick(seconds);
        Impl::showGraphPose(s);
        runtimes.push_back(&runtime);
        sent.push_back(runtime.takeEvents());
        for (const interactivity::CustomEvent& e : sent.back()) {
            if (s.events.size() < s.maxEvents) {
                s.events.push_back(renderer::toFacade(e));
            } else {
                s.eventsDropped = true;
            }
        }
    }
    interactivity::forwardPublicEvents(runtimes, sent);
    return {};
}

void Renderer::setPointer(std::optional<PickRay> ray, int controller) {
    if (Impl::SceneEntry* s = impl_->running(impl_->active)) {
        s->session->runtime().setPointer(ray ? std::optional(interactivity::PointerRay{{ray->origin, ray->direction}, controller})
                                             : std::nullopt);
    }
}

void Renderer::select(const PickRay& ray, int controller) {
    if (Impl::SceneEntry* s = impl_->running(impl_->active)) {
        s->session->runtime().select({{ray.origin, ray.direction}, controller});
    }
}

PickRay Renderer::pixelRay(float x, float y) const {
    const Camera& camera = impl_->camera;
    // The view basis and projection of recordScene, in double precision.
    const interactivity::ActiveCamera c = renderer::activeCamera(camera, impl_->targetAspect());
    const double ndcX = 2.0 * x / impl_->width - 1.0, ndcY = 1.0 - 2.0 * y / impl_->height;
    std::array<double, 3> from{0.0, 0.0, 0.0}, to{0.0, 0.0, -1.0}; // in the camera's space
    if (c.orthographic) {
        from = {ndcX * c.xmag, ndcY * c.ymag, 0.0};
    } else {
        const double t = std::tan(c.yfov / 2.0);
        to = {ndcX * t * c.aspectRatio, ndcY * t, -1.0};
        const double length = std::sqrt(to[0] * to[0] + to[1] * to[1] + 1.0);
        for (double& v : to) {
            v /= length;
        }
    }
    const auto rotate = [&q = c.rotation](const std::array<double, 3>& v) {
        const std::array<double, 3> t{2.0 * (q[1] * v[2] - q[2] * v[1]), 2.0 * (q[2] * v[0] - q[0] * v[2]),
                                      2.0 * (q[0] * v[1] - q[1] * v[0])};
        return std::array<double, 3>{v[0] + q[3] * t[0] + q[1] * t[2] - q[2] * t[1],
                                     v[1] + q[3] * t[1] + q[2] * t[0] - q[0] * t[2],
                                     v[2] + q[3] * t[2] + q[0] * t[1] - q[1] * t[0]};
    };
    from = rotate(from);
    to = rotate(to);
    PickRay ray;
    for (size_t k = 0; k < 3; ++k) {
        ray.origin[k] = static_cast<float>(c.position[k] + from[k]);
        ray.direction[k] = static_cast<float>(to[k]);
    }
    return ray;
}

Result<std::optional<PickHit>> Renderer::pick(SceneHandle handle, const PickRay& ray) {
    Impl::SceneEntry* s = impl_->gltfScene(handle);
    if (!s) {
        return std::unexpected(Error{2, std::format("pick: scene {} is not a glTF scene", handle.id)});
    }
    for (const auto* v : {&ray.origin, &ray.direction}) {
        if (!std::isfinite((*v)[0]) || !std::isfinite((*v)[1]) || !std::isfinite((*v)[2])) {
            return std::unexpected(Error{2, "pick: the ray is not finite"});
        }
    }
    if (ray.direction == std::array<float, 3>{0.0f, 0.0f, 0.0f}) {
        return std::unexpected(Error{2, "pick: the ray has no direction"});
    }
    std::optional<scene::Hit> hit;
    if (s->session) {
        hit = s->session->pick({ray.origin, ray.direction}, std::nullopt);
    } else {
        if (!s->picker) {
            s->picker = std::make_unique<scene::Picker>(*impl_->assets.at(s->asset).model);
        }
        hit = s->picker->pick(*s->instance, s->model->poseVersion(), {ray.origin, ray.direction}, {});
    }
    if (!hit) {
        return std::nullopt;
    }
    return PickHit{hit->node, hit->point, static_cast<float>(hit->distance)};
}

std::optional<uint32_t> Renderer::hoveredNode(SceneHandle handle) const {
    const Impl::SceneEntry* s = impl_->running(handle.id);
    return s ? s->session->runtime().hoveredNode() : std::nullopt;
}

Result<void> Renderer::sendGraphEvent(SceneHandle handle, const GraphEvent& event) {
    Impl::SceneEntry* s = impl_->gltfScene(handle);
    if (!s) {
        return std::unexpected(Error{2, std::format("sendGraphEvent: scene {} is not a glTF scene", handle.id)});
    }
    if (!s->session) {
        return std::unexpected(Error{2, std::format("sendGraphEvent: the graph of scene {} does not run", handle.id)});
    }
    auto e = renderer::eventFor(*impl_->assets.at(s->asset).graph, event);
    if (!e) {
        return std::unexpected(Error{2, "sendGraphEvent: " + e.error().message});
    }
    s->session->runtime().send(*e);
    return {};
}

std::vector<GraphEvent> Renderer::takeGraphEvents(SceneHandle handle) {
    Impl::SceneEntry* s = impl_->running(handle.id);
    return s ? std::exchange(s->events, {}) : std::vector<GraphEvent>{};
}

std::vector<GraphLog> Renderer::takeGraphLog(SceneHandle handle) {
    std::vector<GraphLog> out;
    if (Impl::SceneEntry* s = impl_->running(handle.id)) {
        for (interactivity::LogLine& line : s->session->runtime().takeLog()) {
            out.push_back({line.severity, std::move(line.text)});
        }
        if (std::exchange(s->eventsDropped, false)) {
            out.push_back({1, "KHR_interactivity: events for the host were dropped, because it did not take them"});
        }
    }
    return out;
}

std::optional<GraphValue> Renderer::graphVariable(SceneHandle handle, std::string_view name) const {
    const Impl::SceneEntry* s = impl_->running(handle.id);
    const auto v = s ? s->session->runtime().variable(name) : std::nullopt;
    return v ? std::optional(renderer::toFacade(*v)) : std::nullopt;
}

Result<void> Renderer::finish() {
    // Releases every GPU object (scenes, UI, target / swapchain) and waits for the GPU, so validation messages raised
    // by the teardown count before the host decides its exit code (as the F2 apps did: scene destroyed, then
    // submitAndWait, then the validation count).
    Impl& m = *impl_;
    Result<void> r = m.dev->submitAndWait();
    m.scenes.clear();
    m.active = 0;
#if defined(_WIN32)
    if (m.uiOpen) {
        ImGui::EndFrame();
        m.uiOpen = false;
    }
    m.ui.reset();
#endif
    if (m.target) {
        m.dev->destroy(m.target);
        m.target = {};
    }
    if (m.swapchain) {
        m.dev->destroy(m.swapchain);
        m.swapchain = {};
    }
    m.finished = true;
    Result<void> r2 = m.dev->submitAndWait(); // runs the deferred destruction
    return r ? r2 : r;
}

} // namespace eng
