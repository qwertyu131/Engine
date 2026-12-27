#pragma once
// Second-order filter (plan F17 Task 4). Also the occlusion low-pass of a voice (Task 2).
#include <engine/audio/Types.h>

#include <cstdint>

namespace eng::audio::rt {

struct BiquadCoefficients { // a0 = 1; the default passes the signal
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

BiquadCoefficients biquadCoefficients(const FilterDesc&, uint32_t sampleRate) noexcept;

struct BiquadState { // one channel, transposed direct form II
    float z1 = 0, z2 = 0;

    float step(const BiquadCoefficients& c, float x) noexcept {
        const float y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return y;
    }
};

} // namespace eng::audio::rt
