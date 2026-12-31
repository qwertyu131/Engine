// Microphone capture (plan F17 Task 6). The test is the microphone: FakeBackend::feed calls the capture function with computed
// signals. No device is opened and nothing is played. The suite audio.e2e.capture hears the monitor through the mixer (Task 8
// registers it).
#include <doctest/doctest.h>

#include "FakeBackend.h"
#include "Microphone.h" // apps/audio_lab

#include "audio/WavWriter.h"
#include "audio/rt/Monitor.h"
#include "core/CVar.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>
#else
#include <csignal>
#include <sys/resource.h>
#endif

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

namespace {

namespace fs = std::filesystem;

struct TempDir {
    TempDir() {
        static std::atomic<int> count{0};
        path = fs::temp_directory_path() / ("eng_f17_capture_" +
                                            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "_" +
                                            std::to_string(count++));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    fs::path path;
};

// CHECK((a == b)) on long vectors: with one pair of parentheses doctest makes a text of every value, which takes seconds.

std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

std::vector<char> bytesOf(const fs::path& path) {
    // From the front to the end, not up to a size that was asked before: in a file that grows, the samples that the header counts
    // are there when the header is.
    std::ifstream in(path, std::ios::binary);
    REQUIRE(in);
    std::vector<char> bytes;
    for (std::streamsize got = 1; got > 0;) {
        const size_t old = bytes.size();
        bytes.resize(old + (1 << 16));
        in.read(bytes.data() + old, 1 << 16);
        got = in.gcount();
        bytes.resize(old + static_cast<size_t>(got));
    }
    return bytes;
}

// A reader of its own, so an error in the writer cannot hide behind the same error in a decoder. It believes the sizes in the header.
struct Wav {
    bool ok = false;
    uint32_t tag = 0, channels = 0, sampleRate = 0, bits = 0, riffSize = 0, factFrames = 0;
    std::vector<float> samples;
};
template <class T>
T valueAt(const std::vector<char>& bytes, size_t at) {
    T v{};
    if (at + sizeof(T) > bytes.size()) { // no REQUIRE: this runs for every sample
        FAIL("the file ends early");
    }
    std::memcpy(&v, bytes.data() + at, sizeof(T));
    return v;
}
Wav readWav(const std::vector<char>& bytes) {
    Wav wav;
    if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        return wav;
    }
    wav.riffSize = valueAt<uint32_t>(bytes, 4);
    const size_t end = size_t{8} + wav.riffSize;
    REQUIRE(end <= bytes.size());
    for (size_t at = 12; at + 8 <= end;) {
        const auto size = valueAt<uint32_t>(bytes, at + 4);
        const std::string id(bytes.data() + at, 4);
        at += 8;
        REQUIRE(at + size <= end);
        if (id == "fmt ") {
            wav.tag = valueAt<uint16_t>(bytes, at);
            wav.channels = valueAt<uint16_t>(bytes, at + 2);
            wav.sampleRate = valueAt<uint32_t>(bytes, at + 4);
            wav.bits = valueAt<uint16_t>(bytes, at + 14);
            CHECK(valueAt<uint16_t>(bytes, at + 12) == wav.channels * wav.bits / 8);
            CHECK(valueAt<uint32_t>(bytes, at + 8) == wav.sampleRate * wav.channels * wav.bits / 8);
        } else if (id == "fact") {
            wav.factFrames = valueAt<uint32_t>(bytes, at);
        } else if (id == "data") {
            wav.ok = true;
            if (wav.bits == 32) {
                wav.samples.resize(size / 4);
                std::memcpy(wav.samples.data(), bytes.data() + at, size / 4 * 4);
            }
            for (size_t i = at; wav.bits < 32 && i + wav.bits / 8 <= at + size; i += wav.bits / 8) {
                if (wav.bits == 16) {
                    wav.samples.push_back(static_cast<float>(valueAt<int16_t>(bytes, i)) / 32768.0f);
                } else {
                    int32_t v = 0;
                    std::memcpy(reinterpret_cast<char*>(&v) + 1, bytes.data() + i, 3);
                    wav.samples.push_back(static_cast<float>(static_cast<double>(v) / 2147483648.0));
                }
            }
        }
        at += size + size % 2;
    }
    return wav;
}
Wav readWav(const fs::path& path) {
    return readWav(bytesOf(path));
}

std::vector<float> ramp(size_t count, size_t first = 1) { // first / 1024, ...
    std::vector<float> out(count);
    for (size_t i = 0; i < count; ++i) {
        out[i] = static_cast<float>(first + i) / 1024.0f;
    }
    return out;
}
std::vector<float> sine(size_t frames, double hz, float amplitude, uint64_t first = 0, double rate = 48000) {
    std::vector<float> out(frames);
    for (size_t i = 0; i < frames; ++i) {
        out[i] = amplitude * static_cast<float>(std::sin(2 * std::numbers::pi * hz * static_cast<double>(first + i) / rate));
    }
    return out;
}

std::vector<float> readAll(Capture& capture, uint32_t channels = 1) {
    std::vector<float> out(capture.available() * channels);
    CHECK(capture.read(out) == out.size() / channels);
    return out;
}

std::string deniedText() {
    std::string text = "microphone: access denied by the system";
#ifdef _WIN32
    text += " (Settings: ms-settings:privacy-microphone)";
#endif
    return text;
}

Capture* openMic(Audio& audio, const CaptureDesc& desc = {}) {
    const auto capture = audio.openCapture(desc);
    REQUIRE(capture);
    REQUIRE(*capture);
    return *capture;
}

std::vector<Event> captureEvents(Audio& audio, EventType type) {
    std::vector<Event> events = audio.takeEvents();
    std::erase_if(events, [type](const Event& e) { return e.type != type; });
    return events;
}

} // namespace

TEST_SUITE_BEGIN("audio.capture");

// ------------------------------------------------------------------------------------ opening and refusal

TEST_CASE("nothing opens the microphone but openCapture") {
    auto [audio, fake] = make({.permission = MicPermission::NotAsked});
    REQUIRE(audio);
    CVarRegistry::get().set("au.InputDevice", "mic-1", CVarSource::Code);
    (void)audio->devices(DeviceKind::Input);
    (void)audio->microphonePermission();
    audio->requestMicrophone();
    for (int i = 0; i < 600; ++i) {
        audio->update(1.0 / 60.0);
    }
    CHECK(fake->captureOpens == 0);
    CHECK(fake->permissionRequests == 1);
    CHECK(captureEvents(*audio, EventType::MicPermissionChanged).size() == 1);
    REQUIRE(audio->openCapture()); // the fake answered "Granted"
    CHECK(fake->captureOpens == 1);
    CHECK(fake->capture->desc.device == "mic-1");
    CHECK(testLogCount("Fake microphone") == 0);
    CHECK(testLogCount("mic-1") == 0);
}

TEST_CASE("refusal: before the backend is asked") {
    struct Row {
        MicPermission permission;
        std::string text;
    };
    for (const Row& row : {Row{MicPermission::Denied, deniedText()}, Row{MicPermission::Restricted, deniedText()},
                           Row{MicPermission::NotAsked, "microphone: permission was not asked; call requestMicrophone() first"},
                           Row{MicPermission::UsageDescriptionMissing,
                               "microphone: NSMicrophoneUsageDescription is missing in Info.plist"}}) {
        auto [audio, fake] = make({.permission = row.permission});
        REQUIRE(audio);
        const auto capture = audio->openCapture();
        REQUIRE_FALSE(capture);
        CHECK(capture.error().exitCode == 3);
        CHECK(capture.error().message == row.text);
        CHECK(fake->captureOpens == 0);
        CHECK(fake->permissionRequests == 0); // no prompt either
    }
}

TEST_CASE("an unknown state and a system without a permission allow the attempt") {
    for (const MicPermission permission : {MicPermission::Unknown, MicPermission::NotRequired}) {
        auto [audio, fake] = make({.permission = permission});
        REQUIRE(audio);
        CHECK(audio->openCapture());
        CHECK(fake->captureOpens == 1);
    }
}

TEST_CASE("refusal: the open call reports it, with the text of each failure") {
    struct Row {
        CaptureFailure failure;
        std::string text;
    };
    for (const Row& row :
         {Row{CaptureFailure::PermissionDenied, deniedText()},
          Row{CaptureFailure::NotAsked, "microphone: permission was not asked; call requestMicrophone() first"},
          Row{CaptureFailure::NotSecureContext, "microphone: this page is not a secure context (use https or localhost)"},
          Row{CaptureFailure::UsageDescriptionMissing, "microphone: NSMicrophoneUsageDescription is missing in Info.plist"},
          Row{CaptureFailure::NoDevice, "microphone: no input device"},
          Row{CaptureFailure::DeviceBusy, "microphone: in use by another program"},
          Row{CaptureFailure::DeviceLost, "microphone: device lost"},
          Row{CaptureFailure::Unsupported, "microphone: not supported"}}) {
        CAPTURE(row.text);
        auto [audio, fake] = make({.permission = MicPermission::Unknown});
        REQUIRE(audio);
        fake->nextOpenFails = row.failure;
        Capture* mic = openMic(*audio);
        CHECK(mic->state() == CaptureState::Opening);
        CHECK(mic->failure() == CaptureFailure::None);
        audio->update(0.01);
        audio->update(0.01);
        CHECK(mic->state() == CaptureState::Failed);
        CHECK(mic->failure() == row.failure);
        CHECK(mic->message() == row.text);
        const auto events = captureEvents(*audio, EventType::CaptureFailed);
        REQUIRE(events.size() == 1);
        CHECK(events[0].capture == mic->id());
        CHECK(events[0].text == row.text);
        CHECK(mic->startRecording({.path = "x.wav"}).error().message == row.text);
        CHECK(mic->setMonitor({}, 1).error().message == row.text);
    }
}

TEST_CASE("refusal: never answered") {
    auto [audio, fake] = make({.permission = MicPermission::NotAsked, .answerRequests = false});
    REQUIRE(audio);
    audio->requestMicrophone();
    for (int i = 0; i < 10'000; ++i) {
        audio->update(1.0 / 60.0);
    }
    CHECK(audio->microphonePermission() == MicPermission::NotAsked);
    CHECK(captureEvents(*audio, EventType::MicPermissionChanged).empty());
    CHECK_FALSE(audio->openCapture());
    CHECK(fake->captureOpens == 0);
}

TEST_CASE("refusal: never answered; destroying Audio does not wait for it") {
    // A wait costs no processor time, so this one is measured on the wall. Other programs can hold up one try, not the best of five.
    auto best = std::chrono::steady_clock::duration::max();
    for (int i = 0; i < 5; ++i) {
        auto [audio, fake] = make({.permission = MicPermission::NotAsked, .answerRequests = false});
        REQUIRE(audio);
        audio->requestMicrophone();
        audio->update(0.01);
        const auto start = std::chrono::steady_clock::now();
        audio.reset();
        best = std::min(best, std::chrono::steady_clock::now() - start);
    }
    CHECK(best < std::chrono::milliseconds(500));
}

TEST_CASE("audio_lab says that the microphone is open only when it runs") {
    struct Row {
        std::string what;
        bool answered;
        std::optional<CaptureFailure> refused;
        double stoppedAfter; // Ctrl+C, in seconds
        std::vector<std::string> lines;
        std::string error;
    };
    const std::string noAnswer = "microphone: it did not start";
    for (const Row& row : {Row{"runs", true, {}, 1e9, {"microphone: OPEN", "microphone: CLOSED"}, ""},
                           Row{"refused", true, CaptureFailure::DeviceBusy, 1e9, {}, "microphone: in use by another program"},
                           Row{"never answered", false, {}, 1e9, {}, noAnswer},
                           Row{"stopped before the answer", false, {}, 1, {}, noAnswer}}) {
        CAPTURE(row.what);
        auto [audio, fake] = make();
        REQUIRE(audio);
        fake->answerOpens = row.answered;
        fake->nextOpenFails = row.refused;
        std::vector<std::string> lines;
        double waited = 0;
        {
            Microphone microphone(
                *audio,
                [&](const Microphone::Step& step) {
                    for (waited = 0; waited < row.stoppedAfter && step(waited); waited += 0.01) {
                        audio->update(0.01);
                    }
                },
                [&](const char* line) { lines.emplace_back(line); });
            const auto opened = microphone.open(std::nullopt);
            CHECK(opened.has_value() == row.error.empty());
            if (!opened) {
                CHECK(opened.error().exitCode == 3);
                CHECK(opened.error().message == row.error);
            }
        }
        CHECK(waited < 11);
        CHECK(lines == row.lines);
        CHECK(fake->captureOpens == 1);
        CHECK_FALSE(fake->capture); // closed again
    }
}

TEST_CASE("one capture at a time; its life") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio, {.device = "mic-1", .sampleRate = 44100, .channels = 2, .echoCancellation = true});
    CHECK(fake->capture->desc.device == "mic-1");
    CHECK(fake->capture->desc.sampleRate == 44100);
    CHECK(fake->capture->desc.channels == 2);
    CHECK(fake->capture->desc.echoCancellation);
    CHECK(mic->state() == CaptureState::Opening);
    CHECK(mic->id() != 0);
    const uint32_t id = mic->id();

    const auto second = audio->openCapture();
    REQUIRE_FALSE(second);
    CHECK(second.error().exitCode == 2);
    CHECK(second.error().message == "microphone: already open");

    audio->update(0.01);
    CHECK(mic->state() == CaptureState::Running);
#if ENG_AUDIO_VOICE
    CHECK(mic->appliedProcessing() == "speexdsp: echo");
#else
    CHECK(mic->appliedProcessing() == "none");
#endif
    const auto started = captureEvents(*audio, EventType::CaptureStarted);
    REQUIRE(started.size() == 1);
    CHECK(started[0].capture == id);

    audio->closeCapture(nullptr);
    CHECK(fake->captureCloses == 0);
    audio->closeCapture(mic);
    CHECK(fake->captureCloses == 1);
    mic = openMic(*audio);
    CHECK(mic->id() != id);
    CHECK(fake->captureOpens == 2);
    fake->emit({BackendEvent::Type::CaptureStarted, {}, "browser: echo, noise"});
    audio->update(0.01);
    CHECK(mic->appliedProcessing() == "browser: echo, noise");
}

TEST_CASE("setProcessing in a browser: it is asked, and its answer counts, also when it is no") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    fake->processes = true;
    fake->answerOpens = false;
    Capture* mic = openMic(*audio);
    REQUIRE(mic->setProcessing({.noiseSuppression = true, .autoGain = true})); // before the microphone runs
    CHECK(mic->appliedProcessing() == "none");
    fake->emit({BackendEvent::Type::CaptureStarted, {}, "browser: noise, gain"});
    audio->update(0.01);
    CHECK(mic->appliedProcessing() == "browser: noise, gain");

    REQUIRE(mic->setProcessing({}));
    audio->update(0.01);
    CHECK(mic->appliedProcessing() == "browser: noise, gain"); // no answer yet
    fake->emit({BackendEvent::Type::CaptureStarted, {}, "browser: noise"}); // it does only a part of it
    audio->update(0.01);
    CHECK(mic->appliedProcessing() == "browser: noise");
    CHECK(fake->asked == std::vector<MicProcessing>{{.noiseSuppression = true, .autoGain = true}, {}});
    CHECK(countEvents(audio->takeEvents(), EventType::CaptureStarted) == 1); // it started once
    CHECK(fake->captureOpens == 1);
    CHECK(fake->captureCloses == 0);

    const std::vector<float> signal(480, 0.25f); // the library itself does nothing to it
    fake->feed(signal);
    std::vector<float> out(480);
    CHECK(mic->read(out) == 480);
    CHECK(out == signal);
}

TEST_CASE("setProcessing after the end of the microphone, and in a program that has no processing") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    audio->update(0.01);
    CHECK(mic->setProcessing({}));
#if !ENG_AUDIO_VOICE
    const auto none = mic->setProcessing({.noiseSuppression = true});
    REQUIRE_FALSE(none);
    CHECK(none.error().exitCode == 3);
    CHECK(none.error().message == "microphone: this program cannot process it (it was built without ENG_AUDIO_VOICE)");
#endif
    CHECK(mic->appliedProcessing() == "none");
    fake->loseCapture();
    audio->update(0.01);
    const auto late = mic->setProcessing({});
    REQUIRE_FALSE(late);
    CHECK(late.error().exitCode == 3);
    CHECK(late.error().message == "microphone: device lost");
}

TEST_CASE("events of a closed capture do not reach the next one") {
    for (const char* left : {"started", "refused", "failed", "lost"}) {
        CAPTURE(left);
        const std::string name = left;
        auto [audio, fake] = make();
        REQUIRE(audio);
        fake->answerOpens = name == "started";
        if (name == "refused") {
            fake->nextOpenFails = CaptureFailure::DeviceBusy;
        }
        Capture* old = openMic(*audio);
        if (name == "failed") {
            fake->failCapture(CaptureFailure::PermissionDenied);
        } else if (name == "lost") {
            fake->loseCapture();
        }
        audio->requestMicrophone(); // its answer belongs to no capture
        audio->closeCapture(old);   // before an update has fetched the event

        fake->answerOpens = false;
        Capture* mic = openMic(*audio);
        audio->update(0.01);
        audio->update(0.01);
        CHECK(mic->state() == CaptureState::Opening);
        CHECK(mic->failure() == CaptureFailure::None);
        CHECK(fake->capture);
        const auto events = audio->takeEvents();
        CHECK(countEvents(events, EventType::CaptureStarted) == 0);
        CHECK(countEvents(events, EventType::CaptureFailed) == 0);
        CHECK(countEvents(events, EventType::MicPermissionChanged) == 1);

        fake->emit({BackendEvent::Type::CaptureStarted, {}, {}}); // its own
        audio->update(0.01);
        CHECK(mic->state() == CaptureState::Running);
    }
}

TEST_CASE("bad descriptions, no devices, an unknown device in the ini") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    for (const CaptureDesc& desc :
         {CaptureDesc{.sampleRate = 7999}, CaptureDesc{.sampleRate = 192001}, CaptureDesc{.channels = 0}, CaptureDesc{.channels = 3},
          CaptureDesc{.ringSeconds = 0}, CaptureDesc{.ringSeconds = nan}, CaptureDesc{.ringSeconds = 61}}) {
        const auto capture = audio->openCapture(desc);
        REQUIRE_FALSE(capture);
        CHECK(capture.error().exitCode == 2);
    }
    CHECK(fake->captureOpens == 0);

    CVarRegistry::get().set("au.InputDevice", "gone-7", CVarSource::Code);
    openMic(*audio);
    CHECK(fake->capture->desc.device.empty()); // the default
    CHECK(testLogCount("au.InputDevice") == 1);
    CHECK(testLogCount("gone-7") == 0);

    auto offline = Audio::create({.output = Output::Offline});
    REQUIRE(offline);
    const auto none = (*offline)->openCapture();
    REQUIRE_FALSE(none);
    CHECK(none.error().exitCode == 3);
    CHECK(none.error().message == "microphone: no input device");
}

// -------------------------------------------------------------------------------------- reading and level

TEST_CASE("read gives the same values in order") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    const auto signal = ramp(1000);
    std::vector<float> heard;
    size_t at = 0;
    for (const size_t part : {7, 480, 513}) {
        fake->feed(std::span(signal).subspan(at, part));
        at += part;
        CHECK(mic->available() == part);
        std::vector<float> out(5);
        CHECK(mic->read(out) == 5);
        heard.insert(heard.end(), out.begin(), out.end());
        const auto rest = readAll(*mic);
        heard.insert(heard.end(), rest.begin(), rest.end());
    }
    CHECK((heard == signal));
    std::vector<float> none(16);
    CHECK(mic->read(none) == 0);
    CHECK(mic->overruns() == 0);
}

TEST_CASE("read copies whole frames of a stereo microphone") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio, {.channels = 2});
    const auto signal = ramp(20);
    fake->feed(signal);
    CHECK(mic->available() == 10);
    std::vector<float> out(7, 9.0f);
    CHECK(mic->read(out) == 3);
    CHECK(std::vector(out.begin(), out.begin() + 6) == std::vector(signal.begin(), signal.begin() + 6));
    CHECK(out[6] == 9.0f);
}

TEST_CASE("overrun: the newest frames are lost and counted") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio, {.ringSeconds = 0.01f});
    const auto signal = ramp(1000);
    fake->feed(signal);
    CHECK(mic->available() == 480);
    CHECK(mic->overruns() == 520);
    CHECK((readAll(*mic) == std::vector(signal.begin(), signal.begin() + 480)));
}

TEST_CASE("level: the last 50 ms, and nothing after the end") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    audio->update(0.01);
    fake->feed(sine(4800, 440, 0.5f));
    CHECK(std::abs(mic->level().peak - 0.5f) <= 0.001f);
    CHECK(std::abs(mic->level().rms - 0.35355f) <= 0.002f);
    fake->feed(std::vector<float>(4800, 0.0f));
    CHECK(mic->level().peak < 1e-4f);
    CHECK(mic->level().rms < 1e-4f);
    fake->feed(sine(4800, 440, 0.5f));
    fake->loseCapture();
    audio->update(0.01);
    CHECK(mic->failure() == CaptureFailure::DeviceLost);
    CHECK(mic->message() == "microphone: device lost");
    CHECK(mic->level().peak == 0.0f); // a meter must not stand still at the last word
    CHECK(mic->available() == 14400); // what was heard can still be read
}

TEST_CASE("the capture callback: no allocation, lock or log") {
    const TempDir dir;
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio, {.ringSeconds = 0.05f}); // with overruns
    REQUIRE(mic->startRecording({.path = dir.path / "a.wav"}));
    const auto signal = sine(480, 440, 0.5f);
    for (int i = 0; i < 1000; ++i) {
        fake->feed(signal);
        if (i % 10 == 0) {
            audio->update(0.01);
        }
    }
    CHECK(mic->overruns() > 0);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);
}

// --------------------------------------------------------------------------------------------- WAV files

TEST_CASE("record: Float32, Pcm16 and Pcm24 against a reader of the test") {
    const TempDir dir;
    for (const uint32_t channels : {1u, 2u}) {
        std::vector<float> signal = sine(4801 * channels, 997, 0.9f);
        signal.insert(signal.begin(), {-1.0f, 1.0f, 0.5f, -0.5f, 1e-7f, 0.0f});
        for (const SampleFormat format : {SampleFormat::Float32, SampleFormat::Pcm16, SampleFormat::Pcm24}) {
            CAPTURE(channels);
            CAPTURE(static_cast<int>(format));
            auto [audio, fake] = make();
            REQUIRE(audio);
            Capture* mic = openMic(*audio, {.sampleRate = 44100, .channels = channels});
            fake->feed(ramp(64 * channels)); // before the recording
            const fs::path path = dir.path / (u8"ç ses ü " + std::u8string(1, static_cast<char8_t>('0' + static_cast<int>(format))) +
                                              std::u8string(1, static_cast<char8_t>('0' + channels)) + u8".wav");
            REQUIRE(mic->startRecording({.path = path, .format = format}));
            fake->feed(signal);
            const auto info = mic->stopRecording();
            fake->feed(ramp(64 * channels)); // after it
            REQUIRE(info);
            CHECK(info->frames == signal.size() / channels);
            CHECK(info->seconds == doctest::Approx(static_cast<double>(info->frames) / 44100));
            CHECK(info->overruns == 0);
            CHECK(testLogCount(utf8(path)) == 1);
            CHECK(testLogCount("info: microphone: recording to " + utf8(path)) == 1);

            const Wav wav = readWav(path);
            REQUIRE(wav.ok);
            CHECK(wav.tag == (format == SampleFormat::Float32 ? 3 : 1));
            CHECK(wav.bits == (format == SampleFormat::Float32 ? 32 : format == SampleFormat::Pcm16 ? 16 : 24));
            CHECK(wav.channels == channels);
            CHECK(wav.sampleRate == 44100);
            CHECK(wav.riffSize == fs::file_size(path) - 8);
            CHECK(wav.riffSize % 2 == 0);
            if (format == SampleFormat::Float32) {
                CHECK((wav.samples == signal));
                CHECK(wav.factFrames == info->frames);
            } else {
                const double step = format == SampleFormat::Pcm16 ? 32768 : 8388608;
                REQUIRE(wav.samples.size() == signal.size());
                double worst = 0;
                for (size_t i = 0; i < signal.size(); ++i) {
                    worst = std::max(worst, std::abs(static_cast<double>(wav.samples[i]) - static_cast<double>(signal[i])));
                }
                CHECK(worst <= 1 / step);
                CHECK(wav.samples[0] == -1.0f);
                CHECK(wav.samples[2] == 0.5f);
            }
        }
    }
}

TEST_CASE("record: values outside -1..1 are clamped, not wrapped") {
    const TempDir dir;
    const std::vector<float> loud{1.5f, -1.5f, 100.0f, std::numeric_limits<float>::infinity(),
                                  std::numeric_limits<float>::quiet_NaN()};
    for (const SampleFormat format : {SampleFormat::Pcm16, SampleFormat::Pcm24}) {
        const fs::path path = dir.path / "loud.wav";
        auto wav = WavWriter::open({.path = path, .format = format, .overwrite = true}, 48000, 1);
        REQUIRE(wav);
        REQUIRE((*wav)->write(loud));
        REQUIRE((*wav)->close());
        const float top = format == SampleFormat::Pcm16 ? 32767.0f / 32768.0f : 8388607.0f / 8388608.0f;
        CHECK((readWav(path).samples == std::vector<float>{top, -1.0f, top, top, 0.0f}));
    }
}

TEST_CASE("record: existing file, missing directory, wrong use") {
    const TempDir dir;
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    const fs::path old = dir.path / "old.wav";
    const std::string before = "my old recording";
    std::ofstream(old, std::ios::binary) << before;

    const auto refused = mic->startRecording({.path = old});
    REQUIRE_FALSE(refused);
    CHECK(refused.error().exitCode == 2);
    CHECK(refused.error().message.contains("old.wav"));
    const auto after = bytesOf(old);
    CHECK(std::string(after.begin(), after.end()) == before);

    CHECK(mic->startRecording({.path = dir.path / "none" / "a.wav"}).error().exitCode == 2);
    CHECK_FALSE(fs::exists(dir.path / "none"));
    CHECK(mic->startRecording({.path = dir.path, .overwrite = true}).error().exitCode == 2); // a directory
    CHECK(mic->startRecording({.path = dir.path / "b.wav", .maxSeconds = -1}).error().exitCode == 2);
    CHECK_FALSE(fs::exists(dir.path / "b.wav"));
    CHECK(mic->stopRecording().error().exitCode == 2); // none runs

    REQUIRE(mic->startRecording({.path = old, .overwrite = true}));
    CHECK(mic->startRecording({.path = dir.path / "c.wav"}).error().message == "microphone: already recording");
    fake->feed(ramp(100));
    CHECK(mic->stopRecording()->frames == 100);
    CHECK(mic->stopRecording().error().message == "microphone: not recording");
    CHECK(readWav(old).samples.size() == 100);
}

namespace {
// While it lives, a write into `path` behind the first 1024 bytes fails, as on a full disk; `on` = that works.
#ifdef _WIN32
struct FullDisk { // another program locks what comes next in the file
    explicit FullDisk(const fs::path& path) {
        file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        on = file != INVALID_HANDLE_VALUE && LockFile(file, 1024, 0, 1 << 20, 0);
    }
    ~FullDisk() {
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file); // takes the lock away too
        }
    }
    HANDLE file = INVALID_HANDLE_VALUE;
    bool on = false;
};
#elif defined(__EMSCRIPTEN__)
struct FullDisk { // the memory file system of this program refuses the write
    explicit FullDisk(const fs::path&) {
        EM_ASM({
            Module.eng_write = MEMFS.ops_table.file.stream.write;
            MEMFS.ops_table.file.stream.write = (stream, buffer, offset, length, position, ...more) => {
                if (position + length > 1024) throw new FS.ErrnoError(51); // ENOSPC
                return Module.eng_write.call(MEMFS.ops_table.file.stream, stream, buffer, offset, length, position, ...more);
            };
        });
    }
    ~FullDisk() {
        EM_ASM({ MEMFS.ops_table.file.stream.write = Module.eng_write; });
    }
    bool on = true;
};
#else
struct FullDisk { // the system's limit on the size of the files that this process writes
    explicit FullDisk(const fs::path&) : signal(std::signal(SIGXFSZ, SIG_IGN)) { // else such a write ends the program
        on = getrlimit(RLIMIT_FSIZE, &before) == 0;
        rlimit limit = before;
        limit.rlim_cur = 1024;
        on = on && setrlimit(RLIMIT_FSIZE, &limit) == 0;
    }
    ~FullDisk() {
        if (on) {
            setrlimit(RLIMIT_FSIZE, &before);
        }
        std::signal(SIGXFSZ, signal);
    }
    void (*signal)(int);
    rlimit before{};
    bool on = false;
};
#endif
} // namespace

TEST_CASE("record: a write error ends the file; the warning does not name it") {
    const TempDir dir;
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    const fs::path path = dir.path / "a.wav";
    REQUIRE(mic->startRecording({.path = path, .format = SampleFormat::Float32}));
    bool full = false;
    {
        const FullDisk disk(path);
        full = disk.on;
        fake->feed(ramp(20'000));
        audio->update(0.01);
        fake->feed(ramp(20'000));
        audio->update(0.01);
    }
    REQUIRE(full);
    CHECK(testLogCount("warn: recording: cannot write; the recording ends") == 1);
    CHECK(testLogCount(utf8(path)) == 1);
    CHECK(testLogCount("info: microphone: recording to " + utf8(path)) == 1);
    const auto info = mic->stopRecording(); // the host gets the whole error
    REQUIRE_FALSE(info);
    CHECK(info.error().exitCode == 2);
    CHECK(info.error().message == "recording: cannot write " + utf8(path));
    CHECK(mic->failure() == CaptureFailure::None); // the microphone goes on
}

#ifdef __linux__
TEST_CASE("record: a disk that is full from the start refuses the recording") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    const auto started = mic->startRecording({.path = "/dev/full", .overwrite = true}); // every write there fails
    REQUIRE_FALSE(started);
    CHECK(started.error().exitCode == 2);
    CHECK(started.error().message == "recording: cannot write /dev/full");
    CHECK(mic->stopRecording().error().message == "microphone: not recording");
    CHECK(mic->state() != CaptureState::Failed); // the microphone goes on
}
#endif

TEST_CASE("record: a slow reader costs the recording nothing, and the other way round") {
    const TempDir dir;
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio, {.ringSeconds = 0.01f});
    REQUIRE(mic->startRecording({.path = dir.path / "a.wav", .format = SampleFormat::Float32}));
    const auto signal = ramp(48000);
    fake->feed(signal); // nobody reads
    CHECK(mic->overruns() == 48000 - 480);
    auto info = mic->stopRecording();
    REQUIRE(info);
    CHECK(info->overruns == 0);
    CHECK((readWav(dir.path / "a.wav").samples == signal));

    // Two seconds are the least that the recorder can hold. Without an update the third one is lost, and counted. A next recording
    // starts clean.
    REQUIRE(mic->startRecording({.path = dir.path / "b.wav", .format = SampleFormat::Float32}));
    for (int i = 0; i < 3; ++i) {
        fake->feed(signal);
    }
    info = mic->stopRecording();
    REQUIRE(info);
    CHECK(info->frames == 96000);
    CHECK(info->overruns == 48000);
    REQUIRE(mic->startRecording({.path = dir.path / "c.wav", .format = SampleFormat::Float32}));
    fake->feed(std::span(signal).first(10));
    info = mic->stopRecording();
    REQUIRE(info);
    CHECK(info->frames == 10);
    CHECK(info->overruns == 0);
}

TEST_CASE("record: maxSeconds ends the file by itself") {
    const TempDir dir;
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    REQUIRE(mic->startRecording({.path = dir.path / "a.wav", .format = SampleFormat::Float32, .maxSeconds = 0.5}));
    const auto signal = ramp(48000);
    fake->feed(signal);
    audio->update(0.01);
    CHECK((readWav(dir.path / "a.wav").samples == std::vector(signal.begin(), signal.begin() + 24000)));
    fake->feed(signal);
    audio->update(0.01);
    const auto info = mic->stopRecording();
    REQUIRE(info);
    CHECK(info->frames == 24000);
    CHECK(info->seconds == 0.5);
    CHECK(info->overruns == 0);
}

TEST_CASE("record: the file stops below 4 GiB, with a message") {
    CHECK(WavWriter::kMaxBytes == 4293918720u);
    const TempDir dir;
    for (const SampleFormat format : {SampleFormat::Pcm16, SampleFormat::Pcm24, SampleFormat::Float32}) {
        const fs::path path = dir.path / "limit.wav";
        auto wav = WavWriter::open({.path = path, .format = format, .overwrite = true}, 48000, 1, 1001);
        REQUIRE(wav);
        CHECK((*wav)->write(ramp(100)));
        CHECK_FALSE((*wav)->full());
        const auto full = (*wav)->write(ramp(1000, 101));
        REQUIRE_FALSE(full);
        CHECK(full.error().message.contains("4 GiB"));
        CHECK((*wav)->full());
        const auto info = (*wav)->close();
        REQUIRE(info);
        CHECK(fs::file_size(path) <= 1001);
        CHECK(fs::file_size(path) > 1001 - 6);
        CHECK(readWav(path).samples.size() == info->frames);
        CHECK((*wav)->close()->frames == info->frames); // again
        CHECK_FALSE((*wav)->write(ramp(1)));
    }
}

TEST_CASE("refusal: while recording the file is closed and holds every frame") {
    struct Row {
        const char* name;
        CaptureFailure failure;
    };
    for (const Row& row : {Row{"the open call's event", CaptureFailure::PermissionDenied},
                           Row{"the permission's event", CaptureFailure::PermissionDenied},
                           Row{"device", CaptureFailure::DeviceLost}, Row{"interruption", CaptureFailure::DeviceLost},
                           Row{"close", CaptureFailure::None},
                           Row{"destroy", CaptureFailure::None}}) {
        CAPTURE(row.name);
        const TempDir dir;
        const fs::path path = dir.path / "a.wav";
        const std::string name = row.name;
        auto [audio, fake] = make();
        REQUIRE(audio);
        Capture* mic = openMic(*audio);
        audio->update(0.01);
        REQUIRE(mic->startRecording({.path = path, .format = SampleFormat::Float32}));
        const auto signal = ramp(30000);
        fake->feed(std::span(signal).first(20000));
        audio->update(0.01);
        fake->feed(std::span(signal).subspan(20000));
        if (name == "close") {
            audio->closeCapture(mic);
        } else if (name == "destroy") {
            audio.reset();
        } else {
            if (name == "interruption") { // iOS: a call
                fake->emit({BackendEvent::Type::Interrupted, {}, {}});
                fake->emit({BackendEvent::Type::Resumed, {}, {}});
            } else if (row.failure == CaptureFailure::DeviceLost) {
                fake->loseCapture();
            } else if (name == "the permission's event") {
                fake->changePermission(MicPermission::Denied);
            } else {
                fake->failCapture(row.failure);
            }
            audio->update(0.01);
            audio->update(0.01);
            CHECK(mic->state() == CaptureState::Failed);
            CHECK(mic->failure() == row.failure);
            CHECK_FALSE(fake->capture); // the microphone is off
            CHECK(fake->captureOpens == 1); // and stays off
            CHECK(captureEvents(*audio, EventType::CaptureFailed).size() == 1);
        }
        // Nobody has the file open any more: it can be renamed.
        fs::rename(path, dir.path / "b.wav");
        CHECK((readWav(dir.path / "b.wav").samples == signal));
        if (row.failure != CaptureFailure::None) {
            const auto info = mic->stopRecording(); // the answer is still there
            REQUIRE(info);
            CHECK(info->frames == 30000);
        }
    }
}

TEST_CASE("kill during recording: a copy of the open file is readable") {
    const TempDir dir;
    for (const bool threaded : {false, true}) { // jobs in update; a writer thread
        CAPTURE(threaded);
        const fs::path path = dir.path / (threaded ? "t.wav" : "u.wav");
        auto [audio, fake] = make({.threadedWorker = threaded});
        REQUIRE(audio);
        Capture* mic = openMic(*audio);
        REQUIRE(mic->startRecording({.path = path, .format = SampleFormat::Float32}));
        CHECK(readWav(path).ok); // valid from the start
        const auto signal = ramp(120000); // 2.5 s
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        for (size_t at = 0; at < signal.size(); at += 4800) {
            // The recorder's ring holds 2 s. This feed is much faster than a microphone: on a loaded machine the writer
            // thread may not run for that long, and frames would be lost. So at most 1.5 s wait for it.
            while (threaded && readWav(path).samples.size() + 72000 < at + 4800 && std::chrono::steady_clock::now() < end) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            fake->feed(std::span(signal).subspan(at, 4800));
            audio->update(0.1);
            if (threaded) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        Wav wav;
        do {
            wav = readWav(path); // the copy: what another program finds in the open file now
        } while (threaded && wav.samples.size() < 96000 && std::chrono::steady_clock::now() < end);
        REQUIRE(wav.ok);
        CHECK(wav.samples.size() >= 96000);
        CHECK(std::ranges::equal(wav.samples, std::span(signal).first(wav.samples.size())));
        const auto info = mic->stopRecording();
        REQUIRE(info);
        CHECK(info->overruns == 0);
    }
}

TEST_CASE("a host that stalls does not damage a recording" * doctest::skip(!kThreads)) {
    const TempDir dir;
    const fs::path path = dir.path / "a.wav";
    auto [audio, fake] = make({.threadedWorker = true});
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    REQUIRE(mic->startRecording({.path = path, .format = SampleFormat::Float32}));
    const auto signal = ramp(6 * 48000); // three times what the ring holds, and no update
    for (size_t second = 0; second < 6; ++second) {
        fake->feed(std::span(signal).subspan(second * 48000, 48000));
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        while (readWav(path).samples.size() < (second + 1) * 48000 && std::chrono::steady_clock::now() < end) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
    }
    const auto info = mic->stopRecording();
    REQUIRE(info);
    CHECK(info->overruns == 0);
    CHECK((readWav(path).samples == signal));
}

TEST_CASE("the device's thread against the host's: every frame is read once" * doctest::skip(!kThreads)) {
    const TempDir dir;
    auto [audio, fake] = make({.threadedWorker = true});
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    std::atomic<bool> stop{false};
    std::atomic<uint64_t> fed{0};
    std::thread device([&, fake = fake] {
        while (!stop) {
            if (mic->available() > 48000) { // the reader is behind: a real device would overrun
                std::this_thread::yield();
                continue;
            }
            const uint64_t at = fed;
            std::vector<float> block(480);
            for (size_t i = 0; i < block.size(); ++i) {
                block[i] = static_cast<float>((at + i) % 65536);
            }
            fake->feed(block);
            fed = at + block.size();
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    });
    uint64_t next = 0;
    bool inOrder = true;
    for (int round = 0; round < 20; ++round) {
        const fs::path path = dir.path / (std::to_string(round) + ".wav");
        const bool started = mic->startRecording({.path = path, .format = SampleFormat::Float32}).has_value();
        CHECK(started);
        for (int i = 0; i < 5; ++i) {
            std::vector<float> out(48000);
            out.resize(mic->read(out));
            for (const float v : out) {
                inOrder = inOrder && v == static_cast<float>(next++ % 65536);
            }
            audio->update(0.001);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        const auto info = mic->stopRecording();
        CHECK(info);
        const Wav wav = readWav(path);
        CHECK(info->frames == wav.samples.size());
        for (size_t i = 1; i < wav.samples.size(); ++i) {
            inOrder = inOrder && wav.samples[i] == static_cast<float>((static_cast<uint32_t>(wav.samples[i - 1]) + 1) % 65536);
        }
    }
    stop = true;
    device.join();
    CHECK(mic->overruns() == 0);
    CHECK(inOrder);
    CHECK(next > 0);
}

// ---------------------------------------------------------------------------------------------- monitor

TEST_CASE("monitor stream: silence until 40 ms are there, then the signal; starved, it fills up again") {
    rt::Counters counters;
    rt::MonitorStream stream({.channels = 2, .sampleRate = 48000, .counters = &counters});
    std::vector<float> out(2 * 128, 7.0f);
    const std::vector<float> in(2 * 480, 0.25f);
    for (int i = 0; i < 3; ++i) {
        stream.write(in.data(), 480);
        CHECK(stream.read(out.data(), 128) == 128);
        CHECK((out == std::vector<float>(2 * 128, 0.0f)));
    }
    stream.write(in.data(), 480); // 1920 frames
    CHECK(stream.fill() == 1920);
    for (int i = 0; i < 14; ++i) {
        CHECK(stream.read(out.data(), 128) == 128);
        CHECK((out == std::vector<float>(2 * 128, 0.25f)));
    }
    CHECK(counters.streamStarved == 0);
    for (int i = 0; i < 3 && counters.streamStarved == 0; ++i) { // the last 128, a little slower than they came
        CHECK(stream.read(out.data(), 128) == 128);
    }
    for (int i = 0; i < 3; ++i) {
        CHECK(stream.read(out.data(), 128) == 128);
        CHECK((out == std::vector<float>(2 * 128, 0.0f)));
        CHECK(counters.streamStarved == 1); // once, not for every block until it is full again
    }
    CHECK_FALSE(stream.finished());
    for (int i = 0; i < 4; ++i) {
        stream.write(in.data(), 480);
    }
    CHECK(stream.read(out.data(), 128) == 128);
    CHECK((out == std::vector<float>(2 * 128, 0.25f)));
    stream.end();
    for (int i = 0; i < 20; ++i) {
        stream.read(out.data(), 128);
    }
    CHECK(stream.finished());
    CHECK(counters.streamStarved == 1);
}

TEST_CASE("monitor stream: after a pause of the output the delay is short again") {
    rt::Counters counters;
    rt::MonitorStream stream({.channels = 1, .sampleRate = 48000, .counters = &counters});
    std::vector<float> out(128);
    const std::vector<float> in(480, 0.25f);
    for (int i = 0; i < 1000; ++i) { // 10 s, nobody reads
        stream.write(in.data(), 480);
    }
    CHECK(stream.read(out.data(), 128) == 128);
    CHECK(stream.fill() <= 1920);
    CHECK(stream.fill() >= 1920 - 130);
}

TEST_CASE("monitor stream: two clocks, 60 s") {
    for (const double rate : {48100.0, 47900.0, 48000.0}) { // of the microphone, against 48000 of the output
        CAPTURE(rate);
        rt::Counters counters;
        rt::MonitorStream stream({.channels = 1, .sampleRate = 48000, .counters = &counters});
        std::vector<float> out(128);
        uint64_t fed = 0, pulled = 0;
        size_t lowest = SIZE_MAX, highest = 0;
        double previous = 0, step = 0;
        const double pace = 2 * std::numbers::pi * 440 / rate;
        while (pulled < 60 * 48000) {
            if (static_cast<double>(fed + 480) / rate <= static_cast<double>(pulled + 960) / 48000) { // whose period ends first
                stream.write(sine(480, 440, 0.5f, fed, rate).data(), 480);
                fed += 480;
            } else {
                const uint64_t before = pulled / 128, after = (pulled + 960) / 128; // the mixer works in blocks
                for (uint64_t block = before; block < after; ++block) {
                    stream.read(out.data(), 128);
                    for (const float v : out) {
                        if (pulled > 48000) {
                            step = std::max(step, std::abs(v - previous));
                        }
                        previous = v;
                    }
                }
                pulled += 960;
            }
            if (pulled > 48000 / 2) {
                lowest = std::min(lowest, stream.fill());
                highest = std::max(highest, stream.fill());
            }
        }
        MESSAGE("microphone at " << rate << " Hz: fill " << lowest / 48.0 << " to " << highest / 48.0 << " ms");
        CHECK(counters.streamStarved == 0);
        CHECK(lowest >= 480);
        CHECK(highest <= 3840);
        CHECK(step <= 0.5 * pace * 1.01); // no jump: a sine never moves faster
    }
}

TEST_CASE("monitor stream: the correction stays within 0.5 %") {
    rt::Counters counters;
    rt::MonitorStream stream({.channels = 1, .sampleRate = 48000, .counters = &counters});
    std::vector<float> out(128), in(128);
    uint64_t fed = 0;
    const auto feed = [&](uint32_t frames) {
        in.resize(frames);
        for (float& v : in) {
            v = static_cast<float>(fed++) / 1048576.0f; // a ramp: its slope in the output is the ratio
        }
        stream.write(in.data(), frames);
    };
    feed(1920);
    stream.read(out.data(), 128);
    feed(3000); // far too much, but below the point where it jumps
    double fastest = 0;
    for (int i = 0; i < 2000; ++i) {
        feed(128);
        stream.read(out.data(), 128);
        fastest = std::max(fastest, static_cast<double>(out[127] - out[0]) * 1048576.0 / 127);
    }
    CHECK(fastest > 1.004);
    CHECK(fastest < 1.0051 + 0.001); // float steps
    CHECK(stream.fill() < 4000);
}

TEST_SUITE_END();

// Needs the mixer of Task 2; Task 8 registers it.
TEST_SUITE_BEGIN("audio.e2e.capture");

TEST_CASE("monitor: off by default, heard within 60 ms, one warning") {
    auto [audio, fake] = make();
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    uint64_t fed = 0;
    const auto tick = [&, audio = audio.get(), fake = fake] { // 10 ms
        fake->feed(sine(480, 440, 0.5f, fed));
        fed += 480;
        const auto out = fake->pull(480);
        audio->update(0.01);
        float peak = 0;
        for (const float v : out) {
            peak = std::max(peak, std::abs(v));
        }
        return peak;
    };
    for (int i = 0; i < 20; ++i) {
        CHECK(tick() == 0.0f);
    }
    CHECK(testLogCount("feedback") == 0);
    REQUIRE(mic->setMonitor({}, 1));
    int ticks = 0;
    while (ticks < 100 && tick() < 0.1f) {
        ++ticks;
    }
    CHECK(ticks < 6); // the sixth 10 ms hold it
    for (int i = 0; i < 20; ++i) {
        CHECK(tick() == doctest::Approx(0.5).epsilon(0.02));
    }
    REQUIRE(mic->setMonitor({}, 0.5f)); // the same voice
    CHECK(audio->stats().realVoices == 1);
    for (int i = 0; i < 5; ++i) {
        tick();
    }
    CHECK(tick() == doctest::Approx(0.25).epsilon(0.02));

    const auto bus = audio->createBus("booth");
    REQUIRE(bus);
    REQUIRE(mic->setMonitor(*bus, 0.5f)); // another bus: another voice, the old one fades out
    for (int i = 0; i < 20; ++i) {
        tick();
    }
    CHECK(audio->stats().realVoices == 1);
    CHECK(audio->busLevel(*bus).peak == doctest::Approx(0.25).epsilon(0.02));
    CHECK(tick() == doctest::Approx(0.25).epsilon(0.02));
    CHECK(testLogCount("feedback") == 1);
    CHECK(mic->setMonitor({12345}, 1).error().exitCode == 2);
    CHECK(mic->setMonitor({}, -1).error().exitCode == 2);
    CHECK(tick() > 0.2f); // it goes on

    mic->stopMonitor();
    for (int i = 0; i < 20; ++i) {
        tick();
    }
    CHECK(tick() == 0.0f);
    CHECK(audio->stats().realVoices == 0);
    CHECK(audio->stats().streamStarved == 0);
    CHECK(testAllocationsInCallback() == 0);
    CHECK(testLogLinesInCallback() == 0);

    REQUIRE(mic->setMonitor({}, 1));
    for (int i = 0; i < 10; ++i) {
        tick();
    }
    fake->loseCapture(); // the voice ends with the microphone
    for (int i = 0; i < 20; ++i) {
        tick();
    }
    CHECK(tick() == 0.0f);
    CHECK(audio->stats().realVoices == 0);
}

TEST_CASE("drift: 48100 and 47900 Hz against 48000, 60 s") {
    for (const double rate : {48100.0, 47900.0}) {
        CAPTURE(rate);
        auto [audio, fake] = make();
        REQUIRE(audio);
        Capture* mic = openMic(*audio);
        REQUIRE(mic->setMonitor({}, 1));
        uint64_t fed = 0, pulled = 0;
        double quietest = 1;
        while (pulled < 60 * 48000) {
            if (static_cast<double>(fed + 480) / rate <= static_cast<double>(pulled + 960) / 48000) {
                fake->feed(sine(480, 440, 0.5f, fed, rate));
                fed += 480;
            } else {
                double peak = 0;
                for (const float v : fake->pull(960)) {
                    peak = std::max(peak, static_cast<double>(std::abs(v)));
                }
                pulled += 960;
                audio->update(0.02);
                if (pulled > 48000) {
                    quietest = std::min(quietest, peak);
                }
            }
        }
        CHECK(audio->stats().streamStarved == 0); // the fill is checked in audio.capture, "two clocks"
        CHECK(quietest > 0.49);
    }
}

TEST_CASE("the monitor is switched while both devices run" * doctest::skip(!kThreads)) {
    auto [audio, fake] = make({.threadedWorker = true});
    REQUIRE(audio);
    Capture* mic = openMic(*audio);
    std::atomic<bool> stop{false};
    std::thread input([&, fake = fake] {
        const auto block = sine(480, 440, 0.5f);
        while (!stop) {
            fake->feed(block);
            std::this_thread::yield();
        }
    });
    std::thread output([&, fake = fake] {
        while (!stop) {
            (void)fake->pull(128);
            std::this_thread::yield();
        }
    });
    const auto bus = audio->createBus("booth");
    bool ok = bus.has_value();
    for (int i = 0; i < 300; ++i) {
        ok = ok && mic->setMonitor(i % 2 ? *bus : BusHandle{}, 1).has_value();
        audio->update(0.01);
        if (i % 3 == 0) {
            mic->stopMonitor();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    stop = true;
    input.join();
    output.join();
    CHECK(ok);
    audio->closeCapture(mic);
    CHECK(testAllocationsInCallback() == 0);
}

TEST_SUITE_END();
