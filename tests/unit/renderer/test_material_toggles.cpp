// Per-extension toggles and animation pointers to disabled features through the renderer facade (plan F6 Task 9,
// Review Focus 5; Review Focus 4's render of a material with every extension on T0). Offscreen 384 x 384, magenta
// r.Background=Color, normal mode unless stated.
//
//   renderer_material_toggle_tests --backend=vulkan|d3d11 [doctest options]   (ctest unit.renderer.material_toggles.<b>)
//
//   churn        AnimationPointerUVs (its material uses clearcoat, sheen, specular, iridescence, anisotropy,
//                transmission, volume, diffuse transmission, unlit and texture transforms, every one animated) with its
//                animation playing (+1/60 s per frame): frame i sets the i-th of the 13 switches (r.Material.* and
//                r.Transmission.Enable) to 0 and the previous one back to 1, so one cvar changes per frame. Every frame
//                renders (not all background), rebuilds the scene once (RequiresPipelineRebuild), and the cvar's
//                resolver row is OFF "<cvar> = 0"; after the 13 frames every switch is 1 again and the render equals
//                the render of a fresh scene at the same time. Validation 0 at the end (finish). The d3d11 run repeats
//                it on D3D11 FL10_0 (T0: AnimationPointerUVs is the material with every extension, Review Focus 4).
//   pointer      tests/assets/f06/pointer_sheen.gltf (a black rough quad whose sheenColorFactor is animated from black
//                to green through KHR_animation_pointer): with r.Material.Sheen = 0 the channel still evaluates
//                (AnimationInfo::ignoredChannels 0, the KHR_animation_pointer row On), the KHR_materials_sheen row is
//                OFF "r.Material.Sheen = 0", and the pixels are as with the extension off: the renders at t = 0.1 and
//                t = 1 are byte-equal (the animated value reaches no pixel), while with the switch at 1 they differ
//                (the quad turns green). Switching it back to 1 at t = 1 gives the green render at once.
//   reference    r.ReferenceMode = 1 keeps the toggles (never forced, plan Global Constraints): r.Material.Clearcoat = 0
//                stays 0 at its Console source, its row is OFF "r.Material.Clearcoat = 0", and ClearCoatTest renders
//                differently from the render with the switch at 1.
// Its own process (cvars at Console; every case restores the switches).
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "../common/CrashReport.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace facade_test;

namespace {

std::string g_backend;

// The 13 per-extension switches (plan F6 Global Constraints) and the resolver row each one turns OFF.
const std::pair<const char*, const char*> kSwitches[] = {
    {"r.Material.Clearcoat", "KHR_materials_clearcoat"},
    {"r.Material.Sheen", "KHR_materials_sheen"},
    {"r.Material.Specular", "KHR_materials_specular"},
    {"r.Material.Iridescence", "KHR_materials_iridescence"},
    {"r.Material.Anisotropy", "KHR_materials_anisotropy"},
    {"r.Material.Retroreflection", "KHR_materials_retroreflection"},
    {"r.Material.Ior", "KHR_materials_ior"},
    {"r.Material.EmissiveStrength", "KHR_materials_emissive_strength"},
    {"r.Material.Unlit", "KHR_materials_unlit"},
    {"r.Material.Volume", "KHR_materials_volume"},
    {"r.Material.Dispersion", "KHR_materials_dispersion"},
    {"r.Material.DiffuseTransmission", "KHR_materials_diffuse_transmission"},
    {"r.Transmission.Enable", "KHR_materials_transmission"},
};

const eng::FeatureStatus* feature(const std::vector<eng::FeatureStatus>& rows, std::string_view name) {
    for (const eng::FeatureStatus& f : rows) {
        if (f.feature == name) {
            return &f;
        }
    }
    return nullptr;
}

// Every switch back to its default 1 (scope exit too: cvars are process-wide).
struct SwitchesOn {
    eng::Renderer* r;
    ~SwitchesOn() {
        for (const auto& [cvar, row] : kSwitches) {
            (void)row;
            (void)r->settings().set(cvar, "1", eng::CVarSource::Console);
        }
    }
};

bool allBackground(const eng::Image& img) {
    for (size_t i = 0; i + 3 < img.rgba8.size(); i += 4) {
        if (img.rgba8[i] != kMagenta[0] || img.rgba8[i + 1] != kMagenta[1] || img.rgba8[i + 2] != kMagenta[2]) {
            return false;
        }
    }
    return true;
}

eng::Image renderAt(Fixture& f, double t) {
    f.r->setTime(t);
    return render(f);
}

void churn(const std::string& what) {
    CAPTURE(what);
    Fixture f = open(sample("AnimationPointerUVs"));
    SwitchesOn restore{f.r.get()};
    double t = 1.0;
    (void)renderAt(f, t);
    for (size_t i = 0; i < std::size(kSwitches); ++i) {
        const auto& [cvar, rowName] = kSwitches[i];
        CAPTURE(cvar);
        if (i > 0) {
            REQUIRE(f.r->settings().set(kSwitches[i - 1].first, "1", eng::CVarSource::Console));
        }
        REQUIRE(f.r->settings().set(cvar, "0", eng::CVarSource::Console));
        t += 1.0 / 60.0;
        const eng::Image img = renderAt(f, t);
        CHECK_FALSE(allBackground(img));
        // One RequiresPipelineRebuild change per frame: one rebuild in that frame (FrameStats counts the last frame's).
        CHECK(f.r->frameStats().sceneRebuilds == 1);
        const std::vector<eng::FeatureStatus> rows = f.r->capabilityTable(f.scene);
        const eng::FeatureStatus* row = feature(rows, rowName);
        REQUIRE(row != nullptr);
        CAPTURE(row->detail);
        CHECK(row->state == eng::FeatureState::Off);
        CHECK(row->detail == std::string(cvar) + " = 0");
    }
    REQUIRE(f.r->settings().set(kSwitches[std::size(kSwitches) - 1].first, "1", eng::CVarSource::Console));
    const eng::Image back = renderAt(f, t);
    CHECK(f.r->validationErrorCount() == 0);
    done(f);
    // Every switch on again: the same pixels as a scene that never saw a toggle.
    Fixture fresh = open(sample("AnimationPointerUVs"));
    const eng::Image ref = renderAt(fresh, t);
    CHECK(back.rgba8 == ref.rgba8);
    done(fresh);
}

} // namespace

int main(int argc, char** argv) {
    eng::test::installCrashReport();
    std::vector<char*> args;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--backend=", 10) == 0) {
            g_backend = argv[i] + 10;
        } else {
            args.push_back(argv[i]);
        }
    }
    if (g_backend != "vulkan" && g_backend != "d3d11") {
        std::printf("usage: renderer_material_toggle_tests --backend=vulkan|d3d11 [doctest options]\n");
        return 2;
    }
    g_desc.backend = g_backend == "vulkan" ? eng::rhi::Backend::Vulkan : eng::rhi::Backend::D3D11;
    g_desc.shaderDir = u8(ENG_TEST_SHADER_LIB_DIR);
    g_desc.assetDir = u8(ENG_TEST_ASSET_DIR);
    {
        auto r = eng::Renderer::create(g_desc);
        if (!r) {
            if (r.error().exitCode == 3) {
                std::printf("SKIP: backend %s not available: %s\n", g_backend.c_str(), r.error().message.c_str());
                return 77;
            }
            std::printf("FAIL: backend %s: exit %d: %s\n", g_backend.c_str(), r.error().exitCode,
                        r.error().message.c_str());
            return 1;
        }
    }
    doctest::Context ctx(static_cast<int>(args.size()), args.data());
    return ctx.run();
}

TEST_SUITE("renderer.material_toggles") {

TEST_CASE("churn: one of the 13 switches per frame on AnimationPointerUVs while it plays (Review Focus 5)") {
    churn("default tier");
}

TEST_CASE("T0: AnimationPointerUVs (every extension) on D3D11 FL10_0 renders with validation 0 (Review Focus 4)") {
    if (g_backend != "d3d11") {
        MESSAGE("d3d11 run only");
        return;
    }
    const eng::RendererDesc saved = g_desc;
    g_desc.d3d11FeatureLevelCap = 0xa000;
    churn("D3D11 FL10_0");
    g_desc = saved;
}

TEST_CASE("pointer: an animated property of a disabled extension still evaluates, its pixels are as with it off") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "pointer_sheen.gltf");
    SwitchesOn restore{f.r.get()};
    REQUIRE(f.r->settings().set("r.Shadow.Enable", "0", eng::CVarSource::Console));
    const eng::Image onEarly = renderAt(f, 0.1);
    const eng::Image onLate = renderAt(f, 1.0);
    CHECK(onEarly.rgba8 != onLate.rgba8); // the pointer changes the pixels while sheen is on
    REQUIRE(f.r->settings().set("r.Material.Sheen", "0", eng::CVarSource::Console));
    const eng::Image offEarly = renderAt(f, 0.1);
    const eng::Image offLate = renderAt(f, 1.0);
    CHECK(offEarly.rgba8 == offLate.rgba8); // ... and reaches no pixel with the extension off
    CHECK(offLate.rgba8 != onLate.rgba8);
    const std::vector<eng::AnimationInfo> anims = f.r->animations(f.scene);
    REQUIRE(anims.size() == 1);
    CHECK(anims[0].ignoredChannels == 0); // the channel still evaluates
    const eng::SceneInfo si = f.r->sceneInfo(f.scene);
    const eng::FeatureStatus* pointer = feature(si.features, "KHR_animation_pointer");
    REQUIRE(pointer != nullptr);
    CHECK(pointer->state == eng::FeatureState::On);
    const eng::FeatureStatus* sheen = feature(si.features, "KHR_materials_sheen");
    REQUIRE(sheen != nullptr);
    CHECK(sheen->state == eng::FeatureState::Off);
    CHECK(sheen->detail == "r.Material.Sheen = 0");
    REQUIRE(f.r->settings().set("r.Material.Sheen", "1", eng::CVarSource::Console));
    const eng::Image again = renderAt(f, 1.0);
    CHECK(again.rgba8 == onLate.rgba8); // the evaluated value is used as soon as the extension is on again
    (void)f.r->settings().set("r.Shadow.Enable", "1", eng::CVarSource::Console);
    done(f);
}

TEST_CASE("reference: r.ReferenceMode = 1 keeps r.Material.Clearcoat = 0 (not forced)") {
    Fixture f = open(sample("ClearCoatTest"));
    SwitchesOn restore{f.r.get()};
    REQUIRE(f.r->settings().set("r.ReferenceMode", "1", eng::CVarSource::Console));
    const eng::Image on = render(f);
    REQUIRE(f.r->settings().set("r.Material.Clearcoat", "0", eng::CVarSource::Console));
    const eng::Image off = render(f);
    const eng::CVar* cvar = f.r->settings().find("r.Material.Clearcoat");
    REQUIRE(cvar != nullptr);
    CHECK_FALSE(cvar->getBool());
    CHECK(cvar->source() == eng::CVarSource::Console);
    const std::vector<eng::FeatureStatus> rows = f.r->capabilityTable(f.scene);
    const eng::FeatureStatus* row = feature(rows, "KHR_materials_clearcoat");
    REQUIRE(row != nullptr);
    CHECK(row->state == eng::FeatureState::Off);
    CHECK(row->detail == "r.Material.Clearcoat = 0");
    CHECK(on.rgba8 != off.rgba8);
    (void)f.r->settings().set("r.ReferenceMode", "0", eng::CVarSource::Console);
    done(f);
}

} // TEST_SUITE
