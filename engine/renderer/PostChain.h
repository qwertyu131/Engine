#pragma once
// The HDR path (plan F8 Task 3): glTF scenes rendered to a linear RGBA16_FLOAT texture at render size, then post passes to
// the display-referred target at output size. Taken when an effect or r.ScreenPercentage needs it (PostSettings::hdrPath);
// otherwise the fragment shaders tonemap (the direct path) and nothing of this file records a command.
#include "FrameGraph.h"
#include "Passes.h"

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <vector>

namespace eng::renderer {

struct PostSettings {
    bool taa = false, fxaa = false, forceHdr = false;
    uint32_t bloomQuality = 0; // 0 = off
    float bloomIntensity = 0.04f;
    uint32_t screenPercentage = 100;
    bool catmullRom = true;
    bool opaqueColor = false; // plan F8 Task 4: ask for ModelRenderer::opaqueColor() (the reactive mask of TAA)
    // FXAA alone (T0) works on the display-referred image after either path.
    bool hdrPath() const { return taa || bloomQuality != 0 || screenPercentage != 100 || forceHdr; }
};
PostSettings resolvePostSettings(const rhi::DeviceCaps& caps); // the cvars within the limits of the tier

FgSize renderSize(FgSize output, uint32_t screenPercentage); // rounded up, 1 .. 16384 per axis

// What an upscaler needs (spec section 9); TAA takes the same struct.
struct UpscalerInputs {
    FgTexture color;                     // linear HDR, jittered, render size, RGBA16_FLOAT
    FgTexture depth;                     // D32_FLOAT, render size, 0 near .. 1 far
    FgTexture motion;                    // RG16_FLOAT, uv(current) - uv(previous), unjittered, render size; may be null
    FgTexture reactive;                  // R8_UNORM, 0 = trust history; may be null
    std::array<float, 2> jitterPixels{}; // offset of this frame in render pixels, x right, y down
    FgSize renderSize, outputSize;
    float exposure = 1.0f;               // linear factor of r.Exposure, not yet applied to color
    float znear = 0, zfar = 0, yfov = 0, deltaSeconds = 0;
    bool reset = false;                  // the history is invalid
};

class PostChain {
public:
    static Result<std::unique_ptr<PostChain>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    ~PostChain();
    PostChain(const PostChain&) = delete;
    PostChain& operator=(const PostChain&) = delete;

    // Adds the passes from linear scene colour to `target` (display-referred, output size): upscale, tonemap and output
    // encoding. The graph is executed before the end of this object.
    Result<void> addPasses(FrameGraph& graph, const UpscalerInputs& in, FgTexture target, rhi::Format targetFormat,
                           const PostSettings& settings, const FrameParams& frame);

    // Plan F8 Task 4: a pass that copies `source`, a texture of `size`, into `target` (RGBA16_FLOAT; null: a new texture).
    // Returns the copy.
    Result<FgTexture> addCopy(FrameGraph& graph, FgTexture source, FgSize size, const char* name, FgTexture target = {});

private:
    struct Pass {
        rhi::ShaderHandle vs, ps;
        std::map<rhi::Format, rhi::PipelineHandle> pipelines; // by target format
    };
    explicit PostChain(rhi::IDevice& device) : dev_(device) {}
    Result<void> load(Pass& pass, const std::filesystem::path& shaderDir, const char* shader);
    Result<rhi::PipelineHandle> pipeline(Pass& pass, rhi::Format format, const char* name);
    // A full-screen triangle into the pass's colour target with one cbuffer and one texture.
    Result<void> draw(FgContext& c, rhi::PipelineHandle pipeline, FgTexture target, const char* cbuffer,
                      std::span<const std::byte> constants, FgTexture source);

    rhi::IDevice& dev_;
    Pass tonemap_, upscale_;
};

// The passes of a scene from its draws to `target`, by the direct path or, when `settings` ask for it, the HDR path (`post`
// is made then). `output` is the size of `target`; `frame` is the output's camera. Returns the size the scene renders at.
Result<FgSize> addScenePasses(FrameGraph& graph, ModelRenderer& model, std::unique_ptr<PostChain>& post,
                              const std::filesystem::path& shaderDir, FgTexture target, rhi::Format targetFormat, FgSize output,
                              const FrameParams& frame, const PostSettings& settings);

} // namespace eng::renderer
