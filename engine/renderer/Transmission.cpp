// Transmission pass (plan F6 Task 7). See Transmission.h.
#include "Transmission.h"

#include <algorithm>
#include <bit>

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
    TextureDesc dd;
    dd.width = dd.height = s.size;
    dd.format = Format::D32_FLOAT;
    dd.usage = TextureUsage::DepthStencil;
    dd.debugName = "transmission depth";
    auto d = device.createTexture(dd);
    if (!d) {
        device.destroy(*t);
        return std::unexpected(d.error());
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
        device.destroy(*d);
        return std::unexpected(smp.error());
    }
    target_ = *t;
    depth_ = *d;
    sampler_ = *smp;
    settings_ = s;
    targetState_ = ResourceState::Undefined;
    depthState_ = ResourceState::Undefined;
    return {};
}

Result<void> TransmissionPass::record(ICommandList& cmd, const std::array<float, 4>& clear,
                                      const std::function<Result<void>(ICommandList&)>& drawScene) {
    if (!target_) {
        return std::unexpected(Error{2, "transmission pass: record before ensure"});
    }
    const TextureBarrier toRender[2] = {{target_, targetState_, ResourceState::RenderTarget},
                                        {depth_, depthState_, ResourceState::DepthWrite}};
    cmd.barrier(toRender);
    targetState_ = ResourceState::RenderTarget;
    depthState_ = ResourceState::DepthWrite;
    RenderPassDesc rp;
    ColorAttachment ca;
    ca.texture = target_;
    ca.load = LoadOp::Clear;
    std::copy(clear.begin(), clear.end(), ca.clear);
    rp.colors.push_back(ca);
    rp.depth.texture = depth_;
    rp.depth.load = LoadOp::Clear;
    rp.depth.clearDepth = 1.0f;
    cmd.beginRenderPass(rp);
    cmd.setViewport({0.0f, 0.0f, float(settings_.size), float(settings_.size), 0.0f, 1.0f});
    cmd.setScissor({0, 0, settings_.size, settings_.size});
    Result<void> drawn = drawScene(cmd);
    cmd.endRenderPass();
    if (settings_.mips) {
        cmd.generateMips(target_); // ends in ShaderRead
    } else {
        const TextureBarrier toRead{target_, ResourceState::RenderTarget, ResourceState::ShaderRead};
        cmd.barrier({&toRead, 1});
    }
    targetState_ = ResourceState::ShaderRead;
    return drawn;
}

void TransmissionPass::release(IDevice& device) {
    for (Handle h : {Handle(target_), Handle(depth_), Handle(sampler_)}) {
        if (h.id) {
            device.destroy(h);
        }
    }
    target_ = {};
    depth_ = {};
    sampler_ = {};
    settings_ = {};
}

} // namespace eng::renderer
