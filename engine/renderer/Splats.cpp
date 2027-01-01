// KHR_gaussian_splatting pass (plan F6b Task 3). See Splats.h.
#include "Splats.h"

#include "DeviceLimits.h"

#include "core/Assert.h"
#include "core/Log.h"
#include "builtin/Ibl.h" // floatToHalf
#include "rhi/ShaderLibrary.h"
#include "settings/Scalability.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <map>

namespace eng::renderer {

using namespace rhi;

namespace {

constexpr Format kTargetFormat = Format::RGBA16_FLOAT;
constexpr Format kDepthFormat = Format::D32_FLOAT;

constexpr const char* kLowerBudget = " (lower r.Splat.MaxSplats or r.Asset.MaxSplats)";

struct PrepareCB { // prepare.hlsl PrepareParams
    float viewRows[3][4];
    float projX[4], projY[4], projZ[4];
    float cameraPosition[4], keyCamera[4];
    uint32_t counts[4];
};
struct SplatInstanceRow { // prepare.hlsl splatInstances, SPLAT_INSTANCE_STRIDE = 14 uint4
    float key[3][4], world[3][4], viewWorld[3][4], shRotation[3][4];
    uint32_t firstElement, firstRef, firstSplat, firstSh;
    uint32_t shStride, shDegree, drawable, pad;
};
static_assert(sizeof(SplatInstanceRow) == 14 * 16);

// SH degrees 1..degree as packed halves: uints per splat.
constexpr uint32_t shUints(int degree) {
    return (static_cast<uint32_t>((degree + 1) * (degree + 1) - 1) * 3 + 1) / 2;
}
static_assert(shUints(0) == 0 && shUints(1) == 5 && shUints(2) == 12 && shUints(3) == 23);

BufferBinding whole(BufferHandle b) {
    BufferBinding r;
    r.buffer = b;
    return r;
}

struct CompositeCB {
    uint32_t mode[4]; // x: composite.hlsl compositeMode, y: tonemap operator
    float params[4];  // x: exposure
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

// CompositeCB::mode of a run into a target with linear colour before the tonemap.
std::array<uint32_t, 2> linearMode(const SplatRenderer::Run& run, const SplatRenderer::Output& output) {
    const bool srgb = run.colorSpace == asset::SplatColorSpace::SrgbRec709Display;
    return {srgb ? (output.gammaEncode ? 4u : 5u) : 3u, output.tonemap};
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
                                "T0 and devices without the GPU sort: splats drawn per scene (CPU sort); with r.Splat.MaxSplats, the smaller wins", 1,
                                1048576);
        c.forceCpu = boolean("r.Splat.ForceCpu", false,
                             "1 = splats are evaluated and sorted on the CPU on every tier (parity tests)",
                             CVarFlags::None);
        return c;
    }();
    return cvars;
}

bool splatGpuSort(const DeviceCaps& caps) {
    return lacksSplatCompute(caps).empty() && !splatCVars().forceCpu->getBool();
}

uint32_t splatBudget(const DeviceCaps& caps) {
    const SplatCVars& c = splatCVars();
    const int32_t n = lacksSplatCompute(caps).empty() ? c.maxSplats->getInt() : std::min(c.maxSplats->getInt(), c.t0MaxSplats->getInt());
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
    for (Handle h : {Handle(gpuGeometry_), Handle(gpuSh_), Handle(gpuRefs_), Handle(gpuInstances_), Handle(gpuKeys_),
                     Handle(gpuOrder_), Handle(gpuViews_), Handle(preparePipeline_), Handle(prepareShader_),
                     Handle(gpuSplat_.pipeline), Handle(gpuSplat_.ps), Handle(gpuSplat_.vs), Handle(views_), Handle(prepareGroup_), Handle(prepareCopyGroup_), Handle(copyViews_), Handle(gpuCopyViews_), Handle(splat_.pipeline), Handle(splat_.ps), Handle(splat_.vs),
                     Handle(compositeLinear_), Handle(compositeCopy_), Handle(composite_.pipeline), Handle(composite_.ps), Handle(composite_.vs)}) {
        if (h.id) {
            dev_.destroy(h);
        }
    }
}

Result<void> SplatRenderer::init(const std::filesystem::path& shaderDir, Format color) {
    const DeviceCaps& caps = dev_.caps();
    gpuPath_ = lacksSplatCompute(caps).empty();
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
    const std::string key = tierKey(caps, "default");
    const auto make = [&](Pass& pass, const char* shader, GraphicsPipelineDesc pd) -> Result<void> {
        ShaderHandle* out[2] = {&pass.vs, &pass.ps};
        const char* entries[2] = {"VSMain", "PSMain"};
        for (int i = 0; i < 2; ++i) {
            auto blob = ShaderLibrary::load(shaderDir, shader, entries[i], caps, key);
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
    if (gpuPath_) { // the GPU path; r.Splat.ForceCpu is read every frame, so both pipelines exist
        GraphicsPipelineDesc gd = pd;
        gd.vertexLayout = {};
        if (auto r = make(gpuSplat_, "splat_gpu", gd); !r) {
            return r;
        }
        auto blob = ShaderLibrary::load(shaderDir, "prepare", "CSPrepare", caps, key);
        if (!blob) {
            return std::unexpected(blob.error());
        }
        auto shader = dev_.createShader(*blob);
        if (!shader) {
            return std::unexpected(shader.error());
        }
        prepareShader_ = *shader;
        auto pipeline = dev_.createComputePipeline({prepareShader_, "splat prepare"});
        if (!pipeline) {
            return std::unexpected(pipeline.error());
        }
        preparePipeline_ = *pipeline;
        auto sorter = SplatSorter::create(dev_, shaderDir);
        if (!sorter) {
            return std::unexpected(sorter.error());
        }
        sorter_ = std::move(*sorter);
    }
    GraphicsPipelineDesc cd;
    cd.colorFormats = {colorFormat_};
    return make(composite_, "composite", cd);
}

Result<void> SplatRenderer::prepareLinearOutput() {
    return linearComposite(compositeLinear_, Format::RGBA16_FLOAT);
}

Result<void> SplatRenderer::linearComposite(PipelineHandle& pipeline, Format format) {
    if (pipeline) {
        return {};
    }
    GraphicsPipelineDesc pd;
    pd.vs = composite_.vs;
    pd.ps = composite_.ps;
    pd.blend = {BlendState{true, true}}; // premultiplied
    pd.colorFormats = {format};
    pd.debugName = "composite, linear output";
    auto p = dev_.createGraphicsPipeline(pd);
    if (!p) {
        return std::unexpected(p.error());
    }
    pipeline = *p;
    return {};
}

void SplatRenderer::resize(uint32_t width, uint32_t height) {
    width_ = std::max(1u, width);
    height_ = std::max(1u, height);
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
    for (BufferHandle* b : {&views_, &copyViews_, &gpuRefs_}) { // sized by the budget
        if (*b) {
            dev_.destroy(*b); // deferred until the frames in flight are done
            *b = {};
        }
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

Result<void> SplatRenderer::prepare(const SplatCamera& camera, std::span<const DrawItem> blend, FgSize copySize) {
    const auto started = std::chrono::steady_clock::now();
    copySize_ = copySize;
    if (copySize_.width > 0) {
        if (auto r = linearComposite(compositeCopy_, Format::RGBA8_UNORM); !r) {
            return r;
        }
    }
    if (auto r = select(splatBudget(dev_.caps())); !r) {
        return r;
    }
    collect(camera, blend);
    if (runs_.empty()) {
        lastCpuMs_ = millisecondsSince(started);
        return {};
    }
    gpuFrame_ = splatGpuSort(dev_.caps());
    const int shDegree = splatCVars().shDegree->getInt();
    auto r = gpuFrame_ ? prepareGpu(camera, shDegree) : prepareCpu(camera, shDegree);
    lastCpuMs_ = millisecondsSince(started);
    return r;
}

Result<void> SplatRenderer::prepareCpu(const SplatCamera& camera, int shDegree) {
    const bool sameRuns = std::equal(runs_.begin(), runs_.end(), cpuRuns_.begin(), cpuRuns_.end(),
                                     [](const Run& a, const Run& b) { return a.first == b.first && a.count == b.count; });
    const bool copy = copySize_.width > 0;
    if (cpuValid_ && sameRuns && cpuDegree_ == shDegree && cpuVisible_ == visible_ && sameCamera(cpuCamera_, camera) &&
        (!copy || (cpuCopySize_.width == copySize_.width && cpuCopySize_.height == copySize_.height))) {
        return {};
    }
    cpuValid_ = false;
    for (BufferHandle* views : {&views_, &copyViews_}) {
        if (*views || (views == &copyViews_ && !copy)) {
            continue;
        }
        BufferDesc bd;
        bd.size = refs_.size() * sizeof(SplatView);
        bd.usage = BufferUsage::Vertex;
        bd.dynamic = true;
        bd.debugName = "splat views (CPU)";
        auto b = dev_.createBuffer(bd);
        if (!b) {
            return std::unexpected(Error{b.error().exitCode, b.error().message + kLowerBudget});
        }
        *views = *b;
    }
    SplatCamera copyCamera = camera;
    copyCamera.width = float(copySize_.width);
    copyCamera.height = float(copySize_.height);
    struct Element {
        uint32_t item, splat; // index into visible_, splat of its cloud
    };
    std::vector<SplatView> views(lastDrawn_), copyViews(copy ? lastDrawn_ : 0);
    std::vector<SplatInstance> frames;
    frames.reserve(visible_.size());
    std::vector<Element> elements;
    std::vector<uint32_t> keys, order, place;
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
        // Evaluated in file order and written to the sorted place: the sorted order would read the clouds at random.
        place.resize(order.size());
        for (uint32_t i = 0; i < order.size(); ++i) {
            place[order[i]] = i;
        }
        for (size_t i = 0; i < elements.size(); ++i) {
            const Element& e = elements[i];
            const asset::SplatCloud& cloud = *instances_[visible_[e.item].instance].cloud;
            views[runs_[r].first + place[i]] = splatView(cloud, e.splat, frames[e.item], camera, shDegree);
            if (copy) {
                copyViews[runs_[r].first + place[i]] = splatView(cloud, e.splat, frames[e.item], copyCamera, shDegree);
            }
        }
    }
    if (auto u = dev_.updateBuffer(views_, std::as_bytes(std::span(views))); !u) {
        return u;
    }
    if (copy) {
        if (auto u = dev_.updateBuffer(copyViews_, std::as_bytes(std::span(copyViews))); !u) {
            return u;
        }
    }
    cpuCopySize_ = copySize_;
    cpuValid_ = true;
    cpuVisible_ = visible_;
    cpuRuns_ = runs_;
    cpuCamera_ = camera;
    cpuDegree_ = shDegree;
    return {};
}

Result<BufferHandle> SplatRenderer::splatBuffer(uint64_t bytes, bool dynamic, const char* name,
                                                std::span<const std::byte> init) {
    BufferDesc bd;
    bd.size = std::max<uint64_t>(bytes, 16);
    bd.usage = BufferUsage::Storage;
    bd.dynamic = dynamic;
    bd.debugName = name;
    auto b = dev_.createBuffer(bd, init);
    if (!b) {
        return std::unexpected(Error{b.error().exitCode, b.error().message + kLowerBudget});
    }
    return b;
}

Result<void> SplatRenderer::uploadClouds() {
    std::map<const asset::SplatCloud*, std::pair<uint32_t, uint32_t>> at; // first splat, first SH uint
    uint64_t splats = 0, sh = 0;
    for (Instance& in : instances_) {
        const auto [it, fresh] = at.try_emplace(in.cloud, uint32_t(splats), uint32_t(sh));
        if (fresh) {
            splats += in.cloud->count;
            sh += uint64_t(in.cloud->count) * shUints(in.cloud->shDegree);
        }
        in.geometryFirst = it->second.first;
        in.shFirst = it->second.second;
    }
    if (splats * 4 > UINT32_MAX || sh > UINT32_MAX) { // prepare.hlsl indexes with 32 bits
        return std::unexpected(Error{2, std::format("splat pass: {} splats are too many for one scene{}", splats, kLowerBudget)});
    }
    std::vector<std::array<float, 16>> geometry(splats);
    std::vector<uint32_t> packed(std::max<uint64_t>(sh, 1));
    for (const auto& [cloud, first] : at) {
        const size_t coefficients = static_cast<size_t>((cloud->shDegree + 1) * (cloud->shDegree + 1));
        const uint32_t stride = shUints(cloud->shDegree);
        for (uint32_t i = 0; i < cloud->count; ++i) {
            const asset::Vec3& p = cloud->position[i];
            const std::array<float, 6>& c = cloud->covariance[i];
            const asset::Vec3* k = &cloud->sh[i * coefficients];
            geometry[size_t(first.first) + i] = {p[0], p[1], p[2], cloud->opacity[i], c[0], c[1], c[2], c[3],
                                                 c[4], c[5], k[0][0], k[0][1], k[0][2], 0.0f, 0.0f, 0.0f};
            for (size_t n = 0; n < (coefficients - 1) * 3; ++n) {
                const float v = std::clamp(k[1 + n / 3][n % 3], -65504.0f, 65504.0f); // the largest finite half
                packed[size_t(first.second) + size_t(i) * stride + n / 2] |= uint32_t(scenes::ibl::floatToHalf(v)) << (n % 2 * 16);
            }
        }
    }
    auto g = splatBuffer(geometry.size() * sizeof(geometry[0]), false, "splat geometry", std::as_bytes(std::span(geometry)));
    if (!g) {
        return std::unexpected(g.error());
    }
    gpuGeometry_ = *g;
    packed.resize(std::max<size_t>(packed.size(), 4)); // the minimum buffer size
    auto s = splatBuffer(packed.size() * sizeof(uint32_t), false, "splat SH", std::as_bytes(std::span(packed)));
    if (!s) {
        return std::unexpected(s.error());
    }
    gpuSh_ = *s;
    return {};
}

Result<void> SplatRenderer::prepareGpu(const SplatCamera& camera, int shDegree) {
    if (!gpuGeometry_ || !gpuSh_) {
        if (auto r = uploadClouds(); !r) {
            return r;
        }
    }
    if (!gpuRefs_) {
        std::vector<uint32_t> refs(std::max<size_t>(refs_.size(), 4));
        for (size_t i = 0; i < refs_.size(); ++i) {
            refs[i] = refs_[i].splat;
        }
        auto b = splatBuffer(refs.size() * sizeof(uint32_t), false, "splat refs", std::as_bytes(std::span(refs)));
        if (!b) {
            return std::unexpected(b.error());
        }
        gpuRefs_ = *b;
    }
    const uint32_t elements = lastDrawn_;
    if (elements > gpuElements_) {
        gpuElements_ = 0;
        const struct {
            BufferHandle* buffer;
            uint64_t stride;
            const char* name;
        } buffers[] = {{&gpuKeys_, 4, "splat keys"}, {&gpuOrder_, 4, "splat order"}, {&gpuViews_, sizeof(SplatView), "splat views"}};
        for (const auto& b : buffers) {
            if (*b.buffer) {
                dev_.destroy(*b.buffer);
                *b.buffer = {};
            }
            auto created = splatBuffer(elements * b.stride, false, b.name);
            if (!created) {
                return std::unexpected(created.error());
            }
            *b.buffer = *created;
        }
        if (gpuCopyViews_) {
            dev_.destroy(gpuCopyViews_);
            gpuCopyViews_ = {};
        }
        gpuElements_ = elements;
    }
    if (copySize_.width > 0 && !gpuCopyViews_) {
        auto created = splatBuffer(uint64_t(gpuElements_) * sizeof(SplatView), false, "splat views (transmission copy)");
        if (!created) {
            return std::unexpected(created.error());
        }
        gpuCopyViews_ = *created;
    }
    std::vector<SplatInstanceRow> rows;
    rows.reserve(visible_.size());
    uint32_t firstElement = 0;
    for (const Visible& v : visible_) { // in run order: the elements of a run are neighbours
        const Instance& in = instances_[v.instance];
        const SplatInstance frame = splatInstance(v.world, camera);
        warnTransforms(in.draw, frame);
        const SplatKeyFrame kf = splatKeyFrame(v.world, camera);
        SplatInstanceRow row{};
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 4; ++c) {
                row.key[r][c] = kf.world.at(r, c);
                row.world[r][c] = v.world.at(r, c);
                if (c < 3) {
                    row.viewWorld[r][c] = frame.viewWorld[r * 3 + c];
                    row.shRotation[r][c] = frame.shRotation[r * 3 + c];
                }
            }
        }
        row.firstElement = firstElement;
        row.firstRef = in.refFirst;
        row.firstSplat = in.geometryFirst;
        row.firstSh = in.shFirst;
        row.shStride = shUints(in.cloud->shDegree);
        row.shDegree = static_cast<uint32_t>(in.cloud->shDegree);
        row.drawable = frame.drawable ? 1 : 0;
        rows.push_back(row);
        firstElement += in.refCount;
    }
    if (rows.size() > gpuInstanceRows_) {
        if (gpuInstances_) {
            dev_.destroy(gpuInstances_);
            gpuInstances_ = {};
            gpuInstanceRows_ = 0;
        }
        auto b = splatBuffer(rows.size() * sizeof(SplatInstanceRow), true, "splat instances");
        if (!b) {
            return std::unexpected(b.error());
        }
        gpuInstances_ = *b;
        gpuInstanceRows_ = static_cast<uint32_t>(rows.size());
    }
    if (auto u = dev_.updateBuffer(gpuInstances_, std::as_bytes(std::span(rows))); !u) {
        return u;
    }

    PrepareCB data{};
    const scene::Mat4 &view = camera.view, &proj = camera.proj;
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            data.viewRows[r][c] = view.at(r, c);
        }
        data.cameraPosition[r] = camera.position[r];
        data.keyCamera[r] = camera.orthographic ? 0.0f : camera.position[r]; // splatKeyFrame
    }
    const float projX[4] = {proj.at(0, 0), proj.at(0, 2), proj.at(0, 3), camera.orthographic ? 1.0f : 0.0f};
    const float projY[4] = {proj.at(1, 1), proj.at(1, 2), proj.at(1, 3), camera.znear};
    const float projZ[4] = {proj.at(2, 2), proj.at(2, 3), camera.width, camera.height};
    std::memcpy(data.projX, projX, sizeof(projX));
    std::memcpy(data.projY, projY, sizeof(projY));
    std::memcpy(data.projZ, projZ, sizeof(projZ));
    data.counts[0] = elements;
    data.counts[1] = static_cast<uint32_t>(rows.size());
    data.counts[2] = static_cast<uint32_t>(std::clamp(shDegree, 0, 3));
    const auto makeGroup = [&](BindGroupHandle& out, BufferHandle views) -> Result<void> {
        const BufferBinding cb = dev_.allocTransient(sizeof(data), 256);
        if (!cb.buffer) {
            return std::unexpected(Error{2, "splat pass: allocTransient failed"});
        }
        std::memcpy(cb.cpu, &data, sizeof(data));
        BindGroupDesc gd;
        gd.pipeline = preparePipeline_;
        gd.space = 3;
        gd.entries = {{"PrepareParams", cb},
                      {"splatRefs", whole(gpuRefs_)},
                      {"splatInstances", whole(gpuInstances_)},
                      {"splatGeometry", whole(gpuGeometry_)},
                      {"splatSh", whole(gpuSh_)},
                      {"splatKeys", whole(gpuKeys_)},
                      {"splatOrder", whole(gpuOrder_)},
                      {"splatViews", whole(views)}};
        auto group = dev_.createBindGroup(gd);
        if (!group) {
            return std::unexpected(group.error());
        }
        out = *group;
        return {};
    };
    for (BindGroupHandle* g : {&prepareGroup_, &prepareCopyGroup_}) { // of a frame that was not recorded
        if (*g) {
            dev_.destroy(*g);
            *g = {};
        }
    }
    if (auto r = makeGroup(prepareGroup_, gpuViews_); !r || copySize_.width == 0) {
        return r;
    }
    data.projZ[2] = float(copySize_.width);
    data.projZ[3] = float(copySize_.height);
    return makeGroup(prepareCopyGroup_, gpuCopyViews_);
}

Result<void> SplatRenderer::recordSort(ICommandList& cmd) {
    const auto started = std::chrono::steady_clock::now();
    if (prepareCopyGroup_) { // the keys and the order it writes too are the same; the dispatch below writes them again
        BufferBarrier b[3] = {{gpuKeys_, BufferState::ShaderRead, BufferState::ShaderWrite},
                              {gpuOrder_, BufferState::ShaderRead, BufferState::ShaderWrite},
                              {gpuCopyViews_, BufferState::ShaderRead, BufferState::ShaderWrite}};
        cmd.barrier(b);
        cmd.setPipeline(preparePipeline_);
        cmd.setBindGroup(3, prepareCopyGroup_);
        cmd.dispatch((lastDrawn_ + 255) / 256, 1, 1);
        dev_.destroy(prepareCopyGroup_);
        prepareCopyGroup_ = {};
        for (BufferBarrier& x : b) {
            std::swap(x.before, x.after);
        }
        cmd.barrier(b);
    }
    BufferBarrier barriers[3];
    const BufferHandle written[3] = {gpuKeys_, gpuOrder_, gpuViews_};
    for (int i = 0; i < 3; ++i) {
        barriers[i] = {written[i], BufferState::ShaderRead, BufferState::ShaderWrite};
    }
    cmd.barrier(barriers);
    cmd.setPipeline(preparePipeline_);
    cmd.setBindGroup(3, prepareGroup_);
    cmd.dispatch((lastDrawn_ + 255) / 256, 1, 1);
    dev_.destroy(prepareGroup_); // deferred until the GPU is done with this frame
    prepareGroup_ = {};
    for (BufferBarrier& b : barriers) {
        std::swap(b.before, b.after);
    }
    cmd.barrier(barriers);
    for (const Run& run : runs_) {
        if (auto r = sorter_->record(cmd, gpuKeys_, gpuOrder_, run.first, run.count); !r) {
            return std::unexpected(Error{r.error().exitCode, r.error().message + kLowerBudget});
        }
    }
    lastCpuMs_ += millisecondsSince(started);
    return {};
}

FgTexture SplatRenderer::createLayer(FrameGraph& graph, FgSize size) const {
    TextureDesc td;
    td.width = size.width;
    td.height = size.height;
    td.format = kTargetFormat;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled;
    return graph.create("splat layer", td);
}

Result<void> SplatRenderer::record(FgContext& c, const Run& run, FgTexture colorTexture, FgTexture depthTexture,
                                   FgTexture layerTexture, const Output& output) {
    // The space the colour target blends in: gamma-encoded values (UNORM, the shaders encode) or linear (sRGB format).
    const bool srgb = run.colorSpace == asset::SplatColorSpace::SrgbRec709Display;
    const FgSize size{width_, height_};
    if (output.linearOutput) {
        return drawRun(c, run, {colorTexture, depthTexture, layerTexture, size, compositeLinear_, false}, linearMode(run, output),
                       output.exposure);
    }
    return drawRun(c, run, {colorTexture, depthTexture, layerTexture, size, composite_.pipeline, false},
                   {output.gammaEncode ? (srgb ? 0u : 1u) : (srgb ? 2u : 0u), 0}, 0.0f);
}

Result<void> SplatRenderer::recordIntoCopy(FgContext& c, const Run& run, FgTexture copy, FgTexture copyDepth, FgTexture layer,
                                           FgSize size, const Output& output) {
    return drawRun(c, run, {copy, copyDepth, layer, size, compositeCopy_, true}, linearMode(run, output), output.exposure);
}

Result<void> SplatRenderer::drawRun(FgContext& c, const Run& run, const Target& t, const std::array<uint32_t, 2>& mode, float exposure) {
    ICommandList& cmd = c.cmd();
    const TextureHandle color = c.texture(t.color), depth = c.texture(t.depth), layer = c.texture(t.layer);
    const BufferBinding cb = dev_.allocTransient(sizeof(CompositeCB), 256);
    if (!cb.buffer) {
        return std::unexpected(Error{2, "splat pass: allocTransient failed"});
    }
    const CompositeCB data{{mode[0], mode[1], 0, 0}, {exposure, 0, 0, 0}};
    std::memcpy(cb.cpu, &data, sizeof(data));
    BindGroupDesc gd;
    gd.pipeline = t.composite;
    gd.space = 0;
    gd.entries = {{"SplatComposite", cb}, {"splatLayer", layer}};
    auto group = dev_.createBindGroup(gd);
    if (!group) {
        return std::unexpected(group.error());
    }
    BindGroupHandle drawGroup; // GPU path
    if (gpuFrame_) {
        const uint32_t draw[4] = {run.first, 0, 0, 0};
        const BufferBinding db = dev_.allocTransient(sizeof(draw), 256);
        if (!db.buffer) {
            dev_.destroy(*group);
            return std::unexpected(Error{2, "splat pass: allocTransient failed"});
        }
        std::memcpy(db.cpu, draw, sizeof(draw));
        BindGroupDesc dd;
        dd.pipeline = gpuSplat_.pipeline;
        dd.space = 3;
        dd.entries = {{"SplatDraw", db}, {"splatOrder", whole(gpuOrder_)}, {"splatViews", whole(t.copy ? gpuCopyViews_ : gpuViews_)}};
        auto g = dev_.createBindGroup(dd);
        if (!g) {
            dev_.destroy(*group);
            return std::unexpected(g.error());
        }
        drawGroup = *g;
    }
    const Viewport viewport{0.0f, 0.0f, float(t.size.width), float(t.size.height), 0.0f, 1.0f};
    const Rect scissor{0, 0, t.size.width, t.size.height};

    attachmentBarrier(cmd, color, depth);
    RenderPassDesc splats;
    splats.colors.push_back({layer, LoadOp::Clear, StoreOp::Store, {0.0f, 0.0f, 0.0f, 0.0f}});
    splats.depth.texture = depth;
    splats.depth.load = LoadOp::Load;
    splats.depth.store = StoreOp::Store;
    cmd.beginRenderPass(splats);
    cmd.setViewport(viewport);
    cmd.setScissor(scissor);
    if (gpuFrame_) {
        cmd.setPipeline(gpuSplat_.pipeline);
        cmd.setBindGroup(3, drawGroup);
    } else {
        cmd.setPipeline(splat_.pipeline);
        cmd.setVertexBuffer(0, t.copy ? copyViews_ : views_, uint64_t(run.first) * sizeof(SplatView));
    }
    cmd.draw(6, run.count, 0, 0);
    cmd.endRenderPass();

    const TextureBarrier toRead{layer, ResourceState::RenderTarget, ResourceState::ShaderRead};
    cmd.barrier({&toRead, 1});
    RenderPassDesc over;
    over.colors.push_back({color, LoadOp::Load, StoreOp::Store, {}});
    cmd.beginRenderPass(over);
    cmd.setViewport(viewport);
    cmd.setScissor(scissor);
    cmd.setPipeline(t.composite);
    cmd.setBindGroup(0, *group);
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    attachmentBarrier(cmd, color, depth);
    dev_.destroy(*group); // deferred until the GPU is done with this frame
    if (drawGroup) {
        dev_.destroy(drawGroup);
    }
    return {};
}

} // namespace eng::renderer
