// The interfaces that plan F17 Task 1 freezes: descriptions, clocks, cvars, the way of commands and events, the worker, sounds.
#include <doctest/doctest.h>

#include "FakeBackend.h"

#include "audio/rt/Guard.h"
#include "audio/third_party/Miniaudio.h"
#include "core/CVar.h"

#include <engine/audio/SceneAudio.h>
#include <engine/audio/Version.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <thread>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.contract");

TEST_CASE("offline output is silent, and the clock counts rendered frames") {
    auto a = Audio::create({.output = Output::Offline});
    REQUIRE(a);
    std::vector<float> out(2 * 1000, 7.0f);
    REQUIRE((*a)->render(out));
    CHECK(std::ranges::all_of(out, [](float v) { return v == 0.0f; }));
    CHECK((*a)->clock() == 1000);
    CHECK((*a)->state() == DeviceState::Offline);
    REQUIRE((*a)->render({}));
    CHECK((*a)->clock() == 1000);
    CHECK(testAllocationsInCallback() == 0);
}

TEST_CASE("null clock keeps the fraction") { // 3 x 1/90 s = 1600 frames, not 1599
    auto a = Audio::create({.output = Output::Null});
    REQUIRE(a);
    for (int i = 0; i < 3; ++i) {
        (*a)->update(1.0 / 90.0);
    }
    CHECK((*a)->clock() == 1600);
    for (int i = 0; i < 9000; ++i) {
        (*a)->update(1.0 / 90.0);
    }
    CHECK((*a)->clock() == 1600 + 100 * 48000);
    CHECK((*a)->state() == DeviceState::Running);
}

TEST_CASE("null clock ignores a time that is none") {
    auto a = Audio::create({.output = Output::Null});
    REQUIRE(a);
    for (double bad : {-1.0, 0.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        (*a)->update(bad);
    }
    CHECK((*a)->clock() == 0);
}

TEST_CASE("bad descriptions are usage errors") {
    CHECK(Audio::create({.output = Output::Offline, .channels = 3}).error().exitCode == 2);
    CHECK(Audio::create({.output = Output::Offline, .sampleRate = 7999}).error().exitCode == 2);
    CHECK(Audio::create({.output = Output::Offline, .sampleRate = 192001}).error().exitCode == 2);
    CHECK(Audio::create({.output = Output::Offline, .bufferMs = 0}).error().exitCode == 2);
    CHECK(Audio::create({.output = Output::Offline, .voicePool = 0}).error().exitCode == 2);
    CHECK(Audio::create({.output = Output::Offline, .virtualVoices = 0}).error().exitCode == 2);
    CHECK(Audio::create({.channels = 3}).error().exitCode == 2); // before a device is touched
    auto a = Audio::create({.output = Output::Null});
    std::vector<float> b(2);
    CHECK((*a)->render(b).error().message == "audio: render() needs Output::Offline");
    auto o = Audio::create({.output = Output::Offline, .sampleRate = 8000, .channels = 6, .virtualVoices = 4});
    REQUIRE(o);
    std::vector<float> seven(7);
    CHECK((*o)->render(seven).error().exitCode == 2);
    CHECK((*o)->clock() == 0);
    CHECK((*o)->channels() == 6);
    CHECK((*o)->sampleRate() == 8000);
}

TEST_CASE("test programs hold no hardware backend") {
#ifdef __EMSCRIPTEN__ // the backend of the browser is there, but this program runs in Node, which has neither sound nor microphone
    auto backend = createSystemBackend({});
    REQUIRE(backend);
    const auto opened = (*backend)->openOutput({.device = {}, .sampleRate = 48000, .channels = 2, .bufferMs = 20, .fn = nullptr, .user = nullptr});
    REQUIRE_FALSE(opened);
    CHECK(opened.error().exitCode == 3);
    CHECK(opened.error().message == "audio: this program does not run in a browser with Web Audio");
    CHECK((*backend)->devices(DeviceKind::Output).empty());
    CHECK((*backend)->devices(DeviceKind::Input).empty());
#else
    CHECK(ma_is_backend_enabled(ma_backend_null) == MA_TRUE);
    for (ma_backend b : {ma_backend_wasapi, ma_backend_dsound, ma_backend_winmm, ma_backend_coreaudio, ma_backend_pulseaudio,
                         ma_backend_alsa, ma_backend_aaudio, ma_backend_opensl}) {
        CHECK(ma_is_backend_enabled(b) == MA_FALSE);
    }
#endif
}

TEST_CASE("version") {
    CHECK(audio::versionString() == "0.12.0");
}

// ------------------------------------------------------------------------------------------------- cvars

TEST_CASE("cvars: the table of plan F17 Task 8") {
    registerCVars();
    registerCVars(); // no second registration, so no warning
    CHECK(testLog().empty());
    CHECK(readCVars() == CvarValues{});

    struct Row {
        const char* name;
        CVarValue value;
        const char *low, *high; // clamped to `lowest` / `highest`
        CVarValue lowest, highest;
    };
    const auto same = [](float f) { return CVarValue{f}; };
    const std::vector<Row> rows{
        {"au.Enable", true, nullptr, nullptr, {}, {}},
        {"au.MasterVolume", 1.0f, "-1", "9", same(0), same(4)},
        {"au.Mute", false, nullptr, nullptr, {}, {}},
        {"au.MaxVoices", 64, "0", "257", 1, 256},
        {"au.Limiter", true, nullptr, nullptr, {}, {}},
        {"au.DopplerFactor", 1.0f, "-1", "11", same(0), same(10)},
        {"au.SpeedOfSound", 343.0f, "0", "20000", same(1), same(10000)},
        {"au.DevicePollSeconds", 1.0f, "-1", "61", same(0), same(60)},
        {"au.OutputDevice", std::string(), nullptr, nullptr, {}, {}},
        {"au.InputDevice", std::string(), nullptr, nullptr, {}, {}},
        {"au.SampleRate", 48000, "7999", "192001", 8000, 192000},
        {"au.Channels", 2, "0", "9", 1, 8},
        {"au.BufferMs", 20.0f, nullptr, nullptr, {}, {}},
        {"au.Stream.BufferMs", 500.0f, "49", "5001", same(50), same(5000)},
        {"au.Asset.MaxDecodedMB", 512, "0", "4097", 1, 4096},
#if ENG_AUDIO_HRTF
        {"au.Hrtf.Enable", false, nullptr, nullptr, {}, {}},
        {"au.Hrtf.MaxVoices", 16, "0", "257", 1, 256},
#endif
#if ENG_AUDIO_MIC_CVARS
        {"au.Mic.EchoCancellation", false, nullptr, nullptr, {}, {}},
        {"au.Mic.NoiseSuppression", false, nullptr, nullptr, {}, {}},
        {"au.Mic.AutoGain", false, nullptr, nullptr, {}, {}},
#endif
    };
    CVarRegistry& registry = CVarRegistry::get();
    size_t registered = 0;
    registry.forEach([&](const CVar& c) { registered += c.name().starts_with("au."); });
    CHECK(registered == rows.size());
    for (const Row& row : rows) {
        CAPTURE(row.name);
        const CVar* c = registry.find(row.name);
        REQUIRE(c);
        CHECK(c->defaultValue() == row.value);
        CHECK(c->flags() == CVarFlags::None); // no RequiresRestart: that flag belongs to Renderer::create
        CHECK_FALSE(c->help().empty());
        if (row.low) {
            CHECK(registry.set(row.name, row.low, CVarSource::Code));
            CHECK(c->value() == row.lowest);
            CHECK(registry.set(row.name, row.high, CVarSource::Code));
            CHECK(c->value() == row.highest);
        }
    }
}

TEST_CASE("cvars: a description, and the copy that update makes") {
    CVarRegistry& registry = CVarRegistry::get();
    registry.set("au.OutputDevice", "out-2", CVarSource::Code);
    registry.set("au.SampleRate", "44100", CVarSource::Code);
    registry.set("au.Channels", "6", CVarSource::Code);
    registry.set("au.BufferMs", "10", CVarSource::Code);
    const AudioDesc desc = descFromCVars();
    CHECK(desc.output == Output::System);
    CHECK(desc.outputDevice == "out-2");
    CHECK(desc.sampleRate == 44100);
    CHECK(desc.channels == 6);
    CHECK(desc.bufferMs == 10.0f);

    auto a = Audio::create({.output = Output::Null});
    REQUIRE(a);
    registry.set("au.MaxVoices", "7", CVarSource::Code);
    CHECK(implOf(**a).cvars.maxVoices == 64);
    (*a)->update(0);
    CHECK(implOf(**a).cvars.maxVoices == 7);
}

TEST_CASE("makeExact switches the limiter off, and the next case starts with the defaults") {
    SUBCASE("exact") {
        makeExact();
        CHECK_FALSE(readCVars().limiter);
        auto a = Audio::create({.output = Output::Offline});
        CHECK((*a)->outputLatencyFrames() == 0);
    }
    SUBCASE("next") { CHECK(readCVars().limiter); }
}

// ---------------------------------------------------------------------------------- commands and events

namespace {
rt::Command numbered(uint32_t i) {
    return rt::cmd::DestroyBus{i};
}
uint32_t numberOf(const rt::Command& c) {
    return std::get<rt::cmd::DestroyBus>(c).bus;
}
} // namespace

TEST_CASE("commands: what does not fit waits, none is lost or reordered, a flush is one group") {
    using Queue = rt::Spsc<rt::Command, rt::kCommandCapacity>;
    const auto queue = std::make_unique<Queue>();
    std::vector<size_t> groups;
    const auto submit = [&](std::span<const rt::Command> group) {
        if (!queue->pushAll(group)) {
            return false;
        }
        groups.push_back(group.size());
        return true;
    };
    CommandBuffer buffer;
    uint32_t sent = 0;
    const auto send = [&](uint32_t count) {
        for (uint32_t i = 0; i < count; ++i) {
            buffer.send(numbered(sent++));
        }
        buffer.flush(submit);
    };
    uint32_t received = 0, wrong = 0;
    const auto receive = [&](uint32_t count) {
        rt::Command c;
        for (uint32_t i = 0; i < count && queue->pop(c); ++i) {
            wrong += numberOf(c) != received++;
        }
    };

    buffer.flush(submit); // nothing
    CHECK(groups.empty());
    send(3000);
    send(2000); // does not fit, not even a part of it
    CHECK(queue->size() == 3000);
    CHECK(buffer.waiting() == 2000);
    send(10); // would fit, but waits for its turn
    CHECK(queue->size() == 3000);
    CHECK(buffer.waiting() == 2010);
    receive(3000);
    send(0);
    CHECK(queue->size() == 2010);
    CHECK(buffer.waiting() == 0);
    receive(4096);
    send(10000); // more than the queue can ever hold: split
    CHECK(buffer.waiting() == 10000 - 4096);
    receive(4096);
    send(0);
    receive(4096);
    send(0);
    receive(4096);
    CHECK(buffer.waiting() == 0);
    CHECK(received == sent);
    CHECK(wrong == 0);
    CHECK(groups == std::vector<size_t>{3000, 2000, 10, 4096, 4096, 10000 - 2 * 4096});
}

TEST_CASE("the seam: update polls the backend, the backend pulls the output, no microphone is opened") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    CHECK(fake->outputOpens == 1);
    REQUIRE(fake->output);
    CHECK(fake->output->sampleRate == 48000);
    CHECK(fake->output->channels == 2);
    CHECK(fake->output->bufferMs == 20.0f);
    CHECK(audio->state() == DeviceState::Running);
    const std::vector<float> out = fake->pull(300);
    CHECK(out == std::vector<float>(600, 0.0f));
    audio->update(1.0); // time does not move a device's clock
    CHECK(audio->clock() == 300);

    CHECK(audio->devices(DeviceKind::Output).size() == 2);
    REQUIRE(audio->devices(DeviceKind::Input).size() == 1);
    CHECK(audio->devices(DeviceKind::Input)[0].id == "mic-1");
    CHECK(audio->microphonePermission() == MicPermission::Granted);
    audio->requestMicrophone();
    audio->update(0.1);
    CHECK(fake->permissionRequests == 1);
    CHECK(fake->captureOpens == 0);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
}

TEST_CASE("the named output device reaches the backend") {
    auto [audio, fake] = make({.desc = {.outputDevice = "out-2", .sampleRate = 44100, .channels = 1}});
    REQUIRE(audio);
    REQUIRE(fake->output);
    CHECK(fake->output->device == "out-2");
    CHECK(fake->output->sampleRate == 44100);
    CHECK(fake->pull(10).size() == 10);
}

TEST_CASE("the fake device: script and observation") { // Tasks 6 and 7 build on it
    FakeBackend fake;
    fake.list = fakeDevices();
    std::vector<BackendEvent> events;
    const auto poll = [&] {
        events.clear();
        fake.poll(0, events);
        return events.size();
    };
    struct Heard {
        std::vector<float> samples;
    } heard;
    const CaptureRequest request{{.device = "mic-1", .channels = 2},
                                 [](void* user, const float* in, uint32_t frames) noexcept {
                                     auto& h = *static_cast<Heard*>(user);
                                     h.samples.insert(h.samples.end(), in, in + 2 * frames);
                                 },
                                 &heard};
    fake.nextOpenFails = CaptureFailure::PermissionDenied;
    REQUIRE(fake.openCapture(request));
    REQUIRE(poll() == 1);
    CHECK(events[0].type == BackendEvent::Type::CaptureFailed);
    CHECK(events[0].failure == CaptureFailure::PermissionDenied);
    fake.feed(std::vector<float>{1, 2}); // nobody listens
    REQUIRE(fake.openCapture(request));
    REQUIRE(poll() == 1);
    CHECK(events[0].type == BackendEvent::Type::CaptureStarted);
    CHECK(fake.capture->desc.device == "mic-1");
    fake.feed(std::vector<float>{1, 2, 3, 4});
    CHECK(heard.samples == std::vector<float>{1, 2, 3, 4});
    fake.loseCapture();
    fake.loseCapture(); // gone already
    REQUIRE(poll() == 1);
    CHECK(events[0].type == BackendEvent::Type::CaptureStopped);
    CHECK(events[0].failure == CaptureFailure::DeviceLost);
    REQUIRE(fake.openCapture(request));
    fake.failCapture(CaptureFailure::PermissionDenied);
    REQUIRE(poll() == 2);
    CHECK(events[1].failure == CaptureFailure::PermissionDenied);
    CHECK(fake.captureOpens == 3);

    fake.answerRequests = false;
    fake.permission = MicPermission::NotAsked;
    fake.requestMicrophone();
    CHECK(poll() == 0);
    CHECK(fake.microphonePermission() == MicPermission::NotAsked);
    fake.changeList({});
    REQUIRE(poll() == 1);
    CHECK(events[0].type == BackendEvent::Type::ListChanged);
    CHECK(fake.openOutput({}).error().exitCode == 3);
}

TEST_CASE("destroying closes the devices, also while a job runs") {
    std::atomic<bool> ended{false};
    std::unique_ptr<FakeBackend> backend = std::make_unique<FakeBackend>();
    backend->list = fakeDevices();
    static std::atomic<int> closes;
    closes = 0;
    struct Watch final : IBackend { // tells its end
        std::unique_ptr<FakeBackend> fake;
        explicit Watch(std::unique_ptr<FakeBackend> f) : fake(std::move(f)) {}
        std::vector<DeviceInfo> devices(DeviceKind k) override { return fake->devices(k); }
        Result<void> openOutput(const OutputRequest& r) override { return fake->openOutput(r); }
        void closeOutput() override {
            fake->closeOutput();
            closes += fake->outputCloses;
        }
        Result<void> openCapture(const CaptureRequest& r) override { return fake->openCapture(r); }
        void closeCapture() override { fake->closeCapture(); }
        MicPermission microphonePermission() override { return fake->microphonePermission(); }
        void requestMicrophone() override { fake->requestMicrophone(); }
        void suspend() override { fake->suspend(); }
        void resume() override { fake->resume(); }
        void poll(double s, std::vector<BackendEvent>& e) override { fake->poll(s, e); }
    };
    auto audio = createWithBackend({}, std::make_unique<Watch>(std::move(backend)), true);
    REQUIRE(audio);
    CHECK(implOf(**audio).worker->threaded() == kThreads);
    implOf(**audio).worker->post([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        ended = true;
    });
    implOf(**audio).worker->drain();
    CHECK(ended);
    audio->reset();
    CHECK(closes == 1);
}

TEST_CASE("suspend stops the clock, and commands do not pile up meanwhile") {
    SUBCASE("null") {
        auto a = Audio::create({.output = Output::Null});
        REQUIRE(a);
        (*a)->update(0.5);
        (*a)->suspend();
        (*a)->suspend(); // no effect
        CHECK((*a)->state() == DeviceState::Suspended);
        (*a)->update(0.5);
        CHECK((*a)->clock() == 24000);
        (*a)->resume();
        (*a)->update(0.5);
        CHECK((*a)->clock() == 48000);
        CHECK(countEvents((*a)->takeEvents(), EventType::StateChanged) == 2);
        CHECK((*a)->takeEvents().empty());
    }
    SUBCASE("device") {
        auto [audio, fake] = make();
        REQUIRE(audio);
        audio->suspend();
        CHECK(fake->suspended);
        for (uint32_t i = 0; i < 20000; ++i) {
            implOf(*audio).send(rt::cmd::SetListener{});
        }
        audio->update(0.1);
        CHECK(implOf(*audio).commands.waiting() == 0);
        CHECK(audio->clock() == 0);
        audio->resume();
        CHECK(fake->pull(100).size() == 200);
    }
    SUBCASE("offline: no effect") {
        auto a = Audio::create({.output = Output::Offline});
        (*a)->suspend();
        CHECK((*a)->state() == DeviceState::Offline);
        CHECK(renderFrames(**a, 10).size() == 20);
        CHECK((*a)->clock() == 10);
    }
}

TEST_CASE("events nobody takes are counted, not kept for ever") {
    auto a = Audio::create({.output = Output::Null});
    REQUIRE(a);
    for (int i = 0; i < 5000; ++i) {
        implOf(**a).event({.type = EventType::VoiceEnded});
    }
    CHECK((*a)->stats().droppedEvents == 5000 - 4096);
    (*a)->update(0.1);
    CHECK(testLogCount("904 dropped events") == 1);
    (*a)->update(0.1);
    CHECK(testLogCount("dropped events") == 1); // once
    CHECK((*a)->takeEvents().size() == 4096);
}

// ------------------------------------------------------------------------------------------------ worker

TEST_CASE("worker: jobs keep their order, drain waits, an exception is logged") {
    for (bool threaded : {true, false}) {
        CAPTURE(threaded);
        Worker worker(threaded);
        std::vector<int> order; // written by one job at a time, read after drain
        const auto caller = std::this_thread::get_id();
        bool onCaller = false;
        for (int i = 0; i < 100; ++i) {
            worker.post([&, i] {
                order.push_back(i);
                onCaller = std::this_thread::get_id() == caller;
                if (i == 50) {
                    throw std::runtime_error("job 50");
                }
                if (i == 99) {
                    worker.post([&] { order.push_back(100); });
                }
            });
        }
        worker.drain();
        REQUIRE(order.size() == 101);
        CHECK(std::ranges::is_sorted(order));
        CHECK(onCaller == !worker.threaded());
        CHECK(testLogCount("job 50") == (threaded ? 1 : 2));
    }
}

TEST_CASE("worker without a thread: a budget, but always one job") {
    Worker worker(false);
    int done = 0;
    for (int i = 0; i < 3; ++i) {
        worker.post([&] { ++done; });
    }
    CHECK(done == 0);
    worker.runPending(0);
    CHECK(done == 1);
    worker.runPending(1000);
    CHECK(done == 3);
    auto a = Audio::create({.output = Output::Null});
    CHECK_FALSE(implOf(**a).worker->threaded()); // Null and Offline are repeatable
    implOf(**a).worker->post([&] { ++done; });
    (*a)->update(0);
    CHECK(done == 4);
}

TEST_CASE("worker: destroying drops the waiting jobs") {
    for (bool threaded : {true, false}) {
        int done = 0;
        {
            Worker worker(threaded);
            for (int i = 0; i < 1000; ++i) {
                worker.post([&] {
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    ++done;
                });
            }
        }
        CHECK(done < 1000);
    }
}

// ------------------------------------------------------------------------------------------ sounds, handles

TEST_CASE("sounds: the table, and samples that live as long as a voice needs them") {
    auto a = Audio::create({.output = Output::Offline});
    REQUIRE(a);
    Audio::Impl& impl = implOf(**a);
    const SoundHandle first = makePcm(**a, {0.25f, 0.5f, -0.75f, 1.0f}, 2, 44100);
    const SoundHandle second = makePcm(**a, {});
    CHECK(first);
    CHECK(second);
    CHECK(first != second);
    const auto info = (*a)->soundInfo(first);
    REQUIRE(info);
    CHECK(info->frames == 2);
    CHECK(info->channels == 2);
    CHECK(info->sampleRate == 44100);

    auto source = openVoiceSource(impl, first, {});
    REQUIRE(source);
    CHECK(source->stream == nullptr);
    CHECK(source->frames == 2);
    (*a)->releaseSound(first);
    CHECK_FALSE((*a)->soundInfo(first));
    CHECK(source->memory.samples[2] == -0.75f); // the owner in `source` keeps it
    CHECK(openVoiceSource(impl, first, {}).error().exitCode == 2);
    CHECK((*a)->play(first).error().message == "audio: unknown sound");
    CHECK(makePcm(**a, {}) != first); // an id is not used again
    CHECK((*a)->writePcm(second, std::vector<float>(4)) == 0); // not a stream
}

TEST_CASE("sounds: a stream has its own way to open, write and end") { // for Task 3
    auto a = Audio::create({.output = Output::Offline});
    struct Silence final : rt::ISourceStream {
        uint32_t read(float*, uint32_t) noexcept override { return 0; }
        bool finished() const noexcept override { return true; }
    };
    int opened = 0, released = 0;
    SoundEntry entry;
    entry.info = {.channels = 1, .sampleRate = 48000, .streamed = true, .format = "pcm"};
    entry.open = [&](const PlayDesc& desc) -> Result<VoiceSource> {
        opened += static_cast<int>(desc.startFrame);
        auto stream = std::make_shared<Silence>();
        VoiceSource source;
        source.stream = stream.get();
        source.channels = 1;
        source.sampleRate = 48000;
        source.owner = std::move(stream);
        return source;
    };
    entry.write = [](std::span<const float> s) { return s.size(); };
    entry.released = [&] { ++released; };
    const SoundHandle sound = implOf(**a).addSound(std::move(entry));
    const auto source = openVoiceSource(implOf(**a), sound, {.startFrame = 5});
    REQUIRE(source);
    CHECK(source->stream != nullptr);
    CHECK(opened == 5);
    CHECK((*a)->writePcm(sound, std::vector<float>(3)) == 3);
    (*a)->releaseSound(sound);
    CHECK(released == 1);
}

TEST_CASE("handles: null is false, a voice handle and its slot are one value") {
    CHECK_FALSE(SoundHandle{});
    CHECK_FALSE(VoiceHandle{});
    CHECK_FALSE(BusHandle{});
    CHECK_FALSE(EffectHandle{});
    const rt::VoiceId id{.slot = 1023, .generation = 7};
    CHECK(toHandle(id));
    CHECK(toVoiceId(toHandle(id)) == id);
    CHECK(toHandle({.slot = 0, .generation = 1})); // slot 0 is not the null handle
}

TEST_CASE("unknown handles: false, empty or no effect") {
    auto created = Audio::create({.output = Output::Offline});
    REQUIRE(created);
    Audio& a = **created;
    const VoiceHandle voice{(uint64_t{9} << 32) | 3};
    const BusHandle bus{77};
    const EffectHandle effect{5};
    CHECK_FALSE(a.setPaused(voice, true));
    CHECK_FALSE(a.setVolume(voice, 1));
    CHECK_FALSE(a.setPitch(voice, 1));
    CHECK_FALSE(a.setPan(voice, 0));
    CHECK_FALSE(a.fadeTo(voice, 0, 1));
    CHECK_FALSE(a.seek(voice, 0));
    CHECK_FALSE(a.position(voice));
    CHECK_FALSE(a.setSpatial(voice, {}));
    CHECK(a.voiceState(voice) == VoiceState::Unknown);
    a.stop(voice);
    CHECK_FALSE(a.setBusVolume(bus, 1));
    CHECK_FALSE(a.setBusMuted(bus, true));
    CHECK_FALSE(a.setSend(bus, {}, 1));
    CHECK_FALSE(a.setDuck(bus, DuckDesc{}));
    CHECK(a.busLevel(bus).peak == 0.0f);
    a.destroyBus(bus);
    CHECK_FALSE(busSlot(implOf(a), bus));
    CHECK(busSlot(implOf(a), {}) == 0u); // null = the master
    CHECK_FALSE(a.setEffect(effect, LimiterDesc{}));
    a.removeEffect(effect);
    CHECK_FALSE(a.soundInfo({99}));
    CHECK(a.writePcm({99}, std::vector<float>(2)) == 0);
    a.releaseSound({99});
    a.closeCapture(nullptr);
    CHECK(a.stats().realVoices == 0);
    CHECK(renderFrames(a, 256) == std::vector<float>(512, 0.0f));
}

TEST_SUITE_END();
