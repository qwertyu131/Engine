#pragma once
// Subpixel jitter of the camera (plan F8 Task 4): deterministic, from the frame's index only.
#include "FrameGraph.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace eng::renderer {

namespace jitter_impl {
inline float radicalInverse(uint32_t i, uint32_t base) {
    double f = 1.0, r = 0.0;
    for (; i > 0; i /= base) {
        f /= base;
        r += f * (i % base);
    }
    return static_cast<float>(r);
}
} // namespace jitter_impl

// Halton (2, 3), index 1..n, minus 0.5: pixels, x right, y down. No random numbers, no clock.
inline std::array<float, 2> jitterOffset(uint32_t frameIndex, uint32_t sequenceLength) {
    const uint32_t i = frameIndex % std::max(sequenceLength, 1u) + 1;
    return {jitter_impl::radicalInverse(i, 2) - 0.5f, jitter_impl::radicalInverse(i, 3) - 0.5f};
}

// samples * (output / render)^2, rounded up: every output pixel gets `samples` samples.
inline uint32_t jitterLength(uint32_t samples, FgSize render, FgSize output) {
    const uint64_t r = std::max<uint64_t>(uint64_t(render.width) * render.height, 1);
    const uint64_t n = (uint64_t(samples) * output.width * output.height + r - 1) / r;
    return static_cast<uint32_t>(std::clamp<uint64_t>(n, 1, 1u << 16));
}

// Moves the image by `pixels` of the render size. `proj` is column-major, perspective or orthographic.
inline void applyJitter(std::array<float, 16>& proj, std::array<float, 2> pixels, FgSize render) {
    const float x = 2.0f * pixels[0] / float(std::max(render.width, 1u));
    const float y = -2.0f * pixels[1] / float(std::max(render.height, 1u));
    for (size_t c = 0; c < 4; ++c) {
        proj[c * 4] += x * proj[c * 4 + 3];
        proj[c * 4 + 1] += y * proj[c * 4 + 3];
    }
}

} // namespace eng::renderer
