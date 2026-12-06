// KHR_materials_variants through the renderer facade (plan F6 Task 8, Review Focus 3). Offscreen 384 x 384, magenta
// r.Background=Color, normal mode.
//
//   renderer_variant_tests --backend=vulkan|d3d11 [doctest options]   (ctest unit.renderer.variants.<backend>)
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
//   resolver     the KHR_materials_variants row: ON "<n> variants, active <name|default>".
// Its own process (cvars at Console).
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "../common/CrashReport.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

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
    if (backend != "vulkan" && backend != "d3d11") {
        std::printf("usage: renderer_variant_tests --backend=vulkan|d3d11 [doctest options]\n");
        return 2;
    }
    g_desc.backend = backend == "vulkan" ? eng::rhi::Backend::Vulkan : eng::rhi::Backend::D3D11;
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
