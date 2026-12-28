// The scene link (plan F17 Task 5). The matrices are built by hand; no scene library is linked. The suite audio.e2e.scene needs the
// finished mixer (Task 2); Task 8 registers it.
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include "audio/rt/Spatial.h"

#include <engine/audio/SceneAudio.h>

#include <cmath>
#include <limits>
#include <optional>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;
using doctest::Approx;

namespace {

constexpr Mat4 kIdentity{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

Mat4 translated(float x, float y, float z, Mat4 m = kIdentity) {
    m[12] = x;
    m[13] = y;
    m[14] = z;
    return m;
}
Mat4 scaled(float x, float y, float z) {
    return {x, 0, 0, 0, 0, y, 0, 0, 0, 0, z, 0, 0, 0, 0, 1};
}
bool nearly(const Vec3& a, const Vec3& b, float tolerance = 1e-5f) {
    return std::abs(a[0] - b[0]) <= tolerance && std::abs(a[1] - b[1]) <= tolerance && std::abs(a[2] - b[2]) <= tolerance;
}

} // namespace

TEST_SUITE_BEGIN("audio.scene");

TEST_CASE("velocity comes from the last two positions") {
    rt::Motion m;
    CHECK(m.step({3, 0, 0}, 0.5) == Vec3{0, 0, 0}); // the first one
    CHECK(nearly(m.step({4, 0, 0}, 0.5), {2, 0, 0}));
    CHECK(nearly(m.step({4, -1, 3}, 0.25), {0, -4, 12}));
    CHECK(m.step({4, -1, 3}, 0.25) == Vec3{0, 0, 0});
    CHECK(m.step({9, 9, 9}, 0) == Vec3{0, 0, 0}); // no time went by
    CHECK(nearly(m.step({10, 9, 9}, 1), {1, 0, 0})); // and the jump before does not come back
    CHECK(m.step({11, 9, 9}, -1) == Vec3{0, 0, 0});
    CHECK(m.step({12, 9, 9}, std::numeric_limits<double>::quiet_NaN()) == Vec3{0, 0, 0});
    m.known = false; // teleport, or the node was missing
    CHECK(m.step({500, 0, 0}, 0.5) == Vec3{0, 0, 0});
    CHECK(nearly(m.step({501, 0, 0}, 0.5), {2, 0, 0}));
    m.step({-1e38f, 0, 0}, 1);
    CHECK(m.step({1e38f, 0, 0}, 1e-6) == Vec3{0, 0, 0}); // not infinity
}

TEST_CASE("pose of a node: forward is its -Z axis") {
    const auto plain = rt::poseOfMatrix(translated(1, 2, 3));
    REQUIRE(plain);
    CHECK(plain->position == Vec3{1, 2, 3});
    CHECK(nearly(plain->forward, {0, 0, -1}));
    CHECK(nearly(plain->up, {0, 1, 0}));
    // A quarter turn about +Y turns -Z to -X; with scale 3 the axes stay units.
    const auto turned = rt::poseOfMatrix({0, 0, -3, 0, 0, 3, 0, 0, 3, 0, 0, 0, 0, 0, 0, 1});
    REQUIRE(turned);
    CHECK(nearly(turned->forward, {-1, 0, 0}));
    CHECK(nearly(turned->up, {0, 1, 0}));
}

TEST_CASE("pose of a mirrored, flat or broken matrix") {
    const auto mirrored = rt::poseOfMatrix(scaled(1, 1, -2));
    REQUIRE(mirrored);
    CHECK(nearly(mirrored->forward, {0, 0, 1}));
    const auto zero = rt::poseOfMatrix(translated(4, 5, 6, scaled(0, 0, 0)));
    REQUIRE(zero);
    CHECK(zero->position == Vec3{4, 5, 6});
    CHECK(zero->forward == Vec3{0, 0, -1});
    CHECK(zero->up == Vec3{0, 1, 0});
    const auto huge = rt::poseOfMatrix(scaled(1e30f, 1e30f, 1e30f));
    REQUIRE(huge);
    CHECK(nearly(huge->forward, {0, 0, -1}));
    CHECK_FALSE(rt::poseOfMatrix(translated(kNan, 0, 0)));
    CHECK_FALSE(rt::poseOfMatrix(scaled(1, 1, kNan)));
}

TEST_CASE("pose of a look-at camera") {
    const auto p = rt::poseOfLookAt({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
    REQUIRE(p);
    CHECK(p->position == Vec3{0, 0, 5});
    CHECK(nearly(p->forward, {0, 0, -1}));
    CHECK(nearly(p->up, {0, 1, 0}));
    const auto same = rt::poseOfLookAt({1, 1, 1}, {1, 1, 1}, {0, 0, 0}); // no direction
    REQUIRE(same);
    CHECK(same->forward == Vec3{0, 0, -1});
    CHECK(same->up == Vec3{0, 1, 0});
    CHECK_FALSE(rt::poseOfLookAt({0, 0, 0}, {kNan, 0, 0}, {0, 1, 0}));
}

TEST_CASE("a node to the right of the camera pans to the right") {
    const auto camera = rt::poseOfLookAt({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
    const auto node = rt::poseOfMatrix(translated(3, 0, 0));
    REQUIRE((camera && node));
    const Listener listener{.position = camera->position, .forward = camera->forward, .up = camera->up};
    const rt::SpatialResult r = rt::evaluateSpatial({.position = node->position}, listener, {}, 2);
    CHECK(r.pan[1] > 1.5f * r.pan[0]);
}

TEST_CASE("a missing listener node is reported once; odd calls do no harm") {
    auto a = Audio::create({.output = Output::Offline});
    REQUIRE(a);
    SceneAudio scene(**a);
    const auto none = [](SceneHandle, uint32_t) { return std::optional<Mat4>{}; };
    scene.update(0.5, none); // nothing attached: no log
    CHECK(testLog().empty());
    scene.listenerFromNode({1}, 7);
    scene.update(0.5, none);
    scene.update(0.5, none);
    CHECK(testLogCount("audio: node 7") == 1);
    scene.update(0.5, NodeMatrix{}); // an empty function: every node is missing
    CHECK(testLogCount("audio: node 7") == 1);
    scene.listenerFromNode({1}, 8);
    scene.update(0.5, none);
    CHECK(testLogCount("audio: node 8") == 1);

    scene.attach({}, {1}, 0); // null and unknown voices
    scene.attach({12345}, {1}, 0);
    scene.detach({99});
    scene.listenerFromCamera({});
    scene.teleport();
    scene.update(0, [](SceneHandle, uint32_t) { return std::optional(kIdentity); });
    scene.update(1, none);
    CHECK(testLog().size() == 2);
    CHECK(renderFrames(**a, 128) == std::vector<float>(256, 0.0f));
}

TEST_SUITE_END();

// ------------------------------------------------------------------------------------- with the mixer

TEST_SUITE_BEGIN("audio.e2e.scene");

TEST_CASE("a node to the right of the camera is louder on the right") {
    makeExact();
    auto a = Audio::create({.output = Output::Offline});
    REQUIRE(a);
    const auto voice = (*a)->play(makePcm(**a, std::vector<float>(480, 1.0f)), {.loop = true, .spatial = Spatial{}});
    REQUIRE(voice);
    SceneAudio scene(**a);
    scene.attach(*voice, {1}, 4);
    scene.listenerFromCamera({.position = {0, 0, 5}, .target = {0, 0, 0}});
    scene.update(0.1, [](SceneHandle s, uint32_t node) {
        return s == SceneHandle{1} && node == 4 ? std::optional(translated(3, 0, 0)) : std::nullopt;
    });
    const std::vector<float> out = renderFrames(**a, 4800); // the ramp of 10 ms is over
    const float left = out[out.size() - 2], right = out[out.size() - 1];
    const float distance = std::sqrt(34.0f), x = 3 / distance;
    CHECK(left == Approx(std::sqrt((1 - x) / 2) / distance));
    CHECK(right == Approx(std::sqrt((1 + x) / 2) / distance));
    CHECK(right > 1.5f * left);

    // The listener on a node that looks to +Z: a half turn about +Y. The sound is on its left.
    scene.listenerFromNode({1}, 5);
    scene.update(0.1, [](SceneHandle, uint32_t node) {
        return std::optional(node == 4 ? translated(3, 0, 0) : translated(0, 0, -5, scaled(-1, 1, -1)));
    });
    const std::vector<float> turned = renderFrames(**a, 4800);
    CHECK(turned[turned.size() - 2] == Approx(right));
    CHECK(turned[turned.size() - 1] == Approx(left));
}

TEST_CASE("a moving node has a Doppler shift; not after a teleport, not while it is missing") {
    makeExact();
    auto a = Audio::create({.output = Output::Offline});
    REQUIRE(a);
    const auto voice = (*a)->play(makePcm(**a, std::vector<float>(480000, 0.5f)), {.spatial = Spatial{}});
    REQUIRE(voice);
    SceneAudio scene(**a);
    scene.attach(*voice, {1}, 0);
    std::optional<Mat4> matrix;
    float z = -1000;
    const auto advance = [&](std::optional<float> to) { // 0.1 s of movement, then how fast the sound plays
        matrix = to ? std::optional(translated(0, 0, *to)) : std::nullopt;
        scene.update(0.1, [&](SceneHandle, uint32_t) { return matrix; });
        const uint64_t before = (*a)->position(*voice).value();
        CHECK(renderFrames(**a, 4864).size() == 9728); // whole blocks
        return static_cast<double>((*a)->position(*voice).value() - before) / 4864;
    };
    CHECK(advance(z) == Approx(1.0).epsilon(0.005));
    CHECK(advance(z += 3.43f) == Approx(1.1111).epsilon(0.02)); // 34.3 m/s, towards the listener; the pitch ramps
    CHECK(advance(z += 3.43f) == Approx(1.1111).epsilon(0.005));
    scene.teleport();
    advance(z += 100);
    CHECK(advance(z) == Approx(1.0).epsilon(0.005));
    advance(z += 3.43f);
    CHECK(testLogCount("audio: node 0") == 0);
    advance(std::nullopt);
    CHECK(advance(std::nullopt) == Approx(1.0).epsilon(0.005)); // stands at its last position
    CHECK(testLogCount("audio: node 0") == 1);
    CHECK(advance(z += 50) == Approx(1.0).epsilon(0.005)); // back, somewhere else

    advance(z += 3.43f);
    CHECK(advance(z += 3.43f) > 1.1);
    scene.detach(*voice); // stays where it is, and stands
    advance(z += 3.43f);
    CHECK(advance(z += 3.43f) == Approx(1.0).epsilon(0.005));
    scene.attach(*voice, {1}, 0);
    advance(z);
    (*a)->stop(*voice);
    renderFrames(**a, 4800);
    (*a)->update(0);
    scene.update(0.1, NodeMatrix{}); // the voice has ended: forgotten
    CHECK(testLogCount("audio: node 0") == 1);
}

TEST_SUITE_END();
