#pragma once
// Echo cancellation, noise suppression and gain control of a microphone (plan F17 Task 16, option ENG_AUDIO_VOICE). It allocates and
// takes its time: it runs on the thread that CaptureImpl keeps for it, or in Audio::update, never in a callback.
#include <engine/audio/Capture.h>

#include <bit>
#include <cstdint>
#include <memory>
#include <string>

namespace eng::audio {

// The frames of one block: a power of two, 8 to 16 ms.
constexpr uint32_t voiceBlockFrames(uint32_t sampleRate) {
    return std::bit_floor(sampleRate * 16 / 1000);
}

struct VoiceDesc {
    uint32_t sampleRate = 48000;
    uint32_t channels = 1; // of the microphone
    MicProcessing steps; // of the first block
};

class IVoiceProcessor {
public:
    virtual ~IVoiceProcessor() = default;
    // One block of voiceBlockFrames frames in place, interleaved, within -1..1 afterwards. `playedOut` is what the loudspeaker plays,
    // one channel, up to PlayedSignal::kEchoSeconds before its echo; null without echo cancellation.
    virtual void process(float* capture, const float* playedOut, uint32_t frames) = 0;
    // Turns steps on and off, from the next block on. Each one is faded over a block and leaves the state of the others alone.
    virtual void set(const MicProcessing&) = 0;
    virtual bool idle() const = 0; // nothing runs or fades: `process` would leave the samples as they are
    virtual void playedMoved() = 0; // `playedOut` jumps with the next block: what was learned of the echo is void
    virtual std::string applied() const = 0; // "speexdsp: echo, noise, gain": the steps that are on; "none"
};

std::unique_ptr<IVoiceProcessor> makeSpeexProcessor(const VoiceDesc&); // SpeexProcessor.cpp

} // namespace eng::audio
