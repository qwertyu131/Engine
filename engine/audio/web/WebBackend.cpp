// The devices of a browser (plan F17 Task 13): createSystemBackend of Backend.h. The browser side is audio_web.js, with the rules for
// the page. One thread: the render and capture functions run on the page's thread, between two calls of the host.
//
// The list marks no device as the default: a browser does not say which one it is, and it moves its output by itself. So
// AudioDevices.cpp does not open the output a second time (plan F17, decision D14).
#include "audio/Backend.h"
#include "audio/third_party/Miniaudio.h"
#include "core/Log.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <sstream>
#include <string_view>
#include <utility>

namespace eng::audio {
class WebBackend;
}
using eng::audio::WebBackend;

extern "C" { // audio_web.js
void engAudioWebCreate(WebBackend*);
void engAudioWebDestroy(WebBackend*);
char* engAudioWebOpenOutput(WebBackend*, int sampleRate, int channels, int queueFrames, const char* device); // the error; null = none
void engAudioWebCloseOutput(WebBackend*);
void engAudioWebSuspend(WebBackend*);
void engAudioWebResume(WebBackend*);
double engAudioWebUnderruns(WebBackend*);
char* engAudioWebDevices(WebBackend*);
int engAudioWebPermission(WebBackend*);
void engAudioWebRequest(WebBackend*);
void engAudioWebOpenCapture(WebBackend*, int channels, const char* device, int echo, int noise, int gain);
void engAudioWebSetProcessing(WebBackend*, int echo, int noise, int gain);
void engAudioWebCloseCapture(WebBackend*);
}

namespace eng::audio {
namespace {

constexpr float kQueueMs = 100; // docs/spikes/f17-web-audio.md

// The numbers in audio_web.js.
using Type = BackendEvent::Type;
static_assert(int(Type::ListChanged) == 0 && int(Type::OutputStopped) == 2 && int(Type::CaptureStarted) == 3 &&
              int(Type::CaptureFailed) == 4 && int(Type::CaptureStopped) == 5 && int(Type::Blocked) == 6 &&
              int(Type::Unblocked) == 7 && int(Type::Permission) == 10);
static_assert(int(CaptureFailure::None) == 0 && int(CaptureFailure::PermissionDenied) == 1 &&
              int(CaptureFailure::NotSecureContext) == 3 && int(CaptureFailure::NoDevice) == 5 && int(CaptureFailure::DeviceBusy) == 6 &&
              int(CaptureFailure::DeviceLost) == 7 && int(CaptureFailure::Unsupported) == 8);
static_assert(int(MicPermission::Unknown) == 0 && int(MicPermission::NotAsked) == 2 && int(MicPermission::Granted) == 3 &&
              int(MicPermission::Denied) == 4);

std::string taken(char* text) { // of stringToNewUTF8
    std::string out = text ? text : "";
    std::free(text);
    return out;
}

// From the rate of the browser to that of the request.
class Converter {
public:
    Converter() = default;
    ~Converter() { reset(); }
    Converter(const Converter&) = delete;
    Converter& operator=(const Converter&) = delete;

    void reset() {
        if (std::exchange(rate_, 0) != 0) {
            ma_linear_resampler_uninit(&resampler_, &miniaudioAllocations());
        }
    }
    // Calls `out(samples, frames)` with what comes out.
    template <class F>
    void run(const std::vector<float>& in, uint32_t rateIn, uint32_t rateOut, uint32_t channels, const F& out) {
        ma_uint64 left = in.size() / channels;
        if (rateIn == rateOut) {
            out(in.data(), static_cast<uint32_t>(left));
            return;
        }
        if (rate_ != rateIn) {
            reset();
            const ma_linear_resampler_config config = ma_linear_resampler_config_init(ma_format_f32, channels, rateIn, rateOut);
            if (ma_linear_resampler_init(&config, &miniaudioAllocations(), &resampler_) != MA_SUCCESS) {
                return;
            }
            rate_ = rateIn;
        }
        const float* from = in.data();
        buffer_.resize(size_t{1024} * channels);
        for (;;) {
            ma_uint64 read = left, written = 1024;
            if (ma_linear_resampler_process_pcm_frames(&resampler_, from, &read, buffer_.data(), &written) != MA_SUCCESS ||
                (read == 0 && written == 0)) {
                return;
            }
            from += read * channels;
            left -= read;
            if (written > 0) {
                out(buffer_.data(), static_cast<uint32_t>(written));
            }
        }
    }

private:
    ma_linear_resampler resampler_{};
    uint32_t rate_ = 0; // of the input; 0 = there is no resampler
    std::vector<float> buffer_;
};

} // namespace

class WebBackend final : public IBackend {
public:
    WebBackend() { engAudioWebCreate(this); }
    ~WebBackend() override { engAudioWebDestroy(this); } // from here on JavaScript does not call

    std::vector<DeviceInfo> devices(DeviceKind kind) override { // as of the last answer of the browser
        std::vector<DeviceInfo> out;
        std::istringstream lines(taken(engAudioWebDevices(this)));
        DeviceInfo d;
        for (std::string k; std::getline(lines, k) && std::getline(lines, d.id) && std::getline(lines, d.name);) {
            d.kind = k == "1" ? DeviceKind::Input : DeviceKind::Output;
            if (d.kind == kind) {
                out.push_back(d);
            }
        }
        return out;
    }

    Result<void> openOutput(const OutputRequest& request) override {
        output_ = request;
        const float ms = std::clamp(request.bufferMs, kQueueMs, 1000.0f);
        const std::string error =
            taken(engAudioWebOpenOutput(this, static_cast<int>(request.sampleRate), static_cast<int>(request.channels),
                                        static_cast<int>(std::ceil(ms * static_cast<float>(request.sampleRate) / 1000)), request.device.c_str()));
        if (!error.empty()) {
            output_.reset();
            if (error != std::exchange(outputError_, error)) { // the engine tries again now and then
                ENG_LOG_WARN("audio: {}", error);
            }
            return std::unexpected(Error{3, "audio: " + error});
        }
        return {};
    }
    void closeOutput() override {
        output_.reset();
        engAudioWebCloseOutput(this);
    }

    Result<void> openCapture(const CaptureRequest& request) override {
        closeCapture();
        capture_ = request;
        engAudioWebOpenCapture(this, static_cast<int>(request.desc.channels), request.desc.device.c_str(), request.desc.echoCancellation,
                               request.desc.noiseSuppression, request.desc.autoGain);
        return {};
    }
    void closeCapture() override {
        engAudioWebCloseCapture(this);
        capture_.reset();
        converter_.reset();
        dropCaptureEvents(events_);
    }
    bool setCaptureProcessing(const MicProcessing& wanted) override {
        engAudioWebSetProcessing(this, wanted.echoCancellation, wanted.noiseSuppression, wanted.autoGain);
        return true;
    }

    MicPermission microphonePermission() override { return static_cast<MicPermission>(engAudioWebPermission(this)); }
    void requestMicrophone() override { engAudioWebRequest(this); }

    void suspend() override { engAudioWebSuspend(this); }
    void resume() override { engAudioWebResume(this); }

    void poll(double, std::vector<BackendEvent>& events) override {
        std::ranges::move(std::exchange(events_, {}), std::back_inserter(events));
    }
    uint64_t underruns() const override { return static_cast<uint64_t>(engAudioWebUnderruns(const_cast<WebBackend*>(this))); }

    // --- from audio_web.js
    const float* pump(uint32_t frames) {
        block_.assign(size_t{frames} * output_->channels, 0.0f);
        output_->fn(output_->user, block_.data(), frames);
        return block_.data();
    }
    float* feedBuffer(size_t samples) {
        input_.resize(samples);
        return input_.data();
    }
    void feed(uint32_t sampleRate) {
        const CaptureRequest& c = *capture_;
        converter_.run(input_, sampleRate, c.desc.sampleRate, c.desc.channels,
                       [&c](const float* in, uint32_t frames) { c.fn(c.user, in, frames); });
    }
    void event(BackendEvent e) {
        if (e.type == Type::ListChanged && !std::exchange(toldNames_, true) && !named()) {
            ENG_LOG_INFO("audio: the browser gives no device names before the microphone was allowed");
        }
        events_.push_back(std::move(e));
    }

private:
    bool named() {
        const auto inputs = devices(DeviceKind::Input);
        return std::ranges::any_of(inputs, [](const DeviceInfo& d) { return !d.name.empty(); });
    }

    std::optional<OutputRequest> output_; // while audio_web.js has one
    std::optional<CaptureRequest> capture_;
    std::vector<float> block_, input_;
    Converter converter_;
    std::vector<BackendEvent> events_; // for the next poll
    std::string outputError_;          // the last one that was logged
    bool toldNames_ = false;
};

Result<std::unique_ptr<IBackend>> createSystemBackend(const AudioDesc&) {
    const char* blocked = std::getenv("ENG_AUDIO_NO_HARDWARE"); // Module.ENV, set in preRun
    if (blocked && *blocked && std::string_view(blocked) != "0") {
        return std::unexpected(Error{3, "audio: hardware is blocked by ENG_AUDIO_NO_HARDWARE"});
    }
    return std::make_unique<WebBackend>();
}

// The only ways from JavaScript into the library. They never suspend, so none belongs into JSPI_EXPORTS.
extern "C" {
EMSCRIPTEN_KEEPALIVE const float* engAudioPump(WebBackend* backend, int frames) { // interleaved, valid until the next call
    return backend->pump(static_cast<uint32_t>(frames));
}
EMSCRIPTEN_KEEPALIVE float* engAudioFeedBuffer(WebBackend* backend, int samples) {
    return backend->feedBuffer(static_cast<size_t>(samples));
}
EMSCRIPTEN_KEEPALIVE void engAudioFeed(WebBackend* backend, double sampleRate) {
    backend->feed(static_cast<uint32_t>(std::lround(sampleRate)));
}
EMSCRIPTEN_KEEPALIVE void engAudioEvent(WebBackend* backend, int type, int failure, const char* text) {
    backend->event({static_cast<BackendEvent::Type>(type), static_cast<CaptureFailure>(failure), text});
}
}

} // namespace eng::audio
