#pragma once
// 3D sound as pure functions (plan F17 Task 5); the mixer calls evaluateSpatial once per block and voice (Task 2).
#include "audio/rt/Block.h"

#include <array>
#include <cstdint>
#include <optional>

namespace eng::audio::rt {

float attenuationGain(const Spatial&, float distance) noexcept;
float coneGain(const Spatial&, const Vec3& toListener) noexcept;
float dopplerPitch(const Spatial&, const Listener&, float speedOfSound, float globalFactor) noexcept; // clamped to 0.5..2
// Constant power: the squares add up to 1. {0, 0, 0} pans as ahead. Channel order as miniaudio's standard map: 6 = FL FR FC LFE SL
// SR, 8 = FL FR FC LFE BL BR SL SR; the height is ignored there, and the LFE gets nothing.
// Any other count than 1, 2, 6 and 8 has no order: zeros, at most kMaxChannels of them.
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

// The mathematics of the scene link (engine/audio/SceneAudio.cpp), which runs on the control side.
struct Pose {
    Vec3 position{};
    Vec3 forward{0, 0, -1}; // unit
    Vec3 up{0, 1, 0};       // unit
};
// Of a column-major world matrix: forward = its -Z axis, up = its +Y axis. An axis without a length gives the default of Pose.
// Empty when a value that is needed is not finite.
std::optional<Pose> poseOfMatrix(const std::array<float, 16>& columnMajor) noexcept;
std::optional<Pose> poseOfLookAt(const Vec3& position, const Vec3& target, const Vec3& up) noexcept;

struct Motion { // velocity from the difference of two positions
    Vec3 position{};
    bool known = false; // false: the next step gives velocity 0

    Vec3 step(const Vec3& newPosition, double seconds) noexcept; // seconds <= 0 gives velocity 0
};

// Task 15: replaces `pan` for one real voice. Made and freed on the control side.
class IBinaural {
public:
    virtual ~IBinaural() = default;
    // At most kBlockFrames. Fewer when the voice starts inside a block, is paused or stops. `direction` as SpatialResult's.
    virtual void process(const float* mono, float* stereo, uint32_t frames, const Vec3& direction) noexcept = 0;
    virtual uint32_t tailFrames() const noexcept { return 0; } // how long it goes on after the last sample
    virtual void reset() noexcept {}                           // forgets what it still holds; in the callback, as `process`
};

} // namespace eng::audio::rt
