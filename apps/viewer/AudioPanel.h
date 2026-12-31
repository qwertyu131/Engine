#pragma once
// The Audio tab of the CVar panel (plan F17 Task 17), only in a build with ENG_AUDIO=ON. main.cpp offers the tab in an interactive
// run and with --audio; the sound library starts when the tab is used for the first time, or at once with --audio.
//
// The microphone opens only in record(), which only the click on "Record" calls. It is closed by "Stop", a failure, a backend
// switch, a minimised window and the end of the viewer; while it is open a red mark is in the window, whichever tab is shown.
#include <engine/Camera.h>
#include <engine/Renderer.h>
#include <engine/audio/Audio.h>
#include <engine/audio/SceneAudio.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace eng::viewer {

class AudioPanel {
public:
    AudioPanel() = default;
    ~AudioPanel();
    AudioPanel(const AudioPanel&) = delete;
    AudioPanel& operator=(const AudioPanel&) = delete;

    void open(); // the first call creates the Audio; an error goes to the log and the tab, and the viewer goes on

    // Once per frame, also while the window is minimised. The listener is `camera`; the sound follows its node.
    void update(const Renderer& renderer, SceneHandle scene, const Camera& camera, double seconds);
    void sceneReplaced(); // by another asset: its nodes are others, so the sound ends
    void closeMicrophone();

    void drawTab(const Renderer& renderer, SceneHandle scene);
    void drawMark(); // nothing while the microphone is closed

private:
    void fail(const std::string& message);
    void readDevices();
    void outputRows();
    void soundRows(const std::vector<NodeInfo>& nodes);
    void microphoneRows(bool usable);
    void switchRow();
    void play(const std::vector<NodeInfo>& nodes);
    void record();

    bool opened_ = false; // tried
    bool tabShown_ = false;
    std::string error_; // the last one
    std::unique_ptr<audio::Audio> audio_; // null: not opened, or it failed
    std::unique_ptr<audio::SceneAudio> sceneAudio_;

    std::vector<audio::DeviceInfo> outputs_; // read again when the list changes
    std::string output_;                     // the chosen DeviceInfo::id; empty = the system default

    audio::BusHandle bus_; // of the sound on the node
    audio::VoiceHandle voice_;
    std::array<char, 512> file_{};
    bool loop_ = false;
    uint32_t node_ = 0;
    Camera camera_;

    audio::MicPermission permission_{};
    audio::Capture* capture_ = nullptr; // not null = the microphone is open
    bool recording_ = false;
    std::string processing_; // Capture::appliedProcessing of the last frame
    std::string recorded_; // the path of the last recording
};

} // namespace eng::viewer
