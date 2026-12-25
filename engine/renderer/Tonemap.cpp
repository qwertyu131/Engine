// Tonemap operator selection (plan F3 Task 5, r.Tonemap). The operators themselves are shaders/post/tonemap.hlsl (a
// by-value port of glTF-Sample-Renderer v1.1.0 tonemapping.glsl), applied in the fragment shaders before blending as
// Sample-Renderer does, or in the tonemap pass of the HDR path (PostChain.h, plan F8 Task 3).
#include "RenderSettings.h"

#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

namespace eng::renderer {

std::optional<TonemapOp> parseTonemap(std::string_view name) {
    if (name == "PbrNeutral") {
        return TonemapOp::PbrNeutral;
    }
    if (name == "Aces") {
        return TonemapOp::Aces;
    }
    if (name == "None") {
        return TonemapOp::None;
    }
    return std::nullopt;
}

TonemapOp tonemapFromCVar() {
    const std::string& v = renderCVars().tonemap->getString();
    if (auto op = parseTonemap(v)) {
        return *op;
    }
    static std::set<std::string> warned;
    if (warned.insert(v).second) {
        ENG_LOG_WARN("r.Tonemap '{}' is not PbrNeutral | Aces | None; PbrNeutral is used", v);
    }
    return TonemapOp::PbrNeutral;
}

namespace {

using Rgb = std::array<float, 3>;

Rgb rows(const Rgb& c, const float (&m)[9]) {
    return {m[0] * c[0] + m[1] * c[1] + m[2] * c[2], m[3] * c[0] + m[4] * c[1] + m[5] * c[2],
            m[6] * c[0] + m[7] * c[1] + m[8] * c[2]};
}

Rgb pbrNeutral(Rgb c) {
    const float x = std::min({c[0], c[1], c[2]});
    const float offset = x < 0.08f ? x - 6.25f * x * x : 0.04f;
    for (float& v : c) {
        v -= offset;
    }
    const float peak = std::max({c[0], c[1], c[2]});
    if (peak < 0.76f) {
        return c;
    }
    const float newPeak = 1.0f - 0.0576f / (peak + 0.24f - 0.76f);
    const float g = 1.0f - 1.0f / (0.15f * (peak - newPeak) + 1.0f);
    for (float& v : c) {
        v = std::lerp(v * newPeak / peak, newPeak, g);
    }
    return c;
}

// pbrNeutral backwards. Its last step mixes the colour (peak p) with the grey p by g(p), so in a colour with that peak every
// channel is at least p g(p): with q = min / max of the display colour, only p with g(p) <= q can be reached. g(p) = q is
// f - p = T with the peak before compression f = 0.0576 / (1 - p) + 0.52 and T = q / (1 - q) / 0.15; its root in [0.76, 1) is
// `reachable`. The first step maps x = min to 6.25 x^2 below 0.08, else to x - 0.04.
Rgb inversePbrNeutral(Rgb c) {
    for (float& v : c) {
        v = std::clamp(v, 0.0f, 0.995f);
    }
    if (const float peak = std::max({c[0], c[1], c[2]}); peak > 0.76f) {
        const float q = std::min({c[0], c[1], c[2]}) / peak;
        const float t = q / (std::max(1.0f - q, 1e-6f) * 0.15f);
        const float reachable = 0.76f + 0.48f * t / (std::sqrt(t * t + 0.96f * t) + t + 1e-20f);
        const float p = std::min(peak, reachable);
        const float f = 0.0576f / (1.0f - p) + 0.52f;
        const float g = 1.0f - 1.0f / (0.15f * (f - p) + 1.0f);
        for (float& v : c) {
            v = std::max((v * p / peak - p * g) / (1.0f - g), 0.0f) * (f / p);
        }
    }
    const float x = std::min({c[0], c[1], c[2]});
    const float offset = x < 0.04f ? 0.4f * std::sqrt(x) - x : 0.04f;
    return {c[0] + offset, c[1] + offset, c[2] + offset};
}

// Row by row: ACESInputMat, ACESOutputMat of tonemap.hlsl and their inverses.
constexpr float kAcesInput[9] = {0.59719f, 0.35458f, 0.04823f, 0.07600f, 0.90834f, 0.01566f, 0.02840f, 0.13383f, 0.83777f};
constexpr float kAcesOutput[9] = {1.60475f, -0.53108f, -0.07367f, -0.10208f, 1.10813f, -0.00605f, -0.00327f, -0.07276f, 1.07602f};
constexpr float kAcesOutputInverse[9] = {0.643038f, 0.311187f, 0.045775f, 0.059269f, 0.931436f,
                                         0.009295f, 0.005962f, 0.063930f, 0.930118f};
constexpr float kAcesInputInverse[9] = {1.764742f, -0.675778f, -0.088963f, -0.147028f, 1.160252f,
                                        -0.013224f, -0.036337f, -0.162436f, 1.198773f};

Rgb acesHill(Rgb c) {
    c = rows(c, kAcesInput);
    for (float& v : c) {
        v = (v * (v + 0.0245786f) - 0.000090537f) / (v * (0.983729f * v + 0.4329510f) + 0.238081f);
    }
    c = rows(c, kAcesOutput);
    for (float& v : c) {
        v = std::clamp(v, 0.0f, 1.0f);
    }
    return c;
}

// The output matrix's inverse has no negative element, so the curve gets values in [0, 1]; 1 has a finite inverse (25.7).
Rgb inverseAcesHill(Rgb c) {
    for (float& v : c) {
        v = std::clamp(v, 0.0f, 1.0f);
    }
    c = rows(c, kAcesOutputInverse);
    for (float& v : c) {
        const float a = 1.0f - 0.983729f * v, b = 0.0245786f - 0.4329510f * v, k = -0.000090537f - 0.238081f * v;
        v = (std::sqrt(b * b - 4.0f * a * k) - b) / (2.0f * a);
    }
    return rows(c, kAcesInputInverse);
}

} // namespace

std::array<float, 3> toneMap(std::array<float, 3> color, TonemapOp op) {
    return op == TonemapOp::PbrNeutral ? pbrNeutral(color) : op == TonemapOp::Aces ? acesHill(color) : color;
}

std::array<float, 3> inverseToneMap(std::array<float, 3> display, TonemapOp op) {
    return op == TonemapOp::PbrNeutral ? inversePbrNeutral(display) : op == TonemapOp::Aces ? inverseAcesHill(display) : display;
}

} // namespace eng::renderer
