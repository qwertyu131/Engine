#pragma once
// Voices and buses to one block of output (plan F17 Task 2). Built on the control side; apply and renderBlock run in the
// callback.
//
// A voice goes through: source and pitch, the ramps of volume, fades, pause and limit, pan or 3D, its bus. A bus goes
// through: its effects, volume and mute, ducking, level, then to its parent and its sends. The master adds
// au.MasterVolume and the limiter.
#include "audio/rt/Block.h"
#include "audio/rt/Bus.h"
#include "audio/rt/Spsc.h"
#include "audio/rt/Voice.h"
#include "audio/rt/fx/Effect.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace eng::audio::rt {

using EventQueue = Spsc<EngineEvent, kEventCapacity>;

struct MixerDesc {
    uint32_t sampleRate = 48000;
    uint32_t channels = 2;
    uint32_t voicePool = 256;      // most real voices
    uint32_t virtualVoices = 1024; // most voices; voiceSlots() are more
    EventQueue* events = nullptr;  // these two outlive the mixer
    Counters* counters = nullptr;
};

// The slots of the mixer: some to spare, because a voice that was ended for a new one keeps its slot until its VoiceEnded.
uint32_t voiceSlots(uint32_t virtualVoices) noexcept;
// A change of volume, pan or pitch, a pause and a change of the limit take 10 ms.
uint32_t rampFrames(uint32_t sampleRate) noexcept;

class Mixer {
public:
    explicit Mixer(const MixerDesc&); // allocates everything here
    void apply(const Command&) noexcept;
    void renderBlock(float* out) noexcept; // kBlockFrames interleaved frames; overwrites

    // For the control side.
    VoiceStatus::Values voiceStatus(uint32_t slot) const noexcept { return status_[slot].read(); }
    Level busLevel(uint32_t slot) const noexcept { return buses_[slot].meter.level(); }
    float busVolume(uint32_t slot) const noexcept { // now, with mute; 0 before the first block
        return buses_[slot].audible.load(std::memory_order_relaxed);
    }
    uint64_t clock() const noexcept { // frames mixed: up to a block ahead of the output
        return clock_.load(std::memory_order_acquire);
    }

private:
    void on(const cmd::PlayVoice&) noexcept;
    void on(const cmd::StopVoice&) noexcept;
    void on(const cmd::PauseVoice&) noexcept;
    void on(const cmd::FadeVoice&) noexcept;
    void on(const cmd::SetVoicePitch&) noexcept;
    void on(const cmd::SetVoicePan&) noexcept;
    void on(const cmd::SeekVoice&) noexcept;
    void on(const cmd::SetVoiceSpatial&) noexcept;
    void on(const cmd::SetVoiceReal&) noexcept;
    void on(const cmd::MoveVoice&) noexcept;
    void on(const cmd::SetBinaural&) noexcept;
    void on(const cmd::CreateBus&) noexcept;
    void on(const cmd::DestroyBus&) noexcept;
    void on(const cmd::SetBusParent&) noexcept;
    void on(const cmd::SetBusOrder&) noexcept;
    void on(const cmd::SetBusVolume&) noexcept;
    void on(const cmd::SetBusMuted&) noexcept;
    void on(const cmd::SetBusSend&) noexcept;
    void on(const cmd::SetBusDuck&) noexcept;
    void on(const cmd::AddEffect&) noexcept;
    void on(const cmd::SetEffect&) noexcept;
    void on(const cmd::RemoveEffect&) noexcept;
    void on(const cmd::SetListener&) noexcept;
    void on(const cmd::SetWorld&) noexcept;
    void on(const cmd::SetMaster&) noexcept;
    void on(const cmd::SetLimiter&) noexcept;
    void on(const cmd::SetOutputTap&) noexcept {} // Renderer's

    Voice* find(VoiceId) noexcept;
    Bus* bus(uint32_t slot) noexcept; // null = no such bus
    float* busSamples(uint32_t slot) noexcept { return busMix_.data() + size_t{slot} * kBlockFrames * desc_.channels; }

    void renderVoices() noexcept;
    bool renderVoice(Voice&) noexcept; // false: the voice is over
    double steps(Voice&, float doppler, uint32_t frames, double* at) noexcept;
    void mix(Voice&, const float* gain, uint32_t first, uint32_t frames) noexcept;
    void end(Voice&) noexcept;
    void giveBinauralBack(Voice&) noexcept;
    void renderBus(uint32_t slot, bool needPeak) noexcept;

    void emit(const EngineEvent&) noexcept;
    void emitWaiting() noexcept;

    MixerDesc desc_;
    uint32_t ramp_;
    std::vector<Voice> voices_;       // by slot
    std::vector<VoiceStatus> status_; // by slot
    std::vector<uint32_t> list_;      // slots in the order of play
    uint32_t listed_ = 0;
    std::array<Bus, kMaxBuses> buses_;
    cmd::SetBusOrder order_{.count = 1};
    std::array<ChannelMap, kMaxChannels + 1> maps_{}; // by the channels of the source

    Listener listener_;
    cmd::SetWorld world_;
    Ramp masterVolume_;
    std::unique_ptr<IEffect> limiter_;
    bool limiterOn_ = false;

    std::vector<float> busMix_;
    std::vector<float> work_;                                       // of the resampler
    std::array<float, size_t{kBlockFrames} * kMaxChannels> voice_{}; // one voice, in the channels of its source
    std::array<float, size_t{kBlockFrames} * 2> binaural_{};

    std::vector<EngineEvent> waiting_; // a ring: events for a full queue
    size_t waitingFirst_ = 0, waitingCount_ = 0, waitingOthers_ = 0;
    std::atomic<uint64_t> clock_{0};
};

} // namespace eng::audio::rt
