// Shadow tile cache and point-shadow budget (plan F5 Task 5): r.Shadow.Cache and r.Shadow.MaxPointLights.
//
//   renderer_shadow_tests --backend=vulkan|d3d11|d3d11-fl10_0 [doctest options]  (ctest unit.renderer.shadow.<backend>)
//
//   planner      planShadows (engine internals, no GPU): r.Shadow.MaxPointLights keeps the N point lights with the
//                largest intensity / max(distance to the camera, 0.1)^2 (ties by index; disabled lights never count),
//                the tiles stay in light order, 0 gives no point tile, and the counts are reported for the log line;
//   static       Sponza with the f03.t08 light set (sun + 8 point lights), 5 frames with the cache off, then 5 with
//                it on (a fresh renderer each): every frame's readback is byte-equal (so sha256-equal), and frames
//                2..5 with the cache on re-render no tile (FrameStats::shadowTilesDrawn == 0). Then the camera moves
//                (only the 3 cascades re-render), a light is disabled (the grid shrinks to 7 columns: every rect
//                changes) and r.Shadow.MapResolution changes (the atlas is recreated): still byte-equal, with the
//                expected re-rendered tile counts;
//   animated     the K-E reference scene (tests/assets/f05/reference_scene.gltf, glTF camera 0) with the 10 foxes
//                playing (time 0.5 + i / 60): cached frames byte-equal to uncached ones; on frames 2..5 only some tiles
//                re-render (those whose casters include a fox: 0 < drawn < tiles), and a frame at an unchanged time
//                re-renders none; the default r.Shadow.MaxPointLights gives no kMaxShadowTiles truncation warning, only
//                the one budget line;
//                d3d11-fl10_0 (T0, ctest runs only this case): the same checks through the T0 partial-cache path
//                (LoadOp::Load + tile_clear 'default-t0'), the default path of ShadowQuality rows 1 / 2 / 4 on T0;
//   validation 0 everywhere (done()).
// Its own process (cvars at Console in the process-wide registry, restored to their defaults).
#define DOCTEST_CONFIG_IMPLEMENT
#include <engine/Renderer.h>

#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "../common/CrashReport.h"
#include "FacadeTestUtil.h"
#include "core/Log.h"
#include "renderer/Shadows.h"

using namespace facade_test;

int main(int argc, char** argv) {
    eng::test::installCrashReport();
    std::vector<char*> args;
    std::string backend;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--backend=", 10) == 0) {
            backend = argv[i] + 10;
        } else {
            args.push_back(argv[i]);
        }
    }
    if (backend != "vulkan" && backend != "d3d11" && backend != "d3d11-fl10_0") {
        std::printf("usage: renderer_shadow_tests --backend=vulkan|d3d11|d3d11-fl10_0 [doctest options]\n");
        return 2;
    }
    g_desc.backend = backend == "vulkan" ? eng::rhi::Backend::Vulkan : eng::rhi::Backend::D3D11;
    g_desc.d3d11FeatureLevelCap = backend == "d3d11-fl10_0" ? 0xa000 : 0;
    g_desc.shaderDir = u8(ENG_TEST_SHADER_LIB_DIR);
    g_desc.assetDir = u8(ENG_TEST_ASSET_DIR);
    {
        auto r = eng::Renderer::create(g_desc);
        if (!r) {
            if (r.error().exitCode == 3) {
                std::printf("SKIP: backend %s not available: %s\n", backend.c_str(), r.error().message.c_str());
                return 77;
            }
            std::printf("FAIL: backend %s: exit %d: %s\n", backend.c_str(), r.error().exitCode, r.error().message.c_str());
            return 1;
        }
    }
    doctest::Context ctx(static_cast<int>(args.size()), args.data());
    return ctx.run();
}

namespace {

using eng::renderer::LightingSettings;
using eng::renderer::SceneLight;
using eng::renderer::ShadowCamera;
using eng::renderer::ShadowPlan;
using eng::renderer::ShadowSceneBounds;

// Sets cvars at Console for the case and restores their registered defaults (Console) afterwards.
struct Restore {
    eng::Settings& s;
    std::vector<std::string> names;
    void set(const std::string& name, const std::string& value) {
        REQUIRE_MESSAGE(s.set(name, value, eng::CVarSource::Console), name << "=" << value);
        names.push_back(name);
    }
    ~Restore() {
        for (const std::string& n : names) {
            eng::CVar* c = s.find(n);
            (void)c->set(c->defaultValue(), eng::CVarSource::Console);
        }
    }
};

SceneLight point(float x, float y, float z, float intensity, bool enabled = true) {
    SceneLight l;
    l.type = eng::asset::Light::Type::Point;
    l.position = {x, y, z};
    l.intensity = intensity;
    l.enabled = enabled;
    return l;
}

ShadowPlan plan(const std::vector<SceneLight>& lights, uint32_t maxPoint) {
    LightingSettings s;
    s.maxPointShadows = maxPoint;
    ShadowCamera cam;
    cam.position = {0, 0, 10};
    ShadowSceneBounds b;
    b.min = {-5, -5, -5};
    b.max = {5, 5, 5};
    b.valid = true;
    return eng::renderer::planShadows(lights, s, cam, b, 8192);
}

// Sponza + the f03.t08 bench light set (scripts/bench_scenes.json "Sponza").
Fixture openSponza() {
    Fixture f = open(sample("Sponza"));
    eng::LightInfo sun;
    sun.name = "sun";
    sun.type = eng::LightType::Directional;
    sun.intensity = 3.0f;
    const float n = std::sqrt(0.2f * 0.2f + 1.0f + 0.25f * 0.25f);
    sun.direction = {0.2f / n, -1.0f / n, 0.25f / n};
    REQUIRE(f.r->addLight(f.scene, sun).has_value());
    for (const float x : {-10.0f, -3.5f, 3.5f, 10.0f}) {
        for (const float z : {-2.5f, 2.5f}) {
            eng::LightInfo p;
            p.type = eng::LightType::Point;
            p.position = {x, 2.0f, z};
            p.color = {1.0f, 0.8f, 0.6f};
            p.intensity = 20.0f;
            REQUIRE(f.r->addLight(f.scene, p).has_value());
        }
    }
    return f;
}

struct Frame {
    eng::Image image;
    eng::FrameStats stats;
};

Frame frame(Fixture& f, uint32_t size = kSize) {
    Frame out;
    out.image = render(f, size);
    out.stats = f.r->frameStats();
    return out;
}

bool sameImage(const eng::Image& a, const eng::Image& b) {
    return a.width == b.width && a.height == b.height && a.rgba8 == b.rgba8;
}

} // namespace

TEST_SUITE("renderer.shadow") {

TEST_CASE("planner: r.Shadow.MaxPointLights keeps the brightest point lights at the camera, tiles in light order") {
    // Camera at (0, 0, 10). Brightness = intensity / max(distance, 0.1)^2:
    //   0: (0, 0, 0)  intensity 10 -> 10 / 100 = 0.1
    //   1: (0, 0, 5)  intensity 10 -> 10 / 25  = 0.4
    //   2: (0, 0, 0)  intensity 30 -> 0.3
    //   3: (0, 0, 5)  intensity 10 -> 0.4 (tie with 1: the lower index wins)
    //   4: (0, 0, 9.95) disabled (would be the brightest)
    const std::vector<SceneLight> lights{point(0, 0, 0, 10), point(0, 0, 5, 10), point(0, 0, 0, 30), point(0, 0, 5, 10),
                                         point(0, 0, 9.95f, 100, false)};
    const ShadowPlan p2 = plan(lights, 2);
    CHECK(p2.tiles.size() == 12);
    CHECK(p2.perLight[0].tileCount == 0);
    CHECK(p2.perLight[1].firstTile == 0); // tiles stay in light order
    CHECK(p2.perLight[1].tileCount == 6);
    CHECK(p2.perLight[2].tileCount == 0);
    CHECK(p2.perLight[3].firstTile == 6);
    CHECK(p2.perLight[3].tileCount == 6);
    CHECK(p2.perLight[4].tileCount == 0);
    CHECK(p2.pointShadowCandidates == 4);
    CHECK(p2.pointShadowLights == 2);
    CHECK_FALSE(p2.truncated);

    const ShadowPlan p3 = plan(lights, 3);
    CHECK(p3.tiles.size() == 18);
    CHECK(p3.perLight[1].firstTile == 0);
    CHECK(p3.perLight[2].firstTile == 6);
    CHECK(p3.perLight[3].firstTile == 12);
    CHECK(p3.perLight[0].tileCount == 0);

    const ShadowPlan p0 = plan(lights, 0);
    CHECK(p0.tiles.empty());
    CHECK(p0.pointShadowLights == 0);
    CHECK(p0.pointShadowCandidates == 4);

    const ShadowPlan all = plan(lights, 64);
    CHECK(all.tiles.size() == 24);
    CHECK(all.pointShadowLights == 4);

    // Distances below 0.1 count as 0.1: two lights at the camera tie, the lower index wins.
    const std::vector<SceneLight> atCamera{point(0, 0, 10, 1), point(0, 0, 10.05f, 1)};
    const ShadowPlan pn = plan(atCamera, 1);
    CHECK(pn.perLight[0].tileCount == 6);
    CHECK(pn.perLight[1].tileCount == 0);
}

TEST_CASE("static Sponza: cached frames are byte-equal to uncached ones; frames 2..5 re-render no tile") {
    std::vector<Frame> off, on;
    for (const bool cache : {false, true}) {
        Fixture f = openSponza();
        Restore rs{f.r->settings()};
        rs.set("r.Shadow.Cache", cache ? "1" : "0");
        std::vector<Frame>& frames = cache ? on : off;
        for (int i = 0; i < 5; ++i) {
            frames.push_back(frame(f));
        }
        eng::Camera moved = f.camera; // the directional cascades follow the camera; point tiles do not
        moved.position[0] += 0.25f;
        moved.target[0] += 0.25f;
        f.r->setCamera(moved);
        frames.push_back(frame(f));
        REQUIRE(f.r->setLightEnabled(f.scene, 3, false)); // 45 tiles: 7 columns instead of 8, every rect moves
        frames.push_back(frame(f));
        rs.set("r.Shadow.MapResolution", "1024"); // a different atlas size: recreated
        frames.push_back(frame(f));
        done(f);
    }
    REQUIRE(off.size() == 8);
    REQUIRE(on.size() == 8);
    const uint32_t tiles = off[0].stats.shadowTiles;
    MESSAGE("Sponza: " << tiles << " tiles, " << off[0].stats.shadowDraws << " caster draws uncached, "
                       << off[0].stats.drawCalls << " draws");
    CHECK(tiles == 3 + 8 * 6);
    for (size_t i = 0; i < 8; ++i) {
        CAPTURE(i);
        CHECK(sameImage(off[i].image, on[i].image));
        CHECK(off[i].stats.shadowTilesDrawn == off[i].stats.shadowTiles);
        CHECK(on[i].stats.shadowTiles == off[i].stats.shadowTiles);
        MESSAGE("frame " << i + 1 << ": cache on drew " << on[i].stats.shadowTilesDrawn << " / "
                         << on[i].stats.shadowTiles << " tiles, " << on[i].stats.shadowDraws << " caster draws");
    }
    CHECK(on[0].stats.shadowTilesDrawn == tiles);
    for (size_t i = 1; i < 5; ++i) {
        CAPTURE(i);
        CHECK(on[i].stats.shadowTilesDrawn == 0);
        CHECK(on[i].stats.shadowDraws == 0);
        CHECK(on[i].stats.drawCalls < off[i].stats.drawCalls);
    }
    // Camera moved: only the 3 directional cascades re-render (the 8 x 6 point tiles keep their keys).
    CHECK(on[5].stats.shadowTilesDrawn == 3);
    // Point light 3 disabled: 45 tiles in 7 columns (51 needed 8): every rect and the atlas size change.
    CHECK(on[6].stats.shadowTiles == tiles - 6);
    CHECK(on[6].stats.shadowTilesDrawn == on[6].stats.shadowTiles);
    CHECK(on[7].stats.shadowTilesDrawn == on[7].stats.shadowTiles); // atlas recreated: every tile
}

TEST_CASE("animated reference scene: tiles with a playing fox re-render, the others come from the cache") {
    std::vector<std::string> warnings;
    std::mutex m;
    eng::log::setSink([&](eng::log::Level lvl, std::string_view msg) {
        std::lock_guard<std::mutex> lock(m);
        if (lvl >= eng::log::Level::Info) {
            warnings.emplace_back(msg);
        }
        std::fprintf(stderr, "[%s] %.*s\n", std::string(eng::log::levelName(lvl)).c_str(), int(msg.size()), msg.data());
    });
    constexpr uint32_t kW = 320;
    std::vector<Frame> off, on;
    for (const bool cache : {false, true}) {
        Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f05" / "reference_scene.gltf");
        if (g_desc.d3d11FeatureLevelCap != 0) {
            REQUIRE(f.r->caps().tier == 0); // the T0 path (tile_clear 'default-t0')
        }
        Restore rs{f.r->settings()};
        rs.set("r.Shadow.Cache", cache ? "1" : "0");
        auto cam = f.r->sceneCamera(f.scene, 0);
        REQUIRE(cam.has_value());
        cam->aspectRatio = 1.0f;
        f.r->setCamera(*cam);
        f.r->resize(kW, kW);
        std::vector<Frame>& frames = cache ? on : off;
        for (int i = 0; i < 5; ++i) {
            f.r->setTime(0.5 + i / 60.0);
            frames.push_back(frame(f, kW));
        }
        frames.push_back(frame(f, kW)); // same time: nothing moved
        done(f);
    }
    eng::log::setSink({});
    const uint32_t tiles = off[0].stats.shadowTiles;
    MESSAGE("reference scene: " << tiles << " tiles, " << off[0].stats.shadowDraws << " caster draws uncached");
    CHECK(tiles == 3 + 10 * 6); // default r.Shadow.MaxPointLights 10: no kMaxShadowTiles truncation
    for (size_t i = 0; i < off.size(); ++i) {
        CAPTURE(i);
        CHECK(sameImage(off[i].image, on[i].image));
        MESSAGE("frame " << i + 1 << ": cache on drew " << on[i].stats.shadowTilesDrawn << " / "
                         << on[i].stats.shadowTiles << " tiles, " << on[i].stats.shadowDraws << " caster draws (off "
                         << off[i].stats.shadowDraws << ")");
    }
    CHECK(on[0].stats.shadowTilesDrawn == tiles);
    for (size_t i = 1; i < 5; ++i) {
        CAPTURE(i);
        CHECK(on[i].stats.shadowTilesDrawn > 0);
        CHECK(on[i].stats.shadowTilesDrawn < tiles);
        CHECK(on[i].stats.shadowDraws < off[i].stats.shadowDraws);
    }
    CHECK(on[5].stats.shadowTilesDrawn == 0);
    size_t truncation = 0, budget = 0;
    for (const std::string& w : warnings) {
        truncation += w.find("more shadow tiles than") != std::string::npos ? 1 : 0;
        budget += w.find("r.Shadow.MaxPointLights") != std::string::npos ? 1 : 0;
    }
    CHECK(truncation == 0);
    CHECK(budget == 2); // logged once per renderer (two renderers here)
}

} // TEST_SUITE
