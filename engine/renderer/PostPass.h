#pragma once
// One full-screen post shader (plan F8): VSMain of shaders/post/fullscreen.hlsli, one cbuffer, textures and samplers in
// space 0. PostChain, TaaPass and BloomPass add their graph passes with it.
#include "FrameGraph.h"

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace eng::renderer {

struct PostInput {
    std::string name; // in the shader
    std::variant<FgTexture, rhi::SamplerHandle> value;
};

class PostPass {
public:
    explicit PostPass(rhi::IDevice& device) : dev_(device) {}
    ~PostPass();
    PostPass(const PostPass&) = delete;
    PostPass& operator=(const PostPass&) = delete;

    // On T0 the key "default-t0" (tier0Variant of the permutation file).
    Result<void> load(const std::filesystem::path& shaderDir, const char* shader);
    // Adds a raster pass that covers `target`, a texture of `format` whose earlier contents do not matter. This object must
    // live until the graph has run. `done` runs once the pass is recorded. With `part` the pass covers only that size from the top
    // left corner, and the rest of `target` is black.
    Result<void> add(FrameGraph& graph, std::string_view name, FgTexture target, rhi::Format format, std::string cbuffer,
                     std::span<const std::byte> constants, std::vector<PostInput> inputs, std::function<void()> done = {},
                     std::optional<FgSize> part = std::nullopt);

private:
    Result<void> draw(FgContext& c, rhi::PipelineHandle pipeline, FgTexture target, const std::string& cbuffer,
                      std::span<const std::byte> constants, const std::vector<PostInput>& inputs, std::optional<FgSize> part);

    rhi::IDevice& dev_;
    std::string shader_;
    rhi::ShaderHandle vs_, ps_;
    std::map<rhi::Format, rhi::PipelineHandle> pipelines_; // by target format
};

// A colour target of a post pass that later passes sample.
rhi::TextureDesc postTexture(FgSize size, rhi::Format format);

} // namespace eng::renderer
