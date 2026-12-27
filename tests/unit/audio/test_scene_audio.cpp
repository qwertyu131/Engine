// The scene link (plan F17 Task 5). Until that task: the neutral body answers.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include <engine/audio/SceneAudio.h>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;

TEST_SUITE_BEGIN("audio.scene");

TEST_CASE("neutral body: a scene link without effect") {
    auto a = Audio::create({.output = Output::Offline});
    REQUIRE(a);
    SceneAudio scene(**a);
    scene.attach({1}, {1}, 0);
    scene.listenerFromCamera({});
    scene.listenerFromNode({1}, 0);
    scene.update(0.5, [](SceneHandle, uint32_t) { return std::optional<Mat4>{}; });
    scene.teleport();
    scene.detach({1});
    CHECK(renderFrames(**a, 128) == std::vector<float>(256, 0.0f));
}

TEST_SUITE_END();
