// Runtime re-resolve and settings churn through the facade (plan F5 Task 3, Review Focus 3).
//
//   renderer_settings_tests --backend=vulkan|d3d11|d3d12 [doctest options]      (ctest unit.renderer.settings.<backend>)
//
//   churn        CesiumMan playing with three added lights (directional, spot, point): every sg.* group stepped
//                0 -> 4 -> 0 over 60 frames, r.Shadow.MapResolution 16 then 16384, r.Lighting.MaxLights 0, and
//                r.Deform.ForceCpu toggled every frame for 20 frames (a scene rebuild each frame, FrameStats::
//                sceneRebuilds); validation 0, FrameStats::pipelineCount bounded;
//   rebuild      r.Deform.ForceCpu = 1 + one renderFrame: SceneInfo::features skinning is Fallback "CPU skinning: ..."
//                and the image equals (+-1 per channel) a scene instantiated fresh with the cvar set; back to 0 gives On
//                "storage buffer" again; the active set, the layers, the added lights (and their enabled flags) survive;
//   table        Renderer::capabilityTable: a glTF scene's rows (used and unused; SceneInfo::features = the used ones),
//                a built-in scene's device table (every row unused), a per-frame cvar (r.Shadow.Enable) shown at once.
// Uses only include/engine/*.h (FacadeTestUtil.h). Its own process: the cvars it sets are restored, but a Console-set
// cvar keeps the Console source, so no other test shares the registry.
#define DOCTEST_CONFIG_IMPLEMENT
#include <engine/Renderer.h>

#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "RendererTestMain.h"
#include "FacadeTestUtil.h"

using namespace facade_test;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_settings_tests",
                                       {"vulkan", "d3d11", "d3d12", "metal"}, g_desc);
}

namespace {

// Restores every cvar a case set (to its value before: a pin or the registered default; Console) and every sg.* group to 3.
struct Restore {
    eng::Renderer& r;
    std::vector<std::pair<std::string, eng::CVarValue>> before{};
    void set(const std::string& name, const std::string& value) {
        const eng::CVar* c = r.settings().find(name);
        REQUIRE_MESSAGE(c != nullptr, name);
        before.emplace_back(name, c->value());
        REQUIRE_MESSAGE(r.settings().set(name, value, eng::CVarSource::Console), name << "=" << value);
    }
    ~Restore() {
        for (auto i = before.rbegin(); i != before.rend(); ++i) {
            (void)r.settings().find(i->first)->set(i->second, eng::CVarSource::Console);
        }
        r.settings().setAllScalability(3);
    }
};

const eng::FeatureStatus* feature(const std::vector<eng::FeatureStatus>& rows, std::string_view name) {
    for (const eng::FeatureStatus& f : rows) {
        if (f.feature == name) {
            return &f;
        }
    }
    return nullptr;
}
// The scene's used row `name` (a copy: SceneInfo / capabilityTable return by value). Empty feature = absent.
eng::FeatureStatus used(eng::Renderer& r, eng::SceneHandle scene, std::string_view name) {
    const std::vector<eng::FeatureStatus> rows = r.sceneInfo(scene).features;
    const eng::FeatureStatus* f = feature(rows, name);
    return f ? *f : eng::FeatureStatus{"", eng::FeatureState::Off, "", "", false};
}

eng::LightInfo light(eng::LightType type, std::array<float, 3> pos, std::array<float, 3> dir, float intensity) {
    eng::LightInfo l;
    l.name = type == eng::LightType::Directional ? "sun" : type == eng::LightType::Spot ? "spot" : "point";
    l.type = type;
    l.intensity = intensity;
    l.position = pos;
    l.direction = dir;
    l.outerConeAngle = 0.6f;
    return l;
}

void addLights(Fixture& f) {
    REQUIRE(f.r->addLight(f.scene, light(eng::LightType::Directional, {0, 0, 0}, {-0.3f, -1.0f, -0.4f}, 3.0f)));
    REQUIRE(f.r->addLight(f.scene, light(eng::LightType::Spot, {0.0f, 2.5f, 1.5f}, {0.0f, -1.0f, -0.6f}, 30.0f)));
    REQUIRE(f.r->addLight(f.scene, light(eng::LightType::Point, {1.0f, 1.5f, 1.0f}, {0, 0, -1}, 10.0f)));
}

int maxChannelDiff(const eng::Image& a, const eng::Image& b) {
    REQUIRE(a.rgba8.size() == b.rgba8.size());
    int m = 0;
    for (size_t i = 0; i < a.rgba8.size(); ++i) {
        m = std::max(m, std::abs(int(a.rgba8[i]) - int(b.rgba8[i])));
    }
    return m;
}

// Pixels whose largest channel difference exceeds `threshold` (GPU vs CPU skinning differ by float rounding at a few
// edge pixels; a different pose moves thousands).
size_t countDiff(const eng::Image& a, const eng::Image& b, int threshold) {
    REQUIRE(a.rgba8.size() == b.rgba8.size());
    size_t n = 0;
    for (size_t i = 0; i < a.rgba8.size(); i += 4) {
        int m = 0;
        for (size_t k = 0; k < 3; ++k) {
            m = std::max(m, std::abs(int(a.rgba8[i + k]) - int(b.rgba8[i + k])));
        }
        n += m > threshold ? 1 : 0;
    }
    return n;
}

} // namespace

TEST_SUITE("renderer.settings") {

TEST_CASE("Review Focus 3: settings churn while rendering an animated scene; validation 0, bounded pipeline cache") {
    Fixture f = open(sample("CesiumMan"));
    addLights(f);
    Restore restore{*f.r};
    double t = 0.0;
    const auto frame = [&] {
        t += 1.0 / 30.0;
        f.r->setTime(t);
        auto rf = f.r->renderFrame();
        REQUIRE_MESSAGE(rf.has_value(), (rf ? std::string() : rf.error().message));
        CHECK(f.r->validationErrorCount() == 0);
    };
    frame();
    const uint32_t first = f.r->frameStats().pipelineCount;
    CHECK(first > 0);
    uint32_t maxPipelines = first;
    // Every sg.* group 0 -> 4 -> 0 over 60 frames (one group level per frame, all groups together).
    for (int i = 0; i < 60; ++i) {
        const int level = i < 30 ? (i * 4 + 14) / 29 : ((59 - i) * 4 + 14) / 29;
        CAPTURE(i);
        CAPTURE(level);
        f.r->settings().setAllScalability(level);
        for (int g = 0; g < eng::kScalabilityGroupCount; ++g) {
            CHECK(f.r->settings().scalability(static_cast<eng::ScalabilityGroup>(g)) == level);
        }
        frame();
        CHECK(f.r->frameStats().sceneRebuilds == 0); // no RequiresPipelineRebuild cvar in any row
        maxPipelines = std::max(maxPipelines, f.r->frameStats().pipelineCount);
    }
    // Extreme shadow resolutions and no lights per object.
    restore.set("r.Shadow.MapResolution", "16");
    frame();
    restore.set("r.Shadow.MapResolution", "16384");
    frame();
    restore.set("r.Lighting.MaxLights", "0");
    frame();
    restore.set("r.Lighting.MaxLights", "64");
    // Plan F8 Tasks 7 and 8: what shares a draw, and where the light lists come from.
    for (const auto& [name, value] : {std::pair{"r.Lighting.Clustered", "1"}, {"r.Shadow.MergeCasters", "0"}, {"r.Instancing.Enable", "0"},
                                      {"r.Lighting.Clustered", "0"}, {"r.Shadow.MergeCasters", "1"}, {"r.Instancing.Enable", "1"},
                                      // Task 13: the other values of the scalability rows that the pins keep from the sg.* loop
                                      {"r.IBL.DiffuseMode", "SH"}, {"r.AO.Mode", "SSAO"}, {"r.IBL.DiffuseMode", "IrradianceMap"},
                                      {"r.AO.Mode", "Material"}}) {
        CAPTURE(name);
        restore.set(name, value);
        frame();
        CHECK(f.r->frameStats().sceneRebuilds == 0);
    }
    // The HDR path (plan F8 Task 3) on and off, with every kind of upscale.
    for (const auto& [name, value] : {std::pair{"r.HDR.Force", "1"}, {"r.ScreenPercentage", "50"}, {"r.Upscale.Filter", "Bilinear"},
                                      {"r.ScreenPercentage", "200"}, {"r.HDR.Force", "0"}, {"r.TAA.Enable", "1"}, {"r.ScreenPercentage", "100"},
                                      {"r.TAA.Enable", "0"}, {"r.TAA.Enable", "1"}, {"r.Bloom.Quality", "3"}, {"r.Bloom.Quality", "1"}}) {
        CAPTURE(name);
        restore.set(name, value);
        frame();
        CHECK(f.r->frameStats().sceneRebuilds == 0);
    }
    maxPipelines = std::max(maxPipelines, f.r->frameStats().pipelineCount);
    // r.Deform.ForceCpu toggled every frame: a rebuild each frame, with motion vectors (plan F8 Task 4).
    for (int i = 0; i < 20; ++i) {
        CAPTURE(i);
        restore.set("r.Deform.ForceCpu", i % 2 == 0 ? "1" : "0");
        frame();
        CHECK(f.r->frameStats().sceneRebuilds == 1);
        const eng::FeatureStatus s = used(*f.r, f.scene, "skinning");
        REQUIRE(s.feature == "skinning");
        CHECK(s.state == (i % 2 == 0 ? eng::FeatureState::Fallback : eng::FeatureState::On));
        maxPipelines = std::max(maxPipelines, f.r->frameStats().pipelineCount);
    }
    CHECK(f.r->lights(f.scene).size() == 3);
    // Pipelines are keyed by draw state (skin, morph, cull, winding, blend, topology): settings never add any.
    CHECK(maxPipelines <= 2 * first);
    done(f);
}

TEST_CASE("r.Deform.ForceCpu: the scene is rebuilt at the next renderFrame; image = a fresh scene with the cvar set") {
    eng::Image rebuilt;
    {
        Fixture f = open(sample("CesiumMan"));
        Restore restore{*f.r};
        addLights(f);
        f.r->setTime(0.7);
        (void)render(f);
        const eng::FeatureStatus on = used(*f.r, f.scene, "skinning");
        REQUIRE(on.feature == "skinning");
        CHECK(on.state == eng::FeatureState::On);
        CHECK(on.detail == "storage buffer");
        restore.set("r.Deform.ForceCpu", "1");
        // The rows follow the rebuild, not the cvar: before the next frame the scene still draws on the GPU.
        CHECK(used(*f.r, f.scene, "skinning").detail == "storage buffer");
        rebuilt = render(f);
        CHECK(f.r->frameStats().sceneRebuilds == 1);
        const eng::FeatureStatus cpu = used(*f.r, f.scene, "skinning");
        REQUIRE(cpu.feature == "skinning");
        CHECK(cpu.state == eng::FeatureState::Fallback);
        CHECK(cpu.detail.rfind("CPU skinning: ", 0) == 0);
        CHECK(cpu.detail.find("r.Deform.ForceCpu") != std::string::npos);
        (void)render(f);
        CHECK(f.r->frameStats().sceneRebuilds == 0); // once per change
        REQUIRE(f.r->settings().set("r.Deform.ForceCpu", "0", eng::CVarSource::Console));
        (void)render(f);
        const eng::FeatureStatus back = used(*f.r, f.scene, "skinning");
        REQUIRE(back.feature == "skinning");
        CHECK(back.state == eng::FeatureState::On);
        CHECK(back.detail == "storage buffer");
        done(f);
    }
    {
        // A fresh renderer + scene instantiated with the cvar already set.
        auto r = eng::Renderer::create([] {
            eng::RendererDesc d = g_desc;
            d.width = d.height = kSize;
            return d;
        }());
        REQUIRE(r.has_value());
        Restore restore{**r};
        restore.set("r.Deform.ForceCpu", "1");
        REQUIRE((*r)->settings().set("r.Background", "Color"));
        REQUIRE((*r)->settings().set("r.Background.Color", "1,0,1"));
        Fixture f{std::move(*r), {}, {}, {}};
        auto a = f.r->loadAsset(sample("CesiumMan"));
        REQUIRE(a.has_value());
        auto s = f.r->instantiate(*a);
        REQUIRE(s.has_value());
        f.scene = *s;
        f.r->setCamera(f.r->fitCamera(f.scene, 1.0f));
        addLights(f);
        f.r->setTime(0.7);
        const eng::Image fresh = render(f);
        CHECK(f.r->frameStats().sceneRebuilds == 0);
        CHECK(maxChannelDiff(rebuilt, fresh) <= 1);
        done(f);
    }
}

TEST_CASE("a rebuild keeps the active set, the layers, the lights and their enabled flags") {
    Fixture f = open(sample("CesiumMan"));
    Restore restore{*f.r};
    addLights(f);
    REQUIRE(f.r->setLightEnabled(f.scene, 1, false));
    REQUIRE(f.r->setActiveAnimations(f.scene, {}).has_value());
    (void)render(f);
    const eng::Image restPose = render(f);
    restore.set("r.Deform.ForceCpu", "1");
    const eng::Image restCpu = render(f);
    CHECK(f.r->frameStats().sceneRebuilds == 1);
    CHECK(f.r->activeAnimations(f.scene).empty());
    // The rest pose, GPU vs CPU skinning (F4: mean FLIP 0.0); the default animation's pose differs widely.
    const size_t restAny = countDiff(restPose, restCpu, 1), restFar = countDiff(restPose, restCpu, 8);
    CAPTURE(restAny);
    CHECK(restFar <= 16);
    const std::vector<eng::LightInfo> lights = f.r->lights(f.scene);
    REQUIRE(lights.size() == 3);
    CHECK(lights[0].enabled);
    CHECK_FALSE(lights[1].enabled);
    CHECK(lights[2].enabled);
    CHECK(lights[1].name == "spot");
    CHECK_FALSE(lights[1].fromAsset);
    // Layers survive a rebuild too.
    eng::AnimationLayer layer;
    layer.animation = 0;
    layer.time = 0.5;
    layer.weight = 0.75f;
    REQUIRE(f.r->setAnimationLayers(f.scene, std::vector<eng::AnimationLayer>{layer}).has_value());
    const eng::Image layered = render(f);
    REQUIRE(f.r->settings().set("r.Deform.ForceCpu", "0", eng::CVarSource::Console));
    const eng::Image layeredGpu = render(f);
    CHECK(f.r->frameStats().sceneRebuilds == 1);
    const std::vector<eng::AnimationLayer> after = f.r->animationLayers(f.scene);
    REQUIRE(after.size() == 1);
    CHECK(after[0].time == 0.5);
    CHECK(after[0].weight == 0.75f);
    const size_t layeredAny = countDiff(layered, layeredGpu, 1), layeredFar = countDiff(layered, layeredGpu, 8);
    const size_t moved = countDiff(layered, restPose, 8);
    CAPTURE(layeredAny);
    CAPTURE(moved);
    CHECK(layeredFar <= 16);
    CHECK(moved > 500); // the layer moved the model
    done(f);
}

TEST_CASE("capabilityTable: a glTF scene's rows, a built-in scene's device table; per-frame cvars show at once") {
    Fixture f = open(sample("CesiumMan"));
    Restore restore{*f.r};
    (void)render(f);
    const std::vector<eng::FeatureStatus> rows = f.r->capabilityTable(f.scene);
    REQUIRE(rows.size() >= 26);
    const eng::SceneInfo info = f.r->sceneInfo(f.scene);
    std::vector<std::string> used;
    for (const eng::FeatureStatus& r : rows) {
        CAPTURE(r.feature);
        if (r.state != eng::FeatureState::On) {
            CHECK_FALSE(r.detail.empty());
        }
        if (r.used) {
            used.push_back(r.feature);
        }
    }
    std::vector<std::string> features;
    for (const eng::FeatureStatus& r : info.features) {
        CHECK(r.used);
        features.push_back(r.feature);
    }
    CHECK(features == used);
    CHECK(feature(rows, "skinning")->used);
    CHECK_FALSE(feature(rows, "morph targets")->used);       // CesiumMan has no morph targets
    CHECK_FALSE(feature(rows, "KHR_lights_punctual")->used); // nor lights
    CHECK(feature(rows, "core PBR")->used);
    // A per-frame cvar: the rows resolve on demand (no rebuild needed).
    CHECK(feature(rows, "shadows: directional CSM")->state == eng::FeatureState::On);
    restore.set("r.Shadow.Enable", "0");
    const std::vector<eng::FeatureStatus> after = f.r->capabilityTable(f.scene);
    const eng::FeatureStatus* off = feature(after, "shadows: directional CSM");
    REQUIRE(off != nullptr);
    CHECK(off->state == eng::FeatureState::Off);
    CHECK(off->detail == "r.Shadow.Enable = 0");
    CHECK(off->cvar == "r.Shadow.Enable");
    // A built-in scene: the device x settings table, every row unused.
    auto b = f.r->loadAsset("builtin:pbr-spheres");
    REQUIRE(b.has_value());
    auto bs = f.r->instantiate(*b);
    REQUIRE(bs.has_value());
    const std::vector<eng::FeatureStatus> device = f.r->capabilityTable(*bs);
    // plan F6: Task 2 + 1, Task 3 + 5, Task 4 + 11 - 1 rows; plan F6b Task 3 + 1; plan F16 Task 6 + 3
    CHECK(device.size() == 47);
    for (const eng::FeatureStatus& r : device) {
        CAPTURE(r.feature);
        CHECK_FALSE(r.used);
    }
    CHECK(f.r->sceneInfo(*bs).features.empty());
    CHECK(f.r->capabilityTable(eng::SceneHandle{9999}).size() == 47); // unknown scene: the device table too
    done(f);
}

// Plan F6 Task 2 review: r.Texture.MaxAnisotropy is read when a scene's GPU model is built, so a scene's "texture
// anisotropy" row reports the anisotropy its samplers were built with, plus the new cvar value until a new instance (or
// a rebuild for another reason) applies it; the device table (built-in scene) shows the cvar at once.
TEST_CASE("texture anisotropy row: the value the scene's samplers were built with; a new instance applies the cvar") {
    Fixture f = open(sample("CesiumMan"));
    Restore restore{*f.r};
    (void)render(f);
    const auto aniso = [&](eng::SceneHandle s) {
        const std::vector<eng::FeatureStatus> rows = f.r->capabilityTable(s);
        const eng::FeatureStatus* a = feature(rows, "texture anisotropy");
        REQUIRE(a != nullptr);
        return *a;
    };
    CHECK(aniso(f.scene).state == eng::FeatureState::On);
    CHECK(aniso(f.scene).detail == "8x, LINEAR mag + MIPMAP_LINEAR min");
    restore.set("r.Texture.MaxAnisotropy", "2");
    (void)render(f);
    CHECK(aniso(f.scene).state == eng::FeatureState::On);
    CHECK(aniso(f.scene).detail ==
          "8x, LINEAR mag + MIPMAP_LINEAR min (r.Texture.MaxAnisotropy = 2 applies when the scene is instantiated again)");
    restore.set("r.Texture.MaxAnisotropy", "1");
    CHECK(aniso(f.scene).state == eng::FeatureState::On);
    CHECK(aniso(f.scene).detail ==
          "8x, LINEAR mag + MIPMAP_LINEAR min (r.Texture.MaxAnisotropy = 1 applies when the scene is instantiated again)");
    // A new instance of the same asset is built with the cvar value.
    auto fresh = f.r->instantiate(f.asset);
    REQUIRE(fresh.has_value());
    CHECK(aniso(*fresh).state == eng::FeatureState::Off);
    CHECK(aniso(*fresh).detail == "r.Texture.MaxAnisotropy = 1");
    restore.set("r.Texture.MaxAnisotropy", "2");
    auto fresh2 = f.r->instantiate(f.asset);
    REQUIRE(fresh2.has_value());
    CHECK(aniso(*fresh2).detail == "2x, LINEAR mag + MIPMAP_LINEAR min");
    CHECK(aniso(*fresh).state == eng::FeatureState::Off);
    CHECK(aniso(*fresh).detail ==
          "scene built with anisotropy 1 (r.Texture.MaxAnisotropy = 2 applies when the scene is instantiated again)");
    // The device table (a built-in scene has no glTF samplers) follows the cvar at once.
    auto b = f.r->loadAsset("builtin:pbr-spheres");
    REQUIRE(b.has_value());
    auto bs = f.r->instantiate(*b);
    REQUIRE(bs.has_value());
    CHECK(aniso(*bs).detail == "2x, LINEAR mag + MIPMAP_LINEAR min");
    done(f);
}

TEST_CASE("autodetect: autoDetectScalability gives a finite timing and leaves the next frame unchanged") {
    // Plan F5 Task 6 GPU smoke test: the benchmark (builtin:pbr-spheres, 1920 x 1080, 10 + 30 frames, its own target)
    // does not apply the level, and the host's scene, camera, time and target size render the same image afterwards.
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "lights" / "point.gltf");
    const eng::Image before = render(f);
    auto r = f.r->autoDetectScalability();
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    MESSAGE("autodetect: level " << r->level << ", gpu_ms " << r->gpuMsPerFrame << ", reason " << r->reason);
    CHECK(std::isfinite(r->gpuMsPerFrame));
    CHECK(r->gpuMsPerFrame > 0.0);
    CHECK(r->level >= 0);
    CHECK(r->level <= 3);
    CHECK_FALSE(r->reason.empty());
    CHECK(f.r->settings().scalability(eng::ScalabilityGroup::Shadow) == 3); // not applied
    const eng::Image after = render(f);
    CHECK(before.rgba8 == after.rgba8);
    done(f);
}

} // TEST_SUITE
