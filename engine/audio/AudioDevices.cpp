// Output devices: default, loss, fallback, events (plan F17 Task 7, decision A8). The microphone is Capture.cpp's.
//
// The device list is read on the worker: each au.DevicePollSeconds, and when the backend reports a change. The answer is used by a
// later update. While there is no device, a Null backend is the clock, so voices go on. An open and a suspected move read the list
// once more on the control side, inside create, update or setOutputDevice.
//
// The default output is followed here (decision D8): when the list shows another default, it is opened. A backend that moves the
// output itself reports OutputRerouted, and is then not moved a second time.
#include "audio/Impl.h"
#include "audio/system/DevicePoll.h"
#include "core/Log.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eng::audio {
namespace {

constexpr uint32_t kMaxRetryPolls = 60;

struct ListAnswer { // from the worker
    std::mutex mutex;
    bool done = false;
    std::optional<DevicePoll::List> list; // empty: it could not be read
};

} // namespace

struct DevicesState {
    DeviceState state = DeviceState::Offline;
    // What `state` follows from.
    bool open = false;
    bool suspended = false;   // by the host
    bool interrupted = false; // by the system
    bool blocked = false;     // by the browser

    std::string device; // of the open output: DeviceInfo::id, empty = the system default
    std::string id;     // DeviceInfo::id of the same, also of the default; empty = the list did not have it
    std::string name;   // of the same, for events; never for the log
    std::string cvar;   // the au.OutputDevice that was used last
    std::unique_ptr<IBackend> clock; // while the state is NoDevice

    DevicePoll poll;
    ListAnswer answer;
    bool reading = false; // the worker has a job
    bool readAgain = false;
    uint32_t pollsToRetry = 0; // a listed device did not open: tried again after 1, 2, 4... polls
    uint32_t retryWait = 1;
};

namespace {

DevicePoll::List readList(IBackend& backend) {
    DevicePoll::List list = backend.devices(DeviceKind::Output);
    std::ranges::move(backend.devices(DeviceKind::Input), std::back_inserter(list));
    return list;
}

const DeviceInfo* findOutput(const DevicePoll::List& list, std::string_view id) { // "" = the default
    const auto it = std::ranges::find_if(list, [id](const DeviceInfo& d) {
        return d.kind == DeviceKind::Output && (id.empty() ? d.isDefault : d.id == id);
    });
    return it == list.end() ? nullptr : &*it;
}

void refresh(Audio::Impl& impl) {
    DevicesState& s = *impl.devicesState;
    const DeviceState now = s.suspended || s.interrupted ? DeviceState::Suspended
                            : s.blocked                  ? DeviceState::Blocked
                            : s.open                     ? DeviceState::Running
                                                         : DeviceState::NoDevice;
    if (now == DeviceState::NoDevice && !s.clock) {
        s.clock = createNullBackend(impl.desc.sampleRate, impl.desc.channels);
        (void)s.clock->openOutput({.device = {},
                                   .sampleRate = impl.desc.sampleRate,
                                   .channels = impl.desc.channels,
                                   .bufferMs = impl.desc.bufferMs,
                                   .fn = renderOutput,
                                   .user = &impl});
        ENG_LOG_WARN("audio: no output device; the clock runs on without sound");
    } else if (s.open) {
        s.clock.reset();
    }
    if (now != std::exchange(s.state, now)) {
        impl.event({.type = EventType::StateChanged});
    }
}

// What `id` ("" = the default) is now; the polled list may be older.
void identify(Audio::Impl& impl, std::string_view id) {
    DevicesState& s = *impl.devicesState;
    const DevicePoll::List list = impl.backend->devices(DeviceKind::Output);
    const DeviceInfo* info = findOutput(list, id);
    s.id = info ? info->id : std::string();
    s.name = info ? info->name : std::string();
}

// Closes what is open. The caller sends the events and calls refresh.
Result<void> openOutput(Audio::Impl& impl, const std::string& id) {
    DevicesState& s = *impl.devicesState;
    identify(impl, id); // before it is opened: a default that moves in between is then seen as another one, not missed
    auto result = impl.backend->openOutput({.device = id,
                                            .sampleRate = impl.desc.sampleRate,
                                            .channels = impl.desc.channels,
                                            .bufferMs = impl.desc.bufferMs,
                                            .fn = renderOutput,
                                            .user = &impl});
    s.open = result.has_value();
    if (s.open) {
        s.device = id;
        s.retryWait = 1;
        s.pollsToRetry = 0;
    } else {
        s.device.clear();
        s.id.clear();
        s.name.clear();
    }
    return result;
}

void outputChanged(Audio::Impl& impl) {
    impl.event({.type = EventType::OutputChanged, .text = impl.devicesState->name});
}

void outputLost(Audio::Impl& impl) {
    DevicesState& s = *impl.devicesState;
    impl.backend->closeOutput(); // from here on no callback runs, so the clock may render
    s.open = false;
    impl.event({.type = EventType::OutputLost, .text = std::exchange(s.name, {})});
    if (openOutput(impl, {})) {
        outputChanged(impl);
    }
    refresh(impl);
}

void moveToDefault(Audio::Impl& impl) {
    DevicesState& s = *impl.devicesState;
    std::string oldName = s.name;
    if (openOutput(impl, {})) {
        outputChanged(impl);
    } else { // the old one is closed already
        s.name = std::move(oldName);
        outputLost(impl);
    }
}

Error unknownDevice() {
    return {2, "audio: this output device is not there; see Audio::devices(DeviceKind::Output)"};
}

Result<void> selectOutput(Audio::Impl& impl, const std::string& id) {
    DevicesState& s = *impl.devicesState;
    if (!id.empty() && !findOutput(impl.backend->devices(DeviceKind::Output), id)) {
        return std::unexpected(unknownDevice()); // before the open one is closed
    }
    if (s.open && s.device == id) {
        return {};
    }
    const bool wasOpen = s.open;
    const std::string oldDevice = s.device;
    const std::string oldName = s.name;
    auto result = openOutput(impl, id);
    if (result) {
        outputChanged(impl);
    } else if (wasOpen && !openOutput(impl, oldDevice)) { // the old one is gone too
        s.name = oldName;
        outputLost(impl);
    }
    refresh(impl);
    return result;
}

void followCvar(Audio::Impl& impl) {
    DevicesState& s = *impl.devicesState;
    if (impl.synchronous || impl.cvars.outputDevice == s.cvar) {
        return;
    }
    s.cvar = impl.cvars.outputDevice;
    const auto result = selectOutput(impl, s.cvar);
    if (result) {
        return;
    }
    if (result.error().exitCode == 2) {
        ENG_LOG_WARN("audio: au.OutputDevice: the output device is not there; the system default is used");
        (void)selectOutput(impl, {});
    } else {
        ENG_LOG_WARN("audio: au.OutputDevice: {}", result.error().message);
    }
}

void useList(Audio::Impl& impl, DevicePoll::List list) {
    DevicesState& s = *impl.devicesState;
    const auto gone = [&s](const DevicePoll::List& l) { return s.open && !s.id.empty() && !findOutput(l, s.id); };
    const auto moved = [&s](const DevicePoll::List& l) {
        const DeviceInfo* now = findOutput(l, {});
        return s.open && s.device.empty() && now && now->id != s.id;
    };
    if (gone(list) || moved(list)) {
        list = readList(*impl.backend); // the worker may have read this one before the device was opened
    }
    const bool missing = gone(list);
    const bool anotherDefault = moved(list);
    const bool anyOutput = std::ranges::any_of(list, [](const DeviceInfo& d) { return d.kind == DeviceKind::Output; });
    const bool changed = s.poll.compare(std::move(list)).has_value();
    if (changed) {
        impl.event({.type = EventType::DeviceListChanged});
        s.retryWait = 1;
        s.pollsToRetry = 0;
    }
    if (missing) { // the backend may see it later, or not at all
        outputLost(impl);
    } else if (anotherDefault) {
        moveToDefault(impl);
    } else if (!s.open && anyOutput) {
        if (s.pollsToRetry > 0) {
            --s.pollsToRetry;
        } else if (openOutput(impl, {})) {
            outputChanged(impl);
            refresh(impl);
        } else {
            s.pollsToRetry = s.retryWait - 1;
            s.retryWait = std::min(s.retryWait * 2, kMaxRetryPolls);
        }
    }
}

void pollList(Audio::Impl& impl, double seconds) {
    DevicesState& s = *impl.devicesState;
    std::optional<DevicePoll::List> list;
    {
        const std::lock_guard lock(s.answer.mutex);
        if (std::exchange(s.answer.done, false)) {
            s.reading = false;
            list = std::exchange(s.answer.list, std::nullopt);
        }
    }
    if (list) {
        useList(impl, std::move(*list));
    }
    s.poll.setInterval(impl.cvars.devicePollSeconds);
    s.readAgain |= s.poll.due(seconds);
    if (s.readAgain && !s.reading) {
        s.readAgain = false;
        s.reading = true;
        impl.worker->post([backend = impl.backend.get(), &answer = s.answer] { // both outlive the worker
            std::optional<DevicePoll::List> list;
            try {
                list = readList(*backend);
            } catch (const std::exception&) { // out of memory: an empty list would look like lost devices
            }
            const std::lock_guard lock(answer.mutex);
            answer.done = true;
            answer.list = std::move(list);
        });
    }
}

} // namespace

Result<void> devicesCreate(Audio::Impl& impl) {
    impl.devicesState = makeOpaque<DevicesState>();
    if (!impl.backend) {
        return {};
    }
    DevicesState& s = *impl.devicesState;
    s.cvar = impl.cvars.outputDevice;
    std::string id;
    if (!impl.synchronous) {
        DevicePoll::List list = readList(*impl.backend);
        id = impl.desc.outputDevice.empty() ? s.cvar : impl.desc.outputDevice;
        if (!id.empty() && !findOutput(list, id)) {
            ENG_LOG_WARN("audio: the wanted output device is not there; the system default is used");
            id.clear();
        }
        (void)s.poll.compare(std::move(list)); // the first one: what later lists are compared with
    }
    auto result = openOutput(impl, id);
    if (!result && !id.empty()) {
        ENG_LOG_WARN("{}; the system default is used", result.error().message);
        result = openOutput(impl, {});
    }
    s.state = s.open ? DeviceState::Running : DeviceState::NoDevice; // no event: the host has not seen another state
    refresh(impl);
    return {}; // without a device too: one can come (decision A8)
}

void devicesUpdate(Audio::Impl& impl, double seconds) {
    if (!impl.backend) {
        return;
    }
    DevicesState& s = *impl.devicesState;
    if (!impl.synchronous) {
        followCvar(impl);
        pollList(impl, seconds);
    }
    if (s.state == DeviceState::NoDevice) {
        impl.flush();
        std::vector<BackendEvent> none;
        s.clock->poll(seconds, none);
    }
}

void devicesEvent(Audio::Impl& impl, const BackendEvent& e) {
    using Type = BackendEvent::Type;
    DevicesState& s = *impl.devicesState;
    switch (e.type) {
    case Type::ListChanged: s.readAgain = true; return; // an event only if the list is another one
    case Type::OutputRerouted:
        if (s.open && s.device.empty()) {
            identify(impl, {});
        }
        s.name = e.text;
        outputChanged(impl);
        return;
    case Type::OutputStopped:
        if (s.open) {
            outputLost(impl);
        }
        return;
    case Type::Blocked: s.blocked = true; break;
    case Type::Unblocked: s.blocked = false; break;
    case Type::Interrupted: s.interrupted = true; break;
    case Type::Resumed: s.interrupted = false; break;
    case Type::CaptureStarted:
    case Type::CaptureFailed:
    case Type::CaptureStopped:
    case Type::Permission: return; // Capture.cpp
    }
    refresh(impl);
}

bool outputStopped(const Audio::Impl& impl) {
    const DeviceState s = impl.devicesState->state;
    return s == DeviceState::Suspended || s == DeviceState::Blocked;
}

DeviceState Audio::state() const {
    return impl_->devicesState->state;
}

void Audio::suspend() {
    DevicesState& s = *impl_->devicesState;
    if (impl_->backend && !s.suspended) {
        impl_->backend->suspend();
        s.suspended = true;
        refresh(*impl_);
    }
}

void Audio::resume() {
    DevicesState& s = *impl_->devicesState;
    if (impl_->backend && (s.suspended || s.blocked || s.interrupted)) { // blocked: this may be the gesture the browser waits for
        s.suspended = false;
        refresh(*impl_); // from here on no applyCommands
        impl_->backend->resume();
    }
}

std::vector<DeviceInfo> Audio::devices(DeviceKind kind) const {
    return impl_->backend ? impl_->backend->devices(kind) : std::vector<DeviceInfo>{};
}

Result<void> Audio::setOutputDevice(std::string_view id) {
    if (!impl_->backend) {
        return std::unexpected(Error{2, "audio: Output::Offline has no output device"});
    }
    return selectOutput(*impl_, std::string(id));
}

} // namespace eng::audio
