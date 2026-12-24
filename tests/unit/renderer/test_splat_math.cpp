// KHR_gaussian_splatting math without a GPU (plan F6b Task 3): engine/renderer/SplatMath.h against hand-computed keys,
// std::stable_sort and the Python model (scripts/f06b_splat_model.py --values).
//
//   renderer_splat_math_tests [doctest options]      (ctest unit.renderer.splat_math)
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "asset/GltfLoader.h"
#include "renderer/SplatMath.h"
#include "scene/Math.h"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <numeric>
#include <random>
#include <string>
#include <vector>

using namespace eng::renderer;
using eng::asset::SplatCloud;
using eng::scene::Mat4;
using eng::scene::Vec3;

namespace {

std::filesystem::path u8(std::string_view s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

Vec3 vec3(const nlohmann::json& j) {
    return {j.at(0).get<float>(), j.at(1).get<float>(), j.at(2).get<float>()};
}

SplatCamera cameraOf(const nlohmann::json& j, float size) {
    SplatCamera c;
    c.position = vec3(j.at("position"));
    c.view = eng::scene::lookAt(c.position, vec3(j.at("target")), vec3(j.at("up")));
    c.znear = j.at("znear").get<float>();
    const float zfar = j.at("zfar").get<float>(), yfov = j.at("yfov").get<float>();
    c.proj = zfar > 0.0f ? eng::scene::perspectiveRhZo(yfov, 1.0f, c.znear, zfar)
                         : eng::scene::perspectiveInfiniteRhZo(yfov, 1.0f, c.znear);
    c.width = c.height = size;
    return c;
}

// Sigma' in pixels (y up) from the ellipse axes of a view.
struct Cov {
    double xx, xy, yy;
};
Cov covariance(const SplatView& v, float width, float height) {
    const double ax = v.axes[0] * width / 2.0, ay = v.axes[1] * height / 2.0;
    const double bx = v.axes[2] * width / 2.0, by = v.axes[3] * height / 2.0;
    return {ax * ax + bx * bx, ax * ay + bx * by, ay * ay + by * by};
}

SplatCloud cloudOf(uint32_t count, float scale = 0.1f) {
    SplatCloud c;
    c.count = count;
    c.position.assign(count, {0.0f, 0.0f, 0.0f});
    c.covariance.assign(count, {scale * scale, 0, 0, scale * scale, 0, scale * scale});
    c.opacity.assign(count, 1.0f);
    c.importance.assign(count, 1.0f);
    c.sh.assign(count, {0.0f, 0.0f, 0.0f});
    return c;
}

SplatCamera frontCamera(float z = 5.0f) {
    SplatCamera c;
    c.position = {0.0f, 0.0f, z};
    c.view = eng::scene::lookAt(c.position, {0, 0, 0}, {0, 1, 0});
    c.znear = 0.1f;
    c.proj = eng::scene::perspectiveRhZo(0.8f, 1.0f, c.znear, 100.0f);
    c.width = c.height = 512.0f;
    return c;
}

} // namespace

TEST_SUITE("renderer.splat_math") {

TEST_CASE("splatKey: 20 hand-computed values") {
    constexpr float inf = std::numeric_limits<float>::infinity();
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    const Mat4 one = Mat4::identity();
    Mat4 moved = one; // x' = 2 x + 1, y' = 2 y + 2, z' = 2 z + 3
    moved.at(0, 0) = moved.at(1, 1) = moved.at(2, 2) = 2.0f;
    moved.at(0, 3) = 1.0f, moved.at(1, 3) = 2.0f, moved.at(2, 3) = 3.0f;
    Mat4 swapped; // x' = z, y' = x, z' = y
    swapped.m.fill(0.0f);
    swapped.at(0, 2) = swapped.at(1, 0) = swapped.at(2, 1) = swapped.at(3, 3) = 1.0f;
    struct Case {
        Mat4 world;
        Vec3 p, camera;
        uint32_t key; // 0x7FFFFFFF - the bits of d2
    };
    const Case cases[20] = {
        {one, {0, 0, 0}, {0, 0, 0}, 0x7FFFFFFFu},           // d2 = 0
        {one, {1, 0, 0}, {0, 0, 0}, 0x407FFFFFu},           // 1
        {one, {0, 1, 0}, {0, 0, 0}, 0x407FFFFFu},           // 1
        {one, {0, 0, -1}, {0, 0, 0}, 0x407FFFFFu},          // 1
        {one, {3, 4, 0}, {0, 0, 0}, 0x3E37FFFFu},           // 25
        {one, {3, 4, 12}, {0, 0, 0}, 0x3CD6FFFFu},          // 169
        {one, {0.5f, 0, 0}, {0, 0, 0}, 0x417FFFFFu},        // 0.25
        {one, {0, 0, 0}, {1, 2, 3}, 0x3E9FFFFFu},           // 14
        {moved, {0, 0, 0}, {0, 0, 0}, 0x3E9FFFFFu},         // 14
        {moved, {1, 1, 1}, {0, 0, 0}, 0x3DB7FFFFu},         // 9 + 16 + 25 = 50
        {moved, {1, 1, 1}, {3, 4, 5}, 0x7FFFFFFFu},         // 0
        {swapped, {1, 2, 3}, {3, 1, 5}, 0x3EEFFFFFu},       // (0, 0, -3): 9
        {one, {4096, 0, 0}, {0, 0, 0}, 0x347FFFFFu},        // 2^24
        {one, {1.0842022e-19f, 0, 0}, {0, 0, 0}, 0x7F7FFFFFu}, // 2^-63 squared = FLT_MIN, the smallest that counts
        {one, {1e-19f, 0, 0}, {0, 0, 0}, 0x7FFFFFFFu},      // 1e-38: denormal, counts as 0
        {one, {1e-30f, 0, 0}, {0, 0, 0}, 0x7FFFFFFFu},      // underflow to 0
        {one, {1e20f, 0, 0}, {0, 0, 0}, kSplatNoKey},       // overflow
        {one, {inf, 0, 0}, {0, 0, 0}, kSplatNoKey},
        {one, {inf, 0, 0}, {inf, 0, 0}, kSplatNoKey},       // inf - inf
        {one, {nan, 0, 0}, {0, 0, 0}, kSplatNoKey},
    };
    for (int i = 0; i < 20; ++i) {
        CAPTURE(i);
        CHECK(splatKey(cases[i].world, cases[i].p, cases[i].camera) == cases[i].key);
    }
}

TEST_CASE("splatKey: 10,000 random points sort as a stable sort by descending d2") {
    std::mt19937 rng(1);
    std::uniform_real_distribution<float> u(-10.0f, 10.0f);
    Mat4 world;
    for (int c = 0; c < 4; ++c) {
        for (int r = 0; r < 3; ++r) {
            world.at(r, c) = u(rng) * 0.2f;
        }
    }
    const Vec3 camera{u(rng), u(rng), u(rng)};
    constexpr uint32_t n = 10000;
    std::vector<Vec3> p(n);
    for (uint32_t i = 0; i < n; ++i) {
        p[i] = i % 7 == 6 ? p[i - 6] : Vec3{u(rng), u(rng), u(rng)}; // duplicates: ties
    }
    std::vector<uint32_t> keys(n), order(n), want(n);
    std::vector<float> d2(n);
    for (uint32_t i = 0; i < n; ++i) {
        keys[i] = splatKey(world, p[i], camera);
        float d[3];
        for (int r = 0; r < 3; ++r) {
            volatile float s = world.at(r, 0) * p[i][0]; // volatile: one rounding per operation
            volatile float t = world.at(r, 1) * p[i][1];
            s = s + t;
            t = world.at(r, 2) * p[i][2];
            s = s + t;
            s = s + world.at(r, 3);
            s = s - camera[r];
            d[r] = s;
        }
        volatile float a = d[0] * d[0], b = d[1] * d[1];
        a = a + b;
        b = d[2] * d[2];
        a = a + b;
        d2[i] = a;
    }
    sortByKey(keys, order);
    std::iota(want.begin(), want.end(), 0u);
    std::stable_sort(want.begin(), want.end(), [&](uint32_t a, uint32_t b) { return d2[a] > d2[b]; });
    CHECK(order == want);
}

TEST_CASE("sortByKey equals std::stable_sort") {
    std::mt19937 rng(2);
    for (const uint32_t n : {0u, 1u, 255u, 65537u}) {
        for (const uint32_t mask : {0xFFFFFFFFu, 0x3u, 0x0u}) { // random, many ties, all equal
            CAPTURE(n);
            CAPTURE(mask);
            std::vector<uint32_t> keys(n), order(n, 7u), want(n);
            for (uint32_t& k : keys) {
                k = rng() & mask;
            }
            if (n > 1) {
                keys[1] = kSplatNoKey;
            }
            sortByKey(keys, order);
            std::iota(want.begin(), want.end(), 0u);
            std::stable_sort(want.begin(), want.end(), [&](uint32_t a, uint32_t b) { return keys[a] < keys[b]; });
            CHECK(order == want);
        }
    }
}

TEST_CASE("splatView equals the Python model for 20 splats") {
    std::ifstream in(u8(ENG_TEST_DATA_DIR) / "f06b_model_values.json", std::ios::binary);
    REQUIRE(in.good());
    const nlohmann::json doc = nlohmann::json::parse(in);
    const float size = doc.at("size").get<float>();
    REQUIRE(doc.at("views").size() == 20);
    std::map<std::string, eng::asset::ModelData> models;
    for (const nlohmann::json& v : doc.at("views")) {
        const std::string file = v.at("file");
        CAPTURE(file);
        CAPTURE(v.at("splat").get<uint32_t>());
        if (!models.count(file)) {
            auto m = eng::asset::loadGltf(u8(ENG_TEST_ASSET_DIR) / u8(file), eng::asset::LoadOptions{}, nullptr);
            REQUIRE_MESSAGE(m.has_value(), (m ? std::string() : m.error().message));
            models.emplace(file, std::move(*m));
        }
        const auto& prim = models.at(file).meshes.at(v.at("mesh")).primitives.at(v.at("primitive"));
        REQUIRE(prim.splats);
        Mat4 world;
        for (size_t i = 0; i < 16; ++i) {
            world.m[i] = v.at("world").at(i).get<float>();
        }
        const SplatCamera camera = cameraOf(v.at("camera"), size);
        const SplatView got = splatView(*prim.splats, v.at("splat"), world, camera, 3);
        const auto closeTo = [](double a, double b, double scale) { return std::abs(a - b) <= 1e-4 * scale; };
        CHECK(closeTo(got.center[0], v.at("mean").at(0).get<double>() / size * 2.0 - 1.0, 1.0));
        CHECK(closeTo(got.center[1], 1.0 - v.at("mean").at(1).get<double>() / size * 2.0, 1.0));
        CHECK(closeTo(got.center[2], v.at("depth").get<double>(), 1.0));
        CHECK(closeTo(got.opacity, v.at("opacity").get<double>(), 1.0));
        const Cov cov = covariance(got, size, size);
        const double xx = v.at("cov").at(0), xy = v.at("cov").at(1), yy = v.at("cov").at(2); // y down
        CHECK(closeTo(cov.xx, xx, xx + yy));
        CHECK(closeTo(cov.xy, -xy, xx + yy));
        CHECK(closeTo(cov.yy, yy, xx + yy));
        // major axis first, both axes orthogonal in pixels
        CHECK(std::hypot(got.axes[0], got.axes[1]) >= std::hypot(got.axes[2], got.axes[3]) * (1.0f - 1e-5f));
        for (int k = 0; k < 3; ++k) {
            CHECK(closeTo(got.color[k], v.at("color").at(k).get<double>(), 1.0));
        }
    }
}

TEST_CASE("splatView: near plane, degenerate worlds, dropped and huge splats, no NaN (Review Focus 2, 5)") {
    SplatCloud c = cloudOf(4);
    c.position[1] = {0.0f, 0.0f, 4.95f}; // 0.05 in front of the camera, inside znear 0.1
    c.position[2] = {0.0f, 0.0f, 8.0f};  // behind the camera
    c.opacity[3] = 0.0f;
    const SplatCamera camera = frontCamera();
    const Mat4 one = Mat4::identity();
    CHECK(splatView(c, 0, one, camera, 3).opacity == 1.0f);
    CHECK(splatView(c, 1, one, camera, 3).opacity == 0.0f);
    CHECK(splatView(c, 2, one, camera, 3).opacity == 0.0f);
    CHECK(splatView(c, 3, one, camera, 3).opacity == 0.0f);
    Mat4 flat = one;
    flat.at(1, 1) = 0.0f; // a zero-length column
    CHECK(splatView(c, 0, flat, camera, 3).opacity == 0.0f);
    Mat4 bad = one;
    bad.at(0, 3) = std::numeric_limits<float>::infinity();
    CHECK(splatView(c, 0, bad, camera, 3).opacity == 0.0f);
    // A flat splat seen edge-on: the low-pass keeps a minor axis of sqrt(0.3) px.
    c.covariance[0] = {1.0f, 0, 0, 0, 0, 1.0f};
    const SplatView edge = splatView(c, 0, one, camera, 3);
    CHECK(edge.opacity == 1.0f);
    CHECK(std::hypot(edge.axes[2], edge.axes[3]) * 256.0f == doctest::Approx(std::sqrt(0.3)).epsilon(1e-4));
    // Huge but finite: stays, finite.
    c.covariance[0] = {1e30f, 0, 0, 1e30f, 0, 1e30f};
    const SplatView huge = splatView(c, 0, one, camera, 3);
    CHECK(huge.opacity == 1.0f);
    CHECK(huge.axes[0] > 1e10f);
    for (const float a : huge.axes) {
        CHECK(std::isfinite(a));
    }
    // A mirrored world is defined: the same ellipse mirrored.
    c.covariance[0] = {0.04f, 0.01f, 0, 0.01f, 0, 0.01f};
    Mat4 mirror = one;
    mirror.at(0, 0) = -1.0f;
    const Cov a = covariance(splatView(c, 0, one, camera, 3), 512, 512);
    const Cov b = covariance(splatView(c, 0, mirror, camera, 3), 512, 512);
    CHECK(b.xx == doctest::Approx(a.xx).epsilon(1e-4));
    CHECK(b.xy == doctest::Approx(-a.xy).epsilon(1e-4));
    CHECK(splatInstance(mirror, camera).determinant == doctest::Approx(-1.0));
}

TEST_CASE("an orthographic camera: constant Jacobian, view-axis SH direction, view depth as sort distance") {
    SplatCloud c = cloudOf(3);
    c.shDegree = 1;
    c.sh.assign(3 * 4, {0.0f, 0.0f, 0.0f});
    for (int i = 0; i < 3; ++i) {
        c.sh[size_t(i) * 4 + 2] = {1.0f, 0.0f, 0.0f}; // red = 0.5 + 0.4886 z
    }
    c.position = {{0, 0, 0}, {1.5f, 0, 0}, {0, 1.0f, 1.0f}};
    SplatCamera camera = frontCamera();
    camera.orthographic = true;
    camera.proj = eng::scene::orthoRhZo(-2, 2, -2, 2, 0.1f, 100.0f);
    const Mat4 one = Mat4::identity();
    const SplatView a = splatView(c, 0, one, camera, 3), b = splatView(c, 1, one, camera, 3);
    CHECK(b.center[0] == doctest::Approx(0.75));
    CHECK(a.center[2] == doctest::Approx(b.center[2]));
    const Cov ca = covariance(a, 512, 512), cb = covariance(b, 512, 512);
    CHECK(ca.xx == doctest::Approx(0.01 * 128 * 128 + 0.3).epsilon(1e-4)); // 128 px per unit
    CHECK(cb.xx == doctest::Approx(ca.xx).epsilon(1e-5));
    CHECK(cb.yy == doctest::Approx(ca.yy).epsilon(1e-5));
    CHECK(a.color[0] == doctest::Approx(0.5 - 0.4886025).epsilon(1e-4)); // direction (0, 0, -1)
    CHECK(b.color[0] == a.color[0]);
    const SplatKeyFrame f = splatKeyFrame(one, camera);
    const uint32_t k0 = splatKey(f.world, c.position[0], f.camera), k1 = splatKey(f.world, c.position[1], f.camera),
                   k2 = splatKey(f.world, c.position[2], f.camera);
    CHECK(k0 == k1); // the same view depth, off axis or not
    CHECK(k2 > k0);  // nearer: drawn later
}

TEST_CASE("selectSplats: quotas, remainder, importance ties") {
    SplatCloud a = cloudOf(5), b = cloudOf(3);
    a.importance = {1, 3, 3, 2, 3};
    const SplatCloud* both[] = {&a, &b, &a};
    CHECK(selectSplats(both, 13).size() == 13); // everything
    CHECK(selectSplats(both, 100).size() == 13);
    // budget 6 of 13: floor(30 / 13) = 2, floor(18 / 13) = 1, 2; the remainder 1 goes to instance 0.
    const std::vector<SplatRef> r = selectSplats(both, 6);
    const uint32_t want[6][2] = {{0, 1}, {0, 2}, {0, 4}, {1, 0}, {2, 1}, {2, 2}};
    REQUIRE(r.size() == 6);
    for (size_t i = 0; i < 6; ++i) {
        CAPTURE(i);
        CHECK(r[i].instance == want[i][0]);
        CHECK(r[i].splat == want[i][1]);
    }
    CHECK(selectSplats({}, 10).empty());
    SplatCloud none = cloudOf(0);
    const SplatCloud* empty[] = {&none, &b};
    const std::vector<SplatRef> e = selectSplats(empty, 2);
    REQUIRE(e.size() == 2);
    CHECK(e[0].instance == 1);
    CHECK(e[1].splat == 1);
}

TEST_CASE("selectSplats: 65,536 instances of 4,194,304 splats stay inside the budget (Review Focus 4)") {
    SplatCloud c;
    c.count = 4194304;
    c.importance.assign(c.count, 1.0f);
    c.importance[c.count - 1] = 2.0f;
    const std::vector<const SplatCloud*> instances(65536, &c);
    const std::vector<SplatRef> r = selectSplats(instances, 4194304);
    REQUIRE(r.size() == 4194304);
    CHECK(r[0].splat == 0);
    CHECK(r[63].splat == c.count - 1); // the most important one is kept by every instance
    CHECK(r[64].instance == 1);
    CHECK(r.back().instance == 65535);
    CHECK(selectSplats(instances, 1000).size() == 1000);
}

} // TEST_SUITE
