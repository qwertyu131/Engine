#pragma once
// eng::audio::Audio (plan F17): playback, mixing, 3D sound and the microphone. The renderer does not need this library, and it
// does not need the renderer.
//
// Thread: one thread at a time calls the functions of an Audio and of its Capture, like eng::Renderer. The library calls no
// function of the host from another thread: finished voices and permission answers are events, which `update` collects.
// Errors: exit code 2 = wrong use or a file, 3 = device or permission. An unknown or ended handle gives false, an empty value or
// no effect. A null BusHandle is the master bus.
// Time: changes take effect together at the next block of 128 frames after `update`, `play` or `render`. Volume, pan and pitch
// changes ramp over 10 ms; the first values of a voice apply at once.
#include <engine/Result.h>
#include <engine/audio/Capture.h>
#include <engine/audio/Types.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace eng::audio {

class Audio {
public:
    static Result<std::unique_ptr<Audio>> create(const AudioDesc&);
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    void update(double seconds); // once per frame; `seconds` is the clock of Output::Null
    std::vector<Event> takeEvents();
    DeviceState state() const;
    Stats stats() const;
    uint64_t clock() const; // frames rendered since create
    uint32_t sampleRate() const;
    uint32_t channels() const;
    uint32_t outputLatencyFrames() const; // 240 at 48 kHz with the master limiter, else 0; the device's latency excluded
    void suspend();                       // stops the output and the clock; no effect with Output::Offline
    void resume();                        // in a browser: call it from a gesture of the user
    Result<void> render(std::span<float> interleaved); // Output::Offline only

    std::vector<DeviceInfo> devices(DeviceKind) const; // opens nothing
    Result<void> setOutputDevice(std::string_view id); // empty = follow the system default

    Result<SoundHandle> loadSound(const std::filesystem::path&, bool stream = false);
    Result<SoundHandle> loadSound(std::span<const std::byte> file, bool stream = false); // copied
    Result<SoundHandle> createSound(const PcmView&);                                     // copied
    Result<SoundHandle> createPcmStream(uint32_t channels, uint32_t sampleRate, float bufferSeconds);
    size_t writePcm(SoundHandle, std::span<const float> interleaved); // frames taken
    std::optional<SoundInfo> soundInfo(SoundHandle) const;
    void releaseSound(SoundHandle); // voices that play it end normally

    Result<VoiceHandle> play(SoundHandle, const PlayDesc& = {});
    void stop(VoiceHandle, float fadeSeconds = 0.0f);
    bool setPaused(VoiceHandle, bool);
    bool setVolume(VoiceHandle, float);
    bool setPitch(VoiceHandle, float);
    bool setPan(VoiceHandle, float);
    bool fadeTo(VoiceHandle, float volume, float seconds, Fade = Fade::Linear);
    bool seek(VoiceHandle, uint64_t frame);
    std::optional<uint64_t> position(VoiceHandle) const;
    bool setSpatial(VoiceHandle, const Spatial&);
    void setListener(const Listener&);
    VoiceState voiceState(VoiceHandle) const;

    Result<BusHandle> createBus(std::string_view name, BusHandle parent = {}); // at most 32 beside the master
    void destroyBus(BusHandle);                                                // its voices and children move to the parent
    bool setBusVolume(BusHandle, float, float seconds = 0.0f);
    bool setBusMuted(BusHandle, bool);
    bool setSend(BusHandle from, BusHandle to, float volume); // false if it would make a cycle
    bool setDuck(BusHandle target, const std::optional<DuckDesc>&);
    Level busLevel(BusHandle) const;
    Result<EffectHandle> addEffect(BusHandle, const EffectDesc&); // at most 8 per bus, in order
    bool setEffect(EffectHandle, const EffectDesc&);              // the kind of effect cannot change
    void removeEffect(EffectHandle);

    MicPermission microphonePermission() const; // opens nothing
    void requestMicrophone();                   // the answer: the event MicPermissionChanged
    Result<Capture*> openCapture(const CaptureDesc& = {});
    void closeCapture(Capture*);

    struct Impl; // internal

private:
    friend struct AudioAccess;
    explicit Audio(std::unique_ptr<Impl>);
    std::unique_ptr<Impl> impl_;
};

} // namespace eng::audio
