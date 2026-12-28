#include <engine/audio/Audio.h>
#include <engine/audio/Version.h>

#include "audio/Impl.h"
#include "audio/rt/fx/Dynamics.h"
#include "core/Log.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>

#define ENG_AUDIO_STRING2(x) #x
#define ENG_AUDIO_STRING(x) ENG_AUDIO_STRING2(x)

namespace eng::audio {
namespace {

constexpr size_t kMaxEvents = 4096;     // a host that never calls takeEvents must not fill the memory
constexpr double kWorkerBudgetMs = 2.0; // of one update, when there is no worker thread

std::optional<std::string> descError(const AudioDesc& d) {
    if (d.channels != 1 && d.channels != 2 && d.channels != 6 && d.channels != 8) {
        return std::format("audio: channels must be 1, 2, 6 or 8, not {}", d.channels);
    }
    if (d.sampleRate < 8000 || d.sampleRate > 192000) {
        return std::format("audio: sampleRate must be 8000 to 192000, not {}", d.sampleRate);
    }
    if (!std::isfinite(d.bufferMs) || d.bufferMs <= 0) {
        return "audio: bufferMs must be above 0";
    }
    if (d.voicePool < 1 || d.voicePool > 65536 || d.virtualVoices < 1 || d.virtualVoices > 65536) {
        return "audio: voicePool and virtualVoices must be 1 to 65536";
    }
    return std::nullopt;
}

void logCounters(Audio::Impl& impl, double seconds) {
    impl.logWait -= seconds;
    if (impl.logWait > 0) {
        return;
    }
    const uint64_t underruns = impl.counters.underruns.load() + (impl.backend ? impl.backend->underruns() : 0);
    const uint64_t starved = impl.counters.streamStarved.load();
    const uint64_t bad = impl.counters.badSamples.load();
    if (underruns == impl.loggedUnderruns && starved == impl.loggedStarved && bad == impl.loggedBadSamples &&
        impl.droppedEvents == impl.loggedDropped) {
        return;
    }
    ENG_LOG_WARN("audio: since the last line: {} output gaps, {} starved stream blocks, {} bad samples, {} dropped events",
                 underruns - impl.loggedUnderruns, starved - impl.loggedStarved, bad - impl.loggedBadSamples,
                 impl.droppedEvents - impl.loggedDropped);
    impl.loggedUnderruns = underruns;
    impl.loggedStarved = starved;
    impl.loggedBadSamples = bad;
    impl.loggedDropped = impl.droppedEvents;
    impl.logWait = 1.0;
}

} // namespace

std::string_view versionString() {
    return ENG_AUDIO_STRING(ENG_AUDIO_VERSION_MAJOR) "." ENG_AUDIO_STRING(ENG_AUDIO_VERSION_MINOR) "." ENG_AUDIO_STRING(
        ENG_AUDIO_VERSION_PATCH);
}

// ----------------------------------------------------------------------------------------- CommandBuffer

void CommandBuffer::flush(const Submit& submit) {
    if (full_.empty() && group_.size() <= rt::kCommandCapacity) { // the normal case keeps the memory of group_
        if (!group_.empty() && submit(group_)) {
            group_.clear();
        }
        if (group_.empty()) {
            return;
        }
    }
    for (size_t i = 0; i < group_.size(); i += rt::kCommandCapacity) {
        const auto first = group_.begin() + static_cast<ptrdiff_t>(i);
        const size_t count = std::min<size_t>(rt::kCommandCapacity, group_.size() - i);
        full_.emplace_back(first, first + static_cast<ptrdiff_t>(count));
    }
    group_.clear();
    while (!full_.empty() && submit(full_.front())) {
        full_.pop_front();
    }
}

size_t CommandBuffer::waiting() const {
    size_t n = group_.size();
    for (const auto& g : full_) {
        n += g.size();
    }
    return n;
}

// -------------------------------------------------------------------------------------------------- Impl

Audio::Impl::Impl(const AudioDesc& d, std::unique_ptr<IBackend> b, bool threadedWorker)
    : desc(d), synchronous(d.output != Output::System), cvars(readCVars()), backend(std::move(b)),
      worker(std::make_unique<Worker>(threadedWorker && !synchronous)) {
    renderer = std::make_unique<rt::Renderer>(rt::MixerDesc{.sampleRate = d.sampleRate,
                                                            .channels = d.channels,
                                                            .voicePool = std::min(d.voicePool, d.virtualVoices),
                                                            .virtualVoices = d.virtualVoices,
                                                            .counters = &counters});
}

Audio::Impl::~Impl() {
    if (backend) { // from here on no callback runs
        backend->closeCapture();
        backend->closeOutput();
    }
    worker.reset();
    captureState.reset();
    devicesState.reset();
    effectsState.reset();
    voicesState.reset();
    soundsState.reset();
    renderer.reset();
    backend.reset();
}

void Audio::Impl::flush() {
    commands.flush([this](std::span<const rt::Command> group) { return renderer->submit(group); });
}

void Audio::Impl::event(Event e) {
    if (events.size() < kMaxEvents) {
        events.push_back(std::move(e));
    } else {
        ++droppedEvents;
    }
}

SoundHandle Audio::Impl::addSound(SoundEntry entry) {
    const SoundHandle handle{++lastSound};
    sounds.emplace(handle.id, std::move(entry));
    return handle;
}

void renderOutput(void* user, float* out, uint32_t frames) noexcept {
    Audio::Impl& impl = *static_cast<Audio::Impl*>(user);
    if (!impl.synchronous) {
        impl.renderer->render(out, frames);
        return;
    }
    while (frames > 0) { // on the control side: feed the streams between the blocks, outside the CallbackScope
        impl.flush();
        soundsFill(impl);
        const uint32_t part = std::min(frames, rt::kBlockFrames);
        impl.renderer->render(out, part);
        out += size_t{part} * impl.desc.channels;
        frames -= part;
    }
}

// ------------------------------------------------------------------------------------------------- Audio

Result<std::unique_ptr<Audio>> createWithBackend(const AudioDesc& desc, std::unique_ptr<IBackend> backend, bool threadedWorker) {
    if (auto error = descError(desc)) {
        return std::unexpected(Error{2, std::move(*error)});
    }
    auto impl = std::make_unique<Audio::Impl>(desc, std::move(backend), threadedWorker);
    for (auto* create : {voicesCreate, soundsCreate, effectsCreate, captureCreate, devicesCreate}) {
        if (create == devicesCreate) {
            impl->flush(); // the first block already has the first commands
        }
        if (auto result = create(*impl); !result) {
            return std::unexpected(std::move(result.error()));
        }
    }
    return AudioAccess::make(std::move(impl));
}

Result<std::unique_ptr<Audio>> Audio::create(const AudioDesc& wanted) {
    if (auto error = descError(wanted)) { // before a device is touched
        return std::unexpected(Error{2, std::move(*error)});
    }
    AudioDesc desc = wanted;
    if (desc.output == Output::System && !readCVars().enable) { // au.Enable 0: the program runs on, silent and without a device
        desc.output = Output::Null;
    }
    std::unique_ptr<IBackend> backend;
    if (desc.output == Output::Null) {
        backend = createNullBackend(desc.sampleRate, desc.channels);
    } else if (desc.output == Output::System) {
        auto system = createSystemBackend(desc);
        if (!system) {
            return std::unexpected(std::move(system.error()));
        }
        backend = std::move(*system);
    }
    return createWithBackend(desc, std::move(backend));
}

Audio::Audio(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Audio::~Audio() = default;

void Audio::update(double seconds) {
    Impl& impl = *impl_;
    if (!std::isfinite(seconds) || seconds < 0) {
        seconds = 0;
    }
    impl.cvars = readCVars();
    voicesUpdate(impl, seconds);
    soundsUpdate(impl, seconds);
    captureUpdate(impl, seconds);
    devicesUpdate(impl, seconds);
    impl.flush();

    if (impl.backend) {
        std::vector<BackendEvent> backendEvents;
        impl.backend->poll(seconds, backendEvents);
        for (const BackendEvent& e : backendEvents) {
            devicesEvent(impl, e);
            captureEvent(impl, e);
        }
    }
    impl.worker->runPending(kWorkerBudgetMs);

    if (outputStopped(impl)) { // commands must not pile up while nobody pulls frames
        do {
            impl.flush();
            impl.renderer->applyCommands();
        } while (impl.commands.waiting() > 0);
    }
    rt::EngineEvent engineEvent;
    while (impl.renderer->popEvent(engineEvent)) {
        voicesEvent(impl, engineEvent);
        effectsEvent(impl, engineEvent);
    }
    impl.flush();
    logCounters(impl, seconds);
}

std::vector<Event> Audio::takeEvents() {
    return std::exchange(impl_->events, {});
}

Stats Audio::stats() const {
    Stats s;
    s.underruns = impl_->counters.underruns.load() + (impl_->backend ? impl_->backend->underruns() : 0);
    s.streamStarved = impl_->counters.streamStarved.load();
    s.droppedEvents = impl_->droppedEvents;
    s.renderMsPeak = static_cast<double>(impl_->counters.renderNsPeak.load()) * 1e-6;
    voicesStats(*impl_, s);
    return s;
}

uint64_t Audio::clock() const {
    return impl_->renderer->clock();
}
uint32_t Audio::sampleRate() const {
    return impl_->desc.sampleRate;
}
uint32_t Audio::channels() const {
    return impl_->desc.channels;
}
uint32_t Audio::outputLatencyFrames() const {
    return impl_->cvars.limiter ? rt::limiterDelayFrames(impl_->desc.sampleRate) : 0;
}

Result<void> Audio::render(std::span<float> interleaved) {
    if (impl_->desc.output != Output::Offline) {
        return std::unexpected(Error{2, "audio: render() needs Output::Offline"});
    }
    if (interleaved.size() % impl_->desc.channels != 0) {
        return std::unexpected(Error{2, "audio: render() needs whole frames"});
    }
    size_t frames = interleaved.size() / impl_->desc.channels;
    float* out = interleaved.data();
    while (frames > 0) {
        const auto part = static_cast<uint32_t>(std::min<size_t>(frames, 1u << 20));
        renderOutput(impl_.get(), out, part);
        out += size_t{part} * impl_->desc.channels;
        frames -= part;
    }
    return {};
}

} // namespace eng::audio
