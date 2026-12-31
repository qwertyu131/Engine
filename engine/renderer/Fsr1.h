#pragma once
// FSR1 (plan F9 Task 4, shaders/post/fsr1_{easu,rcas}.hlsl): spatial upscaling and sharpening as pixel passes, on every tier.
// It does not anti-alias: its input is the output of TAA. It takes the place of the scaling pass.
#include "PostPass.h"

#include <filesystem>
#include <memory>

namespace eng::renderer {

class Fsr1Pass {
public:
    static Result<std::unique_ptr<Fsr1Pass>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    Fsr1Pass(const Fsr1Pass&) = delete;
    Fsr1Pass& operator=(const Fsr1Pass&) = delete;

    // `color`: linear HDR, anti-aliased, render size. Returns linear HDR of output size, RGBA16_FLOAT. sharpness 0..1.
    // Adds "fsr1 easu", and "fsr1 rcas" unless the sharpness is 0. `exposure` (the factor of r.Exposure) only shapes the
    // filters; the result does not contain it. Negative components become 0, values end at 32768 / exposure. Alpha is
    // scaled bilinearly. Error{2} for an output smaller than the input or more than 2x per axis.
    Result<FgTexture> addPasses(FrameGraph& graph, FgTexture color, FgSize render, FgSize output, float exposure, float sharpness);

private:
    explicit Fsr1Pass(rhi::IDevice& device) : easu_(device), rcas_(device) {}

    PostPass easu_, rcas_;
};

} // namespace eng::renderer
