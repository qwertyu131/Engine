#include "audio/rt/Bus.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace eng::audio::rt {

void Ramp::moveTo(float target, uint32_t frames, Fade curve) noexcept {
    from_ = value();
    to_ = target;
    position_ = 0;
    length_ = from_ == target ? 0 : frames;
    curve_ = curve;
}

float Ramp::at(uint32_t position) const noexcept {
    if (position >= length_) {
        return to_;
    }
    const float t = static_cast<float>(position) / static_cast<float>(length_);
    if (curve_ == Fade::Linear) {
        return from_ + (to_ - from_) * t;
    }
    constexpr float kQuarter = std::numbers::pi_v<float> / 2; // up as a sine, down as a cosine
    return to_ > from_ ? from_ + (to_ - from_) * std::sin(t * kQuarter) : to_ + (from_ - to_) * std::cos(t * kQuarter);
}

void Ramp::multiply(float* gain, uint32_t frames) noexcept {
    const uint32_t moving = std::min(frames, left());
    for (uint32_t k = 0; k < moving; ++k) {
        gain[k] *= at(position_ + k);
    }
    if (moving < frames && to_ != 1) {
        for (uint32_t k = moving; k < frames; ++k) {
            gain[k] *= to_;
        }
    }
    position_ += moving;
}

void Bus::reset(uint32_t sampleRate, uint32_t channels) noexcept {
    used = false;
    fresh = true;
    parent = 0;
    volume.jump(1);
    unmuted.jump(1);
    sends.fill({});
    effects.fill(nullptr);
    effectCount = 0;
    ducked = duckOn = false;
    duckTrigger = 0;
    ducker.prepare(sampleRate);
    duckGain.jump(1);
    blockPeak = 0;
    meter.prepare(sampleRate, channels);
    audible.store(0, std::memory_order_relaxed);
}

} // namespace eng::audio::rt
