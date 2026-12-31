#pragma once
// The state of one voice inside Mixer (plan F17 Task 2).
#include "audio/rt/Bus.h"
#include "audio/rt/Resampler.h"
#include "audio/rt/fx/Biquad.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace eng::audio::rt {

using ChannelGains = std::array<float, kMaxChannels>; // per output channel

// The gains of `pan` for `outputs` channels, exactly 1 at the centre. A mono sound (`inputs` = 1) has constant power, 1.4142
// and 0 at a hard side. In a sound with more channels only the far side gets quieter.
ChannelGains panLaw(float pan, uint32_t inputs, uint32_t outputs) noexcept;

// How `inputs` channels of a sound go to `outputs` channels: gain[out][in].
struct ChannelMap {
    std::array<ChannelGains, kMaxChannels> gain{};
};
ChannelMap channelMap(uint32_t inputs, uint32_t outputs) noexcept;

struct Voice {
    VoiceId id;
    bool active = false;
    bool listed = false;  // in the list of the mixer
    bool started = false; // its first sample was rendered
    bool real = true;
    bool paused = false;
    bool stopping = false;
    bool spatial = false;
    bool placed = false; // `placement` was evaluated once
    uint32_t bus = 0;
    uint32_t channels = 1, sampleRate = 0; // of the source
    uint64_t atClock = 0;
    uint32_t seeks = 0; // SeekVoice commands taken

    Resampler source;
    // The ramps count the frames that the voice plays: they stand still while it is paused.
    Ramp volume, fadeIn;
    Ramp stop;    // 1 to 0, then the voice ends
    Ramp running; // 0 = paused
    Ramp mixed;   // 0 = virtual
    Ramp pitch;
    Ramp panMove{0.0f}; // 0 to 1: from panFrom to panTo
    ChannelGains panFrom{}, panTo{};
    float pan = 0;

    Spatial placement;
    float doppler = 1;
    Ramp distance; // the gain of `placement`, for `binaural`; else it is a part of panTo
    BiquadCoefficients lowPass; // occlusion
    BiquadState lowPassState;
    float lowPassHz = 0; // 0 = no filter
    IBinaural* binaural = nullptr;
    Ramp binauralMix{0.0f}; // 1 = only `binaural` is heard, 0 = only the pan; on its way to 0 `binaural` is given back at the end
    uint32_t binauralWait = 0; // frames until `binauralMix` moves: a new `binaural` in the middle of a sound starts with a jump
    uint32_t tailed = 0;    // frames after the end of the source, for IBinaural::tailFrames

    void play(const cmd::PlayVoice&, uint32_t outputs) noexcept;
    void movePan(const ChannelGains& target, uint32_t frames) noexcept; // from the gains of now; 0 = at once
};

// What the control side reads of a voice. The mixer writes it at each block and at each command that changes it; `version` is odd
// meanwhile.
struct VoiceStatus {
    struct Values {
        uint32_t generation = 0; // the voice that this is about
        uint32_t seeks = 0;      // SeekVoice commands that it took
        bool ended = false;
        float volume = 0; // now, without the fade of stop, pause and limit
        // In the last block the source position was from + step * k at frame `first` + k, up to `frames` frames.
        double from = 0, step = 0;
        uint32_t first = 0, frames = 0;
    };
    void write(const Values&) noexcept;
    Values read() const noexcept; // control side

    std::atomic<uint32_t> version{0};
    std::atomic<uint32_t> generation{0}, seeks{0}, first{0}, frames{0};
    std::atomic<bool> ended{false};
    std::atomic<float> volume{0};
    std::atomic<double> from{0}, step{0};
};

} // namespace eng::audio::rt
