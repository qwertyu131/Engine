// Motion vectors (plan F8 Task 4). See Velocity.h.
#include "Velocity.h"

#include "rhi/ShaderLibrary.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace eng::renderer {

using namespace rhi;

namespace {

struct CameraCB { // camera.hlsl CameraMotion
    float reproject[16];
    float reprojectBackground[16];
    float params[4];
};
struct VelocityCB { // velocity.hlsl Velocity
    float rasterViewProj[16];
    float currentViewProj[16];
    float previousViewProj[16];
    float previousWorld[16];
};

using Matrix = std::array<double, 16>; // column-major

Matrix toDouble(const std::array<float, 16>& m) {
    Matrix d;
    std::copy(m.begin(), m.end(), d.begin());
    return d;
}

Matrix multiply(const Matrix& a, const Matrix& b) {
    Matrix x{};
    for (size_t c = 0; c < 4; ++c) {
        for (size_t r = 0; r < 4; ++r) {
            for (size_t k = 0; k < 4; ++k) {
                x[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k];
            }
        }
    }
    return x;
}

// Gauss-Jordan with partial pivoting; nullopt for a singular matrix.
std::optional<Matrix> inverse(Matrix a) {
    Matrix b{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (size_t i = 0; i < 4; ++i) { // column i
        size_t p = i;
        for (size_t r = i + 1; r < 4; ++r) {
            p = std::abs(a[i * 4 + r]) > std::abs(a[i * 4 + p]) ? r : p;
        }
        const double pivot = a[i * 4 + p];
        if (!(std::abs(pivot) > 0.0) || !std::isfinite(pivot)) {
            return std::nullopt;
        }
        for (size_t c = 0; c < 4; ++c) {
            std::swap(a[c * 4 + i], a[c * 4 + p]);
            std::swap(b[c * 4 + i], b[c * 4 + p]);
            a[c * 4 + i] /= pivot;
            b[c * 4 + i] /= pivot;
        }
        for (size_t r = 0; r < 4; ++r) {
            const double f = a[i * 4 + r];
            if (r == i || f == 0.0) {
                continue;
            }
            for (size_t c = 0; c < 4; ++c) {
                a[c * 4 + r] -= f * a[c * 4 + i];
                b[c * 4 + r] -= f * b[c * 4 + i];
            }
        }
    }
    return b;
}

std::array<float, 16> toFloat(const Matrix& d) {
    std::array<float, 16> m;
    std::transform(d.begin(), d.end(), m.begin(), [](double v) { return static_cast<float>(v); });
    return m;
}

} // namespace

Reprojection reprojection(const std::array<float, 16>& viewProj, const std::array<float, 16>& prevViewProj) {
    const std::array<float, 16> identity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const std::optional<Matrix> toWorld = viewProj == prevViewProj ? std::nullopt : inverse(toDouble(viewProj));
    if (!toWorld) {
        return {identity, identity};
    }
    const Matrix previous = toDouble(prevViewProj);
    const Matrix points = multiply(previous, *toWorld);
    // The eye is the one point with clip x = y = w = 0: the third column of the inverse. An orthographic camera has none
    // (its w is 0): the background then moves as the far plane does.
    const Matrix& m = *toWorld;
    const std::array<double, 4> eye{m[8], m[9], m[10], m[11]};
    const double size = std::sqrt(eye[0] * eye[0] + eye[1] * eye[1] + eye[2] * eye[2]);
    if (!(std::abs(eye[3]) > 1e-9 * size)) {
        return {toFloat(points), toFloat(points)};
    }
    // World point X -> direction X.xyz - eye X.w, w = 0.
    Matrix direction{};
    for (size_t k = 0; k < 3; ++k) {
        direction[k * 4 + k] = 1.0;
        direction[12 + k] = -eye[k] / eye[3];
    }
    return {toFloat(points), toFloat(multiply(previous, multiply(direction, m)))};
}

Result<std::unique_ptr<VelocityPass>> VelocityPass::create(IDevice& device, const std::filesystem::path& shaderDir) {
    std::unique_ptr<VelocityPass> v(new VelocityPass(device));
    v->shaderDir_ = shaderDir;
    if (auto r = v->load(v->camera_, "camera", "default"); !r) {
        return std::unexpected(r.error());
    }
    GraphicsPipelineDesc pd;
    pd.vs = v->camera_.vs;
    pd.ps = v->camera_.ps;
    pd.depth = {false, false, CompareOp::Always};
    pd.colorFormats = {Format::RG16_FLOAT};
    pd.debugName = "camera motion";
    auto p = device.createGraphicsPipeline(pd);
    if (!p) {
        return std::unexpected(p.error());
    }
    v->cameraPipeline_ = *p;
    return v;
}

VelocityPass::~VelocityPass() {
    const auto destroy = [this](Handle h) {
        if (h.id) {
            dev_.destroy(h);
        }
    };
    for (const auto& [key, b] : buffers_) {
        for (const Buffer* x : {&b.joints, &b.weights, &b.vertices}) {
            destroy(x->handle);
        }
    }
    for (const auto& [key, p] : pipelines_) {
        destroy(p);
    }
    destroy(cameraPipeline_);
    for (const auto& [key, s] : shaders_) {
        destroy(s.vs);
        destroy(s.ps);
    }
    destroy(camera_.vs);
    destroy(camera_.ps);
}

Result<void> VelocityPass::load(Shaders& out, const char* shader, const std::string& key) {
    auto vs = ShaderLibrary::load(shaderDir_, shader, "VSMain", dev_.caps().backend, key);
    if (!vs) {
        return std::unexpected(vs.error());
    }
    auto ps = ShaderLibrary::load(shaderDir_, shader, "PSMain", dev_.caps().backend, key);
    if (!ps) {
        return std::unexpected(ps.error());
    }
    auto layouts = deriveBindGroupLayouts(vs->reflection, ps->reflection);
    if (!layouts) {
        return std::unexpected(layouts.error());
    }
    out.layouts = std::move(*layouts);
    for (const auto& [blob, handle] : {std::pair{&*vs, &out.vs}, std::pair{&*ps, &out.ps}}) {
        auto s = dev_.createShader(*blob);
        if (!s) {
            return std::unexpected(s.error());
        }
        *handle = *s;
    }
    return {};
}

Result<PipelineHandle> VelocityPass::pipeline(const VelocityDraw& draw, const DrawItem& item) {
    const FrontFace front = item.flipWinding ? FrontFace::Clockwise : FrontFace::CounterClockwise; // as the main pass
    const PipelineKey key{draw.key.groups, draw.cull, front, item.prim->topology};
    if (const auto it = pipelines_.find(key); it != pipelines_.end()) {
        return it->second;
    }
    Shaders& s = shaders_[draw.key.groups];
    if (!s.ps) {
        if (auto r = load(s, "velocity", draw.key.name(kVelocityAxes)); !r) {
            return std::unexpected(r.error());
        }
    }
    GraphicsPipelineDesc pd;
    pd.vs = s.vs;
    pd.ps = s.ps;
    pd.vertexLayout = draw.layout;
    // The previous position is a second binding of stream 0: the same buffer, or the last frame's CPU-deformed vertices.
    pd.vertexLayout.attributes.push_back({"PREVIOUS_POSITION", Format::RGB32_FLOAT,
                                          static_cast<uint32_t>(pd.vertexLayout.buffers.size()), offsetof(PbrVertex, position)});
    pd.vertexLayout.buffers.push_back({sizeof(PbrVertex), false});
    pd.topology = item.prim->topology;
    pd.raster.cull = draw.cull;
    pd.raster.frontFace = front;
    pd.depth = {true, false, CompareOp::LessEqual};
    pd.colorFormats = {Format::RG16_FLOAT};
    pd.depthFormat = Format::D32_FLOAT;
    pd.debugName = "motion " + draw.key.name(kVelocityAxes);
    auto p = dev_.createGraphicsPipeline(pd);
    if (!p) {
        return std::unexpected(p.error());
    }
    pipelines_.emplace(key, *p);
    return *p;
}

Result<void> VelocityPass::upload(Buffer& buffer, std::span<const std::byte> data, BufferUsage usage, const char* name) {
    if (buffer.handle && buffer.size >= data.size()) {
        return dev_.updateBuffer(buffer.handle, data);
    }
    if (buffer.handle) {
        dev_.destroy(buffer.handle);
        buffer = {};
    }
    BufferDesc bd;
    bd.size = data.size();
    bd.usage = usage;
    bd.dynamic = true;
    bd.debugName = name;
    auto b = dev_.createBuffer(bd, data);
    if (!b) {
        return std::unexpected(b.error());
    }
    buffer = {*b, bd.size};
    return {};
}

Result<BindGroupHandle> VelocityPass::group(PipelineHandle pipeline, const Shaders& shaders, uint32_t space,
                                            const std::map<std::string, Resource>& resources) {
    for (const BindGroupLayout& l : shaders.layouts) {
        if (l.space != space) {
            continue;
        }
        BindGroupDesc d;
        d.pipeline = pipeline;
        d.space = space;
        for (const BindGroupLayoutEntry& e : l.entries) {
            const auto it = resources.find(e.name);
            if (it == resources.end()) {
                return std::unexpected(Error{2, std::format("motion vectors: no resource for space {} {}", space, e.name)});
            }
            d.entries.push_back({e.name, it->second});
        }
        return dev_.createBindGroup(d);
    }
    return BindGroupHandle{};
}

void VelocityPass::keepPrevious(uint32_t draw, uint32_t primitive, PreviousPose pose) {
    kept_.try_emplace({draw, primitive}, std::move(pose));
}

void VelocityPass::resetHistory() {
    kept_.clear();
    std::fill(drawn_.begin(), drawn_.end(), uint64_t(0));
}

Result<FgTexture> VelocityPass::addPasses(FrameGraph& graph, FgTexture depth, FgSize size, const MotionFrame& motion,
                                          std::span<const DrawItem> opaque,
                                          const std::function<VelocityDraw(const DrawItem&)>& describe) {
    struct Prepared {
        PipelineHandle pipeline;
        std::array<BindGroupHandle, 4> groups{};
        BufferHandle previousVertices;
        DrawItem item;
        uint32_t slot = 0; // of the previous position
    };
    struct Frame { // held by the callbacks
        explicit Frame(IDevice& d) : dev(d) {}
        ~Frame() { // deferred until the GPU is done with this frame
            for (const Prepared& p : draws) {
                for (const BindGroupHandle g : p.groups) {
                    if (g) {
                        dev.destroy(g);
                    }
                }
            }
        }
        Frame(const Frame&) = delete;
        Frame& operator=(const Frame&) = delete;
        IDevice& dev;
        std::vector<Prepared> draws;
    };
    const auto f = std::make_shared<Frame>(dev_);

    MotionFrame m = motion;
    if (m.reset) {
        m.prevViewProj = m.viewProj;
        kept_.clear();
    }
    std::array<float, 16> raster = m.viewProj;
    const std::array<float, 2> jitter{2.0f * m.jitterPixels[0] / float(size.width), -2.0f * m.jitterPixels[1] / float(size.height)};
    for (size_t c = 0; c < 4; ++c) { // applyJitter, on the product
        raster[c * 4] += jitter[0] * raster[c * 4 + 3];
        raster[c * 4 + 1] += jitter[1] * raster[c * 4 + 3];
    }
    movedDraws_ = 0;
    ++frame_;
    for (const DrawItem& item : opaque) {
        if (item.draw >= drawn_.size()) {
            drawn_.resize(size_t(item.draw) + 1, 0);
        }
        const bool history = drawn_[item.draw] == frame_ - 1;
        const auto kept = history ? kept_.find({item.draw, item.primitive}) : kept_.end();
        if (kept == kept_.end()) {
            continue;
        }
        const PreviousPose& pose = kept->second;
        // A draw that is skinned and morphed reads 5 storage buffers in the vertex stage; Vulkan guarantees 4 (plan F11
        // Task 5). Such a device gives it the camera's motion only, as a draw without history.
        if (!pose.joints.empty() && !pose.weights.empty() && dev_.caps().maxBindingsPerStage.storage < 5) {
            continue;
        }
        VelocityDraw draw = describe(item);
        auto pipe = pipeline(draw, item);
        if (!pipe) {
            return std::unexpected(pipe.error());
        }
        const auto bytes = [](const auto& v) { return std::as_bytes(std::span(v)); };
        Buffers& b = buffers_[kept->first];
        const auto previous = [&](const std::vector<float>& data, Buffer& buffer, const char* name) -> Result<void> {
            if (data.empty()) { // not a skinned / morphed draw
                return {};
            }
            if (auto r = upload(buffer, bytes(data), BufferUsage::Storage, name); !r) {
                return r;
            }
            BufferBinding binding;
            binding.buffer = buffer.handle;
            draw.resources[name] = binding;
            return {};
        };
        if (auto r = previous(pose.joints, b.joints, "previousJointMatrices"); !r) {
            return std::unexpected(r.error());
        }
        if (auto r = previous(pose.weights, b.weights, "previousMorphTargetWeights"); !r) {
            return std::unexpected(r.error());
        }
        if (!pose.vertices.empty()) {
            if (auto r = upload(b.vertices, bytes(pose.vertices), BufferUsage::Vertex, "previous CPU-deformed vertices"); !r) {
                return std::unexpected(r.error());
            }
        }
        const BufferBinding cb = dev_.allocTransient(sizeof(VelocityCB), 256);
        if (!cb.buffer) {
            return std::unexpected(Error{2, "motion vectors: allocTransient failed"});
        }
        VelocityCB data;
        std::memcpy(data.rasterViewProj, raster.data(), 64);
        std::memcpy(data.currentViewProj, m.viewProj.data(), 64);
        std::memcpy(data.previousViewProj, m.prevViewProj.data(), 64);
        std::memcpy(data.previousWorld, pose.object.world, 64);
        std::memcpy(cb.cpu, &data, sizeof(data));
        draw.resources["Velocity"] = cb;
        Prepared& p = f->draws.emplace_back();
        p.pipeline = *pipe;
        p.item = item;
        p.slot = static_cast<uint32_t>(draw.layout.buffers.size());
        p.previousVertices = pose.vertices.empty() ? item.vertices : b.vertices.handle;
        for (const uint32_t space : {0u, 2u, 3u}) {
            auto g = group(*pipe, shaders_.at(draw.key.groups), space, draw.resources);
            if (!g) {
                return std::unexpected(g.error());
            }
            p.groups[space] = *g;
        }
        ++movedDraws_;
    }
    for (const DrawItem& item : opaque) {
        drawn_[item.draw] = frame_;
    }
    kept_.clear();

    TextureDesc td;
    td.width = size.width;
    td.height = size.height;
    td.format = Format::RG16_FLOAT;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled;
    const FgTexture out = graph.create("motion", td);
    const Reprojection r = reprojection(m.viewProj, m.prevViewProj);
    CameraCB camera;
    std::memcpy(camera.reproject, r.points.data(), 64);
    std::memcpy(camera.reprojectBackground, r.background.data(), 64);
    camera.params[0] = 1.0f / float(size.width);
    camera.params[1] = 1.0f / float(size.height);
    camera.params[2] = jitter[0];
    camera.params[3] = jitter[1];
    graph.raster("motion.camera", [this, camera, depth, size](FgContext& c) -> Result<void> {
             const BufferBinding cb = dev_.allocTransient(sizeof(camera), 256);
             if (!cb.buffer) {
                 return std::unexpected(Error{2, "motion vectors: allocTransient failed"});
             }
             std::memcpy(cb.cpu, &camera, sizeof(camera));
             auto g = group(cameraPipeline_, camera_, 0, {{"CameraMotion", cb}, {"sceneDepth", c.texture(depth)}});
             if (!g) {
                 return std::unexpected(g.error());
             }
             ICommandList& cmd = c.cmd();
             cmd.setViewport({0.0f, 0.0f, float(size.width), float(size.height), 0.0f, 1.0f});
             cmd.setScissor({0, 0, size.width, size.height});
             cmd.setPipeline(cameraPipeline_);
             cmd.setBindGroup(0, *g);
             cmd.draw(3, 1, 0, 0);
             dev_.destroy(*g);
             return {};
         })
        .color(out, FgLoad::DontCare)
        .read(depth);
    if (!f->draws.empty()) {
        graph.raster("motion.draws", [f, size](FgContext& c) -> Result<void> {
                 ICommandList& cmd = c.cmd();
                 cmd.setViewport({0.0f, 0.0f, float(size.width), float(size.height), 0.0f, 1.0f});
                 cmd.setScissor({0, 0, size.width, size.height});
                 for (const Prepared& p : f->draws) {
                     cmd.setPipeline(p.pipeline);
                     for (const uint32_t space : {0u, 2u, 3u}) {
                         if (p.groups[space]) {
                             cmd.setBindGroup(space, p.groups[space]);
                         }
                     }
                     cmd.setVertexBuffer(0, p.item.vertices, 0);
                     if (p.item.skinned) {
                         cmd.setVertexBuffer(1, p.item.prim->skin, 0);
                     }
                     cmd.setVertexBuffer(p.slot, p.previousVertices, 0);
                     cmd.setIndexBuffer(p.item.prim->indices, IndexType::Uint32, 0);
                     cmd.drawIndexed(p.item.prim->indexCount, 1, 0, 0, 0);
                 }
                 return {};
             })
            .color(out, FgLoad::Load)
            .depth(depth, FgLoad::Load);
    }
    return out;
}

} // namespace eng::renderer
