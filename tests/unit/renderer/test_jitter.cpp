// Jitter of the camera and the matrices of the camera motion (plan F8 Task 4, engine/renderer/Jitter.h, Velocity.h). CPU only.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "renderer/Jitter.h"
#include "renderer/Velocity.h"
#include "scene/Scene.h"

#include <doctest/doctest.h>

#include <limits>

using namespace eng::renderer;
namespace scene = eng::scene;

namespace {

using P4 = std::array<double, 4>;
P4 transform(const std::array<float, 16>& m, const P4& p) {
    P4 r{};
    for (size_t i = 0; i < 4; ++i) {
        for (size_t k = 0; k < 4; ++k) {
            r[i] += double(m[k * 4 + i]) * p[k];
        }
    }
    return r;
}
std::array<double, 2> pixel(const P4& clip, FgSize size) {
    return {(clip[0] / clip[3] * 0.5 + 0.5) * size.width, (0.5 - clip[1] / clip[3] * 0.5) * size.height};
}
const scene::Mat4 kPerspective = scene::perspectiveRhZo(0.8f, 1.5f, 0.1f, 100.0f);
const scene::Mat4 kInfinite = scene::perspectiveInfiniteRhZo(0.8f, 1.5f, 0.1f);
const scene::Mat4 kOrthographic = scene::orthoRhZo(-3.0f, 3.0f, -2.0f, 2.0f, 0.1f, 100.0f);

} // namespace

TEST_CASE("jitterOffset is Halton (2, 3) minus 0.5") {
    const double expected[8][2] = {{1.0 / 2, 1.0 / 3}, {1.0 / 4, 2.0 / 3}, {3.0 / 4, 1.0 / 9}, {1.0 / 8, 4.0 / 9},
                                   {5.0 / 8, 7.0 / 9}, {3.0 / 8, 2.0 / 9}, {7.0 / 8, 5.0 / 9}, {1.0 / 16, 8.0 / 9}};
    for (uint32_t i = 0; i < 8; ++i) {
        CAPTURE(i);
        const std::array<float, 2> o = jitterOffset(i, 8);
        CHECK(o[0] == static_cast<float>(expected[i][0]) - 0.5f);
        CHECK(o[1] == static_cast<float>(expected[i][1]) - 0.5f);
        CHECK(jitterOffset(i, 8) == o);
        CHECK(jitterOffset(i + 8, 8) == o); // the sequence repeats
    }
    CHECK(jitterOffset(5, 0) == jitterOffset(0, 1)); // no division by zero
    for (const uint32_t n : {8u, 16u, 32u, 64u}) {
        CAPTURE(n);
        double x = 0.0, y = 0.0;
        for (uint32_t i = 0; i < n; ++i) {
            const auto o = jitterOffset(i, n);
            CHECK(std::abs(o[0]) <= 0.5f);
            CHECK(std::abs(o[1]) <= 0.5f);
            x += o[0];
            y += o[1];
        }
        CHECK(std::abs(x / n) <= 0.07);
        CHECK(std::abs(y / n) <= 0.07);
    }
}

TEST_CASE("jitterLength covers every output pixel") {
    CHECK(jitterLength(8, {100, 100}, {100, 100}) == 8);
    CHECK(jitterLength(8, {50, 50}, {100, 100}) == 32);
    CHECK(jitterLength(8, {67, 67}, {100, 100}) == 18); // 17.8
    CHECK(jitterLength(8, {200, 200}, {100, 100}) == 2);
    CHECK(jitterLength(1, {200, 200}, {100, 100}) == 1);
    CHECK(jitterLength(0, {1, 1}, {1, 1}) == 1);
    CHECK(jitterLength(64, {1, 1}, {16384, 16384}) == 65536u); // bounded, no overflow
}

TEST_CASE("applyJitter moves a projected point by the offset") {
    const FgSize size{300, 200};
    const std::array<float, 2> offset{0.25f, -0.4f};
    for (const scene::Mat4* proj : {&kPerspective, &kInfinite, &kOrthographic}) {
        scene::Mat4 jittered = *proj;
        applyJitter(jittered.m, offset, size);
        for (const P4& p : {P4{0, 0, -1, 1}, P4{1, 0.5, -4, 1}, P4{-2, 1.5, -50, 1}}) {
            const auto a = pixel(transform(proj->m, p), size), b = pixel(transform(jittered.m, p), size);
            CHECK(b[0] - a[0] == doctest::Approx(offset[0]).epsilon(1e-3));
            CHECK(b[1] - a[1] == doctest::Approx(offset[1]).epsilon(1e-3));
            CHECK(transform(proj->m, p)[2] == transform(jittered.m, p)[2]);
        }
    }
}

TEST_CASE("reprojection: points and the background") {
    const FgSize size{256, 256};
    const scene::Mat4 now = scene::lookAt({1, 2, 5}, {0, 0, 0}, {0, 1, 0}), before = scene::lookAt({1.4f, 1.8f, 5}, {0.3f, 0, 0}, {0, 1, 0});
    for (const scene::Mat4* proj : {&kPerspective, &kInfinite, &kOrthographic}) {
        const scene::Mat4 a = *proj * now, b = *proj * before;
        const Reprojection still = reprojection(a.m, a.m);
        CHECK(still.points == scene::Mat4::identity().m);
        CHECK(still.background == scene::Mat4::identity().m);
        const Reprojection r = reprojection(a.m, b.m);
        for (const P4& p : {P4{0, 0, 0, 1}, P4{1, 0.5, -2, 1}, P4{-1, 1, 1, 1}}) {
            const P4 clip = transform(a.m, p);
            const P4 ndc{clip[0] / clip[3], clip[1] / clip[3], clip[2] / clip[3], 1.0};
            const auto e = pixel(transform(b.m, p), size), g = pixel(transform(r.points, ndc), size);
            CHECK(std::abs(e[0] - g[0]) < 0.01);
            CHECK(std::abs(e[1] - g[1]) < 0.01);
        }
        if (proj != &kOrthographic) {
            // A direction: the same pixel as a point 1e7 away.
            const P4 distant{2e6, -1.5e6, -1e7, 1}, clip = transform(a.m, distant);
            const auto e = pixel(transform(b.m, distant), size);
            const auto g = pixel(transform(r.background, {clip[0] / clip[3], clip[1] / clip[3], 1.0, 1.0}), size);
            CHECK(std::abs(e[0] - g[0]) < 0.01);
            CHECK(std::abs(e[1] - g[1]) < 0.01);
        } else {
            CHECK(r.background == r.points);
        }
    }
    std::array<float, 16> singular{};
    CHECK(reprojection(singular, kPerspective.m).points == scene::Mat4::identity().m);
}

TEST_CASE("HistoryGuard: what starts a new history") {
    HistoryGuard g;
    HistoryGuard::State s{1, 640, 480, true, 100};
    CHECK(g.changed(s, 0.0)); // the first frame
    CHECK(g.step() == 0.0);
    CHECK_FALSE(g.changed(s, 0.0));
    CHECK(g.step() == 0.0);
    CHECK_FALSE(g.changed(s, 0.25));
    CHECK(g.step() == 0.25);
    CHECK(g.changed(s, 0.51));
    CHECK(g.step() == 0.0); // a jump is not a step
    CHECK_FALSE(g.changed(s, 0.52));
    CHECK(g.step() == doctest::Approx(0.01));
    CHECK(g.changed(s, 0.5)); // back
    CHECK(g.step() == 0.0);
    CHECK_FALSE(g.changed(s, 0.5));
    for (HistoryGuard::State t : {HistoryGuard::State{2, 640, 480, true, 100}, HistoryGuard::State{1, 641, 480, true, 100},
                                  HistoryGuard::State{1, 640, 481, true, 100}, HistoryGuard::State{1, 640, 480, false, 100},
                                  HistoryGuard::State{1, 640, 480, true, 50}, HistoryGuard::State{1, 640, 480, true, 100, 16},
                                  HistoryGuard::State{1, 640, 480, true, 100, 8, 0.5f},
                                  HistoryGuard::State{1, 640, 480, true, 100, 8, 0.9f, eng::upscale::Kind::Dlss},
                                  HistoryGuard::State{1, 640, 480, true, 100, 8, 0.9f, eng::upscale::Kind::None,
                                                      eng::upscale::Quality::Performance}}) {
        CHECK(g.changed(t, 0.5));
        CHECK_FALSE(g.changed(t, 0.5));
        CHECK(g.changed(s, 0.5));
    }
    CHECK_FALSE(continuousStep(std::numeric_limits<double>::quiet_NaN()));
}
