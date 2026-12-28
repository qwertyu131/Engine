#include "audio/rt/fx/Dynamics.h"

#include "audio/rt/Block.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace eng::audio::rt {
namespace {

constexpr float kMaxSeconds = 60; // of an attack or release

float fromDb(float db) noexcept {
    return static_cast<float>(std::pow(10.0, db / 20.0));
}

// How much of the way to the target one frame makes, for a time constant.
float approach(float seconds, uint32_t sampleRate) noexcept {
    const double frames = std::min(seconds, kMaxSeconds) * static_cast<double>(sampleRate);
    return frames > 0 ? static_cast<float>(-std::expm1(-1.0 / frames)) : 1.0f;
}

float framePeak(const float* x, uint32_t channels) noexcept {
    float peak = 0;
    for (uint32_t c = 0; c < channels; ++c) {
        peak = std::max(peak, std::fabs(x[c]));
    }
    return peak;
}

class Compressor final : public IEffect {
public:
    Compressor(const CompressorDesc& desc, uint32_t sampleRate) : sampleRate_(sampleRate), values_(values(desc)) {}

    void set(const EffectDesc& desc) noexcept override {
        if (const auto* d = std::get_if<CompressorDesc>(&desc)) {
            values_.moveTo(values(*d), effectRampFrames(sampleRate_));
        }
    }

    void process(float* samples, uint32_t frames, uint32_t channels) noexcept override {
        constexpr float kDbPerOctave = 6.0205999f; // 20 log10(2): log2 and exp2 are the fast ones
        for (float* x = samples; x != samples + size_t{frames} * channels; x += channels) {
            const auto& v = values_.next();
            const float level = std::log2(std::max(framePeak(x, channels), 1e-6f)) * kDbPerOctave;
            const float wanted = std::max(level - v[kThreshold], 0.0f) * v[kSlope]; // reduction in dB, hard knee
            reduction_ += (wanted - reduction_) * (wanted > reduction_ ? v[kAttack] : v[kRelease]);
            if (reduction_ < 1e-4f) {
                reduction_ = 0;
            }
            const float gain = reduction_ == 0 ? v[kMakeup] : std::exp2(-reduction_ / kDbPerOctave) * v[kMakeup];
            for (uint32_t c = 0; c < channels; ++c) {
                x[c] *= gain;
            }
        }
    }

    void reset() noexcept override { reduction_ = 0; }

private:
    enum : size_t { kThreshold, kSlope, kMakeup, kAttack, kRelease, kValues };

    Glide<kValues>::Values values(const CompressorDesc& d) const noexcept {
        return {std::clamp(d.thresholdDb, -120.0f, 60.0f), 1 - 1 / std::max(d.ratio, 1.0f),
                fromDb(std::clamp(d.makeupDb, -60.0f, 60.0f)), approach(d.attack, sampleRate_), approach(d.release, sampleRate_)};
    }

    uint32_t sampleRate_;
    Glide<kValues> values_;
    float reduction_ = 0; // dB, >= 0
};

// The gain that each frame needs goes through three steps: the smallest of the last `delay` + 1 frames, a slow way back up, and
// the average of the last `delay` + 1 gains. All that is averaged when a sample leaves the delay has seen this sample, so the
// average is at most what it needs; and the gain moves on a line of 5 ms instead of a step.
class Limiter final : public IEffect {
public:
    Limiter(const LimiterDesc& desc, uint32_t sampleRate, uint32_t channels)
        : sampleRate_(sampleRate), delay_(limiterDelayFrames(sampleRate)), late_(size_t{delay_} * (channels + 1)),
          smallest_(delay_ + 1), gains_(delay_ + 1), ceiling_({ceiling(desc)}), release_(approach(desc.release, sampleRate)) {
        Limiter::reset();
    }

    void set(const EffectDesc& desc) noexcept override {
        if (const auto* d = std::get_if<LimiterDesc>(&desc)) {
            ceiling_.moveTo({ceiling(*d)}, effectRampFrames(sampleRate_));
            release_ = approach(d->release, sampleRate_);
        }
    }

    void process(float* samples, uint32_t frames, uint32_t channels) noexcept override {
        const uint64_t whole = uint64_t{kOne} * gains_.size();
        for (float* x = samples; x != samples + size_t{frames} * channels; x += channels) {
            const float limit = ceiling_.next()[0];
            const float peak = framePeak(x, channels);
            const double least = smallest(peak > limit ? limit / peak : 1.0f);
            gain_ = least <= gain_ ? least : gain_ + (least - gain_) * release_;
            if (least - gain_ < 1e-6) {
                gain_ = least;
            }
            // Whole numbers: a sum of floats would drift, and below the ceiling the gain has to be exactly 1.
            const auto now = static_cast<uint32_t>(gain_ * kOne);
            sum_ += now;
            sum_ -= gains_[gainAt_];
            gains_[gainAt_] = now;
            gainAt_ = gainAt_ + 1 == gains_.size() ? 0 : gainAt_ + 1;

            float* old = late_.data() + size_t{lateAt_} * (channels + 1);
            lateAt_ = lateAt_ + 1 == delay_ ? 0 : lateAt_ + 1;
            const float oldLimit = std::exchange(old[channels], limit);
            for (uint32_t c = 0; c < channels; ++c) {
                std::swap(x[c], old[c]);
            }
            if (sum_ != whole) {
                const auto gain = static_cast<float>(static_cast<double>(sum_) / static_cast<double>(whole));
                for (uint32_t c = 0; c < channels; ++c) {
                    x[c] = std::clamp(x[c] * gain, -oldLimit, oldLimit); // for the last bit
                }
            }
        }
    }

    void reset() noexcept override {
        std::ranges::fill(late_, 0.0f);
        std::ranges::fill(gains_, kOne);
        sum_ = uint64_t{kOne} * gains_.size();
        gain_ = 1;
        first_ = count_ = 0;
    }

private:
    static constexpr uint32_t kOne = 1u << 30;

    struct Need {
        uint64_t frame = 0;
        float gain = 1;
    };

    static float ceiling(const LimiterDesc& d) noexcept { return fromDb(std::clamp(d.ceilingDb, -60.0f, 60.0f)); }

    // The smallest gain of this frame and the `delay_` frames before it: a ring of rising gains, the smallest one first.
    float smallest(float gain) noexcept {
        const size_t size = smallest_.size();
        ++frame_;
        while (count_ > 0 && smallest_[(first_ + count_ - 1) % size].gain >= gain) {
            --count_;
        }
        if (count_ > 0 && smallest_[first_].frame + delay_ < frame_) {
            first_ = (first_ + 1) % size;
            --count_;
        }
        smallest_[(first_ + count_++) % size] = {frame_, gain};
        return smallest_[first_].gain;
    }

    uint32_t sampleRate_, delay_;
    std::vector<float> late_; // frames, each with the ceiling of its time
    uint32_t lateAt_ = 0;
    std::vector<Need> smallest_;
    size_t first_ = 0, count_ = 0;
    uint64_t frame_ = 0;
    std::vector<uint32_t> gains_; // the last ones, kOne = 1
    size_t gainAt_ = 0;
    uint64_t sum_ = 0; // of gains_
    double gain_ = 1;  // double: near its target a float would stand still
    Glide<1> ceiling_;
    float release_;
};

} // namespace

std::unique_ptr<IEffect> makeCompressor(const CompressorDesc& desc, uint32_t sampleRate, uint32_t) {
    return std::make_unique<Compressor>(desc, sampleRate);
}

std::unique_ptr<IEffect> makeLimiter(const LimiterDesc& desc, uint32_t sampleRate, uint32_t channels) {
    return std::make_unique<Limiter>(desc, sampleRate, channels);
}

uint32_t limiterDelayFrames(uint32_t sampleRate) noexcept {
    return (sampleRate + 100) / 200;
}

// ----------------------------------------------------------------------------------------------- ducking

void Ducker::prepare(uint32_t sampleRate) noexcept {
    *this = {};
    blockSeconds_ = static_cast<float>(kBlockFrames) / static_cast<float>(sampleRate);
}

void Ducker::set(const std::optional<DuckDesc>& desc) noexcept {
    on_ = desc.has_value();
    if (on_) {
        threshold_ = fromDb(std::clamp(desc->thresholdDb, -120.0f, 60.0f));
        depthDb_ = std::clamp(desc->depthDb, 0.0f, 120.0f);
        attack_ = std::clamp(desc->attack, 0.0f, kMaxSeconds);
        release_ = std::clamp(desc->release, 0.0f, kMaxSeconds);
    }
    spanDb_ = std::max(depthDb_, -gainDb_);
}

float Ducker::gain(float triggerPeak) noexcept {
    const float target = on_ && triggerPeak > threshold_ ? -depthDb_ : 0.0f;
    const float seconds = target < gainDb_ ? attack_ : release_;
    const float step = seconds > blockSeconds_ ? spanDb_ * blockSeconds_ / seconds : spanDb_;
    gainDb_ = target < gainDb_ ? std::max(gainDb_ - step, target) : std::min(gainDb_ + step, target);
    return gainDb_ == 0 ? 1.0f : fromDb(gainDb_);
}

} // namespace eng::audio::rt
