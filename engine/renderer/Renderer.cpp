// eng::Renderer facade (plan F3 Task 4, spec K-D). See include/engine/Renderer.h and docs/facade-changelog.md.
#include <engine/Renderer.h>
#include <engine/Version.h>
#include <engine/Window.h>

#include "RendererImpl.h"

#include "core/Progress.h"
#include "settings/AutoDetect.h"
#if defined(ENG_HAS_PLATFORM_WINDOW)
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


namespace {

// Plan F5 Task 5 (FrameStats::drawCalls): forwards every call to the frame's command list and counts the draws, so
// every pass of the frame (shadow tiles, tile clears, background, lit pass, built-in scenes, the debug UI) is counted.
class CountingCommandList final : public ICommandList {
public:
    explicit CountingCommandList(ICommandList& inner) : in_(inner) {}
    uint32_t draws() const { return draws_; }
    ICommandList& target() override { return in_.target(); } // rhi::IForeignAccess::record
    void barrier(std::span<const TextureBarrier> b) override { in_.barrier(b); }
    void barrier(std::span<const rhi::BufferBarrier> b) override { in_.barrier(b); } // plan F6b Task 2
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override { in_.dispatch(x, y, z); } // not a draw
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

} // namespace

std::string_view versionString() {
#define ENG_TEXT_(x) #x
#define ENG_TEXT(x) ENG_TEXT_(x)
    return ENG_TEXT(ENG_VERSION_MAJOR) "." ENG_TEXT(ENG_VERSION_MINOR) "." ENG_TEXT(ENG_VERSION_PATCH);
#undef ENG_TEXT
#undef ENG_TEXT_
}

Renderer::Renderer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Renderer::~Renderer() = default;

Result<std::unique_ptr<Renderer>> Renderer::create(const RendererDesc& desc) {
    auto impl = std::make_unique<Impl>();
    impl->desc = desc;
    impl->onWindow = desc.window.handle != nullptr;
    impl->swapchainFormat = Impl::windowFormat(desc.window);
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
    dd.gpuValidation = desc.gpuValidation;
    dd.warp = desc.warp;
    dd.adapterIndex = desc.adapterIndex;
    dd.d3d11FeatureLevelCap = desc.d3d11FeatureLevelCap;
    dd.vulkanVersionCap = desc.vulkanVersionCap;
    dd.glesVersionCap = desc.glesVersionCap;
    dd.nativeWindow = desc.window.handle; // WebGL2: the context belongs to this canvas
    // Plan F9 Task 8: a Vulkan device gets extensions only when it is made.
    std::vector<rhi::IVulkanNeeds*> needs;
    if (desc.backend == Backend::Vulkan) {
        needs = renderer::upscalerNeeds(renderer::upscalerMode(), desc.prepareUpscalers);
    }
    dd.vulkanNeeds = needs;
    auto dev = createDevice(dd);
    if (!dev) {
        return std::unexpected(dev.error());
    }
    impl->dev = std::move(*dev);
    impl->pool = std::make_unique<renderer::TransientPool>(*impl->dev);
    impl->caps = impl->dev->caps();
    impl->upscaler = std::make_unique<renderer::UpscalerChoice>(*impl->dev);
    // Plan F4 Task 1 (spec K-E): a T0 device defaults r.Lighting.MaxLights to its light-loop limit (8) at
    // CVarSource::PlatformIni, so it outranks the sg.LightingQuality row (Scalability) while a user ini / command-line
    // / Code / Console value still wins (set only when nothing above PlatformIni set it: no rejection warning). Values
    // above 8 still clamp to 8 in the T0 light loop with a warning (Passes.cpp).
    if (impl->dev->caps().tier == 0 && rc.maxLights->source() <= CVarSource::PlatformIni) {
        (void)rc.maxLights->set(int32_t(renderer::kMaxLightsT0), CVarSource::PlatformIni);
    }
    if (impl->windowed()) {
        if (auto r = impl->makeSwapchain(desc.width, desc.height); !r) {
            return std::unexpected(r.error());
        }
#if defined(ENG_HAS_PLATFORM_WINDOW)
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

NativeWindow nativeWindowOf(const platform::Window& w) {
    return {w.nativeHandle(), w.nativeDisplay(), w.windowSystem()};
}

std::span<const Backend> Renderer::compiledBackends() {
    return rhi::compiledBackends();
}

std::span<const std::string_view> Renderer::builtinScenes() {
    return scenes::sceneNames();
}

Result<SceneHandle> Renderer::instantiate(AssetHandle handle, int sceneIndex) {
    const auto start = std::chrono::steady_clock::now();
    Impl& m = *impl_;
    const ProgressScope progress(m.desc.onProgress);
    auto it = m.assets.find(handle.id);
    if (it == m.assets.end()) {
        return std::unexpected(Error{2, std::format("instantiate: unknown asset {}", handle.id)});
    }
    if (m.finished) {
        return std::unexpected(Error{2, "instantiate after finish()"});
    }
    Impl::Asset& a = it->second;
    if (a.state == AssetState::Loading) {
        return std::unexpected(Error{2, std::format("asset {} is still loading", handle.id)});
    }
    if (a.state == AssetState::Failed) {
        return std::unexpected(*a.error);
    }
    Impl::SceneEntry s;
    s.asset = handle.id;
    s.format = m.formatFor(a);
    if (!a.builtin.empty()) {
        scenes::SceneDesc sd;
        sd.shaderDir = m.desc.shaderDir;
        sd.assetDir = m.desc.assetDir;
        sd.colorFormat = s.format;
        sd.width = m.imageSize().width;
        sd.height = m.imageSize().height;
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
        const renderer::EnvironmentDesc env = m.environmentDesc(*a.model, *s.instance);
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
        s.model->resize(m.imageSize().width, m.imageSize().height);
    }
    const uint32_t id = m.nextScene++;
    m.scenes[id] = std::move(s);
    m.makeActive(id);
    if (m.scenes[id].model) { // plan F4 Task 4 / F5 Task 3: the rows the scene uses, logged as info lines
        for (const std::string& line : m.featureLines(id)) {
            a.info.messages.push_back("[info] " + line);
        }
    }
    InstantiateStats& t = m.instantiateStats; // plan F8 Task 12
    t = m.scenes[id].model ? m.scenes[id].model->createStats() : InstantiateStats{};
    t.otherMs = msSince(start) - (t.iblMs + t.textureMs + t.geometryMs + t.pipelineMs);
    return SceneHandle{id};
}

const InstantiateStats& Renderer::instantiateStats() const {
    return impl_->instantiateStats;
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

void Renderer::resetTemporalHistory() {
    for (auto& [id, s] : impl_->scenes) {
        if (s.model) {
            s.model->resetHistory();
        }
    }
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
    // Plan F8 Task 4: a host that plays its layers calls this every frame; only another set of layers or a jump is a cut.
    const bool continues = std::equal(layers.begin(), layers.end(), s.layers.begin(), s.layers.end(),
                                      [](const AnimationLayer& a, const AnimationLayer& b) {
                                          return a.animation == b.animation && a.loop == b.loop && a.maskRoots == b.maskRoots &&
                                                 a.maskExclude == b.maskExclude && renderer::continuousStep(a.time - b.time);
                                      });
    if (!continues) {
        s.model->resetHistory();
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
    FrameStats s = impl_->stats;
    if (impl_->dev) {
        s.gpuFrameMs = impl_->dev->gpuFrameMs(); // the newest finished frame at the time of the call
    }
    return s;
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

std::vector<UpscalerInfo> Renderer::upscalers(bool checkAll) const {
    return impl_->upscalerInfos(checkAll);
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
    const ProgressScope progress(m.desc.onProgress);
    m.pollAssets(); // plan F7 Task 7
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
            if (auto r = it->second.model->setEnvironment(m.environmentDesc(*m.assets.at(it->second.asset).model, *it->second.instance)); !r) {
                return r;
            }
        }
    }
    m.updateUpscaler();
    if (!m.windowed()) {
        if (auto r = m.ensureTarget(f); !r) {
            return r;
        }
        CountingCommandList cmd(m.dev->beginFrame());
        renderer::FrameGraph graph(*m.dev, *m.pool);
        const renderer::FgTexture target =
            graph.import("target", m.target, &m.targetState, ResourceState::CopySrc, {m.width, m.height});
        Result<void> rec = m.addScene(graph, target, f);
        rec = m.runGraph(graph, cmd, std::move(rec), m.target, m.targetState, ResourceState::CopySrc);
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
    if (!m.swapchain) { // the system has taken it away (setWindow)
#if defined(ENG_HAS_PLATFORM_WINDOW)
        if (m.uiOpen) {
            ImGui::EndFrame();
            m.uiOpen = false;
        }
#endif
        return {};
    }
    CountingCommandList cmd(m.dev->beginFrame());
    auto bb = m.dev->acquireNextImage(m.swapchain);
    if (!bb) {
        (void)m.dev->present(m.swapchain);
        return std::unexpected(bb.error());
    }
    if (!*bb) { // nothing to draw (zero size / swapchain being rebuilt)
#if defined(ENG_HAS_PLATFORM_WINDOW)
        if (m.uiOpen) {
            ImGui::EndFrame();
            m.uiOpen = false;
        }
#endif
        return m.dev->present(m.swapchain);
    }
    ResourceState bbState = ResourceState::Undefined;
    const ResourceState bbLast = m.captureNext ? ResourceState::CopySrc : ResourceState::Present;
    renderer::FrameGraph graph(*m.dev, *m.pool);
    const renderer::FgTexture target = graph.import("backbuffer", *bb, &bbState, bbLast, {m.width, m.height});
    Result<void> rec = m.addScene(graph, target, f);
#if defined(ENG_HAS_PLATFORM_WINDOW)
    if (m.uiOpen && rec) {
        graph.raw("debug ui", [&m, target](renderer::FgContext& c) {
                 m.uiOpen = false;
                 return m.ui->render(c.cmd(), c.texture(target), m.width, m.height);
             })
            .use(target, renderer::FgAccess::Color);
    }
#endif
    rec = m.runGraph(graph, cmd, std::move(rec), *bb, bbState, bbLast);
#if defined(ENG_HAS_PLATFORM_WINDOW)
    if (m.uiOpen) { // an error before it was drawn
        ImGui::EndFrame();
        m.uiOpen = false;
    }
#endif
    Result<void> pres;
    m.stats.drawCalls = cmd.draws();
    m.stats.cpuRecordMs = msSince(frameStart);
    const auto submitStart = std::chrono::steady_clock::now(); // FrameStats::gpuWaitMs: until present returned
    if (rec && m.captureNext) {
        m.captureNext = false;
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
        if (bbState != ResourceState::Present) { // a frame to capture that failed: captured by the next one
            const TextureBarrier toPresent{*bb, bbState, ResourceState::Present};
            cmd.barrier({&toPresent, 1});
        }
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
    if (m.finished || (width == m.width && height == m.height)) {
        return;
    }
    m.width = width;
    m.height = height;
    if (m.windowed()) {
        if (m.swapchain) {
            if (auto r = m.dev->resizeSwapchain(m.swapchain, width, height); !r) {
                ENG_LOG_ERROR("resize: {}", r.error().message);
            }
        }
    } else if (m.target) {
        (void)m.dev->submitAndWait();
        m.dev->destroy(m.target);
        m.target = {};
        m.rendered = false;
    }
    m.resizeScenes();
}

void Renderer::setImageSize(uint32_t width, uint32_t height) {
    Impl& m = *impl_;
    const renderer::FgSize before = m.imageSize();
    m.imagePart = {width, height};
    if (!m.finished && !(m.imageSize() == before)) {
        m.resizeScenes();
    }
}

void Renderer::Impl::resizeScenes() {
    pool->clear(); // textures of the old size
    const renderer::FgSize size = imageSize();
    for (auto& [id, s] : scenes) {
        if (s.model) {
            s.model->resize(size.width, size.height);
        } else if (auto r = s.builtin->resize(size.width, size.height); !r) {
            ENG_LOG_ERROR("resize: {}", r.error().message);
        }
    }
}

const DeviceCaps& Renderer::caps() const {
    return impl_->caps;
}

rhi::NativeHandles Renderer::nativeHandles() const {
    if (impl_->dev) {
        return impl_->dev->nativeHandles();
    }
    rhi::NativeHandles none; // finish() destroyed the device
    none.backend = impl_->caps.backend;
    return none;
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
    const renderer::SplatTotals splats = renderer::splatTotals(model, s); // plan F6b Task 3
    info.splatPrimitives = splats.primitives;
    info.splatCount = splats.splats;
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
    return impl_->dev ? impl_->dev->validationErrorCount() : impl_->finalValidationErrors;
}

void Renderer::requestCapture() {
    impl_->captureNext = true;
}

Result<void> Renderer::setVsync(bool vsync) {
    if (!impl_->windowed() || impl_->finished) {
        return {};
    }
    impl_->desc.vsync = vsync; // of the next window too
    return impl_->swapchain ? impl_->dev->setSwapchainVsync(impl_->swapchain, vsync) : Result<void>{};
}

Result<void> Renderer::setWindow(const NativeWindow& window, uint32_t width, uint32_t height) {
    Impl& m = *impl_;
    if (m.finished) {
        return std::unexpected(Error{2, "setWindow after finish()"});
    }
    if (!m.windowed()) {
        return std::unexpected(Error{2, "setWindow: the renderer was created without a window"});
    }
    if (m.swapchain) {
        m.dev->destroy(m.swapchain); // waits for the GPU
        m.swapchain = {};
    }
    m.desc.window = window;
    if (!window.handle) {
        return {};
    }
    // The scenes' pipelines have the format of the first window; a device gives every window of a system the same formats.
    if (auto r = m.makeSwapchain(width, height); !r) {
        m.desc.window = {};
        return r;
    }
    width = std::max(1u, width);
    height = std::max(1u, height);
    if (width != m.width || height != m.height) {
        m.width = width;
        m.height = height;
        m.resizeScenes();
    }
    return {};
}

void Renderer::beginUi(float deltaSeconds, float dpiScale, std::span<const platform::InputEvent> events) {
#if defined(ENG_HAS_PLATFORM_WINDOW)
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
    // The view basis and projection of addScene, in double precision.
    const interactivity::ActiveCamera c = renderer::activeCamera(camera, impl_->targetAspect());
    const renderer::FgSize image = impl_->imageSize();
    const double ndcX = 2.0 * x / image.width - 1.0, ndcY = 1.0 - 2.0 * y / image.height;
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
    // submitAndWait, then the validation count). Plan F7 Task 5: the device goes too, because the D3D12 live-object report
    // exists only after its destruction; a live object is a validation message (exit 4).
    Impl& m = *impl_;
    const auto result = [&]() -> Result<void> {
        return m.finishError ? Result<void>(std::unexpected(*m.finishError)) : Result<void>();
    };
    if (m.finished) {
        return result();
    }
    m.cancelLoads(); // plan F7 Task 7
    Result<void> r = m.dev->submitAndWait();
    m.active = 0;
#if defined(ENG_HAS_PLATFORM_WINDOW)
    if (m.uiOpen) {
        ImGui::EndFrame();
        m.uiOpen = false;
    }
#endif
    std::array<bool, 6> checked{};
    const upscale::StatusSet known = m.upscaler->known(checked); // no probe: it would start an SDK that nobody asked for
    m.finalUpscalers = m.upscalerInfos(known, checked);
    for (UpscalerInfo& u : m.finalUpscalers) {
        u.active = false;
    }
    m.releaseGpuObjects();
    m.finished = true;
    Result<void> r2 = m.dev->submitAndWait(); // runs the deferred destruction
    std::string first;
    const uint32_t live = m.destroyDevice(first);
    if (!r || !r2) {
        m.finishError = !r ? r.error() : r2.error();
    } else if (live > 0) {
        m.finishError = Error{kExitValidation, std::format("d3d12: {} live object(s) at device teardown; first: {}", live, first)};
    } else if (m.finalValidationErrors > 0) {
        m.finishError = Error{kExitValidation, std::format("{} validation message(s) at device teardown", m.finalValidationErrors)};
    }
    return result();
}

} // namespace eng
