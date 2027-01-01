#pragma once
// The section "Audio" of the app's panel (plan F17 Task 14): a sound at the model, the microphone, and the switches of the library.
// The sound system starts when the section is shown for the first time.
//
// The microphone opens only in startMicrophone(), which only the button calls; for the first time the system asks the user then, and
// the app works without the permission. It is closed by the button, a failure, when the app leaves the front, and at its end; while it
// is open a red mark is on the image, whichever section is shown. The recording is one file in the app's cache: a later one, or the end
// of the activity, deletes it.
#include "Panels.h"

#include <engine/Camera.h>
#include <engine/audio/Android.h>
#include <engine/audio/Audio.h>
#include <engine/audio/SceneAudio.h>

#include <filesystem>
#include <memory>
#include <string>

namespace eng::viewer {

class AudioSection {
public:
    AudioSection() = default;
    ~AudioSection();
    AudioSection(const AudioSection&) = delete;
    AudioSection& operator=(const AudioSection&) = delete;

    // Before the first draw. `activity` stays valid until this object is gone.
    void init(const audio::AndroidContext& activity, std::filesystem::path cacheDir);

    // Often, also without a window. `front`: the activity is the one the user works with. True when the picture is out of date.
    bool update(const Camera& camera, double seconds, bool front);
    bool busy() const { return capture_ || voice_; } // each frame shows something new

    void draw(TouchPanel& panel);
    void drawMark(const Insets& insets, float dpiScale); // nothing while the microphone is closed

private:
    void open();
    void fail(const std::string& message);
    void play(audio::SoundHandle sound, bool loop);
    void startMicrophone(bool ask);
    void closeMicrophone();

    audio::AndroidContext activity_;
    std::filesystem::path recording_;
    bool opened_ = false; // tried
    bool front_ = true;
    bool changed_ = false;
    std::string error_; // the last one
    std::unique_ptr<audio::Audio> audio_; // null: not opened, or it failed
    std::unique_ptr<audio::SceneAudio> listener_;
    audio::SoundHandle tone_;
    audio::VoiceHandle voice_;
    Camera camera_;
    audio::Capture* capture_ = nullptr; // not null = the microphone is open
    bool asked_ = false;                // the user has the system's question
    bool start_ = false;                // there is an answer
    bool recorded_ = false;             // there is a file
};

} // namespace eng::viewer
