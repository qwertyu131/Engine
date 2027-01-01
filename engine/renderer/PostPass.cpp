// Full-screen post passes (plan F8). See PostPass.h.
#include "PostPass.h"

#include "rhi/ShaderLibrary.h"

#include <cstring>
#include <utility>

namespace eng::renderer {

using namespace rhi;

TextureDesc postTexture(FgSize size, Format format) {
    TextureDesc d;
    d.width = size.width;
    d.height = size.height;
    d.format = format;
    d.usage = TextureUsage::RenderTarget | TextureUsage::Sampled;
    return d;
}

PostPass::~PostPass() {
    for (const auto& [format, pipeline] : pipelines_) {
        dev_.destroy(pipeline);
    }
    for (const Handle h : {Handle(ps_), Handle(vs_)}) {
        if (h.id) {
            dev_.destroy(h);
        }
    }
}

Result<void> PostPass::load(const std::filesystem::path& shaderDir, const char* shader) {
    const DeviceCaps& caps = dev_.caps();
    shader_ = shader;
    for (const auto& [entry, out] : {std::pair{"VSMain", &vs_}, std::pair{"PSMain", &ps_}}) {
        auto blob = ShaderLibrary::load(shaderDir, shader, entry, caps, tierKey(caps, "default"));
        if (!blob) {
            return std::unexpected(blob.error());
        }
        auto s = dev_.createShader(*blob);
        if (!s) {
            return std::unexpected(s.error());
        }
        *out = *s;
    }
    return {};
}

Result<void> PostPass::draw(FgContext& c, PipelineHandle pipeline, FgTexture target, const std::string& cbuffer,
                            std::span<const std::byte> constants, const std::vector<PostInput>& inputs, std::optional<FgSize> part) {
    const FgSize size = part.value_or(c.size(target));
    if (size.width == 0 || size.height == 0) {
        return std::unexpected(Error{2, "post pass: the target was imported without its size"});
    }
    const BufferBinding cb = dev_.allocTransient(constants.size(), 256);
    if (!cb.buffer) {
        return std::unexpected(Error{2, "post pass: allocTransient failed"});
    }
    std::memcpy(cb.cpu, constants.data(), constants.size());
    BindGroupDesc gd;
    gd.pipeline = pipeline;
    gd.space = 0;
    gd.entries = {{cbuffer, cb}};
    for (const PostInput& i : inputs) {
        if (const FgTexture* t = std::get_if<FgTexture>(&i.value)) {
            gd.entries.push_back({i.name, c.texture(*t)});
        } else {
            gd.entries.push_back({i.name, std::get<SamplerHandle>(i.value)});
        }
    }
    auto group = dev_.createBindGroup(gd);
    if (!group) {
        return std::unexpected(group.error());
    }
    ICommandList& cmd = c.cmd();
    cmd.setViewport({0.0f, 0.0f, float(size.width), float(size.height), 0.0f, 1.0f});
    cmd.setScissor({0, 0, size.width, size.height});
    cmd.setPipeline(pipeline);
    cmd.setBindGroup(0, *group);
    cmd.draw(3, 1, 0, 0);
    dev_.destroy(*group); // deferred until the GPU is done with this frame
    return {};
}

Result<void> PostPass::add(FrameGraph& graph, std::string_view name, FgTexture target, Format format, std::string cbuffer,
                           std::span<const std::byte> constants, std::vector<PostInput> inputs, std::function<void()> done,
                           std::optional<FgSize> part) {
    auto it = pipelines_.find(format);
    if (it == pipelines_.end()) {
        GraphicsPipelineDesc pd;
        pd.vs = vs_;
        pd.ps = ps_;
        pd.raster.cull = CullMode::None;
        pd.depth = {false, false, CompareOp::Always};
        pd.colorFormats = {format};
        pd.debugName = shader_;
        auto p = dev_.createGraphicsPipeline(pd);
        if (!p) {
            return std::unexpected(p.error());
        }
        it = pipelines_.emplace(format, *p).first;
    }
    std::vector<FgTexture> reads;
    for (const PostInput& i : inputs) {
        if (const FgTexture* t = std::get_if<FgTexture>(&i.value)) {
            reads.push_back(*t);
        }
    }
    FgPassBuilder pass =
        graph.raster(name, [this, pipeline = it->second, target, cbuffer = std::move(cbuffer),
                            data = std::vector<std::byte>(constants.begin(), constants.end()), inputs = std::move(inputs),
                            done = std::move(done), part](FgContext& c) -> Result<void> {
            Result<void> r = draw(c, pipeline, target, cbuffer, data, inputs, part);
            if (r && done) {
                done();
            }
            return r;
        });
    pass.color(target, part ? FgLoad::Clear : FgLoad::DontCare, {0.0f, 0.0f, 0.0f, 1.0f});
    for (const FgTexture t : reads) {
        pass.read(t);
    }
    return {};
}

} // namespace eng::renderer
