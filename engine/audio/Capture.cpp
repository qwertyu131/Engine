// The microphone (plan F17 Task 6). Audio::openCapture is the only function of the library that opens it.
//
// Threads:
//   device    feed: the level, and one ring for each reader (read, the recorder, the monitor), so a slow host cannot damage a
//             recording
//   writer    from the first recording on, a thread of its own (a Worker): neither a host that loads a level nor a slow job on the
//             shared worker delays the file. Without threads Audio::update writes it
//   output    MonitorStream::read, through the mixer
//   control   the rest
//   voice     with ENG_AUDIO_VOICE (Task 16), from the first step of MicProcessing on that is turned on: feed fills one ring, and a
//             thread of its own takes blocks of it, processes them and does what feed does otherwise. Without threads
//             Audio::update does that. It stays so until the capture is closed, also with every step off (Task 16b): the samples
//             then pass as they are
#include "audio/Impl.h"
#include "audio/WavWriter.h"
#include "audio/rt/Guard.h"
#include "audio/rt/Meter.h"
#include "audio/rt/Monitor.h"
#include "core/Log.h"

#if ENG_AUDIO_VOICE
#include "audio/voice/PlayedSignal.h"
#include "audio/voice/VoiceProcessor.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace eng::audio {
namespace {

constexpr double kRecordSeconds = 2;                // the least that the recorder's ring holds
constexpr std::chrono::milliseconds kWriterWait{50};
constexpr size_t kChunkFrames = 4096;
#if ENG_AUDIO_VOICE
constexpr double kVoiceSeconds = 2; // that may wait to be processed; no more than the recorder's ring holds
constexpr std::chrono::milliseconds kVoiceWait{5};
#endif
constexpr float kMonitorMs = 40;
constexpr float kMonitorFade = 0.01f; // seconds
constexpr float kMaxVolume = 16;      // PlayDesc

std::string failureText(CaptureFailure failure, const std::string& detail) {
    switch (failure) {
    case CaptureFailure::PermissionDenied:
#ifdef _WIN32
        return "microphone: access denied by the system (Settings: ms-settings:privacy-microphone)";
#else
        return "microphone: access denied by the system";
#endif
    case CaptureFailure::NotAsked: return "microphone: permission was not asked; call requestMicrophone() first";
    case CaptureFailure::NotSecureContext: return "microphone: this page is not a secure context (use https or localhost)";
    case CaptureFailure::UsageDescriptionMissing: return "microphone: NSMicrophoneUsageDescription is missing in Info.plist";
    case CaptureFailure::NoDevice: return "microphone: no input device";
    case CaptureFailure::DeviceBusy: return "microphone: in use by another program";
    case CaptureFailure::DeviceLost: return "microphone: device lost";
    case CaptureFailure::None:
    case CaptureFailure::Unsupported: break;
    }
    return detail.empty() ? "microphone: not supported" : "microphone: not supported: " + detail;
}

std::unexpected<Error> refused(CaptureFailure failure) {
    return std::unexpected(Error{3, failureText(failure, {})});
}
std::unexpected<Error> usage(std::string text) {
    return std::unexpected(Error{2, "microphone: " + std::move(text)});
}

size_t framesOf(double seconds, uint32_t sampleRate) {
    return static_cast<size_t>(std::max(1.0, std::round(seconds * sampleRate)));
}

MicProcessing processingOf(const CaptureDesc& d) {
    return {d.echoCancellation, d.noiseSuppression, d.autoGain};
}

uint32_t nextId() { // Event::capture tells one capture from the next
    static std::atomic<uint32_t> last{0};
    const uint32_t id = ++last;
    return id != 0 ? id : ++last;
}

// The microphone of au.InputDevice when the host names none.
std::string chosenDevice(IBackend& backend, const std::string& wanted) {
    if (!wanted.empty()) {
        return wanted;
    }
    std::string device = readCVars().inputDevice; // as it is now, not as of the last update
    if (!device.empty()) {
        const auto inputs = backend.devices(DeviceKind::Input);
        if (std::ranges::none_of(inputs, [&](const DeviceInfo& d) { return d.id == device; })) {
            ENG_LOG_WARN("microphone: the device of au.InputDevice is not there; using the default");
            device.clear();
        }
    }
    return device;
}

} // namespace

struct CaptureImpl {
    CaptureImpl(Audio& a, Audio::Impl& i, const CaptureDesc& d, uint32_t number)
        : audio(a), owner(i), desc(d), id(number), hostRing(framesOf(d.ringSeconds, d.sampleRate), d.channels),
          recordRing(framesOf(std::max<double>(d.ringSeconds, kRecordSeconds), d.sampleRate), d.channels),
          scratch(kChunkFrames * d.channels), writer(i.worker->threaded()) {
        wanted = processingOf(d);
        meter.prepare(d.sampleRate, d.channels);
#if ENG_AUDIO_VOICE
        switchVoice(wanted);
#endif
    }
    ~CaptureImpl() { // the backend has closed the microphone; `audio` may be half gone
        finishRecording();
#if ENG_AUDIO_VOICE
        if (voice) {
            {
                const std::lock_guard lock(voice->mutex);
                voice->running = false;
            }
            voice->wake.notify_all();
            if (voice->played) {
                owner.playedTap->listen(false);
            }
        }
#endif
    }

    static void feed(void* user, const float* in, uint32_t frames) noexcept ENG_RT; // the CaptureFn

    Audio& audio;
    Audio::Impl& owner;
    const CaptureDesc desc;
    const uint32_t id;
    Capture capture{*this};
    CaptureState state = CaptureState::Opening;
    CaptureFailure failure = CaptureFailure::None;
    std::string message;
    std::string processing = "none";
    MicProcessing wanted; // CaptureDesc, then the last change by the host or a cvar
#if ENG_AUDIO_MIC_CVARS
    MicProcessing seen; // the cvars, for captureUpdate
#endif
    Result<void> setProcessing(const MicProcessing&);
    void fail(CaptureFailure, const std::string& detail);

    // --- device -> readers
    rt::Meter meter;
    rt::FrameRing hostRing;
    std::atomic<uint64_t> hostOverruns{0};
    rt::FrameRing recordRing; // used while recordOn
    std::atomic<bool> recordOn{false};
    std::atomic<uint64_t> recordOverruns{0};
    std::atomic<rt::MonitorStream*> monitorTarget{nullptr};
    std::atomic<bool> feeding{false};

    // --- the recorder. `recordMutex` guards the next five and the reading side of recordRing
    Result<void> startRecording(const RecordDesc&);
    void writeRecording();  // what the ring holds
    void closeRecording();  // the file; the result stays for stopRecording
    void finishRecording(); // everything that was fed until now, then closeRecording
    std::mutex recordMutex;
    std::unique_ptr<WavWriter> wav; // null = no recording runs
    uint64_t recordLeft = 0;        // frames until RecordDesc::maxSeconds
    std::optional<Result<RecordInfo>> recorded; // of the last recording, until stopRecording
    std::vector<float> scratch;
    std::condition_variable recordWake;

    // --- the monitor, control side
    void releaseMonitors(); // those that `feed` cannot see any more
    void stopMonitor();
    std::shared_ptr<rt::MonitorStream> monitor;
    std::vector<std::shared_ptr<rt::MonitorStream>> oldMonitors;
    VoiceHandle monitorVoice;
    BusHandle monitorBus;
    bool warned = false;

#if ENG_AUDIO_VOICE
    // --- processing (Task 16)
    struct Voice {
        explicit Voice(const CaptureDesc&);
        rt::FrameRing raw; // feed -> process
        std::mutex mutex;  // the rest, and the writing side of everything that `give` fills
        std::condition_variable wake;
        bool started = false, running = true; // its thread
        std::unique_ptr<IVoiceProcessor> processor;
        std::unique_ptr<PlayedSignal> played; // with echo cancellation
        std::vector<float> block, heard, reference;
    };
    void give(const float* in, uint32_t frames) noexcept ENG_RT;
    // The whole blocks that wait. What is left over at the end of the capture, less than one block, is lost; nothing with every step off.
    void processVoice();
    void switchVoice(const MicProcessing&);
    void startVoice();
    std::unique_ptr<Voice> voice; // null = no wish until now: feed does everything
    std::atomic<Voice*> route{nullptr}; // the same, for feed
    std::atomic<bool> direct{false};    // feed may be in `give`
#endif

    Worker writer; // the last members: their threads end before the others go
#if ENG_AUDIO_VOICE
    Worker voiceThread{writer.threaded()};
#endif
};

void CaptureImpl::feed(void* user, const float* in, uint32_t frames) noexcept ENG_RT {
    const rt::CallbackScope scope;
    CaptureImpl& c = *static_cast<CaptureImpl*>(user);
#if ENG_AUDIO_VOICE
    c.direct.store(true); // before `route` is read, see switchVoice
    if (Voice* v = c.route.load()) {
        c.direct.store(false);
        if (const size_t taken = v->raw.write(in, frames); taken < frames) { // lost for every reader
            c.hostOverruns.fetch_add(frames - taken, std::memory_order_relaxed);
            if (c.recordOn.load(std::memory_order_acquire)) {
                c.recordOverruns.fetch_add(frames - taken, std::memory_order_relaxed);
            }
        }
        return;
    }
    c.give(in, frames);
    c.direct.store(false);
}

void CaptureImpl::give(const float* in, uint32_t frames) noexcept ENG_RT {
    CaptureImpl& c = *this;
#endif
    c.feeding.store(true); // before monitorTarget is read, see releaseMonitors
    c.meter.process(in, frames);
    if (const size_t taken = c.hostRing.write(in, frames); taken < frames) {
        c.hostOverruns.fetch_add(frames - taken, std::memory_order_relaxed);
    }
    if (c.recordOn.load(std::memory_order_acquire)) {
        if (const size_t taken = c.recordRing.write(in, frames); taken < frames) {
            c.recordOverruns.fetch_add(frames - taken, std::memory_order_relaxed);
        }
    }
    if (rt::MonitorStream* stream = c.monitorTarget.load()) {
        stream->write(in, frames);
    }
    c.feeding.store(false);
}

void CaptureImpl::fail(CaptureFailure why, const std::string& detail) {
    if (state == CaptureState::Failed) { // one failure, one event
        return;
    }
    owner.backend->closeCapture(); // from here on nobody feeds
    state = CaptureState::Failed;
    failure = why == CaptureFailure::None ? CaptureFailure::Unsupported : why;
    message = failureText(failure, detail);
    finishRecording();
    stopMonitor();
    owner.event({.type = EventType::CaptureFailed, .capture = id, .text = message});
}

#if ENG_AUDIO_VOICE
// -------------------------------------------------------------------------------------------- processing

CaptureImpl::Voice::Voice(const CaptureDesc& d)
    : raw(framesOf(kVoiceSeconds, d.sampleRate), d.channels), block(size_t{voiceBlockFrames(d.sampleRate)} * d.channels),
      heard(voiceBlockFrames(d.sampleRate)), reference(heard.size()) {}

// Control side. The first step that is on moves the work from feed to processVoice, for good.
void CaptureImpl::switchVoice(const MicProcessing& now) {
    if (!voice && now == MicProcessing{}) {
        return;
    }
    if (!voice) {
        auto made = std::make_unique<Voice>(desc);
        const bool runs = state != CaptureState::Opening; // then the first block is not the first one that is heard
        made->processor = makeSpeexProcessor({.sampleRate = desc.sampleRate, .channels = desc.channels, .steps = runs ? MicProcessing{} : now});
        voice = std::move(made);
    }
    {
        const std::lock_guard lock(voice->mutex);
        voice->processor->set(now);
        if (!now.echoCancellation && voice->played) {
            owner.playedTap->listen(false);
            voice->played.reset();
        } else if (now.echoCancellation && !voice->played) {
            if (!owner.playedTap) {
                owner.playedTap = std::make_unique<rt::PlayedTap>(owner.desc.sampleRate);
                owner.send(rt::cmd::SetOutputTap{owner.playedTap.get()});
            }
            voice->played = std::make_unique<PlayedSignal>(*owner.playedTap, owner.desc.sampleRate, desc.sampleRate);
            owner.playedTap->listen(true);
        }
    }
    if (!route.load()) {
        // `feed` says that it runs before it looks at `route`, and all of that is in one order: when it is seen idle once, no
        // `give` of its own is left, and none comes. It takes microseconds; closeCapture waits for it, too.
        route.store(voice.get());
        while (direct.load()) {
            std::this_thread::yield();
        }
    }
}

void CaptureImpl::processVoice() {
    if (!voice) {
        return;
    }
    Voice& v = *voice;
    const auto frames = static_cast<uint32_t>(v.heard.size());
    const std::lock_guard lock(v.mutex);
    size_t waiting = v.raw.available(); // before the played signal is asked: that is then not older
    if (v.played) {
        v.played->receive(waiting);
    }
    while (waiting > 0) {
        if (v.processor->idle()) { // every step is off: no need for whole blocks
            const auto part = static_cast<uint32_t>(v.raw.read(v.block.data(), std::min<size_t>(waiting, frames)));
            give(v.block.data(), part);
            waiting -= part;
            continue;
        }
        if (waiting < frames) {
            break;
        }
        waiting -= frames;
        v.raw.read(v.block.data(), frames);
        if (v.played) {
            for (uint32_t i = 0; i < frames; ++i) {
                v.heard[i] = v.block[size_t{i} * desc.channels];
            }
            if (v.played->next(v.heard.data(), v.reference.data(), frames)) {
                v.processor->playedMoved();
            }
        }
        v.processor->process(v.block.data(), v.played ? v.reference.data() : nullptr, frames);
        give(v.block.data(), frames);
    }
}

void CaptureImpl::startVoice() {
    if (voice && voiceThread.threaded() && !std::exchange(voice->started, true)) {
        voiceThread.post([this] {
            for (;;) {
                processVoice();
                std::unique_lock lock(voice->mutex);
                if (voice->wake.wait_for(lock, kVoiceWait, [this] { return !voice->running; })) { // the callback wakes nobody
                    return;
                }
            }
        });
    }
}
#endif

Result<void> CaptureImpl::setProcessing(const MicProcessing& now) {
    if (state == CaptureState::Failed) {
        return std::unexpected(Error{3, message});
    }
    if (!owner.backend->setCaptureProcessing(now)) {
#if ENG_AUDIO_VOICE
        switchVoice(now);
        startVoice();
        if (voice && state == CaptureState::Running) {
            processing = voice->processor->applied();
        }
#else
        if (now != MicProcessing{}) {
            return std::unexpected(Error{3, "microphone: this program cannot process it (it was built without ENG_AUDIO_VOICE)"});
        }
#endif
    }
    wanted = now;
    return {};
}

// --------------------------------------------------------------------------------------------- recording

Result<void> CaptureImpl::startRecording(const RecordDesc& record) {
    if (!std::isfinite(record.maxSeconds) || record.maxSeconds < 0) {
        return usage("maxSeconds must be 0 or more");
    }
    if (state == CaptureState::Failed) {
        return std::unexpected(Error{3, message});
    }
#if ENG_AUDIO_VOICE
    processVoice(); // what was heard before is not part of the recording
#endif
    {
        const std::lock_guard lock(recordMutex);
        if (wav) {
            return usage("already recording");
        }
        auto file = WavWriter::open(record, desc.sampleRate, desc.channels);
        if (!file) {
            return std::unexpected(std::move(file.error()));
        }
        while (recordRing.read(scratch.data(), kChunkFrames) > 0) { // of a block that was on its way when the last one ended
        }
        const double frames = record.maxSeconds * desc.sampleRate;
        recordLeft = frames > 0 && frames < 1e18 ? framesOf(record.maxSeconds, desc.sampleRate) : UINT64_MAX;
        recordOverruns.store(0, std::memory_order_relaxed);
        recorded.reset();
        wav = std::move(*file);
        recordOn.store(true, std::memory_order_release);
    }
    const std::u8string name = record.path.u8string();
    ENG_LOG_INFO("microphone: recording to {}", std::string(name.begin(), name.end()));
    if (writer.threaded()) {
        writer.post([this] {
            std::unique_lock lock(recordMutex);
            while (wav) {
                writeRecording();
                recordWake.wait_for(lock, kWriterWait, [this] { return !wav; });
            }
        });
    }
    return {};
}

void CaptureImpl::writeRecording() {
    while (wav) {
        const size_t frames = recordRing.read(scratch.data(), static_cast<size_t>(std::min<uint64_t>(kChunkFrames, recordLeft)));
        if (frames == 0) {
            return;
        }
        recordLeft -= frames;
        const auto written = wav->write(std::span(scratch).first(frames * desc.channels));
        if (!written) {
            // Not the message of the writer: it names the path, which is in the log once, at Info.
            ENG_LOG_WARN("recording: {}; the recording ends",
                         wav->full() ? "the file is full (a WAV file ends below 4 GiB)" : "cannot write");
        }
        if (!written || recordLeft == 0) {
            closeRecording();
        }
    }
}

void CaptureImpl::closeRecording() {
    recordOn.store(false, std::memory_order_release);
    recorded = wav->close();
    if (*recorded) {
        (*recorded)->overruns = recordOverruns.load(std::memory_order_relaxed);
    }
    wav.reset();
}

void CaptureImpl::finishRecording() {
#if ENG_AUDIO_VOICE
    processVoice();
#endif
    {
        const std::lock_guard lock(recordMutex);
        recordOn.store(false, std::memory_order_release);
        writeRecording();
        if (wav) {
            closeRecording();
        }
    }
    recordWake.notify_all();
}

// ----------------------------------------------------------------------------------------------- monitor

void CaptureImpl::releaseMonitors() {
    // `feed` says that it runs before it takes the pointer, and all of that is in one order: a feed that is seen idle here takes
    // the new pointer when it starts again.
    if (!oldMonitors.empty() && !feeding.load()) {
        oldMonitors.clear(); // the voice keeps its own reference
    }
}

void CaptureImpl::stopMonitor() {
    if (!monitor) {
        return;
    }
    monitorTarget.store(nullptr);
    monitor->end();
    audio.stop(monitorVoice, kMonitorFade);
    oldMonitors.push_back(std::move(monitor));
    monitorVoice = {};
    releaseMonitors();
}

// ------------------------------------------------------------------------------------------------- hooks

Result<void> captureCreate(Audio::Impl&) {
    return {}; // captureState is made by openCapture
}

void captureUpdate(Audio::Impl& impl, double) {
    if (CaptureImpl* c = impl.captureState.get()) {
#if ENG_AUDIO_MIC_CVARS
        if (const MicProcessing before = std::exchange(c->seen, impl.cvars.mic); before != impl.cvars.mic) {
            MicProcessing now = c->wanted;
            for (bool MicProcessing::* step : {&MicProcessing::echoCancellation, &MicProcessing::noiseSuppression, &MicProcessing::autoGain}) {
                now.*step = before.*step != c->seen.*step ? c->seen.*step : now.*step;
            }
            (void)c->setProcessing(now); // a capture that has failed stays as it is
        }
#endif
        c->releaseMonitors();
#if ENG_AUDIO_VOICE
        if (!c->voiceThread.threaded()) {
            c->processVoice();
        }
#endif
        if (!c->writer.threaded()) {
            const std::lock_guard lock(c->recordMutex);
            c->writeRecording();
        }
    }
}

void captureEvent(Audio::Impl& impl, const BackendEvent& event) {
    CaptureImpl* c = impl.captureState.get();
    switch (event.type) {
    case BackendEvent::Type::Permission:
        impl.event({.type = EventType::MicPermissionChanged});
        if (c) { // withdrawn while the microphone is open; not every system ends the signal by itself
            const MicPermission now = impl.backend->microphonePermission();
            if (now == MicPermission::Denied || now == MicPermission::Restricted) {
                c->fail(CaptureFailure::PermissionDenied, {});
            }
        }
        break;
    case BackendEvent::Type::CaptureStarted:
        if (c && c->state != CaptureState::Failed) {
            c->processing = event.text.empty() ? "none" : event.text;
#if ENG_AUDIO_VOICE
            if (c->voice) {
                c->processing = c->voice->processor->applied();
            }
#endif
            if (c->state == CaptureState::Opening) {
                c->state = CaptureState::Running;
                impl.event({.type = EventType::CaptureStarted, .capture = c->id});
            }
        }
        break;
    case BackendEvent::Type::CaptureFailed:
        if (c) {
            c->fail(event.failure, event.text);
        }
        break;
    case BackendEvent::Type::CaptureStopped:
        if (c) {
            c->fail(event.failure == CaptureFailure::None ? CaptureFailure::DeviceLost : event.failure, event.text);
        }
        break;
    case BackendEvent::Type::Interrupted: // iOS. The output goes on by itself afterwards, a microphone only when the host opens it
        if (c) {
            c->fail(CaptureFailure::DeviceLost, {});
        }
        break;
    default: break;
    }
}

// ------------------------------------------------------------------------------------------------- Audio

MicPermission Audio::microphonePermission() const {
    return impl_->backend ? impl_->backend->microphonePermission() : MicPermission::NotRequired;
}

void Audio::requestMicrophone() {
    if (impl_->backend) {
        impl_->backend->requestMicrophone();
    }
}

Result<Capture*> Audio::openCapture(const CaptureDesc& desc) {
    if (impl_->captureState) { // one that failed too: the host still has its pointer
        return usage("already open");
    }
    if (desc.sampleRate < 8000 || desc.sampleRate > 192000) {
        return usage("sampleRate must be 8000 to 192000");
    }
    if (desc.channels != 1 && desc.channels != 2) {
        return usage("channels must be 1 or 2");
    }
    if (!(desc.ringSeconds > 0 && desc.ringSeconds <= 60)) {
        return usage("ringSeconds must be above 0 and at most 60");
    }
    IBackend* backend = impl_->backend.get();
    if (!backend) { // Output::Offline
        return refused(CaptureFailure::NoDevice);
    }
    switch (backend->microphonePermission()) {
    case MicPermission::Denied:
    case MicPermission::Restricted: return refused(CaptureFailure::PermissionDenied);
    case MicPermission::NotAsked: return refused(CaptureFailure::NotAsked);
    case MicPermission::UsageDescriptionMissing: return refused(CaptureFailure::UsageDescriptionMissing); // macOS would end the program
    case MicPermission::Unknown: // the attempt tells
    case MicPermission::NotRequired:
    case MicPermission::Granted: break;
    }
    CaptureRequest request{desc, &CaptureImpl::feed, nullptr};
    request.desc.device = chosenDevice(*backend, desc.device);
#if ENG_AUDIO_MIC_CVARS
    const MicProcessing cvars = readCVars().mic; // as they are now, as au.InputDevice
    request.desc.echoCancellation |= cvars.echoCancellation;
    request.desc.noiseSuppression |= cvars.noiseSuppression;
    request.desc.autoGain |= cvars.autoGain;
#endif
    impl_->captureState = makeOpaque<CaptureImpl>(*this, *impl_, request.desc, nextId());
#if ENG_AUDIO_MIC_CVARS
    impl_->captureState->seen = cvars;
#endif
    request.user = impl_->captureState.get();
    if (auto opened = backend->openCapture(request); !opened) {
        impl_->captureState.reset();
        return std::unexpected(std::move(opened.error()));
    }
#if ENG_AUDIO_VOICE
    impl_->captureState->startVoice();
#endif
    return &impl_->captureState->capture;
}

void Audio::closeCapture(Capture* capture) {
    CaptureImpl* c = impl_->captureState.get();
    if (!c || capture != &c->capture) {
        return;
    }
    impl_->backend->closeCapture();
    c->stopMonitor();
    impl_->captureState.reset(); // ends the recording
}

// ----------------------------------------------------------------------------------------------- Capture

uint32_t Capture::id() const {
    return impl_->id;
}
CaptureState Capture::state() const {
    return impl_->state;
}
CaptureFailure Capture::failure() const {
    return impl_->failure;
}
std::string Capture::message() const {
    return impl_->message;
}
size_t Capture::available() const {
    return impl_->hostRing.available();
}
size_t Capture::read(std::span<float> interleaved) {
    return impl_->hostRing.read(interleaved.data(), interleaved.size() / impl_->desc.channels);
}
Level Capture::level() const {
    return impl_->state == CaptureState::Failed ? Level{} : impl_->meter.level();
}
uint64_t Capture::overruns() const {
    return impl_->hostOverruns.load(std::memory_order_relaxed);
}
std::string Capture::appliedProcessing() const {
    return impl_->processing;
}

Result<void> Capture::setProcessing(const MicProcessing& now) {
    return impl_->setProcessing(now);
}

Result<void> Capture::startRecording(const RecordDesc& desc) {
    return impl_->startRecording(desc);
}

Result<RecordInfo> Capture::stopRecording() {
    impl_->finishRecording();
    const std::lock_guard lock(impl_->recordMutex);
    if (!impl_->recorded) {
        return usage("not recording");
    }
    return *std::exchange(impl_->recorded, std::nullopt);
}

Result<void> Capture::setMonitor(BusHandle bus, float volume) {
    CaptureImpl& c = *impl_;
    if (c.state == CaptureState::Failed) {
        return std::unexpected(Error{3, c.message});
    }
    if (!(volume >= 0 && volume <= kMaxVolume)) {
        return usage("the volume of the monitor must be 0 to 16");
    }
    if (c.monitor && c.monitorBus == bus && busSlot(c.owner, bus) && c.audio.setVolume(c.monitorVoice, volume)) {
        return {};
    }
    // Room for two periods of the output, which takes a whole period at once.
    const float target = std::max(kMonitorMs, 2 * std::min(c.owner.desc.bufferMs, 500.0f));
    auto stream = std::make_shared<rt::MonitorStream>(rt::MonitorStream::Desc{
        .channels = c.desc.channels, .sampleRate = c.desc.sampleRate, .targetMs = target, .counters = &c.owner.counters});
    VoiceSource source;
    source.stream = stream.get();
    source.channels = c.desc.channels;
    source.sampleRate = c.desc.sampleRate;
    source.owner = stream;
    const auto voice = playSource(c.owner, std::move(source), {.bus = bus, .volume = volume, .priority = 255});
    if (!voice) {
        return std::unexpected(voice.error());
    }
    c.stopMonitor();
    c.monitor = std::move(stream);
    c.monitorVoice = *voice;
    c.monitorBus = bus;
    c.monitorTarget.store(c.monitor.get());
    if (!std::exchange(c.warned, true)) {
        ENG_LOG_WARN("microphone: live monitoring is on; with loudspeakers it can howl (feedback), use headphones");
    }
    return {};
}

void Capture::stopMonitor() {
    impl_->stopMonitor();
}

} // namespace eng::audio
