#pragma once
// The values of the audio library (plan F17). Units and axes as glTF: metres, seconds, radians, +Y up, right-handed. Text is
// UTF-8. New members are appended and new enumerators can appear (engine/audio/Version.h).
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>

namespace eng::audio {

// Plain ids issued by one Audio and unknown to every other; 0 = null. A released id is never issued again.
struct SoundHandle {
    uint32_t id = 0;
    explicit operator bool() const { return id != 0; }
    bool operator==(const SoundHandle&) const = default;
};
struct VoiceHandle {
    uint64_t id = 0;
    explicit operator bool() const { return id != 0; }
    bool operator==(const VoiceHandle&) const = default;
};
struct BusHandle { // null = the master bus, wherever a function takes a bus
    uint32_t id = 0;
    explicit operator bool() const { return id != 0; }
    bool operator==(const BusHandle&) const = default;
};
struct EffectHandle {
    uint32_t id = 0;
    explicit operator bool() const { return id != 0; }
    bool operator==(const EffectHandle&) const = default;
};

using Vec3 = std::array<float, 3>;

enum class DeviceKind : uint8_t { Output, Input };

struct DeviceInfo {
    std::string id;
    std::string name;
    DeviceKind kind = DeviceKind::Output;
    bool isDefault = false;
};

// System = the devices of the machine. Null = no device: Audio::update(seconds) is the clock. Offline = Audio::render is the
// clock. Null and Offline decode streamed sounds inside that call, so a stream never starves and a run is repeatable.
enum class Output : uint8_t { System, Null, Offline };

struct AudioDesc {
    Output output = Output::System;
    std::string outputDevice;       // DeviceInfo::id; empty = follow the system default
    uint32_t sampleRate = 48000;    // 8000..192000
    uint32_t channels = 2;          // 1, 2, 6 or 8
    float bufferMs = 20.0f;         // the wanted device period, a hint
    uint32_t voicePool = 256;       // most real voices; au.MaxVoices can lower the used count
    uint32_t virtualVoices = 1024;  // most voices in total
    void* nativeContext = nullptr;  // Android: an AndroidContext (engine/audio/Android.h); else null
};

// The au.* cvars as a description.
AudioDesc descFromCVars();
// Registers the au.* cvars; a second call does nothing. Call it before Renderer::create, else the ini layer reports them as
// unknown. Audio::create and descFromCVars call it too.
void registerCVars();

struct PcmView { // interleaved
    std::span<const float> samples;
    uint32_t channels = 1;
    uint32_t sampleRate = 48000;
};

struct SoundInfo {
    uint64_t frames = 0; // 0 = empty, or the length is unknown (a PCM stream)
    uint32_t channels = 0;
    uint32_t sampleRate = 0;
    bool streamed = false;
    std::string format; // "wav", "flac", "mp3", "vorbis", "opus" or "pcm"
};

enum class Fade : uint8_t { Linear, EqualPower };

enum class Attenuation : uint8_t { None, Inverse, Linear, Exponential };

struct Spatial {
    Vec3 position{};
    Vec3 velocity{};
    Vec3 direction{0, 0, -1};
    Attenuation attenuation = Attenuation::Inverse;
    float refDistance = 1.0f;
    float maxDistance = 100.0f;
    float rolloff = 1.0f;
    float innerConeAngle = 6.2831853f; // full angles
    float outerConeAngle = 6.2831853f;
    float outerConeGain = 0.0f;
    float dopplerFactor = 1.0f;
    float occlusion = 0.0f; // 0 = free, 1 = blocked; the host decides (e.g. with Renderer::pick)
};

struct Listener {
    Vec3 position{};
    Vec3 velocity{};
    Vec3 forward{0, 0, -1};
    Vec3 up{0, 1, 0};
};

struct PlayDesc {
    BusHandle bus;           // null = master
    float volume = 1.0f;     // 0..16
    float pitch = 1.0f;      // 0.125..8
    float pan = 0.0f;        // -1..1, only without `spatial`
    uint8_t priority = 128;  // the higher one wins
    bool loop = false;
    uint64_t loopStart = 0;  // frames of the sound
    uint64_t loopEnd = 0;    // 0 = the end of the sound
    uint64_t startFrame = 0; // position in the sound
    uint64_t atClock = 0;    // Audio::clock() of the first sample; 0 = now
    float fadeInSeconds = 0.0f;
    bool paused = false;
    std::optional<Spatial> spatial;
};

enum class VoiceState : uint8_t { Unknown, Playing, Paused, Virtual, Ended };

struct FilterDesc {
    enum class Type : uint8_t { LowPass, HighPass, BandPass, Notch, Peak, LowShelf, HighShelf } type{};
    float hz = 1000;
    float q = 0.70710678f;
    float gainDb = 0; // Peak and the shelves
};
struct DelayDesc {
    float seconds = 0.25f; // <= 4
    float feedback = 0.3f; // <= 0.95
    float wet = 0.5f;
    float dry = 1.0f;
};
struct ReverbDesc {
    float rt60 = 1.5f; // seconds until the tail is 60 dB down
    float preDelay = 0.02f;
    float damping = 0.5f;
    float wet = 0.3f;
    float dry = 1.0f;
};
struct CompressorDesc {
    float thresholdDb = -18;
    float ratio = 4;
    float attack = 0.01f;
    float release = 0.1f;
    float makeupDb = 0;
};
struct LimiterDesc { // looks 5 ms ahead
    float ceilingDb = -1;
    float release = 0.05f;
};
using EffectDesc = std::variant<FilterDesc, DelayDesc, ReverbDesc, CompressorDesc, LimiterDesc>;

// Lowers a bus while `trigger` is loud.
struct DuckDesc {
    BusHandle trigger;
    float thresholdDb = -40;
    float depthDb = 12;
    float attack = 0.05f;
    float release = 0.3f;
};

struct Level { // linear, over the last 50 ms and all channels
    float peak = 0;
    float rms = 0;
};

// Blocked: a browser waits for a gesture of the user. NoDevice: the clock runs on without output.
enum class DeviceState : uint8_t { Running, Blocked, Suspended, NoDevice, Offline };

struct Stats {
    uint32_t realVoices = 0;
    uint32_t virtualVoices = 0;
    uint64_t underruns = 0;     // gaps in the output of the device
    uint64_t streamStarved = 0; // blocks in which a stream had too little data
    uint64_t droppedEvents = 0; // events lost because the host did not call takeEvents
    double renderMsPeak = 0;    // the longest single render call since create
};

enum class EventType : uint8_t {
    VoiceEnded,           // voice
    DeviceListChanged,
    OutputChanged,        // text = the new device's name
    OutputLost,           // text = the lost device's name
    StateChanged,         // Audio::state
    MicPermissionChanged, // Audio::microphonePermission
    CaptureStarted,       // capture
    CaptureFailed,        // capture, text = Capture::message
};

struct Event {
    EventType type{};
    VoiceHandle voice;
    uint32_t capture = 0; // Capture::id
    std::string text;
};

} // namespace eng::audio
