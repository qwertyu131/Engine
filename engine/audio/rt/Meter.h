#pragma once
// Peak and RMS of the last 50 ms (plan F17): bus levels (Task 2) and the microphone (Task 6). One thread calls process, any thread
// calls level.
#include <engine/audio/Types.h>

#include <array>
#include <atomic>
#include <cstdint>

namespace eng::audio::rt {

class Meter {
public:
    void prepare(uint32_t sampleRate, uint32_t channels) noexcept; // before the first process; clears
    void process(const float* interleaved, uint32_t frames) noexcept;
    Level level() const noexcept; // updated once per millisecond of signal

private:
    static constexpr uint32_t kBuckets = 50; // 1 ms each
    struct Bucket {
        float peak = 0;
        double squares = 0;
    };
    void close() noexcept;

    std::array<Bucket, kBuckets> buckets_{};
    uint32_t channels_ = 1;
    uint32_t bucketFrames_ = 48;
    uint32_t filled_ = 0; // frames in the current bucket
    uint32_t current_ = 0;
    uint32_t used_ = 0; // closed buckets, at most kBuckets
    std::atomic<float> peak_{0};
    std::atomic<float> rms_{0};
};

} // namespace eng::audio::rt
