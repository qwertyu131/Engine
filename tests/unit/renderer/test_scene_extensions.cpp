// KHR_node_visibility, EXT_mesh_gpu_instancing and KHR_materials_emissive_strength through the renderer facade (plan F6
// Task 3). Normal mode, magenta r.Background=Color background, offscreen 384 x 384.
//
//   renderer_scene_ext_tests --backend=vulkan|d3d11|d3d12 [doctest options]   (ctest unit.renderer.scene_ext.<backend>)
//
//   visibility   CubeVisibility (Sample-Assets): the red cubes (node 1 visible = false and its child / grandchild with
//                no extension) draw no pixel; a copy of the file without KHR_node_visibility draws them (the test is
//                not vacuous). With a directional light and r.Shadow.Cache = 0 the hidden cubes cast no shadow: the
//                shadow pass draws fewer casters than for the copy. The blue cube's visible is animated through
//                KHR_animation_pointer (STEP, keys every 0.5 s: 1, 0, 1, ...): blue at t = 0.25, none at t = 0.75 (just
//                after the key at 0.5), blue again at t = 1.25, and fewer casters while it is hidden.
//   lights       LightVisibility (Sample-Assets): its red spot light sits on a hidden node, so the lit quad has less red
//                than the copy without KHR_node_visibility; the animated blue light lights the quad at t = 0.25 and
//                not at t = 0.75 (less blue).
//   instancing   SimpleInstancing: SceneInfo::drawCount = instances x primitives (125 x 1); tests/assets/f06/
//                instancing5.gltf with r.Asset.MaxInstances = 2: 2 draws and the loader warning; with the default 5
//                draws and 5 lit quads along +X.
//   emissive     tests/assets/f06/emissive_strength4.gltf (a black quad, emissiveFactor (0.2, 0.1, 0.05), strength 4),
//                r.IBL.Intensity = 0: the render at r.Exposure = 0.25 equals the r.Material.EmissiveStrength = 0 render
//                at r.Exposure = 1 (the colour before the tonemap is exposure x strength x emissiveFactor), and the
//                strength-4 render at r.Exposure = 1 is brighter.
//   clamp        tests/assets/f06/pointer_ior_invalid / pointer_emissive_strength_invalid.gltf (F6 Task 3 review,
//                Review Focus 1): pointers animate ior to -1 / 0.5 and emissive strength to -1 / 3e38; on Vulkan,
//                D3D11 and D3D11 FL10_0 the centre stays non-black (no NaN), the clamped ior renders the same at both
//                keys, 3e38 saturates, and one "clamped" warning per material and property.
//   samplers     tests/assets/f06/clearcoat_samplers.gltf (F6 Task 5) and specular_samplers.gltf: two textures of one
//                extension with different wrap modes; the probes at u = 0.25 / 0.75 / 1.25 show each texture's own wrap.
//   mip none     tests/assets/f06/mip_none_shared.gltf: a sampler without mipmapping shows the texels of level 0 although
//                another material mipmaps the image (+ FL10_0).
//   uv sets      tests/assets/f06/texcoord_2_3.gltf: textures on TEXCOORD_2 (morphed) and TEXCOORD_3 (+ FL10_0).
//   morph colour tests/assets/f06/morph_color_clamp.gltf: COLOR_0 is clamped after morphing (+ FL10_0 and ForceCpu).
//   clearcoat F0 tests/assets/f06/clearcoat_ior2.gltf: KHR_materials_ior does not change the coat's reflection (+ FL10_0).
//   roughness 0  tests/assets/f06/roughness0.gltf / clearcoat_roughness0.gltf: a directional light mirrored into the
//                camera shows a small, saturated highlight at the centre and nothing beside it (+ FL10_0).
//   retroreflection tests/assets/f06/retroreflection.gltf (F6 Task 6): the centre pixel seen from the light direction
//                and from 60 deg off it equals scripts/f06_retro_model.py (registry README model) within +-3, with and
//                without r.Material.Retroreflection (+ FL10_0).
//   retro IBL    tests/assets/f06/retroreflection_ibl.gltf (F6 Task 6 review): the image-based retroreflection term
//                alone (smooth metal, factor 1, no light): no change on the normal, and the render with the extension
//                at a 60 deg tilt equals the render without it from the mirrored camera (lookup at V instead of R).
//   iridescence  tests/assets/f06/iridescence_*_huge.gltf / pointer_iridescence_thickness / _ior.gltf (F6 Task 6
//                review, Review Focus 1; re-review: static minimum, posed ior, thickness texture): thickness minimum /
//                maximum / iridescenceIor 3e38 (static and posed) on a metal quad clamp to a finite
//                bound with one warning per property; the centre stays non-black (+ FL10_0).
// Every case checks validation 0 (render() and done()).
// Its own process: it sets cvars at Console in the process-wide registry and restores their defaults.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "RendererTestMain.h"
#include "core/Log.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

using namespace facade_test;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_scene_ext_tests",
                                       {"vulkan", "d3d11", "d3d12"}, g_desc);
}

namespace {

namespace fs = std::filesystem;

// Restores every cvar a case set to its registered default (Console).
struct Restore {
    eng::Renderer& r;
    std::vector<std::string> names;
    void set(const std::string& name, const std::string& value) {
        REQUIRE_MESSAGE(r.settings().set(name, value, eng::CVarSource::Console), name << "=" << value);
        names.push_back(name);
    }
    ~Restore() {
        for (const std::string& n : names) {
            eng::CVar* c = r.settings().find(n);
            (void)c->set(c->defaultValue(), eng::CVarSource::Console);
        }
    }
};

const eng::FeatureStatus* feature(const eng::SceneInfo& info, std::string_view name) {
    for (const eng::FeatureStatus& f : info.features) {
        if (f.feature == name) {
            return &f;
        }
    }
    return nullptr;
}

bool isBlue(const std::array<int, 3>& p) {
    return p[2] > 60 && p[2] > 2 * p[0] && p[2] > 2 * p[1];
}

eng::Image renderAt(Fixture& f, double t) {
    f.r->setTime(t);
    return render(f);
}

uint64_t channelSum(const eng::Image& img, int c) {
    uint64_t s = 0;
    for (size_t i = 0; i < img.rgba8.size(); i += 4) {
        s += img.rgba8[i + static_cast<size_t>(c)];
    }
    return s;
}

// A copy of a Sample-Assets .gltf (with its .bin) without KHR_node_visibility, in a temp directory.
fs::path withoutVisibility(const char* model) {
    const fs::path src = sample(model);
    // One directory per backend process: ctest -j runs the backends' binaries at once (plan F6 Task 6 fix of a
    // remove_all collision).
    const fs::path dir = fs::temp_directory_path() /
                         u8(std::string("eng f6t3 ") + eng::rhi::toString(g_desc.backend) + " " + model);
    fs::remove_all(dir);
    fs::create_directories(dir);
    nlohmann::json j = readJson(src);
    for (nlohmann::json& n : j["nodes"]) {
        if (n.contains("extensions")) {
            n["extensions"].erase("KHR_node_visibility");
        }
    }
    for (const char* key : {"extensionsUsed", "extensionsRequired"}) {
        if (j.contains(key)) {
            nlohmann::json kept = nlohmann::json::array();
            for (const auto& e : j[key]) {
                if (e != "KHR_node_visibility") {
                    kept.push_back(e);
                }
            }
            j[key] = kept;
        }
    }
    // Animations would target a property the copy no longer has: drop them (the copy is the static reference).
    j.erase("animations");
    for (const auto& b : j["buffers"]) {
        const std::string uri = b.at("uri");
        fs::copy_file(src.parent_path() / u8(uri), dir / u8(uri));
    }
    std::ofstream out(dir / (std::string(model) + ".gltf"), std::ios::binary);
    out << j.dump();
    return dir / (std::string(model) + ".gltf");
}

eng::LightInfo sun() {
    eng::LightInfo l;
    l.type = eng::LightType::Directional;
    l.intensity = 3.0f;
    l.direction = {-0.3f, -0.8f, -0.5f};
    return l;
}

// One frame at time t with the cache off: the caster draws of the shadow pass.
uint32_t shadowDraws(Fixture& f, double t) {
    f.r->setTime(t);
    (void)render(f);
    return f.r->frameStats().shadowDraws;
}

} // namespace

TEST_SUITE("renderer.scene_extensions") {

TEST_CASE("KHR_node_visibility: CubeVisibility hides the red subtree; the pointer toggles the blue cube; casters too") {
    Fixture f = open(sample("CubeVisibility"));
    Restore restore{*f.r};
    restore.set("r.Shadow.Cache", "0");
    {
        const std::vector<eng::NodeInfo> nodes = f.r->nodes(f.scene);
        REQUIRE(nodes.size() == 6);
        CHECK_FALSE(nodes[1].visible); // the rest values of the file
        CHECK(nodes[2].visible);
        CHECK(nodes[5].visible);
    }
    const eng::Image t025 = renderAt(f, 0.25);
    CHECK(count(t025, isRed) == 0);
    CHECK(count(t025, isGreen) > 100);
    CHECK(count(t025, isBlue) > 100);
    const eng::Image t075 = renderAt(f, 0.75); // STEP key 0.5 -> visible 0
    CHECK(count(t075, isRed) == 0);
    CHECK(count(t075, isGreen) > 100);
    CHECK(count(t075, isBlue) == 0);
    const eng::Image t125 = renderAt(f, 1.25); // key 1.0 -> visible 1
    CHECK(count(t125, isBlue) > 100);
    REQUIRE(f.r->addLight(f.scene, sun()).has_value());
    // Merged casters (plan F8 Task 8): a hidden caster leaves the shadow too, so the images equal those of single draws.
    const eng::Image merged025 = renderAt(f, 0.25), merged075 = renderAt(f, 0.75);
    restore.set("r.Shadow.MergeCasters", "0"); // the counts below are one draw per caster
    CHECK(renderAt(f, 0.25).rgba8 == merged025.rgba8);
    CHECK(renderAt(f, 0.75).rgba8 == merged075.rgba8);
    const uint32_t shown = shadowDraws(f, 0.25), hidden = shadowDraws(f, 0.75);
    CAPTURE(shown);
    CAPTURE(hidden);
    CHECK(shown > 0);
    CHECK(hidden < shown);
    done(f);

    // The copy without the extension draws the red cubes and casts their shadows (the checks above are not vacuous).
    Fixture all = open(withoutVisibility("CubeVisibility"));
    Restore restoreAll{*all.r};
    restoreAll.set("r.Shadow.Cache", "0");
    restoreAll.set("r.Shadow.MergeCasters", "0");
    CHECK(count(renderAt(all, 0.25), isRed) > 100);
    REQUIRE(all.r->addLight(all.scene, sun()).has_value());
    const uint32_t every = shadowDraws(all, 0.25);
    CAPTURE(every);
    CHECK(every > shown);
    done(all);
}

TEST_CASE("KHR_node_visibility: LightVisibility's hidden light does not light; the animated light toggles") {
    Fixture f = open(sample("LightVisibility"));
    const eng::Image t025 = renderAt(f, 0.25);
    const eng::Image t075 = renderAt(f, 0.75);
    done(f);
    Fixture all = open(withoutVisibility("LightVisibility"));
    const eng::Image every = renderAt(all, 0.25);
    done(all);
    CAPTURE(channelSum(t025, 0));
    CAPTURE(channelSum(every, 0));
    CHECK(channelSum(t025, 0) < channelSum(every, 0)); // the red light (hidden subtree) lights only the copy
    CAPTURE(channelSum(t025, 2));
    CAPTURE(channelSum(t075, 2));
    CHECK(channelSum(t075, 2) < channelSum(t025, 2)); // the blue light is hidden at t = 0.75
}

TEST_CASE("EXT_mesh_gpu_instancing: one draw per instance; r.Asset.MaxInstances keeps the first N with a warning") {
    {
        Fixture f = open(sample("SimpleInstancing"));
        const nlohmann::json j = readJson(sample("SimpleInstancing"));
        const int acc = j["nodes"][0]["extensions"]["EXT_mesh_gpu_instancing"]["attributes"]["TRANSLATION"];
        const uint32_t instances = j["accessors"][acc]["count"];
        CHECK(instances == 125);
        CHECK(f.r->sceneInfo(f.scene).drawCount == instances * j["meshes"][0]["primitives"].size());
        const eng::Image img = render(f);
        CHECK_FALSE(isBackground(pixel(img, kSize / 2, kSize / 2)));
        done(f);
    }
    const fs::path five = u8(ENG_TEST_ASSET_DIR) / "f06" / "instancing5.gltf";
    {
        Fixture f = open(five);
        CHECK(f.r->sceneInfo(f.scene).drawCount == 5);
        const eng::Image img = render(f);
        // Five quads at x = 0, 2, ..., 8 (2 x 2 each): the fit camera sees a row of lit quads along the middle row.
        size_t lit = 0;
        for (int i = 0; i < 5; ++i) {
            const int x = int(kSize) * (2 * i + 1) / 10;
            lit += isBackground(pixel(img, x, kSize / 2)) ? 0 : 1;
        }
        CHECK(lit == 5);
        // r.Asset.MaxInstances is registered by the loader; a new load reads the new value.
        Restore restore{*f.r};
        restore.set("r.Asset.MaxInstances", "2");
        auto a = f.r->loadAsset(five);
        REQUIRE(a.has_value());
        const eng::AssetInfo* info = f.r->assetInfo(*a);
        REQUIRE(info);
        CHECK(std::any_of(info->messages.begin(), info->messages.end(), [](const std::string& m) {
            return m.starts_with("[warning]") && m.find("5 instances exceed r.Asset.MaxInstances (2)") != std::string::npos;
        }));
        auto s = f.r->instantiate(*a);
        REQUIRE(s.has_value());
        CHECK(f.r->sceneInfo(*s).drawCount == 2);
        f.r->setActiveScene(*s);
        f.r->setCamera(f.r->fitCamera(*s, 1.0f));
        (void)render(f);
        done(f);
    }
}

TEST_CASE("KHR_materials_emissive_strength: strength 4 at exposure 0.25 equals strength off at exposure 1") {
    const fs::path file = u8(ENG_TEST_ASSET_DIR) / "f06" / "emissive_strength4.gltf";
    const auto renderWith = [&](const char* exposure, const char* strength) {
        Fixture f = open(file);
        Restore restore{*f.r};
        restore.set("r.IBL.Intensity", "0");
        restore.set("r.Exposure", exposure);
        restore.set("r.Material.EmissiveStrength", strength);
        const eng::Image img = render(f);
        done(f);
        return pixel(img, kSize / 2, kSize / 2);
    };
    const std::array<int, 3> quarter = renderWith("0.25", "1");
    const std::array<int, 3> off = renderWith("1", "0");
    const std::array<int, 3> four = renderWith("1", "1");
    CAPTURE(quarter[0]);
    CAPTURE(off[0]);
    CAPTURE(four[0]);
    for (int c = 0; c < 3; ++c) {
        CHECK(std::abs(quarter[c] - off[c]) <= 1);
    }
    CHECK(off[0] > 0);
    CHECK(four[0] > off[0] + 40);
    CHECK(four[1] > off[1]);
}

TEST_CASE("KHR_materials_ior: ior 2 reflects more than ior off; the special value 0 is a mirror, never NaN (+ FL10_0)") {
    // ior2 / ior0.gltf: a black smooth dielectric quad; only the IBL specular lobe (f0 from the ior) lights it.
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        const auto centre = [&](const char* file, const char* iorCvar) {
            eng::RendererDesc d = base;
            d.width = d.height = kSize;
            d.shaderDir = u8(ENG_TEST_SHADER_LIB_DIR);
            d.assetDir = u8(ENG_TEST_ASSET_DIR);
            auto r = eng::Renderer::create(d);
            REQUIRE(r.has_value());
            REQUIRE((*r)->settings().set("r.Background", "Color"));
            REQUIRE((*r)->settings().set("r.Material.Ior", iorCvar, eng::CVarSource::Console));
            auto a = (*r)->loadAsset(u8(ENG_TEST_ASSET_DIR) / "f06" / file);
            REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
            auto s = (*r)->instantiate(*a);
            REQUIRE(s.has_value());
            (*r)->setCamera((*r)->fitCamera(*s, 1.0f));
            REQUIRE((*r)->renderFrame().has_value());
            auto img = (*r)->readback();
            REQUIRE(img.has_value());
            REQUIRE((*r)->finish().has_value());
            CHECK((*r)->validationErrorCount() == 0);
            eng::CVar* c = (*r)->settings().find("r.Material.Ior");
            (void)c->set(c->defaultValue(), eng::CVarSource::Console);
            const std::array<int, 3> p = pixel(*img, kSize / 2, kSize / 2);
            return p[0] + p[1] + p[2];
        };
        const int off = centre("ior2.gltf", "0"), two = centre("ior2.gltf", "1"), zero = centre("ior0.gltf", "1");
        CAPTURE(off);
        CAPTURE(two);
        CAPTURE(zero);
        MESSAGE("ior centre R+G+B (FL cap " << base.d3d11FeatureLevelCap << "): off " << off << ", ior 2 " << two
                                           << ", ior 0 " << zero);
        CHECK(off > 0);
        CHECK(two > off + 6);   // f0 0.111 vs 0.04
        CHECK(zero > two + 60); // f0 1: a mirror of the environment (a NaN would write black)
    }
}


// tests/assets/f06/clearcoat_samplers.gltf and specular_samplers.gltf: TEXCOORD_0 spans u = 0..2 across the quad (x = -1..1)
// and two textures of one extension use the same 2 x 1 image (black | white) with different wrap modes; the second one, or
// the one that decides the colour, is REPEAT: u = 1.25 is the black texel again (as u = 0.25) and darker than u = 0.75 (the
// white one). CLAMP_TO_EDGE would give the white texel there.
//   clearcoat_samplers  clearcoatTexture REPEAT, clearcoatRoughnessTexture CLAMP: the first texture's sampler;
//   specular_samplers   specularTexture CLAMP, specularColorTexture REPEAT: the second texture's own sampler. With one
//                       sampler per extension it was drawn with CLAMP and u = 1.25 was bright.
// Black rough base: the extension's reflection is the only bright term. Vulkan / D3D12 / D3D11 (+ FL10_0).
TEST_CASE("two textures of one extension keep their own samplers, no warning (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        for (const char* file : {"clearcoat_samplers.gltf", "specular_samplers.gltf"}) {
            CAPTURE(file);
            Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / file);
            // A front view: the quad (z = 0, x and y in [-1, 1]) fills the middle of the frame.
            eng::Camera cam = f.camera;
            cam.position = {0.0f, 0.0f, 3.0f};
            cam.target = {0.0f, 0.0f, 0.0f};
            cam.up = {0.0f, 1.0f, 0.0f};
            f.r->setCamera(cam);
            const eng::Image img = render(f);
            const int y = int(kSize) / 2;
            int x0 = -1, x1 = -1; // the quad's pixel run on the middle row
            for (int x = 0; x < int(kSize); ++x) {
                if (!isBackground(pixel(img, x, y))) {
                    x0 = x0 < 0 ? x : x0;
                    x1 = x;
                }
            }
            REQUIRE(x0 >= 0);
            REQUIRE(x1 > x0 + 40);
            const auto at = [&](float u) { // u in [0, 2] across the quad
                const std::array<int, 3> p = pixel(img, x0 + int(std::lround(float(x1 - x0) * u / 2.0f)), y);
                return p[0] + p[1] + p[2];
            };
            const int u025 = at(0.25f), u075 = at(0.75f), u125 = at(1.25f);
            CAPTURE(u025);
            CAPTURE(u075);
            CAPTURE(u125);
            MESSAGE(std::string(file) << " R+G+B (FL cap " << base.d3d11FeatureLevelCap << "): u 0.25 " << u025
                                      << ", 0.75 " << u075 << ", 1.25 " << u125);
            CHECK(std::abs(u125 - u025) <= 9); // the same (black) texel: REPEAT
            CHECK(u075 > u125 + 30);           // the white texel: clearcoat 1
            const eng::AssetInfo* info = f.r->assetInfo(f.asset);
            REQUIRE(info);
            CHECK(std::none_of(info->messages.begin(), info->messages.end(),
                               [](const std::string& m) { return m.find("sampler") != std::string::npos; }));
            done(f);
        }
    }
    g_desc = descs.front();
}

// UvStreams (GpuModel.h). The base colour is the blue texel through TEXCOORD_2 and its morph delta (the CPU deformer on
// FL10_0, T0), the emission the green one through TEXCOORD_3; both read TEXCOORD_0 before (red, no emission).
TEST_CASE("textures on TEXCOORD_2 and TEXCOORD_3, one of them morphed (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "texcoord_2_3.gltf");
        const eng::Image img = render(f);
        const std::array<int, 3> p = pixel(img, int(kSize) / 2, int(kSize) / 2);
        MESSAGE("texcoord_2_3 (FL cap " << base.d3d11FeatureLevelCap << "): " << p[0] << "," << p[1] << "," << p[2]);
        CHECK(p[2] > p[0] + 40); // blue, not red
        CHECK(p[1] > p[0] + 40); // the emission
        const eng::AssetInfo* info = f.r->assetInfo(f.asset);
        REQUIRE(info);
        CHECK(std::none_of(info->messages.begin(), info->messages.end(),
                           [](const std::string& m) { return m.find("TEXCOORD_") != std::string::npos; }));
        done(f);
    }
    g_desc = descs.front();
}

// morph.hlsli morphColor / CpuDeform.cpp. At t = 0 the deltas give exactly (1, 1, 0), at t = 1 (1.5, 1, -0.5), which is the
// same colour once clamped; unclamped the red was half as bright again.
TEST_CASE("COLOR_0 is clamped to [0, 1] after morphing: shader and CPU deformer (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0: COLOR_0 deltas take the CPU deformer
    }
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        for (const char* forceCpu : {"0", "1"}) {
            CAPTURE(forceCpu);
            Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "morph_color_clamp.gltf");
            Restore restore{*f.r};
            restore.set("r.Deform.ForceCpu", forceCpu);
            const std::array<int, 3> limit = pixel(renderAt(f, 0.0), int(kSize) / 2, int(kSize) / 2);
            const std::array<int, 3> over = pixel(renderAt(f, 1.0), int(kSize) / 2, int(kSize) / 2);
            MESSAGE("morph_color_clamp: at the limit " << limit[0] << "," << limit[1] << "," << limit[2] << ", over it "
                                                       << over[0] << "," << over[1] << "," << over[2]);
            CHECK(limit[0] > limit[2] + 40); // yellow: the deltas are applied
            CHECK(limit[0] < 240);           // room for a brighter red
            for (size_t c = 0; c < 3; ++c) {
                CHECK(std::abs(over[c] - limit[c]) <= 1);
            }
            done(f);
        }
    }
    g_desc = descs.front();
}

// SamplerDesc::maxLod. Both quads show a minified black / white checker of the same image; only the left material mipmaps.
// Without the clamp the right one read level 1 (the grey average) too.
TEST_CASE("a minFilter without mipmapping reads level 0 of an image another material mipmaps (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "mip_none_shared.gltf");
        Restore restore{*f.r};
        restore.set("r.Tonemap", "None");
        eng::Camera cam = f.camera;
        cam.position = {0.0f, 0.0f, 6.0f};
        cam.target = {0.0f, 0.0f, 0.0f};
        cam.up = {0.0f, 1.0f, 0.0f};
        f.r->setCamera(cam);
        const eng::Image img = render(f);
        const M4 vp = viewProj(cam, 1.0);
        // Pixels near black or white in the inner 80 % of a quad centred at x.
        const auto extremes = [&](double x) {
            const std::array<int, 2> a = project(vp, {x - 0.8, 0.8, 0.0}), b = project(vp, {x + 0.8, -0.8, 0.0});
            int n = 0, total = 0;
            for (int py = a[1]; py < b[1]; ++py) {
                for (int px = a[0]; px < b[0]; ++px) {
                    const std::array<int, 3> p = pixel(img, px, py);
                    n += p[1] < 40 || p[1] > 215 ? 1 : 0;
                    ++total;
                }
            }
            REQUIRE(total > 400);
            return double(n) / total;
        };
        const double mipmapped = extremes(-1.1), level0 = extremes(1.1);
        MESSAGE("mip_none_shared black or white pixels (FL cap " << base.d3d11FeatureLevelCap << "): mipmapped "
                                                                 << mipmapped << ", level 0 " << level0);
        CHECK(mipmapped < 0.05);
        CHECK(level0 > 0.95);
        done(f);
    }
    g_desc = descs.front();
}

// The coat of KHR_materials_clearcoat has a fixed ior of 1.5 (F0 0.04). clearcoat_ior2.gltf puts it over a black metal with
// KHR_materials_ior 2: only the coat reflects, so the image must be the one without the ior (r.Material.Ior = 0). With the
// base material's ior in the coat's F0 the centre was 0.111 / 0.04 = 2.8 times brighter (linear).
TEST_CASE("KHR_materials_clearcoat: the coat's F0 does not follow KHR_materials_ior (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        const auto renderWith = [&](const char* ior) {
            Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "clearcoat_ior2.gltf");
            Restore restore{*f.r};
            restore.set("r.Material.Ior", ior);
            eng::Image img = render(f);
            done(f);
            return img;
        };
        const eng::Image on = renderWith("1"), off = renderWith("0");
        const std::array<int, 3> p = pixel(on, int(kSize) / 2, int(kSize) / 2);
        const std::array<int, 3> q = pixel(off, int(kSize) / 2, int(kSize) / 2);
        MESSAGE("clearcoat_ior2 centre (FL cap " << base.d3d11FeatureLevelCap << "): ior on " << p[1] << ", off " << q[1]);
        CHECK(q[0] + q[1] + q[2] > 30); // the coat reflects the environment
        int worst = 0; // the ior still reaches the base's dielectric term, which metallic 1 blends out: rounding only
        for (size_t i = 0; i < on.rgba8.size(); ++i) {
            worst = std::max(worst, std::abs(int(on.rgba8[i]) - int(off.rgba8[i])));
        }
        CHECK(worst <= 1);
    }
    g_desc = descs.front();
}

// brdf.hlsli MIN_PUNCTUAL_ALPHA. The quad is black, r.IBL.Intensity 0: only the GGX lobe of the light reaches the camera.
// The light shines along -Z onto the quad, the camera looks at its centre from +Z, so N.H = 1 at the centre. Without the
// bound D_GGX(alpha 0) is 0 everywhere (0 / 0 at N.H = 1): a black image, or NaN pixels in the centre.
TEST_CASE("roughness 0: a punctual light has a highlight on a smooth base and a smooth clearcoat (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        for (const char* file : {"roughness0.gltf", "clearcoat_roughness0.gltf"}) {
            CAPTURE(file);
            Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / file);
            Restore restore{*f.r};
            restore.set("r.IBL.Intensity", "0");
            restore.set("r.Shadow.Enable", "0");
            eng::LightInfo light;
            light.type = eng::LightType::Directional;
            light.intensity = 3.0f;
            light.direction = {0.0f, 0.0f, -1.0f};
            REQUIRE(f.r->addLight(f.scene, light).has_value());
            eng::Camera cam = f.camera;
            cam.position = {0.0f, 0.0f, 3.0f};
            cam.target = {0.0f, 0.0f, 0.0f};
            cam.up = {0.0f, 1.0f, 0.0f};
            f.r->setCamera(cam);
            const eng::Image img = render(f);
            const int c = int(kSize) / 2;
            int centre = 0, beside = 0; // the brightest R+G+B within 3 pixels of the centre, and 80 (10 degrees) off it
            for (int y = -3; y <= 3; ++y) {
                for (int x = -3; x <= 3; ++x) {
                    const std::array<int, 3> p = pixel(img, c + x, c + y), q = pixel(img, c + 80 + x, c + y);
                    centre = std::max(centre, p[0] + p[1] + p[2]);
                    beside = std::max(beside, q[0] + q[1] + q[2]);
                }
            }
            MESSAGE(std::string(file) << " (FL cap " << base.d3d11FeatureLevelCap << "): centre " << centre << ", beside "
                                      << beside);
            CHECK(centre > 600);
            CHECK(beside < 30);
            done(f);
        }
    }
    g_desc = descs.front();
}

// Plan F6 Task 6: KHR_materials_retroreflection against the analytic model of scripts/f06_retro_model.py (written from
// the registry README at KhronosGroup/glTF da88a3b; tests/unit/scripts/test_f06_retro_model.py checks it). The fixture:
// a 0.8 grey, metallic 0, roughness 0.35 quad in z = 0, retroreflectionFactor 0.75, one directional light of
// intensity 2 from L = (sin 45, 0, cos 45). IBL intensity 0, tonemap None, exposure 1, shadows off. The camera looks
// at the quad centre from the light direction (45 deg) and from -15 deg (60 deg off it). Model values (python
// scripts/f06_retro_model.py): with the extension 232 / 158, without it (r.Material.Retroreflection = 0) 157 / 160.
TEST_CASE("KHR_materials_retroreflection: centre probes equal the README model within 3 (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    struct Want {
        float angleDeg;
        int on, off;
    };
    const Want wants[] = {{45.0f, 232, 157}, {-15.0f, 158, 160}};
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        for (const bool retro : {true, false}) {
            CAPTURE(retro);
            Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "retroreflection.gltf");
            Restore restore{*f.r};
            restore.set("r.IBL.Intensity", "0");
            restore.set("r.Tonemap", "None");
            restore.set("r.Exposure", "1");
            restore.set("r.Shadow.Enable", "0");
            restore.set("r.Material.Retroreflection", retro ? "1" : "0");
            for (const Want& w : wants) {
                CAPTURE(w.angleDeg);
                const float a = w.angleDeg * 3.14159265f / 180.0f;
                eng::Camera cam = f.camera;
                cam.position = {3.0f * std::sin(a), 0.0f, 3.0f * std::cos(a)};
                cam.target = {0.0f, 0.0f, 0.0f};
                cam.up = {0.0f, 1.0f, 0.0f};
                f.r->setCamera(cam);
                const eng::Image img = render(f);
                const std::array<int, 3> p = pixel(img, int(kSize) / 2, int(kSize) / 2);
                const int want = retro ? w.on : w.off;
                MESSAGE("retroreflection " << std::string(retro ? "on" : "off") << " view " << w.angleDeg << " deg (FL cap "
                                           << base.d3d11FeatureLevelCap << "): " << p[0] << ", " << p[1] << ", "
                                           << p[2] << " (model " << want << ")");
                for (int c = 0; c < 3; ++c) {
                    CHECK(std::abs(p[c] - want) <= 3);
                }
            }
            const eng::SceneInfo si = f.r->sceneInfo(f.scene);
            const eng::FeatureStatus* row = feature(si, "KHR_materials_retroreflection");
            REQUIRE(row);
            CHECK(row->state == (retro ? eng::FeatureState::On : eng::FeatureState::Off));
            done(f);
        }
    }
    g_desc = descs.front();
}

TEST_CASE("KHR_materials_retroreflection: the image-based term alone moves the specular lookup from R to V (+ FL10_0)") {
    // retroreflection_ibl.gltf (plan F6 Task 6 review): a smooth metal quad, retroreflectionFactor 1, no light, the IBL
    // on (the environment is not uniform: sky above, ground below). Its colour is only the IBL metal term
    // F(N.V) x specular(reflect(-V, N)). The implemented image-based retroreflection (pbr.hlsl: the README
    // [Implementation] rule f(L, V_retro), V_retro = 2 N (V.N) - V, applied to the split-sum lookup; plan-owner decision
    // pending) evaluates it with V_retro, so the lookup direction becomes reflect(-V_retro, N) = V while N.V and the
    // Fresnel stay. r.Exposure 0.25 and no tonemap keep every probe below 255. Expectations:
    //   - camera on the normal: V_retro = V, so the extension changes nothing (centre pixel equal within 1);
    //   - camera tilted 60 deg up: the render with the extension equals the render without it from the camera tilted
    //     60 deg down (its mirror direction is the first camera's V; same N.V), within 2, and the other way round. The
    //     pixel of row kSize / 2 in one image mirrors to row kSize / 2 - 1 in the other (the tilt mirrors y);
    //   - and it differs from the render without the extension at the same camera (sky vs ground) by more than 20.
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    const auto sum = [](const std::array<int, 3>& p) { return p[0] + p[1] + p[2]; };
    const int x = int(kSize) / 2, row = int(kSize) / 2, mirrored = int(kSize) / 2 - 1;
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        // [retro off / on][tilt 0, +60, -60 deg][row kSize / 2, its mirror kSize / 2 - 1]
        std::array<int, 3> probe[2][3][2]{};
        for (const bool retro : {false, true}) {
            Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "retroreflection_ibl.gltf");
            Restore restore{*f.r};
            restore.set("r.Tonemap", "None");
            restore.set("r.Exposure", "0.25");
            restore.set("r.Shadow.Enable", "0");
            restore.set("r.Material.Retroreflection", retro ? "1" : "0");
            const float tilts[3] = {0.0f, 60.0f, -60.0f};
            for (int t = 0; t < 3; ++t) {
                const float a = tilts[t] * 3.14159265f / 180.0f;
                eng::Camera cam = f.camera;
                cam.position = {0.0f, 3.0f * std::sin(a), 3.0f * std::cos(a)};
                cam.target = {0.0f, 0.0f, 0.0f};
                cam.up = {0.0f, 1.0f, 0.0f};
                f.r->setCamera(cam);
                const eng::Image img = render(f);
                auto& p = probe[retro ? 1 : 0][t];
                p[0] = pixel(img, x, row);
                p[1] = pixel(img, x, mirrored);
                MESSAGE("IBL retroreflection " << std::string(retro ? "on" : "off") << " tilt " << tilts[t]
                                               << " deg (FL cap " << base.d3d11FeatureLevelCap << "): row " << row
                                               << " " << p[0][0] << ", " << p[0][1] << ", " << p[0][2] << "; row "
                                               << mirrored << " " << p[1][0] << ", " << p[1][1] << ", " << p[1][2]);
                for (int c = 0; c < 3; ++c) {
                    CHECK(p[0][c] < 255); // no saturation hides a difference
                    CHECK(p[1][c] < 255);
                }
            }
            done(f);
        }
        for (int c = 0; c < 3; ++c) {
            CAPTURE(c);
            CHECK(std::abs(probe[1][0][0][c] - probe[0][0][0][c]) <= 1); // on the normal: no change
            CHECK(std::abs(probe[1][1][0][c] - probe[0][2][1][c]) <= 2); // on at +60 = off at -60 (lookup at V)
            CHECK(std::abs(probe[1][2][0][c] - probe[0][1][1][c]) <= 2); // on at -60 = off at +60
        }
        CHECK(std::abs(sum(probe[1][1][0]) - sum(probe[0][1][0])) > 20); // the term is not vacuous
        CHECK(std::abs(sum(probe[1][2][0]) - sum(probe[0][2][0])) > 20);
    }
    g_desc = descs.front();
}

TEST_CASE("KHR_animation_pointer: an ior of -1 / 0.5 and an emissive strength of -1 / 3e38 clamp with one warning (+ FL10_0)") {
    // pointer_ior_invalid / pointer_emissive_strength_invalid.gltf (plan F6 Task 3 review, Review Focus 1): a grey quad
    // whose valid static ior 2 / emissiveStrength 4 is animated (STEP, keys at t = 0 and 1 of 2 s) to -1 then 0.5 (ior) and -1
    // then 3e38 (emissive strength). The validator reports no error; the renderer clamps the posed value where it
    // enters the Material cbuffer (ior: exactly 0 or >= 1, the loader rule; emissive strength: [0, 65504]) and warns
    // once per material and property. A NaN / inf colour would write black: the centre stays non-black.
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    struct Case {
        const char* file;
        const char* warning;
    };
    const Case cases[] = {
        {"pointer_ior_invalid.gltf", "KHR_materials_ior.ior"},
        {"pointer_emissive_strength_invalid.gltf", "KHR_materials_emissive_strength.emissiveStrength"},
    };
    for (const eng::RendererDesc& base : descs) {
        for (const Case& c : cases) {
            CAPTURE(base.d3d11FeatureLevelCap);
            const std::string file = c.file;
            CAPTURE(file);
            std::vector<std::string> logged;
            std::mutex m;
            eng::log::setSink([&](eng::log::Level lvl, std::string_view msg) {
                std::lock_guard<std::mutex> lock(m);
                if (lvl >= eng::log::Level::Warn) {
                    logged.emplace_back(msg);
                }
                std::fprintf(stderr, "[%s] %.*s\n", std::string(eng::log::levelName(lvl)).c_str(), int(msg.size()),
                             msg.data());
            });
            eng::RendererDesc d = base;
            d.width = d.height = kSize;
            auto r = eng::Renderer::create(d);
            REQUIRE(r.has_value());
            REQUIRE((*r)->settings().set("r.Background", "Color"));
            auto a = (*r)->loadAsset(u8(ENG_TEST_ASSET_DIR) / "f06" / c.file);
            REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
            auto s = (*r)->instantiate(*a);
            REQUIRE(s.has_value());
            (*r)->setCamera((*r)->fitCamera(*s, 1.0f));
            std::array<int, 3> centre[2]{};
            const double times[2] = {0.25, 1.25}; // key 0 (-1), key 1 (0.5 / 3e38)
            for (int i = 0; i < 2; ++i) {
                (*r)->setTime(times[i]);
                REQUIRE((*r)->renderFrame().has_value());
                auto img = (*r)->readback();
                REQUIRE(img.has_value());
                centre[i] = pixel(*img, kSize / 2, kSize / 2);
            }
            REQUIRE((*r)->finish().has_value());
            CHECK((*r)->validationErrorCount() == 0);
            r->reset();
            eng::log::setSink({});
            for (int i = 0; i < 2; ++i) {
                CAPTURE(i);
                CAPTURE(centre[i][0]);
                CAPTURE(centre[i][1]);
                CAPTURE(centre[i][2]);
                CHECK(centre[i][0] + centre[i][1] + centre[i][2] > 30); // finite: not the black of a NaN
            }
            const int sum0 = centre[0][0] + centre[0][1] + centre[0][2];
            const int sum1 = centre[1][0] + centre[1][1] + centre[1][2];
            if (file == "pointer_ior_invalid.gltf") {
                CHECK(sum0 == sum1); // -1 and 0.5 both clamp to 1
            } else {
                CHECK(sum1 > sum0 + 200); // 3e38 clamps to 65504: a saturated emissive quad; -1 clamps to 0
            }
            const auto warned = std::count_if(logged.begin(), logged.end(), [&](const std::string& l) {
                return l.find(c.warning) != std::string::npos && l.find("clamped") != std::string::npos;
            });
            CHECK(warned == 1); // once per material and property, over both keys and every frame
        }
    }
}

TEST_CASE("KHR_materials_iridescence: thickness / ior 3e38 (static and posed) clamp with one warning, never black (+ FL10_0)") {
    // iridescence_thickness_huge / _ior_huge / _both_huge / pointer_iridescence_thickness.gltf (plan F6 Task 6 review,
    // Review Focus 1): a grey metal quad (metallic 1, iridescenceFactor 1, no thickness texture: thickness =
    // iridescenceThicknessMaximum). 3e38 is inside the schema range (validator: 0 errors), but 2 x ior x thickness
    // overflows float in evalIridescence (OPD = inf, cos(inf) = NaN, max(NaN, 0) = 0: a black metal). The renderer clamps
    // both values where they enter MaterialExtCB (static: GpuModel; posed: materialExtData) and warns once per material
    // and property. The pointer file animates a valid static maximum of 400 to 3e38 (STEP key at t = 1).
    // Task 6 re-review: iridescence_thickness_min_huge (static minimum and maximum 3e38), pointer_iridescence_ior
    // (iridescenceIor 2 animated to 3e38, STEP key at t = 1) and iridescence_texture_huge (ior 3e38, minimum 1e38, maximum
    // 3e38, with an iridescenceThicknessTexture of green 128, so both thicknesses enter the mix).
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    struct Case {
        const char* file;
        bool thickness, ior, minimum; // the properties that must warn (once each): maximum, ior, minimum thickness
        bool animated;
    };
    const Case cases[] = {
        {"iridescence_thickness_huge.gltf", true, false, false, false},
        {"iridescence_ior_huge.gltf", false, true, false, false},
        {"iridescence_both_huge.gltf", true, true, false, false},
        {"pointer_iridescence_thickness.gltf", true, false, false, true},
        {"iridescence_thickness_min_huge.gltf", true, false, true, false},
        {"pointer_iridescence_ior.gltf", false, true, false, true},
        {"iridescence_texture_huge.gltf", true, true, true, false},
    };
    for (const eng::RendererDesc& base : descs) {
        for (const Case& c : cases) {
            CAPTURE(base.d3d11FeatureLevelCap);
            const std::string file = c.file;
            CAPTURE(file);
            std::vector<std::string> logged;
            std::mutex m;
            eng::log::setSink([&](eng::log::Level lvl, std::string_view msg) {
                std::lock_guard<std::mutex> lock(m);
                if (lvl >= eng::log::Level::Warn) {
                    logged.emplace_back(msg);
                }
                std::fprintf(stderr, "[%s] %.*s\n", std::string(eng::log::levelName(lvl)).c_str(), int(msg.size()),
                             msg.data());
            });
            eng::RendererDesc d = base;
            d.width = d.height = kSize;
            auto r = eng::Renderer::create(d);
            REQUIRE(r.has_value());
            REQUIRE((*r)->settings().set("r.Background", "Color"));
            auto a = (*r)->loadAsset(u8(ENG_TEST_ASSET_DIR) / "f06" / c.file);
            REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
            auto s = (*r)->instantiate(*a);
            REQUIRE(s.has_value());
            (*r)->setCamera((*r)->fitCamera(*s, 1.0f));
            std::vector<std::array<int, 3>> centre;
            const std::vector<double> times = c.animated ? std::vector<double>{0.25, 1.25} : std::vector<double>{0.0};
            for (const double t : times) {
                (*r)->setTime(t);
                REQUIRE((*r)->renderFrame().has_value());
                auto img = (*r)->readback();
                REQUIRE(img.has_value());
                centre.push_back(pixel(*img, kSize / 2, kSize / 2));
            }
            REQUIRE((*r)->finish().has_value());
            CHECK((*r)->validationErrorCount() == 0);
            r->reset();
            eng::log::setSink({});
            for (size_t i = 0; i < centre.size(); ++i) {
                CAPTURE(i);
                MESSAGE(file << " (FL cap " << base.d3d11FeatureLevelCap << ") t[" << i << "]: " << centre[i][0] << ", "
                             << centre[i][1] << ", " << centre[i][2]);
                CHECK(centre[i][0] + centre[i][1] + centre[i][2] > 30); // finite: not the black of a NaN / inf OPD
            }
            const auto count = [&](std::string_view property) {
                return std::count_if(logged.begin(), logged.end(), [&](const std::string& l) {
                    return l.find(property) != std::string::npos && l.find("clamped") != std::string::npos;
                });
            };
            CHECK(count("KHR_materials_iridescence.iridescenceThicknessMaximum") == (c.thickness ? 1 : 0));
            CHECK(count("KHR_materials_iridescence.iridescenceIor") == (c.ior ? 1 : 0));
            CHECK(count("KHR_materials_iridescence.iridescenceThicknessMinimum") == (c.minimum ? 1 : 0));
        }
    }
}

} // TEST_SUITE
