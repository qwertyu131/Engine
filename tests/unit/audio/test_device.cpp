// Device backend, hot plug, device loss (plan F17 Task 7). Until that task: the neutral body answers.
#include <doctest/doctest.h>

#include "FakeBackend.h"

#include "audio/system/DevicePoll.h"
#include "audio/system/MaBackend.h"
#include "audio/system/Permission.h"

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.device");

TEST_CASE("neutral body: no system backend, no other output device") {
    const std::string text = "audio: not built yet (F17 Task 7)";
    CHECK(Audio::create({}).error().message == text);
    CHECK(Audio::create({}).error().exitCode == 3);
    auto [audio, fake] = make();
    REQUIRE(audio);
    CHECK(audio->setOutputDevice("out-2").error().message == text);
    CHECK(fake->outputOpens == 1);
    CHECK_FALSE(DevicePoll{}.tick(1, [] { return fakeDevices(); }));
    CHECK(captureFailure(MA_ACCESS_DENIED) == CaptureFailure::Unsupported);
    CHECK(createMicrophonePermission({})->state() == MicPermission::Unknown);
}

TEST_SUITE_END();
