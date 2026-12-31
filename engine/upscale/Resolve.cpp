#include "Resolve.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace eng::upscale {

namespace {

// Index = enumerator. The names of r.Upscaler.Mode and r.Upscaler.Quality (engine/settings/Scalability.cpp; a test compares).
constexpr std::string_view kModes[] = {"None", "FSR1", "FSR", "DLSS", "XeSS", "MetalFX", "Auto"};
constexpr std::string_view kQualities[] = {"UltraPerformance", "Performance", "Balanced", "Quality", "UltraQuality", "Native"};
constexpr uint32_t kRatioTenths[] = {30, 20, 17, 15, 13, 10}; // whole numbers: 1.3 and 1.7 have no exact float

template <class E, size_t N>
std::optional<E> parse(const std::string_view (&names)[N], std::string_view text) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; };
    for (size_t i = 0; i < N; ++i) {
        if (std::ranges::equal(names[i], text, {}, lower, lower)) {
            return static_cast<E>(i);
        }
    }
    return std::nullopt;
}

std::string_view name(Kind kind) {
    return kModes[size_t(kind)]; // Mode has the same order
}

std::string_view sdkName(Kind kind) {
    switch (kind) {
    case Kind::Fsr: return "AMD FSR";
    case Kind::Dlss: return "NVIDIA DLSS";
    case Kind::Xess: return "Intel XeSS";
    default: return name(kind);
    }
}

} // namespace

std::optional<Mode> parseMode(std::string_view text) {
    return parse<Mode>(kModes, text);
}
std::optional<Quality> parseQuality(std::string_view text) {
    return parse<Quality>(kQualities, text);
}

std::string_view kindName(Kind kind) {
    return name(kind);
}
std::string_view qualityName(Quality quality) {
    return kQualities[size_t(quality)];
}

float ratio(Quality q) {
    return float(kRatioTenths[size_t(q)]) / 10.0f;
}

Size renderSize(Quality q, Size output) {
    const uint64_t tenths = kRatioTenths[size_t(q)];
    const auto scale = [&](uint32_t n) { return std::max(1u, static_cast<uint32_t>((uint64_t(n) * 10 + tenths - 1) / tenths)); };
    return {scale(output.width), scale(output.height)};
}

uint32_t jitterPhases(Quality q) {
    const uint32_t tenths = kRatioTenths[size_t(q)];
    return (8 * tenths * tenths + 99) / 100;
}

float mipBias(Kind kind, Size render, Size output, bool spatial) {
    if (kind == Kind::None) {
        return 0.0f;
    }
    const float bias = std::log2(float(std::max(render.width, 1u)) / float(std::max(output.width, 1u)));
    // MetalFX: Apple's sample "Applying temporal antialiasing and upscaling using MetalFX" says "The expected spatial upscaler mipmap
    // bias is about one unit higher than with the temporal upscaler."
    const bool oneMore = kind == Kind::Dlss || kind == Kind::Fsr || (kind == Kind::MetalFx && !spatial);
    return std::min(0.0f, oneMore ? bias - 1.0f : bias);
}

Choice choose(Mode mode, Quality quality, const StatusSet& set) {
    if (mode == Mode::None) {
        return {};
    }
    const auto why = [&](Kind k) {
        const Status& s = set[size_t(k)];
        return s.available ? reason::unsupportedQuality(k, quality) : s.reason;
    };
    const auto works = [&](Kind k) { return set[size_t(k)].available && reason::unsupportedQuality(k, quality).empty(); };
    if (mode != Mode::Auto) {
        const Kind kind = static_cast<Kind>(mode);
        return works(kind) ? Choice{kind, {}} : Choice{Kind::None, why(kind)};
    }
    const std::pair<Kind, bool> order[] = {{Kind::Dlss, true},
                                           {Kind::Xess, set[size_t(Kind::Xess)].xmx},
                                           {Kind::Fsr, set[size_t(Kind::Fsr)].machineLearning},
                                           {Kind::Fsr, true},
                                           {Kind::Xess, true},
                                           {Kind::Fsr1, true}};
    for (const auto& [kind, eligible] : order) {
        if (eligible && works(kind)) {
            return {kind, {}};
        }
    }
    return {Kind::None, why(Kind::Fsr1)};
}

namespace reason {

std::string unsupportedDevice(Kind kind, const rhi::DeviceCaps& caps) {
    const bool d3d11 = caps.backend == rhi::Backend::D3D11;
    if (kind == Kind::MetalFx && caps.backend != rhi::Backend::Metal) {
        return metalFxPlatform();
    }
    if (kind == Kind::Fsr && d3d11) {
        return "the AMD FSR SDK 2.4 has no D3D11 backend";
    }
    if (kind == Kind::Dlss && d3d11 && caps.tier == 0) {
        return "DLSS needs feature level 11_0";
    }
    if (kind == Kind::Xess && d3d11) {
        return "XeSS on D3D11 needs an Intel Arc GPU";
    }
    if (caps.software && (kind == Kind::Fsr || kind == Kind::Dlss || kind == Kind::Xess)) {
        return "software rasterizer";
    }
    return {};
}

std::string unsupportedQuality(Kind kind, Quality quality) {
    if (kind == Kind::Fsr1 && quality == Quality::UltraPerformance) {
        return "FSR1 scales at most 2.0x per axis";
    }
    if (kind == Kind::Fsr1 && quality == Quality::Native) {
        return "FSR1 does not anti-alias: nothing to do at 1.0x";
    }
    if (kind == Kind::Dlss && quality == Quality::UltraQuality) {
        return "DLSS has no 1.3x mode";
    }
    return {};
}

std::string builtWithout(Kind kind) {
    return std::format("built without the {} SDK", sdkName(kind));
}
std::string dllMissing(std::string_view dll) {
    return std::format("{} not found next to the executable", dll);
}
std::string vulkanNeedsMissing(Kind kind) {
    return std::format("the Vulkan device was created without the extensions of {}: set r.Upscaler.Mode before the renderer is "
                       "created",
                       name(kind));
}
std::string dlssGpu() {
    return "DLSS needs an NVIDIA RTX GPU";
}
std::string dlssDriver(uint32_t major, uint32_t minor) {
    return major == 0 ? "DLSS needs a newer driver"
                      : std::format("DLSS needs driver {}.{:02} or newer", major, minor); // as NVIDIA writes it: 528.02
}
std::string metalFxPlatform() {
    return "MetalFX exists only on Apple platforms";
}
std::string metalFxSimulator() {
    return "the iOS simulator has no MetalFX";
}
std::string metalFxNoSpatial(std::string_view device) {
    return std::format("MTLFXSpatialScalerDescriptor supportsDevice is false on '{}'", device);
}
std::string metalFxNoTemporal(std::string_view device) {
    return std::format("temporal scaler not supported by '{}'", device);
}
std::string failedToStart(Kind kind, std::string_view sdkResult) {
    return std::format("{} failed to start: {}", name(kind), sdkResult);
}
std::string notChecked() {
    return "not checked";
}
std::string failedToRender(Kind kind, std::string_view sdkResult) {
    // The adapters begin their errors with the name themselves: "FSR: ..." or a whole sentence.
    if (const std::string_view who = name(kind); sdkResult.starts_with(who)) {
        const std::string_view rest = sdkResult.substr(who.size());
        if (rest.starts_with(' ')) {
            return std::string(sdkResult);
        }
        if (rest.starts_with(": ")) {
            sdkResult = rest.substr(2);
        }
    }
    return std::format("{} failed: {}", name(kind), sdkResult);
}

} // namespace reason

} // namespace eng::upscale
