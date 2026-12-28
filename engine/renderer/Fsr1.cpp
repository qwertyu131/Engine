// FSR1 (plan F9 Task 4). See Fsr1.h.
#include "Fsr1.h"

#include <algorithm>
#include <format>

namespace eng::renderer {

using namespace rhi;

namespace {

struct Fsr1CB { // fsr1.hlsli
    uint32_t sizes[4];
    float params[4];
};

} // namespace

Result<std::unique_ptr<Fsr1Pass>> Fsr1Pass::create(IDevice& device, const std::filesystem::path& shaderDir) {
    std::unique_ptr<Fsr1Pass> p(new Fsr1Pass(device));
    if (auto r = p->easu_.load(shaderDir, "fsr1_easu"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = p->rcas_.load(shaderDir, "fsr1_rcas"); !r) {
        return std::unexpected(r.error());
    }
    return p;
}

Result<FgTexture> Fsr1Pass::addPasses(FrameGraph& graph, FgTexture color, FgSize render, FgSize output, float exposure,
                                      float sharpness) {
    const auto supported = [](uint32_t from, uint32_t to) { return from > 0 && to >= from && to <= uint64_t(from) * 2; };
    if (!supported(render.width, output.width) || !supported(render.height, output.height)) {
        return std::unexpected(Error{2, std::format("FSR1 scales 1x to 2x per axis, not {} x {} to {} x {}", render.width,
                                                    render.height, output.width, output.height)});
    }
    constexpr Format kFormat = Format::RGBA16_FLOAT;
    sharpness = std::clamp(sharpness, 0.0f, 1.0f);
    // r.Exposure = 0 is a black image: any factor above 0 keeps the way back finite.
    const Fsr1CB cb{{render.width, render.height, output.width, output.height}, {std::max(exposure, 1e-4f), sharpness, 0, 0}};
    const auto constants = std::as_bytes(std::span(&cb, 1));
    const FgTexture scaled = graph.create("fsr1 easu", postTexture(output, kFormat));
    if (auto r = easu_.add(graph, "fsr1 easu", scaled, kFormat, "Fsr1", constants, {{"sceneColor", color}}); !r) {
        return std::unexpected(r.error());
    }
    if (sharpness == 0.0f) {
        return scaled;
    }
    const FgTexture sharpened = graph.create("fsr1 rcas", postTexture(output, kFormat));
    if (auto r = rcas_.add(graph, "fsr1 rcas", sharpened, kFormat, "Fsr1", constants, {{"easuColor", scaled}}); !r) {
        return std::unexpected(r.error());
    }
    return sharpened;
}

} // namespace eng::renderer
