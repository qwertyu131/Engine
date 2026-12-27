// The microphone (plan F17 Task 6). Neutral bodies until then: nothing here opens it.
#include "audio/Impl.h"
#include "audio/NotBuilt.h"

namespace eng::audio {

struct CaptureImpl {
    Capture capture{*this}; // the host's object; a second openCapture is an error, so there is one
};

Result<void> captureCreate(Audio::Impl&) {
    return {}; // captureState is made by the first openCapture
}
void captureUpdate(Audio::Impl&, double) {}
void captureEvent(Audio::Impl&, const BackendEvent&) {}

MicPermission Audio::microphonePermission() const {
    return impl_->backend ? impl_->backend->microphonePermission() : MicPermission::NotRequired;
}
void Audio::requestMicrophone() {
    if (impl_->backend) {
        impl_->backend->requestMicrophone();
    }
}
Result<Capture*> Audio::openCapture(const CaptureDesc&) {
    return notBuilt(6);
}
void Audio::closeCapture(Capture*) {}

uint32_t Capture::id() const {
    return 1;
}
CaptureState Capture::state() const {
    return CaptureState::Failed;
}
CaptureFailure Capture::failure() const {
    return CaptureFailure::Unsupported;
}
std::string Capture::message() const {
    return notBuilt(6).error().message;
}
size_t Capture::available() const {
    return 0;
}
size_t Capture::read(std::span<float>) {
    return 0;
}
Level Capture::level() const {
    return {};
}
uint64_t Capture::overruns() const {
    return 0;
}
std::string Capture::appliedProcessing() const {
    return "none";
}
Result<void> Capture::startRecording(const RecordDesc&) {
    return notBuilt(6);
}
Result<RecordInfo> Capture::stopRecording() {
    return notBuilt(6);
}
Result<void> Capture::setMonitor(BusHandle, float) {
    return notBuilt(6);
}
void Capture::stopMonitor() {
    (void)impl_;
}

} // namespace eng::audio
