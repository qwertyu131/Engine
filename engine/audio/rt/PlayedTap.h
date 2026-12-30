#pragma once
// What the engine plays, for the echo canceller of the microphone (plan F17 Task 16). The output's callback writes each finished
// block, mixed down to one channel; the thread that processes the microphone reads. Nothing is kept while no canceller listens.
#include "audio/rt/Block.h"
#include "audio/rt/FrameRing.h"
#include "audio/rt/Guard.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace eng::audio::rt {

class PlayedTap final : public IOutputTap {
public:
    explicit PlayedTap(uint32_t sampleRate) : ring_(size_t{2} * sampleRate, 1) {} // 2 s, as much as waits of the microphone

    void listen(bool on) noexcept { on_.store(on, std::memory_order_release); } // any side

    void write(const float* interleaved, uint32_t frames, uint32_t channels) noexcept ENG_RT override {
        if (!on_.load(std::memory_order_acquire)) {
            return;
        }
        std::array<float, kBlockFrames> mono;
        const float scale = 1.0f / static_cast<float>(channels);
        while (frames > 0) {
            const uint32_t part = std::min(frames, kBlockFrames);
            for (uint32_t i = 0; i < part; ++i) {
                float sum = 0;
                for (uint32_t c = 0; c < channels; ++c) {
                    sum += *interleaved++;
                }
                mono[i] = sum * scale;
            }
            ring_.write(mono.data(), part); // full: the reader has stopped, and finds the place again (PlayedSignal)
            frames -= part;
        }
    }
    size_t read(float* mono, size_t frames) noexcept { return ring_.read(mono, frames); } // the one reader

private:
    std::atomic<bool> on_{false};
    FrameRing ring_;
};

} // namespace eng::audio::rt
