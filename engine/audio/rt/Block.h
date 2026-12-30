#pragma once
// What the two sides of the audio library say to each other (plan F17 Task 1, frozen for Tasks 2 to 16): the block size, the
// sources of a voice, every command and every engine event, and the shared counters.
//
// Pointers in a command belong to the control side. It keeps the object alive until the engine event that gives it back:
//   PlayVoice (samples, stream)  -> VoiceEnded
//   AddEffect                    -> EffectReleased, after RemoveEffect
//   SetBinaural                  -> BinauralReleased, after the next SetBinaural of the voice or its end
//   SetOutputTap                 -> TapReleased, after the next SetOutputTap
//   CreateBus (the slot)         -> BusReleased, after DestroyBus
// Such an event is never lost: when the event queue is full, the real-time side keeps it and tries again at the next block.
// Except EffectReleased and BinauralReleased after more than 8192 of them without an Audio::update: the owner of the effects and
// binaurals frees what never came back when Audio ends (plan F17 D11).
#include <engine/audio/Types.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <type_traits>
#include <variant>

namespace eng::audio::rt {

inline constexpr uint32_t kBlockFrames = 128;
inline constexpr uint32_t kMaxChannels = 8;
inline constexpr uint32_t kMaxBuses = 33; // 32 and the master, which is slot 0
inline constexpr uint32_t kMaxEffectsPerBus = 8;
inline constexpr uint32_t kCommandCapacity = 4096;
inline constexpr uint32_t kEventCapacity = 4096;

class IEffect;   // rt/fx/Effect.h
class IBinaural; // rt/Spatial.h

// A sound in memory, interleaved.
struct SourceView {
    const float* samples = nullptr;
    uint64_t frames = 0;
    uint32_t channels = 0;
    uint32_t sampleRate = 0;
};

// A sound that arrives in pieces: a decoded file, a PCM stream, the live microphone. The real-time side calls it.
class ISourceStream {
public:
    virtual ~ISourceStream() = default;
    // Up to `frames` interleaved frames, the count that was there. Fewer while !finished(): starved, and the source counts it.
    virtual uint32_t read(float* out, uint32_t frames) noexcept = 0;
    virtual bool finished() const noexcept = 0; // the end was read
    // The mixer applies a cmd::SeekVoice: what read gives from here on is the new place. Once for each command, before the read of
    // that block; VoiceSource::seek has told the source on the control side.
    virtual void seeked() noexcept {}
};

// Gets every mixed block after the limiter (Task 16: the reference signal of the echo canceller).
class IOutputTap {
public:
    virtual ~IOutputTap() = default;
    virtual void write(const float* interleaved, uint32_t frames, uint32_t channels) noexcept = 0;
};

// Slots are reused; a command or event with another generation than the slot's is stale and has no effect.
struct VoiceId {
    uint32_t slot = 0;
    uint32_t generation = 0; // >= 1 for a voice
    bool operator==(const VoiceId&) const = default;
};

namespace cmd {

struct PlayVoice { // the first values apply at once
    VoiceId voice;
    SourceView memory;               // used when stream is null
    ISourceStream* stream = nullptr; // loops itself
    uint32_t channels = 0;           // of the source, both kinds
    uint32_t sampleRate = 0;
    uint32_t bus = 0;
    float volume = 1, pitch = 1, pan = 0;
    uint64_t loopStart = 0, loopEnd = 0; // loopEnd is resolved: never 0 when `loop`
    uint64_t startFrame = 0;             // a stream already starts there; the position counts from it
    uint64_t atClock = 0;
    uint32_t fadeInFrames = 0;
    bool loop = false, paused = false, spatial = false;
    bool real = true; // false: starts as a virtual voice
    Spatial placement;
};
struct StopVoice {
    VoiceId voice;
    uint32_t fadeFrames = 0;
};
struct PauseVoice {
    VoiceId voice;
    bool paused = false;
};
struct FadeVoice { // setVolume and fadeTo
    VoiceId voice;
    float volume = 1;
    uint32_t frames = 0;
    Fade curve = Fade::Linear;
};
struct SetVoicePitch {
    VoiceId voice;
    float pitch = 1;
};
struct SetVoicePan {
    VoiceId voice;
    float pan = 0;
};
struct SeekVoice { // a stream was told already (VoiceSource::seek)
    VoiceId voice;
    uint64_t frame = 0;
};
struct SetVoiceSpatial {
    VoiceId voice;
    Spatial placement;
};
struct SetVoiceReal { // the ranking of the control side
    VoiceId voice;
    bool real = true;
};
struct MoveVoice {
    VoiceId voice;
    uint32_t bus = 0;
};
struct SetBinaural { // Task 15
    VoiceId voice;
    IBinaural* binaural = nullptr; // null = pan again. A voice that sounds moves over in 10 ms; it gives the old one back after them
};

struct CreateBus {
    uint32_t bus = 0, parent = 0;
};
struct DestroyBus { // its voices, children and effects were moved or removed by commands before this one
    uint32_t bus = 0;
};
struct SetBusParent {
    uint32_t bus = 0, parent = 0;
};
struct SetBusOrder { // children and senders before the buses that they feed; the master last
    uint32_t count = 0;
    std::array<uint8_t, kMaxBuses> slots{};
};
struct SetBusVolume {
    uint32_t bus = 0;
    float volume = 1;
    uint32_t frames = 0;
};
struct SetBusMuted {
    uint32_t bus = 0;
    bool muted = false;
};
struct SetBusSend {
    uint32_t from = 0, to = 0;
    float volume = 0; // 0 removes the send after its ramp
};
struct SetBusDuck { // the trigger's peak is that of the block before, so ducking does not change the bus order
    uint32_t bus = 0, trigger = 0;
    bool on = false;
    DuckDesc duck; // the handle in it is not used
};

struct AddEffect {
    uint32_t bus = 0;
    IEffect* effect = nullptr; // becomes the last one of the bus
};
struct SetEffect {
    IEffect* effect = nullptr;
    EffectDesc desc;
};
struct RemoveEffect {
    uint32_t bus = 0;
    IEffect* effect = nullptr;
};

struct SetListener {
    Listener listener;
};
struct SetWorld { // au.DopplerFactor, au.SpeedOfSound
    float dopplerFactor = 1, speedOfSound = 343;
};
struct SetMaster { // au.MasterVolume, au.Mute; beside the volume of the master bus
    float volume = 1;
    bool muted = false;
};
struct SetLimiter { // au.Limiter
    bool on = true;
};
struct SetOutputTap { // Task 16; handled by Renderer, not by Mixer. The next change only after TapReleased
    IOutputTap* tap = nullptr;
};

} // namespace cmd

using Command = std::variant<cmd::PlayVoice, cmd::StopVoice, cmd::PauseVoice, cmd::FadeVoice, cmd::SetVoicePitch, cmd::SetVoicePan,
                             cmd::SeekVoice, cmd::SetVoiceSpatial, cmd::SetVoiceReal, cmd::MoveVoice, cmd::SetBinaural,
                             cmd::CreateBus, cmd::DestroyBus, cmd::SetBusParent, cmd::SetBusOrder, cmd::SetBusVolume,
                             cmd::SetBusMuted, cmd::SetBusSend, cmd::SetBusDuck, cmd::AddEffect, cmd::SetEffect,
                             cmd::RemoveEffect, cmd::SetListener, cmd::SetWorld, cmd::SetMaster, cmd::SetLimiter,
                             cmd::SetOutputTap>;
static_assert(std::is_trivially_copyable_v<Command>);

namespace evt {

struct VoiceEnded { // once per voice, whatever ended it; its source is no longer read
    VoiceId voice;
};
struct BusReleased {
    uint32_t bus = 0;
};
struct EffectReleased {
    IEffect* effect = nullptr;
};
struct BinauralReleased {
    IBinaural* binaural = nullptr;
};
struct TapReleased {
    IOutputTap* tap = nullptr;
};

} // namespace evt

using EngineEvent = std::variant<evt::VoiceEnded, evt::BusReleased, evt::EffectReleased, evt::BinauralReleased, evt::TapReleased>;
static_assert(std::is_trivially_copyable_v<EngineEvent>);

// Written where the problem happens, read by Audio::stats and logged by Audio::update.
struct Counters {
    std::atomic<uint64_t> underruns{0};
    std::atomic<uint64_t> streamStarved{0};
    std::atomic<uint64_t> badSamples{0}; // NaN or infinity, replaced by 0
    std::atomic<uint64_t> renderNsPeak{0};
};

} // namespace eng::audio::rt
