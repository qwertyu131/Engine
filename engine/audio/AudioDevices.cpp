// Output devices: default, loss, fallback, events (plan F17 Task 7). Until then: one device, opened by create.
#include "audio/Impl.h"
#include "audio/NotBuilt.h"

namespace eng::audio {

struct DevicesState {
    DeviceState state = DeviceState::Offline;
};

Result<void> devicesCreate(Audio::Impl& impl) {
    impl.devicesState = makeOpaque<DevicesState>();
    if (!impl.backend) {
        return {};
    }
    impl.devicesState->state = DeviceState::Running;
    return impl.backend->openOutput({.device = impl.desc.outputDevice,
                                     .sampleRate = impl.desc.sampleRate,
                                     .channels = impl.desc.channels,
                                     .bufferMs = impl.desc.bufferMs,
                                     .fn = renderOutput,
                                     .user = &impl});
}
void devicesUpdate(Audio::Impl&, double) {}
void devicesEvent(Audio::Impl&, const BackendEvent&) {}

bool outputStopped(const Audio::Impl& impl) {
    const DeviceState s = impl.devicesState->state;
    return s == DeviceState::Suspended || s == DeviceState::Blocked;
}

DeviceState Audio::state() const {
    return impl_->devicesState->state;
}

void Audio::suspend() {
    if (impl_->devicesState->state == DeviceState::Running) {
        impl_->backend->suspend();
        impl_->devicesState->state = DeviceState::Suspended;
        impl_->event({.type = EventType::StateChanged});
    }
}

void Audio::resume() {
    if (impl_->devicesState->state == DeviceState::Suspended) {
        impl_->backend->resume();
        impl_->devicesState->state = DeviceState::Running;
        impl_->event({.type = EventType::StateChanged});
    }
}

std::vector<DeviceInfo> Audio::devices(DeviceKind kind) const {
    return impl_->backend ? impl_->backend->devices(kind) : std::vector<DeviceInfo>{};
}

Result<void> Audio::setOutputDevice(std::string_view) {
    return notBuilt(7);
}

} // namespace eng::audio
