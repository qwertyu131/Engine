// Permutation keys and the .shaderpack in use (plan F5 Task 4; Review Focus 4 key check; the F5 gate test "a cvar change
// selects the right permutation").
//
//   renderer_permutation_tests [doctest options]      (ctest unit.renderer.permutation; Vulkan, D3D12, D3D11 FL10_0 / FL11)
//
//   name()        every pbr / shadow key of <shaderDir>/summary.json (spirv, dxbc, dxil) parses to a PermutationKey whose
//                 name() gives the same string;
//   pack keys     every key permutationFor can return at tier 0 / 1 / 2 (each deformation path, lit and unlit: plan
//                 F6 Task 3) exists in the pack of that tier's backend (T0 / T1 dxbc, T2 spirv and dxil), pbr and shadow, VSMain
//                 and PSMain;
//   gate          after each cvar change and one renderFrame, SceneInfo::permutations follows: SimpleSkin (Vulkan, D3D12)
//                 SKIN1 -> r.Deform.ForceCpu = 1 SKIN0 -> back SKIN1; BrainStem (FL10_0) T0 SKIN1 -> r.Skin.T0MaxJoints
//                 = 16 no SKIN1; SimpleMorph (FL10_0) MORPH1 -> r.Morph.T0MaxTargets = 1 no MORPH1; fine-feature cvars
//                 (r.Lighting.Specular = 0, sg.LightingQuality = 0) leave the keys unchanged (no rebuild);
//   unlit         plan F6 Task 3: UnlitTest uses UNLIT1 (Vulkan and D3D12 T2, D3D11 FL10_0 T0); r.Material.Unlit = 0 gives UNLIT0
//                 after one rebuild, and back;
//   packs only    builtin:pbr-spheres and DamagedHelmet rendered from a temp shader dir holding only the packs are
//                 byte-equal to the render from a pack-less copy of the loose library (Vulkan, D3D11 and D3D12).
// Its own process: it sets cvars at Console in the process-wide registry and restores their defaults.
#define DOCTEST_CONFIG_IMPLEMENT
#include "renderer/GpuModel.h"
#include "renderer/Permutation.h"
#include "rhi/ShaderLibrary.h"
#include "rhi/ShaderPack.h"

#include <engine/Renderer.h>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "RendererTestMain.h"
#include "../common/HostShaders.h"

namespace fs = std::filesystem;
using eng::renderer::DeformPath;
using eng::renderer::DeformPlan;
using eng::renderer::PermutationKey;

namespace {

fs::path u8(std::string_view s) {
    return fs::path(std::u8string(s.begin(), s.end()));
}
fs::path shaderDir() {
    return u8(ENG_TEST_SHADER_LIB_DIR);
}
fs::path sample(const char* model) {
    return u8(ENG_TEST_SAMPLE_MODELS) / model / "glTF" / (std::string(model) + ".gltf");
}

#ifdef _WIN32
constexpr eng::rhi::Backend kT2Backends[] = {eng::rhi::Backend::Vulkan, eng::rhi::Backend::D3D12};
#else
constexpr eng::rhi::Backend kT2Backends[] = {eng::test::kHostBackend};
#endif

eng::RendererDesc desc(eng::rhi::Backend b, int fl = 0, const fs::path& shaders = shaderDir()) {
    eng::RendererDesc d;
    d.backend = b;
    d.d3d11FeatureLevelCap = fl;
    d.width = d.height = 256;
    d.shaderDir = shaders;
    d.assetDir = u8(ENG_TEST_ASSET_DIR);
    eng::test::applyEnvironment(d);
    return d;
}

std::unique_ptr<eng::Renderer> make(const eng::RendererDesc& d) {
    auto r = eng::Renderer::create(d);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    REQUIRE((*r)->settings().set("r.Background", "Color"));
    return std::move(*r);
}

// Restores every cvar a case set (Console) to its registered default.
struct Restore {
    eng::Renderer& r;
    std::vector<std::string> names{};
    void set(const std::string& n, const std::string& v) {
        REQUIRE_MESSAGE(r.settings().set(n, v, eng::CVarSource::Console), n << "=" << v);
        names.push_back(n);
    }
    ~Restore() {
        for (const std::string& n : names) {
            eng::CVar* c = r.settings().find(n);
            (void)c->set(c->defaultValue(), eng::CVarSource::Console);
        }
    }
};

struct Opened {
    eng::SceneHandle scene;
};
Opened open(eng::Renderer& r, const fs::path& file) {
    auto a = r.loadAsset(file);
    REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
    auto s = r.instantiate(*a);
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    r.setCamera(r.fitCamera(*s, 1.0f));
    return {*s};
}

std::vector<std::string> keysAfterFrame(eng::Renderer& r, eng::SceneHandle s) {
    auto f = r.renderFrame();
    REQUIRE_MESSAGE(f.has_value(), (f ? std::string() : f.error().message));
    CHECK(r.validationErrorCount() == 0);
    return r.sceneInfo(s).permutations;
}

bool hasKey(const std::vector<std::string>& keys, std::string_view k) {
    return std::find(keys.begin(), keys.end(), k) != keys.end();
}
bool anyContains(const std::vector<std::string>& keys, std::string_view part) {
    return std::any_of(keys.begin(), keys.end(), [&](const std::string& k) { return k.find(part) != std::string::npos; });
}

std::string join(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& x : v) {
        s += (s.empty() ? "" : ",") + x;
    }
    return s;
}

std::vector<uint8_t> renderImage(const eng::RendererDesc& d, const fs::path& asset) {
    auto r = make(d);
    const Opened o = open(*r, asset);
    (void)o;
    REQUIRE(r->renderFrame().has_value());
    auto img = r->readback();
    REQUIRE(img.has_value());
    REQUIRE(r->finish().has_value());
    CHECK(r->validationErrorCount() == 0);
    return std::move(img->rgba8);
}

} // namespace

int main(int argc, char** argv) {
    eng::test::installCrashReport();
    for (const char* name : {"vulkan", "d3d11", "d3d12", "metal"}) {
        for (const eng::test::BackendConfig& c : eng::test::kBackendConfigs) {
            if (c.name == name && eng::test::hasShaders(c.backend)) {
                if (const int rc = eng::test::probeBackend(desc(c.backend), name); rc != 0) {
                    return rc;
                }
            }
        }
    }
    doctest::Context ctx(argc, argv);
    return eng::test::teardownExit(ctx.run());
}

TEST_SUITE("renderer.permutation") {

TEST_CASE("name(): every pbr / shadow key of summary.json round-trips through PermutationKey") {
    std::ifstream in(shaderDir() / "summary.json", std::ios::binary);
    REQUIRE(in.good());
    const nlohmann::json summary = nlohmann::json::parse(in);
    size_t checked = 0;
    for (const auto& it : summary.at("items")) {
        const std::string shader = it.at("shader"), target = it.at("target"), key = it.at("key");
        if ((shader != "pbr" && shader != "shadow") ||
            (target != "spirv" && target != "dxbc" && target != "dxil" && target != "msl")) {
            continue;
        }
        CAPTURE(shader);
        CAPTURE(key);
        const std::span<const std::string_view> axes =
            shader == "pbr" ? std::span<const std::string_view>(eng::renderer::kPbrAxes)
                            : std::span<const std::string_view>(eng::renderer::kShadowAxes);
        const std::optional<PermutationKey> k = eng::renderer::parsePermutationKey(key, axes);
        REQUIRE(k.has_value());
        CHECK(k->name(axes) == key);
        CHECK(k->tier == (target == "dxbc" ? key[1] - '0' : 2));
        ++checked;
    }
    // Plan F6 Task 4: pbr spirv 40 + dxbc 80 (20 define sets per tier), shadow spirv 8 + dxbc 16 (VSMain + PSMain each).
    // Plan F7 Task 5: dxil has the T2 keys, as spirv: 40 + 8.
    // Plan F8 Task 7: INST1 without SKIN at T1 / T2: pbr spirv 60, dxbc 100, dxil 60; shadow 12, 20, 12.
    CHECK(checked == (eng::test::kD3DShaders ? 264 : 60 + 12));
    CHECK_FALSE(eng::renderer::parsePermutationKey("T2_SKIN1_MORPH0_INST0", eng::renderer::kPbrAxes).has_value());
    // The Task 3 format (no LAYER / TRANS) is not a pbr key any more.
    CHECK_FALSE(eng::renderer::parsePermutationKey("T2_SKIN1_MORPH0_UNLIT0", eng::renderer::kPbrAxes).has_value());
    CHECK_FALSE(
        eng::renderer::parsePermutationKey("T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST0_X", eng::renderer::kPbrAxes).has_value());
    CHECK_FALSE(eng::renderer::parsePermutationKey("default", eng::renderer::kShadowAxes).has_value());
    CHECK(PermutationKey{2, eng::renderer::FG_SKIN}.name(eng::renderer::kPbrAxes) == "T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST0");
    const auto lt = eng::renderer::parsePermutationKey("T0_SKIN0_MORPH1_UNLIT0_LAYER1_TRANS1_INST0", eng::renderer::kPbrAxes);
    REQUIRE(lt.has_value());
    CHECK(lt->groups ==
          (eng::renderer::FG_MORPH | eng::renderer::FG_CLEARCOAT_SHEEN_SPEC | eng::renderer::FG_TRANSMISSION_VOLUME));
    CHECK(PermutationKey{2, eng::renderer::FG_INSTANCED}.name(eng::renderer::kPbrAxes) == "T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST1");
    CHECK(PermutationKey{0, eng::renderer::FG_MORPH}.name(eng::renderer::kShadowAxes) == "T0_SKIN0_MORPH1_INST0");
}

TEST_CASE("permutationFor: SKIN / MORPH only off the CPU path; every key it can return exists in the tier's pack") {
    using eng::renderer::permutationFor;
    DeformPlan cpu;
    cpu.skin = cpu.morph = DeformPath::Cpu;
    DeformPlan t0;
    t0.skin = DeformPath::T0Uniform;
    t0.morph = DeformPath::T0VertexAttrib;
    using eng::renderer::MaterialKeyBits;
    const MaterialKeyBits lit{}, unlit{true, false, false}, layer{false, true, false}, trans{false, false, true},
        both{false, true, true};
    CHECK(permutationFor(2, DeformPlan{}, true, true, lit).groups == (eng::renderer::FG_SKIN | eng::renderer::FG_MORPH));
    CHECK(permutationFor(2, DeformPlan{}, false, false, lit).groups == 0);
    CHECK(permutationFor(0, t0, true, false, lit).groups == eng::renderer::FG_SKIN);
    CHECK(permutationFor(0, cpu, true, true, lit).groups == 0);
    CHECK(permutationFor(1, cpu, true, true, lit).tier == 1);
    // Plan F6 Task 3: KHR_materials_unlit gives UNLIT1 (pbrShader MATERIAL_UNLIT), on every deformation path.
    CHECK(permutationFor(2, DeformPlan{}, false, false, unlit).name(eng::renderer::kPbrAxes) ==
          "T2_SKIN0_MORPH0_UNLIT1_LAYER0_TRANS0_INST0");
    CHECK(permutationFor(0, cpu, true, true, unlit).name(eng::renderer::kPbrAxes) == "T0_SKIN0_MORPH0_UNLIT1_LAYER0_TRANS0_INST0");
    // Plan F6 Task 4: the LAYER / TRANS feature groups.
    CHECK(permutationFor(2, DeformPlan{}, false, false, both).name(eng::renderer::kPbrAxes) ==
          "T2_SKIN0_MORPH0_UNLIT0_LAYER1_TRANS1_INST0");
    CHECK(permutationFor(1, DeformPlan{}, true, false, layer).groups ==
          (eng::renderer::FG_SKIN | eng::renderer::FG_CLEARCOAT_SHEEN_SPEC));
    CHECK(permutationFor(0, DeformPlan{}, false, false, trans).groups == eng::renderer::FG_TRANSMISSION_VOLUME);
    CHECK(permutationFor(1, DeformPlan{}, true, false, unlit).groups == (eng::renderer::FG_SKIN | eng::renderer::FG_UNLIT));
    // The first target is a T2 one on every host: spirv, on macOS msl.
    auto t2 = eng::rhi::ShaderPack::open(shaderDir() / (std::string(eng::test::kShaderTargets[0]) + ".shaderpack"));
    REQUIRE_MESSAGE(t2.has_value(), (t2 ? std::string() : t2.error().message));
    std::vector<std::pair<int, const eng::rhi::ShaderPack*>> packs{{2, &*t2}};
#ifdef _WIN32
    auto dxbc = eng::rhi::ShaderPack::open(shaderDir() / "dxbc.shaderpack");
    REQUIRE_MESSAGE(dxbc.has_value(), (dxbc ? std::string() : dxbc.error().message));
    auto dxil = eng::rhi::ShaderPack::open(shaderDir() / "dxil.shaderpack");
    REQUIRE_MESSAGE(dxil.has_value(), (dxil ? std::string() : dxil.error().message));
    packs.insert(packs.end(), {{0, &*dxbc}, {1, &*dxbc}, {2, &*dxil}});
#endif
    std::set<std::string> checked;
    for (const auto& [tier, packPtr] : packs) {
        const eng::rhi::ShaderPack& pack = *packPtr;
        const DeformPath gpuSkin = tier == 0 ? DeformPath::T0Uniform : DeformPath::Gpu;
        const DeformPath gpuMorph = tier == 0 ? DeformPath::T0VertexAttrib : DeformPath::Gpu;
        for (const bool skinned : {false, true}) {
            for (const bool morphed : {false, true}) {
                for (const DeformPath sp : {gpuSkin, DeformPath::Cpu}) {
                    for (const DeformPath mp : {gpuMorph, DeformPath::Cpu}) {
                      for (const MaterialKeyBits mb : {lit, unlit, layer, trans, both}) {
                        DeformPlan p;
                        p.skin = sp;
                        p.morph = mp;
                        const PermutationKey k = permutationFor(tier, p, skinned, morphed, mb);
                        CHECK(k.tier == tier);
                        // The shadow key carries the deformation groups only (the caster pass has no material axes).
                        PermutationKey sk = k;
                        sk.groups &= eng::renderer::FG_SKIN | eng::renderer::FG_MORPH;
                        std::vector<std::pair<PermutationKey, PermutationKey>> pairs{{k, sk}};
                        if (tier > 0 && (k.groups & eng::renderer::FG_SKIN) == 0) { // plan F8 Task 7: the draw in a batch
                            pairs.push_back(pairs[0]);
                            pairs[1].first.groups |= eng::renderer::FG_INSTANCED;
                            pairs[1].second.groups |= eng::renderer::FG_INSTANCED;
                        }
                        for (const auto& [pbrKey, shadowKey] : pairs)
                        for (const auto& [shader, axes, key] :
                             {std::tuple{"pbr", std::span<const std::string_view>(eng::renderer::kPbrAxes), pbrKey},
                              std::tuple{"shadow", std::span<const std::string_view>(eng::renderer::kShadowAxes), shadowKey}}) {
                            const std::string name = key.name(axes);
                            for (const char* entry : {"VSMain", "PSMain"}) {
                                CAPTURE(name);
                                CAPTURE(entry);
                                auto e = pack.entryBytes(shader, entry, name);
                                CHECK_MESSAGE(e.has_value(), (e ? std::string() : e.error().message));
                                checked.insert(std::string(pack.target()) + " " + shader + " " + name);
                            }
                        }
                      }
                    }
                }
            }
        }
    }
    // Per tier (T2: per pack) 20 pbr (SKIN x MORPH x {unlit, lit x LAYER x TRANS}, plan F6 Task 4) + 4 shadow keys (SKIN x
    // MORPH). Plan F8 Task 7: + 10 pbr and 2 shadow keys with INST1, not at T0.
    CHECK(checked.size() == (eng::test::kD3DShaders ? 132u : 36u));
}

TEST_CASE("F5 gate: a cvar change selects the right permutation (SimpleSkin, T2)") {
    for (const eng::rhi::Backend b : kT2Backends) {
        CAPTURE(eng::rhi::toString(b));
        auto r = make(desc(b));
        Restore restore{*r};
        const Opened o = open(*r, sample("SimpleSkin"));
        const std::vector<std::string> gpu = keysAfterFrame(*r, o.scene);
        CAPTURE(join(gpu));
        CHECK(gpu == std::vector<std::string>{"T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST0"});
        restore.set("r.Deform.ForceCpu", "1");
        const std::vector<std::string> cpu = keysAfterFrame(*r, o.scene);
        CAPTURE(join(cpu));
        CHECK(cpu == std::vector<std::string>{"T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0"});
        REQUIRE(r->settings().set("r.Deform.ForceCpu", "0", eng::CVarSource::Console));
        CHECK(keysAfterFrame(*r, o.scene) == std::vector<std::string>{"T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST0"});
        // Fine features stay uniform branches: no key change, no rebuild.
        restore.set("r.Lighting.Specular", "0");
        CHECK(keysAfterFrame(*r, o.scene) == gpu);
        CHECK(r->frameStats().sceneRebuilds == 0);
        REQUIRE(r->settings().setScalability(eng::ScalabilityGroup::Lighting, 0));
        CHECK(keysAfterFrame(*r, o.scene) == gpu);
        CHECK(r->frameStats().sceneRebuilds == 0);
        REQUIRE(r->settings().setScalability(eng::ScalabilityGroup::Lighting, 3));
        REQUIRE(r->finish().has_value());
        CHECK(r->validationErrorCount() == 0);
    }
}

#ifdef _WIN32
TEST_CASE("F5 gate: D3D11 FL10_0 BrainStem r.Skin.T0MaxJoints = 16 and SimpleMorph r.Morph.T0MaxTargets = 1") {
    {
        auto r = make(desc(eng::rhi::Backend::D3D11, 0xa000));
        Restore restore{*r};
        const Opened o = open(*r, sample("BrainStem"));
        r->setTime(0.5);
        const std::vector<std::string> before = keysAfterFrame(*r, o.scene);
        CAPTURE(join(before));
        CHECK(hasKey(before, "T0_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST0"));
        restore.set("r.Skin.T0MaxJoints", "16");
        const std::vector<std::string> after = keysAfterFrame(*r, o.scene);
        CAPTURE(join(after));
        CHECK_FALSE(anyContains(after, "SKIN1"));
        CHECK(hasKey(after, "T0_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0"));
        CHECK(r->frameStats().sceneRebuilds == 1);
        REQUIRE(r->finish().has_value());
        CHECK(r->validationErrorCount() == 0);
    }
    {
        auto r = make(desc(eng::rhi::Backend::D3D11, 0xa000));
        Restore restore{*r};
        const Opened o = open(*r, sample("SimpleMorph"));
        const std::vector<std::string> before = keysAfterFrame(*r, o.scene);
        CAPTURE(join(before));
        CHECK(anyContains(before, "MORPH1"));
        restore.set("r.Morph.T0MaxTargets", "1");
        const std::vector<std::string> after = keysAfterFrame(*r, o.scene);
        CAPTURE(join(after));
        CHECK_FALSE(anyContains(after, "MORPH1"));
        restore.set("sg.LightingQuality", "0"); // fine feature: unchanged
        CHECK(keysAfterFrame(*r, o.scene) == after);
        REQUIRE(r->finish().has_value());
        CHECK(r->validationErrorCount() == 0);
    }
}
#endif

TEST_CASE("plan F6 Task 3: an unlit material gives UNLIT1, r.Material.Unlit = 0 gives UNLIT0 (Vulkan, D3D12, D3D11 FL10_0)") {
    for (const auto& [b, fl] : {std::pair{eng::rhi::Backend::Vulkan, 0}, std::pair{eng::rhi::Backend::D3D12, 0},
                                std::pair{eng::rhi::Backend::Metal, 0},
                                std::pair{eng::rhi::Backend::D3D11, 0xa000}}) {
        if (!eng::test::hasShaders(b)) {
            continue;
        }
        const std::string t = fl ? "T0" : "T2";
        CAPTURE(t);
        auto r = make(desc(b, fl));
        Restore restore{*r};
        const Opened o = open(*r, sample("UnlitTest"));
        const std::vector<std::string> on = keysAfterFrame(*r, o.scene);
        CAPTURE(join(on));
        CHECK(on == std::vector<std::string>{t + "_SKIN0_MORPH0_UNLIT1_LAYER0_TRANS0_INST0"});
        restore.set("r.Material.Unlit", "0");
        const std::vector<std::string> off = keysAfterFrame(*r, o.scene);
        CAPTURE(join(off));
        CHECK(off == std::vector<std::string>{t + "_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0"});
        CHECK(r->frameStats().sceneRebuilds == 1); // RequiresPipelineRebuild
        REQUIRE(r->settings().set("r.Material.Unlit", "1", eng::CVarSource::Console));
        CHECK(keysAfterFrame(*r, o.scene) == on);
        REQUIRE(r->finish().has_value());
        CHECK(r->validationErrorCount() == 0);
    }
}

TEST_CASE("plan F6 Task 4: ClearCoatTest uses LAYER1 keys; r.Material.Clearcoat = 0 gives LAYER0 (T2)") {
    for (const eng::rhi::Backend b : kT2Backends) {
        CAPTURE(eng::rhi::toString(b));
        auto r = make(desc(b));
        Restore restore{*r};
        const Opened o = open(*r, sample("ClearCoatTest"));
        const std::vector<std::string> on = keysAfterFrame(*r, o.scene);
        CAPTURE(join(on));
        REQUIRE_FALSE(on.empty());
        CHECK(anyContains(on, "LAYER1"));
        CHECK_FALSE(anyContains(on, "TRANS1"));
        restore.set("r.Material.Clearcoat", "0");
        const std::vector<std::string> off = keysAfterFrame(*r, o.scene);
        CAPTURE(join(off));
        CHECK_FALSE(anyContains(off, "LAYER1"));
        CHECK(r->frameStats().sceneRebuilds == 1); // RequiresPipelineRebuild
        REQUIRE(r->finish().has_value());
        CHECK(r->validationErrorCount() == 0);
    }
}

TEST_CASE("plan F6 Task 4 (Review Focus 4): clearcoat textures with two samplers: LAYER key, no warning (T2)") {
    for (const eng::rhi::Backend b : kT2Backends) {
        CAPTURE(eng::rhi::toString(b));
        auto r = make(desc(b));
        auto a = r->loadAsset(u8(ENG_TEST_ASSET_DIR) / "f06" / "clearcoat_two_samplers.gltf");
        REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
        auto s = r->instantiate(*a);
        REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
        r->setCamera(r->fitCamera(*s, 1.0f));
        CHECK(hasKey(keysAfterFrame(*r, *s), "T2_SKIN0_MORPH0_UNLIT0_LAYER1_TRANS0_INST0"));
        const eng::AssetInfo* info = r->assetInfo(*a);
        REQUIRE(info);
        // Each texture has its own sampler (test_gpu_model.cpp "samplers"), so nothing is reported.
        CHECK(std::none_of(info->messages.begin(), info->messages.end(),
                           [](const std::string& m) { return m.find("sampler") != std::string::npos; }));
        REQUIRE(r->finish().has_value());
        CHECK(r->validationErrorCount() == 0);
    }
}

// Plan F6 Task 5: the LAYER body renders clearcoat, so the LAYER1 key no longer equals its base render; plan F6 Task 7:
// the TRANS body renders transmission (the transmission pass), so TRANS1 does not either.
TEST_CASE("plan F6 Task 5 / 7: LAYER1 and TRANS1 render differently from their base keys, Vulkan, D3D12, D3D11, FL10_0") {
    for (const auto& [model, cvar, part, same] : {std::tuple{"ClearCoatTest", "r.Material.Clearcoat", "LAYER1", false},
                                                  std::tuple{"TransmissionTest", "r.Transmission.Enable", "TRANS1", false}}) {
        for (const auto& [b, fl] : {std::pair{eng::rhi::Backend::Vulkan, 0}, std::pair{eng::rhi::Backend::D3D12, 0},
                                    std::pair{eng::rhi::Backend::Metal, 0},
                                    std::pair{eng::rhi::Backend::D3D11, 0},
                                    std::pair{eng::rhi::Backend::D3D11, 0xa000}}) {
            if (!eng::test::hasShaders(b)) {
                continue;
            }
            CAPTURE(model);
            CAPTURE(fl);
            auto r = make(desc(b, fl));
            Restore restore{*r};
            const Opened o = open(*r, sample(model));
            CHECK(anyContains(keysAfterFrame(*r, o.scene), part));
            auto on = r->readback();
            REQUIRE(on.has_value());
            restore.set(cvar, "0");
            CHECK_FALSE(anyContains(keysAfterFrame(*r, o.scene), part));
            auto off = r->readback();
            REQUIRE(off.has_value());
            CHECK((on->rgba8 == off->rgba8) == same);
            // Off -> on (plan F6 Task 5): the rebuilt scene has the group key again (for LAYER: the sheen IBL frame
            // bindings are built with it) and renders as before.
            restore.set(cvar, "1");
            CHECK(anyContains(keysAfterFrame(*r, o.scene), part));
            auto again = r->readback();
            REQUIRE(again.has_value());
            CHECK(again->rgba8 == on->rgba8);
            REQUIRE(r->finish().has_value());
            CHECK(r->validationErrorCount() == 0);
        }
    }
}

// Plan F6 Task 5: r.IBL.SheenAlbedoLut (RequiresPipelineRebuild) swaps the sheen-E LUT at the scene rebuild:
// SheenChair renders differently with lut_sheen_E.png (1) and with the 0 texture of Sample-Viewer 1.1.0 (0), and
// returns to the first render at 1. Vulkan, D3D12, D3D11, FL10_0 (the CPU sheen IBL).
TEST_CASE("plan F6 Task 5: r.IBL.SheenAlbedoLut 1 -> 0 -> 1 changes the SheenChair render and restores it") {
    for (const auto& [b, fl] : {std::pair{eng::rhi::Backend::Vulkan, 0}, std::pair{eng::rhi::Backend::D3D12, 0},
                                std::pair{eng::rhi::Backend::Metal, 0},
                                std::pair{eng::rhi::Backend::D3D11, 0},
                                std::pair{eng::rhi::Backend::D3D11, 0xa000}}) {
        if (!eng::test::hasShaders(b)) {
            continue;
        }
        CAPTURE(fl);
        auto r = make(desc(b, fl));
        Restore restore{*r};
        restore.set("r.IBL.SheenAlbedoLut", "1");
        const Opened o = open(*r, sample("SheenChair"));
        CHECK(anyContains(keysAfterFrame(*r, o.scene), "LAYER1"));
        auto lut = r->readback();
        REQUIRE(lut.has_value());
        restore.set("r.IBL.SheenAlbedoLut", "0");
        CHECK(anyContains(keysAfterFrame(*r, o.scene), "LAYER1"));
        auto zero = r->readback();
        REQUIRE(zero.has_value());
        CHECK(zero->rgba8 != lut->rgba8);
        restore.set("r.IBL.SheenAlbedoLut", "1");
        (void)keysAfterFrame(*r, o.scene);
        auto back = r->readback();
        REQUIRE(back.has_value());
        CHECK(back->rgba8 == lut->rgba8);
        REQUIRE(r->finish().has_value());
        CHECK(r->validationErrorCount() == 0);
    }
}

TEST_CASE("plan F6 Task 3 review (Review Focus 1): posed ior / emissive strength clamp to the loader's range") {
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    // ior: exactly 0 or >= 1 (the loader rule); other finite values 1, NaN / inf the default 1.5.
    CHECK(eng::renderer::clampIor(0.0f) == 0.0f);
    CHECK(eng::renderer::clampIor(1.0f) == 1.0f);
    CHECK(eng::renderer::clampIor(2.5f) == 2.5f);
    CHECK(eng::renderer::clampIor(-1.0f) == 1.0f);
    CHECK(eng::renderer::clampIor(0.5f) == 1.0f);
    CHECK(eng::renderer::clampIor(-0.0f) == 0.0f);
    CHECK(eng::renderer::clampIor(nan) == 1.5f);
    CHECK(eng::renderer::clampIor(inf) == 1.5f);
    CHECK(eng::renderer::clampIor(-inf) == 1.5f);
    // emissive strength: [0, 65504]; NaN the default 1.
    CHECK(eng::renderer::clampEmissiveStrength(4.0f) == 4.0f);
    CHECK(eng::renderer::clampEmissiveStrength(-1.0f) == 0.0f);
    CHECK(eng::renderer::clampEmissiveStrength(3e38f) == eng::renderer::kMaxEmissiveStrength);
    CHECK(eng::renderer::clampEmissiveStrength(inf) == eng::renderer::kMaxEmissiveStrength);
    CHECK(eng::renderer::clampEmissiveStrength(-inf) == 0.0f);
    CHECK(eng::renderer::clampEmissiveStrength(nan) == 1.0f);
    // f0 of every clamped ior is finite: pow((ior - 1) / (ior + 1), 2) never divides by 0.
    for (const float ior : {-1.0f, 0.5f, -inf, inf, nan, 0.0f}) {
        const float c = eng::renderer::clampIor(ior);
        const float f0 = std::pow((c - 1.0f) / (c + 1.0f), 2.0f);
        CHECK(std::isfinite(f0));
    }
}

TEST_CASE("packs only: builtin:pbr-spheres and DamagedHelmet from the packs = the loose-file render") {
    const fs::path root = fs::temp_directory_path() / u8("eng packs only ç");
    fs::remove_all(root);
    const fs::path packs = root / "packs", loose = root / "loose";
    fs::create_directories(packs);
    for (const std::string target : eng::test::kShaderTargets) {
        fs::copy_file(shaderDir() / (target + ".shaderpack"), packs / (target + ".shaderpack"));
    }
    // A pack-less copy of the loose library.
    size_t files = 0;
    for (const auto& de : fs::recursive_directory_iterator(shaderDir())) {
        if (!de.is_regular_file() || de.path().extension() == ".shaderpack") {
            continue;
        }
        const fs::path dst = loose / fs::relative(de.path(), shaderDir());
        fs::create_directories(dst.parent_path());
        fs::copy_file(de.path(), dst);
        ++files;
    }
    CHECK(files > 100);
    size_t entriesInPack = 0;
    for (const auto& de : fs::directory_iterator(packs)) {
        entriesInPack += de.is_regular_file() ? 1 : 0;
    }
    CHECK(entriesInPack == eng::test::kShaderTargets.size()); // the dir holds only the packs
    const fs::path helmet = u8(ENG_TEST_SAMPLE_MODELS) / "DamagedHelmet" / "glTF-Binary" / "DamagedHelmet.glb";
    for (const auto b : {eng::rhi::Backend::Vulkan, eng::rhi::Backend::D3D11, eng::rhi::Backend::D3D12,
                         eng::rhi::Backend::Metal}) {
        if (!eng::test::hasShaders(b)) {
            continue;
        }
        for (const fs::path& asset : {fs::path("builtin:pbr-spheres"), helmet}) {
            CAPTURE(int(b));
            CAPTURE(eng::rhi::pathToUtf8(asset));
            const std::vector<uint8_t> fromPacks = renderImage(desc(b, 0, packs), asset);
            const std::vector<uint8_t> fromLoose = renderImage(desc(b, 0, loose), asset);
            CHECK(fromPacks.size() == 256u * 256u * 4u);
            CHECK(fromPacks == fromLoose);
        }
    }
    std::error_code ec;
    fs::remove_all(root, ec);
}

} // TEST_SUITE
