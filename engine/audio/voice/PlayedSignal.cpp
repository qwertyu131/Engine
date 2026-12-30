#include "audio/voice/PlayedSignal.h"

#include <speex/speex_resampler.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <new>

namespace eng::audio {
namespace {

constexpr double kWindowSeconds = 1;      // that is compared
constexpr double kCompareSeconds = 0.5;   // between two comparisons
constexpr double kMarginSeconds = 0.01;   // by which the played signal is ahead of its echo after a move
constexpr double kLeastAheadSeconds = 0.003;
constexpr double kLikeness = 0.3;         // of 1: from here on it is an echo and no accident
constexpr size_t kReadFrames = 1024;

} // namespace

PlayedSignal::History::History(size_t atLeast) : samples(std::bit_ceil(atLeast)), mask(samples.size() - 1), end(samples.size()) {}

void PlayedSignal::Thin::push(float v, uint32_t factor) {
    const float a = 1.5f / static_cast<float>(factor); // two poles at about 500 Hz: what is folded back stays small
    low1 += std::min(a, 1.0f) * (v - low1);
    low2 += std::min(a, 1.0f) * (low1 - low2);
    if (++count == factor) {
        count = 0;
        out.push(low2 - last); // the difference: a hum or an offset says nothing about the delay
        last = low2;
    }
}

PlayedSignal::PlayedSignal(rt::PlayedTap& tap, uint32_t outputRate, uint32_t captureRate)
    : tap_(tap), rate_(captureRate), factor_(std::max(1u, captureRate / 2000)), resampler_(nullptr, &speex_resampler_destroy),
      fresh_(kReadFrames), played_(size_t{4} * captureRate), thinPlayed_(size_t{4} * captureRate / factor_),
      thinHeard_(size_t{4} * captureRate / factor_), next_(played_.end) {
    if (outputRate != captureRate) {
        int error = RESAMPLER_ERR_SUCCESS;
        resampler_.reset(speex_resampler_init(1, outputRate, captureRate, SPEEX_RESAMPLER_QUALITY_DEFAULT, &error));
        if (!resampler_) {
            throw std::bad_alloc();
        }
        speex_resampler_skip_zeros(resampler_.get());
        converted_.resize(static_cast<size_t>(double{kReadFrames} * captureRate / outputRate) + 16);
    }
    while (tap_.read(fresh_.data(), fresh_.size()) > 0) {
    }
}

PlayedSignal::~PlayedSignal() = default;

void PlayedSignal::play(const float* mono, size_t frames) {
    for (size_t i = 0; i < frames; ++i) {
        const float v = std::isfinite(mono[i]) ? mono[i] : 0.0f;
        played_.push(v);
        thinPlayed_.push(v, factor_);
    }
}

void PlayedSignal::receive(size_t waitingFrames) {
    while (const size_t got = tap_.read(fresh_.data(), fresh_.size())) {
        if (!resampler_) {
            play(fresh_.data(), got);
            continue;
        }
        for (size_t done = 0; done < got;) {
            auto in = static_cast<spx_uint32_t>(got - done);
            auto out = static_cast<spx_uint32_t>(converted_.size());
            speex_resampler_process_float(resampler_.get(), 0, fresh_.data() + done, &in, converted_.data(), &out);
            play(converted_.data(), out);
            if (in == 0 && out == 0) {
                break;
            }
            done += in;
        }
    }
    if (!started_) {
        started_ = true;
        next_ = played_.end - std::min<uint64_t>(waitingFrames, played_.mask);
    }
}

bool PlayedSignal::next(const float* heard, float* played, uint32_t frames) {
    for (uint32_t i = 0; i < frames; ++i) {
        thinHeard_.push(std::isfinite(heard[i]) ? std::clamp(heard[i], -1.0f, 1.0f) : 0.0f, factor_);
    }
    heardFrames_ += frames;
    // Nothing was played for this time (yet): that is silence, and what comes later comes later. The first samples fall to 0 without a
    // step: when the clock of the output is the slower one, one sample is missing now and then.
    while (next_ + frames > played_.end) {
        const float v = 0.9f * played_[played_.end - 1];
        const float fading = std::abs(v) > 1e-5f ? v : 0.0f;
        play(&fading, 1);
    }
    bool moved = false;
    if (played_.end - next_ > played_.mask) { // the microphone stood still for seconds
        next_ = played_.end - frames;
        moved = true;
    }
    if (heardFrames_ >= compareAt_) {
        compareAt_ = heardFrames_ + static_cast<uint64_t>(kCompareSeconds * rate_);
        moved = align(frames) || moved;
    }
    for (uint32_t i = 0; i < frames; ++i) {
        played[i] = played_[next_++];
    }
    return moved;
}

bool PlayedSignal::align(uint32_t frames) {
    const double thinRate = static_cast<double>(rate_) / factor_;
    const auto window = static_cast<int64_t>(kWindowSeconds * thinRate);
    const auto delays = static_cast<int64_t>(kMaxDelaySeconds * thinRate);
    // How far back from the newest played sample the block ends that `next` would give for the newest heard one.
    const int64_t current = static_cast<int64_t>(played_.end - next_ - frames) / factor_;

    double heardEnergy = 0;
    for (int64_t i = 0; i < window; ++i) {
        const double h = thinHeard_.out[thinHeard_.out.end - 1 - i];
        heardEnergy += h * h;
    }
    double playedEnergy = 0; // of the window at `delay`
    for (int64_t i = 0; i < window; ++i) {
        const double p = thinPlayed_.out[thinPlayed_.out.end - 1 - i];
        playedEnergy += p * p;
    }
    const double least = 1e-10 * static_cast<double>(window); // rms 1e-5: nothing is played, or nothing is heard
    // In reach: the canceller sees the echo.
    const int64_t from = current == 0 ? 0 : current + static_cast<int64_t>(std::ceil(kLeastAheadSeconds * thinRate));
    const int64_t to = current + static_cast<int64_t>((kEchoSeconds - 0.02) * thinRate);
    double best = 0, bestInReach = 0;
    int64_t bestDelay = -1;
    if (heardEnergy > least) {
        for (int64_t delay = 0; delay < delays; ++delay) {
            if (playedEnergy > least) {
                double product = 0;
                for (int64_t i = 0; i < window; ++i) {
                    product += double{thinHeard_.out[thinHeard_.out.end - 1 - i]} * thinPlayed_.out[thinPlayed_.out.end - 1 - delay - i];
                }
                const double likeness = std::abs(product) / std::sqrt(heardEnergy * playedEnergy); // a microphone may be inverted
                if (likeness > best) {
                    best = likeness;
                    bestDelay = delay;
                }
                if (delay >= from && delay <= to) {
                    bestInReach = std::max(bestInReach, likeness);
                }
            }
            const double leaves = thinPlayed_.out[thinPlayed_.out.end - 1 - delay];
            const double enters = thinPlayed_.out[thinPlayed_.out.end - 1 - delay - window];
            playedEnergy += enters * enters - leaves * leaves;
        }
    }
    if (best < kLikeness || bestInReach >= 0.9 * best) {
        seenDelay_ = -1;
        return false;
    }
    const auto same = static_cast<int64_t>(0.003 * thinRate);
    if (seenDelay_ < 0 || std::abs(bestDelay - seenDelay_) > same) { // once can be an accident
        seenDelay_ = bestDelay;
        return false;
    }
    seenDelay_ = -1;
    const auto back = std::max<int64_t>(0, bestDelay * factor_ - static_cast<int64_t>(kMarginSeconds * rate_));
    next_ = played_.end - static_cast<uint64_t>(back) - frames;
    return true;
}

} // namespace eng::audio
