// Decoding and streaming (plan F17 Task 3). Until that task: the neutral body answers.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include "audio/Decoder.h"
#include "audio/Stream.h"

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.decode");

TEST_CASE("neutral body: every way to load a sound") {
    auto a = Audio::create({.output = Output::Offline});
    REQUIRE(a);
    const std::string text = "audio: not built yet (F17 Task 3)";
    CHECK((*a)->loadSound(std::filesystem::path("none.wav")).error().message == text);
    CHECK((*a)->loadSound(std::span<const std::byte>{}).error().message == text);
    CHECK((*a)->createSound({}).error().message == text);
    CHECK((*a)->createPcmStream(1, 48000, 0.01f).error().message == text);
    CHECK(openDecoder(openMemory({})).error().message == text);
}

TEST_SUITE_END();

TEST_SUITE_BEGIN("audio.stream");

TEST_CASE("neutral body: a stream that has ended") {
    StreamVoice stream;
    float out[2] = {};
    CHECK(stream.read(out, 1) == 0);
    CHECK(stream.finished());
}

TEST_SUITE_END();
