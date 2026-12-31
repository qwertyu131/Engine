#include "AudioPanel.h"

#include "Host.h"
#include "Utf8.h"

#include <engine/CVar.h>

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <format>
#include <string_view>
#include <system_error>
#include <utility>

namespace eng::viewer {

namespace {

const ImVec4 kRed(1.0f, 0.25f, 0.25f, 1.0f);

void log(const std::string& what) {
    std::printf("viewer: %s\n", what.c_str()); // tests/viewer/run_viewer.py reads these lines
    std::fflush(stdout);
}

const char* text(audio::DeviceState state) {
    switch (state) {
    case audio::DeviceState::Running: return "running";
    case audio::DeviceState::Blocked: return "blocked by the browser";
    case audio::DeviceState::Suspended: return "suspended";
    case audio::DeviceState::NoDevice: return "no output device";
    case audio::DeviceState::Offline: return "offline";
    }
    return "";
}

const char* text(audio::MicPermission permission) {
    switch (permission) {
    case audio::MicPermission::Unknown: return "permission unknown";
    case audio::MicPermission::NotRequired: return "no permission needed";
    case audio::MicPermission::NotAsked: return "permission not asked";
    case audio::MicPermission::Granted: return "allowed";
    case audio::MicPermission::Denied: return "denied by the system";
    case audio::MicPermission::Restricted: return "restricted by the system";
    case audio::MicPermission::UsageDescriptionMissing: return "no usage description";
    }
    return "";
}

// The switches that work while a sound plays or the microphone is open (plan F17 Task 16b): cvars, there only when the program has
// the code for them.
struct Switch {
    const char* label;
    const char* cvar;
    const char* what;
    const char* option; // of the build
};
constexpr std::array kSwitches{
    Switch{"HRTF", "au.Hrtf.Enable", "HRTF: the sound on the node, for headphones", "ENG_AUDIO_HRTF"},
    Switch{"echo", "au.Mic.EchoCancellation", "Echo cancellation: takes what the viewer plays out of the microphone", "ENG_AUDIO_VOICE"},
    Switch{"noise", "au.Mic.NoiseSuppression", "Noise suppression of the microphone", "ENG_AUDIO_VOICE"},
    Switch{"gain", "au.Mic.AutoGain", "Automatic gain of the microphone", "ENG_AUDIO_VOICE"},
};

void levelBar(const char* name, audio::Level level, float width) {
    ImGui::ProgressBar(std::min(level.peak, 1.0f), ImVec2(width, 0.0f), name);
}

// Full volume at the distance that the camera has now, in a scene of any size.
audio::Spatial heardFrom(const Camera& c) {
    audio::Spatial s;
    s.refDistance = std::max(1e-4f, std::hypot(c.position[0] - c.target[0], c.position[1] - c.target[1], c.position[2] - c.target[2]));
    s.maxDistance = s.refDistance * 100.0f;
    s.dopplerFactor = 0.0f; // the mouse moves the camera in jumps
    return s;
}

std::filesystem::path recordingPath() {
    const std::tm tm = localTime(std::time(nullptr));
    std::array<char, 32> name{};
    std::strftime(name.data(), name.size(), "%Y%m%d-%H%M%S.wav", &tm);
    return std::filesystem::path("Saved") / "Recordings" / name.data();
}

} // namespace

AudioPanel::~AudioPanel() {
    closeMicrophone();
}

void AudioPanel::fail(const std::string& message) {
    error_ = message;
    log("audio error: " + message);
}

void AudioPanel::open() {
    if (std::exchange(opened_, true)) {
        return;
    }
    auto created = audio::Audio::create(audio::descFromCVars());
    if (!created) {
        fail(created.error().message);
        return;
    }
    audio_ = std::move(*created);
    sceneAudio_ = std::make_unique<audio::SceneAudio>(*audio_);
    if (const auto bus = audio_->createBus("sound"); bus) {
        bus_ = *bus;
    } else {
        fail(bus.error().message); // the sound goes to the master then
    }
    permission_ = audio_->microphonePermission();
    readDevices();
}

void AudioPanel::readDevices() {
    outputs_ = audio_->devices(audio::DeviceKind::Output);
}

void AudioPanel::update(const Renderer& renderer, SceneHandle scene, const Camera& camera, double seconds) {
    if (!audio_) {
        return;
    }
    camera_ = camera;
    sceneAudio_->listenerFromCamera(camera);
    // `scene` and not the handle of attach: a backend switch gives the same asset, and so the same nodes, a new handle.
    sceneAudio_->update(seconds, [&](SceneHandle, uint32_t node) -> std::optional<Mat4> {
        const auto m = renderer.nodeWorldMatrix(scene, node);
        return m ? std::optional(*m) : std::nullopt;
    });
    audio_->update(seconds);
    for (const audio::Event& e : audio_->takeEvents()) {
        switch (e.type) {
        case audio::EventType::VoiceEnded:
            if (e.voice == voice_) {
                voice_ = {};
                log("audio sound ended");
            }
            break;
        case audio::EventType::DeviceListChanged: readDevices(); break;
        case audio::EventType::OutputLost: output_.clear(); break; // the library goes on with the system default
        case audio::EventType::MicPermissionChanged: permission_ = audio_->microphonePermission(); break;
        case audio::EventType::CaptureStarted:
            if (capture_ && e.capture == capture_->id()) {
                log("microphone OPEN");
                const std::filesystem::path path = recordingPath();
                std::error_code ec; // startRecording has the error
                std::filesystem::create_directories(path.parent_path(), ec);
                audio::RecordDesc desc;
                desc.path = path;
                if (const auto started = capture_->startRecording(desc); started) {
                    recording_ = true;
                    recorded_ = golden::toUtf8(path);
                } else {
                    fail(started.error().message);
                    closeMicrophone();
                }
            }
            break;
        case audio::EventType::CaptureFailed:
            if (capture_ && e.capture == capture_->id()) {
                fail(e.text);
                closeMicrophone();
            }
            break;
        case audio::EventType::OutputChanged:
        case audio::EventType::StateChanged: break;
        }
    }
    if (capture_ && capture_->state() == audio::CaptureState::Running && capture_->appliedProcessing() != processing_) {
        processing_ = capture_->appliedProcessing();
        log("microphone processing: " + processing_);
    }
}

void AudioPanel::sceneReplaced() {
    if (audio_ && voice_) {
        sceneAudio_->detach(voice_);
        audio_->stop(voice_, 0.05f);
        voice_ = {};
    }
    node_ = 0;
}

// ------------------------------------------------------------------------------------------- microphone

void AudioPanel::record() {
    error_.clear();
    recorded_.clear();
    const auto opened = audio_->openCapture();
    if (!opened) {
        fail(opened.error().message);
        return;
    }
    processing_.clear();
    capture_ = *opened; // the recording starts with the event CaptureStarted
}

void AudioPanel::closeMicrophone() {
    if (!capture_) {
        return;
    }
    if (std::exchange(recording_, false)) {
        if (const auto info = capture_->stopRecording(); info) {
            log(std::format("audio recorded {} ({:.1f} s, {} frames lost)", recorded_, info->seconds, info->overruns));
        } else {
            recorded_.clear();
            fail(info.error().message);
        }
    }
    audio_->closeCapture(std::exchange(capture_, nullptr));
    log("microphone CLOSED");
}

void AudioPanel::drawMark() {
    if (!capture_) {
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(360.0f, 40.0f), ImGuiCond_Always); // under the line "Loading <name>" (Panels.cpp)
    ImGui::Begin("##microphone", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::PushStyleColor(ImGuiCol_Text, kRed);
    ImGui::Bullet();
    ImGui::TextUnformatted("microphone");
    ImGui::PopStyleColor();
    ImGui::End();
}

// ------------------------------------------------------------------------------------------------ sound

void AudioPanel::play(const std::vector<NodeInfo>& nodes) {
    error_.clear();
    if (voice_) {
        audio_->stop(std::exchange(voice_, {}), 0.05f);
    }
    const std::filesystem::path path = golden::fromUtf8(file_.data());
    const auto sound = audio_->loadSound(path, true);
    if (!sound) {
        fail(sound.error().message);
        return;
    }
    const audio::Spatial spatial = heardFrom(camera_);
    audio::PlayDesc desc;
    desc.bus = bus_;
    desc.loop = loop_;
    desc.spatial = spatial;
    const auto voice = audio_->play(*sound, desc);
    audio_->releaseSound(*sound); // when the voice ends
    if (!voice) {
        fail(voice.error().message);
        return;
    }
    voice_ = *voice;
    sceneAudio_->attach(voice_, {}, node_, spatial);
    log(std::format("audio play {} on node {} {}", golden::toUtf8(path.filename()), node_, nodes[node_].name));
}

// -------------------------------------------------------------------------------------------------- tab

void AudioPanel::outputRows() {
    const auto name = [this] {
        const auto it = std::ranges::find(outputs_, output_, &audio::DeviceInfo::id);
        return output_.empty() || it == outputs_.end() ? "system default" : it->name.c_str();
    };
    ImGui::SetNextItemWidth(-60.0f);
    if (ImGui::BeginCombo("output", name())) {
        const auto choose = [this](const std::string& id) {
            error_.clear();
            if (const auto r = audio_->setOutputDevice(id); r) {
                output_ = id;
            } else {
                fail(r.error().message);
            }
        };
        if (ImGui::Selectable("system default", output_.empty())) {
            choose({});
        }
        for (size_t i = 0; i < outputs_.size(); ++i) {
            ImGui::PushID(static_cast<int>(i)); // two devices can have one name
            if (ImGui::Selectable(outputs_[i].name.c_str(), outputs_[i].id == output_)) {
                choose(outputs_[i].id);
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    // As the other tabs: cvars at the Console source.
    CVarRegistry& reg = CVarRegistry::get();
    if (CVar* c = reg.find("au.MasterVolume")) {
        float volume = c->getFloat();
        ImGui::SetNextItemWidth(150.0f);
        if (ImGui::SliderFloat("volume", &volume, 0.0f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
            c->set(volume, CVarSource::Console);
        }
    }
    if (CVar* c = reg.find("au.Mute")) {
        bool mute = c->getBool();
        ImGui::SameLine(225.0f);
        if (ImGui::Checkbox("mute", &mute)) {
            c->set(mute, CVarSource::Console);
        }
    }
    levelBar("master", audio_->busLevel({}), 150.0f);
    ImGui::SameLine();
    levelBar("sound", audio_->busLevel(bus_), -FLT_MIN);
}

void AudioPanel::soundRows(const std::vector<NodeInfo>& nodes) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##file", "sound file (WAV, FLAC, MP3, Ogg)", file_.data(), file_.size(),
                             ImGuiInputTextFlags_AutoSelectAll);
    const bool usable = node_ < nodes.size();
    const auto label = [&nodes](size_t i) { return std::format("{} {}", i, nodes[i].name); };
    ImGui::BeginDisabled(!usable); // a built-in scene, or none yet
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::BeginCombo("##node", usable ? label(node_).c_str() : "no nodes")) {
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(nodes.size()));
        while (clipper.Step()) {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                const auto n = static_cast<uint32_t>(i);
                ImGui::PushID(i);
                if (ImGui::Selectable(label(n).c_str(), n == node_)) {
                    node_ = n;
                    if (voice_) {
                        sceneAudio_->attach(voice_, {}, node_, heardFrom(camera_));
                    }
                }
                ImGui::PopID();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::Checkbox("loop", &loop_);
    ImGui::SameLine();
    if (ImGui::Button("Play") && file_[0] != '\0') {
        play(nodes);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!voice_);
    if (ImGui::Button("Stop##sound")) {
        audio_->stop(voice_, 0.05f); // the event VoiceEnded clears it
    }
    ImGui::EndDisabled();
}

void AudioPanel::microphoneRows(bool usable) {
    ImGui::Text("microphone: %s", text(permission_));
    if (permission_ == audio::MicPermission::NotAsked) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Ask")) { // the system's question; opens nothing
            audio_->requestMicrophone();
        }
    }
    if (!capture_) {
        ImGui::BeginDisabled(!usable);
        if (ImGui::Button("Record")) {
            record();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::TextUnformatted(recorded_.c_str());
        return;
    }
    if (ImGui::Button("Stop")) {
        closeMicrophone();
        return;
    }
    ImGui::SameLine();
    ImGui::TextColored(kRed, "%s", recording_ ? "recording" : "opening");
    ImGui::SameLine();
    levelBar(processing_.empty() || processing_ == "none" ? "level" : processing_.c_str(), capture_->level(), -FLT_MIN);
}

void AudioPanel::switchRow() {
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(4.0f, 1.0f)); // the row fits below the others in a window of 800x600
    for (const Switch& s : kSwitches) {
        if (&s != kSwitches.data()) {
            ImGui::SameLine();
        }
        CVar* c = CVarRegistry::get().find(s.cvar);
        bool on = c && c->getBool();
        ImGui::BeginDisabled(!c);
        if (ImGui::Checkbox(s.label, &on)) {
            c->set(on, CVarSource::Console);
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled)) {
            if (c) {
                ImGui::SetTooltip("%s (%s)", s.what, s.cvar);
            } else {
                ImGui::SetTooltip("%s\nNot in this program: it was built without %s.", s.what, s.option);
            }
        }
    }
    ImGui::PopStyleVar();
}

void AudioPanel::drawTab(const Renderer& renderer, SceneHandle scene) {
    if (!std::exchange(tabShown_, true)) {
        log("audio tab shown");
    }
    open();
    const float room = ImGui::GetIO().DisplaySize.y - ImGui::GetCursorScreenPos().y - 18.0f;
    ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, std::max(120.0f, room)));
    ImGui::BeginChild("audio", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY);
    if (audio_) {
        ImGui::Text("%s, %u Hz, %u channels, %u voices", text(audio_->state()), audio_->sampleRate(), audio_->channels(),
                    audio_->stats().realVoices);
        outputRows();
        soundRows(renderer.nodes(scene));
        microphoneRows(static_cast<bool>(scene)); // not while a scene loads after a backend switch: main.cpp draws no mark then
        switchRow();
    }
    if (!error_.empty()) {
        ImGui::TextWrapped("%s", error_.c_str());
    }
    ImGui::EndChild();
}

} // namespace eng::viewer
