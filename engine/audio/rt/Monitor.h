#pragma once
// Live monitoring (plan F17 Task 6): the microphone's callback writes, the output's callback reads, and the two devices have two
// clocks. The stream holds about `targetMs` of signal and reads up to 0.5 % faster or slower to keep it there. That happens here and
// not through the pitch of the voice: a host that stalls does not stop it, and the filter of rt::Resampler, which is on only above
// ratio 1, would click each time the ratio crosses 1.
#include "audio/rt/Block.h"
#include "audio/rt/FrameRing.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace eng::audio::rt {

class MonitorStream final : public ISourceStream {
public:
    static constexpr double kMaxCorrection = 0.005;

    struct Desc {
        uint32_t channels = 1; // at most kMaxChannels
        uint32_t sampleRate = 48000;
        float targetMs = 40;
        Counters* counters = nullptr; // outlives the stream
    };
    explicit MonitorStream(const Desc& desc)
        : target_(static_cast<size_t>(desc.targetMs * static_cast<float>(desc.sampleRate) / 1000)), sampleRate_(desc.sampleRate),
          ring_(4 * target_, desc.channels), counters_(desc.counters) {}

    // The microphone's side. What does not fit is lost: then nobody reads, and `read` starts anew anyway.
    void write(const float* interleaved, uint32_t frames) noexcept { ring_.write(interleaved, frames); }
    void end() noexcept { ended_.store(true, std::memory_order_release); } // no write follows; any side
    size_t fill() const noexcept { return ring_.available(); }             // frames; any side

    // The output's side. Silence until the target is reached, at the start and after the signal ran dry, which counts as one starved
    // block. Fewer frames only at the end.
    uint32_t read(float* out, uint32_t frames) noexcept override {
        const uint32_t channels = ring_.channels();
        const bool ended = ended_.load(std::memory_order_acquire); // before the ring is asked: then an empty ring is the end
        const size_t fill = ring_.available();
        if (fill > 3 * target_) { // nobody read for a while: the old signal is not worth its delay
            running_ = false;
        }
        if (!running_) {
            if (ended && fill < 2) {
                ring_.read(fresh_.data(), fill);
                return 0;
            }
            if (fill < target_ && !ended) {
                std::fill_n(out, size_t{frames} * channels, 0.0f);
                return frames;
            }
            for (size_t left = fill > target_ ? fill - target_ : 0; left > 0;) {
                left -= ring_.read(fresh_.data(), std::min<size_t>(left, kPart));
            }
            ring_.read(from_.data(), 1);
            ring_.read(to_.data(), 1);
            phase_ = 0;
            smoothFill_ = static_cast<double>(target_);
            running_ = true;
        }
        // The fill jumps with the periods of both devices; half a second of it is smooth. Its distance to the target gives the ratio:
        // two clocks that differ by 0.2 % settle 8 ms beside the target, with a time constant of 4 s, which nobody hears.
        const double target = static_cast<double>(target_);
        smoothFill_ += (static_cast<double>(fill) - smoothFill_) * std::min(1.0, 2.0 * frames / sampleRate_);
        const double ratio = 1 + std::clamp(0.01 * (smoothFill_ - target) / target, -kMaxCorrection, kMaxCorrection);

        for (uint32_t done = 0; done < frames;) {
            const uint32_t part = std::min(frames - done, kPart);
            uint32_t need = 0;
            double phase = phase_;
            for (uint32_t i = 0; i < part; ++i) { // the same sums as below: exactly the frames that they take, at most part + 1
                for (phase += ratio; phase >= 1; phase -= 1) {
                    ++need;
                }
            }
            const auto got = static_cast<uint32_t>(ring_.read(fresh_.data(), need));
            const float* next = fresh_.data();
            const float* const end = next + size_t{got} * channels;
            for (uint32_t i = 0; i < part; ++i, ++done) {
                for (uint32_t c = 0; c < channels; ++c) {
                    out[size_t{done} * channels + c] = from_[c] + (to_[c] - from_[c]) * static_cast<float>(phase_);
                }
                for (phase_ += ratio; phase_ >= 1; phase_ -= 1) {
                    if (next == end) {
                        return dry(out, done + 1, frames, ended);
                    }
                    from_ = to_;
                    std::copy_n(next, channels, to_.data());
                    next += channels;
                }
            }
        }
        return frames;
    }
    bool finished() const noexcept override { return ended_.load(std::memory_order_acquire) && ring_.available() == 0; }

private:
    static constexpr uint32_t kPart = 128;

    uint32_t dry(float* out, uint32_t done, uint32_t frames, bool ended) noexcept {
        running_ = false;
        if (ended) {
            return done;
        }
        std::fill_n(out + size_t{done} * ring_.channels(), size_t{frames - done} * ring_.channels(), 0.0f);
        counters_->streamStarved.fetch_add(1, std::memory_order_relaxed);
        return frames;
    }

    const size_t target_; // frames
    const uint32_t sampleRate_;
    FrameRing ring_;
    Counters* const counters_;
    std::atomic<bool> ended_{false};

    // reader
    bool running_ = false;
    double phase_ = 0; // between from_ and to_
    double smoothFill_ = 0;
    std::array<float, kMaxChannels> from_{}, to_{};
    std::array<float, size_t{kPart + 2} * kMaxChannels> fresh_{};
};

} // namespace eng::audio::rt
