// KHR_gaussian_splatting pass (plan F6b Task 3). See Splats.h.
#include "Splats.h"

#include "core/Assert.h"
#include "core/Log.h"
#include "rhi/ShaderLibrary.h"
#include "settings/Scalability.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace eng::renderer {

using namespace rhi;

namespace {

constexpr Format kTargetFormat = Format::RGBA16_FLOAT;
constexpr Format kDepthFormat = Format::D32_FLOAT;

struct CompositeCB {
    uint32_t mode[4]; // x: composite.hlsl compositeMode
};

double millisecondsSince(std::chrono::steady_clock::time_point t) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

// Orders the attachment writes of one render pass before the next one's reads and writes.
void attachmentBarrier(ICommandList& cmd, TextureHandle color, TextureHandle depth) {
    const TextureBarrier b[2] = {{color, ResourceState::RenderTarget, ResourceState::RenderTarget},
                                 {depth, ResourceState::DepthWrite, ResourceState::DepthWrite}};
    cmd.barrier(b);
}

bool sameCamera(const SplatCamera& a, const SplatCamera& b) {
    return a.view.m == b.view.m && a.proj.m == b.proj.m && a.position == b.position && a.width == b.width &&
           a.height == b.height && a.znear == b.znear && a.orthographic == b.orthographic;
}

} // namespace

const SplatCVars& splatCVars() {
    static const SplatCVars cvars = [] {
        CVarRegistry& r = CVarRegistry::get();
        (void)settings::globalScalability(); // registers r.Splat.MaxSplats / SHDegree and applies their rows
        SplatCVars c;
        c.maxSplats = r.find("r.Splat.MaxSplats");
        c.shDegree = r.find("r.Splat.SHDegree");
        ENG_ASSERT_MSG(c.maxSplats && c.shDegree, "settings cvar not registered");
        const auto integer = [&](const char* name, int32_t def, const char* help, int32_t mn, int32_t mx) {
            return r.find(name) ? r.find(name) : r.registerInt(name, def, help, CVarFlags::None, mn, mx);
        };
        const auto boolean = [&](const char* name, bool def, const char* help, CVarFlags flags) {
            return r.find(name) ? r.find(name) : r.registerBool(name, def, help, flags);
        };
        c.enable = boolean("r.Splat.Enable", true,
                           "KHR_gaussian_splatting: 1 = splats, 0 = the extension's fallback, a point cloud",
                           CVarFlags::RequiresPipelineRebuild);
        c.t0MaxSplats = integer("r.Splat.T0MaxSplats", 65536,
                                "T0: splats drawn per scene (CPU sort); with r.Splat.MaxSplats, the smaller wins", 1,
                                1048576);
        c.forceCpu = boolean("r.Splat.ForceCpu", false,
                             "1 = splats are evaluated and sorted on the CPU on every tier (parity tests)",
                             CVarFlags::None);
        return c;
    }();
    return cvars;
}

uint32_t splatBudget(int tier) {
    const SplatCVars& c = splatCVars();
    const int32_t n = tier == 0 ? std::min(c.maxSplats->getInt(), c.t0MaxSplats->getInt()) : c.maxSplats->getInt();
    return static_cast<uint32_t>(std::max(1, n));
}

SplatTotals splatTotals(const asset::ModelData& model, const scene::SceneInstance& scene) {
    SplatTotals t;
    for (const scene::DrawNode& d : scene.draws) {
        for (const asset::Primitive& p : model.meshes[static_cast<size_t>(d.mesh)].primitives) {
            if (p.splats) {
                ++t.primitives;
                t.splats += p.splats->count;
                t.shDegree = std::max(t.shDegree, p.splats->shDegree);
            }
        }
    }
    return t;
}

Result<std::unique_ptr<SplatRenderer>> SplatRenderer::create(IDevice& device, const std::filesystem::path& shaderDir,
                                                             Format color, const asset::ModelData& model,
                                                             const scene::SceneInstance& scene) {
    std::unique_ptr<SplatRenderer> r(new SplatRenderer(device, model, scene));
    if (auto e = r->init(shaderDir, color); !e) {
        return std::unexpected(e.error());
    }
    return r;
}

SplatRenderer::~SplatRenderer() {
    for (Handle h : {Handle(views_), Handle(target_), Handle(splat_.pipeline), Handle(splat_.ps), Handle(splat_.vs),
                     Handle(composite_.pipeline), Handle(composite_.ps), Handle(composite_.vs)}) {
        if (h.id) {
            dev_.destroy(h);
        }
    }
}

Result<void> SplatRenderer::init(const std::filesystem::path& shaderDir, Format color) {
    const DeviceCaps& caps = dev_.caps();
    tier_ = caps.backend == Backend::Vulkan ? 2 : (caps.tier == 0 ? 0 : 1);
    colorFormat_ = color;
    for (uint32_t d = 0; d < scene_.draws.size(); ++d) {
        const auto& prims = model_.meshes[static_cast<size_t>(scene_.draws[d].mesh)].primitives;
        for (uint32_t p = 0; p < prims.size(); ++p) {
            if (!prims[p].splats) {
                continue;
            }
            Instance in{d, p, prims[p].splats.get(), {0.0f, 0.0f, 0.0f}};
            if (const asset::Bounds& b = prims[p].bounds; b.valid) {
                for (size_t k = 0; k < 3; ++k) {
                    in.centre[k] = (b.min[k] + b.max[k]) * 0.5f;
                }
            }
            instances_.push_back(in);
        }
    }
    const char* key = tier_ == 0 ? "default-t0" : "default";
    const auto make = [&](Pass& pass, const char* shader, GraphicsPipelineDesc pd) -> Result<void> {
        ShaderHandle* out[2] = {&pass.vs, &pass.ps};
        const char* entries[2] = {"VSMain", "PSMain"};
        for (int i = 0; i < 2; ++i) {
            auto blob = ShaderLibrary::load(shaderDir, shader, entries[i], caps.backend, key);
            if (!blob) {
                return std::unexpected(blob.error());
            }
            auto s = dev_.createShader(*blob);
            if (!s) {
                return std::unexpected(s.error());
            }
            *out[i] = *s;
        }
        pd.vs = pass.vs;
        pd.ps = pass.ps;
        pd.blend = {BlendState{true, true}}; // premultiplied
        pd.debugName = shader;
        auto p = dev_.createGraphicsPipeline(pd);
        if (!p) {
            return std::unexpected(p.error());
        }
        pass.pipeline = *p;
        return {};
    };
    GraphicsPipelineDesc pd;
    pd.vertexLayout.buffers = {{sizeof(SplatView), true}};
    pd.vertexLayout.attributes = {{"TEXCOORD0", Format::RGBA32_FLOAT, 0, offsetof(SplatView, center)},
                                  {"TEXCOORD1", Format::RGBA32_FLOAT, 0, offsetof(SplatView, axes)},
                                  {"TEXCOORD2", Format::RGBA32_FLOAT, 0, offsetof(SplatView, color)}};
    pd.depth = {true, false, CompareOp::LessEqual};
    pd.colorFormats = {kTargetFormat};
    pd.depthFormat = kDepthFormat;
    if (auto r = make(splat_, "splat", pd); !r) {
        return r;
    }
    GraphicsPipelineDesc cd;
    cd.colorFormats = {colorFormat_};
    return make(composite_, "composite", cd);
}

Result<void> SplatRenderer::resize(uint32_t width, uint32_t height) {
    if (target_) {
        dev_.destroy(target_);
        target_ = {};
    }
    width_ = std::max(1u, width);
    height_ = std::max(1u, height);
    TextureDesc td;
    td.width = width_;
    td.height = height_;
    td.format = kTargetFormat;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled;
    td.debugName = "splat target";
    auto t = dev_.createTexture(td);
    if (!t) {
        return std::unexpected(t.error());
    }
    target_ = *t;
    targetState_ = ResourceState::Undefined;
    return {};
}

Result<void> SplatRenderer::select(uint32_t budget) {
    if (budget == budget_) {
        return {};
    }
    std::vector<const asset::SplatCloud*> clouds;
    clouds.reserve(instances_.size());
    for (const Instance& in : instances_) {
        clouds.push_back(in.cloud);
    }
    refs_ = selectSplats(clouds, budget);
    for (Instance& in : instances_) {
        in.refFirst = in.refCount = 0;
    }
    for (uint32_t i = 0; i < refs_.size(); ++i) {
        Instance& in = instances_[refs_[i].instance];
        in.refFirst = in.refCount == 0 ? i : in.refFirst;
        ++in.refCount;
    }
    cpuValid_ = false;
    if (views_) {
        dev_.destroy(views_); // deferred until the frames in flight are done
        views_ = {};
    }
    budget_ = budget;
    return {};
}

void SplatRenderer::warnTransforms(uint32_t draw, const SplatInstance& instance) {
    if (instance.drawable && std::abs(instance.determinant - 1.0f) <= 1e-3f) {
        return;
    }
    const int node = scene_.draws[draw].node;
    if (warnedNodes_.insert(node).second) {
        ENG_LOG_WARN("node {} '{}': not a rotation with positive scale: splat rendering undefined by "
                     "KHR_gaussian_splatting",
                     node, model_.nodes[static_cast<size_t>(node)].name);
    }
}

void SplatRenderer::collect(const SplatCamera& camera, std::span<const DrawItem> blend) {
    struct Candidate {
        SplatItem item;
        uint32_t instance;
    };
    std::vector<Candidate> items;
    for (uint32_t i = 0; i < instances_.size(); ++i) {
        const Instance& in = instances_[i];
        const scene::DrawNode& dn = scene_.draws[in.draw];
        if (!dn.visible || !dn.nodeVisible || in.refCount == 0) {
            continue;
        }
        const scene::Vec3 v = scene::sub(scene::transformPoint(dn.world, in.centre), camera.position);
        items.push_back({{in.draw, in.primitive, std::sqrt(scene::dot(v, v)), in.cloud->colorSpace}, i});
    }
    std::stable_sort(items.begin(), items.end(),
                     [](const Candidate& a, const Candidate& b) { return a.item.distance > b.item.distance; });
    runs_.clear();
    visible_.clear();
    uint32_t after = 0;
    for (const Candidate& c : items) {
        while (after < blend.size() && blend[after].distance >= c.item.distance) { // a tie: the mesh first
            ++after;
        }
        if (runs_.empty() || runs_.back().afterBlend != after || runs_.back().colorSpace != c.item.colorSpace) {
            runs_.push_back({after, 0, 0, c.item.colorSpace});
        }
        visible_.push_back({c.instance, static_cast<uint32_t>(runs_.size()) - 1, scene_.draws[c.item.draw].world});
    }
    // Elements of a run count in scene order: the element index decides equal keys.
    std::sort(visible_.begin(), visible_.end(), [](const Visible& a, const Visible& b) {
        return a.run != b.run ? a.run < b.run : a.instance < b.instance;
    });
    uint32_t first = 0;
    size_t v = 0;
    for (uint32_t r = 0; r < runs_.size(); ++r) {
        runs_[r].first = first;
        for (; v < visible_.size() && visible_[v].run == r; ++v) {
            runs_[r].count += instances_[visible_[v].instance].refCount;
        }
        first += runs_[r].count;
    }
    lastDrawn_ = first;
}

Result<void> SplatRenderer::prepare(ICommandList& cmd, const SplatCamera& camera, std::span<const DrawItem> blend) {
    (void)cmd;
    const auto started = std::chrono::steady_clock::now();
    if (auto r = select(splatBudget(tier_)); !r) {
        return r;
    }
    collect(camera, blend);
    if (runs_.empty()) {
        lastCpuMs_ = millisecondsSince(started);
        return {};
    }
    auto r = prepareCpu(camera, splatCVars().shDegree->getInt());
    lastCpuMs_ = millisecondsSince(started);
    return r;
}

Result<void> SplatRenderer::prepareCpu(const SplatCamera& camera, int shDegree) {
    const bool sameRuns = std::equal(runs_.begin(), runs_.end(), cpuRuns_.begin(), cpuRuns_.end(),
                                     [](const Run& a, const Run& b) { return a.first == b.first && a.count == b.count; });
    if (cpuValid_ && sameRuns && cpuDegree_ == shDegree && cpuVisible_ == visible_ && sameCamera(cpuCamera_, camera)) {
        return {};
    }
    if (!views_) {
        BufferDesc bd;
        bd.size = refs_.size() * sizeof(SplatView);
        bd.usage = BufferUsage::Vertex;
        bd.dynamic = true;
        bd.debugName = "splat views (CPU)";
        auto b = dev_.createBuffer(bd);
        if (!b) {
            return std::unexpected(Error{b.error().exitCode,
                                         b.error().message + " (lower r.Splat.MaxSplats or r.Asset.MaxSplats)"});
        }
        views_ = *b;
    }
    struct Element {
        uint32_t item, splat; // index into visible_, splat of its cloud
    };
    std::vector<SplatView> views(lastDrawn_);
    std::vector<SplatInstance> frames;
    frames.reserve(visible_.size());
    std::vector<Element> elements;
    std::vector<uint32_t> keys, order;
    size_t v = 0;
    for (uint32_t r = 0; r < runs_.size(); ++r) {
        elements.clear();
        keys.clear();
        for (; v < visible_.size() && visible_[v].run == r; ++v) {
            const Instance& in = instances_[visible_[v].instance];
            frames.push_back(splatInstance(visible_[v].world, camera));
            warnTransforms(in.draw, frames.back());
            const SplatKeyFrame kf = splatKeyFrame(visible_[v].world, camera);
            for (uint32_t i = in.refFirst; i < in.refFirst + in.refCount; ++i) {
                elements.push_back({static_cast<uint32_t>(v), refs_[i].splat});
                keys.push_back(splatKey(kf.world, in.cloud->position[refs_[i].splat], kf.camera));
            }
        }
        order.resize(keys.size());
        sortByKey(keys, order);
        for (size_t i = 0; i < order.size(); ++i) {
            const Element& e = elements[order[i]];
            views[runs_[r].first + i] = splatView(*instances_[visible_[e.item].instance].cloud, e.splat, frames[e.item],
                                                  camera, shDegree);
        }
    }
    if (auto u = dev_.updateBuffer(views_, std::as_bytes(std::span(views))); !u) {
        return u;
    }
    cpuValid_ = true;
    cpuVisible_ = visible_;
    cpuRuns_ = runs_;
    cpuCamera_ = camera;
    cpuDegree_ = shDegree;
    return {};
}

Result<void> SplatRenderer::record(ICommandList& cmd, const Run& run, TextureHandle color, TextureHandle depth,
                                   bool gammaEncode) {
    if (!target_) {
        return std::unexpected(Error{2, "splat pass: record before resize"});
    }
    // The space the colour target blends in: gamma-encoded values (UNORM, the shaders encode) or linear (sRGB format).
    const bool srgb = run.colorSpace == asset::SplatColorSpace::SrgbRec709Display;
    const BufferBinding cb = dev_.allocTransient(sizeof(CompositeCB), 256);
    if (!cb.buffer) {
        return std::unexpected(Error{2, "splat pass: allocTransient failed"});
    }
    const CompositeCB data{{gammaEncode ? (srgb ? 0u : 1u) : (srgb ? 2u : 0u), 0, 0, 0}};
    std::memcpy(cb.cpu, &data, sizeof(data));
    BindGroupDesc gd;
    gd.pipeline = composite_.pipeline;
    gd.space = 0;
    gd.entries = {{"SplatComposite", cb}, {"splatLayer", target_}};
    auto group = dev_.createBindGroup(gd);
    if (!group) {
        return std::unexpected(group.error());
    }
    const Viewport viewport{0.0f, 0.0f, float(width_), float(height_), 0.0f, 1.0f};
    const Rect scissor{0, 0, width_, height_};

    const TextureBarrier toTarget{target_, targetState_, ResourceState::RenderTarget};
    cmd.barrier({&toTarget, 1});
    attachmentBarrier(cmd, color, depth);
    RenderPassDesc splats;
    splats.colors.push_back({target_, LoadOp::Clear, StoreOp::Store, {0.0f, 0.0f, 0.0f, 0.0f}});
    splats.depth.texture = depth;
    splats.depth.load = LoadOp::Load;
    splats.depth.store = StoreOp::Store;
    cmd.beginRenderPass(splats);
    cmd.setViewport(viewport);
    cmd.setScissor(scissor);
    cmd.setPipeline(splat_.pipeline);
    cmd.setVertexBuffer(0, views_, uint64_t(run.first) * sizeof(SplatView));
    cmd.draw(6, run.count, 0, 0);
    cmd.endRenderPass();

    const TextureBarrier toRead{target_, ResourceState::RenderTarget, ResourceState::ShaderRead};
    cmd.barrier({&toRead, 1});
    targetState_ = ResourceState::ShaderRead;
    RenderPassDesc over;
    over.colors.push_back({color, LoadOp::Load, StoreOp::Store, {}});
    cmd.beginRenderPass(over);
    cmd.setViewport(viewport);
    cmd.setScissor(scissor);
    cmd.setPipeline(composite_.pipeline);
    cmd.setBindGroup(0, *group);
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    attachmentBarrier(cmd, color, depth);
    dev_.destroy(*group); // deferred until the GPU is done with this frame
    return {};
}

} // namespace eng::renderer
