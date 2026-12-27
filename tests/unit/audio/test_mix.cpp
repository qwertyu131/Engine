// Voices, buses, pitch, limits (plan F17 Task 2). Until that task: the neutral body answers.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.mix");

TEST_CASE("neutral body: play and createBus") {
    auto a = Audio::create({.output = Output::Offline});
    REQUIRE(a);
    const SoundHandle sound = makePcm(**a, {0.25f, 0.5f, -0.75f});
    CHECK((*a)->play(sound).error().message == "audio: not built yet (F17 Task 2)");
    CHECK((*a)->createBus("music").error().message == "audio: not built yet (F17 Task 2)");
}

TEST_SUITE_END();
