#pragma once
// The microphone of audio_lab (plan F17 Task 8): open from `open` until the end of a mode, whatever ends it. It prints
// "microphone: OPEN" when it runs, and "microphone: CLOSED" after that. In a header of its own so that audio_unit_tests can try it
// with a scripted device that never answers.
#include <engine/audio/Audio.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>

constexpr double kStallSeconds = 10; // without an answer or a single frame of the microphone

class Microphone {
public:
    using Step = std::function<bool(double seconds)>; // false: enough
    using Run = std::function<void(const Step&)>;     // calls Step and Audio::update again and again; may end early (Ctrl+C)
    using Say = std::function<void(const char* line)>;

    Microphone(eng::audio::Audio& audio, Run run, Say say) : audio_(audio), run_(std::move(run)), say_(std::move(say)) {}
    ~Microphone() {
        if (capture_) {
            audio_.closeCapture(capture_);
        }
        if (announced_) {
            say_("microphone: CLOSED");
        }
    }
    Microphone(const Microphone&) = delete;
    Microphone& operator=(const Microphone&) = delete;

    eng::Result<void> open(const std::optional<std::string>& device, const eng::audio::MicProcessing& steps = {}) {
        using namespace eng::audio;
        if (device && std::ranges::none_of(audio_.devices(DeviceKind::Input), [&](const DeviceInfo& d) { return d.id == *device; })) {
            return std::unexpected(eng::Error{2, "this microphone is not there; see --list-devices"});
        }
        auto opened = audio_.openCapture({.device = device.value_or(""),
                                          .echoCancellation = steps.echoCancellation,
                                          .noiseSuppression = steps.noiseSuppression,
                                          .autoGain = steps.autoGain});
        if (!opened) {
            return std::unexpected(opened.error());
        }
        capture_ = *opened;
        run_([&](double seconds) { return capture_->state() == CaptureState::Opening && seconds < kStallSeconds; });
        if (auto failed = failure()) {
            return std::unexpected(*failed);
        }
        if (capture_->state() != CaptureState::Running) { // nobody answered the system's question, or Ctrl+C
            return std::unexpected(eng::Error{3, "microphone: it did not start"});
        }
        announced_ = true;
        say_("microphone: OPEN");
        return {};
    }

    std::optional<eng::Error> failure() const {
        return capture_->state() == eng::audio::CaptureState::Failed ? std::optional(eng::Error{3, capture_->message()}) : std::nullopt;
    }
    eng::audio::Capture& capture() { return *capture_; }

    // Takes everything that has arrived; frames, with those that came too fast.
    uint64_t drain() {
        uint64_t frames = 0;
        for (size_t got; (got = capture_->read(buffer_)) > 0;) {
            frames += got;
        }
        const uint64_t lost = capture_->overruns();
        frames += lost - std::exchange(lost_, lost);
        return frames;
    }

private:
    eng::audio::Audio& audio_;
    Run run_;
    Say say_;
    eng::audio::Capture* capture_ = nullptr;
    bool announced_ = false;
    std::array<float, 4096> buffer_{}; // mono
    uint64_t lost_ = 0;
};
