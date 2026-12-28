// The au.* cvars (plan F17 Task 8): what each of them does. Their names, defaults and ranges are in test_contract.cpp;
// au.OutputDevice and au.DevicePollSeconds in test_device.cpp, au.InputDevice in test_capture.cpp, au.Stream.BufferMs and
// au.Asset.MaxDecodedMB in test_decode.cpp.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"
#include "FakeBackend.h"

#include "core/CVar.h"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

namespace {

void setCVar(const char* name, const char* value) {
    REQUIRE(CVarRegistry::get().set(name, value, CVarSource::Code));
}

std::unique_ptr<Audio> offline() {
    auto a = Audio::create({.output = Output::Offline});
    REQUIRE(a);
    return std::move(*a);
}

float last(const std::vector<float>& out) {
    REQUIRE_FALSE(out.empty());
    return out.back();
}

} // namespace

TEST_SUITE_BEGIN("audio.cvars");

TEST_CASE("au.Enable 0: a program that wants a device gets the Null output") {
    setCVar("au.Enable", "0");
    auto a = Audio::create({}); // Output::System
    REQUIRE_MESSAGE(a, a.error().message);
    CHECK((*a)->devices(DeviceKind::Output).empty());
    (*a)->update(0.5);
    CHECK((*a)->clock() == 24000); // the clock is the time that update gets
    const auto voice = (*a)->play(makePcm(**a, std::vector<float>(1000, 0.5f)));
    REQUIRE(voice);
    (*a)->update(0.1);
    (*a)->update(0);
    CHECK((*a)->voiceState(*voice) == VoiceState::Ended);

    const auto capture = (*a)->openCapture(); // no microphone either
    REQUIRE(capture);
    (*a)->update(0);
    CHECK((*capture)->failure() == CaptureFailure::NoDevice);
}

TEST_CASE("au.Enable 0 leaves an offline output as it is, and is read by create only") {
    makeExact();
    setCVar("au.Enable", "0");
    auto a = offline();
    REQUIRE(a->play(makePcm(*a, std::vector<float>(1000, 0.5f))));
    CHECK(last(renderFrames(*a, 128)) == 0.5f);
    CHECK(a->state() == DeviceState::Offline);

    auto [audio, fake] = make(); // one that runs keeps its device
    REQUIRE(audio);
    audio->update(0.1);
    CHECK(fake->output);
}

TEST_CASE("au.MasterVolume and au.Mute are live") {
    makeExact();
    auto a = offline();
    REQUIRE(a->play(makePcm(*a, std::vector<float>(480, 0.5f)), {.loop = true}));
    CHECK(last(renderFrames(*a, 1280)) == 0.5f);
    setCVar("au.MasterVolume", "0.5");
    CHECK(last(renderFrames(*a, 1280)) == 0.5f); // not before update
    a->update(0);
    CHECK(last(renderFrames(*a, 1280)) == 0.25f);
    setCVar("au.Mute", "1");
    a->update(0);
    CHECK(last(renderFrames(*a, 1280)) == 0.0f);
    setCVar("au.Mute", "0");
    a->update(0);
    CHECK(last(renderFrames(*a, 1280)) == 0.25f);
}

TEST_CASE("au.Limiter is live; off gives no delay") {
    const auto firstSound = [](Audio& a) { // frames from play to the first sample that is not 0
        REQUIRE(a.play(makePcm(a, std::vector<float>(64, 0.5f))));
        const std::vector<float> out = renderFrames(a, 1280);
        const auto it = std::ranges::find_if(out, [](float v) { return v != 0; });
        REQUIRE(it != out.end());
        return (it - out.begin()) / 2;
    };
    auto a = offline();
    CHECK(a->outputLatencyFrames() == 240);
    CHECK(firstSound(*a) == 240);
    setCVar("au.Limiter", "0");
    a->update(0);
    CHECK(a->outputLatencyFrames() == 0);
    CHECK(firstSound(*a) == 0);
    setCVar("au.Limiter", "1");
    a->update(0);
    CHECK(firstSound(*a) == 240);
}

TEST_CASE("au.MaxVoices is live: the lower voice is not heard") {
    makeExact();
    auto a = offline();
    REQUIRE(a->play(makePcm(*a, std::vector<float>(480, 0.25f)), {.priority = 10, .loop = true}));
    REQUIRE(a->play(makePcm(*a, std::vector<float>(480, 0.5f)), {.priority = 20, .loop = true}));
    CHECK(last(renderFrames(*a, 1280)) == 0.75f);
    setCVar("au.MaxVoices", "1");
    a->update(0);
    CHECK(last(renderFrames(*a, 1280)) == 0.5f);
    setCVar("au.MaxVoices", "2");
    a->update(0);
    CHECK(last(renderFrames(*a, 1280)) == 0.75f);
}

TEST_CASE("au.DopplerFactor and au.SpeedOfSound are live") {
    makeExact();
    auto a = offline();
    std::vector<float> sine(96'000);
    for (size_t i = 0; i < sine.size(); ++i) {
        sine[i] = static_cast<float>(std::sin(2 * std::numbers::pi * 440 * static_cast<double>(i) / 48000));
    }
    // Comes nearer with 34.3 m/s, a tenth of the speed of sound: pitch 1 / (1 - 0.1).
    const Spatial source{.position = {0, 0, -10}, .velocity = {0, 0, 34.3f}, .attenuation = Attenuation::None};
    const auto voice = a->play(makePcm(*a, sine), {.loop = true, .spatial = source});
    REQUIRE(voice);
    const auto pitch = [&] { // source frames per output frame, and the sound is another one
        a->update(0);
        (void)renderFrames(*a, 1280); // the change ramps
        REQUIRE(a->seek(*voice, 0));
        std::vector<float> out = renderFrames(*a, 12'800);
        return std::pair(static_cast<double>(a->position(*voice).value()) / 12'800, std::move(out));
    };
    const auto normal = pitch();
    CHECK(normal.first == doctest::Approx(1 / 0.9).epsilon(1e-3));
    setCVar("au.DopplerFactor", "0");
    const auto off = pitch();
    CHECK(off.first == doctest::Approx(1).epsilon(1e-3));
    CHECK(off.second != normal.second);
    setCVar("au.DopplerFactor", "1");
    setCVar("au.SpeedOfSound", "171.5");
    const auto slow = pitch();
    CHECK(slow.first == doctest::Approx(1 / 0.8).epsilon(1e-3));
    CHECK(slow.second != normal.second);
}

TEST_CASE("an ini applies before and after registerCVars") {
    // The ini layers use setOrDefer (engine/settings/Config.cpp). A registry of its own: in the one of the process au.* is there
    // already.
    CVarRegistry fresh;
    REQUIRE(fresh.setOrDefer("au.MasterVolume", "0.25", CVarSource::ProjectIni, "DefaultEngine.ini:3"));
    REQUIRE(fresh.setOrDefer("au.OutputDevice", "out-2", CVarSource::UserIni, "Engine.ini:4"));
    REQUIRE(fresh.setOrDefer("au.MaxVoices", "9999", CVarSource::UserIni, "Engine.ini:5"));
    CHECK(fresh.deferredNames().size() == 3); // the host sees unknown names when it registers too late
    CvarValues expected;
    expected.masterVolume = 0.25f;
    expected.outputDevice = "out-2";
    expected.maxVoices = 256; // clamped
    CHECK(readCVars(fresh) == expected);
    CHECK(fresh.deferredNames().empty());

    makeExact();
    auto a = offline();
    REQUIRE(a->play(makePcm(*a, std::vector<float>(480, 0.5f)), {.loop = true}));
    REQUIRE(CVarRegistry::get().setOrDefer("au.MasterVolume", "0.25", CVarSource::UserIni, "Engine.ini:3"));
    a->update(0);
    CHECK(last(renderFrames(*a, 1280)) == 0.125f);
}

TEST_SUITE_END();
