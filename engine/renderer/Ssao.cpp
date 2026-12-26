// Ambient occlusion from the depth of the scene (plan F8 Task 10). See Ssao.h.
#include "Ssao.h"

#include "Passes.h"

#include <algorithm>

namespace eng::renderer {

using namespace rhi;

namespace {

struct SsaoCB { // ssao.hlsl and ssao_blur.hlsl
    float depth[4];   // of the projection: z row, w row (columns 2 and 3)
    float project[4]; // x scale, y scale, x and y offsets that depth multiplies
    float offset[4];  // x and y offsets that depth does not multiply
    float params[4];  // radius, intensity
    uint32_t size[4]; // of the depth
};

} // namespace

Result<std::unique_ptr<SsaoPass>> SsaoPass::create(IDevice& device, const std::filesystem::path& shaderDir) {
    std::unique_ptr<SsaoPass> s(new SsaoPass(device));
    if (auto r = s->occlusion_.load(shaderDir, "ssao"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = s->blur_.load(shaderDir, "ssao_blur"); !r) {
        return std::unexpected(r.error());
    }
    return s;
}

SsaoPass::~SsaoPass() {
    if (texture_) {
        dev_.destroy(texture_);
    }
}

Result<FgTexture> SsaoPass::addPasses(FrameGraph& graph, FgTexture prepassDepth, FgSize size, const FrameParams& frame,
                                      float radius, float intensity) {
    if (!texture_ || !(size == size_)) {
        TextureDesc td = postTexture(size, Format::R8_UNORM);
        td.debugName = "ambient occlusion";
        auto t = dev_.createTexture(td);
        if (!t) {
            return std::unexpected(t.error());
        }
        if (texture_) {
            dev_.destroy(texture_);
        }
        texture_ = *t;
        size_ = size;
        state_ = ResourceState::Undefined;
    }
    const scene::Mat4& p = frame.proj;
    const SsaoCB cb{{p.at(2, 2), p.at(2, 3), p.at(3, 2), p.at(3, 3)},
                    {p.at(0, 0), p.at(1, 1), p.at(0, 2), p.at(1, 2)},
                    {p.at(0, 3), p.at(1, 3), 0, 0},
                    {std::max(radius, 1e-6f), std::max(intensity, 0.0f), 0, 0},
                    {size.width, size.height, 0, 0}};
    const auto constants = std::as_bytes(std::span(&cb, 1));
    const FgTexture half = graph.create("ssao half", postTexture({(size.width + 1) / 2, (size.height + 1) / 2}, Format::RG16_FLOAT));
    if (auto r = occlusion_.add(graph, "ssao", half, Format::RG16_FLOAT, "Ssao", constants, {{"sceneDepth", prepassDepth}}); !r) {
        return std::unexpected(r.error());
    }
    const FgTexture out = graph.import("ambient occlusion", texture_, &state_, std::nullopt, size);
    if (auto r = blur_.add(graph, "ssao.blur", out, Format::R8_UNORM, "Ssao", constants, {{"sceneDepth", prepassDepth}, {"halfOcclusion", half}}); !r) {
        return std::unexpected(r.error());
    }
    return out;
}

} // namespace eng::renderer
