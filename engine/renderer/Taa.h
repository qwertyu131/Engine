#pragma once
// Temporal anti-aliasing (plan F8 Task 5, shaders/post/taa.hlsl): blends the jittered scene colour with the frame before,
// moved by the motion vectors. T1 / T2 only (T0 has no motion vectors and takes FXAA, PostChain.h).
#include "PostPass.h"

#include <array>
#include <filesystem>
#include <memory>

namespace eng::renderer {

struct UpscalerInputs; // PostChain.h

class TaaPass {
public:
    static Result<std::unique_ptr<TaaPass>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    ~TaaPass();
    TaaPass(const TaaPass&) = delete;
    TaaPass& operator=(const TaaPass&) = delete;

    // Returns the resolved colour (render size, linear), which is the history of the next frame. The history starts again
    // with in.reset, another render size, or after a frame whose graph did not get here. `historyWeight`: 0 .. < 1.
    // Needs in.color, in.depth and in.motion.
    Result<FgTexture> addPass(FrameGraph& graph, const UpscalerInputs& in, float historyWeight);
    // Frees both history textures. The graph of the last addPass() must have run or been dropped.
    void releaseHistory();
    uint32_t historyTextures() const { return textures_[0] ? 2u : 0u; }

private:
    explicit TaaPass(rhi::IDevice& device) : dev_(device), pass_(device) {}

    rhi::IDevice& dev_;
    PostPass pass_;
    rhi::SamplerHandle sampler_;
    std::array<rhi::TextureHandle, 2> textures_; // RGBA16_FLOAT, written in turn
    std::array<rhi::ResourceState, 2> states_{};
    FgSize size_;
    uint32_t current_ = 0; // the one that the last pass wrote
    uint32_t frames_ = 0;  // frames in the history; 0 = nothing to read
};

// How much the BLEND, transmissive and splat draws changed each pixel, R8_UNORM (shaders/post/reactive.hlsl).
class ReactivePass {
public:
    static Result<std::unique_ptr<ReactivePass>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    // The colour before and after those draws, both of `size`.
    Result<FgTexture> addPass(FrameGraph& graph, FgTexture opaqueColor, FgTexture finalColor, FgSize size);

private:
    explicit ReactivePass(rhi::IDevice& device) : pass_(device) {}
    PostPass pass_;
};

} // namespace eng::renderer
