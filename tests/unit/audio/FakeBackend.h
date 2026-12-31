#pragma once
// A scripted device layer (plan F17 Task 1, used by Tasks 2 to 8): no hardware, no thread. The test is the device.
#include "AudioTestUtil.h"

#include "audio/Backend.h"

#include <algorithm>
#include <iterator>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace eng::audio::test {

struct FakeBackend final : IBackend {
    // --- the script
    std::vector<DeviceInfo> list;
    MicPermission permission = MicPermission::Granted;
    MicPermission answer = MicPermission::Granted; // of requestMicrophone
    bool answerRequests = true;                    // false: the prompt is never answered
    std::optional<CaptureFailure> nextOpenFails;   // the next openCapture is refused
    bool answerOpens = true;                       // false: openCapture is not answered yet, as on the web
    bool processes = false;                        // as a browser: setCaptureProcessing is its business, the test sends the answer

    // --- what the library did
    int captureOpens = 0, captureCloses = 0, outputOpens = 0, outputCloses = 0, permissionRequests = 0;
    std::optional<OutputRequest> output; // open now
    std::optional<CaptureRequest> capture;
    std::vector<MicProcessing> asked; // setCaptureProcessing
    bool suspended = false;

    // --- the device
    // Calls the render callback, as a device would. Empty when no output is open or it is suspended.
    std::vector<float> pull(uint32_t frames) {
        if (!output || suspended) {
            return {};
        }
        std::vector<float> out(size_t{frames} * output->channels, 7.0f);
        output->fn(output->user, out.data(), frames);
        return out;
    }
    // Calls the capture callback; `frames` is interleaved. Nothing happens when no capture is open.
    void feed(std::span<const float> frames) {
        if (capture) {
            capture->fn(capture->user, frames.data(), static_cast<uint32_t>(frames.size() / capture->desc.channels));
        }
    }
    void loseCapture() {
        if (std::exchange(capture, std::nullopt)) {
            emit({BackendEvent::Type::CaptureStopped, CaptureFailure::DeviceLost, {}});
        }
    }
    void failCapture(CaptureFailure failure) { // e.g. the permission is withdrawn while recording
        if (std::exchange(capture, std::nullopt)) {
            emit({BackendEvent::Type::CaptureFailed, failure, {}});
        }
    }
    void loseOutput() {
        if (std::exchange(output, std::nullopt)) {
            emit({BackendEvent::Type::OutputStopped, {}, {}});
        }
    }
    void changeList(std::vector<DeviceInfo> devices) {
        {
            const std::lock_guard lock(mutex_);
            list = std::move(devices);
        }
        emit({BackendEvent::Type::ListChanged, {}, {}});
    }
    void changePermission(MicPermission p) {
        permission = p;
        emit({BackendEvent::Type::Permission, {}, {}});
    }
    void emit(BackendEvent e) { events_.push_back(std::move(e)); } // for the next poll

    // --- IBackend
    std::vector<DeviceInfo> devices(DeviceKind kind) override {
        const std::lock_guard lock(mutex_); // the worker may ask
        std::vector<DeviceInfo> out;
        std::ranges::copy_if(list, std::back_inserter(out), [kind](const DeviceInfo& d) { return d.kind == kind; });
        return out;
    }
    Result<void> openOutput(const OutputRequest& request) override { // an Error when the device is not in `list`
        output.reset();
        const auto outputs = devices(DeviceKind::Output);
        if (std::ranges::none_of(outputs, [&](const DeviceInfo& d) { return request.device.empty() || d.id == request.device; })) {
            return std::unexpected(Error{3, "audio: no output device"});
        }
        ++outputOpens;
        output = request;
        return {};
    }
    void closeOutput() override { outputCloses += std::exchange(output, std::nullopt).has_value(); }
    Result<void> openCapture(const CaptureRequest& request) override {
        ++captureOpens;
        if (const auto failure = std::exchange(nextOpenFails, std::nullopt)) {
            emit({BackendEvent::Type::CaptureFailed, *failure, {}});
            return {};
        }
        capture = request;
        if (answerOpens) {
            emit({BackendEvent::Type::CaptureStarted, {}, {}});
        }
        return {};
    }
    void closeCapture() override {
        captureCloses += std::exchange(capture, std::nullopt).has_value();
        dropCaptureEvents(events_);
    }
    bool setCaptureProcessing(const MicProcessing& wanted) override {
        if (processes) {
            asked.push_back(wanted);
        }
        return processes;
    }
    MicPermission microphonePermission() override { return permission; }
    void requestMicrophone() override {
        ++permissionRequests;
        if (answerRequests) {
            changePermission(answer);
        }
    }
    void suspend() override { suspended = true; }
    void resume() override { suspended = false; }
    void poll(double, std::vector<BackendEvent>& out) override {
        std::ranges::move(std::exchange(events_, {}), std::back_inserter(out));
    }

private:
    std::mutex mutex_;
    std::vector<BackendEvent> events_;
};

inline std::vector<DeviceInfo> fakeDevices() {
    return {{"out-1", "Fake output 1", DeviceKind::Output, true},
            {"out-2", "Fake output 2", DeviceKind::Output, false},
            {"mic-1", "Fake microphone 1", DeviceKind::Input, true}};
}

struct FakeSetup {
    MicPermission permission = MicPermission::Granted;
    MicPermission answer = MicPermission::Granted;
    bool answerRequests = true;
    std::vector<DeviceInfo> list = fakeDevices();
    AudioDesc desc{};
    bool threadedWorker = false; // jobs run inside update: repeatable
};
struct FakeAudio {
    std::unique_ptr<Audio> audio; // null when create failed; `fake` is then invalid
    FakeBackend* fake = nullptr;  // owned by `audio`
};

// auto [audio, fake] = make({.permission = MicPermission::NotAsked});
inline FakeAudio make(FakeSetup setup = {}) {
    auto backend = std::make_unique<FakeBackend>();
    FakeBackend* fake = backend.get();
    fake->permission = setup.permission;
    fake->answer = setup.answer;
    fake->answerRequests = setup.answerRequests;
    fake->list = std::move(setup.list);
    auto audio = createWithBackend(setup.desc, std::move(backend), setup.threadedWorker);
    return {audio ? std::move(*audio) : nullptr, fake};
}

} // namespace eng::audio::test
