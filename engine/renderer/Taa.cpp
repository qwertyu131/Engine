// Temporal anti-aliasing (plan F8 Task 5). See Taa.h.
#include "Taa.h"

#include "PostChain.h"

#include <algorithm>

namespace eng::renderer {

using namespace rhi;

namespace {

struct TaaCB { // taa.hlsl
    uint32_t flags[4];
    float params[4];
};
struct ReactiveCB { // reactive.hlsl
    float params[4];
};

} // namespace

Result<std::unique_ptr<TaaPass>> TaaPass::create(IDevice& device, const std::filesystem::path& shaderDir) {
    std::unique_ptr<TaaPass> t(new TaaPass(device));
    if (auto r = t->pass_.load(shaderDir, "taa"); !r) {
        return std::unexpected(r.error());
    }
    SamplerDesc sd;
    sd.addressU = sd.addressV = sd.addressW = AddressMode::ClampToEdge;
    auto s = device.createSampler(sd);
    if (!s) {
        return std::unexpected(s.error());
    }
    t->sampler_ = *s;
    return t;
}

TaaPass::~TaaPass() {
    releaseHistory();
    if (sampler_) {
        dev_.destroy(sampler_);
    }
}

void TaaPass::releaseHistory() {
    for (TextureHandle& t : textures_) {
        if (t) {
            dev_.destroy(t);
        }
        t = {};
    }
    states_ = {};
    frames_ = 0;
}

Result<FgTexture> TaaPass::addPass(FrameGraph& graph, const UpscalerInputs& in, float historyWeight) {
    if (!in.motion || !in.depth) {
        return std::unexpected(Error{2, "TAA: no motion vectors or depth"});
    }
    if (in.renderSize != size_) {
        releaseHistory();
        size_ = in.renderSize;
    }
    for (size_t i = 0; i < textures_.size(); ++i) {
        if (textures_[i]) {
            continue;
        }
        TextureDesc d = postTexture(size_, Format::RGBA16_FLOAT);
        d.debugName = i == 0 ? "TAA history 0" : "TAA history 1";
        auto t = dev_.createTexture(d);
        if (!t) {
            releaseHistory();
            return std::unexpected(t.error());
        }
        textures_[i] = *t;
    }
    const uint32_t frames = in.reset ? 0u : frames_;
    const uint32_t last = current_;
    current_ = 1 - current_;
    frames_ = 0; // until the pass is recorded
    const FgTexture out = graph.import("TAA color", textures_[current_], &states_[current_], std::nullopt, size_);
    // After a reset the history is the mean of its frames until it has the weight for more: with the full weight from the start
    // the first frame, one jitter sample, would still show in the 40th.
    // Without a history the shader reads neither it nor, without a mask, the mask: any float texture will do.
    const FgTexture history = frames == 0 ? in.color : graph.import("TAA history", textures_[last], &states_[last], std::nullopt, size_);
    const TaaCB cb{{size_.width, size_.height, frames == 0 ? 0u : 1u, in.reactive ? 1u : 0u}, {std::min(historyWeight, float(frames) / float(frames + 1)), 0, 0, 0}};
    if (auto r = pass_.add(graph, "taa", out, Format::RGBA16_FLOAT, "Taa", std::as_bytes(std::span(&cb, 1)),
                           {{"sceneColor", in.color},
                            {"sceneDepth", in.depth},
                            {"motionVectors", in.motion},
                            {"reactiveMask", in.reactive ? in.reactive : in.color},
                            {"historyColor", history},
                            {"linearClamp", sampler_}},
                           [this, frames] { frames_ = frames + 1; });
        !r) {
        return std::unexpected(r.error());
    }
    return out;
}

Result<std::unique_ptr<ReactivePass>> ReactivePass::create(IDevice& device, const std::filesystem::path& shaderDir) {
    std::unique_ptr<ReactivePass> p(new ReactivePass(device));
    if (auto r = p->pass_.load(shaderDir, "reactive"); !r) {
        return std::unexpected(r.error());
    }
    return p;
}

Result<FgTexture> ReactivePass::addPass(FrameGraph& graph, FgTexture opaqueColor, FgTexture finalColor, FgSize size) {
    const FgTexture out = graph.create("reactive mask", postTexture(size, Format::R8_UNORM));
    // Measured (test_taa.cpp): a scale of 4 keeps more of a moving BLEND texture (contrast 0.92 instead of 0.79 of the frame
    // without history, 0.67 without a mask), but the edges of still BLEND surfaces then flicker twice as much.
    const ReactiveCB cb{{2.0f, 0.9f, 0, 0}};
    if (auto r = pass_.add(graph, "reactive", out, Format::R8_UNORM, "Reactive", std::as_bytes(std::span(&cb, 1)),
                           {{"opaqueColor", opaqueColor}, {"sceneColor", finalColor}});
        !r) {
        return std::unexpected(r.error());
    }
    return out;
}

} // namespace eng::renderer
