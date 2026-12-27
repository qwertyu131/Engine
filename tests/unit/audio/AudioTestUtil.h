#pragma once
// Helpers of the audio tests (plan F17). Before each test case test_main.cpp clears the counters and the log, and puts every au.*
// cvar back to its default.
#include "audio/Impl.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace eng::audio::test {

// What happened below a rt::CallbackScope, on any thread, since the start of the test case. Must stay 0.
uint64_t testAllocationsInCallback(); // operator new / delete and miniaudio's allocator
uint64_t testLogLinesInCallback();

std::vector<std::string> testLog();         // "warn: text", in order
size_t testLogCount(std::string_view part); // lines that contain `part`

// Without the master limiter there is no delay, and a copy stays exact. Call it before Audio::create.
void makeExact();

inline Audio::Impl& implOf(Audio& audio) {
    return AudioAccess::impl(audio);
}

// A sound in memory without a decoder and without Audio::createSound.
inline SoundHandle makePcm(Audio& audio, std::vector<float> samples, uint32_t channels = 1, uint32_t sampleRate = 48000) {
    SoundEntry entry;
    entry.info = {.frames = samples.size() / channels, .channels = channels, .sampleRate = sampleRate, .format = "pcm"};
    entry.samples = std::make_shared<const std::vector<float>>(std::move(samples));
    return implOf(audio).addSound(std::move(entry));
}

// Renders `frames` frames of an Output::Offline engine.
inline std::vector<float> renderFrames(Audio& audio, size_t frames) {
    std::vector<float> out(frames * audio.channels(), 7.0f);
    if (!audio.render(out)) {
        out.clear();
    }
    return out;
}

inline size_t countEvents(const std::vector<Event>& events, EventType type) {
    size_t n = 0;
    for (const Event& e : events) {
        n += e.type == type;
    }
    return n;
}

} // namespace eng::audio::test
