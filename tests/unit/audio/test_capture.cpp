// Microphone capture (plan F17 Task 6). Until that task: the neutral body answers.
#include <doctest/doctest.h>

#include "FakeBackend.h"

#include "audio/WavWriter.h"

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.capture");

TEST_CASE("neutral body: openCapture opens nothing") {
    auto [audio, fake] = make({.permission = MicPermission::NotAsked});
    REQUIRE(audio);
    CHECK(audio->microphonePermission() == MicPermission::NotAsked);
    CHECK(audio->openCapture().error().message == "audio: not built yet (F17 Task 6)");
    CHECK(fake->captureOpens == 0);
    CHECK(WavWriter::open({}, 48000, 1).error().exitCode == 3);
}

TEST_SUITE_END();
