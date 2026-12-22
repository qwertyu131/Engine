// KHR_gaussian_splatting loader (plan F6b Task 1), suite asset.splat: SplatCloud against the extension README, the
// hostile-input rules (tests/assets/f06b/bad, scripts/make_f06b_assets.py), r.Asset.MaxSplats, and the Khronos regression
// files (tests/assets/gltf-splat-tests, scripts/fetch_assets.py).
#include "AssetTestEnv.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <set>

using namespace eng;
using namespace eng::asset;
using namespace eng::asset::test;

namespace {

std::filesystem::path f06bDir() {
    return u8path(ENG_TEST_F06B_ASSETS);
}

// The splat clouds of the file in mesh / primitive order.
std::vector<const SplatCloud*> clouds(const ModelData& m) {
    std::vector<const SplatCloud*> out;
    for (const Mesh& mesh : m.meshes) {
        for (const Primitive& p : mesh.primitives) {
            if (p.splats) {
                out.push_back(p.splats.get());
            }
        }
    }
    return out;
}

const SplatCloud& only(const ModelData& m) {
    const auto c = clouds(m);
    REQUIRE(c.size() == 1);
    return *c[0];
}

// R * diag(s)^2 * R^T of a unit quaternion, xx xy xz yy yz zz, from the rotated axes (not the loader's formula).
std::array<double, 6> covarianceOf(const std::array<double, 4>& q, const std::array<double, 3>& s) {
    std::array<double, 6> c{};
    for (int k = 0; k < 3; ++k) {
        // v + 2 w (u x v) + 2 u x (u x v) for the unit axis k
        std::array<double, 3> v{};
        v[k] = 1.0;
        const auto cross = [](const std::array<double, 3>& a, const std::array<double, 3>& b) {
            return std::array<double, 3>{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        };
        const std::array<double, 3> u{q[0], q[1], q[2]};
        const auto uv = cross(u, v);
        const auto uuv = cross(u, uv);
        for (int i = 0; i < 3; ++i) {
            v[i] = (v[i] + 2.0 * q[3] * uv[i] + 2.0 * uuv[i]) * s[k];
        }
        c[0] += v[0] * v[0], c[1] += v[0] * v[1], c[2] += v[0] * v[2];
        c[3] += v[1] * v[1], c[4] += v[1] * v[2], c[5] += v[2] * v[2];
    }
    return c;
}

nlohmann::json readJson(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "missing " << toUtf8(p) << " (run python scripts/make_f06b_assets.py)");
    return nlohmann::json::parse(in);
}

void checkFinite(const SplatCloud& c) {
    const size_t coefficients = static_cast<size_t>(c.shDegree + 1) * static_cast<size_t>(c.shDegree + 1);
    REQUIRE(c.position.size() == c.count);
    REQUIRE(c.covariance.size() == c.count);
    REQUIRE(c.opacity.size() == c.count);
    REQUIRE(c.importance.size() == c.count);
    REQUIRE(c.sh.size() == c.count * coefficients);
    bool ok = true;
    for (uint32_t i = 0; i < c.count; ++i) {
        for (const float v : c.position[i]) {
            ok = ok && std::abs(v) <= 1e15f;
        }
        for (const float v : c.covariance[i]) {
            ok = ok && std::isfinite(v);
        }
        ok = ok && c.opacity[i] >= 0.0f && c.opacity[i] <= 1.0f && std::isfinite(c.importance[i]) && c.importance[i] >= 0.0f;
    }
    for (const Vec3& s : c.sh) {
        for (const float v : s) {
            ok = ok && std::abs(v) <= 65504.0f;
        }
    }
    CHECK(ok);
}

} // namespace

TEST_SUITE_BEGIN("asset.splat");

TEST_CASE("one_splat: covariance = R * S^2 * R^T, opacity, SH 0, the POINTS data stays") {
    const Loaded l = load(f06bDir() / "one_splat.gltf");
    const ModelData& m = ok(l);
    const SplatCloud& c = only(m);
    checkFinite(c);
    REQUIRE(c.count == 1);
    CHECK(c.shDegree == 0);
    CHECK(c.colorSpace == SplatColorSpace::SrgbRec709Display);
    // The fixture: scale (0.6, 0.25, 0.1), 50 degrees about (1, 2, 3), opacity 0.9, colour (0.9, 0.4, 0.1).
    const double half = 25.0 * 3.14159265358979323846 / 180.0, n = std::sqrt(14.0);
    const auto expected = covarianceOf({std::sin(half) / n, 2.0 * std::sin(half) / n, 3.0 * std::sin(half) / n, std::cos(half)},
                                       {0.6, 0.25, 0.1});
    for (int k = 0; k < 6; ++k) {
        CAPTURE(k);
        CHECK(std::abs(double(c.covariance[0][k]) - expected[k]) <= 1e-6);
    }
    CHECK(c.position[0] == Vec3{0.0f, 0.0f, 0.0f});
    CHECK(c.opacity[0] == doctest::Approx(0.9f));
    CHECK(c.importance[0] == doctest::Approx(0.9 * (0.6 * 0.25 + 0.25 * 0.1 + 0.1 * 0.6)).epsilon(1e-6));
    CHECK(c.sh[0][0] == doctest::Approx(0.4 / 0.2820947917738781).epsilon(1e-6));
    CHECK(c.sh[0][2] == doctest::Approx(-0.4 / 0.2820947917738781).epsilon(1e-6));
    const Primitive& p = m.meshes[0].primitives[0];
    CHECK(p.topology == Topology::PointList);
    CHECK(p.vertexCount == 1);
    CHECK(p.position.size() == 1);
    CHECK_FALSE(l.has(Diagnostic::Warning, "")); // no warning at all
}

TEST_CASE("quantized equals its float twin") {
    const Loaded q = load(f06bDir() / "quantized.gltf");
    const Loaded f = load(f06bDir() / "quantized_float.gltf");
    const auto a = clouds(ok(q)), b = clouds(ok(f));
    REQUIRE(a.size() == 4);
    REQUIRE(b.size() == 4);
    for (size_t m = 0; m < 4; ++m) {
        REQUIRE(a[m]->count == b[m]->count);
        for (uint32_t i = 0; i < a[m]->count; ++i) {
            CAPTURE(m);
            CAPTURE(i);
            const auto &x = a[m]->covariance[i], &y = b[m]->covariance[i];
            const float size = std::max(1.0f, y[0] + y[3] + y[5]); // clouds 1 and 2 have scales far above 1 (integers)
            for (int k = 0; k < 6; ++k) {
                CHECK(std::abs(x[k] - y[k]) <= 1e-3f * size);
            }
            CHECK(std::abs(a[m]->opacity[i] - b[m]->opacity[i]) <= 1e-3f);
            CHECK(a[m]->sh[i] == b[m]->sh[i]);
        }
    }
    CHECK_FALSE(q.has(Diagnostic::Warning, "")); // snorm8 / snorm16 quaternions are inside the tolerance
}

TEST_CASE("sh1 .. sh3: degree, count and splat-major coefficients in README order") {
    for (int degree = 1; degree <= 3; ++degree) {
        CAPTURE(degree);
        const std::filesystem::path path = f06bDir() / u8path("sh" + std::to_string(degree) + ".gltf");
        const Loaded l = load(path);
        const SplatCloud& c = only(ok(l));
        checkFinite(c);
        REQUIRE(c.count == 25);
        REQUIRE(c.shDegree == degree);
        // Every coefficient arrives once: the fixture's values are pairwise distinct.
        const nlohmann::json doc = readJson(path);
        const auto& attributes = doc["meshes"][0]["primitives"][0]["attributes"];
        std::set<std::array<float, 3>> distinct;
        size_t index = 0;
        const size_t per = static_cast<size_t>(degree + 1) * static_cast<size_t>(degree + 1);
        for (int d = 0; d <= degree; ++d) {
            for (int n = 0; n < 2 * d + 1; ++n, ++index) {
                const std::string name = "KHR_gaussian_splatting:SH_DEGREE_" + std::to_string(d) + "_COEF_" + std::to_string(n);
                CAPTURE(name);
                REQUIRE(attributes.contains(name));
                for (uint32_t i = 0; i < c.count; ++i) {
                    distinct.insert(c.sh[i * per + index]);
                }
            }
        }
        CHECK(distinct.size() == c.count * per);
    }
    // The order: attribute (l, n) -> l * l + n, against the generator's values of the last splat of sh3.
    const Loaded l = load(f06bDir() / "sh3.gltf");
    const SplatCloud& c = only(ok(l));
    const nlohmann::json order = readJson(f06bDir() / "sh3_order.json");
    REQUIRE(order.size() == 16);
    for (size_t k = 0; k < 16; ++k) {
        CAPTURE(k);
        for (size_t ch = 0; ch < 3; ++ch) {
            CHECK(c.sh[24 * 16 + k][ch] == doctest::Approx(order[k][ch].get<double>()).epsilon(1e-6));
        }
    }
}

TEST_CASE("colour spaces, several clouds and meshes beside them") {
    const Loaded l = load(f06bDir() / "srgb_and_lin.gltf");
    const auto c = clouds(ok(l));
    REQUIRE(c.size() == 2);
    CHECK(c[0]->colorSpace == SplatColorSpace::SrgbRec709Display);
    CHECK(c[1]->colorSpace == SplatColorSpace::LinRec709Display);
    const Loaded g = load(f06bDir() / "cloud_glass_cloud.gltf");
    const ModelData& m = ok(g);
    REQUIRE(m.meshes.size() == 3);
    CHECK(m.meshes[0].primitives[0].splats);
    CHECK_FALSE(m.meshes[1].primitives[0].splats);
    CHECK(m.meshes[2].primitives[0].splats);
}

TEST_CASE("every valid fixture loads without a warning") {
    size_t seen = 0;
    for (const auto& e : std::filesystem::directory_iterator(f06bDir())) {
        const std::string name = toUtf8(e.path().filename());
        if (!e.is_regular_file() || name == "sh3_order.json") {
            continue;
        }
        CAPTURE(name);
        ++seen;
        const Loaded l = load(e.path());
        if (name == "required.gltf") {
            // Extensions.cpp flips to Supported with the renderer (plan F6b Task 3).
            REQUIRE_FALSE(l.model.has_value());
            CHECK(l.model.error().exitCode == 2);
            CHECK(l.model.error().message.find("KHR_gaussian_splatting is supported from F6b") != std::string::npos);
            continue;
        }
        for (const SplatCloud* c : clouds(ok(l))) {
            checkFinite(*c);
        }
        CHECK_FALSE(clouds(ok(l)).empty());
        CHECK_MESSAGE(!l.has(Diagnostic::Warning, ""), l.all());
    }
    CHECK(seen >= 16);
}

TEST_CASE("every f06b bad/ fixture: exit 2 with its message or a warning and a defined cloud") {
    const std::filesystem::path dir = f06bDir() / "bad";
    const nlohmann::json manifest = readJson(dir / "expected.json");
    std::set<std::string> listed;
    for (const auto& f : manifest.at("fixtures")) {
        const std::string file = f.at("file").get<std::string>();
        CAPTURE(file);
        listed.insert(file);
        const Loaded l = load(dir / u8path(file));
        if (f.contains("exit")) {
            REQUIRE_FALSE_MESSAGE(l.model.has_value(), "loaded although the README forbids it");
            CAPTURE(l.model.error().message);
            CHECK(l.model.error().exitCode == 2);
            CHECK(l.model.error().message.find(f.at("message").get<std::string>()) != std::string::npos);
            continue;
        }
        const ModelData& m = ok(l);
        CHECK_MESSAGE(l.has(Diagnostic::Warning, f.at("warning").get<std::string>()), l.all());
        const auto warnings = std::count_if(l.diags.begin(), l.diags.end(),
                                            [](const Diagnostic& d) { return d.level == Diagnostic::Warning; });
        CHECK_MESSAGE(warnings <= 2, l.all()); // one per primitive and kind (+ an unknown extension in extensionsUsed)
        for (const SplatCloud* c : clouds(m)) {
            CHECK(c->count == 3);
            checkFinite(*c);
        }
        for (const Mesh& mesh : m.meshes) {
            for (const Primitive& p : mesh.primitives) {
                for (int k = 0; k < 3; ++k) {
                    CHECK(std::isfinite(p.bounds.min[k]));
                    CHECK(std::isfinite(p.bounds.max[k]));
                }
            }
        }
    }
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        const std::string name = toUtf8(e.path().filename());
        if (name != "expected.json") {
            CHECK_MESSAGE(listed.count(name) == 1, name << " is not in expected.json");
        }
    }
}

TEST_CASE("the value rules: what a bad splat becomes") {
    const auto second = [](const char* file) {
        const Loaded l = load(f06bDir() / "bad" / file);
        return only(ok(l));
    };
    for (const char* file : {"position_nan.gltf", "position_inf.gltf", "scale_nan.gltf", "rotation_nan.gltf",
                             "opacity_nan.gltf", "sh_inf.gltf"}) {
        CAPTURE(file);
        const SplatCloud c = second(file);
        CHECK(c.position[1] == Vec3{0.0f, 0.0f, 0.0f});
        CHECK(c.opacity[1] == 0.0f);
        CHECK(c.importance[1] == 0.0f);
        CHECK(c.covariance[1] == std::array<float, 6>{});
        CHECK(c.sh[1] == Vec3{0.0f, 0.0f, 0.0f});
        CHECK(c.opacity[0] > 0.0f); // the others stay
        CHECK(c.opacity[2] > 0.0f);
    }
    const float v = 0.2f * 0.2f;
    {
        const SplatCloud c = second("scale_negative.gltf");
        CHECK(c.covariance[1][0] == doctest::Approx(v));
        CHECK(c.covariance[1][3] == 0.0f);
        CHECK(c.covariance[1][5] == doctest::Approx(v));
        CHECK(c.opacity[1] > 0.0f);
    }
    CHECK(second("opacity_above_one.gltf").opacity[1] == 1.0f);
    CHECK(second("opacity_negative.gltf").opacity[1] == 0.0f);
    for (const char* file : {"rotation_not_unit.gltf", "rotation_snorm8_not_unit.gltf", "rotation_zero.gltf"}) {
        CAPTURE(file);
        const SplatCloud c = second(file);
        CHECK(c.covariance[1][0] == doctest::Approx(v));
        CHECK(c.covariance[1][1] == doctest::Approx(0.0f));
        CHECK(c.covariance[1][3] == doctest::Approx(v));
        CHECK(c.covariance[1][5] == doctest::Approx(v));
    }
    CHECK(second("scale_huge.gltf").covariance[1][3] == doctest::Approx(1e30f));
    CHECK(second("position_huge.gltf").position[1][2] == -1e15f);
    CHECK(second("sh_huge.gltf").sh[1][0] == 65504.0f);
    CHECK(second("color_space_unknown.gltf").colorSpace == SplatColorSpace::LinRec709Display);
    // Vertex animation data does not reach the renderer.
    for (const char* file : {"morph_targets.gltf", "joints.gltf", "skin.gltf"}) {
        CAPTURE(file);
        const Loaded l = load(f06bDir() / "bad" / file);
        const Primitive& p = ok(l).meshes[0].primitives[0];
        CHECK(p.targets.empty());
        CHECK(p.joints[0].empty());
        CHECK(p.weights[0].empty());
    }
    // The compressed primitive is dropped; the rest of the file loads.
    const Loaded l = load(f06bDir() / "bad" / "unknown_compression.gltf");
    CHECK(ok(l).meshes[0].primitives.empty());
}

TEST_CASE("r.Asset.MaxSplats keeps the first splats with a warning") {
    LoadOptions o;
    o.maxSplats = 3;
    const Loaded all = load(f06bDir() / "sh2.gltf");
    const Loaded few = load(f06bDir() / "sh2.gltf", o);
    const SplatCloud& a = only(ok(all));
    const SplatCloud& c = only(ok(few));
    checkFinite(c);
    REQUIRE(c.count == 3);
    CHECK(c.shDegree == 2);
    CHECK(few.has(Diagnostic::Warning, "25 splats exceed r.Asset.MaxSplats (3): the first 3 are used"));
    for (uint32_t i = 0; i < 3; ++i) {
        CHECK(c.position[i] == a.position[i]);
        CHECK(c.covariance[i] == a.covariance[i]);
        for (size_t k = 0; k < 9; ++k) {
            CHECK(c.sh[i * 9 + k] == a.sh[i * 9 + k]);
        }
    }
    CHECK(ok(few).meshes[0].primitives[0].vertexCount == 25); // the point cloud keeps every point
}

TEST_CASE("indices order the splats, sparse accessors are applied") {
    const Loaded l = load(f06bDir() / "indexed_sparse.gltf");
    const SplatCloud& c = only(ok(l));
    REQUIRE(c.count == 4); // indices 2, 0, 0, 1
    CHECK(c.position[0] == Vec3{1.0f, 0.0f, 0.0f});
    CHECK(c.position[1] == Vec3{-1.0f, 0.0f, 0.0f});
    CHECK(c.position[2] == Vec3{-1.0f, 0.0f, 0.0f});
    CHECK(c.position[3] == Vec3{0.0f, 0.0f, 0.0f});
    CHECK(c.opacity[0] == doctest::Approx(0.9f));
    CHECK(c.opacity[3] == doctest::Approx(0.25f)); // the sparse value of vertex 1
}

TEST_CASE("every Khronos regression file loads with the splat count of its accessor") {
    const std::filesystem::path dir = u8path(ENG_TEST_SPLAT_TESTS);
    REQUIRE_MESSAGE(std::filesystem::is_directory(dir), "missing " << toUtf8(dir) << " (run python scripts/fetch_assets.py)");
    size_t files = 0;
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        if (e.path().extension() != ".glb") {
            continue;
        }
        ++files;
        CAPTURE(toUtf8(e.path().filename()));
        std::ifstream in(e.path(), std::ios::binary);
        const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        REQUIRE(bytes.size() > 20);
        uint32_t size = 0;
        std::memcpy(&size, bytes.data() + 12, 4);
        const nlohmann::json doc = nlohmann::json::parse(bytes.begin() + 20, bytes.begin() + 20 + size);
        const Loaded l = load(e.path());
        const ModelData& m = ok(l);
        CHECK_MESSAGE(!l.has(Diagnostic::Warning, ""), l.all());
        size_t splatPrimitives = 0;
        for (size_t i = 0; i < doc["meshes"].size(); ++i) {
            const auto& prims = doc["meshes"][i]["primitives"];
            REQUIRE(m.meshes[i].primitives.size() == prims.size());
            for (size_t p = 0; p < prims.size(); ++p) {
                const bool splat = prims[p].contains("extensions") && prims[p]["extensions"].contains("KHR_gaussian_splatting");
                const auto& cloud = m.meshes[i].primitives[p].splats;
                REQUIRE(static_cast<bool>(cloud) == splat);
                if (splat) {
                    ++splatPrimitives;
                    checkFinite(*cloud);
                    CHECK(cloud->count == doc["accessors"][prims[p]["attributes"]["POSITION"].get<size_t>()]["count"].get<uint32_t>());
                }
            }
        }
        CHECK(splatPrimitives > 0);
    }
    CHECK(files == 12);
}

TEST_SUITE_END();
