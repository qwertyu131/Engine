#pragma once
// Ambient occlusion from the depth of the scene (plan F8 Task 10, r.AO.Mode = SSAO; shaders/post/ssao.hlsl, ssao_blur.hlsl):
// eight depth samples per pixel at half size, then one pass at render size that averages 4 x 4 of them within a surface.
// Nothing depends on the frame number. T1 / T2 only.
#include "PostPass.h"

#include <filesystem>
#include <memory>

namespace eng::renderer {

struct FrameParams;

class SsaoPass {
public:
    static Result<std::unique_ptr<SsaoPass>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    ~SsaoPass();
    SsaoPass(const SsaoPass&) = delete;
    SsaoPass& operator=(const SsaoPass&) = delete;

    // Two passes. `prepassDepth` has the size `size` and was drawn with `frame.proj`; `radius` in world units, `intensity` 0 = none.
    // Returns R8_UNORM of that size, 1 = open: texture(), which stays the same until a call with another size, so bind
    // groups can hold it before the graph runs.
    Result<FgTexture> addPasses(FrameGraph& graph, FgTexture prepassDepth, FgSize size, const FrameParams& frame, float radius,
                                float intensity);
    rhi::TextureHandle texture() const { return texture_; }

private:
    explicit SsaoPass(rhi::IDevice& device) : dev_(device), occlusion_(device), blur_(device) {}

    rhi::IDevice& dev_;
    PostPass occlusion_, blur_;
    rhi::TextureHandle texture_;
    FgSize size_;
    rhi::ResourceState state_ = rhi::ResourceState::Undefined;
};

} // namespace eng::renderer
