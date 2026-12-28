#include "audio/rt/fx/Delay.h"

#include "audio/rt/Block.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace eng::audio::rt {

DelayLine::DelayLine(uint32_t longest, uint32_t delay, uint32_t channels, uint32_t rampFrames)
    : ring_(size_t{longest} * channels), longest_(longest), channels_(channels), rampFrames_(rampFrames), delay_(bounded(delay)),
      wanted_(delay_), old_(delay_) {}

uint32_t DelayLine::bounded(uint32_t frames) const noexcept {
    return std::clamp(frames, 1u, longest_);
}

void DelayLine::setDelay(uint32_t frames) noexcept {
    wanted_ = bounded(frames);
}

const float* DelayLine::at(uint32_t delay) const noexcept {
    return ring_.data() + size_t{next_ >= delay ? next_ - delay : next_ + longest_ - delay} * channels_;
}

void DelayLine::read(float* frame) noexcept {
    if (left_ == 0 && wanted_ != delay_) {
        old_ = delay_;
        delay_ = wanted_;
        left_ = rampFrames_;
    }
    const float* now = at(delay_);
    if (left_ == 0) {
        std::copy_n(now, channels_, frame);
        return;
    }
    const float* before = at(old_);
    const float share = static_cast<float>(left_) / static_cast<float>(rampFrames_);
    for (uint32_t c = 0; c < channels_; ++c) {
        frame[c] = now[c] + (before[c] - now[c]) * share;
    }
    --left_;
}

void DelayLine::write(const float* frame) noexcept {
    std::copy_n(frame, channels_, ring_.data() + size_t{next_} * channels_);
    next_ = next_ + 1 == longest_ ? 0 : next_ + 1;
}

void DelayLine::clear() noexcept {
    std::ranges::fill(ring_, 0.0f);
    delay_ = wanted_;
    left_ = 0;
}

namespace {

class Delay final : public IEffect {
public:
    Delay(const DelayDesc& desc, uint32_t sampleRate, uint32_t channels)
        : sampleRate_(sampleRate), ramp_(effectRampFrames(sampleRate)),
          line_(toFrames(kMaxDelaySeconds), toFrames(desc.seconds), channels, ramp_), gains_(gains(desc)) {}

    void set(const EffectDesc& desc) noexcept override {
        if (const auto* d = std::get_if<DelayDesc>(&desc)) {
            line_.setDelay(toFrames(d->seconds));
            gains_.moveTo(gains(*d), ramp_);
        }
    }

    void process(float* samples, uint32_t frames, uint32_t channels) noexcept override {
        std::array<float, kMaxChannels> late, in;
        for (float* x = samples; x != samples + size_t{frames} * channels; x += channels) {
            const auto [feedback, wet, dry] = gains_.next();
            line_.read(late.data());
            for (uint32_t c = 0; c < channels; ++c) {
                in[c] = x[c] + feedback * late[c];
                x[c] = dry * x[c] + wet * late[c];
            }
            line_.write(in.data());
        }
    }

    void reset() noexcept override { line_.clear(); }

private:
    uint32_t toFrames(float seconds) const noexcept {
        return static_cast<uint32_t>(std::lround(double{std::clamp(seconds, 0.0f, kMaxDelaySeconds)} * sampleRate_));
    }
    static Glide<3>::Values gains(const DelayDesc& d) noexcept {
        return {std::clamp(d.feedback, 0.0f, 0.95f), clampGain(d.wet), clampGain(d.dry)};
    }

    uint32_t sampleRate_, ramp_;
    DelayLine line_;
    Glide<3> gains_;
};

} // namespace

std::unique_ptr<IEffect> makeDelay(const DelayDesc& desc, uint32_t sampleRate, uint32_t channels) {
    return std::make_unique<Delay>(desc, sampleRate, channels);
}

} // namespace eng::audio::rt
