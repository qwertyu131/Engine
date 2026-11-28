// Refactor guard of plan F4 Task 2: F3's scene::instantiate (Scene.cpp interpolate / animate, the pose at t = 0) was
// moved into engine/scene/Animation.cpp "unchanged in behaviour". anim_guard_f3.json holds, for every animated
// Sample-Assets model (plain variant: glTF, else glTF-Binary), a 64-bit FNV-1a hash of the float bit patterns that
// instantiate returned with the F3 code (world of every node, each draw's world / normal matrix / negative-scale flag
// / joint matrices / morph weights, each light's world). It was written by the F3 build (`scene_unit_tests
// --write-guard=<file>`, before Scene.cpp was touched); this case recomputes the hashes with the current code and
// requires them bit-identical. test_animation.cpp ties applyAnimations to instantiate (same world matrices).
#include "SceneTestEnv.h"

#include "scene/Scene.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <format>
#include <fstream>

namespace eng::scene::test {
std::string g_writeGuard; // test_main.cpp: --write-guard=<file>
}

using namespace eng;
using namespace eng::scene::test;

namespace {

struct Fnv {
    uint64_t h = 1469598103934665603ull;
    void bytes(const void* p, size_t n) {
        const auto* b = static_cast<const unsigned char*>(p);
        for (size_t i = 0; i < n; ++i) {
            h = (h ^ b[i]) * 1099511628211ull;
        }
    }
    void mat(const scene::Mat4& m) { bytes(m.m.data(), sizeof(float) * 16); }
    void u32(uint32_t v) { bytes(&v, sizeof(v)); }
};

nlohmann::json guardOf(const scene::SceneInstance& s) {
    Fnv f;
    f.u32(static_cast<uint32_t>(s.world.size()));
    for (const scene::Mat4& m : s.world) {
        f.mat(m);
    }
    f.u32(static_cast<uint32_t>(s.draws.size()));
    for (const scene::DrawNode& d : s.draws) {
        f.u32(static_cast<uint32_t>(d.node));
        f.mat(d.world);
        f.mat(d.normalMatrix);
        f.u32(d.negativeScale ? 1u : 0u);
        f.u32(static_cast<uint32_t>(d.joints.size()));
        for (const scene::Mat4& j : d.joints) {
            f.mat(j);
        }
        f.u32(static_cast<uint32_t>(d.morphWeights.size()));
        f.bytes(d.morphWeights.data(), d.morphWeights.size() * sizeof(float));
    }
    f.u32(static_cast<uint32_t>(s.lights.size()));
    for (const scene::LightNode& l : s.lights) {
        f.mat(l.world);
    }
    return {{"hash", std::format("{:016x}", f.h)}, {"nodes", s.world.size()}, {"draws", s.draws.size()}};
}

} // namespace

TEST_SUITE("scene.guard") {

TEST_CASE("instantiate at t = 0 on every animated Sample-Assets model equals the F3 code bit for bit") {
    nlohmann::json now = nlohmann::json::object();
    size_t animated = 0;
    for (const auto& [name, file] : plainSampleFiles()) {
        auto m = asset::loadGltf(file, asset::LoadOptions{}, nullptr);
        if (!m || m->animations.empty()) {
            continue; // not animated, or not loadable (a required extension): nothing to guard
        }
        ++animated;
        auto s = scene::instantiate(*m, -1);
        REQUIRE_MESSAGE(s.has_value(), name);
        now[name] = guardOf(*s);
    }
    MESSAGE(animated << " animated models");
    CHECK(animated >= 20); // 22 with the pinned Sample-Assets (plain variants that load in F3)
    if (!g_writeGuard.empty()) {
        std::ofstream out(u8path(g_writeGuard), std::ios::binary);
        REQUIRE(out.good());
        out << now.dump(1) << "\n";
        MESSAGE("wrote " << g_writeGuard);
        return;
    }
    std::ifstream in(u8path(ENG_TEST_ANIM_GUARD), std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "missing " << ENG_TEST_ANIM_GUARD);
    const nlohmann::json want = nlohmann::json::parse(in);
    CHECK(now.size() >= want.size()); // models that load only from F4 on (KHR_animation_pointer required) are new
    for (const auto& [name, v] : want.items()) {
        CAPTURE(name);
        REQUIRE(now.contains(name));
        CHECK(now[name]["nodes"] == v["nodes"]);
        CHECK(now[name]["draws"] == v["draws"]);
        CHECK(now[name]["hash"].get<std::string>() == v["hash"].get<std::string>());
    }
}

} // TEST_SUITE
