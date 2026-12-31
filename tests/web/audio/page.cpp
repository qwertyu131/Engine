// The program of page.html (plan F17 Task 13): the audio library in a browser, one export for each thing that a button or a test
// does. pageSlow is the only export that suspends (JSPI).
#include <engine/CVar.h>
#include <engine/audio/Audio.h>

#include <emscripten/emscripten.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <vector>

using namespace eng;
using namespace eng::audio;

namespace {

constexpr uint32_t kRate = 48000;
constexpr const char* kRecording = "/recording.wav";

std::unique_ptr<Audio> audio_;
SoundHandle tone;
VoiceHandle voice;
Capture* capture = nullptr;
std::string events, error, reply;

template <class T>
void append(std::vector<std::byte>& out, T value) {
    const auto* bytes = reinterpret_cast<const std::byte*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(value));
}

// A WAV file with one second of a 440 Hz sine, so that a loop has no seam. It is played as a stream: the decoder runs in update.
std::vector<std::byte> toneFile() {
    std::vector<std::byte> f;
    const auto text = [&](const char* t) { f.insert(f.end(), reinterpret_cast<const std::byte*>(t), reinterpret_cast<const std::byte*>(t) + 4); };
    text("RIFF");
    append<uint32_t>(f, 36 + kRate * 2);
    text("WAVE");
    text("fmt ");
    append<uint32_t>(f, 16);
    append<uint16_t>(f, 1);
    append<uint16_t>(f, 1);
    append<uint32_t>(f, kRate);
    append<uint32_t>(f, kRate * 2);
    append<uint16_t>(f, 2);
    append<uint16_t>(f, 16);
    text("data");
    append<uint32_t>(f, kRate * 2);
    for (uint32_t i = 0; i < kRate; ++i) {
        append<int16_t>(f, static_cast<int16_t>(std::lround(16000 * std::sin(2 * 3.14159265358979 * 440 * i / kRate))));
    }
    return f;
}

const char* name(DeviceState s) {
    switch (s) {
    case DeviceState::Running: return "Running";
    case DeviceState::Blocked: return "Blocked";
    case DeviceState::Suspended: return "Suspended";
    case DeviceState::NoDevice: return "NoDevice";
    case DeviceState::Offline: break;
    }
    return "Offline";
}
const char* name(EventType t) {
    switch (t) {
    case EventType::VoiceEnded: return "VoiceEnded";
    case EventType::DeviceListChanged: return "DeviceListChanged";
    case EventType::OutputChanged: return "OutputChanged";
    case EventType::OutputLost: return "OutputLost";
    case EventType::StateChanged: return "StateChanged";
    case EventType::MicPermissionChanged: return "MicPermissionChanged";
    case EventType::CaptureStarted: return "CaptureStarted";
    case EventType::CaptureFailed: break;
    }
    return "CaptureFailed";
}
const char* name(MicPermission p) {
    constexpr const char* names[] = {"Unknown", "NotRequired", "NotAsked", "Granted", "Denied", "Restricted", "UsageDescriptionMissing"};
    return names[static_cast<size_t>(p)];
}
const char* name(CaptureFailure f) {
    constexpr const char* names[] = {"None",     "PermissionDenied", "NotAsked",   "NotSecureContext", "UsageDescriptionMissing",
                                     "NoDevice", "DeviceBusy",       "DeviceLost", "Unsupported"};
    return names[static_cast<size_t>(f)];
}
const char* name(CaptureState s) {
    constexpr const char* names[] = {"Opening", "Running", "Stopped", "Failed"};
    return names[static_cast<size_t>(s)];
}

bool keep(const Result<void>& result) { // the text goes to pageStatus
    error = result ? std::string() : result.error().message;
    return result.has_value();
}

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE int pageCreate(float bufferMs) {
    auto made = Audio::create({.sampleRate = kRate, .bufferMs = bufferMs});
    if (!made) {
        error = made.error().message;
        return 0;
    }
    audio_ = std::move(*made);
    const auto file = toneFile();
    tone = *audio_->loadSound(file, true);
    return 1;
}
EMSCRIPTEN_KEEPALIVE void pageDestroy() {
    capture = nullptr;
    audio_.reset();
}
EMSCRIPTEN_KEEPALIVE void pageUpdate(double seconds) {
    if (!audio_) {
        return;
    }
    audio_->update(seconds);
    for (const Event& e : audio_->takeEvents()) {
        events += events.empty() ? "" : " ";
        events += name(e.type);
    }
}
EMSCRIPTEN_KEEPALIVE void pageTone(int on) {
    if (on) {
        voice = audio_->play(tone, {.volume = 0.2f, .loop = true}).value_or(VoiceHandle{});
    } else {
        audio_->stop(voice, 0.05f);
    }
}
EMSCRIPTEN_KEEPALIVE void pageSuspend() { audio_->suspend(); }
EMSCRIPTEN_KEEPALIVE void pageResume() { audio_->resume(); }
EMSCRIPTEN_KEEPALIVE int pageUseOutput(int listed) { // the last one of the list, or one that does not exist
    const auto list = audio_->devices(DeviceKind::Output);
    return keep(audio_->setOutputDevice(listed && !list.empty() ? list.back().id : "no such device"));
}

// Waits for `ms` inside C++. Returns how many frames were rendered meanwhile.
EMSCRIPTEN_KEEPALIVE int pageSlow(int ms) {
    const uint64_t before = audio_->clock();
    emscripten_sleep(static_cast<unsigned>(ms));
    return static_cast<int>(audio_->clock() - before);
}

EMSCRIPTEN_KEEPALIVE void pageRequestMicrophone() { audio_->requestMicrophone(); }
EMSCRIPTEN_KEEPALIVE int pageOpenCapture(int sampleRate, int processing) {
    auto opened = audio_->openCapture({.sampleRate = static_cast<uint32_t>(sampleRate),
                                       .echoCancellation = processing != 0,
                                       .noiseSuppression = processing != 0,
                                       .autoGain = processing != 0});
    error = opened ? std::string() : opened.error().message;
    capture = opened.value_or(nullptr);
    return capture != nullptr;
}
EMSCRIPTEN_KEEPALIVE int pageSetProcessing(int echo, int noise, int gain) {
    return keep(capture->setProcessing({echo != 0, noise != 0, gain != 0}));
}
EMSCRIPTEN_KEEPALIVE void pageNoiseCvar(int noise) {
    CVarRegistry::get().find("au.Mic.NoiseSuppression")->set(noise != 0, CVarSource::Console);
}
EMSCRIPTEN_KEEPALIVE void pageCloseCapture() {
    audio_->closeCapture(capture);
    capture = nullptr;
}
EMSCRIPTEN_KEEPALIVE int pageRecord(double seconds) {
    return capture && keep(capture->startRecording({.path = kRecording, .maxSeconds = seconds, .overwrite = true}));
}
// Ends the recording; the file is /recording.wav in the memory file system. Returns its frames, -1 without one.
EMSCRIPTEN_KEEPALIVE int pageStopRecording() {
    const auto info = capture->stopRecording();
    return info ? static_cast<int>(info->frames) : -1;
}

// JSON. `events` are those since the last call.
EMSCRIPTEN_KEEPALIVE const char* pageStatus() {
    if (!audio_) {
        reply = std::format(R"({{"state":"none","error":"{}"}})", error);
        return reply.c_str();
    }
    const Stats stats = audio_->stats();
    size_t inputs = 0, named = 0, defaults = 0;
    for (const DeviceKind kind : {DeviceKind::Input, DeviceKind::Output}) {
        for (const DeviceInfo& d : audio_->devices(kind)) {
            inputs += kind == DeviceKind::Input;
            named += !d.name.empty();
            defaults += d.isDefault;
        }
    }
    reply = std::format(
        R"({{"state":"{}","clock":{},"underruns":{},"starved":{},"events":"{}","error":"{}","permission":"{}","inputs":{},"namedDevices":{},"defaults":{},)"
        R"("capture":"{}","failure":"{}","message":"{}","processing":"{}","peak":{}}})",
        name(audio_->state()), audio_->clock(), stats.underruns, stats.streamStarved, std::exchange(events, {}), error,
        name(audio_->microphonePermission()), inputs, named, defaults, capture ? name(capture->state()) : "none",
        capture ? name(capture->failure()) : "None", capture ? capture->message() : std::string(),
        capture ? capture->appliedProcessing() : std::string(), capture ? capture->level().peak : 0.0f);
    return reply.c_str();
}

} // extern "C"
