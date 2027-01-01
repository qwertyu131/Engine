#include "audio/system/MaBackend.h"

#include "audio/rt/Guard.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <iterator>
#include <mutex>
#include <span>
#include <thread>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <objbase.h>
#endif

namespace eng::audio {
namespace {

bool hardwareBlocked() {
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996) // getenv
#endif
    const char* value = std::getenv("ENG_AUDIO_NO_HARDWARE");
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    return value && *value && std::string_view(value) != "0";
}

std::string backendPrefix(ma_backend backend) { // "wasapi:"
    std::string out;
    for (const char c : std::string_view(ma_get_backend_name(backend))) { // e.g. "Core Audio"
        if (std::isalnum(static_cast<unsigned char>(c))) {
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }
    return out + ':';
}

int hexDigit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

// What needs code of its own on Core Audio: miniaudio tells a stop only by a notification, it moves a default device, and the
// system goes on with silence when the permission is withdrawn. No Mac was here. The Null backend of the tests takes the
// same way, so that this code has run.
bool likeCoreAudio(ma_backend backend) {
    return backend == ma_backend_coreaudio || backend == ma_backend_null;
}

// miniaudio moves a microphone that is open to the next default one, and tells it afterwards. The Null backend as above.
bool movesMicrophone(ma_backend backend) {
    return backend == ma_backend_aaudio || backend == ma_backend_null;
}

constexpr double kPermissionSeconds = 1; // how often the permission is looked at while the microphone is open
constexpr double kReturnSeconds = 1;     // how often the output is tried again after an interruption that the system calls over

#ifdef _WIN32
// The worker reads device lists and the host's thread may be a single-threaded apartment: COM must work on both.
class ComForAllThreads {
public:
    ComForAllThreads() { ok_ = SUCCEEDED(CoIncrementMTAUsage(&cookie_)); }
    ~ComForAllThreads() {
        if (ok_) {
            CoDecrementMTAUsage(cookie_);
        }
    }
    ComForAllThreads(const ComForAllThreads&) = delete;
    ComForAllThreads& operator=(const ComForAllThreads&) = delete;

private:
    CO_MTA_USAGE_COOKIE cookie_{};
    bool ok_ = false;
};
#endif

// One ma_device and what its callback needs. It is opened, started and closed on the control side only: miniaudio forbids it in a
// callback. It starts at most once. The signal that a device leaves when it stops by itself stays in the ma_device, and a second
// start could meet it at any time; so there is no stop, only the end, and who wants the sound again opens a new one.
class Device {
public:
    Device() = default;
    ~Device() {
        gate_ = false; // from here on no callback does anything
        if (ownThread_) {
            // WASAPI: wakes the device's thread. Without it uninit waits for that thread up to 5 s
            // (MA_WASAPI_WAIT_TIMEOUT_MILLISECONDS) when the device was unplugged and gives no more signal. All: a thread that ends
            // by itself at the same moment has written its last state when this returns, so it cannot hide the one of uninit.
            ma_device_stop(&device_);
        }
        waitForCallback(); // Core Audio has no thread of miniaudio that uninit could join
        ma_device_uninit(&device_); // joins the device's thread; no effect when nothing is open
    }
    Device(const Device&) = delete;
    Device& operator=(const Device&) = delete;

    ma_result open(ma_context& context, const OutputRequest& request, const ma_device_id* id) {
        render_ = request.fn;
        user_ = request.user;
        ma_device_config config = ma_device_config_init(ma_device_type_playback);
        config.playback.pDeviceID = id;
        config.playback.format = ma_format_f32;
        config.playback.channels = request.channels;
        config.sampleRate = request.sampleRate;
        config.periodSizeInFrames = static_cast<ma_uint32>(std::clamp(request.bufferMs, 1.0f, 1000.0f) * 0.001f *
                                                           static_cast<float>(request.sampleRate));
        config.dataCallback = onOutput;
        return init(context, config);
    }
    ma_result open(ma_context& context, const CaptureRequest& request, const ma_device_id* id) {
        capture_ = request.fn;
        user_ = request.user;
        ma_device_config config = ma_device_config_init(ma_device_type_capture);
        config.capture.pDeviceID = id;
        config.capture.format = ma_format_f32;
        config.capture.channels = request.desc.channels;
        config.sampleRate = request.desc.sampleRate;
        config.dataCallback = onCapture;
        return init(context, config);
    }

    ma_result start() { // once
        gate_ = true;
        return ma_device_start(&device_);
    }

    // After start: did the device stop by itself?
    bool lost() const { return stoppedItself_ || ma_device_get_state(&device_) == ma_device_state_stopped; }
    bool takeRerouted() { return rerouted_.exchange(false); }
    ma_device* handle() { return &device_; }
    std::string outputName() {
        if (device_.pContext->backend == ma_backend_aaudio) { // miniaudio would ask a stream that its own thread may be closing
            return ENG_MA_ANDROID_OUTPUT;
        }
        char name[MA_MAX_DEVICE_NAME_LENGTH + 1] = {};
        ma_device_get_name(&device_, ma_device_type_playback, name, sizeof(name), nullptr);
        return name;
    }

private:
    ma_result init(ma_context& context, ma_device_config& config) {
        // Decision D8. miniaudio's own way for WASAPI rebuilds the device on a thread of Windows and can start it without a
        // client; AudioDevices.cpp opens the new default output instead. A microphone that goes away is lost (DeviceLost):
        // miniaudio would go on with another one and tell nobody.
        config.wasapi.noAutoStreamRouting = MA_TRUE;
        const ma_backend_callbacks& calls = context.callbacks; // as miniaudio itself decides it
        ownThread_ = calls.onDeviceRead || calls.onDeviceWrite || calls.onDeviceDataLoop;
        likeCoreAudio_ = likeCoreAudio(context.backend);
        config.notificationCallback = onNotification;
        config.pUserData = this;
        const ma_result result = ma_device_init(&context, &config, &device_);
#if ENG_AUDIO_IOS
        if (result == MA_SUCCESS) {
            eng_ma_ios_remove_observer(&device_);
        }
#endif
        return result;
    }

    void waitForCallback() const { // after gate_ = false
        while (inside_) {
            std::this_thread::yield();
        }
    }

    template <class F>
    void guarded(const F& call) noexcept {
        const rt::CallbackScope scope;
        inside_ = true; // sequentially consistent, as at the end: one of the two sees the other
        if (gate_) {
            call();
        }
        inside_ = false;
    }
    static Device& self(const ma_device* device) { return *static_cast<Device*>(device->pUserData); }
    static void onOutput(ma_device* device, void* out, const void*, ma_uint32 frames) noexcept ENG_RT { // `out` holds silence
        Device& d = self(device);
        d.guarded([&] { d.render_(d.user_, static_cast<float*>(out), frames); });
    }
    static void onCapture(ma_device* device, void*, const void* in, ma_uint32 frames) noexcept ENG_RT {
        Device& d = self(device);
        d.guarded([&] { d.capture_(d.user_, static_cast<const float*>(in), frames); });
    }
    static void onNotification(const ma_device_notification* n) noexcept { // on a thread of the system
        Device& d = self(n->pDevice);
        if (n->type == ma_device_notification_type_rerouted) {
            d.rerouted_ = true;
        } else if (n->type == ma_device_notification_type_stopped && d.likeCoreAudio_ && d.gate_) {
            // Not at our end, which closes the gate first. On Core Audio the state stays "started". The other backends set the
            // state after this call, and a device must not be closed in between.
            d.stoppedItself_ = true;
        }
    }

    ma_device device_{};
    RenderFn render_ = nullptr;
    CaptureFn capture_ = nullptr;
    void* user_ = nullptr;
    std::atomic<bool> gate_{false};
    std::atomic<bool> inside_{false};
    std::atomic<bool> rerouted_{false};
    std::atomic<bool> stoppedItself_{false};
    bool ownThread_ = false; // miniaudio's: a stop waits for it
    bool likeCoreAudio_ = false; // set before the device exists
};

// On iOS there is a DeviceSession, `session_`. The system alone chooses the devices there: the lists have only those of the route in
// use, a microphone only while one is open, and none is marked as the default. An interruption closes both devices at once; when it is
// over the output is opened again. With `session_` this works on miniaudio's Null backend too, so the tests run it.
class MaBackend final : public IBackend {
public:
    ~MaBackend() override {
        capture_.reset();
        output_.reset();
        if (session_) {
            session_->deactivate();
        }
        if (ready_) {
            ma_context_uninit(&context_);
        }
    }

    ma_result create(const AudioDesc& desc) {
        permission_ = createMicrophonePermission(desc);
        ma_backend backends[MA_BACKEND_COUNT];
        size_t count = 0;
        ma_get_enabled_backends(backends, std::size(backends), &count);
#if !ENG_AUDIO_TEST_BACKENDS
        // Its silent device would hide that there is no device.
        count = static_cast<size_t>(std::remove(backends, backends + count, ma_backend_null) - backends);
#endif
        ma_context_config config = ma_context_config_init();
        config.allocationCallbacks = miniaudioAllocations();
#if ENG_AUDIO_IOS
        session_ = createDeviceSession();
        // miniaudio's default allows the microphone at once.
        config.coreaudio.sessionCategory = ma_ios_session_category_none;
        config.coreaudio.noAudioSessionActivate = MA_TRUE;
        config.coreaudio.noAudioSessionDeactivate = MA_TRUE;
#endif
        const ma_result result = ma_context_init(backends, static_cast<ma_uint32>(count), &config, &context_);
        ready_ = result == MA_SUCCESS;
        return result;
    }

    std::vector<DeviceInfo> devices(DeviceKind kind) override {
        const std::lock_guard lock(listMutex_); // miniaudio's list lives until the next call
        ma_device_info *outputs = nullptr, *inputs = nullptr;
        ma_uint32 outputCount = 0, inputCount = 0;
        // Never ma_context_get_device_info: for an input it can open the microphone's audio client.
        if (eng_ma_get_devices(&context_, &outputs, &outputCount, &inputs, &inputCount) == MA_SUCCESS) {
            known_.clear();
            const auto add = [&](std::span<const ma_device_info> list, DeviceKind k) {
                for (const ma_device_info& d : list) {
                    if (isRealDevice(context_.backend, d.id)) {
                        known_.push_back({deviceIdText(context_.backend, d.id), d.name, k, d.isDefault != MA_FALSE});
                    }
                }
            };
            add({outputs, outputCount}, DeviceKind::Output);
            add({inputs, inputCount}, DeviceKind::Input);
        } // else the last list: a failed call does not mean that all devices are gone
        std::vector<DeviceInfo> out;
        std::ranges::copy_if(known_, std::back_inserter(out), [kind](const DeviceInfo& d) { return d.kind == kind; });
        return out;
    }

    Result<void> openOutput(const OutputRequest& request) override {
        closeOutput();
        std::optional<ma_device_id> id;
        if (!request.device.empty() && !(id = deviceIdFromText(context_.backend, request.device))) {
            return outputError(MA_NO_DEVICE);
        }
        if (session_) {
            if (interrupted_ || suspended_) {
                request_ = request; // opened when that is over
                return {};
            }
            if (const ma_result active = session_->activate(use_); active != MA_SUCCESS) {
                return outputError(active);
            }
            outputRoute_ = route(DeviceKind::Output).id;
            id.reset(); // it has no effect, and miniaudio would call an interruption of such a device a stop
        } else if (request.device.empty() && likeCoreAudio(context_.backend)) {
            // By its id, so that miniaudio does not move it (decision D36): it disposes the audio unit first, and when the next
            // default does not open, it goes on with the disposed one. AudioDevices.cpp moves the output, as on WASAPI.
            id = defaultId(DeviceKind::Output);
            if (!id) {
                return outputError(MA_NO_DEVICE); // without an id miniaudio would move it; the engine tries again with the list
            }
        }
        auto device = std::make_unique<Device>();
        ma_result result = device->open(context_, request, id ? &*id : nullptr);
        if (result == MA_SUCCESS && !suspended_) {
            result = device->start();
        }
        if (result != MA_SUCCESS) {
            return outputError(result);
        }
        if (!suspended_) {
            output_ = std::move(device);
        } // else it was only a try, for the answer; resume opens it
        request_ = request;
        return {};
    }
    void closeOutput() override {
        output_.reset();
        request_.reset();
    }

    Result<void> openCapture(const CaptureRequest& request) override {
        dropCapture();
        std::optional<ma_device_id> id;
        ma_result result = MA_SUCCESS;
        if (!request.desc.device.empty() && !(id = deviceIdFromText(context_.backend, request.desc.device))) {
            result = MA_NO_DEVICE; // not the default: that would be another microphone than the host named
        }
        if (session_ && result == MA_SUCCESS) {
            use_ = DeviceSession::Use::PlayAndRecord;
            result = interrupted_ ? MA_BUSY : session_->activate(use_);
            const auto inputs = devices(DeviceKind::Input); // it has them from here on
            if (result == MA_SUCCESS && id && std::ranges::find(inputs, request.desc.device, &DeviceInfo::id) == inputs.end()) {
                result = MA_NO_DEVICE;
            }
        } else if (request.desc.device.empty() && likeCoreAudio(context_.backend)) {
            // By its id. Without one miniaudio moves the capture to the next default microphone and tells nobody.
            id = defaultId(DeviceKind::Input);
            if (!id) {
                result = MA_NO_DEVICE;
            }
        }
        auto device = std::make_unique<Device>();
        if (result == MA_SUCCESS) {
            result = device->open(context_, request, id ? &*id : nullptr);
        }
        if (result == MA_SUCCESS) {
            result = device->start();
        }
        if (result == MA_SUCCESS) {
            capture_ = std::move(device);
            sincePermission_ = 0;
            captureRoute_ = session_ ? route(DeviceKind::Input).id : std::string();
            events_.push_back({BackendEvent::Type::CaptureStarted, {}, "none"});
            return {};
        }
        device.reset();
        CaptureFailure failure = captureFailure(result);
        if (failure == CaptureFailure::Unsupported && devices(DeviceKind::Input).empty()) {
            failure = CaptureFailure::NoDevice; // WASAPI has only a general error for it
        }
        dropCapture();
        events_.push_back({BackendEvent::Type::CaptureFailed, failure,
                           failure == CaptureFailure::Unsupported ? std::string("microphone: ") + ma_result_description(result)
                                                                  : std::string()});
        return {};
    }
    void closeCapture() override {
        dropCapture();
        dropCaptureEvents(events_);
    }

    MicPermission microphonePermission() override { return permission_->state(); }
    void requestMicrophone() override {
        permission_->request();
        asked_ = true;
    }

    void suspend() override {
        suspended_ = true;
        if (output_ && output_->lost()) {
            loseOutput(); // before; nobody has looked yet
        }
        output_.reset(); // resume opens a new one: see Device
        rest();
    }
    void resume() override {
        const bool wasSuspended = std::exchange(suspended_, false);
        if (interrupted_) { // the system does not always say that it is over; the next poll tries
            mayGoOn_ = true;
            sinceTry_ = kReturnSeconds;
        } else if (wasSuspended && request_ && !openOutput(OutputRequest(*request_))) { // of a copy: it is cleared first
            loseOutput(); // it went away meanwhile
        }
    }

    void poll(double seconds, std::vector<BackendEvent>& events) override {
        if (session_) {
            pollSession(seconds); // first: an interruption is no lost device
        }
        if (output_ && output_->takeRerouted()) {
            events_.push_back({BackendEvent::Type::OutputRerouted, {}, output_->outputName()});
        }
        if (output_ && output_->lost()) {
            loseOutput();
        }
        if (capture_) {
            // Never another microphone without a word.
            const bool lost = capture_->lost() || (movesMicrophone(context_.backend) && capture_->takeRerouted());
            sincePermission_ += likeCoreAudio(context_.backend) ? seconds : 0; // others end the signal or report an error
            if (lost || sincePermission_ >= kPermissionSeconds) {
                sincePermission_ = 0;
                const MicPermission now = permission_->state();
                if (now == MicPermission::Denied || now == MicPermission::Restricted) { // withdrawn; macOS would go on with silence
                    dropCapture();
                    events_.push_back({BackendEvent::Type::CaptureFailed, CaptureFailure::PermissionDenied, {}});
                } else if (lost) {
                    dropCapture();
                    events_.push_back({BackendEvent::Type::CaptureStopped, CaptureFailure::DeviceLost, {}});
                }
            }
        }
        if (asked_ && permission_->state() != MicPermission::NotAsked) {
            asked_ = false;
            events_.push_back({BackendEvent::Type::Permission, {}, {}});
        }
        std::ranges::move(std::exchange(events_, {}), std::back_inserter(events));
    }

    ma_device* handle(DeviceKind kind) {
        const auto& device = kind == DeviceKind::Output ? output_ : capture_;
        return device ? device->handle() : nullptr;
    }
#if ENG_AUDIO_TEST_BACKENDS
    void use(std::unique_ptr<MicrophonePermission> permission) { permission_ = std::move(permission); }
    void use(std::unique_ptr<DeviceSession> session) { session_ = std::move(session); }
#endif

private:
    static std::unexpected<Error> outputError(ma_result result) {
        return std::unexpected(Error{3, std::format("audio: output device: {}", ma_result_description(result))});
    }
    std::optional<ma_device_id> defaultId(DeviceKind kind) {
        const auto list = devices(kind);
        const auto it = std::ranges::find_if(list, &DeviceInfo::isDefault);
        return it == list.end() ? std::nullopt : deviceIdFromText(context_.backend, it->id);
    }
    void loseOutput() {
        closeOutput(); // first: after the event the control side may render
        events_.push_back({BackendEvent::Type::OutputStopped, {}, {}});
    }
    void dropCapture() {
        capture_.reset();
        if (std::exchange(use_, DeviceSession::Use::Playback) == DeviceSession::Use::PlayAndRecord) {
            session_->setUse(use_);
            rest();
        }
    }

    // ----------------------------------------------------------------------------------------------- iOS

    void rest() { // nothing plays for a while: other apps may
        if (session_ && suspended_ && !capture_) {
            session_->deactivate();
        }
    }
    DeviceInfo route(DeviceKind kind) {
        auto list = devices(kind);
        return list.empty() ? DeviceInfo{} : std::move(list.front());
    }
    void pollSession(double seconds) {
        sinceTry_ += seconds;
        for (const DeviceSession::Notice notice : session_->take()) {
            switch (notice) {
            case DeviceSession::Notice::Interrupted:
                mayGoOn_ = false;
                if (!std::exchange(interrupted_, true)) {
                    output_.reset(); // request_ stays
                    dropCapture();   // Capture.cpp ends it on this event
                    events_.push_back({BackendEvent::Type::Interrupted, {}, {}});
                }
                break;
            case DeviceSession::Notice::MayGoOn:
                mayGoOn_ = interrupted_;
                sinceTry_ = kReturnSeconds;
                goOn();
                break;
            case DeviceSession::Notice::RouteChanged: routeChanged(); break;
            }
        }
        goOn();
    }
    void goOn() {
        if (!mayGoOn_ || sinceTry_ < kReturnSeconds) {
            return;
        }
        sinceTry_ = 0;
        const bool opens = !suspended_ && request_;
        if (opens && session_->activate(use_) != MA_SUCCESS) {
            return; // not over yet
        }
        interrupted_ = mayGoOn_ = false;
        events_.push_back({BackendEvent::Type::Resumed, {}, {}});
        if (opens && !openOutput(OutputRequest(*request_))) {
            loseOutput();
        }
    }
    void routeChanged() { // the system has moved the devices already, or only looked for them
        if (capture_ && route(DeviceKind::Input).id != captureRoute_) { // as elsewhere: never another microphone without a word
            dropCapture();
            events_.push_back({BackendEvent::Type::CaptureStopped, CaptureFailure::DeviceLost, {}});
        }
        const DeviceInfo now = route(DeviceKind::Output);
        if (output_ && !now.id.empty() && std::exchange(outputRoute_, now.id) != now.id) {
            events_.push_back({BackendEvent::Type::OutputRerouted, {}, now.name});
        }
    }

#ifdef _WIN32
    ComForAllThreads com_; // before everything that uses COM
#endif
    ma_context context_{};
    bool ready_ = false;
    std::unique_ptr<MicrophonePermission> permission_;
    bool asked_ = false;

    std::unique_ptr<DeviceSession> session_; // iOS, else null
    DeviceSession::Use use_ = DeviceSession::Use::Playback;
    bool interrupted_ = false;
    bool mayGoOn_ = false; // interrupted, and worth a try
    double sinceTry_ = 0;
    std::string outputRoute_, captureRoute_; // DeviceInfo::id

    std::mutex listMutex_;
    std::vector<DeviceInfo> known_;

    std::optional<OutputRequest> request_; // of the output that is open, or that resume opens
    std::unique_ptr<Device> output_;       // null while suspended
    std::unique_ptr<Device> capture_;
    double sincePermission_ = 0;
    bool suspended_ = false;
    std::vector<BackendEvent> events_; // for the next poll
};

} // namespace

CaptureFailure captureFailure(ma_result result) noexcept {
    switch (result) {
    case MA_ACCESS_DENIED: return CaptureFailure::PermissionDenied;
    case MA_NO_DEVICE: return CaptureFailure::NoDevice;
    case MA_BUSY: return CaptureFailure::DeviceBusy;
    default: return CaptureFailure::Unsupported;
    }
}

std::string deviceIdText(ma_backend backend, const ma_device_id& id) {
    unsigned char bytes[sizeof(id)];
    std::memcpy(bytes, &id, sizeof(id));
    size_t size = sizeof(id);
    while (size > 1 && bytes[size - 1] == 0) {
        --size;
    }
    std::string out = backendPrefix(backend);
    for (size_t i = 0; i < size; ++i) {
        out += "0123456789abcdef"[bytes[i] >> 4];
        out += "0123456789abcdef"[bytes[i] & 15];
    }
    return out;
}

std::optional<ma_device_id> deviceIdFromText(ma_backend backend, std::string_view text) {
    const std::string prefix = backendPrefix(backend);
    if (!text.starts_with(prefix)) {
        return std::nullopt;
    }
    text.remove_prefix(prefix.size());
    unsigned char bytes[sizeof(ma_device_id)] = {};
    if (text.empty() || text.size() % 2 != 0 || text.size() / 2 > sizeof(bytes)) {
        return std::nullopt;
    }
    for (size_t i = 0; i < text.size(); i += 2) {
        const int high = hexDigit(text[i]), low = hexDigit(text[i + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        bytes[i / 2] = static_cast<unsigned char>(high << 4 | low);
    }
    ma_device_id id;
    std::memcpy(&id, bytes, sizeof(id));
    return id;
}

bool isRealDevice(ma_backend backend, const ma_device_id& id) noexcept {
    return backend != ma_backend_alsa || std::strcmp(id.alsa, "null") != 0;
}

#if ENG_AUDIO_TEST_BACKENDS
ma_device* openDevice(IBackend& backend, DeviceKind kind) {
    return static_cast<MaBackend&>(backend).handle(kind);
}
void usePermission(IBackend& backend, std::unique_ptr<MicrophonePermission> permission) {
    static_cast<MaBackend&>(backend).use(std::move(permission));
}
void useSession(IBackend& backend, std::unique_ptr<DeviceSession> session) {
    static_cast<MaBackend&>(backend).use(std::move(session));
}
namespace {
std::unique_ptr<IBackend> (*scripted)(const AudioDesc&) = nullptr;
}
void useSystemBackend(std::unique_ptr<IBackend> (*create)(const AudioDesc&)) {
    scripted = create;
}
#endif

Result<std::unique_ptr<IBackend>> createSystemBackend(const AudioDesc& desc) {
#if ENG_AUDIO_TEST_BACKENDS
    if (scripted) {
        return scripted(desc);
    }
#endif
    if (hardwareBlocked()) { // first, before anything of the system is touched
        return std::unexpected(Error{3, "audio: hardware is blocked by ENG_AUDIO_NO_HARDWARE"});
    }
    auto backend = std::make_unique<MaBackend>();
    if (const ma_result result = backend->create(desc); result != MA_SUCCESS) {
        return std::unexpected(Error{3, std::format("audio: no sound system: {}", ma_result_description(result))});
    }
    return backend;
}

} // namespace eng::audio
