// 3D sound as pure functions (plan F17 Task 5).
#include <doctest/doctest.h>

#include "AudioTestUtil.h"

#include "audio/rt/Spatial.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

using namespace eng;
using namespace eng::audio;
using namespace eng::audio::test;
using doctest::Approx;

namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kInf = std::numeric_limits<float>::infinity();
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kC = 343.0f;

float radians(float degrees) {
    return degrees * kPi / 180.0f;
}
// 0 = ahead, 90 = right.
Vec3 at(float azimuthDegrees) {
    return {std::sin(radians(azimuthDegrees)), 0, -std::cos(radians(azimuthDegrees))};
}
std::array<float, rt::kMaxChannels> pan(const Vec3& direction, uint32_t channels) {
    std::array<float, rt::kMaxChannels> gains;
    gains.fill(7.0f);
    rt::panGains(direction, channels, gains.data());
    return gains;
}
float power(const std::array<float, rt::kMaxChannels>& gains, uint32_t channels) {
    float sum = 0;
    for (uint32_t i = 0; i < channels; ++i) {
        sum += gains[i] * gains[i];
    }
    return sum;
}
bool finite(const rt::SpatialResult& r) {
    return std::isfinite(r.gain) && std::isfinite(r.pitch) && std::isfinite(r.lowPassHz) &&
           std::ranges::all_of(r.pan, [](float g) { return std::isfinite(g); }) &&
           std::ranges::all_of(r.direction, [](float g) { return std::isfinite(g); });
}
Spatial approaching(float speed) { // at (0, 0, -10), the listener at the origin
    Spatial s;
    s.position = {0, 0, -10};
    s.velocity = {0, 0, speed};
    return s;
}

} // namespace

TEST_SUITE_BEGIN("audio.spatial");

TEST_CASE("attenuation: the formulas") {
    CHECK(rt::attenuationGain({.attenuation = Attenuation::Inverse}, 4) == Approx(0.25f));
    CHECK(rt::attenuationGain({.attenuation = Attenuation::Inverse, .rolloff = 2}, 4) == Approx(1.0f / 7.0f));
    CHECK(rt::attenuationGain({.attenuation = Attenuation::Linear, .maxDistance = 11}, 6) == Approx(0.5f));
    CHECK(rt::attenuationGain({.attenuation = Attenuation::Exponential, .rolloff = 2}, 4) == Approx(0.0625f));
    CHECK(rt::attenuationGain({.attenuation = Attenuation::None}, 1000) == 1.0f);
}

TEST_CASE("attenuation: 1 below the reference distance, constant beyond the largest") {
    for (const Attenuation a : {Attenuation::Inverse, Attenuation::Linear, Attenuation::Exponential}) {
        CAPTURE(static_cast<int>(a));
        const Spatial s{.attenuation = a, .refDistance = 2, .maxDistance = 10};
        CHECK(rt::attenuationGain(s, 0) == 1.0f);
        CHECK(rt::attenuationGain(s, 1.5f) == 1.0f);
        CHECK(rt::attenuationGain(s, 2) == 1.0f);
        CHECK(rt::attenuationGain(s, 5) < 1.0f);
        CHECK(rt::attenuationGain(s, 1000) == rt::attenuationGain(s, 10));
    }
}

TEST_CASE("attenuation: odd values stay between 0 and 1") {
    CHECK(rt::attenuationGain({.attenuation = Attenuation::Linear, .maxDistance = 11, .rolloff = 5}, 11) == 0.0f);
    CHECK(rt::attenuationGain({.attenuation = Attenuation::Linear, .refDistance = 5, .maxDistance = 5}, 50) == 1.0f);
    CHECK(rt::attenuationGain({.attenuation = Attenuation::Linear, .refDistance = 5, .maxDistance = 1}, 50) == 1.0f);
    for (const Attenuation a : {Attenuation::None, Attenuation::Inverse, Attenuation::Linear, Attenuation::Exponential}) {
        for (const float ref : {0.0f, -1.0f, 1.0f, kInf, kNan}) {
            for (const float max : {0.0f, 1.0f, 100.0f, kInf, kNan}) {
                for (const float rolloff : {0.0f, 1.0f, -1.0f, 1e30f, kInf, kNan}) {
                    for (const float d : {0.0f, 1.0f, 50.0f, 1e30f, kInf, kNan}) {
                        const float g = rt::attenuationGain(
                            {.attenuation = a, .refDistance = ref, .maxDistance = max, .rolloff = rolloff}, d);
                        CHECK_MESSAGE((g >= 0.0f && g <= 1.0f), static_cast<int>(a), " ref ", ref, " max ", max, " rolloff ",
                                      rolloff, " d ", d, " gain ", g);
                    }
                }
            }
        }
    }
}

TEST_CASE("pan: a channel count without an order is silent and writes nothing beyond the count") {
    for (const uint32_t channels : {0u, 3u, 4u, 5u, 7u, 9u, 16u, 32u}) {
        CAPTURE(channels);
        std::array<float, 32> gains;
        gains.fill(7.0f);
        rt::panGains(at(30), channels, gains.data());
        for (uint32_t i = 0; i < gains.size(); ++i) {
            CAPTURE(i);
            CHECK(gains[i] == (i < std::min(channels, rt::kMaxChannels) ? 0.0f : 7.0f));
        }
    }
}

TEST_CASE("cone") {
    Spatial s;
    CHECK(rt::coneGain(s, {0, 0, 1}) == 1.0f); // the default has no cone: the same behind the source
    s.innerConeAngle = radians(60);
    s.outerConeAngle = radians(120);
    s.outerConeGain = 0.25f;
    CHECK(rt::coneGain(s, at(0)) == 1.0f);
    CHECK(rt::coneGain(s, at(29)) == 1.0f);
    CHECK(std::abs(rt::coneGain(s, at(45)) - 0.625f) <= 1e-5f);
    CHECK(std::abs(rt::coneGain(s, at(-45)) - 0.625f) <= 1e-5f);
    CHECK(rt::coneGain(s, at(61)) == 0.25f);
    CHECK(rt::coneGain(s, at(180)) == 0.25f);
    CHECK(rt::coneGain(s, {7, 0, -7}) == Approx(0.625f)); // the length does not count
    s.direction = {0, 0, -9};
    CHECK(rt::coneGain(s, at(45)) == Approx(0.625f));
}

TEST_CASE("cone: odd values") {
    Spatial s;
    s.innerConeAngle = radians(60);
    s.outerConeAngle = radians(60); // a hard edge
    s.outerConeGain = 0.25f;
    CHECK(rt::coneGain(s, at(29)) == 1.0f);
    CHECK(rt::coneGain(s, at(31)) == 0.25f);
    s.outerConeAngle = radians(20); // below the inner angle: the same hard edge
    CHECK(rt::coneGain(s, at(29)) == 1.0f);
    CHECK(rt::coneGain(s, at(31)) == 0.25f);
    CHECK(rt::coneGain(s, {0, 0, 0}) == 1.0f); // at the source there is no angle
    CHECK(rt::coneGain(s, {kNan, 0, 0}) == 1.0f);
    s.direction = {0, 0, 0}; // no axis, no cone
    CHECK(rt::coneGain(s, at(180)) == 1.0f);
}

TEST_CASE("Doppler") {
    CHECK(std::abs(rt::dopplerPitch(approaching(34.3f), {}, kC, 1) - 1.1111f) <= 1e-4f);
    CHECK(std::abs(rt::dopplerPitch(approaching(-34.3f), {}, kC, 1) - 0.9091f) <= 1e-4f);
    CHECK(rt::dopplerPitch(approaching(0), {}, kC, 1) == 1.0f);
    CHECK(rt::dopplerPitch(approaching(343), {}, kC, 1) == 2.0f); // not infinity
    CHECK(rt::dopplerPitch(approaching(1000), {}, kC, 1) == 2.0f);
    CHECK(rt::dopplerPitch(approaching(-1000), {}, kC, 1) == 0.5f);

    Listener moving;
    moving.velocity = {0, 0, -34.3f}; // towards the source: (343 + 34.3) / 343
    CHECK(rt::dopplerPitch(approaching(0), moving, kC, 1) == Approx(1.1f));
    moving.velocity = {0, 0, 1000}; // faster away than the sound
    CHECK(rt::dopplerPitch(approaching(0), moving, kC, 1) == 0.5f);
    CHECK(rt::dopplerPitch(approaching(1000), moving, kC, 1) == Approx(1.0f)); // both in one fast vehicle
    moving.velocity = {50, 20, 0}; // across the line
    CHECK(rt::dopplerPitch(approaching(0), moving, kC, 1) == 1.0f);
}

TEST_CASE("Doppler: the factors") {
    Spatial s = approaching(34.3f);
    CHECK(rt::dopplerPitch(s, {}, kC, 0) == 1.0f);
    CHECK(rt::dopplerPitch(s, {}, kC, 2) == Approx(1.25f));
    s.dopplerFactor = 0.5f;
    CHECK(rt::dopplerPitch(s, {}, kC, 1) == Approx(343.0f / (343.0f - 17.15f)));
    CHECK(rt::dopplerPitch(s, {}, kC, 2) == Approx(1.1111f));
    CHECK(rt::dopplerPitch(s, {}, 0, 1) == 1.0f);
    s.dopplerFactor = kNan;
    CHECK(rt::dopplerPitch(s, {}, kC, 1) == 1.0f);
    s = approaching(kInf);
    CHECK(std::isfinite(rt::dopplerPitch(s, {}, kC, 1)));
}

TEST_CASE("pan: mono and stereo") {
    CHECK(pan(at(90), 1)[0] == 1.0f);
    const auto ahead = pan(at(0), 2);
    CHECK(ahead[0] == Approx(0.70711f));
    CHECK(ahead[1] == Approx(0.70711f));
    CHECK(pan({1, 0, 0}, 2)[0] == 0.0f);
    CHECK(pan({1, 0, 0}, 2)[1] == 1.0f);
    CHECK(pan({-1, 0, 0}, 2)[0] == 1.0f);
    CHECK(pan({-1, 0, 0}, 2)[1] == 0.0f);
    for (const Vec3& d : {Vec3{0, 1, 0}, Vec3{0, 0, 1}, Vec3{0, 0, 0}}) { // above, behind, nowhere
        CHECK(pan(d, 2) == ahead);
    }
    CHECK(pan(at(30), 2)[2] == 7.0f); // only `channels` values are written
}

TEST_CASE("pan: constant power in 360 directions, no jump between two of them") {
    for (const uint32_t channels : {1u, 2u, 6u, 8u}) {
        CAPTURE(channels);
        auto before = pan(at(-1), channels);
        for (int degrees = 0; degrees < 360; ++degrees) {
            CAPTURE(degrees);
            const auto now = pan(at(static_cast<float>(degrees)), channels);
            CHECK(std::abs(power(now, channels) - 1.0f) <= 1e-5f);
            for (uint32_t i = 0; i < channels; ++i) {
                CHECK(now[i] >= 0.0f);
                CHECK(std::abs(now[i] - before[i]) <= 0.06f); // 30 degrees from speaker to speaker: 0.052 per degree
            }
            before = now;
        }
    }
}

TEST_CASE("pan: 5.1 and 7.1 speakers") { // FL FR FC LFE SL SR, FL FR FC LFE BL BR SL SR
    struct Speaker {
        uint32_t channels, index;
        float degrees;
    };
    for (const Speaker& s : {Speaker{6, 0, -30}, {6, 1, 30}, {6, 2, 0}, {6, 4, -110}, {6, 5, 110}, {8, 0, -30}, {8, 1, 30},
                             {8, 2, 0}, {8, 4, -150}, {8, 5, 150}, {8, 6, -90}, {8, 7, 90}}) {
        const auto gains = pan(at(s.degrees), s.channels);
        for (uint32_t i = 0; i < s.channels; ++i) {
            CAPTURE(s.channels);
            CAPTURE(s.degrees);
            CAPTURE(i);
            CHECK(std::abs(gains[i] - (i == s.index ? 1.0f : 0.0f)) <= 1e-5f);
        }
    }
    const auto half = pan(at(15), 6); // between the centre and front right
    CHECK(half[1] == Approx(0.70711f));
    CHECK(half[2] == Approx(0.70711f));
    const auto behind = pan(at(180), 8);
    CHECK(behind[4] == Approx(0.70711f));
    CHECK(behind[5] == Approx(0.70711f));
    for (int degrees = 0; degrees < 360; ++degrees) {
        CHECK(pan(at(static_cast<float>(degrees)), 6)[3] == 0.0f);
        CHECK(pan(at(static_cast<float>(degrees)), 8)[3] == 0.0f);
    }
    CHECK(pan({0, 0, 0}, 6)[2] == 1.0f); // the centre gains
    CHECK(pan({0, 1, 0}, 6)[2] == 1.0f); // straight above: no angle
}

TEST_CASE("direction in the listener's space") {
    const auto nearly = [](const Vec3& a, const Vec3& b) {
        return std::abs(a[0] - b[0]) + std::abs(a[1] - b[1]) + std::abs(a[2] - b[2]) <= 1e-5f;
    };
    const Listener l;
    CHECK(nearly(rt::listenerDirection(l, {5, 0, 0}), {1, 0, 0}));
    CHECK(nearly(rt::listenerDirection(l, {0, 5, 0}), {0, 1, 0}));
    CHECK(nearly(rt::listenerDirection(l, {0, 0, -5}), {0, 0, -1}));
    Listener turned{.position = {10, 0, 0}, .forward = {4, 0, 0}, .up = {0.5f, 2, 0}}; // looks along +X; up is not square to it
    CHECK(nearly(rt::listenerDirection(turned, {10, 0, 3}), {1, 0, 0}));
    CHECK(nearly(rt::listenerDirection(turned, {13, 0, 0}), {0, 0, -1}));
    CHECK(nearly(rt::listenerDirection(turned, {10, 3, 0}), {0, 1, 0}));

    const Vec3 none{0, 0, 0};
    CHECK(rt::listenerDirection(l, {0, 0, 0}) == none);
    CHECK(rt::listenerDirection(l, {0.009f, 0, 0}) == none); // closer than 0.01 m
    CHECK(rt::listenerDirection(l, {0.011f, 0, 0}) != none);
    CHECK(rt::listenerDirection({.forward = {0, 0, 0}}, {5, 0, 0}) == none);
    CHECK(rt::listenerDirection({.up = {0, 0, 0}}, {5, 0, 0}) == none);
    CHECK(rt::listenerDirection({.forward = {0, -1, 0}}, {5, 0, 0}) == none); // parallel to up
    CHECK(rt::listenerDirection({.forward = {kNan, 0, 0}}, {5, 0, 0}) == none);
    CHECK(rt::listenerDirection(l, {kInf, 0, 0}) == none);
}

TEST_CASE("evaluateSpatial puts the parts together") {
    Spatial s;
    s.position = {4, 0, 0}; // at the right, points at the listener
    s.direction = {-1, 0, 0};
    s.innerConeAngle = radians(60);
    s.outerConeAngle = radians(120);
    s.outerConeGain = 0.5f;
    s.velocity = {-34.3f, 0, 0};
    rt::SpatialResult r = rt::evaluateSpatial(s, {}, {}, 2);
    CHECK(r.gain == Approx(0.25f));
    CHECK(std::abs(r.pitch - 1.1111f) <= 1e-4f);
    CHECK(r.lowPassHz == 20000.0f); // exactly: "no filter"
    CHECK(r.pan[0] == Approx(0.0f));
    CHECK(r.pan[1] == Approx(1.0f));
    CHECK(r.pan[2] == 0.0f);
    CHECK(r.direction[0] == Approx(1.0f));

    s.direction = {1, 0, 0}; // points away
    CHECK(rt::evaluateSpatial(s, {}, {}, 2).gain == Approx(0.125f));
    CHECK(rt::evaluateSpatial(s, {}, {.dopplerFactor = 0}, 2).pitch == 1.0f);
}

TEST_CASE("occlusion") {
    Spatial s;
    s.occlusion = 1;
    CHECK(rt::evaluateSpatial(s, {}, {}, 2).gain == Approx(0.3f));
    CHECK(rt::evaluateSpatial(s, {}, {}, 2).lowPassHz == Approx(800.0f));
    s.occlusion = 0.5f;
    CHECK(rt::evaluateSpatial(s, {}, {}, 2).gain == Approx(0.65f));
    CHECK(rt::evaluateSpatial(s, {}, {}, 2).lowPassHz == Approx(4000.0f)); // the geometric mean
    s.occlusion = 7;
    CHECK(rt::evaluateSpatial(s, {}, {}, 2).gain == Approx(0.3f));
    for (const float o : {-1.0f, kNan}) {
        s.occlusion = o;
        CHECK(rt::evaluateSpatial(s, {}, {}, 2).gain == 1.0f);
        CHECK(rt::evaluateSpatial(s, {}, {}, 2).lowPassHz == 20000.0f);
    }
}

TEST_CASE("a source at the listener, a degenerate listener, bad numbers: finite, centre gains") {
    const auto centred = [](const rt::SpatialResult& r) {
        return r.pan[0] == Approx(0.70711f) && r.pan[1] == Approx(0.70711f);
    };
    Spatial s;
    s.velocity = {100, 0, 0};
    s.outerConeAngle = s.innerConeAngle = radians(10);
    rt::SpatialResult r = rt::evaluateSpatial(s, {}, {}, 2);
    CHECK(finite(r));
    CHECK(centred(r));
    CHECK(r.gain == 1.0f);
    CHECK(r.pitch == 1.0f);

    s.position = {3, 0, 0};
    r = rt::evaluateSpatial(s, {.forward = {0, 1, 0}}, {}, 2);
    CHECK(finite(r));
    CHECK(centred(r));
    for (const float bad : {kNan, kInf, -kInf, 1e38f}) {
        CAPTURE(bad);
        CHECK(finite(rt::evaluateSpatial({.position = {bad, bad, 0}}, {}, {}, 6)));
        CHECK(finite(rt::evaluateSpatial({.position = {1, 0, 0}, .velocity = {bad, 0, 0}}, {}, {}, 6)));
        CHECK(finite(rt::evaluateSpatial({.position = {1, 0, 0}, .direction = {bad, 0, bad}, .innerConeAngle = 1}, {}, {}, 6)));
        CHECK(finite(rt::evaluateSpatial({.position = {1, 0, 0}}, {.position = {bad, 0, 0}, .up = {bad, 0, 0}}, {}, 6)));
        CHECK(finite(rt::evaluateSpatial({.position = {1, 0, 0}, .innerConeAngle = bad, .outerConeGain = bad}, {}, {}, 6)));
        CHECK(finite(rt::evaluateSpatial({.position = {1, 0, 0}}, {}, {.dopplerFactor = bad, .speedOfSound = bad}, 6)));
    }
}

TEST_SUITE_END();
