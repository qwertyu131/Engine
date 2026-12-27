#pragma once
// 3D sound as pure functions (plan F17 Task 5); the mixer calls evaluateSpatial once per block and voice (Task 2).
#include "audio/rt/Block.h"

#include <array>
#include <cstdint>

namespace eng::audio::rt {

float attenuationGain(const Spatial&, float distance) noexcept;
float coneGain(const Spatial&, const Vec3& toListener) noexcept;
float dopplerPitch(const Spatial&, const Listener&, float speedOfSound, float globalFactor) noexcept; // clamped to 0.5..2
void panGains(const Vec3& directionInListenerSpace, uint32_t channels, float* gains) noexcept;
// x = right, y = up, -z = ahead; {0, 0, 0} at the listener's position or with a degenerate listener.
Vec3 listenerDirection(const Listener&, const Vec3& position) noexcept;

struct SpatialResult {
    float gain = 1;                        // attenuation x cone x occlusion; also the audibility in the voice ranking
    float pitch = 1;                       // Doppler
    float lowPassHz = 20000;               // occlusion; 20000 = no filter
    std::array<float, kMaxChannels> pan{}; // per output channel, without `gain`
    Vec3 direction{};                      // listenerDirection
};
// The mixer averages a source with several channels to mono first, ramps gain and pan over the block, multiplies the pitch, and
// filters with biquadCoefficients at lowPassHz.
SpatialResult evaluateSpatial(const Spatial&, const Listener&, const cmd::SetWorld&, uint32_t channels) noexcept;

// Task 15: replaces `pan` for one real voice. Made and freed on the control side.
class IBinaural {
public:
    virtual ~IBinaural() = default;
    virtual void process(const float* mono, float* stereo, uint32_t frames, const Vec3& direction) noexcept = 0;
};

} // namespace eng::audio::rt
