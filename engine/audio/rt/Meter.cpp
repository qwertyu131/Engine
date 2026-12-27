#include "audio/rt/Meter.h"

#include <algorithm>
#include <cmath>

namespace eng::audio::rt {

void Meter::prepare(uint32_t sampleRate, uint32_t channels) noexcept {
    buckets_ = {};
    channels_ = std::max(channels, 1u);
    bucketFrames_ = std::max(sampleRate / 1000, 1u);
    filled_ = current_ = used_ = 0;
    peak_.store(0, std::memory_order_relaxed);
    rms_.store(0, std::memory_order_relaxed);
}

void Meter::process(const float* interleaved, uint32_t frames) noexcept {
    while (frames > 0) {
        const uint32_t part = std::min(frames, bucketFrames_ - filled_);
        Bucket& b = buckets_[current_];
        for (uint32_t i = 0; i < part * channels_; ++i) {
            const float v = interleaved[i];
            b.peak = std::max(b.peak, std::fabs(v));
            b.squares += static_cast<double>(v) * v;
        }
        interleaved += static_cast<size_t>(part) * channels_;
        frames -= part;
        filled_ += part;
        if (filled_ == bucketFrames_) {
            close();
        }
    }
}

void Meter::close() noexcept {
    used_ = std::min(used_ + 1, kBuckets);
    float peak = 0;
    double squares = 0;
    for (const Bucket& b : buckets_) { // an unused bucket is 0
        peak = std::max(peak, b.peak);
        squares += b.squares;
    }
    peak_.store(peak, std::memory_order_relaxed);
    rms_.store(static_cast<float>(std::sqrt(squares / (static_cast<double>(used_) * bucketFrames_ * channels_))),
               std::memory_order_relaxed);
    current_ = (current_ + 1) % kBuckets;
    buckets_[current_] = {};
    filled_ = 0;
}

Level Meter::level() const noexcept {
    return {peak_.load(std::memory_order_relaxed), rms_.load(std::memory_order_relaxed)};
}

} // namespace eng::audio::rt
