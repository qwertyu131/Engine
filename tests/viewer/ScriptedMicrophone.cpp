// The devices of viewer_audio_test, the viewer that the check audio_minimise of run_viewer.py drives (plan F17, closing batch before
// Task 10): no sound system at all, a clock instead of an output, and a microphone that gives a tone while it is open.
#include "audio/system/MaBackend.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace {

using namespace eng;
using namespace eng::audio;

class ScriptedMicrophone final : public IBackend {
public:
    explicit ScriptedMicrophone(const AudioDesc& desc) : clock_(createNullBackend(desc.sampleRate, desc.channels)) {}

    std::vector<DeviceInfo> devices(DeviceKind kind) override {
        return {{kind == DeviceKind::Input ? "mic" : "out", "Scripted device", kind, true}};
    }
    Result<void> openOutput(const OutputRequest& request) override { return clock_->openOutput(request); }
    void closeOutput() override { clock_->closeOutput(); }
    Result<void> openCapture(const CaptureRequest& request) override {
        capture_ = request;
        events_.push_back({BackendEvent::Type::CaptureStarted, {}, "none"});
        return {};
    }
    void closeCapture() override {
        capture_.reset();
        dropCaptureEvents(events_);
    }
    MicPermission microphonePermission() override { return MicPermission::NotRequired; }
    void requestMicrophone() override {}
    void suspend() override { clock_->suspend(); }
    void resume() override { clock_->resume(); }
    void poll(double seconds, std::vector<BackendEvent>& events) override {
        clock_->poll(seconds, events);
        std::ranges::move(events_, std::back_inserter(events));
        events_.clear();
        if (capture_) {
            const uint32_t channels = capture_->desc.channels;
            tone_.resize(static_cast<size_t>(std::clamp(seconds, 0.0, 0.1) * capture_->desc.sampleRate) * channels);
            for (float& sample : tone_) {
                sample = 0.25f * std::sin(0.05f * static_cast<float>(at_++));
            }
            capture_->fn(capture_->user, tone_.data(), static_cast<uint32_t>(tone_.size() / channels));
        }
    }

private:
    std::unique_ptr<IBackend> clock_;
    std::optional<CaptureRequest> capture_;
    std::vector<BackendEvent> events_;
    std::vector<float> tone_;
    uint32_t at_ = 0;
};

[[maybe_unused]] const bool used = [] {
    useSystemBackend([](const AudioDesc& desc) -> std::unique_ptr<IBackend> { return std::make_unique<ScriptedMicrophone>(desc); });
    return true;
}();

} // namespace
