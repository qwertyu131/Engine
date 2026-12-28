#pragma once
// Second-order filter (plan F17 Task 4). Also the occlusion low-pass of a voice (Task 2).
#include "audio/rt/fx/Effect.h"

#include <cstdint>

namespace eng::audio::rt {

template <class T>
struct BasicBiquadCoefficients { // a0 = 1; the default passes the signal
    T b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

template <class T>
struct BasicBiquadState { // one channel, transposed direct form II
    T z1 = 0, z2 = 0;

    T step(const BasicBiquadCoefficients<T>& c, T x) noexcept {
        const T y = c.b0 * x + z1;
        z1 = c.b1 * x - c.a1 * y + z2;
        z2 = c.b2 * x - c.a2 * y;
        return y;
    }
};

using BiquadCoefficients = BasicBiquadCoefficients<float>;
using BiquadState = BasicBiquadState<float>;

// The RBJ cookbook. Values outside the range are clamped: hz to 1 .. 0.49 x the rate, q to 0.01 .. 1000, gainDb to +-60.
BiquadCoefficients biquadCoefficients(const FilterDesc&, uint32_t sampleRate) noexcept;

std::unique_ptr<IEffect> makeFilter(const FilterDesc&, uint32_t sampleRate, uint32_t channels);

} // namespace eng::audio::rt
