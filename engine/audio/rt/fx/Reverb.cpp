#include "audio/rt/fx/Reverb.h"

#include "audio/rt/Block.h"
#include "audio/rt/fx/Delay.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <vector>

namespace eng::audio::rt {
namespace {

constexpr uint32_t kLines = 8;
constexpr std::array<uint32_t, kLines> kLengths{1103, 1279, 1481, 1699, 1951, 2239, 2557, 2927}; // primes; frames at 48 kHz
constexpr float kMaxPreDelaySeconds = 1.0f;
constexpr float kMinRt60 = 0.05f, kMaxRt60 = 60;
constexpr double kLargestPole = 0.95; // of the low-pass in each line, at damping 1 and 48 kHz

class Reverb final : public IEffect {
public:
    Reverb(const ReverbDesc& desc, uint32_t sampleRate, uint32_t channels)
        : sampleRate_(sampleRate), ramp_(effectRampFrames(sampleRate)),
          before_(preDelay(kMaxPreDelaySeconds), preDelay(desc.preDelay), 2, ramp_) {
        size_t size = 0;
        for (uint32_t i = 0; i < kLines; ++i) {
            lengths_[i] = std::max(1u, static_cast<uint32_t>(std::lround(kLengths[i] * (sampleRate / 48000.0))));
            starts_[i] = size;
            size += lengths_[i];
        }
        lines_.resize(size);
        values_ = Glide<kValues>(values(desc));

        const bool surround = channels > 2;
        const uint32_t count = channels - surround;
        const float share = 1 / std::sqrt(static_cast<float>(count));
        for (uint32_t c = 0, row = 1; c < channels; ++c) {
            if (surround && c == 3) { // LFE
                continue;
            }
            const bool centre = channels == 1 || (surround && c == 2);
            if (centre) {
                left_[c] = right_[c] = share / std::numbers::sqrt2_v<float>;
            } else {
                (c % 2 ? right_ : left_)[c] = share;
            }
            for (uint32_t i = 0; i < kLines; ++i) { // rows of a Hadamard matrix: any two of them give different signals
                signs_[c][i] = std::popcount(row & i) % 2 ? -1.0f : 1.0f;
            }
            ++row;
        }
    }

    void set(const EffectDesc& desc) noexcept override {
        if (const auto* d = std::get_if<ReverbDesc>(&desc)) {
            before_.setDelay(preDelay(d->preDelay));
            values_.moveTo(values(*d), ramp_);
        }
    }

    void process(float* samples, uint32_t frames, uint32_t channels) noexcept override {
        for (float* x = samples; x != samples + size_t{frames} * channels; x += channels) {
            const auto& v = values_.next();
            std::array<float, 2> in{};
            for (uint32_t c = 0; c < channels; ++c) {
                in[0] += left_[c] * x[c];
                in[1] += right_[c] * x[c];
            }
            before_.write(in.data());
            before_.read(in.data());

            std::array<float*, kLines> slot;
            std::array<float, kLines> back;
            float sum = 0;
            for (uint32_t i = 0; i < kLines; ++i) {
                slot[i] = lines_.data() + starts_[i] + at_[i];
                at_[i] = at_[i] + 1 == lengths_[i] ? 0 : at_[i] + 1;
                low_[i] = *slot[i] + v[kPole] * (low_[i] - *slot[i]);
                back[i] = low_[i] * v[i];
                sum += back[i];
            }
            for (uint32_t c = 0; c < channels; ++c) {
                float wet = 0;
                for (uint32_t i = 0; i < kLines; ++i) {
                    wet += signs_[c][i] * low_[i];
                }
                x[c] = v[kDry] * x[c] + v[kWet] * wet;
            }
            sum *= 2.0f / kLines; // Householder: I - 2/N x (all ones), which keeps the energy
            for (uint32_t i = 0; i < kLines; ++i) {
                *slot[i] = back[i] - sum + 0.5f * in[i % 2]; // each side feeds 4 lines
            }
        }
    }

    void reset() noexcept override {
        before_.clear();
        std::ranges::fill(lines_, 0.0f);
        low_.fill(0);
    }

private:
    static constexpr size_t kPole = kLines, kWet = kLines + 1, kDry = kLines + 2, kValues = kLines + 3; // first the line gains

    uint32_t preDelay(float seconds) const noexcept { // one more, because the line is written before it is read
        return 1 + static_cast<uint32_t>(std::lround(double{std::clamp(seconds, 0.0f, kMaxPreDelaySeconds)} * sampleRate_));
    }

    Glide<kValues>::Values values(const ReverbDesc& d) const noexcept {
        Glide<kValues>::Values v{};
        const double frames = double{std::clamp(d.rt60, kMinRt60, kMaxRt60)} * sampleRate_;
        double energy = 0;
        for (uint32_t i = 0; i < kLines; ++i) {
            const double gain = std::pow(10.0, -3.0 * lengths_[i] / frames);
            v[i] = static_cast<float>(gain);
            energy += gain * gain / kLines;
        }
        v[kPole] = static_cast<float>(std::pow(kLargestPole * std::clamp(d.damping, 0.0f, 1.0f), 48000.0 / sampleRate_));
        // The passes through the network add up to 1 / (1 - energy). Divided by it, a long reverb is as loud as a short one.
        v[kWet] = clampGain(d.wet) * static_cast<float>(std::sqrt(1 - energy));
        v[kDry] = clampGain(d.dry);
        return v;
    }

    uint32_t sampleRate_, ramp_;
    DelayLine before_; // the left and the right mix of the input
    std::vector<float> lines_;
    std::array<size_t, kLines> starts_{};
    std::array<uint32_t, kLines> lengths_{}, at_{};
    std::array<float, kLines> low_{};
    Glide<kValues> values_{{}};
    std::array<float, kMaxChannels> left_{}, right_{};
    std::array<std::array<float, kLines>, kMaxChannels> signs_{};
};

} // namespace

std::unique_ptr<IEffect> makeReverb(const ReverbDesc& desc, uint32_t sampleRate, uint32_t channels) {
    return std::make_unique<Reverb>(desc, sampleRate, channels);
}

} // namespace eng::audio::rt
