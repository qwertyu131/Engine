// Device backend, hot plug, device loss (plan F17 Task 7). The policy runs against the fake backend. MaBackend runs on miniaudio's
// Null backend, the only one in this program: no test here can open a device of the machine.
#include <doctest/doctest.h>

#include "FakeBackend.h"

#include "audio/system/DevicePoll.h"
#ifndef __EMSCRIPTEN__ // the browser has a backend of its own: tests/web/audio
#include "audio/system/MaBackend.h"
#include "audio/system/Permission.h"
#include "audio/system/PermissionAndroid.h"
#endif
#include "core/CVar.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

namespace {

const DeviceInfo kOut1{"out-1", "Fake output 1", DeviceKind::Output, true};
const DeviceInfo kOut2{"out-2", "Fake output 2", DeviceKind::Output, false};
const DeviceInfo kOut3{"out-3", "Fake output 3", DeviceKind::Output, true};
const DeviceInfo kMic1{"mic-1", "Fake microphone 1", DeviceKind::Input, true};

void updates(Audio& audio, int count, double seconds = 1.0 / 60.0) {
    for (int i = 0; i < count; ++i) {
        audio.update(seconds);
    }
}

std::vector<std::string> textsOf(const std::vector<Event>& events, EventType type) {
    std::vector<std::string> out;
    for (const Event& e : events) {
        if (e.type == type) {
            out.push_back(e.text);
        }
    }
    return out;
}

using Texts = std::vector<std::string>;

void setCVar(const char* name, const char* value) {
    registerCVars();
    CVarRegistry::get().set(name, value, CVarSource::Code);
}

// Changes ENG_AUDIO_NO_HARDWARE and puts the old value back. Taking it away is safe here: this program holds no hardware backend
// (audio.contract, "test programs hold no hardware backend").
class BlockHardware {
public:
    explicit BlockHardware(const char* value) {
        if (const char* old = get()) {
            old_ = old;
        }
        put(value);
    }
    ~BlockHardware() { put(old_.c_str()); }
    BlockHardware(const BlockHardware&) = delete;
    BlockHardware& operator=(const BlockHardware&) = delete;

private:
    static constexpr const char* kName = "ENG_AUDIO_NO_HARDWARE";
#ifdef _MSC_VER
    static void put(const char* value) { _putenv_s(kName, value); } // "" removes it
#pragma warning(push)
#pragma warning(disable : 4996) // getenv: one thread here
    static const char* get() { return std::getenv(kName); }
#pragma warning(pop)
#else
    static void put(const char* value) { *value ? setenv(kName, value, 1) : unsetenv(kName); }
    static const char* get() { return std::getenv(kName); }
#endif
    std::string old_;
};

// miniaudio's Null device runs in real time.
[[maybe_unused]] bool waitFor(const std::function<bool()>& done, double seconds = 20) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (!done()) {
        if (std::chrono::steady_clock::now() > end) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

struct Pulled {
    std::atomic<uint64_t> frames{0};
    std::atomic<bool> forbidden{false}; // a call while this is set is an error
    std::atomic<uint64_t> wrongCalls{0};
    std::atomic<uint64_t> loudSamples{0}; // capture: samples that are not 0
};

[[maybe_unused]] OutputRequest outputInto(Pulled& pulled, std::string device = {}) {
    return {.device = std::move(device),
            .sampleRate = 48000,
            .channels = 2,
            .bufferMs = 5,
            .fn =
                [](void* user, float* out, uint32_t frames) noexcept {
                    auto& p = *static_cast<Pulled*>(user);
                    p.wrongCalls += p.forbidden.load();
                    std::memset(out, 0, sizeof(float) * 2 * frames);
                    p.frames += frames;
                },
            .user = &pulled};
}
CaptureRequest captureInto(Pulled& heard, std::string device = {}) {
    return {.desc = {.device = std::move(device), .sampleRate = 44100, .channels = 1},
            .fn =
                [](void* user, const float* in, uint32_t frames) noexcept {
                    auto& p = *static_cast<Pulled*>(user);
                    p.wrongCalls += p.forbidden.load();
                    for (uint32_t i = 0; i < frames; ++i) {
                        p.loudSamples += in[i] != 0.0f;
                    }
                    p.frames += frames;
                },
            .user = &heard};
}

} // namespace

TEST_SUITE_BEGIN("audio.device");

// --------------------------------------------------------------------------------------------- DevicePoll

TEST_CASE("poll: each interval, and only a changed list") {
    DevicePoll poll;
    DevicePoll::List now{kOut1, kMic1};
    int asked = 0;
    const auto enumerate = [&] {
        ++asked;
        return now;
    };
    CHECK_FALSE(poll.tick(0.5, enumerate));
    CHECK(asked == 0);
    CHECK_FALSE(poll.tick(0.5, enumerate)); // the first list is what there is, not a change
    CHECK(asked == 1);
    CHECK_FALSE(poll.tick(1, enumerate));
    CHECK(asked == 2);

    now = {kOut1, kOut2, kMic1};
    CHECK_FALSE(poll.tick(0.9, enumerate));
    const auto changed = poll.tick(0.2, enumerate);
    REQUIRE(changed);
    CHECK(changed->size() == 3);
    CHECK((*changed)[1].id == "out-2");

    now.pop_back(); // twice between two polls, back to the same content
    now.push_back(kMic1);
    CHECK_FALSE(poll.tick(1, enumerate));

    std::swap(now[0].isDefault, now[1].isDefault); // the default moved
    CHECK(poll.tick(1, enumerate));
    now[2].name = "renamed";
    CHECK(poll.tick(1, enumerate));
    now.clear();
    CHECK(poll.tick(1, enumerate));
    CHECK_FALSE(poll.tick(1, enumerate));
}

TEST_CASE("poll: another interval, and off") {
    DevicePoll poll;
    int asked = 0;
    const auto enumerate = [&] {
        ++asked;
        return DevicePoll::List(static_cast<size_t>(asked), kOut1); // always another one
    };
    poll.setInterval(0);
    CHECK_FALSE(poll.tick(1000, enumerate));
    CHECK(asked == 0);
    poll.setInterval(0.25);
    (void)poll.tick(0.25, enumerate);
    CHECK(asked == 1);
    CHECK(poll.tick(100, enumerate)); // a long pause is one poll
    CHECK(asked == 2);
    CHECK_FALSE(poll.tick(0.1, enumerate));
}

// ------------------------------------------------------------------------------------- policy: hot plug

TEST_CASE("a changed list is one event, also when the backend does not report it") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    updates(*audio, 130);
    CHECK(audio->takeEvents().empty());
    fake->list.push_back(kOut3); // silently
    updates(*audio, 130);
    CHECK(countEvents(audio->takeEvents(), EventType::DeviceListChanged) == 1);
    CHECK(fake->outputOpens == 1); // the output stays where it is
    CHECK(fake->captureOpens == 0);

    setCVar("au.DevicePollSeconds", "0"); // off: only what the backend reports
    fake->list.pop_back();
    updates(*audio, 200);
    CHECK(audio->takeEvents().empty());
    fake->changeList(fakeDevices());
    fake->changeList({kOut1, kMic1});
    updates(*audio, 3);
    CHECK(countEvents(audio->takeEvents(), EventType::DeviceListChanged) == 1);
}

TEST_CASE("the list changes twice between two polls to the same content: no event") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    updates(*audio, 70);
    fake->changeList({kOut1});
    fake->changeList(fakeDevices());
    updates(*audio, 130);
    CHECK(audio->takeEvents().empty());
}

TEST_CASE("the list is read on the worker thread" * doctest::skip(!kThreads)) {
    auto [audio, fake] = make({.threadedWorker = true});
    REQUIRE(audio);
    fake->changeList({kOut1});
    Audio& a = *audio;
    size_t events = 0;
    CHECK(waitFor([&] {
        a.update(0.001);
        events += countEvents(a.takeEvents(), EventType::DeviceListChanged);
        return events > 0;
    }));
    CHECK(events == 1);
}

// ----------------------------------------------------------------------------------------- policy: loss

TEST_CASE("loss and return: the clock runs on without a device") { // with a voice: audio.e2e.device
    auto [audio, fake] = make();
    REQUIRE(audio);
    (void)fake->pull(1000);
    fake->loseOutput();
    fake->loseCapture();
    fake->changeList({});
    audio->update(1.0 / 60.0);
    CHECK(audio->state() == DeviceState::NoDevice);
    std::vector<Event> events = audio->takeEvents();
    CHECK(textsOf(events, EventType::OutputLost) == Texts{"Fake output 1"});
    CHECK(countEvents(events, EventType::OutputChanged) == 0);
    CHECK(countEvents(events, EventType::StateChanged) == 1);
    CHECK(fake->pull(10).empty());

    const uint64_t before = audio->clock();
    CHECK(before >= 1000);
    updates(*audio, 60);
    CHECK(std::abs(static_cast<double>(audio->clock() - before) - 48000) <= 128);
    CHECK(implOf(*audio).commands.waiting() == 0);
    events = audio->takeEvents();
    CHECK(countEvents(events, EventType::OutputLost) == 0); // once
    CHECK(countEvents(events, EventType::DeviceListChanged) == 1);
    CHECK(testLogCount("audio: no output device") == 1);

    fake->changeList({kOut3});
    updates(*audio, 3);
    CHECK(audio->state() == DeviceState::Running);
    events = audio->takeEvents();
    CHECK(textsOf(events, EventType::OutputChanged) == Texts{"Fake output 3"});
    CHECK(countEvents(events, EventType::StateChanged) == 1);
    REQUIRE(fake->output);
    CHECK(fake->output->device.empty()); // the default, not that device by name
    const uint64_t back = audio->clock();
    updates(*audio, 60); // the device is the clock again
    CHECK(audio->clock() == back);
    CHECK(fake->pull(100).size() == 200);
    CHECK(audio->clock() == back + 100);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
}

TEST_CASE("a lost default output moves to the next default at once") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    fake->list = {kOut3, kMic1};
    fake->loseOutput();
    updates(*audio, 130);
    CHECK(audio->state() == DeviceState::Running);
    const std::vector<Event> events = audio->takeEvents();
    CHECK(textsOf(events, EventType::OutputLost) == Texts{"Fake output 1"});
    CHECK(textsOf(events, EventType::OutputChanged) == Texts{"Fake output 3"});
    CHECK(countEvents(events, EventType::StateChanged) == 0);
    CHECK(fake->outputOpens == 2);
}

TEST_CASE("a named device disappears: the default is opened, and it stays open") {
    auto [audio, fake] = make({.desc = {.outputDevice = "out-2"}});
    REQUIRE(audio);
    REQUIRE(fake->output);
    CHECK(fake->output->device == "out-2");
    SUBCASE("the backend reports it") {
        fake->loseOutput();
        fake->changeList({kOut1, kMic1});
    }
    SUBCASE("only the list shows it") { fake->changeList({kOut1, kMic1}); }
    updates(*audio, 130);
    REQUIRE(fake->output);
    CHECK(fake->output->device.empty());
    std::vector<Event> events = audio->takeEvents();
    CHECK(textsOf(events, EventType::OutputLost) == Texts{"Fake output 2"});
    CHECK(textsOf(events, EventType::OutputChanged) == Texts{"Fake output 1"});
    CHECK(audio->state() == DeviceState::Running);

    fake->changeList(fakeDevices()); // it comes back: no switch
    updates(*audio, 130);
    CHECK(fake->output->device.empty());
    CHECK(countEvents(audio->takeEvents(), EventType::OutputChanged) == 0);
    CHECK(fake->outputOpens == 2);
}

TEST_CASE("another default output in the list: it is opened once") {
    const DeviceInfo old1{"out-1", "Fake output 1", DeviceKind::Output, false};
    const DeviceInfo new2{"out-2", "Fake output 2", DeviceKind::Output, true};
    auto [audio, fake] = make();
    REQUIRE(audio);
    (void)fake->pull(500);
    SUBCASE("the backend reports it") { fake->changeList({old1, new2, kMic1}); }
    SUBCASE("found by the poll") { fake->list = {old1, new2, kMic1}; }
    updates(*audio, 130);
    REQUIRE(fake->output);
    CHECK(fake->output->device.empty());
    CHECK(fake->outputOpens == 2);
    CHECK(audio->state() == DeviceState::Running);
    std::vector<Event> events = audio->takeEvents();
    CHECK(textsOf(events, EventType::OutputChanged) == Texts{"Fake output 2"});
    CHECK(countEvents(events, EventType::OutputLost) == 0);
    CHECK(countEvents(events, EventType::StateChanged) == 0);
    CHECK(audio->clock() == 500); // the clock goes on at the same position
    CHECK(fake->pull(10).size() == 20);

    updates(*audio, 300); // the same list again and again
    CHECK(fake->outputOpens == 2);
    CHECK(audio->takeEvents().empty());

    fake->changeList({kOut1, kOut2, kMic1}); // and back
    updates(*audio, 130);
    CHECK(fake->outputOpens == 3);
    CHECK(textsOf(audio->takeEvents(), EventType::OutputChanged) == Texts{"Fake output 1"});
}

TEST_CASE("the default output is unplugged: the same events in every order") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    SUBCASE("only the list shows it") { fake->changeList({kOut3, kMic1}); }
    SUBCASE("the device stops first") {
        fake->list = {kOut3, kMic1};
        fake->loseOutput();
        audio->update(0);
        fake->changeList({kOut3, kMic1});
    }
    SUBCASE("both at once") {
        fake->loseOutput();
        fake->changeList({kOut3, kMic1});
    }
    updates(*audio, 130);
    const std::vector<Event> events = audio->takeEvents();
    CHECK(textsOf(events, EventType::OutputLost) == Texts{"Fake output 1"});
    CHECK(textsOf(events, EventType::OutputChanged) == Texts{"Fake output 3"});
    CHECK(countEvents(events, EventType::StateChanged) == 0);
    CHECK(fake->outputOpens == 2);
}

TEST_CASE("a list that the worker read before the output was opened moves nothing") {
    auto [audio, fake] = make({.desc = {.outputDevice = "out-2"}});
    REQUIRE(audio);
    fake->changeList({kOut1, kOut2});
    updates(*audio, 2, 0); // the report, then the worker reads; the next update uses it
    fake->list = {kOut3, kOut2};
    REQUIRE(audio->setOutputDevice(""));
    CHECK(fake->outputOpens == 2);
    (void)audio->takeEvents();
    updates(*audio, 130);
    CHECK(fake->outputOpens == 2);
    const std::vector<Event> events = audio->takeEvents();
    CHECK(countEvents(events, EventType::OutputLost) == 0);
    CHECK(countEvents(events, EventType::OutputChanged) == 0);
}

TEST_CASE("the last output goes away, and only the list shows it") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    fake->changeList({kMic1});
    updates(*audio, 130);
    CHECK(audio->state() == DeviceState::NoDevice);
    CHECK_FALSE(fake->output);
    CHECK(countEvents(audio->takeEvents(), EventType::OutputLost) == 1);
}

TEST_CASE("another default output does not move a named device, and a list without a default moves nothing") {
    DeviceInfo out1 = kOut1, out2 = kOut2;
    out1.isDefault = false;
    SUBCASE("named") {
        out2.isDefault = true;
        auto [audio, fake] = make({.desc = {.outputDevice = "out-1"}});
        REQUIRE(audio);
        fake->changeList({out1, out2});
        updates(*audio, 130);
        CHECK(fake->output->device == "out-1");
        CHECK(fake->outputOpens == 1);
        CHECK(countEvents(audio->takeEvents(), EventType::OutputChanged) == 0);
    }
    SUBCASE("no default") {
        auto [audio, fake] = make();
        REQUIRE(audio);
        fake->changeList({out1, out2});
        updates(*audio, 130);
        CHECK(fake->outputOpens == 1);
        CHECK(countEvents(audio->takeEvents(), EventType::OutputLost) == 0);
    }
}

TEST_CASE("another default output while suspended: opened, but silent until resume") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    audio->suspend();
    DeviceInfo out1 = kOut1;
    out1.isDefault = false;
    fake->changeList({out1, kOut3});
    updates(*audio, 130);
    CHECK(fake->outputOpens == 2);
    CHECK(audio->state() == DeviceState::Suspended);
    CHECK(fake->pull(10).empty());
    CHECK(audio->clock() == 0);
    audio->resume();
    CHECK(fake->pull(10).size() == 20);
}

TEST_CASE("another default output that does not open: no device, a running clock, tried again") {
    struct Busy final : IBackend { // out-2 becomes the default and refuses, as when another program holds it exclusively
        bool moved = false, refuse = true, open = false;
        int opens = 0;
        std::vector<DeviceInfo> devices(DeviceKind kind) override {
            DeviceInfo a = kOut1, b = kOut2;
            a.isDefault = !moved;
            b.isDefault = moved;
            return kind == DeviceKind::Output ? std::vector{a, b} : std::vector<DeviceInfo>{};
        }
        Result<void> openOutput(const OutputRequest&) override {
            ++opens;
            open = !(moved && refuse); // Backend.h: an open output is closed first
            if (!open) {
                return std::unexpected(Error{3, "audio: output device: busy"});
            }
            return {};
        }
        void closeOutput() override { open = false; }
        Result<void> openCapture(const CaptureRequest&) override { return {}; }
        void closeCapture() override {}
        MicPermission microphonePermission() override { return MicPermission::Unknown; }
        void requestMicrophone() override {}
        void suspend() override {}
        void resume() override {}
        void poll(double, std::vector<BackendEvent>&) override {}
    };
    auto owned = std::make_unique<Busy>();
    Busy& backend = *owned;
    auto created = createWithBackend({}, std::move(owned), false);
    REQUIRE(created);
    Audio& audio = **created;
    backend.moved = true;
    updates(audio, 25, 0.1);
    CHECK(audio.state() == DeviceState::NoDevice);
    CHECK_FALSE(backend.open);
    std::vector<Event> events = audio.takeEvents();
    CHECK(textsOf(events, EventType::OutputLost) == Texts{"Fake output 1"});
    CHECK(countEvents(events, EventType::OutputChanged) == 0);
    CHECK(countEvents(events, EventType::StateChanged) == 1);
    const uint64_t before = audio.clock();
    updates(audio, 1000, 0.1); // 100 polls
    CHECK(std::abs(static_cast<double>(audio.clock() - before) - 4800000) <= 128);
    CHECK(backend.opens <= 14);
    backend.refuse = false;
    updates(audio, 700, 0.1);
    CHECK(audio.state() == DeviceState::Running);
    CHECK(textsOf(audio.takeEvents(), EventType::OutputChanged) == Texts{"Fake output 2"});
}

TEST_CASE("a backend that moves the default output itself: no second move") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    fake->list = {kOut3, kOut2};
    fake->emit({BackendEvent::Type::OutputRerouted, {}, "Fake output 3"});
    updates(*audio, 130);
    CHECK(textsOf(audio->takeEvents(), EventType::OutputChanged) == Texts{"Fake output 3"});
    CHECK(fake->outputOpens == 1);
    fake->list.clear();
    fake->loseOutput();
    audio->update(0);
    CHECK(textsOf(audio->takeEvents(), EventType::OutputLost) == Texts{"Fake output 3"});
}

TEST_CASE("no device at create: no error, no sound, a running clock") {
    auto [audio, fake] = make({.list = {}});
    REQUIRE(audio);
    CHECK(audio->state() == DeviceState::NoDevice);
    CHECK(audio->takeEvents().empty());
    updates(*audio, 10, 0.1);
    CHECK(audio->clock() == 48000);
    CHECK(testLogCount("audio: no output device") == 1);
    fake->list = {kOut1}; // found by the poll
    updates(*audio, 130);
    CHECK(audio->state() == DeviceState::Running);
    CHECK(textsOf(audio->takeEvents(), EventType::OutputChanged) == Texts{"Fake output 1"});
}

TEST_CASE("a device that is listed but does not open is tried again, less and less often") {
    struct Refusing final : IBackend {
        int opens = 0, refuse = 1000;
        std::vector<DeviceInfo> devices(DeviceKind kind) override {
            return kind == DeviceKind::Output ? std::vector{kOut1} : std::vector<DeviceInfo>{};
        }
        Result<void> openOutput(const OutputRequest&) override {
            if (++opens <= refuse) {
                return std::unexpected(Error{3, "audio: output device: busy"});
            }
            return {};
        }
        void closeOutput() override {}
        Result<void> openCapture(const CaptureRequest&) override { return {}; }
        void closeCapture() override {}
        MicPermission microphonePermission() override { return MicPermission::Unknown; }
        void requestMicrophone() override {}
        void suspend() override {}
        void resume() override {}
        void poll(double, std::vector<BackendEvent>&) override {}
    };
    auto owned = std::make_unique<Refusing>();
    Refusing& backend = *owned;
    auto audio = createWithBackend({}, std::move(owned), false);
    REQUIRE(audio);
    CHECK(backend.opens == 1);
    CHECK((*audio)->state() == DeviceState::NoDevice);
    updates(**audio, 1000, 0.1); // 100 polls
    CHECK(backend.opens >= 5);
    CHECK(backend.opens <= 12);
    CHECK(testLogCount("audio: no output device") == 1); // not once per attempt
    backend.refuse = 0;
    updates(**audio, 700, 0.1);
    CHECK((*audio)->state() == DeviceState::Running);
}

// -------------------------------------------------------------------------------------- policy: choice

TEST_CASE("setOutputDevice: a known id, an unknown one, the default") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    REQUIRE(audio->setOutputDevice("out-2"));
    REQUIRE(fake->output);
    CHECK(fake->output->device == "out-2");
    CHECK(textsOf(audio->takeEvents(), EventType::OutputChanged) == Texts{"Fake output 2"});
    CHECK(fake->outputOpens == 2);

    for (const char* unknown : {"out-9", "mic-1", "Fake output 1"}) {
        const auto r = audio->setOutputDevice(unknown);
        REQUIRE_FALSE(r);
        CHECK(r.error().exitCode == 2);
        CHECK(fake->output->device == "out-2");
    }
    CHECK(fake->outputOpens == 2);
    CHECK(audio->setOutputDevice("out-2")); // open already
    CHECK(fake->outputOpens == 2);
    CHECK(audio->takeEvents().empty());

    REQUIRE(audio->setOutputDevice(""));
    CHECK(fake->output->device.empty());
    CHECK(textsOf(audio->takeEvents(), EventType::OutputChanged) == Texts{"Fake output 1"});
    updates(*audio, 130);
    CHECK(audio->takeEvents().empty());

    auto offline = Audio::create({.output = Output::Offline});
    REQUIRE(offline);
    CHECK((*offline)->setOutputDevice("out-1").error().exitCode == 2);
    CHECK((*offline)->setOutputDevice("").error().exitCode == 2);
    auto null = Audio::create({.output = Output::Null});
    REQUIRE(null);
    CHECK((*null)->setOutputDevice("out-1").error().exitCode == 2);
}

TEST_CASE("setOutputDevice: a device that does not open leaves the old one") {
    struct OneBroken final : IBackend { // out-2 is listed and refuses
        std::string open = "closed";
        std::vector<DeviceInfo> devices(DeviceKind) override { return {kOut1, kOut2}; }
        Result<void> openOutput(const OutputRequest& r) override {
            open = "closed"; // Backend.h: an open output is closed first
            if (r.device == "out-2") {
                return std::unexpected(Error{3, "audio: output device: busy"});
            }
            open = r.device;
            return {};
        }
        void closeOutput() override { open = "closed"; }
        Result<void> openCapture(const CaptureRequest&) override { return {}; }
        void closeCapture() override {}
        MicPermission microphonePermission() override { return MicPermission::Unknown; }
        void requestMicrophone() override {}
        void suspend() override {}
        void resume() override {}
        void poll(double, std::vector<BackendEvent>&) override {}
    };
    auto owned = std::make_unique<OneBroken>();
    OneBroken& backend = *owned;
    auto audio = createWithBackend({.outputDevice = "out-1"}, std::move(owned), false);
    REQUIRE(audio);
    CHECK(backend.open == "out-1");
    const auto r = (*audio)->setOutputDevice("out-2");
    REQUIRE_FALSE(r);
    CHECK(r.error().exitCode == 3);
    CHECK(backend.open == "out-1");
    CHECK((*audio)->state() == DeviceState::Running);
    CHECK((*audio)->takeEvents().empty());
}

TEST_CASE("au.OutputDevice: used by create, live, an unknown id is one warning") {
    const char* const warning = "output device is not there";
    SUBCASE("create") {
        setCVar("au.OutputDevice", "out-2");
        auto [audio, fake] = make();
        REQUIRE(audio);
        CHECK(fake->output->device == "out-2");
        updates(*audio, 10);
        CHECK(fake->outputOpens == 1);
        CHECK(testLog().empty());
    }
    SUBCASE("the description goes first") {
        setCVar("au.OutputDevice", "out-2");
        auto [audio, fake] = make({.desc = {.outputDevice = "out-1"}});
        REQUIRE(audio);
        updates(*audio, 10);
        CHECK(fake->output->device == "out-1");
        CHECK(fake->outputOpens == 1);
    }
    SUBCASE("create, unknown") {
        setCVar("au.OutputDevice", "wasapi:1234");
        auto [audio, fake] = make({.desc = descFromCVars()});
        REQUIRE(audio);
        CHECK(fake->output->device.empty());
        updates(*audio, 130);
        CHECK(testLogCount(warning) == 1);
        CHECK(audio->state() == DeviceState::Running);
    }
    SUBCASE("live") {
        auto [audio, fake] = make();
        REQUIRE(audio);
        setCVar("au.OutputDevice", "out-2");
        updates(*audio, 10);
        CHECK(fake->output->device == "out-2");
        CHECK(textsOf(audio->takeEvents(), EventType::OutputChanged) == Texts{"Fake output 2"});
        REQUIRE(audio->setOutputDevice("out-1")); // the later call wins until the cvar changes again
        updates(*audio, 10);
        CHECK(fake->output->device == "out-1");
        setCVar("au.OutputDevice", "gone");
        updates(*audio, 130);
        CHECK(fake->output->device.empty());
        CHECK(testLogCount(warning) == 1);
        setCVar("au.OutputDevice", "");
        updates(*audio, 10);
        CHECK(testLogCount(warning) == 1);
    }
    for (const std::string& line : testLog()) { // no device name and no id in the log
        CHECK_FALSE(line.contains("Fake"));
        CHECK_FALSE(line.contains("1234"));
    }
}

// ------------------------------------------------------------------------------------ policy: suspend

TEST_CASE("suspend stops the pulls and the clock, resume goes on at the same position") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    (void)fake->pull(500);
    audio->suspend();
    CHECK(audio->state() == DeviceState::Suspended);
    CHECK(fake->pull(100).empty());
    updates(*audio, 60);
    CHECK(audio->clock() == 500);
    audio->resume();
    CHECK(audio->state() == DeviceState::Running);
    CHECK(fake->pull(100).size() == 200);
    CHECK(audio->clock() == 600);
    CHECK(countEvents(audio->takeEvents(), EventType::StateChanged) == 2);
}

TEST_CASE("suspended: a lost device does not start the clock, a new one does not start to play") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    audio->suspend();
    fake->loseOutput();
    fake->changeList({});
    updates(*audio, 60);
    CHECK(audio->state() == DeviceState::Suspended);
    CHECK(audio->clock() == 0);
    SUBCASE("resumed without a device") {
        audio->resume();
        CHECK(audio->state() == DeviceState::NoDevice);
        updates(*audio, 60);
        CHECK(audio->clock() == 48000);
        audio->suspend(); // the clock without a device stops too
        updates(*audio, 60);
        CHECK(audio->clock() == 48000);
    }
    SUBCASE("a device comes meanwhile") {
        fake->changeList({kOut3});
        updates(*audio, 130);
        CHECK(fake->output);
        CHECK(fake->pull(10).empty());
        CHECK(audio->clock() == 0);
        audio->resume();
        CHECK(audio->state() == DeviceState::Running);
        CHECK(fake->pull(10).size() == 20);
    }
}

TEST_CASE("blocked and interrupted by the system") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    fake->emit({BackendEvent::Type::Blocked, {}, {}});
    audio->update(0);
    CHECK(audio->state() == DeviceState::Blocked);
    fake->suspended = true;
    audio->resume(); // the gesture reaches the backend, which then reports Unblocked
    CHECK_FALSE(fake->suspended);
    CHECK(audio->state() == DeviceState::Blocked);
    fake->emit({BackendEvent::Type::Unblocked, {}, {}});
    audio->update(0);
    CHECK(audio->state() == DeviceState::Running);
    fake->emit({BackendEvent::Type::Interrupted, {}, {}});
    audio->update(0);
    CHECK(audio->state() == DeviceState::Suspended);
    fake->emit({BackendEvent::Type::Resumed, {}, {}});
    audio->update(0);
    CHECK(audio->state() == DeviceState::Running);
    CHECK(countEvents(audio->takeEvents(), EventType::StateChanged) == 4);

    audio->suspend(); // the host's own suspend outlives an interruption
    fake->emit({BackendEvent::Type::Interrupted, {}, {}});
    fake->emit({BackendEvent::Type::Resumed, {}, {}});
    audio->update(0);
    CHECK(audio->state() == DeviceState::Suspended);
}

#ifndef __EMSCRIPTEN__
// ------------------------------------------------------------------------------- MaBackend: the pure part

TEST_CASE("captureFailure") {
    CHECK(captureFailure(MA_ACCESS_DENIED) == CaptureFailure::PermissionDenied);
    CHECK(captureFailure(MA_NO_DEVICE) == CaptureFailure::NoDevice);
    CHECK(captureFailure(MA_BUSY) == CaptureFailure::DeviceBusy);
    for (ma_result r : {MA_ERROR, MA_INVALID_ARGS, MA_FORMAT_NOT_SUPPORTED, MA_UNAVAILABLE}) {
        CHECK(captureFailure(r) == CaptureFailure::Unsupported);
    }
}

TEST_CASE("device ids: text and back") {
    ma_device_id id;
    std::memset(&id, 0, sizeof(id));
    CHECK(deviceIdText(ma_backend_null, id) == "null:00");
    id.nullbackend = 0x0102;
    CHECK(deviceIdText(ma_backend_winmm, id) == "winmm:0201");
    const char* const text = "alsa device";
    std::memcpy(id.alsa, text, std::strlen(text));
    CHECK(deviceIdText(ma_backend_alsa, id) == "alsa:616c736120646576696365");
    CHECK(deviceIdText(ma_backend_coreaudio, id).starts_with("coreaudio:"));

    std::memset(&id, 0xAB, sizeof(id)); // a full id
    const std::string full = deviceIdText(ma_backend_wasapi, id);
    CHECK(full.size() == std::strlen("wasapi:") + 2 * sizeof(id));
    const auto back = deviceIdFromText(ma_backend_wasapi, full);
    REQUIRE(back);
    CHECK(std::memcmp(&*back, &id, sizeof(id)) == 0);
    const auto small = deviceIdFromText(ma_backend_winmm, "winmm:0201");
    REQUIRE(small);
    CHECK(small->winmm == 0x0102);

    for (const std::string& bad : {std::string(), std::string("wasapi"), std::string("wasapi:"), std::string("wasapi:1"),
                                   std::string("wasapi:0g"), std::string("winmm:00"), std::string("WASAPI:00"), full + "00"}) {
        CAPTURE(bad);
        CHECK_FALSE(deviceIdFromText(ma_backend_wasapi, bad));
    }
}

#endif
#ifndef __EMSCRIPTEN__
TEST_CASE("ALSA's device that throws the sound away is not listed") {
    const auto named = [](const char* name) {
        ma_device_id id;
        std::memset(&id, 0, sizeof(id));
        std::memcpy(id.alsa, name, std::strlen(name));
        return id;
    };
    CHECK_FALSE(isRealDevice(ma_backend_alsa, named("null")));
    for (const char* name : {"default", ":0,0", "hw:0,0", "null2", "nul", ""}) {
        CAPTURE(name);
        CHECK(isRealDevice(ma_backend_alsa, named(name)));
    }
    CHECK(isRealDevice(ma_backend_pulseaudio, named("null"))); // there it is a name like any other
}
#endif

TEST_CASE("ENG_AUDIO_NO_HARDWARE blocks the system backend") {
    const BlockHardware block("1");
    const auto a = Audio::create({});
    REQUIRE_FALSE(a);
    CHECK(a.error().exitCode == 3);
    CHECK(a.error().message == "audio: hardware is blocked by ENG_AUDIO_NO_HARDWARE");
    CHECK_FALSE(createSystemBackend({}));
}

#ifndef __EMSCRIPTEN__
TEST_CASE("the state of the microphone permission: asks nobody, opens nothing") {
    // The answer depends on the machine, so only the ways that cannot happen here are pinned.
    const auto permission = createMicrophonePermission({});
    REQUIRE(permission);
    const MicPermission state = permission->state();
    CHECK(state != MicPermission::NotAsked); // Windows has no prompt for desktop programs: openCapture must stay possible
#if defined(__ANDROID__)
    CHECK(state == MicPermission::Unknown); // only an Activity can be asked
#elif defined(__linux__)
    CHECK(state == MicPermission::NotRequired); // this one is the same everywhere
#endif
#ifdef __APPLE__
    // This program must never get an Info.plist with a usage description: then the request below would show a prompt.
    REQUIRE(state == MicPermission::UsageDescriptionMissing);
#endif
    permission->request();
    CHECK(permission->state() == state);
}

// ------------------------------------------------------------------------- MaBackend on miniaudio's Null

TEST_CASE("miniaudio Null: the devices") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    for (DeviceKind kind : {DeviceKind::Output, DeviceKind::Input}) {
        const auto list = backend.devices(kind);
        REQUIRE(list.size() == 1);
        CHECK(list[0].id == "null:00");
        CHECK(list[0].kind == kind);
        CHECK(list[0].isDefault);
        CHECK(list[0].name.starts_with("NULL"));
    }
    std::atomic<bool> stop{false};
    std::atomic<int> wrong{0};
    std::thread worker([&] { // Backend.h: `devices` may run beside every other function
        while (!stop) {
            wrong += backend.devices(DeviceKind::Output).size() != 1;
        }
    });
    Pulled pulled;
    for (int i = 0; i < 10; ++i) {
        CHECK(backend.openOutput(outputInto(pulled)));
        wrong += backend.devices(DeviceKind::Input).size() != 1;
    }
    stop = true;
    worker.join();
    CHECK(wrong == 0);
}

namespace {

struct ScriptedPermission final : MicrophonePermission {
    MicPermission now = MicPermission::Granted;
    int states = 0, requests = 0;
    MicPermission state() override {
        ++states;
        return now;
    }
    void request() override { ++requests; }
};

std::atomic<int64_t> liveBlocks; // of miniaudio

long processHandles() { // threads, events and semaphores are handles
#ifdef _WIN32
    DWORD count = 0;
    GetProcessHandleCount(GetCurrentProcess(), &count);
    return static_cast<long>(count);
#else
    return 0;
#endif
}

} // namespace

namespace {

// What the system has, for the context of a backend from createSystemBackend: `devices` then runs on this list.
struct ScriptedSystem {
    explicit ScriptedSystem(IBackend& backend) {
        Pulled pulled;
        REQUIRE(backend.openOutput(outputInto(pulled)));
        context_ = openDevice(backend, DeviceKind::Output)->pContext;
        backend.closeOutput();
        context_->callbacks.onContextEnumerateDevices = [](ma_context* context, ma_enum_devices_callback_proc add, void* user) {
            for (const auto& [type, info] : list) {
                if (!add(context, type, &info, user)) {
                    break;
                }
            }
            return MA_SUCCESS;
        };
        list.clear();
    }

    void call(ma_backend backend) { context_->backend = backend; } // the list and the ids look at it
    static void add(ma_device_type type, const char* name, bool isDefault, const char* alsa = "") {
        ma_device_info info;
        std::memset(&info, 0, sizeof(info));
        std::memcpy(info.name, name, std::strlen(name));
        std::memcpy(info.id.alsa, alsa, std::strlen(alsa));
        info.isDefault = isDefault;
        list.emplace_back(type, info);
    }

    static inline std::vector<std::pair<ma_device_type, ma_device_info>> list;

private:
    ma_context* context_ = nullptr; // of the backend, and gone with it
};

} // namespace

TEST_CASE("miniaudio Null, called ALSA: the lists do not have the device that throws the sound away") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    ScriptedSystem system(backend);
    for (const ma_device_type type : {ma_device_type_playback, ma_device_type_capture}) {
        system.add(type, "Discard all samples", false, "null");
        system.add(type, "Real", true, "hw:0,0");
    }
    system.call(ma_backend_alsa);
    const std::vector<DeviceInfo> lists[] = {backend.devices(DeviceKind::Output), backend.devices(DeviceKind::Input)};
    system.call(ma_backend_pulseaudio); // there it is a name like any other
    CHECK(backend.devices(DeviceKind::Output).size() == 2);
    system.call(ma_backend_null); // miniaudio asserts it at the end
    for (const auto& list : lists) {
        REQUIRE(list.size() == 1);
        CHECK(list[0].name == "Real");
    }
}

// Opened without an id, miniaudio would move the output itself (plan F17, D36).
TEST_CASE("miniaudio Null: a list without a default output opens nothing, as for the microphone") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    ScriptedSystem system(backend);
    Pulled pulled, heard;
    std::vector<BackendEvent> events;
    for (int outputs = 0; outputs < 2; ++outputs) { // none at all, then one that is not the default
        CAPTURE(outputs);
        const auto r = backend.openOutput(outputInto(pulled));
        REQUIRE_FALSE(r);
        CHECK(r.error().exitCode == 3);
        CHECK(openDevice(backend, DeviceKind::Output) == nullptr);
        REQUIRE(backend.openCapture(captureInto(heard)));
        events.clear();
        backend.poll(0, events);
        REQUIRE(events.size() == 1);
        CHECK(events[0].failure == CaptureFailure::NoDevice);
        system.add(ma_device_type_playback, "Not the default", false);
        system.add(ma_device_type_capture, "Not the default", false);
    }
    CHECK(pulled.frames == 0);
    CHECK(backend.openOutput(outputInto(pulled, "null:00"))); // by its id it opens
    backend.closeOutput();

    auto audio = createWithBackend({.bufferMs = 5}, std::move(*created), false); // the engine waits for a default
    REQUIRE(audio);
    CHECK((*audio)->state() == DeviceState::NoDevice);
    system.list.front().second.isDefault = MA_TRUE;
    updates(**audio, 130);
    CHECK((*audio)->state() == DeviceState::Running);
    (*audio)->suspend();
}

TEST_CASE("miniaudio Null: opens, runs, stops and closes 100 times within 60 s, without a leak") {
    const BlockHardware open("");
    liveBlocks = 0;
    miniaudioAllocations() = {.pUserData = nullptr,
                              .onMalloc =
                                  [](size_t size, void*) {
                                      ++liveBlocks;
                                      return std::malloc(size);
                                  },
                              .onRealloc =
                                  [](void* p, size_t size, void*) {
                                      liveBlocks += !p;
                                      return std::realloc(p, size);
                                  },
                              .onFree =
                                  [](void* p, void*) {
                                      liveBlocks -= p != nullptr;
                                      std::free(p);
                                  }};
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    const auto start = std::chrono::steady_clock::now();
    Pulled pulled;
    int silent = 0;
    long handles = 0;
    for (int i = 0; i < 100; ++i) {
        if (i == 10) {
            handles = processHandles();
        }
        const uint64_t before = pulled.frames;
        pulled.forbidden = false;
        REQUIRE(backend.openOutput(outputInto(pulled, i % 2 ? "null:00" : "")));
        silent += !waitFor([&] { return pulled.frames > before; }, 5);
        backend.closeOutput();
        pulled.forbidden = true; // closed: no call any more
    }
    CHECK(silent == 0);
    CHECK(pulled.wrongCalls == 0);
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(60));
    std::vector<BackendEvent> events;
    backend.poll(1, events);
    CHECK(events.empty()); // closing is not losing
    CHECK(processHandles() - handles < 30); // one lost per round would be 90
    CHECK(liveBlocks >= 0);
    created->reset();
    CHECK(liveBlocks == 0);
}

TEST_CASE("miniaudio Null: a device that stops by itself is lost, and closed before the event") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    std::vector<BackendEvent> events;
    Pulled pulled, heard;
    CHECK(openDevice(backend, DeviceKind::Output) == nullptr);
    REQUIRE(backend.openOutput(outputInto(pulled)));
    REQUIRE(backend.openCapture(captureInto(heard)));
    backend.poll(0, events);
    REQUIRE(events.size() == 1); // CaptureStarted
    events.clear();
    REQUIRE(ma_device_stop(openDevice(backend, DeviceKind::Output)) == MA_SUCCESS);
    REQUIRE(ma_device_stop(openDevice(backend, DeviceKind::Input)) == MA_SUCCESS);
    backend.poll(0, events);
    REQUIRE(events.size() == 2);
    CHECK(events[0].type == BackendEvent::Type::OutputStopped);
    CHECK((events[1].type == BackendEvent::Type::CaptureStopped || events[1].type == BackendEvent::Type::CaptureFailed));
    CHECK((events[1].failure == CaptureFailure::DeviceLost || events[1].failure == CaptureFailure::PermissionDenied));
    CHECK(openDevice(backend, DeviceKind::Output) == nullptr);
    CHECK(openDevice(backend, DeviceKind::Input) == nullptr);
    events.clear();
    backend.poll(1, events);
    CHECK(events.empty()); // once

    auto owned = createSystemBackend({}); // the same below a whole Audio
    REQUIRE(owned);
    IBackend& inside = **owned;
    auto audio = createWithBackend({.bufferMs = 5}, std::move(*owned));
    REQUIRE(audio);
    REQUIRE(ma_device_stop(openDevice(inside, DeviceKind::Output)) == MA_SUCCESS);
    (*audio)->update(0.01);
    const auto all = (*audio)->takeEvents();
    CHECK(countEvents(all, EventType::OutputLost) == 1);
    CHECK(countEvents(all, EventType::OutputChanged) == 1);
    const uint64_t at = (*audio)->clock();
    CHECK(waitFor([&] { return (*audio)->clock() > at; }));
}

// On Core Audio miniaudio calls a device that was unplugged still started; there is only this notification.
TEST_CASE("miniaudio Null: a device that only tells that it stopped is lost") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    std::vector<BackendEvent> events;
    Pulled pulled, heard;
    usePermission(backend, std::make_unique<ScriptedPermission>());
    REQUIRE(backend.openOutput(outputInto(pulled)));
    REQUIRE(backend.openCapture(captureInto(heard)));
    backend.poll(0, events);
    REQUIRE(events.size() == 1); // CaptureStarted
    events.clear();
    for (const DeviceKind kind : {DeviceKind::Output, DeviceKind::Input}) {
        ma_device_notification stopped{};
        stopped.pDevice = openDevice(backend, kind);
        stopped.type = ma_device_notification_type_stopped;
        stopped.pDevice->onNotification(&stopped);
    }
    backend.poll(0, events);
    REQUIRE(events.size() == 2);
    CHECK(events[0].type == BackendEvent::Type::OutputStopped);
    CHECK(events[1].type == BackendEvent::Type::CaptureStopped);
    CHECK(events[1].failure == CaptureFailure::DeviceLost);
    CHECK(openDevice(backend, DeviceKind::Output) == nullptr);
    CHECK(openDevice(backend, DeviceKind::Input) == nullptr);
}

// On Core Audio miniaudio moves a device that was opened without an id to the next default: a microphone without a word, an output
// through a unit that it may have disposed already (plan F17, D36). AudioDevices.cpp moves the output.
TEST_CASE("miniaudio Null: the default microphone and the default output are opened by their id") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    Pulled pulled, heard;
    REQUIRE(backend.openOutput(outputInto(pulled)));
    REQUIRE(backend.openCapture(captureInto(heard)));
    REQUIRE(openDevice(backend, DeviceKind::Input));
    CHECK(openDevice(backend, DeviceKind::Input)->capture.pID != nullptr);
    REQUIRE(openDevice(backend, DeviceKind::Output));
    CHECK(openDevice(backend, DeviceKind::Output)->playback.pID != nullptr);
}

// macOS gives silence then, without an error.
TEST_CASE("miniaudio Null: the permission is withdrawn while the microphone is open") {
    for (const MicPermission refusal : {MicPermission::Denied, MicPermission::Restricted}) {
        const BlockHardware open("");
        auto created = createSystemBackend({});
        REQUIRE(created);
        IBackend& backend = **created;
        auto owned = std::make_unique<ScriptedPermission>();
        ScriptedPermission& permission = *owned;
        usePermission(backend, std::move(owned));
        std::vector<BackendEvent> events;
        Pulled heard;
        REQUIRE(backend.openCapture(captureInto(heard)));
        backend.poll(5, events);
        REQUIRE(events.size() == 1); // CaptureStarted
        events.clear();
        permission.now = refusal;
        const int asked = permission.states;
        for (int i = 0; i < 90; ++i) { // the system is not asked in every frame
            backend.poll(0.01, events);
        }
        CHECK(events.empty());
        CHECK(permission.states == asked);
        backend.poll(0.2, events);
        REQUIRE(events.size() == 1);
        CHECK(events[0].type == BackendEvent::Type::CaptureFailed);
        CHECK(events[0].failure == CaptureFailure::PermissionDenied);
        CHECK(openDevice(backend, DeviceKind::Input) == nullptr);
        backend.poll(5, events);
        CHECK(events.size() == 1); // once
        CHECK(permission.requests == 0);
    }
}

// AAudio tells a microphone that was moved to another one only by a notification, when it runs already (plan F17 Task 14).
TEST_CASE("miniaudio Null: a microphone that became another one is lost, an output that moved goes on") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    std::vector<BackendEvent> events;
    Pulled pulled, heard;
    usePermission(backend, std::make_unique<ScriptedPermission>());
    REQUIRE(backend.openOutput(outputInto(pulled)));
    REQUIRE(backend.openCapture(captureInto(heard)));
    backend.poll(0, events);
    REQUIRE(events.size() == 1); // CaptureStarted
    events.clear();
    for (const DeviceKind kind : {DeviceKind::Output, DeviceKind::Input}) {
        ma_device_notification moved{};
        moved.pDevice = openDevice(backend, kind);
        moved.type = ma_device_notification_type_rerouted;
        moved.pDevice->onNotification(&moved);
    }
    backend.poll(0, events);
    REQUIRE(events.size() == 2);
    CHECK(events[0].type == BackendEvent::Type::OutputRerouted);
    CHECK_FALSE(events[0].text.empty());
    CHECK(events[1].type == BackendEvent::Type::CaptureStopped);
    CHECK(events[1].failure == CaptureFailure::DeviceLost);
    CHECK(openDevice(backend, DeviceKind::Output) != nullptr);
    CHECK(openDevice(backend, DeviceKind::Input) == nullptr);
}

// The question of Android stays on the screen for as long as the user likes, also after an earlier refusal.
TEST_CASE("miniaudio Null: the answer of Android is one event, and only when it is there") {
    struct System final : AndroidSystem {
        bool granted() override { return allowed; }
        bool refusedBefore() override { return true; }
        bool ask() override { return true; }
        bool allowed = false;
    };
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    auto owned = std::make_unique<System>();
    System& system = *owned;
    AndroidPermission::result(1); // forgets the answer of another test
    usePermission(**created, std::make_unique<AndroidPermission>(std::move(owned)));
    auto audio = createWithBackend({.bufferMs = 5}, std::move(*created));
    REQUIRE(audio);
    CHECK((*audio)->microphonePermission() == MicPermission::Denied);
    const auto refused = (*audio)->openCapture();
    REQUIRE_FALSE(refused);
    CHECK(refused.error().message.starts_with("microphone: access denied by the system"));
    (*audio)->requestMicrophone();
    for (int i = 0; i < 5; ++i) {
        (*audio)->update(1);
    }
    CHECK(countEvents((*audio)->takeEvents(), EventType::MicPermissionChanged) == 0);
    const auto early = (*audio)->openCapture();
    REQUIRE_FALSE(early);
    CHECK(early.error().message == "microphone: permission was not asked; call requestMicrophone() first");
    SUBCASE("yes") {
        system.allowed = true;
        AndroidPermission::result(1);
    }
    SUBCASE("no") { AndroidPermission::result(0); }
    (*audio)->update(1);
    (*audio)->update(1);
    CHECK(countEvents((*audio)->takeEvents(), EventType::MicPermissionChanged) == 1);
    CHECK((*audio)->microphonePermission() == (system.allowed ? MicPermission::Granted : MicPermission::Denied));
}

TEST_CASE("miniaudio Null: a request without a usage description has an answer") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    auto permission = std::make_unique<ScriptedPermission>();
    permission->now = MicPermission::UsageDescriptionMissing;
    usePermission(**created, std::move(permission));
    auto audio = createWithBackend({.bufferMs = 5}, std::move(*created));
    REQUIRE(audio);
    (*audio)->requestMicrophone();
    (*audio)->update(0.01);
    CHECK(countEvents((*audio)->takeEvents(), EventType::MicPermissionChanged) == 1);
    CHECK((*audio)->microphonePermission() == MicPermission::UsageDescriptionMissing);
    const auto capture = (*audio)->openCapture();
    REQUIRE_FALSE(capture);
    CHECK(capture.error().exitCode == 3);
}

TEST_CASE("miniaudio Null: suspend and resume") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    Pulled pulled;
    std::vector<BackendEvent> events;
    REQUIRE(backend.openOutput(outputInto(pulled)));
    CHECK(waitFor([&] { return pulled.frames > 0; }));
    backend.suspend();
    pulled.forbidden = true;
    for (int i = 0; i < 5; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        backend.poll(1, events);
    }
    CHECK(events.empty()); // stopped by us: not lost
    REQUIRE(backend.openOutput(outputInto(pulled))); // a device that is opened now does not start
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    CHECK(pulled.wrongCalls == 0);
    pulled.forbidden = false;
    const uint64_t before = pulled.frames;
    backend.resume();
    CHECK(waitFor([&] { return pulled.frames > before; }));
    backend.poll(1, events);
    CHECK(events.empty());
    backend.resume(); // no effect
    backend.closeOutput();
    backend.suspend();
    backend.resume();
}

// A device that was stopped is never started again: whatever it met while it stopped, nothing of it is left (plan F17, closing
// batch 3). So resume opens a new one, for the same choice of output.
TEST_CASE("miniaudio Null: resume opens the chosen output again, and the sound goes on") {
    static int opens, starts;
    static bool refuse;
    static decltype(ma_backend_callbacks::onDeviceInit) nullInit;
    static decltype(ma_backend_callbacks::onDeviceStart) nullStart;
    makeExact();
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    ScriptedSystem system(backend);
    system.add(ma_device_type_playback, "Default", true, "one");
    system.add(ma_device_type_playback, "Chosen", false, "two");
    Pulled pulled;
    REQUIRE(backend.openOutput(outputInto(pulled)));
    ma_context& context = *openDevice(backend, DeviceKind::Output)->pContext;
    backend.closeOutput();
    nullInit = context.callbacks.onDeviceInit;
    nullStart = context.callbacks.onDeviceStart;
    opens = starts = 0;
    refuse = false;
    context.callbacks.onDeviceInit = [](ma_device* d, const ma_device_config* c, ma_device_descriptor* out, ma_device_descriptor* in) {
        opens += !refuse;
        return refuse ? MA_NO_DEVICE : nullInit(d, c, out, in);
    };
    context.callbacks.onDeviceStart = [](ma_device* d) {
        ++starts;
        return nullStart(d);
    };

    auto audio = createWithBackend({.bufferMs = 5}, std::move(*created), false);
    REQUIRE(audio);
    const auto outputs = (*audio)->devices(DeviceKind::Output);
    REQUIRE(outputs.size() == 2);
    REQUIRE((*audio)->setOutputDevice(outputs[1].id));
    const auto voice = (*audio)->play(makePcm(**audio, std::vector<float>(4800, 0.25f)), {.loop = true});
    REQUIRE(voice);
    CHECK(waitFor([&] { return (*audio)->clock() > 1000; }));
    CHECK(opens == 2);
    (void)(*audio)->takeEvents();

    double resumeMs = 0;
    for (int round = 0; round < 3; ++round) {
        CAPTURE(round);
        (*audio)->suspend();
        CHECK(openDevice(backend, DeviceKind::Output) == nullptr); // closed, not only stopped
        const uint64_t at = (*audio)->clock();
        updates(**audio, 5);
        CHECK((*audio)->clock() == at);
        const auto start = std::chrono::steady_clock::now();
        (*audio)->resume();
        resumeMs = std::max(resumeMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        CHECK((*audio)->state() == DeviceState::Running);
        CHECK(opens == 3 + round);
        CHECK(starts == opens); // each device once
        ma_device* device = openDevice(backend, DeviceKind::Output);
        REQUIRE(device);
        CHECK(deviceIdText(ma_backend_null, device->playback.id) == outputs[1].id);
        CHECK(waitFor([&] { return (*audio)->clock() > at; }));
        updates(**audio, 5);
        CHECK((*audio)->voiceState(*voice) == VoiceState::Playing);
        CHECK(countEvents((*audio)->takeEvents(), EventType::OutputLost) == 0);
    }

    MESSAGE("resume: at most ", resumeMs, " ms"); // the caller waits for it

    (*audio)->suspend();
    refuse = true; // the output does not open again
    (*audio)->resume();
    CHECK(openDevice(backend, DeviceKind::Output) == nullptr);
    const uint64_t at = (*audio)->clock();
    updates(**audio, 10);
    CHECK((*audio)->state() == DeviceState::NoDevice);
    CHECK((*audio)->clock() > at); // the clock runs on without a device
    CHECK((*audio)->voiceState(*voice) == VoiceState::Playing);
    CHECK(countEvents((*audio)->takeEvents(), EventType::OutputLost) == 1);
    refuse = false;
    updates(**audio, 200); // more than a poll of the list
    CHECK((*audio)->state() == DeviceState::Running);
    CHECK(countEvents((*audio)->takeEvents(), EventType::OutputChanged) == 1);
}

TEST_CASE("miniaudio Null: an output that is opened while suspended starts with resume, or its refusal comes then") {
    static bool refuse;
    static decltype(ma_backend_callbacks::onDeviceInit) nullInit;
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    Pulled pulled;
    std::vector<BackendEvent> events;
    REQUIRE(backend.openOutput(outputInto(pulled)));
    ma_context& context = *openDevice(backend, DeviceKind::Output)->pContext;
    refuse = false;
    nullInit = context.callbacks.onDeviceInit;
    context.callbacks.onDeviceInit = [](ma_device* d, const ma_device_config* c, ma_device_descriptor* out, ma_device_descriptor* in) {
        return refuse ? MA_NO_DEVICE : nullInit(d, c, out, in);
    };
    backend.suspend();
    refuse = true;
    CHECK_FALSE(backend.openOutput(outputInto(pulled))); // told at once, not at resume
    refuse = false;
    backend.resume(); // nothing is chosen
    CHECK(openDevice(backend, DeviceKind::Output) == nullptr);
    backend.poll(0, events);
    CHECK(events.empty());

    backend.suspend();
    REQUIRE(backend.openOutput(outputInto(pulled)));
    backend.closeOutput();
    backend.resume(); // closed meanwhile
    CHECK(openDevice(backend, DeviceKind::Output) == nullptr);

    backend.suspend();
    REQUIRE(backend.openOutput(outputInto(pulled)));
    const uint64_t before = pulled.frames;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(pulled.frames == before);
    backend.resume();
    CHECK(waitFor([&] { return pulled.frames > before; }));
    backend.suspend();
    refuse = true;
    backend.resume();
    backend.resume(); // no effect
    backend.poll(0, events);
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == BackendEvent::Type::OutputStopped);
}

// The signal of such a stop stays in the ma_device. After suspend and resume the next ma_device_stop would take it, not wait, and
// write beside the thread of the device. So a device that stopped by itself is never started again.
TEST_CASE("miniaudio Null: a device that stopped by itself before suspend is lost, not started again") {
    static std::atomic<bool> unplugged;
    static decltype(ma_backend_callbacks::onDeviceWrite) nullWrite;
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    ScriptedSystem system(backend);
    system.add(ma_device_type_playback, "Output", true);
    Pulled pulled;
    REQUIRE(backend.openOutput(outputInto(pulled)));
    ma_context& context = *openDevice(backend, DeviceKind::Output)->pContext;
    backend.closeOutput();
    nullWrite = context.callbacks.onDeviceWrite;
    context.callbacks.onDeviceWrite = [](ma_device* d, const void* frames, ma_uint32 count, ma_uint32* written) {
        return unplugged ? MA_IO_ERROR : nullWrite(d, frames, count, written);
    };
    for (const auto [polledWhileSuspended, notifies] : {std::pair{true, true}, {false, true}, {true, false}, {false, false}}) {
        CAPTURE(polledWhileSuspended);
        CAPTURE(notifies);
        unplugged = false;
        const uint64_t before = pulled.frames;
        // Opened under another name the device takes the way of WASAPI and ALSA, where only its state tells the stop.
        system.call(notifies ? ma_backend_null : ma_backend_alsa);
        const auto opened = backend.openOutput(outputInto(pulled, notifies ? "null:00" : "alsa:00"));
        system.call(ma_backend_null);
        REQUIRE(opened);
        CHECK(waitFor([&] { return pulled.frames > before; }));
        unplugged = true;
        ma_device* device = openDevice(backend, DeviceKind::Output);
        REQUIRE(waitFor([&] { return ma_device_get_state(device) == ma_device_state_stopped; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(20)); // its signal comes right after the state
        unplugged = false;                                          // it would start again

        std::vector<BackendEvent> events;
        backend.suspend();
        if (polledWhileSuspended) {
            backend.poll(0, events);
        }
        backend.resume();
        device = openDevice(backend, DeviceKind::Output);
        CHECK(device == nullptr);
        if (device) { // what goes wrong then: ma_device_stop returns while the device still stops
            const uint64_t at = pulled.frames;
            CHECK(waitFor([&] { return pulled.frames > at; }));
            backend.suspend();
            CHECK(ma_device_get_state(device) == ma_device_state_stopped);
        }
        backend.poll(0, events);
        REQUIRE(events.size() == 1);
        CHECK(events[0].type == BackendEvent::Type::OutputStopped);
    }
}

// miniaudio's stop returns too early when the device had stopped by itself before: the signal of that stop is still there.
TEST_CASE("miniaudio Null: suspend waits for the last call, also after a stop that nobody waited for") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    std::atomic<bool> inside{false};
    OutputRequest request{.device = {},
                          .sampleRate = 48000,
                          .channels = 2,
                          .bufferMs = 5,
                          .fn =
                              [](void* user, float*, uint32_t) noexcept {
                                  auto& flag = *static_cast<std::atomic<bool>*>(user);
                                  flag = true;
                                  // Busy, not asleep: RealtimeSanitizer reports a sleep in a device callback.
                                  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
                                  while (std::chrono::steady_clock::now() < end) {
                                  }
                                  flag = false;
                              },
                          .user = &inside};
    REQUIRE(backend.openOutput(request));
    REQUIRE(ma_event_signal(&openDevice(backend, DeviceKind::Output)->stopEvent) == MA_SUCCESS);
    CHECK(waitFor([&] { return inside.load(); }));
    backend.suspend();
    CHECK_FALSE(inside);
    backend.closeOutput();
}

TEST_CASE("miniaudio Null: the microphone gives zeros, and only openCapture opens it") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    IBackend& backend = **created;
    std::vector<BackendEvent> events;
    const auto poll = [&] {
        events.clear();
        backend.poll(0, events); // no time passes: the permission of this PC does not matter
        return events.size();
    };
    Pulled heard;
    REQUIRE(backend.openCapture(captureInto(heard)));
    REQUIRE(poll() == 1);
    CHECK(events[0].type == BackendEvent::Type::CaptureStarted);
    CHECK(events[0].text == "none");
    CHECK(waitFor([&] { return heard.frames > 4410; }));
    backend.suspend(); // the output only
    const uint64_t before = heard.frames;
    CHECK(waitFor([&] { return heard.frames > before; }));
    backend.closeCapture();
    heard.forbidden = true;
    CHECK(heard.loudSamples == 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(heard.wrongCalls == 0);
    CHECK(poll() == 0);

    heard.forbidden = false; // closed before the event was fetched: it is dropped, nobody can tell whose it is
    REQUIRE(backend.openCapture(captureInto(heard)));
    backend.closeCapture();
    CHECK(poll() == 0);
    REQUIRE(backend.openCapture(captureInto(heard, "no id")));
    backend.requestMicrophone();
    backend.closeCapture();
    REQUIRE(poll() == 1);
    CHECK(events[0].type == BackendEvent::Type::Permission);
    heard.forbidden = true;

    REQUIRE(backend.openCapture(captureInto(heard, "no id"))); // never another microphone than the named one
    REQUIRE(poll() == 1);
    CHECK(events[0].type == BackendEvent::Type::CaptureFailed);
    CHECK(events[0].failure == CaptureFailure::NoDevice);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(heard.wrongCalls == 0);

    backend.requestMicrophone();
    REQUIRE(poll() == 1);
    CHECK(events[0].type == BackendEvent::Type::Permission);
    CHECK(poll() == 0);
}

// ---------------------------------------------------------------------------------- MaBackend with the session of iOS

namespace {

struct ScriptedSession final : DeviceSession {
    std::vector<Notice> notices;
    ma_result answer = MA_SUCCESS; // of activate
    bool active = false;
    Use use = Use::Playback;
    int activations = 0;
    ma_result activate(Use u) override {
        ++activations;
        if (answer == MA_SUCCESS) {
            use = u;
            active = true;
        }
        return answer;
    }
    void setUse(Use u) override { use = u; }
    void deactivate() override { active = false; }
    std::vector<Notice> take() override { return std::exchange(notices, {}); }
};
using Notice = DeviceSession::Notice;
using Use = DeviceSession::Use;

// An Audio on miniaudio's Null backend, as on iOS: the lists have the device of the route, and none is the default.
struct Phone {
    explicit Phone(ma_result answer = MA_SUCCESS) {
        const BlockHardware open("");
        auto created = createSystemBackend({});
        REQUIRE(created);
        backend = created->get();
        system.emplace(*backend);
        system->add(ma_device_type_playback, "Speaker", false, "speaker");
        system->add(ma_device_type_capture, "Microphone", false, "mic");
        auto s = std::make_unique<ScriptedSession>();
        session = s.get();
        session->answer = answer;
        useSession(*backend, std::move(s));
        usePermission(*backend, std::make_unique<ScriptedPermission>());
        auto made = createWithBackend({.bufferMs = 5}, std::move(*created), false);
        REQUIRE(made);
        audio = std::move(*made);
        CHECK(audio->state() == (answer == MA_SUCCESS ? DeviceState::Running : DeviceState::NoDevice));
        CHECK(session->active == (answer == MA_SUCCESS));
    }
    bool plays() { // the clock is that of the device
        const uint64_t at = audio->clock();
        return openDevice(*backend, DeviceKind::Output) && waitFor([&] { return audio->clock() > at; });
    }
    void interrupt() { // Core Audio stops the devices itself, perhaps before the notice comes
        for (const DeviceKind kind : {DeviceKind::Output, DeviceKind::Input}) {
            if (ma_device* device = openDevice(*backend, kind)) {
                REQUIRE(ma_device_stop(device) == MA_SUCCESS);
            }
        }
        session->notices.push_back(Notice::Interrupted);
        session->answer = MA_BUSY;
        session->active = false;
    }
    IBackend* backend = nullptr; // of `audio`
    std::optional<ScriptedSystem> system;
    ScriptedSession* session = nullptr; // of `backend`
    std::unique_ptr<Audio> audio;
};

} // namespace

TEST_CASE("iOS: the system chooses the devices, and the session allows the microphone only while it is open") {
    Phone phone;
    CHECK(openDevice(*phone.backend, DeviceKind::Output)->playback.pID == nullptr);
    CHECK(phone.session->use == Use::Playback);
    auto mic = phone.audio->openCapture();
    REQUIRE(mic);
    REQUIRE(openDevice(*phone.backend, DeviceKind::Input));
    CHECK(openDevice(*phone.backend, DeviceKind::Input)->capture.pID == nullptr);
    CHECK(phone.session->use == Use::PlayAndRecord);
    phone.audio->update(0.01);
    CHECK((*mic)->state() == CaptureState::Running);
    REQUIRE(phone.audio->setOutputDevice(phone.audio->devices(DeviceKind::Output).at(0).id)); // no effect: iOS has the choice
    CHECK(openDevice(*phone.backend, DeviceKind::Output)->playback.pID == nullptr);
    CHECK(phone.session->use == Use::PlayAndRecord);

    SUBCASE("closed") { phone.audio->closeCapture(*mic); }
    SUBCASE("the device stops by itself") {
        REQUIRE(ma_device_stop(openDevice(*phone.backend, DeviceKind::Input)) == MA_SUCCESS);
        phone.audio->update(0.01);
        CHECK((*mic)->failure() == CaptureFailure::DeviceLost);
    }
    CHECK(openDevice(*phone.backend, DeviceKind::Input) == nullptr);
    CHECK(phone.session->use == Use::Playback);
    CHECK(phone.session->active);
    CHECK(phone.plays());
}

TEST_CASE("iOS: a microphone that does not open") {
    Phone phone;
    const auto refused = [&](const CaptureDesc& desc) {
        const auto mic = phone.audio->openCapture(desc);
        REQUIRE(mic);
        phone.audio->update(0.01);
        CHECK(openDevice(*phone.backend, DeviceKind::Input) == nullptr);
        CHECK(phone.session->use == Use::Playback);
        const CaptureFailure failure = (*mic)->failure();
        phone.audio->closeCapture(*mic);
        return failure;
    };
    CHECK(refused({.device = "null:01"}) == CaptureFailure::NoDevice); // named, and not in the route
    phone.session->answer = MA_BUSY;
    CHECK(refused({}) == CaptureFailure::DeviceBusy);
    CHECK(phone.plays());
}

TEST_CASE("iOS: suspend gives the sound of the device back, but not under an open microphone") {
    Phone phone;
    phone.audio->suspend();
    CHECK_FALSE(phone.session->active);
    phone.audio->resume();
    CHECK(phone.session->active);
    CHECK(phone.plays());
    const auto mic = phone.audio->openCapture();
    REQUIRE(mic);
    phone.audio->suspend();
    CHECK(phone.session->active);
    phone.audio->closeCapture(*mic);
    CHECK_FALSE(phone.session->active);
    phone.audio->resume();
    CHECK(phone.plays());
}

TEST_CASE("iOS: an interruption stops the output until it is over, and ends the microphone") {
    Phone phone;
    Audio& audio = *phone.audio;
    const auto mic = audio.openCapture();
    REQUIRE(mic);
    audio.update(0.01);
    (void)audio.takeEvents();

    phone.interrupt();
    audio.update(0.01);
    CHECK(audio.state() == DeviceState::Suspended);
    CHECK((*mic)->state() == CaptureState::Failed);
    CHECK((*mic)->failure() == CaptureFailure::DeviceLost);
    for (const DeviceKind kind : {DeviceKind::Output, DeviceKind::Input}) {
        CHECK(openDevice(*phone.backend, kind) == nullptr);
    }
    const uint64_t at = audio.clock();
    updates(audio, 130); // with polls of the list
    CHECK(audio.state() == DeviceState::Suspended);
    CHECK(audio.clock() == at);
    auto events = audio.takeEvents();
    CHECK(countEvents(events, EventType::StateChanged) == 1);
    CHECK(countEvents(events, EventType::CaptureFailed) == 1);
    CHECK(countEvents(events, EventType::OutputLost) == 0);

    SUBCASE("over") {
        phone.session->answer = MA_SUCCESS;
        phone.session->notices = {Notice::MayGoOn};
        audio.update(0.01);
    }
    SUBCASE("over, but the system still refuses for a while") {
        phone.session->notices = {Notice::MayGoOn};
        audio.update(0.01);
        CHECK(audio.state() == DeviceState::Suspended);
        phone.session->answer = MA_SUCCESS;
        const int asked = phone.session->activations;
        updates(audio, 50); // not in every frame
        CHECK(phone.session->activations == asked);
        updates(audio, 15);
    }
    SUBCASE("nobody says that it is over: the host asks") {
        phone.session->answer = MA_SUCCESS;
        updates(audio, 130);
        CHECK(audio.state() == DeviceState::Suspended);
        audio.resume();
        audio.update(0);
    }
    CHECK(audio.state() == DeviceState::Running);
    CHECK(phone.plays());
    updates(audio, 130);
    CHECK(openDevice(*phone.backend, DeviceKind::Input) == nullptr);
    CHECK(phone.session->use == Use::Playback);
    events = audio.takeEvents();
    CHECK(countEvents(events, EventType::StateChanged) == 1);
    CHECK(countEvents(events, EventType::OutputLost) == 0);
    CHECK(countEvents(events, EventType::CaptureFailed) == 0);
}

TEST_CASE("iOS: an interruption, special cases") {
    Phone phone;
    Audio& audio = *phone.audio;
    SUBCASE("the host suspended before; its own suspend outlives it") {
        audio.suspend();
        phone.interrupt();
        audio.update(0.01);
        phone.session->answer = MA_SUCCESS;
        phone.session->notices = {Notice::MayGoOn};
        audio.update(0.01);
        CHECK(audio.state() == DeviceState::Suspended);
        CHECK(openDevice(*phone.backend, DeviceKind::Output) == nullptr);
        CHECK_FALSE(phone.session->active);
        audio.resume();
        CHECK(audio.state() == DeviceState::Running);
    }
    SUBCASE("the app comes to the front without one: nothing happens") {
        const ma_device* before = openDevice(*phone.backend, DeviceKind::Output);
        phone.session->notices = {Notice::MayGoOn};
        audio.update(0.01);
        CHECK(openDevice(*phone.backend, DeviceKind::Output) == before);
        CHECK(countEvents(audio.takeEvents(), EventType::StateChanged) == 0);
    }
    SUBCASE("begin and end in one update") { // the media server of the system started again
        phone.interrupt();
        phone.session->answer = MA_SUCCESS;
        phone.session->notices.push_back(Notice::MayGoOn);
        audio.update(0.01);
        CHECK(audio.state() == DeviceState::Running);
        CHECK(countEvents(audio.takeEvents(), EventType::OutputLost) == 0);
    }
    SUBCASE("a microphone that is asked for while it lasts") {
        phone.interrupt();
        audio.update(0.01);
        const int asked = phone.session->activations;
        const auto mic = audio.openCapture();
        REQUIRE(mic);
        audio.update(0.01);
        CHECK((*mic)->failure() == CaptureFailure::DeviceBusy);
        CHECK(phone.session->activations == asked); // it would end the other app's sound
        phone.session->answer = MA_SUCCESS;
        phone.session->notices = {Notice::MayGoOn};
        audio.update(0.01);
        CHECK(audio.state() == DeviceState::Running);
    }
    CHECK(phone.plays());
}

TEST_CASE("iOS: after an interruption the output does not open") {
    static bool refuse;
    static decltype(ma_backend_callbacks::onDeviceInit) nullInit;
    Phone phone;
    Audio& audio = *phone.audio;
    ma_context& context = *openDevice(*phone.backend, DeviceKind::Output)->pContext;
    nullInit = context.callbacks.onDeviceInit;
    context.callbacks.onDeviceInit = [](ma_device* d, const ma_device_config* c, ma_device_descriptor* out, ma_device_descriptor* in) {
        return refuse ? MA_NO_DEVICE : nullInit(d, c, out, in);
    };
    refuse = true;
    phone.interrupt();
    audio.update(0.01);
    phone.session->answer = MA_SUCCESS;
    phone.session->notices = {Notice::MayGoOn};
    audio.update(0.01);
    CHECK(audio.state() == DeviceState::NoDevice);
    CHECK(countEvents(audio.takeEvents(), EventType::OutputLost) == 1);
    refuse = false;
    updates(audio, 200); // more than a poll of the list
    CHECK(audio.state() == DeviceState::Running);
    CHECK(phone.plays());
}

TEST_CASE("iOS: the program starts during a phone call") { // the system tells no beginning of it
    Phone phone(MA_BUSY);
    updates(*phone.audio, 130);
    CHECK(phone.audio->state() == DeviceState::NoDevice);
    phone.session->answer = MA_SUCCESS;
    updates(*phone.audio, 200); // more than a poll of the list
    CHECK(phone.audio->state() == DeviceState::Running);
    CHECK(phone.plays());
}

TEST_CASE("iOS: the route changes") {
    Phone phone;
    Audio& audio = *phone.audio;
    const auto mic = audio.openCapture();
    REQUIRE(mic);
    audio.update(0.01);
    (void)audio.takeEvents();
    phone.session->notices = {Notice::RouteChanged}; // our own change of the category: the same devices
    audio.update(0.01);
    CHECK(audio.takeEvents().empty());
    CHECK((*mic)->state() == CaptureState::Running);

    phone.system->list.clear(); // headphones without a microphone
    phone.system->add(ma_device_type_playback, "Headphones", false, "headphones");
    phone.system->add(ma_device_type_capture, "Microphone", false, "mic");
    phone.session->notices = {Notice::RouteChanged};
    const ma_device* before = openDevice(*phone.backend, DeviceKind::Output);
    updates(audio, 130);
    CHECK(textsOf(audio.takeEvents(), EventType::OutputChanged) == Texts{"Headphones"});
    CHECK(openDevice(*phone.backend, DeviceKind::Output) == before); // the system has moved it
    CHECK((*mic)->state() == CaptureState::Running);

    phone.system->list.clear();
    phone.system->add(ma_device_type_playback, "Headset", false, "headset");
    phone.system->add(ma_device_type_capture, "Microphone of the headset", false, "headset-mic");
    phone.session->notices = {Notice::RouteChanged};
    audio.update(0.01);
    const auto events = audio.takeEvents();
    CHECK(textsOf(events, EventType::OutputChanged) == Texts{"Headset"});
    CHECK(textsOf(events, EventType::CaptureFailed) == Texts{"microphone: device lost"}); // never another one in silence
    CHECK(openDevice(*phone.backend, DeviceKind::Input) == nullptr);
    CHECK(phone.session->use == Use::Playback);
    CHECK(phone.plays());
}

#endif // __EMSCRIPTEN__

TEST_CASE("Output::Null: closeCapture drops the refusal that nobody has fetched") {
    const auto backend = createNullBackend(48000, 2);
    Pulled heard;
    std::vector<BackendEvent> events;
    REQUIRE(backend->openCapture(captureInto(heard)));
    backend->requestMicrophone();
    backend->closeCapture();
    backend->poll(0, events);
    REQUIRE(events.size() == 1);
    CHECK(events[0].type == BackendEvent::Type::Permission);
}

#ifndef __EMSCRIPTEN__
TEST_CASE("miniaudio Null: a whole Audio, and an output id that is none") {
    const BlockHardware open("");
    auto created = createSystemBackend({});
    REQUIRE(created);
    Pulled pulled;
    CHECK((*created)->openOutput(outputInto(pulled, "wasapi:00")).error().exitCode == 3);

    for (int i = 0; i < 5; ++i) {
        auto audio = Audio::create({.channels = i % 2 ? 6u : 2u, .bufferMs = 5});
        REQUIRE(audio);
        CHECK((*audio)->state() == DeviceState::Running);
        CHECK(waitFor([&] {
            (*audio)->update(0.001);
            return (*audio)->clock() > 1000;
        }));
        (*audio)->suspend();
        const uint64_t at = (*audio)->clock();
        updates(**audio, 5);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        CHECK((*audio)->clock() == at);
        (*audio)->resume();
        CHECK(waitFor([&] { return (*audio)->clock() > at; }));
        CHECK(countEvents((*audio)->takeEvents(), EventType::OutputLost) == 0);
    }
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
}
#endif

TEST_SUITE_END();

// Needs the mixer of Task 2 and the microphone of Task 6; Task 8 registers the suite.
TEST_SUITE_BEGIN("audio.e2e.device");

TEST_CASE("loss and return") {
    makeExact();
    auto [audio, fake] = make();
    REQUIRE(audio);
    const auto voice = audio->play(makePcm(*audio, std::vector<float>(48000 * 4, 0.25f)));
    REQUIRE(voice);
    REQUIRE(audio->openCapture());
    audio->update(0);
    (void)fake->pull(1024);
    audio->update(0);
    REQUIRE(audio->voiceState(*voice) == VoiceState::Playing);
    (void)audio->takeEvents();

    fake->loseOutput(); // both in one poll
    fake->loseCapture();
    fake->changeList({});
    audio->update(1.0 / 60.0);
    std::vector<Event> events = audio->takeEvents();
    CHECK(audio->state() == DeviceState::NoDevice);
    const auto before = audio->position(*voice);
    REQUIRE(before);
    updates(*audio, 60);
    const auto after = audio->position(*voice);
    REQUIRE(after);
    CHECK(std::abs(static_cast<double>(*after - *before) - 48000) <= 128);
    CHECK(audio->voiceState(*voice) == VoiceState::Playing);
    for (Event& e : audio->takeEvents()) {
        events.push_back(std::move(e));
    }
    CHECK(countEvents(events, EventType::OutputLost) == 1);
    CHECK(countEvents(events, EventType::CaptureFailed) == 1);
    CHECK(textsOf(events, EventType::CaptureFailed) == Texts{"microphone: device lost"});
    CHECK(countEvents(events, EventType::VoiceEnded) == 0);

    fake->changeList({kOut3});
    updates(*audio, 3);
    CHECK(audio->state() == DeviceState::Running);
    CHECK(countEvents(audio->takeEvents(), EventType::OutputChanged) == 1);
    const std::vector<float> out = fake->pull(256);
    REQUIRE(out.size() == 512);
    CHECK(out.back() == 0.25f);
    CHECK(fake->captureOpens == 1); // the microphone does not open again by itself
}

TEST_SUITE_END();
