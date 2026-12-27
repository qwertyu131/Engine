#include "audio/rt/fx/Biquad.h"

namespace eng::audio::rt {

// Neutral body: F17 Task 4 replaces it.
BiquadCoefficients biquadCoefficients(const FilterDesc&, uint32_t) noexcept {
    return {};
}

} // namespace eng::audio::rt
