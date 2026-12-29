#pragma once
// Transmission pass (plan F6 Task 7, spec §6.2 transmission / volume / dispersion rows), as glTF-Sample-Renderer v1.1.0
// drawScene (gltf-viewer.module.js l. 4227-4296): when the scene has a transmissive draw, the environment, the opaque
// draws and (r.Transmission.Quality 3) the sorted blend draws render with LINEAR_OUTPUT (no exposure, tonemap or
// gamma) into a square RGBA8_UNORM target (opaqueRenderTexture, 1024 x 1024 in Sample-Renderer, l. 3963), whose mips
// are then generated (generateMipmap: ICommandList::generateMips, a 2 x box chain); the main pass samples it in
// getTransmissionSample (shaders/pbr/volume.hlsli). Transmissive draws are never in the copy (they never see each
// other). The target's sampler is Sample-Renderer's: min LINEAR_MIPMAP_LINEAR, mag NEAREST, clamp to edge (l. 4029-4035).
//
// r.Transmission.Quality (0..3, default 3; plan F6 Global Constraints):
//   0: 512² RGBA8, mip 0 only, approximate blur in the shader (the T0 method), environment + opaque;
//   1: 512² + mips, environment + opaque;
//   2: 1024² + mips, environment + opaque;
//   3: 1024² + mips, environment + opaque + blend (= Sample-Viewer).
// Reference mode forces 3. T0 (D3D11 FL10_x) always uses the approximate blur without mips at 1024² (FALLBACK
// "single-level screen copy, approximate blur (no mips)", §6.2), with the copy set of the quality level.
// Plan F8 Task 11: with r.Transmission.Splats the runs of KHR_gaussian_splatting are in the copy too, at every quality, in
// their order among the blend draws. Sample-Viewer shows no splats through transmission: reference mode forces 0.
// The approximate method samples the target with a linear-filtered sampler (min / mag / mip LINEAR: the 4 bilinear
// taps of volume.hlsli need a linear magnification filter at LOD 0).
//
// The quality is read every frame (not RequiresPipelineRebuild: every sg.EffectsQuality row sets it, and the F5
// invariant of test_settings_churn is that no scalability row rebuilds a scene); ensure() recreates the target when the
// settings change. Sample-Renderer renders the target with 4x MSAA (internalMSAA); this renderer has no MSAA:
// it needs sampleCount, a resolve and per-sample pipelines in the RHI of every backend and comes with F11, where tile-based
// GPUs need it (plan F8 D4). The accepted thresholds of the F6 references contain the difference.
#include "FrameGraph.h"
#include "rhi/Rhi.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>

namespace eng::renderer {

struct TransmissionSettings {
    uint32_t size = 1024;
    bool mips = true;
    bool blendInCopy = true;
    bool approximateBlur = false;
    bool operator==(const TransmissionSettings&) const = default;
};

// r.Transmission.Quality / reference mode / tier -> settings (the table above). A quality outside 0..3 is clamped.
TransmissionSettings transmissionSettings(int quality, bool referenceMode, int tier);

// The shader's Frame.frameFlags.z for these settings: the target edge in bits 0..15, bit 16 = approximate blur
// (shaders/pbr/volume.hlsli).
uint32_t transmissionFrameFlags(const TransmissionSettings& s);

class TransmissionPass { // owned by ModelRenderer; created on the first frame with a transmissive draw
public:
    TransmissionPass() = default;
    ~TransmissionPass() = default;
    TransmissionPass(const TransmissionPass&) = delete;
    TransmissionPass& operator=(const TransmissionPass&) = delete;

    // (Re)creates the target and its sampler when `s` differs from the current settings (or
    // nothing exists yet). The old objects are destroyed deferred (frames in flight keep them).
    Result<void> ensure(rhi::IDevice& device, const TransmissionSettings& s);
    // Adds the pass "transmission": the background + opaque (+ blend) draws (`drawScene`, with the viewport / scissor set,
    // colour cleared to `clear`, depth to 1) with linear output into the target; then, with mips, "transmission.mips".
    // `shadowAtlases` (null ones are skipped) are what the draws sample. Returns the target for the passes that read it. Plan F6 Task 7
    // (implementer's record): `clear` added to the plan's signature (Sample-Renderer clears the target with the frame's
    // clear colour, clearFrame l. 4112-4124).
    // Plan F8 Task 11: `more` adds passes that draw into the target and its depth after "transmission", before the mips; the
    // last of them calls markRecorded().
    Result<FgTexture> addPasses(FrameGraph& graph, const std::array<float, 4>& clear,
                                const std::array<FgTexture, 2>& shadowAtlases, FgExecute drawScene,
                                const std::function<void(FgTexture target, FgTexture depth)>& more = {});
    // When the last of these passes was recorded.
    std::chrono::steady_clock::time_point recorded() const { return recorded_; }
    void markRecorded() { recorded_ = std::chrono::steady_clock::now(); }
    void release(rhi::IDevice& device);

    rhi::TextureHandle target() const { return target_; }
    rhi::SamplerHandle sampler() const { return sampler_; }
    const TransmissionSettings& settings() const { return settings_; }
    bool allocated() const { return target_.id != 0; }

private:
    rhi::TextureHandle target_;
    rhi::SamplerHandle sampler_;
    TransmissionSettings settings_;
    rhi::ResourceState targetState_ = rhi::ResourceState::Undefined; // of the graph's import
    std::chrono::steady_clock::time_point recorded_;
};

} // namespace eng::renderer
