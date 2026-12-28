// Output::Null (plan F17 Task 1): the clock is the time that Audio::update gets.
#include "audio/Backend.h"
#include "audio/rt/Block.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace eng::audio {
namespace {

class NullBackend final : public IBackend {
public:
    NullBackend(uint32_t sampleRate, uint32_t channels)
        : sampleRate_(sampleRate), block_(size_t{rt::kBlockFrames} * channels) {}

    std::vector<DeviceInfo> devices(DeviceKind) override { return {}; }

    Result<void> openOutput(const OutputRequest& request) override {
        output_ = request;
        return {};
    }
    void closeOutput() override { output_.reset(); }

    Result<void> openCapture(const CaptureRequest&) override {
        events_.push_back({BackendEvent::Type::CaptureFailed, CaptureFailure::NoDevice, "microphone: no input device"});
        return {};
    }
    void closeCapture() override { dropCaptureEvents(events_); }
    MicPermission microphonePermission() override { return MicPermission::NotRequired; }
    void requestMicrophone() override { events_.push_back({BackendEvent::Type::Permission, {}, {}}); }

    void suspend() override { suspended_ = true; }
    void resume() override { suspended_ = false; }

    void poll(double seconds, std::vector<BackendEvent>& events) override {
        std::ranges::move(events_, std::back_inserter(events));
        events_.clear();
        if (!output_ || suspended_ || !std::isfinite(seconds) || seconds <= 0) {
            return;
        }
        fraction_ += seconds * sampleRate_;
        const double whole = std::round(fraction_);
        fraction_ -= whole; // -0.5..0.5
        for (auto left = static_cast<uint64_t>(std::max(whole, 0.0)); left > 0;) {
            const auto part = static_cast<uint32_t>(std::min<uint64_t>(left, rt::kBlockFrames));
            output_->fn(output_->user, block_.data(), part);
            left -= part;
        }
    }

private:
    uint32_t sampleRate_;
    std::vector<float> block_; // the frames go nowhere
    std::optional<OutputRequest> output_;
    std::vector<BackendEvent> events_;
    double fraction_ = 0;
    bool suspended_ = false;
};

} // namespace

std::unique_ptr<IBackend> createNullBackend(uint32_t sampleRate, uint32_t channels) {
    return std::make_unique<NullBackend>(sampleRate, channels);
}

} // namespace eng::audio
