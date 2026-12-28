// Transmission pass (plan F6 Task 7). See Transmission.h.
#include "Transmission.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace eng::renderer {

using namespace rhi;

TransmissionSettings transmissionSettings(int quality, bool referenceMode, int tier) {
    const int q = referenceMode ? 3 : std::clamp(quality, 0, 3);
    TransmissionSettings s;
    s.size = q <= 1 ? 512u : 1024u;
    s.mips = q >= 1;
    s.blendInCopy = q >= 3;
    s.approximateBlur = q == 0;
    if (tier == 0) {
        // §6.2 T0 FALLBACK: a single-level copy at 1024², the approximate blur; the copy set follows the quality.
        s.size = 1024u;
        s.mips = false;
        s.approximateBlur = true;
    }
    return s;
}

uint32_t transmissionFrameFlags(const TransmissionSettings& s) {
    return (s.size & 0xFFFFu) | (s.approximateBlur ? 0x10000u : 0u);
}

Result<void> TransmissionPass::ensure(IDevice& device, const TransmissionSettings& s) {
    if (target_ && s == settings_) {
        return {};
    }
    release(device);
    TextureDesc td;
    td.width = td.height = s.size;
    td.mipLevels = s.mips ? static_cast<uint32_t>(std::bit_width(s.size)) : 1u; // log2(size) + 1: down to 1 x 1
    td.format = Format::RGBA8_UNORM;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled | (s.mips ? TextureUsage::GenerateMips : TextureUsage::None);
    td.debugName = "transmission target";
    auto t = device.createTexture(td);
    if (!t) {
        return std::unexpected(t.error());
    }
    SamplerDesc sd;
    // Sample-Renderer opaqueRenderTexture: MIN LINEAR_MIPMAP_LINEAR, MAG NEAREST, CLAMP_TO_EDGE. The approximate blur
    // (no mips) samples LOD 0 with bilinear taps: linear magnification.
    sd.minFilter = Filter::Linear;
    sd.mipFilter = Filter::Linear;
    sd.magFilter = s.approximateBlur ? Filter::Linear : Filter::Nearest;
    sd.addressU = sd.addressV = sd.addressW = AddressMode::ClampToEdge;
    auto smp = device.createSampler(sd);
    if (!smp) {
        device.destroy(*t);
        return std::unexpected(smp.error());
    }
    target_ = *t;
    sampler_ = *smp;
    settings_ = s;
    targetState_ = ResourceState::Undefined;
    return {};
}

Result<FgTexture> TransmissionPass::addPasses(FrameGraph& graph, const std::array<float, 4>& clear,
                                              const std::array<FgTexture, 2>& shadowAtlases, FgExecute drawScene,
                                              const std::function<void(FgTexture target, FgTexture depth)>& more) {
    if (!target_) {
        return std::unexpected(Error{2, "transmission pass: addPasses before ensure"});
    }
    const uint32_t size = settings_.size;
    const FgTexture target = graph.import("transmission target", target_, &targetState_, std::nullopt, {size, size});
    TextureDesc dd;
    dd.width = dd.height = size;
    dd.format = Format::D32_FLOAT;
    dd.usage = TextureUsage::DepthStencil;
    const FgTexture depth = graph.create("transmission depth", dd);
    FgPassBuilder copy = graph.raster("transmission", [this, size, draw = std::move(drawScene)](FgContext& c) -> Result<void> {
        c.cmd().setViewport({0.0f, 0.0f, float(size), float(size), 0.0f, 1.0f});
        c.cmd().setScissor({0, 0, size, size});
        Result<void> drawn = draw(c);
        markRecorded();
        return drawn;
    });
    copy.color(target, FgLoad::Clear, clear).depth(depth, FgLoad::Clear);
    for (const FgTexture shadows : shadowAtlases) {
        if (shadows) {
            copy.read(shadows);
        }
    }
    if (more) {
        more(target, depth);
    }
    if (settings_.mips) {
        graph.raw("transmission.mips", [this, target](FgContext& c) -> Result<void> {
                 c.cmd().generateMips(c.texture(target));
                 markRecorded();
                 return {};
             })
            .use(target, FgAccess::Color)
            .leaves(target, ResourceState::ShaderRead);
    }
    return target;
}

void TransmissionPass::release(IDevice& device) {
    for (Handle h : {Handle(target_), Handle(sampler_)}) {
        if (h.id) {
            device.destroy(h);
        }
    }
    target_ = {};
    sampler_ = {};
    settings_ = {};
}

} // namespace eng::renderer
