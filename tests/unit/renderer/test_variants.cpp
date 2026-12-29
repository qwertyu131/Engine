// KHR_materials_variants through the renderer facade (plan F6 Task 8, Review Focus 3). Offscreen 384 x 384, magenta
// r.Background=Color, normal mode.
//
//   renderer_variant_tests --backend=vulkan|d3d11|d3d12 [doctest options]   (ctest unit.renderer.variants.<backend>)
//
//   facade       MaterialsVariantsShoe: AssetInfo::materialVariants / Renderer::materialVariants = the file's names in
//                order; materialVariant = -1 until one is selected; an index outside [-1, n) is Error{2, "no material
//                variant <i> (scene has <n>)"} and changes nothing; an unknown scene handle has no variants.
//   equality     each variant's render (switched on a scene that already rendered the default) equals byte for byte the
//                render of a fresh scene whose variant was set before its first frame; -1 restores the default render.
//   churn        tests/assets/f06/variants_animated.gltf (a quad with two variants and a rotation animation): the
//                variant switched every frame for 30 frames while the animation plays: validation 0, one rebuild per
//                switch, FrameStats::pipelineCount bounded, and the active animation set, the animation layers and an
//                added light are kept.
//   tangents     tests/assets/f06/variants_normal_map.gltf (no TANGENT, a normal map only on the variants' materials, on
//                different UV sets): each variant is brightest for the light its tilted normals face.
//   resolver     the KHR_materials_variants row: ON "<n> variants, active <name|default>".
// Its own process (cvars at Console).
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "RendererTestMain.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace facade_test;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_variant_tests",
                                       {"vulkan", "d3d11", "d3d12", "metal"}, g_desc);
}

namespace {

const eng::FeatureStatus* feature(const std::vector<eng::FeatureStatus>& rows, std::string_view name) {
    for (const eng::FeatureStatus& f : rows) {
        if (f.feature == name) {
            return &f;
        }
    }
    return nullptr;
}

eng::Image renderVariant(Fixture& f, int variant) {
    const eng::Result<void> set = f.r->setMaterialVariant(f.scene, variant);
    const std::string why = set ? std::string() : set.error().message;
    REQUIRE_MESSAGE(set.has_value(), why);
    return render(f);
}

} // namespace

TEST_SUITE("renderer.variants") {

TEST_CASE("MaterialsVariantsShoe: names, selection state, out-of-range indices are Error{2}") {
    Fixture f = open(sample("MaterialsVariantsShoe"));
    const std::vector<std::string> want{"midnight", "beach", "street"};
    REQUIRE(f.r->assetInfo(f.asset) != nullptr);
    CHECK(f.r->assetInfo(f.asset)->materialVariants == want);
    CHECK(f.r->materialVariants(f.scene) == want);
    CHECK(f.r->materialVariant(f.scene) == -1);
    CHECK(f.r->materialVariants(eng::SceneHandle{9999}).empty());
    CHECK(f.r->materialVariant(eng::SceneHandle{9999}) == -1);
    for (const int bad : {3, -2, 100}) {
        CAPTURE(bad);
        auto e = f.r->setMaterialVariant(f.scene, bad);
        REQUIRE_FALSE(e.has_value());
        CHECK(e.error().exitCode == 2);
        CHECK(e.error().message == std::format("no material variant {} (scene has 3)", bad));
    }
    CHECK(f.r->materialVariant(f.scene) == -1); // unchanged
    REQUIRE(f.r->setMaterialVariant(f.scene, 1).has_value());
    CHECK(f.r->materialVariant(f.scene) == 1);
    {
        const eng::SceneInfo info = f.r->sceneInfo(f.scene); // owns the rows `row` points into
        const eng::FeatureStatus* row = feature(info.features, "KHR_materials_variants");
        REQUIRE(row != nullptr);
        CHECK(row->state == eng::FeatureState::On);
        CHECK(row->detail == "3 variants, active beach");
    }
    REQUIRE(f.r->setMaterialVariant(f.scene, -1).has_value());
    {
        const eng::SceneInfo info = f.r->sceneInfo(f.scene);
        const eng::FeatureStatus* row = feature(info.features, "KHR_materials_variants");
        REQUIRE(row != nullptr);
        CHECK(row->detail == "3 variants, active default");
    }
    (void)render(f);
    done(f);
}

TEST_CASE("each variant renders as a fresh scene with that variant set before its first frame; -1 restores the default") {
    Fixture live = open(sample("MaterialsVariantsShoe"));
    const eng::Image defaultImage = render(live);
    std::vector<eng::Image> switched;
    for (int v = 0; v < 3; ++v) {
        switched.push_back(renderVariant(live, v));
        CHECK(live.r->frameStats().sceneRebuilds == 1); // the selection took effect through the rebuild path
    }
    const eng::Image restored = renderVariant(live, -1);
    CHECK(restored.rgba8 == defaultImage.rgba8);
    done(live);
    for (int v = 0; v < 3; ++v) {
        CAPTURE(v);
        Fixture fresh = open(sample("MaterialsVariantsShoe"));
        REQUIRE(fresh.r->setMaterialVariant(fresh.scene, v).has_value());
        const eng::Image img = render(fresh);
        CHECK(img.rgba8 == switched[static_cast<size_t>(v)].rgba8);
        // MaterialsVariantsShoe maps midnight (0) to material 0, the primitive's default; beach and street change it.
        CHECK((img.rgba8 != defaultImage.rgba8) == (v != 0));
        done(fresh);
    }
}

TEST_CASE("a normal map only on the variants' materials, no TANGENT: tangents follow each variant's UV set") {
    // "up" tilts the normals to (0, 1, 1), "left" to (-1, 0, 1) (scripts/make_f06_assets.py). One directional light at
    // a time, 60 deg off the quad's normal towards +Y or -X; no IBL, no shadows. N.L = cos 15 deg = 0.97 when the tilt
    // faces the light and cos 45 deg cos 60 deg = 0.35 for the other light. With the constant tangent (1, 0, 0) both
    // variants tilt to +X and get 0.35 or less from either light.
    const auto centre = [&](int variant, const std::array<float, 3>& direction) {
        Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "variants_normal_map.gltf");
        eng::CVar* ibl = f.r->settings().find("r.IBL.Intensity");
        eng::CVar* shadows = f.r->settings().find("r.Shadow.Enable");
        REQUIRE(f.r->settings().set("r.IBL.Intensity", "0", eng::CVarSource::Console));
        REQUIRE(f.r->settings().set("r.Shadow.Enable", "0", eng::CVarSource::Console));
        eng::LightInfo light;
        light.type = eng::LightType::Directional;
        light.intensity = 2.0f;
        light.direction = direction;
        REQUIRE(f.r->addLight(f.scene, light).has_value());
        const eng::Image img = renderVariant(f, variant);
        (void)ibl->set(ibl->defaultValue(), eng::CVarSource::Console);
        (void)shadows->set(shadows->defaultValue(), eng::CVarSource::Console);
        done(f);
        return pixel(img, int(kSize) / 2, int(kSize) / 2)[1];
    };
    const std::array<float, 3> fromUp{0.0f, -0.8660254f, -0.5f}, fromLeft{0.8660254f, 0.0f, -0.5f};
    const int upUp = centre(0, fromUp), upLeft = centre(0, fromLeft);
    const int leftUp = centre(1, fromUp), leftLeft = centre(1, fromLeft);
    MESSAGE("variants_normal_map: up " << upUp << " / " << upLeft << ", left " << leftUp << " / " << leftLeft
                                       << " (light from +Y / -X)");
    CHECK(upUp > upLeft + 30);
    CHECK(leftLeft > leftUp + 30);
    CHECK(std::abs(upUp - leftLeft) <= 2); // the same angle to its light
}

TEST_CASE("variant churn: every frame for 30 frames with an animation playing (Review Focus 3)") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "variants_animated.gltf");
    REQUIRE(f.r->materialVariants(f.scene).size() == 2);
    REQUIRE(f.r->animations(f.scene).size() == 1);
    const std::vector<uint32_t> active = f.r->activeAnimations(f.scene);
    REQUIRE(active == std::vector<uint32_t>{0});
    eng::LightInfo sun;
    sun.type = eng::LightType::Directional;
    sun.intensity = 2.0f;
    sun.direction = {0.0f, 0.0f, -1.0f};
    auto li = f.r->addLight(f.scene, sun);
    REQUIRE(li.has_value());
    REQUIRE(f.r->setLightEnabled(f.scene, *li, false));
    const std::vector<eng::LightInfo> lights = f.r->lights(f.scene);
    eng::AnimationLayer layer; // layered mode: the host advances the layer's time (the animation plays)
    layer.animation = 0;
    layer.weight = 1.0f;
    uint32_t maxPipelines = 0;
    for (int i = 0; i < 30; ++i) {
        CAPTURE(i);
        layer.time = i / 30.0;
        REQUIRE(f.r->setAnimationLayers(f.scene, std::span(&layer, 1)).has_value());
        const int variant = i % 3 - 1; // -1, 0, 1, -1, ...
        REQUIRE(f.r->setMaterialVariant(f.scene, variant).has_value());
        (void)render(f);
        CHECK(f.r->frameStats().sceneRebuilds == (i == 0 ? 0u : 1u)); // -1 at i = 0 is the current selection
        maxPipelines = std::max(maxPipelines, f.r->frameStats().pipelineCount);
        CHECK(f.r->materialVariant(f.scene) == variant);
    }
    CHECK(maxPipelines <= 8); // one key family per material: a rebuild starts a new, small cache
    CHECK(f.r->activeAnimations(f.scene) == active);
    const std::vector<eng::AnimationLayer> layers = f.r->animationLayers(f.scene);
    REQUIRE(layers.size() == 1);
    CHECK(layers[0].animation == 0);
    CHECK(layers[0].time == doctest::Approx(29.0 / 30.0));
    const std::vector<eng::LightInfo> after = f.r->lights(f.scene);
    REQUIRE(after.size() == lights.size());
    CHECK_FALSE(after.back().enabled);
    CHECK(after.back().intensity == lights.back().intensity);
    done(f);
}

} // TEST_SUITE
