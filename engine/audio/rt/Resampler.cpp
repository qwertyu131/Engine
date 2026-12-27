#include "audio/rt/Resampler.h"

namespace eng::audio::rt {

double resampleRatio(uint32_t sourceRate, uint32_t engineRate, float pitch) noexcept {
    return static_cast<double>(pitch) * sourceRate / engineRate;
}

} // namespace eng::audio::rt
