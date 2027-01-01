#pragma once
// The HDR path (plan F8 Task 3): glTF scenes rendered to a linear RGBA16_FLOAT texture at render size, then post passes to
// the display-referred target at output size. Taken when an effect or r.ScreenPercentage needs it (PostSettings::hdrPath);
// otherwise the fragment shaders tonemap (the direct path) and nothing of this file records a command.
#include "FrameGraph.h"
#include "Bloom.h"
#include "Passes.h"
#include "PostPass.h"
#include "Taa.h"

#include <array>
#include <filesystem>
#include <memory>

namespace eng::renderer {

struct PostSettings {
    bool taa = false, fxaa = false, forceHdr = false;
    uint32_t taaSamples = 0; // length of the jitter sequence at 100 %; 0 = FrameParams::jitterPixels as given
    float taaHistoryWeight = 0.9f;
    uint32_t bloomQuality = 0; // 0 = off
    float bloomIntensity = 0.04f;
    uint32_t screenPercentage = 100;
    bool catmullRom = true;
    bool opaqueColor = false; // ask for ModelRenderer::opaqueColor(); TAA does so by itself (the reactive mask)
    // FXAA (T0) works on the display-referred image after either path.
    bool hdrPath() const { return taa || bloomQuality != 0 || screenPercentage != 100 || forceHdr; }
};
PostSettings resolvePostSettings(const rhi::DeviceCaps& caps); // the cvars within the limits of the tier

FgSize renderSize(FgSize output, uint32_t screenPercentage); // rounded up, 1 .. 16384 per axis

// What an upscaler needs (spec section 9); TAA takes the same struct.
struct UpscalerInputs {
    FgTexture color;                     // linear HDR, jittered, render size, RGBA16_FLOAT
    FgTexture depth;                     // D32_FLOAT, render size, 0 near .. 1 far
    FgTexture motion;                    // RG16_FLOAT, uv(current) - uv(previous), unjittered, render size; may be null
    FgTexture reactive;                  // R8_UNORM, 0 = trust history; may be null (no transparent draw)
    std::array<float, 2> jitterPixels{}; // offset of this frame in render pixels, x right, y down
    FgSize renderSize, outputSize;
    float exposure = 1.0f;               // linear factor of r.Exposure, not yet applied to color
    float znear = 0, zfar = 0, yfov = 0;
    float deltaSeconds = 0;              // from the frame before (FrameParams::deltaSeconds); 0 with `reset`
    bool reset = false;                  // the history is invalid
};

class PostChain {
public:
    static Result<std::unique_ptr<PostChain>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    ~PostChain();
    PostChain(const PostChain&) = delete;
    PostChain& operator=(const PostChain&) = delete;

    // Adds the passes from linear scene colour to `target` (display-referred, output size): TAA, upscale, bloom, tonemap
    // and output encoding. The graph is executed before the end of this object.
    Result<void> addPasses(FrameGraph& graph, const UpscalerInputs& in, FgTexture target, rhi::Format targetFormat,
                           const PostSettings& settings, const FrameParams& frame);

    // Plan F8 Task 4: a pass that copies `source`, a texture of `size`, into `target` (RGBA16_FLOAT; null: a new texture).
    // Returns the copy.
    Result<FgTexture> addCopy(FrameGraph& graph, FgTexture source, FgSize size, const char* name, FgTexture target = {});

    // Plan F11 Task 8: `source`, a texture of `size`, in the top left part of the larger `target`; the rest is black. Both have
    // `format`.
    Result<void> addPart(FrameGraph& graph, FgTexture source, FgTexture target, FgSize size, rhi::Format format);

    // Plan F8 Task 5: FXAA of the display-referred `source` into `target`, both of `size` and `format`.
    Result<void> addFxaa(FrameGraph& graph, FgTexture source, FgTexture target, FgSize size, rhi::Format format);
    // Plan F8 Task 5: the reactive mask from the colour before and after the transparent draws, both of `size`.
    Result<FgTexture> addReactive(FrameGraph& graph, FgTexture opaqueColor, FgTexture finalColor, FgSize size);
    void releaseHistory(); // of TAA; a frame without it frees the textures
    uint32_t historyTextures() const { return taa_ ? taa_->historyTextures() : 0u; }
    // Of the last addPasses(), for tests: its textures belong to that graph.
    const UpscalerInputs& lastInputs() const { return lastInputs_; }

private:
    PostChain(rhi::IDevice& device, const std::filesystem::path& shaderDir)
        : dev_(device), shaderDir_(shaderDir), tonemap_(device), upscale_(device) {}
    Result<FgTexture> addTaa(FrameGraph& graph, const UpscalerInputs& in, float historyWeight);

    rhi::IDevice& dev_;
    std::filesystem::path shaderDir_;
    PostPass tonemap_, upscale_;
    // Made by the first frame that needs them.
    std::unique_ptr<TaaPass> taa_;
    std::unique_ptr<ReactivePass> reactive_;
    std::unique_ptr<BloomPass> bloom_;
    std::unique_ptr<PostPass> fxaa_;
    rhi::SamplerHandle linearClamp_;
    UpscalerInputs lastInputs_;
};

// The passes of a scene from its draws to `target`, by the direct path or, when `settings` ask for it, the HDR path (`post`
// is made then), and FXAA after either. With TAA it sets the jitter of the frame (ModelRenderer::historyFrame()). `output` is
// the size of `target`; `frame` is the output's camera. Returns the size the scene renders at.
Result<FgSize> addScenePasses(FrameGraph& graph, ModelRenderer& model, std::unique_ptr<PostChain>& post,
                              const std::filesystem::path& shaderDir, FgTexture target, rhi::Format targetFormat, FgSize output,
                              const FrameParams& frame, const PostSettings& settings);

} // namespace eng::renderer
