#pragma once
// The seam between the library and the devices (plan F17 Task 1). Implementations: MaBackend (system/, native platforms),
// WebBackend (web/), NullBackend.cpp and the FakeBackend of the tests. Offline output has no backend.
//
// Threads: every function is called on the control side, except `devices`, which the Worker may call at the same time as another
// function runs. The render and capture functions of a request are called on the backend's own threads, one call at a time each,
// under the rules of rt/Guard.h. closeOutput, closeCapture and suspend return after the last such call has returned.
//
// Errors: an open function gives an Error only when nothing was started and no event will follow. A capture that the system
// refuses, now or while it runs, is a CaptureFailed event with its CaptureFailure, also when the system says so at once: the web
// can only answer later, and the callers see one way.
//
// closeCapture drops the capture events (CaptureStarted, CaptureFailed, CaptureStopped) that `poll` has not handed out yet: an event
// does not say which capture it belongs to, and it must not reach the next one (plan F17, D30).
#include <engine/audio/Audio.h>
#include <engine/audio/Capture.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace eng::audio {

using RenderFn = void (*)(void* user, float* out, uint32_t frames) noexcept;
using CaptureFn = void (*)(void* user, const float* in, uint32_t frames) noexcept;

struct OutputRequest {
    // DeviceInfo::id; empty = the system default now. AudioDevices.cpp opens it again when the list shows another one; a backend
    // that moves by itself reports OutputRerouted (plan F17, D8 and D14).
    std::string device;
    uint32_t sampleRate, channels; // of `fn`; the backend converts to what the device wants
    float bufferMs;
    RenderFn fn;
    void* user;
};

struct CaptureRequest {
    CaptureDesc desc; // sampleRate and channels are those of `fn`
    CaptureFn fn;
    void* user;
};

struct BackendEvent {
    enum class Type : uint8_t {
        ListChanged,     // `devices` gives another list
        OutputRerouted,  // the system moved the default output; text = the new device's name
        OutputStopped,   // the output device is gone; the output counts as closed
        CaptureStarted,  // text = what processes the signal (Capture::appliedProcessing). Again after setCaptureProcessing
        CaptureFailed,   // failure, text; the capture counts as closed
        CaptureStopped,  // the device went away while recording (failure = DeviceLost); the capture counts as closed
        Blocked,         // the browser waits for a gesture
        Unblocked,
        Interrupted,     // iOS: a call or another app took the audio. No render call until Resumed; an open capture is over
        Resumed,         // the output is open again, or OutputStopped follows
        Permission,      // microphonePermission has a new answer
    } type{};
    CaptureFailure failure{};
    std::string text;
};

// What closeCapture does to the events that wait in a backend.
inline void dropCaptureEvents(std::vector<BackendEvent>& waiting) {
    using Type = BackendEvent::Type;
    std::erase_if(waiting, [](const BackendEvent& e) {
        return e.type == Type::CaptureStarted || e.type == Type::CaptureFailed || e.type == Type::CaptureStopped;
    });
}

class IBackend {
public:
    virtual ~IBackend() = default;
    virtual std::vector<DeviceInfo> devices(DeviceKind) = 0; // opens nothing
    virtual Result<void> openOutput(const OutputRequest&) = 0; // an open output is closed first
    virtual void closeOutput() = 0;
    virtual Result<void> openCapture(const CaptureRequest&) = 0;
    virtual void closeCapture() = 0;
    // For the capture that is open or opening. false: this backend does not process, the library does it if it can. true: the answer
    // is another CaptureStarted, with the text of what runs then; that can be the old one.
    virtual bool setCaptureProcessing(const MicProcessing&) { return false; }
    virtual MicPermission microphonePermission() = 0; // opens nothing, asks nobody
    virtual void requestMicrophone() = 0;             // the answer: a Permission event
    virtual void suspend() = 0;                       // the output only
    virtual void resume() = 0;
    virtual void poll(double seconds, std::vector<BackendEvent>&) = 0; // appends
    virtual uint64_t underruns() const { return 0; }                   // gaps that the device reported since create
};

// Native devices; the environment variable ENG_AUDIO_NO_HARDWARE=1 makes it an error
Result<std::unique_ptr<IBackend>> createSystemBackend(const AudioDesc&);
// No device and no thread: poll(seconds) pulls round(seconds * sampleRate) frames and carries the fraction on. Task 7 also uses it
// as the clock while there is no device.
std::unique_ptr<IBackend> createNullBackend(uint32_t sampleRate, uint32_t channels);

// Audio::create without the choice of the backend. `threadedWorker` false: jobs run inside Audio::update, so a test is repeatable.
Result<std::unique_ptr<Audio>> createWithBackend(const AudioDesc&, std::unique_ptr<IBackend>, bool threadedWorker = true);

} // namespace eng::audio
