#pragma once
// The composition of the library (plan F17 Task 1, frozen for Tasks 2 to 7): what Audio.cpp owns, and the functions through which
// the tasks reach each other. Everything here runs on the control side.
//
// Audio.cpp calls the hooks below; a task fills the bodies in its own file and keeps its state behind its own opaque pointer.
//   create   xxxCreate in the order voices, sounds, effects, capture, devices; the first error ends Audio::create
//   update   cvars -> voicesUpdate, soundsUpdate, captureUpdate, devicesUpdate -> flush -> IBackend::poll -> devicesEvent and
//            captureEvent for each backend event -> Worker::runPending -> xxxEvent for each engine event -> flush
//   destroy  capture closed, output closed, worker joined, then the states in the order capture, devices, effects, voices, sounds,
//            then the renderer and the backend
#include "audio/Backend.h"
#include "audio/Cvars.h"
#include "audio/Worker.h"
#include "audio/rt/Renderer.h"

#include <engine/audio/Audio.h>

#if ENG_AUDIO_VOICE
#include "audio/rt/PlayedTap.h"
#endif

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace eng::audio {

struct VoicesState;  // AudioVoices.cpp, Task 2
struct SoundsState;  // AudioSounds.cpp, Task 3
struct EffectsState; // AudioEffects.cpp, Task 4
struct DevicesState; // AudioDevices.cpp, Task 7
struct CaptureImpl;  // Capture.cpp, Task 6 (named in Capture.h)

// A pointer to a type that only one .cpp knows: that file fills it with makeOpaque.
template <class T>
using Opaque = std::unique_ptr<T, void (*)(T*)>;
template <class T, class... Args>
Opaque<T> makeOpaque(Args&&... args) {
    return {new T(std::forward<Args>(args)...), [](T* p) { delete p; }};
}

// What a voice plays.
struct VoiceSource {
    rt::SourceView memory;                    // used when `stream` is null
    rt::ISourceStream* stream = nullptr;      // starts at PlayDesc::startFrame, loops itself
    uint32_t channels = 0;                    // of either kind
    uint32_t sampleRate = 0;
    uint64_t frames = 0;                      // length; 0 with a stream = not known
    std::shared_ptr<const void> owner;        // keeps the samples or the stream alive; dropped after VoiceEnded
    std::function<void(uint64_t frame)> seek; // streams: called before cmd::SeekVoice is sent; empty = cannot seek
};

struct SoundEntry {
    SoundInfo info;
    std::shared_ptr<const std::vector<float>> samples;           // a sound in memory; null for a stream
    std::function<Result<VoiceSource>(const PlayDesc&)> open;    // streams: called once per voice
    std::function<void()> released;                              // optional: Audio::releaseSound was called
    std::function<size_t(std::span<const float> samples)> write; // PCM streams: Audio::writePcm
};

// Commands wait here until they fit into the queue; none is lost or reordered. What one flush finds is one group and takes effect
// at one block; only more than rt::kCommandCapacity commands are split.
class CommandBuffer {
public:
    using Submit = std::function<bool(std::span<const rt::Command>)>;

    void send(const rt::Command& command) { group_.push_back(command); }
    void flush(const Submit& submit); // `submit` takes a whole group or returns false
    size_t waiting() const;           // commands

private:
    std::vector<rt::Command> group_;
    std::deque<std::vector<rt::Command>> full_; // closed groups, the oldest first
};

struct Audio::Impl {
    explicit Impl(const AudioDesc&, std::unique_ptr<IBackend>, bool threadedWorker);
    ~Impl();
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    const AudioDesc desc;
    // Output::Null and Offline: the output is pulled on the control side, so streams are filled there (soundsFill), not by the
    // worker, and the worker has no thread.
    const bool synchronous;
    CvarValues cvars; // since the last update

    rt::Counters counters;
    std::unique_ptr<rt::Renderer> renderer;
    std::unique_ptr<IBackend> backend; // null with Output::Offline
    std::unique_ptr<Worker> worker;    // never null while a task's function runs

    void send(const rt::Command& command) { commands.send(command); }
    void flush();
    void event(Event); // for Audio::takeEvents
    CommandBuffer commands;
    std::vector<Event> events;
    uint64_t droppedEvents = 0;

    SoundHandle addSound(SoundEntry); // all ways to make a sound end here; also the makePcm of the tests
    std::unordered_map<uint32_t, SoundEntry> sounds;
    uint32_t lastSound = 0;

    Opaque<SoundsState> soundsState{nullptr, nullptr};
    Opaque<VoicesState> voicesState{nullptr, nullptr};
    Opaque<EffectsState> effectsState{nullptr, nullptr};
    Opaque<DevicesState> devicesState{nullptr, nullptr};
    Opaque<CaptureImpl> captureState{nullptr, nullptr};

#if ENG_AUDIO_VOICE
    std::unique_ptr<rt::PlayedTap> playedTap; // Task 16: made by the first echo canceller; the renderer has it until the end
#endif

    double logWait = 0; // seconds until the counters may be logged again
    uint64_t loggedUnderruns = 0, loggedStarved = 0, loggedBadSamples = 0, loggedDropped = 0;
};

struct AudioAccess { // the way from the public class to Impl
    static Audio::Impl& impl(Audio& audio) { return *audio.impl_; }
    static std::unique_ptr<Audio> make(std::unique_ptr<Audio::Impl> impl) {
        return std::unique_ptr<Audio>(new Audio(std::move(impl)));
    }
};

// The render function of every OutputRequest; `user` is the Impl. Audio::render uses it too.
void renderOutput(void* user, float* out, uint32_t frames) noexcept;

// VoiceHandle <-> VoiceId.
inline VoiceHandle toHandle(rt::VoiceId id) {
    return {uint64_t{id.generation} << 32 | id.slot};
}
inline rt::VoiceId toVoiceId(VoiceHandle handle) {
    return {static_cast<uint32_t>(handle.id), static_cast<uint32_t>(handle.id >> 32)};
}

// --- AudioVoices.cpp (Task 2) ---
Result<void> voicesCreate(Audio::Impl&); // sends the first SetMaster, SetWorld and SetLimiter
void voicesUpdate(Audio::Impl&, double seconds); // the ranking, and the cvars of those three commands
void voicesEvent(Audio::Impl&, const rt::EngineEvent&); // VoiceEnded, BusReleased
void voicesStats(const Audio::Impl&, Stats&); // realVoices, virtualVoices
Result<VoiceHandle> playSource(Audio::Impl&, VoiceSource, const PlayDesc&); // Audio::play = openVoiceSource + playSource; Task 6
std::optional<uint32_t> busSlot(const Audio::Impl&, BusHandle); // null = the master, slot 0; empty = no such bus

// --- AudioSounds.cpp (Task 3) ---
Result<void> soundsCreate(Audio::Impl&);
void soundsUpdate(Audio::Impl&, double seconds);
Result<VoiceSource> openVoiceSource(Audio::Impl&, SoundHandle, const PlayDesc&); // Error 2 for an unknown sound
// Before each block when `synchronous`: every playing stream then holds what one block can use, up to pitch 8.
void soundsFill(Audio::Impl&) noexcept;

// --- AudioEffects.cpp (Task 4) ---
Result<void> effectsCreate(Audio::Impl&);
void effectsEvent(Audio::Impl&, const rt::EngineEvent&); // EffectReleased
void effectsBusDestroyed(Audio::Impl&, uint32_t bus);    // Audio::destroyBus, before cmd::DestroyBus: removes its effects and ducks

// --- AudioDevices.cpp (Task 7) ---
Result<void> devicesCreate(Audio::Impl&); // opens the output
void devicesUpdate(Audio::Impl&, double seconds);
void devicesEvent(Audio::Impl&, const BackendEvent&);
bool outputStopped(const Audio::Impl&); // nobody pulls frames now: Audio::update takes the commands itself

// --- Capture.cpp (Task 6) ---
Result<void> captureCreate(Audio::Impl&);
void captureUpdate(Audio::Impl&, double seconds);
void captureEvent(Audio::Impl&, const BackendEvent&); // the Capture* types, Permission, Interrupted

} // namespace eng::audio
