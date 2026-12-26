// The HDR path (plan F8 Task 3). See PostChain.h.
#include "PostChain.h"

#include "RenderSettings.h"
#include "core/Log.h"
#include "rhi/ShaderLibrary.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <string>

namespace eng::renderer {

using namespace rhi;

namespace {

struct TonemapCB { // tonemap_pass.hlsl
    float params[4];
    uint32_t flags[4];
};
struct UpscaleCB { // upscale.hlsl
    uint32_t sizes[4];
    uint32_t mode[4];
};
enum : uint32_t { kBilinear = 0, kCatmullRom = 1, kBox = 2, kCopy = 3 };

bool catmullRomFromCVar() {
    const std::string& v = renderCVars().upscaleFilter->getString();
    if (v == "Bilinear") {
        return false;
    }
    if (v != "CatmullRom") {
        static std::set<std::string> warned;
        if (warned.insert(v).second) {
            ENG_LOG_WARN("r.Upscale.Filter '{}' is not CatmullRom | Bilinear; CatmullRom is used", v);
        }
    }
    return true;
}

TextureDesc hdrTexture(FgSize size) {
    TextureDesc d;
    d.width = size.width;
    d.height = size.height;
    d.format = Format::RGBA16_FLOAT;
    d.usage = TextureUsage::RenderTarget | TextureUsage::Sampled;
    return d;
}

} // namespace

PostSettings resolvePostSettings(const DeviceCaps& caps) {
    const RenderCVars& c = renderCVars();
    const bool t0 = caps.tier == 0;
    PostSettings s;
    s.taa = !t0 && c.taaEnable->getBool();
    s.forceHdr = c.hdrForce->getBool();
    s.bloomQuality = static_cast<uint32_t>(std::clamp(c.bloomQuality->getInt(), 0, t0 ? 1 : 3));
    s.screenPercentage = static_cast<uint32_t>(std::clamp(c.screenPercentage->getInt(), 25, 200));
    s.catmullRom = catmullRomFromCVar() && !t0;
    return s;
}

FgSize renderSize(FgSize output, uint32_t screenPercentage) {
    const auto scaled = [&](uint32_t v) {
        return static_cast<uint32_t>(std::clamp<uint64_t>((uint64_t(v) * screenPercentage + 99) / 100, 1, 16384));
    };
    return {scaled(output.width), scaled(output.height)};
}

Result<std::unique_ptr<PostChain>> PostChain::create(IDevice& device, const std::filesystem::path& shaderDir) {
    std::unique_ptr<PostChain> p(new PostChain(device));
    if (auto r = p->load(p->tonemap_, shaderDir, "tonemap_pass"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = p->load(p->upscale_, shaderDir, "upscale"); !r) {
        return std::unexpected(r.error());
    }
    return p;
}

PostChain::~PostChain() {
    for (Pass* p : {&tonemap_, &upscale_}) {
        for (const auto& [format, pipeline] : p->pipelines) {
            dev_.destroy(pipeline);
        }
        for (const Handle h : {Handle(p->ps), Handle(p->vs)}) {
            if (h.id) {
                dev_.destroy(h);
            }
        }
    }
}

Result<void> PostChain::load(Pass& pass, const std::filesystem::path& shaderDir, const char* shader) {
    const DeviceCaps& caps = dev_.caps();
    for (const auto& [entry, out] : {std::pair{"VSMain", &pass.vs}, std::pair{"PSMain", &pass.ps}}) {
        auto blob = ShaderLibrary::load(shaderDir, shader, entry, caps.backend, caps.tier == 0 ? "default-t0" : "default");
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

Result<PipelineHandle> PostChain::pipeline(Pass& pass, Format format, const char* name) {
    if (const auto it = pass.pipelines.find(format); it != pass.pipelines.end()) {
        return it->second;
    }
    GraphicsPipelineDesc pd;
    pd.vs = pass.vs;
    pd.ps = pass.ps;
    pd.raster.cull = CullMode::None;
    pd.depth = {false, false, CompareOp::Always};
    pd.colorFormats = {format};
    pd.debugName = name;
    auto p = dev_.createGraphicsPipeline(pd);
    if (!p) {
        return std::unexpected(p.error());
    }
    pass.pipelines.emplace(format, *p);
    return *p;
}

Result<void> PostChain::draw(FgContext& c, PipelineHandle pipeline, FgTexture target, const char* cbuffer,
                             std::span<const std::byte> constants, FgTexture source) {
    const FgSize size = c.size(target);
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
    gd.entries = {{cbuffer, cb}, {"sceneColor", c.texture(source)}};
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

Result<FgTexture> PostChain::addCopy(FrameGraph& graph, FgTexture source, FgSize size, const char* name,
                                     FgTexture target) {
    auto p = pipeline(upscale_, Format::RGBA16_FLOAT, "upscale");
    if (!p) {
        return std::unexpected(p.error());
    }
    const UpscaleCB cb{{size.width, size.height, size.width, size.height}, {kCopy, 0, 0, 0}};
    const FgTexture out = target ? target : graph.create(name, hdrTexture(size));
    graph.raster(name, [this, p = *p, out, cb, source](FgContext& c) {
             return draw(c, p, out, "Upscale", std::as_bytes(std::span(&cb, 1)), source);
         })
        .color(out, FgLoad::DontCare)
        .read(source);
    return out;
}

Result<void> PostChain::addPasses(FrameGraph& graph, const UpscalerInputs& in, FgTexture target, Format targetFormat,
                                  const PostSettings& settings, const FrameParams& frame) {
    FgTexture color = in.color;
    if (in.renderSize != in.outputSize) {
        auto p = pipeline(upscale_, Format::RGBA16_FLOAT, "upscale");
        if (!p) {
            return std::unexpected(p.error());
        }
        const bool larger = in.renderSize.width > in.outputSize.width || in.renderSize.height > in.outputSize.height;
        const UpscaleCB cb{{in.renderSize.width, in.renderSize.height, in.outputSize.width, in.outputSize.height},
                           {larger ? kBox : settings.catmullRom ? kCatmullRom : kBilinear, 0, 0, 0}};
        const FgTexture out = graph.create("scene color, output size", hdrTexture(in.outputSize));
        graph.raster("upscale", [this, p = *p, out, cb, source = color](FgContext& c) {
                 return draw(c, p, out, "Upscale", std::as_bytes(std::span(&cb, 1)), source);
             })
            .color(out, FgLoad::DontCare)
            .read(color);
        color = out;
    }
    auto p = pipeline(tonemap_, targetFormat, "tonemap");
    if (!p) {
        return std::unexpected(p.error());
    }
    const TonemapCB cb{{in.exposure, 0, 0, 0}, {frame.gammaEncode ? 1u : 0u, frame.tonemap, 0, 0}};
    graph.raster("tonemap", [this, p = *p, target, cb, color](FgContext& c) {
             return draw(c, p, target, "TonemapPass", std::as_bytes(std::span(&cb, 1)), color);
         })
        .color(target, FgLoad::DontCare)
        .read(color);
    return {};
}

Result<FgSize> addScenePasses(FrameGraph& graph, ModelRenderer& model, std::unique_ptr<PostChain>& post,
                              const std::filesystem::path& shaderDir, FgTexture target, Format targetFormat, FgSize output,
                              const FrameParams& frame, const PostSettings& settings) {
    if (!settings.hdrPath()) {
        model.resize(output.width, output.height);
        if (auto r = model.addPasses(graph, target, frame); !r) {
            return std::unexpected(r.error());
        }
        return output;
    }
    if (!post) {
        auto p = PostChain::create(model.device(), shaderDir);
        if (!p) {
            return std::unexpected(p.error());
        }
        post = std::move(*p);
    }
    UpscalerInputs in;
    in.outputSize = output;
    const uint32_t limit = model.device().caps().maxTexture2D; // 8192 on T0; 0 = not known
    in.renderSize = renderSize(output, settings.screenPercentage);
    if (limit != 0) {
        in.renderSize = {std::min(in.renderSize.width, limit), std::min(in.renderSize.height, limit)};
    }
    in.color = graph.create("scene color", hdrTexture(in.renderSize));
    model.resize(in.renderSize.width, in.renderSize.height);
    FrameParams scene = frame;
    scene.linearOutput = true;
    if (settings.opaqueColor) {
        scene.copyColor = [&graph, &post, size = in.renderSize](FgTexture color) {
            return post->addCopy(graph, color, size, "opaque color");
        };
    }
    if (auto r = model.addPasses(graph, in.color, scene); !r) {
        return std::unexpected(r.error());
    }
    in.depth = model.sceneDepth();
    in.motion = model.motion();
    in.jitterPixels = frame.jitterPixels;
    in.reset = model.motionReset();
    in.exposure = frame.exposure;
    in.znear = frame.znear;
    in.zfar = frame.zfar;
    in.yfov = frame.yfov;
    if (auto r = post->addPasses(graph, in, target, targetFormat, settings, frame); !r) {
        return std::unexpected(r.error());
    }
    return in.renderSize;
}

} // namespace eng::renderer
