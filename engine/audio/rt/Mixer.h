#pragma once
// Voices and buses to one block of output (plan F17 Task 2). Built on the control side; apply and renderBlock run in the callback.
#include "audio/rt/Block.h"
#include "audio/rt/Spsc.h"

namespace eng::audio::rt {

using EventQueue = Spsc<EngineEvent, kEventCapacity>;

struct MixerDesc {
    uint32_t sampleRate = 48000;
    uint32_t channels = 2;
    uint32_t voicePool = 256;      // most real voices
    uint32_t virtualVoices = 1024; // voice slots
    EventQueue* events = nullptr;  // these two outlive the mixer
    Counters* counters = nullptr;
};

class Mixer {
public:
    explicit Mixer(const MixerDesc&); // allocates everything here
    void apply(const Command&) noexcept;
    void renderBlock(float* out) noexcept; // kBlockFrames interleaved frames; overwrites

private:
    MixerDesc desc_;
};

} // namespace eng::audio::rt
