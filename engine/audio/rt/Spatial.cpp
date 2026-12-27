#include "audio/rt/Spatial.h"

#include <algorithm>

namespace eng::audio::rt {

// Neutral bodies: F17 Task 5 replaces them.
float attenuationGain(const Spatial&, float) noexcept {
    return 1;
}

float coneGain(const Spatial&, const Vec3&) noexcept {
    return 1;
}

float dopplerPitch(const Spatial&, const Listener&, float, float) noexcept {
    return 1;
}

void panGains(const Vec3&, uint32_t channels, float* gains) noexcept {
    std::fill_n(gains, channels, 1.0f);
}

Vec3 listenerDirection(const Listener&, const Vec3&) noexcept {
    return {};
}

SpatialResult evaluateSpatial(const Spatial&, const Listener&, const cmd::SetWorld&, uint32_t channels) noexcept {
    SpatialResult r;
    panGains(r.direction, channels, r.pan.data());
    return r;
}

} // namespace eng::audio::rt
