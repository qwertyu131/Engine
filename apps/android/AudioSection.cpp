#include "AudioSection.h"

#include <engine/CVar.h>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <format>
#include <numbers>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

namespace eng::viewer {

namespace {

constexpr double kMaxSeconds = 60; // of a recording
const ImVec4 kRed(1.0f, 0.3f, 0.3f, 1.0f);

void log(const std::string& what) {
    std::printf("viewer: %s\n", what.c_str()); // scripts/ci/android_app.py reads these lines
    std::fflush(stdout);
}

// A plucked string once per second, computed: the APK has no sound file. Many overtones, so that HRTF can be heard.
Result<audio::SoundHandle> makeTone(audio::Audio& out) {
    constexpr uint32_t kRate = 48000;
    std::vector<float> samples(kRate);
    for (size_t i = 0; i < samples.size(); ++i) {
        const double t = static_cast<double>(i) / kRate;
        double sum = 0;
        for (int k = 1; k <= 12; ++k) {
            sum += std::sin(2 * std::numbers::pi * 220 * k * t) * std::exp(-t * (3 + k)) / k;
        }
        samples[i] = static_cast<float>(0.25 * sum * std::min(1.0, t * 200)); // 5 ms to start without a click
    }
    return out.createSound({.samples = samples, .channels = 1, .sampleRate = kRate});
}

std::string stateText(const audio::Audio& a) {
    switch (a.state()) {
    case audio::DeviceState::Running: return std::format("running, {} Hz", a.sampleRate());
    case audio::DeviceState::Suspended: return "suspended";
    case audio::DeviceState::NoDevice: return "no output device";
    default: return "off";
    }
}

const char* permissionText(audio::MicPermission permission) {
    switch (permission) {
    case audio::MicPermission::Granted: return "allowed";
    case audio::MicPermission::NotAsked: return "Android will ask you";
    case audio::MicPermission::Denied: return "not allowed (Android settings, Apps, Engine, Permissions)";
    default: return "unknown";
    }
}

// Cvars of the library, there only when it was built with the code for them.
struct Switch {
    const char* label;
    const char* cvar;
};
constexpr Switch kHrtf{"HRTF (headphones)", "au.Hrtf.Enable"};
constexpr std::array kMicrophoneSteps{
    Switch{"Echo cancellation", "au.Mic.EchoCancellation"},
    Switch{"Noise suppression", "au.Mic.NoiseSuppression"},
    Switch{"Gain control", "au.Mic.AutoGain"},
};

void target(TouchPanel& panel, const char* name) { // what was drawn last is something to tap
    const ImVec2 lo = ImGui::GetItemRectMin(), size = ImGui::GetItemRectSize();
    panel.targets.push_back({name, lo.x, lo.y, size.x, size.y});
}
bool button(TouchPanel& panel, const char* name) {
    const bool pressed = ImGui::Button(name, ImVec2(-1.0f, 0.0f));
    target(panel, name);
    return pressed;
}
void switchBox(TouchPanel& panel, const Switch& s) {
    CVar* c = CVarRegistry::get().find(s.cvar);
    bool on = c && c->getBool();
    ImGui::BeginDisabled(!c);
    if (ImGui::Checkbox(s.label, &on)) {
        c->set(on, CVarSource::Console);
        log(std::format("audio switch {} {}", s.cvar, on ? "on" : "off"));
    }
    target(panel, s.label);
    ImGui::EndDisabled();
    if (!c) {
        ImGui::TextDisabled("not in this build");
    }
}

} // namespace

AudioSection::~AudioSection() {
    closeMicrophone();
    listener_.reset();
    audio_.reset(); // it may read the file
    std::error_code ec;
    std::filesystem::remove(recording_, ec);
}

void AudioSection::init(const audio::AndroidContext& activity, std::filesystem::path cacheDir) {
    activity_ = activity;
    recording_ = std::move(cacheDir) / "microphone.wav";
    std::error_code ec;
    std::filesystem::remove(recording_, ec); // of a process that was ended
}

void AudioSection::fail(const std::string& message) {
    error_ = message;
    changed_ = true;
    log("audio error: " + message);
}

void AudioSection::open() {
    if (std::exchange(opened_, true)) {
        return;
    }
    audio::AudioDesc desc = audio::descFromCVars();
    desc.nativeContext = &activity_;
    auto created = audio::Audio::create(desc);
    if (!created) {
        fail(created.error().message);
        return;
    }
    audio_ = std::move(*created);
    listener_ = std::make_unique<audio::SceneAudio>(*audio_);
    log(std::format("audio open: {}", stateText(*audio_)));
    for (const audio::DeviceKind kind : {audio::DeviceKind::Output, audio::DeviceKind::Input}) {
        for (const audio::DeviceInfo& d : audio_->devices(kind)) {
            log(std::format("audio {}: {} ({})", kind == audio::DeviceKind::Output ? "output" : "input", d.name, d.id));
        }
    }
    if (auto tone = makeTone(*audio_); tone) {
        tone_ = *tone;
    } else {
        fail(tone.error().message);
    }
}

bool AudioSection::update(const Camera& camera, double seconds, bool front) {
    if (!audio_) {
        return std::exchange(changed_, false);
    }
    if (front != std::exchange(front_, front)) {
        if (front) {
            audio_->resume();
        } else {
            closeMicrophone();
            audio_->suspend();
        }
        log(std::format("audio {}", stateText(*audio_)));
        changed_ = true;
    }
    camera_ = camera;
    listener_->listenerFromCamera(camera);
    listener_->update(seconds, [](SceneHandle, uint32_t) -> std::optional<Mat4> { return std::nullopt; }); // no sound on a node
    audio_->update(seconds);
    for (const audio::Event& e : audio_->takeEvents()) {
        changed_ = true;
        switch (e.type) {
        case audio::EventType::VoiceEnded:
            if (e.voice == voice_) {
                voice_ = {};
            }
            break;
        case audio::EventType::MicPermissionChanged:
            start_ |= std::exchange(asked_, false);
            break;
        case audio::EventType::CaptureStarted:
            if (capture_ && e.capture == capture_->id()) {
                log("microphone OPEN");
                audio::RecordDesc desc;
                desc.path = recording_;
                desc.overwrite = true;
                desc.maxSeconds = kMaxSeconds;
                if (const auto started = capture_->startRecording(desc); started) {
                    recorded_ = true;
                } else {
                    fail(started.error().message);
                }
            }
            break;
        case audio::EventType::CaptureFailed:
            if (capture_ && e.capture == capture_->id()) {
                fail(e.text);
                closeMicrophone();
            }
            break;
        default: break;
        }
    }
    if (start_ && front_) { // the system's question covered the app; now it is back
        start_ = false;
        startMicrophone(false);
    }
    return std::exchange(changed_, false);
}

void AudioSection::play(audio::SoundHandle sound, bool loop) {
    error_.clear();
    audio_->stop(std::exchange(voice_, {}), 0.05f);
    audio::PlayDesc desc;
    desc.loop = loop;
    audio::Spatial at; // at the model; as loud as it is from where the camera is now
    const auto& p = camera_.position;
    const auto& t = camera_.target;
    at.position = {t[0], t[1], t[2]};
    at.refDistance = std::max(1e-4f, std::hypot(p[0] - t[0], p[1] - t[1], p[2] - t[2]));
    at.maxDistance = at.refDistance * 100.0f;
    at.dopplerFactor = 0.0f; // the finger moves the camera in jumps
    desc.spatial = at;
    if (const auto voice = audio_->play(sound, desc); voice) {
        voice_ = *voice;
    } else {
        fail(voice.error().message);
    }
}

// The library is asked first: it refuses without the permission and opens nothing. Only then the user is asked.
void AudioSection::startMicrophone(bool ask) {
    error_.clear();
    audio_->stop(std::exchange(voice_, {}), 0.05f); // it may play the last recording
    recorded_ = false;
    const auto opened = audio_->openCapture();
    if (opened) {
        capture_ = *opened; // the recording starts with the event CaptureStarted
        return;
    }
    const audio::MicPermission permission = audio_->microphonePermission();
    if (ask && (permission == audio::MicPermission::NotAsked || permission == audio::MicPermission::Denied)) {
        log("microphone refused: " + opened.error().message);
        log("microphone: the user is asked");
        asked_ = true;
        audio_->requestMicrophone(); // after a second refusal the system says no at once
    } else {
        fail(opened.error().message);
    }
}

void AudioSection::closeMicrophone() {
    if (!capture_) {
        return;
    }
    audio_->closeCapture(std::exchange(capture_, nullptr)); // the file is then complete
    changed_ = true;
    log("microphone CLOSED");
}

void AudioSection::draw(TouchPanel& panel) {
    open();
    if (!audio_) {
        ImGui::TextWrapped("%s", error_.c_str());
        return;
    }
    ImGui::Text("Sound: %s", stateText(*audio_).c_str());
    ImGui::TextWrapped("Output and microphone: those that Android chooses");
    if (CVar* c = CVarRegistry::get().find("au.MasterVolume")) {
        float volume = c->getFloat();
        ImGui::TextUnformatted("Volume");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderFloat("##Volume", &volume, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
            c->set(volume, CVarSource::Console);
        }
        target(panel, "Volume");
    }
    if (voice_) {
        if (button(panel, "Stop the sound")) {
            audio_->stop(voice_, 0.05f); // the event VoiceEnded clears it
        }
    } else if (button(panel, "Play a sound at the model")) {
        play(tone_, true);
    }
    switchBox(panel, kHrtf);

    ImGui::Separator();
    ImGui::TextWrapped("Microphone: %s", permissionText(audio_->microphonePermission()));
    if (capture_) {
        if (button(panel, "Stop the microphone")) {
            closeMicrophone();
        } else {
            const std::string steps = capture_->appliedProcessing();
            ImGui::ProgressBar(std::min(capture_->level().peak, 1.0f), ImVec2(-1.0f, 0.0f), steps == "none" ? "level" : steps.c_str());
        }
    } else {
        if (button(panel, "Start the microphone")) {
            startMicrophone(true);
        }
        if (recorded_ && button(panel, "Play the recording")) {
            if (const auto sound = audio_->loadSound(recording_); sound) {
                play(*sound, false);
                audio_->releaseSound(*sound); // when the voice ends
            } else {
                fail(sound.error().message);
            }
        }
    }
    for (const Switch& s : kMicrophoneSteps) {
        switchBox(panel, s);
    }
    if (!error_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, kRed);
        ImGui::TextWrapped("%s", error_.c_str());
        ImGui::PopStyleColor();
    }
}

void AudioSection::drawMark(const Insets& insets, float dpiScale) {
    if (!capture_) {
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(insets.left, insets.top + 40.0f * dpiScale), ImGuiCond_Always); // under "Loading <name>"
    ImGui::Begin("##microphone", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PushStyleColor(ImGuiCol_Text, kRed);
    ImGui::Bullet();
    ImGui::TextUnformatted("microphone");
    ImGui::PopStyleColor();
    ImGui::End();
}

} // namespace eng::viewer
