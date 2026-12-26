// Bloom (plan F8 Task 6). See Bloom.h.
#include "Bloom.h"

#include <algorithm>
#include <array>
#include <format>
#include <vector>

namespace eng::renderer {

using namespace rhi;

namespace {

struct DownCB { // bloom_down.hlsl
    float size[4];
    uint32_t flags[4];
};
struct UpCB { // bloom_up.hlsl
    float size[4];
    float params[4];
};

FgSize levelSize(FgSize image, uint32_t level) { return {image.width >> (level + 1), image.height >> (level + 1)}; }

} // namespace

BloomPlan bloomPlan(uint32_t quality, FgSize output) {
    constexpr std::array<uint32_t, 4> kLevels{0, 3, 5, 6};
    BloomPlan p;
    p.levels = kLevels[std::min<size_t>(quality, kLevels.size() - 1)];
    const uint32_t shorter = std::min(output.width, output.height);
    while (p.levels > 0 && (shorter >> p.levels) == 0) {
        --p.levels;
    }
    p.karis = p.levels > 0;
    return p;
}

Result<std::unique_ptr<BloomPass>> BloomPass::create(IDevice& device, const std::filesystem::path& shaderDir) {
    std::unique_ptr<BloomPass> b(new BloomPass(device));
    if (auto r = b->down_.load(shaderDir, "bloom_down"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = b->up_.load(shaderDir, "bloom_up"); !r) {
        return std::unexpected(r.error());
    }
    SamplerDesc sd;
    sd.addressU = sd.addressV = sd.addressW = AddressMode::ClampToEdge;
    auto s = device.createSampler(sd);
    if (!s) {
        return std::unexpected(s.error());
    }
    b->sampler_ = *s;
    return b;
}

BloomPass::~BloomPass() {
    if (sampler_) {
        dev_.destroy(sampler_);
    }
}

Result<FgTexture> BloomPass::addPasses(FrameGraph& graph, FgTexture color, FgSize size, const BloomPlan& plan) {
    constexpr Format kFormat = Format::RGBA16_FLOAT;
    std::vector<FgTexture> levels;
    FgTexture source = color;
    FgSize from = size;
    for (uint32_t i = 0; i < plan.levels; ++i) {
        const FgSize to = levelSize(size, i);
        const std::string name = std::format("bloom.down.{}", i);
        const FgTexture out = graph.create(name, postTexture(to, kFormat));
        const DownCB cb{{1.0f / float(from.width), 1.0f / float(from.height), 1.0f / float(to.width), 1.0f / float(to.height)},
                        {i == 0 && plan.karis ? 1u : 0u, 0, 0, 0}};
        if (auto r = down_.add(graph, name, out, kFormat, "BloomDown", std::as_bytes(std::span(&cb, 1)),
                               {{"bloomSource", source}, {"linearClamp", sampler_}});
            !r) {
            return std::unexpected(r.error());
        }
        levels.push_back(out);
        source = out;
        from = to;
    }
    // Upwards: `source` = the mean of the levels below i.
    for (uint32_t i = plan.levels; i-- > 1;) {
        const FgSize smaller = levelSize(size, i), to = levelSize(size, i - 1);
        const std::string name = std::format("bloom.up.{}", i - 1);
        const FgTexture out = graph.create(name, postTexture(to, kFormat));
        const float below = float(plan.levels - i);
        const UpCB cb{{1.0f / float(smaller.width), 1.0f / float(smaller.height), 1.0f / float(to.width), 1.0f / float(to.height)},
                      {below / (below + 1.0f), 0, 0, 0}};
        if (auto r = up_.add(graph, name, out, kFormat, "BloomUp", std::as_bytes(std::span(&cb, 1)),
                             {{"bloomSmaller", source}, {"bloomLevel", levels[i - 1]}, {"linearClamp", sampler_}});
            !r) {
            return std::unexpected(r.error());
        }
        source = out;
    }
    return plan.levels == 0 ? FgTexture{} : source;
}

} // namespace eng::renderer
