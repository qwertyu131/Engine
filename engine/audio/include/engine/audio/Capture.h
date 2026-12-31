#pragma once
// Microphone capture (plan F17). Only Audio::openCapture opens a microphone; nothing else in the library does. Same threading
// rule as Audio.
#include <engine/Result.h>
#include <engine/audio/Types.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>

namespace eng::audio {

enum class MicPermission : uint8_t {
    Unknown,
    NotRequired,
    NotAsked,
    Granted,
    Denied,
    Restricted,
    UsageDescriptionMissing, // Apple: no NSMicrophoneUsageDescription in the program's Info.plist; it cannot ask or open
};

enum class CaptureFailure : uint8_t {
    None,
    PermissionDenied,
    NotAsked,
    NotSecureContext,
    UsageDescriptionMissing,
    NoDevice,
    DeviceBusy,
    DeviceLost,
    Unsupported,
};

enum class CaptureState : uint8_t { Opening, Running, Stopped, Failed };

// The three steps that can improve the signal; each works without the others.
struct MicProcessing {
    bool echoCancellation = false;
    bool noiseSuppression = false;
    bool autoGain = false;
    bool operator==(const MicProcessing&) const = default;
};

struct CaptureDesc {
    std::string device; // DeviceInfo::id; empty = au.InputDevice, then the system default
    uint32_t sampleRate = 48000;
    uint32_t channels = 1;
    float ringSeconds = 2.0f;
    bool echoCancellation = false; // wishes at the start, beside the cvars au.Mic.*; Capture::appliedProcessing says what runs
    bool noiseSuppression = false;
    bool autoGain = false;
};

enum class SampleFormat : uint8_t { Pcm16, Pcm24, Float32 };

struct RecordDesc {
    std::filesystem::path path;
    SampleFormat format = SampleFormat::Pcm16;
    double maxSeconds = 0; // 0 = no limit
    bool overwrite = false;
};

struct RecordInfo {
    uint64_t frames = 0;
    double seconds = 0;
    uint64_t overruns = 0;
};

struct CaptureImpl; // internal

class Capture { // owned by Audio, valid until Audio::closeCapture
public:
    Capture(const Capture&) = delete;
    Capture& operator=(const Capture&) = delete;

    uint32_t id() const; // Event::capture; never 0
    CaptureState state() const;
    CaptureFailure failure() const;
    std::string message() const; // why it failed, for people

    size_t available() const;                  // frames
    size_t read(std::span<float> interleaved); // frames copied; never waits
    Level level() const;
    uint64_t overruns() const;             // frames lost because `read` came too late
    std::string appliedProcessing() const; // "none", "browser: echo, noise", "speexdsp: noise": now
    // Turns the steps on and off while the microphone is open; a recording goes on without a gap. An error when this program has none
    // of them. In a browser the answer comes later, and it can be no: appliedProcessing tells.
    Result<void> setProcessing(const MicProcessing&);

    Result<void> startRecording(const RecordDesc&); // a WAV file
    Result<RecordInfo> stopRecording();

    Result<void> setMonitor(BusHandle bus, float volume); // live monitoring: off until this call
    void stopMonitor();

private:
    friend struct CaptureImpl;
    explicit Capture(CaptureImpl& impl) : impl_(&impl) {}
    ~Capture() = default;
    CaptureImpl* impl_;
};

} // namespace eng::audio
