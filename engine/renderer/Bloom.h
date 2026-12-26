#pragma once
// Bloom (plan F8 Task 6, shaders/post/bloom_{down,up}.hlsl): the linear image at output size, scaled down in steps of 2 and
// up again. No threshold: the tonemap pass mixes the result into the image by r.Bloom.Intensity, so the light is kept.
#include "PostPass.h"

#include <filesystem>
#include <memory>

namespace eng::renderer {

struct BloomPlan {
    uint32_t levels = 0; // 0 = no bloom; level 0 has half the size of the image
    bool karis = false;  // the first step down weighs 1 / (1 + luma)
};
// Quality 1: 3 levels, 2: 5, 3: 6, fewer when a level would have no texel.
BloomPlan bloomPlan(uint32_t quality, FgSize output);

class BloomPass {
public:
    static Result<std::unique_ptr<BloomPass>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    ~BloomPass();
    BloomPass(const BloomPass&) = delete;
    BloomPass& operator=(const BloomPass&) = delete;

    // Adds 2 * levels - 1 passes; `color` has the size `size`. Returns level 0, the mean of all levels; null for 0 levels.
    Result<FgTexture> addPasses(FrameGraph& graph, FgTexture color, FgSize size, const BloomPlan& plan);

private:
    explicit BloomPass(rhi::IDevice& device) : dev_(device), down_(device), up_(device) {}

    rhi::IDevice& dev_;
    PostPass down_, up_;
    rhi::SamplerHandle sampler_;
};

} // namespace eng::renderer
