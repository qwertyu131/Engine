// Animation sampler and pose (plan F4 Task 2, engine/scene/Animation.h): hand values for LINEAR / STEP / CUBICSPLINE,
// quaternion rules, time wrapping, the default played set, and applyAnimations against F3's instantiate.
// Rules ported from glTF-Sample-Renderer 1.1.0 (@khronosgroup/gltf-viewer 1.1.0 dist/gltf-viewer.js, classes
// gltfInterpolator / gltfAnimation / glTF.nonDisjointAnimations), see Animation.h.
#include "SceneTestEnv.h"

#include "scene/Animation.h"
#include "scene/Scene.h"

#include <cmath>
#include <cstring>
#include <limits>

using namespace eng;
using namespace eng::scene::test;
using Interp = asset::AnimationSampler::Interpolation;

namespace {

asset::AnimationSampler sampler(std::vector<float> in, std::vector<float> out, uint32_t comps,
                                Interp interp = Interp::Linear) {
    asset::AnimationSampler s;
    s.interpolation = interp;
    s.input = std::move(in);
    s.output = std::move(out);
    s.outputComponents = comps;
    return s;
}

std::vector<float> sample(const asset::AnimationSampler& s, uint32_t stride, double t, bool rotation = false) {
    std::vector<float> r(stride, -999.0f);
    scene::sampleChannel(s, rotation, stride, t, r);
    return r;
}

double len4(const std::vector<float>& q) {
    return std::sqrt(double(q[0]) * q[0] + double(q[1]) * q[1] + double(q[2]) * q[2] + double(q[3]) * q[3]);
}

bool sameBits(const scene::Mat4& a, const scene::Mat4& b) {
    return std::memcmp(a.m.data(), b.m.data(), sizeof(float) * 16) == 0;
}

} // namespace

TEST_SUITE("scene.animation") {

TEST_CASE("LINEAR scalar and VEC3") {
    const auto s = sampler({0.0f, 1.0f, 2.0f}, {0.0f, 10.0f, 20.0f}, 1);
    CHECK(sample(s, 1, 0.5)[0] == doctest::Approx(5.0));
    CHECK(sample(s, 1, 1.5)[0] == doctest::Approx(15.0));
    CHECK(sample(s, 1, 1.0)[0] == doctest::Approx(10.0));
    const auto v = sampler({0.0f, 2.0f}, {1.0f, 2.0f, 3.0f, 3.0f, 2.0f, 1.0f}, 3);
    const auto r = sample(v, 3, 0.5);
    CHECK(r[0] == doctest::Approx(1.5));
    CHECK(r[1] == doctest::Approx(2.0));
    CHECK(r[2] == doctest::Approx(2.5));
}

TEST_CASE("STEP returns the previous key, also at an exact key time") {
    const auto s = sampler({0.0f, 1.0f, 2.0f}, {0.0f, 10.0f, 20.0f}, 1, Interp::Step);
    CHECK(sample(s, 1, 0.5)[0] == 0.0f);
    CHECK(sample(s, 1, 1.0)[0] == 0.0f); // next key = first i with t <= in[i] = 1, previous = 0
    CHECK(sample(s, 1, 1.5)[0] == 10.0f);
    CHECK(sample(s, 1, 2.0)[0] == 10.0f);
    const auto v = sampler({0.0f, 1.0f}, {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f}, 3, Interp::Step);
    CHECK(sample(v, 3, 0.9) == std::vector<float>{1.0f, 2.0f, 3.0f});
}

TEST_CASE("CUBICSPLINE: tangents are scaled by keyDelta (in-tangent, value, out-tangent layout)") {
    // keys at 0 and 2 (keyDelta 2), values 0 and 0, out-tangent of key 0 = 1, in-tangent of key 1 = -1. At tn = 0.5:
    // h10 = t^3 - 2 t^2 + t = 0.125, h11 = t^3 - t^2 = -0.125 -> 0.125 x (2 x 1) + (-0.125) x (2 x -1) = 0.5
    // (without the keyDelta scale it would be 0.25).
    const auto s = sampler({0.0f, 2.0f}, {7.0f, 0.0f, 1.0f, -1.0f, 0.0f, 9.0f}, 1, Interp::CubicSpline);
    CHECK(sample(s, 1, 1.0)[0] == doctest::Approx(0.5));
    // VEC3: the same curve in y, constant 3 in x, value interpolation in z (0 -> 4, zero tangents: smoothstep 0.5)
    const auto v = sampler({0.0f, 2.0f},
                           {0, 7, 0, 3, 0, 0, 0, 1, 0, /* key 1 */ 0, -1, 0, 3, 0, 4, 0, 9, 0}, 3, Interp::CubicSpline);
    const auto r = sample(v, 3, 1.0);
    CHECK(r[0] == doctest::Approx(3.0));
    CHECK(r[1] == doctest::Approx(0.5));
    CHECK(r[2] == doctest::Approx(2.0));
    // at a key: the key's value
    CHECK(sample(v, 3, 2.0)[2] == doctest::Approx(4.0));
}

TEST_CASE("rotation LINEAR: slerp between q and -q takes the short way; non-normalized keys give a unit result") {
    const float h = std::sqrt(0.5f);
    // identity -> -(90 deg about z): the short way is +45 deg about z at tn 0.5 (sign-flipped q1)
    const auto s = sampler({0.0f, 1.0f}, {0, 0, 0, 1, 0, 0, -h, -h}, 4);
    const auto q = sample(s, 4, 0.5, true);
    const double c = std::cos(3.14159265358979323846 / 8), sn = std::sin(3.14159265358979323846 / 8);
    CHECK(std::abs(q[0]) < 1e-6);
    CHECK(std::abs(q[1]) < 1e-6);
    CHECK(std::abs(std::abs(q[2]) - sn) < 1e-6);
    CHECK(std::abs(std::abs(q[3]) - c) < 1e-6);
    CHECK(q[2] * q[3] > 0.0f); // +45 deg, not -135 deg
    // unnormalized keys (length 2 and 3 x sqrt(2))
    const auto u = sampler({0.0f, 1.0f}, {0, 0, 0, 2, 0, 0, 3, 3}, 4);
    for (double t : {0.0, 0.25, 0.5, 1.0}) {
        CAPTURE(t);
        CHECK(len4(sample(u, 4, t, true)) == doctest::Approx(1.0).epsilon(1e-6));
    }
    // STEP rotation: the previous key as stored
    const auto st = sampler({0.0f, 1.0f}, {0, 0, 0, 2, 0, 0, 3, 3}, 4, Interp::Step);
    CHECK(sample(st, 4, 0.5, true) == std::vector<float>{0, 0, 0, 2});
}

TEST_CASE("rotation CUBICSPLINE: the component-wise spline, normalized") {
    const auto s = sampler({0.0f, 1.0f}, {0, 0, 0, 0, /*v0*/ 0, 0, 0, 2, /*b0*/ 0, 0, 1, 0,
                                          /*a1*/ 0, 0, 1, 0, /*v1*/ 0, 0, 3, 3, /*b1*/ 0, 0, 0, 0},
                           4, Interp::CubicSpline);
    for (double t : {0.1, 0.5, 0.9}) {
        CAPTURE(t);
        CHECK(len4(sample(s, 4, t, true)) == doctest::Approx(1.0).epsilon(1e-6));
    }
}

TEST_CASE("a single key and maxTime == 0 give the constant value") {
    const auto one = sampler({0.0f}, {7.0f}, 1);
    for (double t : {0.0, -3.0, 0.5, 1e30}) {
        CAPTURE(t);
        CHECK(sample(one, 1, t)[0] == 7.0f);
    }
    const auto cubic = sampler({0.5f}, {1.0f, 7.0f, 2.0f}, 1, Interp::CubicSpline);
    CHECK(sample(cubic, 1, 0.0)[0] == 7.0f);
    CHECK(sample(cubic, 1, 3.0)[0] == 7.0f);
    asset::Animation a;
    a.samplers.push_back(sampler({0.0f}, {7.0f}, 1));
    a.channels.push_back({0, 0, asset::AnimationChannel::Path::Translation, {}});
    CHECK(scene::animationDuration(a) == 0.0);
    CHECK(scene::wrapTime(5.0, 0.0, true) == 0.0);
    CHECK(scene::wrapTime(5.0, 0.0, false) == 0.0);
    CHECK(scene::wrapTime(5.0, -1.0, true) == 0.0);
}

TEST_CASE("animationDuration is the largest last key over the channels") {
    asset::Animation a;
    a.samplers.push_back(sampler({0.0f, 1.0f}, {0, 0}, 1));
    a.samplers.push_back(sampler({0.5f, 3.708f}, {0, 0}, 1));
    a.samplers.push_back(sampler({0.0f, 9.0f}, {0, 0}, 1)); // no channel uses it
    a.channels.push_back({0, 0, asset::AnimationChannel::Path::Translation, {}});
    a.channels.push_back({1, 0, asset::AnimationChannel::Path::Scale, {}});
    CHECK(scene::animationDuration(a) == doctest::Approx(double(3.708f)));
}

TEST_CASE("wrapTime: JS remainder with the loop, min(t, maxTime) without; extreme times") {
    CHECK(scene::wrapTime(3.0, 3.0, true) == 0.0);
    CHECK(scene::wrapTime(4.5, 3.0, true) == doctest::Approx(1.5));
    CHECK(scene::wrapTime(-1.0, 3.0, true) == -1.0); // keeps the sign: the clamp then gives the first key
    const auto s = sampler({0.25f, 1.0f}, {5.0f, 6.0f}, 1);
    CHECK(sample(s, 1, scene::wrapTime(-1.0, 1.0, true))[0] == 5.0f);
    const double big = scene::wrapTime(1e30, 3.0, true);
    CHECK(std::isfinite(big));
    CHECK(big >= 0.0);
    CHECK(big < 3.0);
    CHECK(scene::wrapTime(5.0, 3.0, false) == 3.0);
    CHECK(scene::wrapTime(1e30, 3.0, false) == 3.0);
    CHECK(scene::wrapTime(-2.0, 3.0, false) == -2.0);
    CHECK(sample(s, 1, scene::wrapTime(5.0, 1.0, false))[0] == 6.0f); // no loop: the last key
}

TEST_CASE("defaultAnimationSet: every animation that does not overlap an earlier one, in index order") {
    const asset::ModelData fox = load(sampleFile("Fox"));
    REQUIRE(fox.animations.size() == 3);
    CHECK(scene::defaultAnimationSet(fox) == std::vector<uint32_t>{0});
    const asset::ModelData interp = load(sampleFile("InterpolationTest"));
    REQUIRE(interp.animations.size() == 9);
    CHECK(scene::defaultAnimationSet(interp) == std::vector<uint32_t>{0, 1, 2, 3, 4, 5, 6, 7, 8});
    // two pointer channels with different pointers do not overlap; the same pointer does (property strings, as
    // gltf.js computeDisjointAnimations getAnimationProperty)
    asset::ModelData m;
    m.nodes.resize(1);
    for (const char* p : {"/materials/0/emissiveFactor", "/materials/1/emissiveFactor", "/materials/0/emissiveFactor"}) {
        asset::Animation a;
        a.samplers.push_back(sampler({0.0f}, {1, 1, 1}, 3));
        a.channels.push_back({0, -1, asset::AnimationChannel::Path::Pointer, p});
        m.animations.push_back(a);
    }
    CHECK(scene::defaultAnimationSet(m) == std::vector<uint32_t>{0, 1});
}

TEST_CASE("applyAnimations at t = 0 equals instantiate on every animated Sample-Assets model (refactor guard)") {
    // instantiate itself is pinned to the F3 code by test_anim_guard.cpp (anim_guard_f3.json); here the pose functions
    // must give the same world matrices and morph weights bit for bit.
    size_t animated = 0;
    for (const auto& [name, file] : plainSampleFiles()) {
        auto m = asset::loadGltf(file, asset::LoadOptions{}, nullptr);
        if (!m || m->animations.empty()) {
            continue;
        }
        ++animated;
        CAPTURE(name);
        auto s = scene::instantiate(*m, -1);
        REQUIRE(s.has_value());
        scene::Pose pose = scene::restPose(*m);
        const std::vector<uint32_t> set = scene::defaultAnimationSet(*m);
        scene::applyAnimations(*m, set, 0.0, true, pose);
        const std::vector<scene::Mat4> world = scene::worldMatrices(pose.nodes);
        REQUIRE(world.size() == s->world.size());
        size_t differ = 0;
        for (size_t n = 0; n < world.size(); ++n) {
            differ += sameBits(world[n], s->world[n]) ? 0 : 1;
        }
        CHECK(differ == 0);
        for (const scene::DrawNode& d : s->draws) {
            const asset::Node& node = pose.nodes[d.node];
            const std::vector<float>& w = !node.weights.empty() ? node.weights : pose.meshWeights[d.mesh];
            for (size_t t = 0; t < d.morphWeights.size(); ++t) {
                CHECK(d.morphWeights[t] == (t < w.size() ? w[t] : 0.0f));
            }
        }
    }
    CHECK(animated >= 20);
}

} // TEST_SUITE

TEST_SUITE("scene.hostile") {

// Review Focus 1 (no hang on hostile animation data): the default-set overlap check is linear in the channel count.
// 2 x 200000 distinct channels: a pairwise comparison (4e10 string compares) cannot finish inside the ctest TIMEOUT of
// unit.scene.hostile (120 s); one hash set of the set's properties takes well under a second. No clock is read here.
TEST_CASE("defaultAnimationSet: many channels in several animations, no pairwise comparison") {
    constexpr size_t kChannels = 200000;
    asset::ModelData m;
    m.nodes.resize(1);
    const auto anim = [&](const std::string& prefix, size_t count) {
        asset::Animation a;
        a.samplers.push_back(sampler({0.0f}, {1.0f}, 1));
        a.channels.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            a.channels.push_back({0, -1, asset::AnimationChannel::Path::Pointer,
                                  prefix + std::to_string(i) + "/emissiveStrength"});
        }
        return a;
    };
    m.animations.push_back(anim("/materials/a", kChannels));
    m.animations.push_back(anim("/materials/b", kChannels));
    asset::Animation overlap = anim("/materials/c", 10);
    overlap.channels.push_back({0, -1, asset::AnimationChannel::Path::Pointer, "/materials/b199999/emissiveStrength"});
    m.animations.push_back(overlap);                    // shares one property with animation 1: left out
    m.animations.push_back(anim("/materials/c", 10));   // disjoint from 0, 1 (2 is not in the set)
    CHECK(scene::defaultAnimationSet(m) == std::vector<uint32_t>{0, 1, 3});
}

} // TEST_SUITE
