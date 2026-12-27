#pragma once
// A ring of sample frames between two threads (plan F17): stream decoding and PCM streams (Task 3), the microphone (Task 6). One
// thread writes, one reads, nobody waits. Any capacity; memory only in the constructor.
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace eng::audio::rt {

class FrameRing {
public:
    FrameRing(size_t frames, uint32_t channels) : samples_(frames * channels), frames_(frames), channels_(channels) {}

    size_t capacity() const noexcept { return frames_; }
    uint32_t channels() const noexcept { return channels_; }
    size_t available() const noexcept { // to read
        const uint64_t head = head_.load(std::memory_order_acquire);
        return static_cast<size_t>(tail_.load(std::memory_order_acquire) - head);
    }

    size_t write(const float* interleaved, size_t frames) noexcept { // the count that fitted; the rest is the caller's
        const uint64_t tail = tail_.load(std::memory_order_relaxed);
        frames = std::min(frames, frames_ - static_cast<size_t>(tail - head_.load(std::memory_order_acquire)));
        forEachPart(tail, frames, [&](size_t at, size_t done, size_t count) {
            std::copy_n(interleaved + done * channels_, count * channels_, samples_.data() + at * channels_);
        });
        tail_.store(tail + frames, std::memory_order_release);
        return frames;
    }

    size_t read(float* interleaved, size_t frames) noexcept { // the count that was there
        const uint64_t head = head_.load(std::memory_order_relaxed);
        frames = std::min(frames, static_cast<size_t>(tail_.load(std::memory_order_acquire) - head));
        forEachPart(head, frames, [&](size_t at, size_t done, size_t count) {
            std::copy_n(samples_.data() + at * channels_, count * channels_, interleaved + done * channels_);
        });
        head_.store(head + frames, std::memory_order_release);
        return frames;
    }

private:
    template <class F>
    void forEachPart(uint64_t position, size_t frames, F&& copy) const noexcept { // two parts at the end of the memory
        for (size_t done = 0; done < frames;) {
            const auto at = static_cast<size_t>((position + done) % frames_);
            const size_t count = std::min(frames - done, frames_ - at);
            copy(at, done, count);
            done += count;
        }
    }

    std::vector<float> samples_;
    size_t frames_;
    uint32_t channels_;
    std::atomic<uint64_t> head_{0}; // frames read
    std::atomic<uint64_t> tail_{0}; // frames written
};

} // namespace eng::audio::rt
