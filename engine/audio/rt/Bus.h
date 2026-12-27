#pragma once
// The state of one bus inside Mixer (plan F17 Task 2), and the ramp that every volume uses.
#include "audio/rt/Block.h"
#include "audio/rt/Meter.h"
#include "audio/rt/fx/Dynamics.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace eng::audio::rt {

// A value that moves to its target in a count of frames: frame 0 has the old value, frame `frames` is exactly the target.
class Ramp {
public:
    Ramp() noexcept = default; // stands at 1
    explicit Ramp(float value) noexcept : from_(value), to_(value) {}

    void jump(float value) noexcept { *this = Ramp(value); }
    void moveTo(float target, uint32_t frames, Fade curve = Fade::Linear) noexcept; // from the value of now
    float value() const noexcept { return at(position_); }
    float target() const noexcept { return to_; }
    uint32_t left() const noexcept { return length_ - position_; } // 0 = it stands
    void advance(uint32_t frames) noexcept { position_ += frames < left() ? frames : left(); }

    void multiply(float* gain, uint32_t frames) noexcept; // gain[k] *= the value at frame k; advances

private:
    float at(uint32_t position) const noexcept;

    float from_ = 1, to_ = 1;
    uint32_t position_ = 0, length_ = 0;
    Fade curve_ = Fade::Linear;
};

struct Send {
    bool on = false;
    Ramp volume{0.0f};
};

struct Bus {
    bool used = false;
    bool fresh = true; // not rendered yet: the first volume applies at once
    uint32_t parent = 0;
    Ramp volume, unmuted;
    std::array<Send, kMaxBuses> sends;
    std::array<IEffect*, kMaxEffectsPerBus> effects{};
    uint32_t effectCount = 0;

    bool ducked = false; // the gain of the ducker is not 1 for ever
    bool duckOn = false;
    uint32_t duckTrigger = 0;
    Ducker ducker;
    Ramp duckGain;
    float blockPeak = 0; // of the block before

    // Read by the control side.
    Meter meter;
    std::atomic<float> audible{0}; // volume and mute at the end of the last block; 0 = there was none

    void reset(uint32_t sampleRate, uint32_t channels) noexcept;
};

} // namespace eng::audio::rt
