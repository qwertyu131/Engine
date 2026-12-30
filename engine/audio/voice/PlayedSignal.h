#pragma once
// Puts what the engine played beside what the microphone heard (plan F17 Task 16). An echo canceller looks back kEchoSeconds only,
// and between the two lie the buffers of two devices (up to half a second with Bluetooth) and two clocks. So this class compares the
// two signals twice a second, and moves the played one when its echo is about to leave that reach. One thread.
#include "audio/rt/PlayedTap.h"

#include <cstdint>
#include <memory>
#include <vector>

struct SpeexResamplerState_;

namespace eng::audio {

class PlayedSignal {
public:
    static constexpr double kEchoSeconds = 0.1;     // what the canceller covers
    static constexpr double kMaxDelaySeconds = 0.6; // of an echo that is found

    PlayedSignal(rt::PlayedTap&, uint32_t outputRate, uint32_t captureRate); // drops what the tap holds
    ~PlayedSignal();
    PlayedSignal(const PlayedSignal&) = delete;
    PlayedSignal& operator=(const PlayedSignal&) = delete;

    // Takes what was played. Call it after asking how many frames of the microphone wait; the first call lines up the newest frames
    // of both sides.
    void receive(size_t waitingFrames);
    // The played signal for the next `frames` frames of the microphone, whose first channel is `heard`; silence where nothing was
    // played. True: it moved against the block before.
    bool next(const float* heard, float* played, uint32_t frames);

private:
    struct History { // the newest samples, by their number since the start; before that, zeros
        explicit History(size_t atLeast);
        void push(float v) { samples[end++ & mask] = v; }
        float operator[](uint64_t n) const { return samples[n & mask]; }
        std::vector<float> samples;
        uint64_t mask;
        uint64_t end;
    };
    struct Thin { // the changes of the signal at about 2 kHz: enough to compare, and cheap
        explicit Thin(size_t atLeast) : out(atLeast) {}
        void push(float v, uint32_t factor);
        History out;
        float low1 = 0, low2 = 0, last = 0;
        uint32_t count = 0;
    };
    void play(const float* mono, size_t frames);
    bool align(uint32_t frames); // true: moved

    rt::PlayedTap& tap_;
    const uint32_t rate_;
    const uint32_t factor_; // of Thin
    std::unique_ptr<SpeexResamplerState_, void (*)(SpeexResamplerState_*)> resampler_;
    std::vector<float> fresh_, converted_;
    History played_;
    Thin thinPlayed_, thinHeard_;
    uint64_t next_ = 0; // in played_: what `next` gives next
    bool started_ = false;
    uint64_t heardFrames_ = 0, compareAt_ = 0;
    int64_t seenDelay_ = -1; // thin samples: an echo out of reach, seen once
};

} // namespace eng::audio
