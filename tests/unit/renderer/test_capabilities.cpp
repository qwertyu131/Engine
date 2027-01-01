// Capability resolver (plan F5 Task 3, spec 6 / 6.2, Review Focus 4). No GPU: the caps come from docs/caps
// (rhi::capsFromJson):
//   d3d11-fl10_0-hw.json   = T0 (RTX 3070 Ti capped at FL10_0)
//   d3d11-fl11_1-hw.json   = T1
//   vulkan-hw.json         = T2
//   d3d11-fl10_0-warp.json = WARP (T0, software)
//   d3d12-hw.json          = T2 (plan F7 Task 5: the same rows as vulkan-hw.json)
//   metal-paravirtual.json = T2 (plan F13 Task 8: the Apple Paravirtual device of a GitHub runner)
// plus a copy of T1 without any compressed format (bc = bc6h7 = etc2 = astc = false).
//
//   expectation table   one CHECK per (row, tier) at the default cvars with an asset that uses every row (spec 6.2 and
//                       the plan F5 Task 2 table);
//   cvar rows           r.Shadow.Enable = 0, reference mode, r.IBL.DiffuseMode = SH, the F4 deformation texts (100-joint
//                       plan, 24-joint plan, r.Deform.ForceCpu), a later-phase extension (KHR_materials_transmission);
//   device table        usage null: every row used = false, no dynamic rows;
//   property test       5 caps x every value of each switching cvar (one at a time) x 8 usage fixtures: every Fallback /
//                       Off row has a non-empty detail, every row id is unique, the table rows are always present.
//
//   renderer_capability_tests [doctest options]      (ctest unit.renderer.capabilities)
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "renderer/Capabilities.h"
#include "renderer/GpuModel.h"
#include "renderer/Ibl.h"
#include "renderer/Permutation.h"
#include "renderer/RenderSettings.h"
#include "renderer/Splats.h"
#include "settings/Scalability.h"
#include "upscale/Resolve.h"
#include "upscale/metalfx/MetalFxUpscaler.h"

#include <engine/CVar.h>
#include <engine/rhi/DeviceCaps.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

using eng::FeatureState;
using eng::FeatureStatus;
using eng::renderer::AssetUsage;
using eng::renderer::DeformPath;
using eng::renderer::DeformPlan;
using eng::renderer::ResolveInput;
using eng::renderer::resolveCapabilities;

namespace {

eng::rhi::DeviceCaps loadCaps(const char* name) {
    const std::filesystem::path p =
        std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(ENG_TEST_CAPS_DIR))) / name;
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(in.good(), name);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto c = eng::rhi::capsFromJson(text);
    REQUIRE_MESSAGE(c.has_value(), (c ? std::string() : c.error().message));
    return *c;
}

struct AllCaps {
    eng::rhi::DeviceCaps t0 = loadCaps("d3d11-fl10_0-hw.json");
    eng::rhi::DeviceCaps t1 = loadCaps("d3d11-fl11_1-hw.json");
    eng::rhi::DeviceCaps t2 = loadCaps("vulkan-hw.json");
    eng::rhi::DeviceCaps warp = loadCaps("d3d11-fl10_0-warp.json");
    eng::rhi::DeviceCaps d3d12 = loadCaps("d3d12-hw.json");
    eng::rhi::DeviceCaps vulkan11 = loadCaps("vulkan-mobile-minimum.json"); // the smallest Vulkan 1.1 device (plan F11 Task 5)
    eng::rhi::DeviceCaps t1NoCompression = [this] {
        eng::rhi::DeviceCaps c = t1;
        c.bc = c.bc6h7 = c.etc2 = c.astc = false;
        return c;
    }();
};
const AllCaps& caps() {
    static const AllCaps c;
    return c;
}

// Sets a cvar at Console for one scope and restores the registered default afterwards (process-wide registry).
struct CVarScope {
    std::vector<std::string> names{};
    void set(const std::string& name, const std::string& value) {
        (void)eng::renderer::renderCVars();
        eng::CVar* c = eng::CVarRegistry::get().find(name);
        REQUIRE_MESSAGE(c != nullptr, name);
        REQUIRE_MESSAGE(eng::CVarRegistry::get().set(name, value, eng::CVarSource::Console), name << "=" << value);
        names.push_back(name);
    }
    ~CVarScope() {
        for (const std::string& n : names) {
            eng::CVar* c = eng::CVarRegistry::get().find(n);
            (void)c->set(c->defaultValue(), eng::CVarSource::Console);
        }
    }
};

const FeatureStatus* row(const std::vector<FeatureStatus>& rows, std::string_view id) {
    for (const FeatureStatus& r : rows) {
        if (r.feature == id) {
            return &r;
        }
    }
    return nullptr;
}

std::string stateName(FeatureState s) {
    return s == FeatureState::On ? "On" : s == FeatureState::Fallback ? "Fallback" : "Off";
}

// The asset that uses every table row: a skinned primitive (24 joints, GPU-capable), a morphed one (2 position
// targets), one light of each type, KTX2, the decoders, transmission and an animated pointer.
AssetUsage fullUsage() {
    AssetUsage u;
    u.skins = u.morphs = u.alphaBlend = u.alphaMask = u.ktx2 = u.pointer = true;
    u.pointLights = u.spotLights = u.directionalLights = 1;
    u.extensionsUsed = {"KHR_texture_basisu", "KHR_draco_mesh_compression", "EXT_meshopt_compression",
                        "KHR_meshopt_compression", "KHR_mesh_quantization", "KHR_lights_punctual",
                        "KHR_animation_pointer", "KHR_materials_transmission", "KHR_texture_transform",
                        // plan F6 Task 3
                        "KHR_materials_unlit", "KHR_materials_emissive_strength", "KHR_materials_ior",
                        "KHR_node_visibility", "EXT_mesh_gpu_instancing",
                        // plan F6 Task 4: every other material extension (one row each)
                        "KHR_materials_clearcoat", "KHR_materials_sheen", "KHR_materials_specular",
                        "KHR_materials_iridescence", "KHR_materials_anisotropy", "KHR_materials_retroreflection",
                        "KHR_materials_volume", "KHR_materials_dispersion", "KHR_materials_diffuse_transmission",
                        "KHR_materials_variants",
                        "KHR_gaussian_splatting", // plan F6b Task 3
                        // plan F16 Task 6
                        "KHR_interactivity", "KHR_node_hoverability", "KHR_node_selectability",
                        "EXT_lights_image_based"}; // plan F8 Task 9
    u.pointerKinds = {"node", "material"};
    return u;
}

DeformPlan skinPlan(uint32_t joints, int tier, uint32_t maxJoints = 64) {
    DeformPlan p;
    p.skinned = true;
    p.mesh = 0;
    p.primitive = 0;
    p.skinIndex = 0;
    p.joints = joints;
    if (tier == 0) {
        if (joints > maxJoints) {
            p.skin = DeformPath::Cpu;
            p.reason = std::to_string(joints) + " joints > r.Skin.T0MaxJoints " + std::to_string(maxJoints);
        } else {
            p.skin = DeformPath::T0Uniform;
        }
    }
    return p;
}

DeformPlan morphPlan(uint32_t targets, int tier) {
    DeformPlan p;
    p.morphed = true;
    p.mesh = 1;
    p.primitive = 0;
    p.targets = targets;
    if (tier == 0) {
        if (targets > 8) {
            p.morph = DeformPath::Cpu;
            p.reason = std::to_string(targets) + " targets > r.Morph.T0MaxTargets 8";
        } else {
            p.morph = DeformPath::T0VertexAttrib;
        }
    }
    return p;
}

std::vector<FeatureStatus> resolve(const eng::rhi::DeviceCaps& c, const AssetUsage* u,
                                   const std::vector<DeformPlan>& plans = {}) {
    return resolveCapabilities(ResolveInput{c, u, plans});
}

std::vector<FeatureStatus> resolveFull(const eng::rhi::DeviceCaps& c) {
    const AssetUsage u = fullUsage();
    const int tier = c.tier;
    return resolve(c, &u, {skinPlan(24, tier), morphPlan(2, tier)});
}

void expectRow(const std::vector<FeatureStatus>& rows, const char* tier, std::string_view id, FeatureState state,
               std::string_view detail) {
    CAPTURE(tier);
    CAPTURE(std::string(id));
    const FeatureStatus* r = row(rows, id);
    REQUIRE_MESSAGE(r != nullptr, "missing row " << std::string(id));
    CHECK(stateName(r->state) == stateName(state));
    CHECK(r->detail == detail);
}

} // namespace

TEST_SUITE("renderer.capabilities") {

TEST_CASE("expectation table: one check per (row, tier) at the default cvars (spec 6.2, plan F5 Task 2 table)") {
    using S = FeatureState;
    struct Expect {
        const char* id;
        S state[3];
        const char* detail[3];
    };
    const Expect table[] = {
        {"core PBR", {S::On, S::On, S::On},
         {"metallic-roughness, normal, occlusion, emissive", "metallic-roughness, normal, occlusion, emissive",
          "metallic-roughness, normal, occlusion, emissive"}},
        {"alpha mask / blend", {S::On, S::On, S::On},
         {"MASK alpha test, BLEND sorted back to front", "MASK alpha test, BLEND sorted back to front",
          "MASK alpha test, BLEND sorted back to front"}},
        {"skinning", {S::Fallback, S::On, S::On}, {"uniform array (<= 64 joints)", "storage buffer", "storage buffer"}},
        {"morph targets", {S::Fallback, S::On, S::On},
         {"vertex attributes (<= 8 position-only targets)", "storage buffer", "storage buffer"}},
        {"KHR_animation_pointer", {S::On, S::On, S::On},
         {"node, material properties", "node, material properties", "node, material properties"}},
        {"KHR_lights_punctual", {S::On, S::On, S::On},
         {"forward, <= 8 lights per object (r.Lighting.MaxLights)",
          "clustered, <= 64 lights per cluster (r.Lighting.MaxLights)",
          "clustered, <= 64 lights per cluster (r.Lighting.MaxLights)"}},
        {"clustered lighting", {S::Fallback, S::On, S::On}, // plan F8 Task 13
         {"forward, 8 lights: no storage buffers", "16 x 9 x 24 clusters, <= 1024 lights",
          "16 x 9 x 24 clusters, <= 1024 lights"}},
        {"punctual specular", {S::On, S::On, S::On}, {"GGX specular lobe", "GGX specular lobe", "GGX specular lobe"}},
        {"IBL", {S::On, S::On, S::On}, {"CPU prefilter", "GPU prefilter", "GPU prefilter"}},
        {"IBL diffuse", {S::On, S::On, S::On}, {"irradiance map", "irradiance map", "irradiance map"}},
        {"ambient occlusion", {S::Fallback, S::On, S::On}, // plan F8 Task 13
         {"glTF occlusion only: T0 budget, no depth prepass", "glTF occlusion and SSAO, radius 0.5 (r.AO.Radius)",
          "glTF occlusion and SSAO, radius 0.5 (r.AO.Radius)"}},
        {"shadows: directional CSM", {S::On, S::On, S::On},
         {"3 cascades, 2048 px tiles, PCF (3 x 3), 100 m", "3 cascades, 2048 px tiles, PCF (3 x 3), 100 m",
          "3 cascades, 2048 px tiles, PCF (3 x 3), 100 m"}},
        {"shadows: spot", {S::On, S::On, S::On},
         {"2048 px tile, PCF (3 x 3)", "2048 px tile, PCF (3 x 3)", "2048 px tile, PCF (3 x 3)"}},
        {"shadows: point", {S::On, S::On, S::On},
         {"6 x 2048 px cube tiles, PCF (3 x 3)", "6 x 2048 px cube tiles, PCF (3 x 3)",
          "6 x 2048 px cube tiles, PCF (3 x 3)"}},
        {"shadow filter", {S::On, S::On, S::On}, {"PCF (3 x 3)", "PCF (3 x 3)", "PCF (3 x 3)"}},
        {"KHR_texture_basisu", {S::On, S::On, S::On}, {"BC1-BC5", "BC7", "BC7"}},
        {"KHR_draco_mesh_compression", {S::On, S::On, S::On}, {"CPU decode", "CPU decode", "CPU decode"}},
        {"EXT_meshopt_compression", {S::On, S::On, S::On}, {"CPU decode", "CPU decode", "CPU decode"}},
        {"KHR_meshopt_compression", {S::On, S::On, S::On}, {"CPU decode", "CPU decode", "CPU decode"}},
        {"KHR_mesh_quantization", {S::On, S::On, S::On}, {"CPU decode", "CPU decode", "CPU decode"}},
        {"TAA", {S::Fallback, S::On, S::On},
         {"FXAA: T0 budget, no motion vector pass", "jitter, motion vectors, reactive mask", "jitter, motion vectors, reactive mask"}},
        {"bloom", {S::On, S::On, S::On},
         {"quality 1: T0 budget", "r.Bloom.Quality: 3, 5 or 6 levels", "r.Bloom.Quality: 3, 5 or 6 levels"}},
        {"screen percentage", {S::On, S::On, S::On}, {"bilinear", "Catmull-Rom", "Catmull-Rom"}},
        {"upscaler", {S::Off, S::Off, S::Off}, // plan F9 Task 8
         {"r.Upscaler.Mode = None", "r.Upscaler.Mode = None", "r.Upscaler.Mode = None"}},
        // Plan F6 Task 2: r.Texture.MaxAnisotropy default 8, docs/caps maxSamplerAnisotropy 16 at every tier.
        {"texture anisotropy", {S::On, S::On, S::On},
         {"8x, LINEAR mag + MIPMAP_LINEAR min", "8x, LINEAR mag + MIPMAP_LINEAR min",
          "8x, LINEAR mag + MIPMAP_LINEAR min"}},
        {"KHR_texture_transform", {S::On, S::On, S::On},
         {"shader-only UV matrix (base texture slots; extension slots with their extension)",
          "shader-only UV matrix (base texture slots; extension slots with their extension)",
          "shader-only UV matrix (base texture slots; extension slots with their extension)"}},
        // Plan F6 Task 3: the five extensions it renders.
        {"KHR_materials_unlit", {S::On, S::On, S::On},
         {"shader-only (UNLIT key)", "shader-only (UNLIT key)", "shader-only (UNLIT key)"}},
        {"KHR_materials_emissive_strength", {S::On, S::On, S::On},
         {"shader-only (uniform)", "shader-only (uniform)", "shader-only (uniform)"}},
        {"KHR_materials_ior", {S::On, S::On, S::On},
         {"shader-only (uniform)", "shader-only (uniform)", "shader-only (uniform)"}},
        {"KHR_node_visibility", {S::On, S::On, S::On},
         {"per-frame: hidden subtrees skip draws, shadow casters and lights",
          "per-frame: hidden subtrees skip draws, shadow casters and lights",
          "per-frame: hidden subtrees skip draws, shadow casters and lights"}},
        {"EXT_mesh_gpu_instancing", {S::Fallback, S::On, S::On}, // plan F8 Task 7
         {"per-instance draws: no vertex storage buffers", "instanced draws (storage buffer)",
          "instanced draws (storage buffer)"}},
        {"EXT_lights_image_based", {S::On, S::On, S::On}, // plan F8 Task 9
         {"the scene's light: specular cube, 9 irradiance coefficients", "the scene's light: specular cube, 9 irradiance coefficients",
          "the scene's light: specular cube, 9 irradiance coefficients"}},
        // Plan F6 Task 4: one row per material extension; OFF "renders from F6, Task <n>" until its task flips it.
        // Plan F6 Task 5: clearcoat, sheen, specular render (LAYER group).
        {"KHR_materials_clearcoat", {S::On, S::On, S::On},
         {"shader-only (LAYER group)", "shader-only (LAYER group)", "shader-only (LAYER group)"}},
        {"KHR_materials_sheen", {S::On, S::On, S::On},
         {"shader-only (LAYER group)", "shader-only (LAYER group)", "shader-only (LAYER group)"}},
        {"KHR_materials_specular", {S::On, S::On, S::On},
         {"shader-only (LAYER group)", "shader-only (LAYER group)", "shader-only (LAYER group)"}},
        // Plan F6 Task 6: iridescence, anisotropy, retroreflection render (LAYER group).
        {"KHR_materials_iridescence", {S::On, S::On, S::On},
         {"shader-only (LAYER group)", "shader-only (LAYER group)", "shader-only (LAYER group)"}},
        {"KHR_materials_anisotropy", {S::On, S::On, S::On},
         {"shader-only (LAYER group)", "shader-only (LAYER group)", "shader-only (LAYER group)"}},
        {"KHR_materials_retroreflection", {S::On, S::On, S::On},
         {"shader-only (LAYER group)", "shader-only (LAYER group)", "shader-only (LAYER group)"}},
        // Plan F6 Task 7: the transmission pass (r.Transmission.Quality 3: 1024², mips, environment + opaque + blend;
        // T0: the single-level copy FALLBACK); volume and dispersion follow it.
        {"KHR_materials_transmission", {S::Fallback, S::On, S::On},
         {"single-level screen copy, approximate blur (no mips)",
          "transmission pass: 1024\u00b2, mips, environment + opaque + blend",
          "transmission pass: 1024\u00b2, mips, environment + opaque + blend"}},
        {"KHR_materials_volume", {S::Fallback, S::On, S::On},
         {"with the transmission pass: single-level screen copy, approximate blur (no mips)",
          "shader-only (TRANS group)", "shader-only (TRANS group)"}},
        {"KHR_materials_dispersion", {S::Fallback, S::On, S::On},
         {"with the transmission pass: single-level screen copy, approximate blur (no mips)",
          "shader-only (TRANS group)", "shader-only (TRANS group)"}},
        // Plan F6 Task 8: diffuse transmission (TRANS group) and variants render.
        {"KHR_materials_diffuse_transmission", {S::On, S::On, S::On},
         {"shader-only (TRANS group)", "shader-only (TRANS group)", "shader-only (TRANS group)"}},
        {"KHR_materials_variants", {S::On, S::On, S::On},
         {"material variants (key rebuild per selection)", "material variants (key rebuild per selection)",
          "material variants (key rebuild per selection)"}},
        // Plan F6b Task 3: without a scene the row names the sort path only.
        {"KHR_gaussian_splatting", {S::Fallback, S::On, S::On}, {"CPU sort", "GPU sort", "GPU sort"}},
        // Plan F16 Task 6: behaviour graphs (an asset with a valid graph).
        {"KHR_interactivity", {S::On, S::On, S::On}, {"behaviour graph", "behaviour graph", "behaviour graph"}},
        {"KHR_node_hoverability", {S::On, S::On, S::On},
         {"hover events of the behaviour graph", "hover events of the behaviour graph", "hover events of the behaviour graph"}},
        {"KHR_node_selectability", {S::On, S::On, S::On},
         {"select events of the behaviour graph", "select events of the behaviour graph",
          "select events of the behaviour graph"}},
    };
    const eng::rhi::DeviceCaps* tiers[3] = {&caps().t0, &caps().t1, &caps().t2};
    const char* names[3] = {"T0", "T1", "T2"};
    for (int t = 0; t < 3; ++t) {
        const std::vector<FeatureStatus> rows = resolveFull(*tiers[t]);
        for (const Expect& e : table) {
            expectRow(rows, names[t], e.id, e.state[t], e.detail[t]);
        }
        for (const FeatureStatus& r : rows) {
            CAPTURE(r.feature);
            CHECK(r.used); // the full usage uses every row
        }
        // Every row the resolver gives is in the expectation table (a new row needs its expectation).
        CHECK(rows.size() == std::size(table));
    }
    // WARP (T0 software): the T0 rows.
    const std::vector<FeatureStatus> warp = resolveFull(caps().warp);
    const std::vector<FeatureStatus> t0 = resolveFull(caps().t0);
    REQUIRE(warp.size() == t0.size());
    for (size_t i = 0; i < warp.size(); ++i) {
        CHECK(warp[i].feature == t0[i].feature);
        CHECK(warp[i].state == t0[i].state);
        CHECK(warp[i].detail == t0[i].detail);
    }
}

// Plan F7 Task 5 (spec 6.2: D3D12 is measured as T2): the same row states as Vulkan on the same GPU.
TEST_CASE("D3D12 caps are T2: every row has the state of the Vulkan row") {
    CHECK(caps().d3d12.tier == 2);
    const std::vector<FeatureStatus> d3d12 = resolveFull(caps().d3d12);
    const std::vector<FeatureStatus> vulkan = resolveFull(caps().t2);
    REQUIRE(d3d12.size() == vulkan.size());
    for (size_t i = 0; i < d3d12.size(); ++i) {
        CAPTURE(vulkan[i].feature);
        CHECK(d3d12[i].feature == vulkan[i].feature);
        CHECK(stateName(d3d12[i].state) == stateName(vulkan[i].state));
        CHECK(d3d12[i].detail == vulkan[i].detail);
    }
}

// Plan F13 Task 8. Off without a cvar is only the upscaler, which no backend has before F9.
TEST_CASE("Metal caps are T2: every row has the state and the text of the Vulkan row") {
    const eng::rhi::DeviceCaps caps2 = loadCaps("metal-paravirtual.json");
    CHECK((caps2.backend == eng::rhi::Backend::Metal));
    CHECK(caps2.tier == 2);
    const std::vector<FeatureStatus> metal = resolveFull(caps2);
    const std::vector<FeatureStatus> vulkan = resolveFull(caps().t2);
    REQUIRE(metal.size() == vulkan.size());
    for (size_t i = 0; i < metal.size(); ++i) {
        CAPTURE(vulkan[i].feature);
        CHECK(metal[i].feature == vulkan[i].feature);
        CHECK(stateName(metal[i].state) == stateName(vulkan[i].state));
        CHECK(metal[i].detail == vulkan[i].detail);
        CHECK(metal[i].detail.find("not implemented") == std::string::npos);
        CHECK((metal[i].state == FeatureState::Off) == (metal[i].feature == "upscaler"));
    }
}

TEST_CASE("switching cvars: each row names its cvar") {
    const std::vector<FeatureStatus> rows = resolveFull(caps().t2);
    const std::map<std::string, std::string> want = {
        {"skinning", "r.Deform.ForceCpu"},
        {"morph targets", "r.Deform.ForceCpu"},
        {"KHR_lights_punctual", "r.Lighting.Punctual"},
        {"clustered lighting", "r.Lighting.Clustered"},
        {"punctual specular", "r.Lighting.Specular"},
        {"IBL diffuse", "r.IBL.DiffuseMode"},
        {"ambient occlusion", "r.AO.Mode"},
        {"shadows: directional CSM", "r.Shadow.Enable"},
        {"shadows: spot", "r.Shadow.Enable"},
        {"shadows: point", "r.Shadow.PointLights"},
        {"shadow filter", "r.Shadow.Filter"},
        {"TAA", "r.TAA.Enable"},
        {"bloom", "r.Bloom.Quality"},
        {"screen percentage", "r.ScreenPercentage"},
        {"upscaler", "r.Upscaler.Mode"},
        {"texture anisotropy", "r.Texture.MaxAnisotropy"},
        {"core PBR", ""},
        {"KHR_texture_transform", ""},
        {"KHR_materials_unlit", "r.Material.Unlit"}, // plan F6 Task 3
        {"KHR_materials_emissive_strength", "r.Material.EmissiveStrength"},
        {"KHR_materials_ior", "r.Material.Ior"},
        {"KHR_node_visibility", ""},
        {"EXT_mesh_gpu_instancing", "r.Instancing.Enable"},
        {"EXT_lights_image_based", "r.IBL.AssetLight"}, // plan F8 Task 9
        // plan F6 Task 4
        {"KHR_materials_clearcoat", "r.Material.Clearcoat"},
        {"KHR_materials_sheen", "r.Material.Sheen"},
        {"KHR_materials_specular", "r.Material.Specular"},
        {"KHR_materials_iridescence", "r.Material.Iridescence"},
        {"KHR_materials_anisotropy", "r.Material.Anisotropy"},
        {"KHR_materials_retroreflection", "r.Material.Retroreflection"},
        {"KHR_materials_transmission", "r.Transmission.Enable"},
        {"KHR_materials_volume", "r.Material.Volume"},
        {"KHR_materials_dispersion", "r.Material.Dispersion"},
        {"KHR_materials_diffuse_transmission", "r.Material.DiffuseTransmission"},
        {"KHR_materials_variants", ""},
        {"KHR_gaussian_splatting", "r.Splat.Enable"}, // plan F6b Task 3
        {"KHR_interactivity", "r.Interactivity.Enable"}, // plan F16 Task 6
        {"KHR_node_hoverability", "r.Interactivity.Enable"},
        {"KHR_node_selectability", "r.Interactivity.Enable"},
    };
    for (const auto& [id, cvar] : want) {
        CAPTURE(id);
        const FeatureStatus* r = row(rows, id);
        REQUIRE(r != nullptr);
        CHECK(r->cvar == cvar);
    }
}

TEST_CASE("plan F6 Task 2: texture anisotropy row: <n>x, r.Texture.MaxAnisotropy = 1, no device support, clamp to "
          "the device; KHR_texture_transform used / unused") {
    for (const eng::rhi::DeviceCaps* c : {&caps().t0, &caps().t1, &caps().t2}) {
        CAPTURE(c->tier);
        {
            CVarScope s;
            s.set("r.Texture.MaxAnisotropy", "1");
            expectRow(resolveFull(*c), "any", "texture anisotropy", FeatureState::Off, "r.Texture.MaxAnisotropy = 1");
        }
        {
            CVarScope s;
            s.set("r.Texture.MaxAnisotropy", "16");
            expectRow(resolveFull(*c), "any", "texture anisotropy", FeatureState::On, "16x, LINEAR mag + MIPMAP_LINEAR min");
        }
        {
            // Plan F6 Task 2 review: a scene's row reports the anisotropy its samplers were built with
            // (ResolveInput::sceneAnisotropy), plus the cvar value a new instance would use when they differ.
            CVarScope s;
            s.set("r.Texture.MaxAnisotropy", "4");
            const AssetUsage u = fullUsage();
            ResolveInput in{*c, &u};
            in.sceneAnisotropy = 16;
            expectRow(resolveCapabilities(in), "any", "texture anisotropy", FeatureState::On,
                      "16x, LINEAR mag + MIPMAP_LINEAR min (r.Texture.MaxAnisotropy = 4 applies when the scene is "
                      "instantiated again)");
            in.sceneAnisotropy = 1;
            expectRow(resolveCapabilities(in), "any", "texture anisotropy", FeatureState::Off,
                      "scene built with anisotropy 1 (r.Texture.MaxAnisotropy = 4 applies when the scene is "
                      "instantiated again)");
            in.sceneAnisotropy = 4;
            expectRow(resolveCapabilities(in), "any", "texture anisotropy", FeatureState::On,
                      "4x, LINEAR mag + MIPMAP_LINEAR min");
        }
        eng::rhi::DeviceCaps none = *c;
        none.maxSamplerAnisotropy = 1;
        expectRow(resolveFull(none), "any", "texture anisotropy", FeatureState::Off, "device has no anisotropic filtering");
        eng::rhi::DeviceCaps four = *c;
        four.maxSamplerAnisotropy = 4; // clamped to the device
        expectRow(resolveFull(four), "any", "texture anisotropy", FeatureState::On, "4x, LINEAR mag + MIPMAP_LINEAR min");
    }
    const AssetUsage none{};
    const std::vector<FeatureStatus> rows = resolve(caps().t2, &none, {});
    const FeatureStatus* tt = row(rows, "KHR_texture_transform");
    REQUIRE(tt != nullptr);
    CHECK_FALSE(tt->used);
    CHECK(row(resolveFull(caps().t2), "KHR_texture_transform")->used);
    // KHR_texture_transform is Supported: never a "renders from F6" dynamic row.
    for (const FeatureStatus& r : resolveFull(caps().t2)) {
        if (r.feature == "KHR_texture_transform") {
            CHECK(r.state == FeatureState::On);
        }
    }
}

TEST_CASE("plan F6 Task 3: r.Material.Unlit / EmissiveStrength / Ior = 0 turn their rows Off; the rows are used only "
          "by an asset that lists the extension") {
    for (const eng::rhi::DeviceCaps* c : {&caps().t0, &caps().t1, &caps().t2}) {
        CAPTURE(c->tier);
        for (const auto& [id, cvar] : {std::pair{"KHR_materials_unlit", "r.Material.Unlit"},
                                       std::pair{"KHR_materials_emissive_strength", "r.Material.EmissiveStrength"},
                                       std::pair{"KHR_materials_ior", "r.Material.Ior"}}) {
            CVarScope s;
            s.set(cvar, "0");
            expectRow(resolveFull(*c), "any", id, FeatureState::Off, std::string(cvar) + " = 0");
        }
    }
    AssetUsage none;
    const std::vector<FeatureStatus> rows = resolve(caps().t2, &none);
    for (const char* id : {"KHR_materials_unlit", "KHR_materials_emissive_strength", "KHR_materials_ior",
                           "KHR_node_visibility", "EXT_mesh_gpu_instancing"}) {
        CAPTURE(id);
        const FeatureStatus* r = row(rows, id);
        REQUIRE(r != nullptr);
        CHECK_FALSE(r->used);
        // Supported since Task 3: never a "renders from F6" dynamic row.
        const AssetUsage one = [&] {
            AssetUsage u;
            u.extensionsUsed = {id};
            return u;
        }();
        const std::vector<FeatureStatus> used = resolve(caps().t2, &one);
        CHECK(row(used, id)->used);
        CHECK(std::count_if(used.begin(), used.end(), [&](const FeatureStatus& f) { return f.feature == id; }) == 1);
    }
}

TEST_CASE("plan F6 Task 4: a row not yet rendered keeps \"renders from F6, Task <n>\" over its cvar's 0; the "
          "binding budget drops a group the device cannot bind (Review Focus 4)") {
    {
        CVarScope s;
        s.set("r.Material.Clearcoat", "0");
        s.set("r.Material.Sheen", "0");
        s.set("r.Material.Specular", "0");
        s.set("r.Material.Iridescence", "0");
        s.set("r.Material.Anisotropy", "0");
        s.set("r.Material.Retroreflection", "0");
        s.set("r.Transmission.Enable", "0");
        const std::vector<FeatureStatus> rows = resolveFull(caps().t1);
        // Plan F6 Task 5 (carried over from Task 4 Step 1): the flipped rows give the cvar's text.
        expectRow(rows, "T1", "KHR_materials_clearcoat", FeatureState::Off, "r.Material.Clearcoat = 0");
        expectRow(rows, "T1", "KHR_materials_sheen", FeatureState::Off, "r.Material.Sheen = 0");
        expectRow(rows, "T1", "KHR_materials_specular", FeatureState::Off, "r.Material.Specular = 0");
        // Plan F6 Task 6.
        expectRow(rows, "T1", "KHR_materials_iridescence", FeatureState::Off, "r.Material.Iridescence = 0");
        expectRow(rows, "T1", "KHR_materials_anisotropy", FeatureState::Off, "r.Material.Anisotropy = 0");
        expectRow(rows, "T1", "KHR_materials_retroreflection", FeatureState::Off, "r.Material.Retroreflection = 0");
        expectRow(rows, "T1", "KHR_materials_transmission", FeatureState::Off, "r.Transmission.Enable = 0"); // Task 7
    }
    // Synthetic caps: 12 samplers per stage. Base PBR binds 8 (frame 2, shadow 1, material 5); LAYER adds 5 material
    // samplers (13), TRANS 4 material + 1 transmission target (13), both 16.
    eng::rhi::DeviceCaps twelve = caps().t1;
    twelve.maxBindingsPerStage.sampler = 12;
    // Each drawn material's extension set (AssetUsage::materialExtensions) is fitted as the draws fit it.
    using enum eng::renderer::ExtBit;
    AssetUsage cc;
    cc.extensionsUsed = {"KHR_materials_clearcoat"};
    cc.materialExtensions = {kExtClearcoat};
    expectRow(resolve(twelve, &cc), "12 samplers", "KHR_materials_clearcoat", FeatureState::Fallback,
              "base PBR: LAYER group dropped (13 samplers > 12)");
    AssetUsage tr;
    tr.extensionsUsed = {"KHR_materials_transmission"};
    tr.materialExtensions = {kExtTransmission};
    expectRow(resolve(twelve, &tr), "12 samplers", "KHR_materials_transmission", FeatureState::Fallback,
              "base PBR: TRANS group dropped (13 samplers > 12)");
    eng::rhi::DeviceCaps thirteen = caps().t1;
    thirteen.maxBindingsPerStage.sampler = 13;
    expectRow(resolve(thirteen, &tr), "13 samplers", "KHR_materials_transmission", FeatureState::On,
              "transmission pass: 1024\u00b2, mips, environment + opaque + blend"); // 13 <= 13: the group fits
    AssetUsage both;
    both.extensionsUsed = {"KHR_materials_sheen", "KHR_materials_volume"};
    both.materialExtensions = {kExtSheen | kExtVolume}; // one material with both groups
    {
        // LAYER1_TRANS1 = 16 > 13: LAYER is dropped first (TRANS alone fits).
        const std::vector<FeatureStatus> rows = resolve(thirteen, &both);
        expectRow(rows, "13 samplers", "KHR_materials_sheen", FeatureState::Fallback,
                  "base PBR: LAYER group dropped (16 samplers > 13)");
        // Plan F6 Task 7: the material has volume but no transmission (nothing for volume to act on).
        expectRow(rows, "13 samplers", "KHR_materials_volume", FeatureState::Off, "needs KHR_materials_transmission");
    }
    eng::rhi::DeviceCaps ten = caps().t1;
    ten.maxBindingsPerStage.sampler = 10;
    {
        const std::vector<FeatureStatus> rows = resolve(ten, &both);
        expectRow(rows, "10 samplers", "KHR_materials_sheen", FeatureState::Fallback,
                  "base PBR: LAYER group dropped (16 samplers > 10)");
        expectRow(rows, "10 samplers", "KHR_materials_volume", FeatureState::Fallback,
                  "base PBR: TRANS group dropped (13 samplers > 10)");
    }
    // Plan F6 Task 4 review: LAYER and TRANS on two different materials. Each draw's key fits 13..15 samplers (LAYER1
    // 13, TRANS1 13), so no row drops a group; the same extensions on one material (LAYER1_TRANS1 16) drop LAYER.
    AssetUsage split = both;
    split.materialExtensions = {kExtSheen, kExtVolume};
    for (const uint32_t limit : {13u, 15u}) {
        CAPTURE(limit);
        eng::rhi::DeviceCaps c = caps().t1;
        c.maxBindingsPerStage.sampler = limit;
        const std::vector<FeatureStatus> two = resolve(c, &split);
        expectRow(two, "two materials", "KHR_materials_sheen", FeatureState::On, "shader-only (LAYER group)");
        expectRow(two, "two materials", "KHR_materials_volume", FeatureState::Off, "needs KHR_materials_transmission");
        expectRow(resolve(c, &both), "one material", "KHR_materials_sheen", FeatureState::Fallback,
                  std::format("base PBR: LAYER group dropped (16 samplers > {})", limit));
        // A material the cvars make unlit binds no lit group; r.Material.Sheen = 0 removes the LAYER bit of the key.
        AssetUsage unlit = both;
        unlit.materialExtensions = {kExtSheen | kExtVolume | eng::renderer::kUsageUnlit};
        expectRow(resolve(c, &unlit), "unlit", "KHR_materials_sheen", FeatureState::On, "shader-only (LAYER group)");
        CVarScope sc;
        sc.set("r.Material.Sheen", "0");
        expectRow(resolve(c, &both), "sheen off", "KHR_materials_volume", FeatureState::Off,
                  "needs KHR_materials_transmission");
    }
    // The shared rule (Passes.cpp keys use it too).
    using eng::renderer::MaterialKeyBits;
    std::string why;
    const MaterialKeyBits kept = eng::renderer::fitMaterialBindings(MaterialKeyBits{false, true, true}, thirteen, &why);
    CHECK_FALSE(kept.layer);
    CHECK(kept.transmission);
    CHECK(why == "base PBR: LAYER group dropped (16 samplers > 13)");
    CHECK(eng::renderer::fitMaterialBindings(MaterialKeyBits{false, true, true}, caps().t1, nullptr).layer);
    // Device tables (docs/caps) bind every group: 16 samplers at every D3D11 level, Vulkan far more.
    for (const eng::rhi::DeviceCaps* c : {&caps().t0, &caps().t1, &caps().t2, &caps().warp}) {
        const MaterialKeyBits all = eng::renderer::fitMaterialBindings(MaterialKeyBits{false, true, true}, *c, nullptr);
        CHECK(all.layer);
        CHECK(all.transmission);
    }
}

TEST_CASE("plan F11 Task 5: the smallest Vulkan 1.1 device: what falls back names the number") {
    using namespace eng::renderer;
    const eng::rhi::DeviceCaps& c = caps().vulkan11;
    AssetUsage u = fullUsage();
    u.materialExtensions = {kExtClearcoat, kExtTransmission};
    std::vector<FeatureStatus> rows = resolve(c, &u);
    expectRow(rows, "1.1", "KHR_materials_clearcoat", FeatureState::Fallback, "base PBR: LAYER group dropped (24 textures > 16)");
    REQUIRE(row(rows, "KHR_materials_transmission") != nullptr);
    CHECK(stateName(row(rows, "KHR_materials_transmission")->state) == "On"); // exactly 16 textures
    expectRow(rows, "1.1", "KHR_gaussian_splatting", FeatureState::Fallback,
              "CPU sort: no compute shaders");
    u.materialExtensions = {kExtClearcoat | kExtTransmission};
    expectRow(resolve(c, &u), "1.1", "KHR_materials_clearcoat", FeatureState::Fallback,
              "base PBR: LAYER group dropped (30 textures > 16)");
    const MaterialKeyBits kept = eng::renderer::fitMaterialBindings({false, true, true}, c, nullptr);
    CHECK_FALSE(kept.layer);
    CHECK(kept.transmission);
    for (const FeatureStatus& r : resolveFull(c)) { // a row that falls back or is off says why
        CAPTURE(r.feature);
        CHECK((r.state == FeatureState::On || !r.detail.empty()));
    }
    // The GPU sort needs 7 storage buffers and compute; one of them missing is enough.
    CHECK(eng::renderer::splatGpuSort(caps().t2));
    eng::rhi::DeviceCaps six = caps().t2, noCompute = caps().t2;
    six.maxStorageBuffers.compute = 6;
    noCompute.computeShaders = false;
    CHECK_FALSE(eng::renderer::splatGpuSort(six));
    CHECK_FALSE(eng::renderer::splatGpuSort(noCompute));
}

TEST_CASE("plan F6 Task 7: the transmission rows follow r.Transmission.Quality / reference mode / tier; volume and "
          "dispersion follow transmission") {
    using enum eng::renderer::ExtBit;
    AssetUsage u;
    u.extensionsUsed = {"KHR_materials_transmission", "KHR_materials_volume", "KHR_materials_dispersion"};
    u.materialExtensions = {kExtTransmission | kExtVolume | kExtDispersion};
    struct Q {
        const char* quality;
        FeatureState state;
        const char* detail;
    };
    const Q qs[] = {{"0", FeatureState::Fallback, "512\u00b2 copy without mips (r.Transmission.Quality = 0)"},
                    {"1", FeatureState::On, "transmission pass: 512\u00b2, mips, environment + opaque"},
                    {"2", FeatureState::On, "transmission pass: 1024\u00b2, mips, environment + opaque"},
                    {"3", FeatureState::On, "transmission pass: 1024\u00b2, mips, environment + opaque + blend"}};
    for (const Q& q : qs) {
        CAPTURE(q.quality);
        CVarScope s;
        s.set("r.Transmission.Quality", q.quality);
        for (const eng::rhi::DeviceCaps* c : {&caps().t1, &caps().t2}) {
            const std::vector<FeatureStatus> rows = resolve(*c, &u);
            expectRow(rows, "T1/T2", "KHR_materials_transmission", q.state, q.detail);
            expectRow(rows, "T1/T2", "KHR_materials_volume", q.state,
                      q.state == FeatureState::On ? std::string("shader-only (TRANS group)")
                                                  : std::string("with the transmission pass: ") + q.detail);
            expectRow(rows, "T1/T2", "KHR_materials_dispersion", q.state,
                      q.state == FeatureState::On ? std::string("shader-only (TRANS group)")
                                                  : std::string("with the transmission pass: ") + q.detail);
        }
        // T0: always the single-level copy.
        expectRow(resolve(caps().t0, &u), "T0", "KHR_materials_transmission", FeatureState::Fallback,
                  "single-level screen copy, approximate blur (no mips)");
        // Reference mode forces quality 3 (Sample-Viewer: 1024², mips, blend in the copy).
        s.set("r.ReferenceMode", "1");
        expectRow(resolve(caps().t1, &u), "T1 reference", "KHR_materials_transmission", FeatureState::On,
                  "transmission pass: 1024\u00b2, mips, environment + opaque + blend");
    }
    {
        CVarScope s;
        s.set("r.Transmission.Enable", "0");
        const std::vector<FeatureStatus> rows = resolve(caps().t1, &u);
        expectRow(rows, "T1", "KHR_materials_transmission", FeatureState::Off, "r.Transmission.Enable = 0");
        expectRow(rows, "T1", "KHR_materials_volume", FeatureState::Off, "r.Transmission.Enable = 0");
        expectRow(rows, "T1", "KHR_materials_dispersion", FeatureState::Off, "r.Transmission.Enable = 0");
    }
    {
        CVarScope s;
        s.set("r.Material.Volume", "0");
        s.set("r.Material.Dispersion", "0");
        const std::vector<FeatureStatus> rows = resolve(caps().t1, &u);
        expectRow(rows, "T1", "KHR_materials_volume", FeatureState::Off, "r.Material.Volume = 0");
        expectRow(rows, "T1", "KHR_materials_dispersion", FeatureState::Off, "r.Material.Dispersion = 0");
    }
    // Plan F6 Task 8: volume with diffuse transmission but no transmission acts (it attenuates the diffuse
    // transmission), so it follows the transmission row instead of "needs".
    AssetUsage vd;
    vd.extensionsUsed = {"KHR_materials_volume", "KHR_materials_diffuse_transmission"};
    vd.materialExtensions = {kExtVolume | kExtDiffuseTransmission};
    expectRow(resolve(caps().t1, &vd), "T1", "KHR_materials_volume", FeatureState::On, "shader-only (TRANS group)");
    expectRow(resolve(caps().t1, &vd), "T1", "KHR_materials_diffuse_transmission", FeatureState::On,
              "shader-only (TRANS group)");
    {
        CVarScope s;
        s.set("r.Material.DiffuseTransmission", "0");
        expectRow(resolve(caps().t1, &vd), "T1", "KHR_materials_diffuse_transmission", FeatureState::Off,
                  "r.Material.DiffuseTransmission = 0");
    }
    // Plan F6 Task 8: the variants row names the count and the active selection.
    AssetUsage va;
    va.extensionsUsed = {"KHR_materials_variants"};
    va.variants = {"midnight", "beach", "street"};
    {
        ResolveInput in{caps().t1, &va};
        expectRow(eng::renderer::resolveCapabilities(in), "T1", "KHR_materials_variants", FeatureState::On,
                  "3 variants, active default");
        in.activeVariant = 2;
        expectRow(eng::renderer::resolveCapabilities(in), "T1", "KHR_materials_variants", FeatureState::On,
                  "3 variants, active street");
    }
    // Dispersion on a material without transmission: Sample-Viewer's getIBLVolumeRefraction never runs.
    AssetUsage d;
    d.extensionsUsed = {"KHR_materials_dispersion"};
    d.materialExtensions = {kExtDispersion};
    expectRow(resolve(caps().t1, &d), "T1", "KHR_materials_dispersion", FeatureState::Off,
              "needs KHR_materials_transmission");
}

TEST_CASE("r.Shadow.Enable = 0: the three shadow rows are Off \"r.Shadow.Enable = 0\"") {
    CVarScope s;
    s.set("r.Shadow.Enable", "0");
    for (const eng::rhi::DeviceCaps* c : {&caps().t0, &caps().t1, &caps().t2}) {
        CAPTURE(c->tier);
        const std::vector<FeatureStatus> rows = resolveFull(*c);
        for (const char* id : {"shadows: directional CSM", "shadows: spot", "shadows: point"}) {
            expectRow(rows, "any", id, FeatureState::Off, "r.Shadow.Enable = 0");
        }
    }
}

TEST_CASE("r.Shadow.PointLights = 0 turns only the point shadows off; PCSS is a PCF fallback; Hard is On") {
    {
        CVarScope s;
        s.set("r.Shadow.PointLights", "0");
        const std::vector<FeatureStatus> rows = resolveFull(caps().t1);
        expectRow(rows, "T1", "shadows: point", FeatureState::Off, "r.Shadow.PointLights = 0");
        CHECK(row(rows, "shadows: spot")->state == FeatureState::On);
    }
    {
        CVarScope s;
        s.set("r.Shadow.Filter", "PCSS");
        const std::vector<FeatureStatus> rows = resolveFull(caps().t1);
        expectRow(rows, "T1", "shadow filter", FeatureState::Fallback, "PCF (3 x 3): PCSS not implemented");
    }
    {
        CVarScope s;
        s.set("r.Shadow.Filter", "Hard");
        s.set("r.Shadow.CascadeCount", "1");
        s.set("r.Shadow.MapResolution", "512");
        s.set("r.Shadow.Distance", "20");
        const std::vector<FeatureStatus> rows = resolveFull(caps().t1);
        expectRow(rows, "T1", "shadow filter", FeatureState::On, "Hard");
        expectRow(rows, "T1", "shadows: directional CSM", FeatureState::On, "1 cascade, 512 px tiles, Hard, 20 m");
    }
}

TEST_CASE("reference mode: shadow rows Off with the reference reason; punctual lights Off unless r.ReferenceMode.Punctual") {
    CVarScope s;
    s.set("r.ReferenceMode", "1");
    for (const eng::rhi::DeviceCaps* c : {&caps().t0, &caps().t2}) {
        const std::vector<FeatureStatus> rows = resolveFull(*c);
        for (const char* id : {"shadows: directional CSM", "shadows: spot", "shadows: point"}) {
            expectRow(rows, "any", id, FeatureState::Off, "reference mode: Sample-Viewer has no shadows");
        }
        expectRow(rows, "any", "KHR_lights_punctual", FeatureState::Off, "reference mode: r.ReferenceMode.Punctual = 0");
    }
    s.set("r.ReferenceMode.Punctual", "1");
    const std::vector<FeatureStatus> rows = resolveFull(caps().t2);
    CHECK(row(rows, "KHR_lights_punctual")->state == FeatureState::On);
    CHECK(row(rows, "shadows: spot")->state == FeatureState::Off);
}

TEST_CASE("lights: r.Lighting.Punctual = 0 and r.Lighting.MaxLights = 0 are Off; a T0 value above 8 shows 8") {
    {
        CVarScope s;
        s.set("r.Lighting.Punctual", "0");
        expectRow(resolveFull(caps().t1), "T1", "KHR_lights_punctual", FeatureState::Off, "r.Lighting.Punctual = 0");
    }
    {
        CVarScope s;
        s.set("r.Lighting.MaxLights", "0");
        expectRow(resolveFull(caps().t1), "T1", "KHR_lights_punctual", FeatureState::Off, "r.Lighting.MaxLights = 0");
    }
    {
        CVarScope s;
        s.set("r.Lighting.MaxLights", "4");
        expectRow(resolveFull(caps().t0), "T0", "KHR_lights_punctual", FeatureState::On,
                  "forward, <= 4 lights per object (r.Lighting.MaxLights)");
        s.set("r.Lighting.Clustered", "1");
        s.set("r.Lighting.Specular", "0");
        const std::vector<FeatureStatus> rows = resolveFull(caps().t2);
        expectRow(rows, "T2", "clustered lighting", FeatureState::On, "16 x 9 x 24 clusters, <= 1024 lights");
        expectRow(rows, "T2", "KHR_lights_punctual", FeatureState::On, "clustered, <= 4 lights per cluster (r.Lighting.MaxLights)");
        const std::vector<FeatureStatus> low = resolveFull(caps().t0);
        expectRow(low, "T0", "clustered lighting", FeatureState::Fallback, "forward, 8 lights: no storage buffers");
        expectRow(low, "T0", "KHR_lights_punctual", FeatureState::On, "forward, <= 4 lights per object (r.Lighting.MaxLights)");
        expectRow(rows, "T2", "punctual specular", FeatureState::Off, "r.Lighting.Specular = 0");
    }
}

TEST_CASE("the values that are not the default since plan F8 Task 13: r.Lighting.Clustered = 0, r.AO.Mode = Material") {
    CVarScope s;
    s.set("r.Lighting.Clustered", "0");
    s.set("r.AO.Mode", "Material");
    for (const eng::rhi::DeviceCaps* c : {&caps().t0, &caps().t1, &caps().t2}) {
        const std::vector<FeatureStatus> rows = resolveFull(*c);
        expectRow(rows, "any tier", "clustered lighting", FeatureState::Off, "r.Lighting.Clustered = 0");
        expectRow(rows, "any tier", "ambient occlusion", FeatureState::On, "glTF occlusion texture");
    }
    expectRow(resolveFull(caps().t2), "T2", "KHR_lights_punctual", FeatureState::On,
              "forward, <= 64 lights per object (r.Lighting.MaxLights)");
}

TEST_CASE("r.IBL.DiffuseMode = SH, r.AO.Mode = SSAO; a builtin environment is the CPU gradient") {
    CVarScope s;
    s.set("r.IBL.DiffuseMode", "SH");
    s.set("r.AO.Mode", "SSAO");
    s.set("r.IBL.Environment", "builtin");
    const std::vector<FeatureStatus> rows = resolveFull(caps().t2);
    expectRow(rows, "T2", "IBL diffuse", FeatureState::On, "spherical harmonics, 9 coefficients");
    expectRow(rows, "T2", "ambient occlusion", FeatureState::On, "glTF occlusion and SSAO, radius 0.5 (r.AO.Radius)");
    expectRow(resolveFull(caps().t0), "T0", "ambient occlusion", FeatureState::Fallback,
              "glTF occlusion only: T0 budget, no depth prepass");
    expectRow(rows, "T2", "IBL", FeatureState::On, "builtin gradient, CPU prefilter");
}

TEST_CASE("plan F8 Task 9: the rows of a scene with an EXT_lights_image_based light, without one, and with r.IBL.AssetLight = 0") {
    const AssetUsage u = fullUsage();
    for (const eng::rhi::DeviceCaps* c : {&caps().t0, &caps().t2}) {
        CAPTURE(c->tier);
        ResolveInput in{*c, &u};
        in.sceneLight = true;
        std::vector<FeatureStatus> rows = resolveCapabilities(in);
        expectRow(rows, "any", "EXT_lights_image_based", FeatureState::On, "the scene's light: specular cube, 9 irradiance coefficients");
        expectRow(rows, "any", "IBL", FeatureState::On, "EXT_lights_image_based: the cube of the asset");
        expectRow(rows, "any", "IBL diffuse", FeatureState::On, "EXT_lights_image_based: the coefficients of the asset");
        in.sceneLight = false;
        rows = resolveCapabilities(in);
        expectRow(rows, "any", "EXT_lights_image_based", FeatureState::Off, "the scene has no usable light");
        expectRow(rows, "any", "IBL diffuse", FeatureState::On, "irradiance map");
        CVarScope s;
        s.set("r.IBL.AssetLight", "0");
        in.sceneLight = true;
        rows = resolveCapabilities(in);
        expectRow(rows, "any", "EXT_lights_image_based", FeatureState::Off, "r.IBL.AssetLight = 0");
        expectRow(rows, "any", "IBL diffuse", FeatureState::On, "irradiance map");
    }
}

TEST_CASE("TAA and bloom: their disabled value names the cvar") {
    CVarScope s;
    s.set("r.TAA.Enable", "0");
    s.set("r.Bloom.Quality", "0");
    const std::vector<FeatureStatus> rows = resolveFull(caps().t1);
    expectRow(rows, "T1", "TAA", FeatureState::Off, "r.TAA.Enable = 0");
    expectRow(rows, "T1", "bloom", FeatureState::Off, "r.Bloom.Quality = 0");
}

TEST_CASE("screen percentage: the filter in use") {
    CVarScope s;
    s.set("r.ScreenPercentage", "50");
    s.set("r.Upscale.Filter", "Bilinear");
    expectRow(resolveFull(caps().t1), "T1", "screen percentage", FeatureState::On, "bilinear");
    s.set("r.ScreenPercentage", "200");
    expectRow(resolveFull(caps().t0), "T0", "screen percentage", FeatureState::On, "box filter");
    expectRow(resolveFull(caps().t2), "T2", "screen percentage", FeatureState::On, "box filter");
}

// Plan F9 Task 8: the rows of r.Upscaler.Mode with an injected status, one per cell of the status table of the plan.
TEST_CASE("capability: every cell of the status table") {
    namespace up = eng::upscale;
    using up::Kind;
    using eng::rhi::Backend;
    const char* const kNoExtensions = "the Vulkan device was created without the extensions of DLSS: set r.Upscaler.Mode before "
                                      "the renderer is created";
    const auto device = [](Backend b, int tier = 2, bool software = false) {
        eng::rhi::DeviceCaps c = tier == 0 ? caps().t0 : caps().t2;
        c.backend = b;
        c.software = software;
        return c;
    };
    struct Cell {
        const char* mode;
        eng::rhi::DeviceCaps caps;
        Kind kind;
        std::string status; // the reason of the provider; empty = it is available
        FeatureState state;
        std::string detail;
    };
    const auto on = FeatureState::On;
    const auto off = FeatureState::Off;
    std::vector<Cell> cells;
    for (const Backend b : {Backend::D3D11, Backend::D3D12, Backend::Vulkan}) {
        const bool d3d11 = b == Backend::D3D11;
        cells.push_back({"FSR1", device(b), Kind::Fsr1, "", on, "FSR 1.0.2, Quality (1.5x)"});
        cells.push_back({"MetalFX", device(b), Kind::MetalFx, "-", off, "MetalFX exists only on Apple platforms"});
        // SDK present
        cells.push_back(d3d11 ? Cell{"FSR", device(b), Kind::Fsr, "-", off, "the AMD FSR SDK 2.4 has no D3D11 backend"}
                              : Cell{"FSR", device(b), Kind::Fsr, "", on, "made up 1.0, Quality (1.5x)"});
        cells.push_back({"DLSS", device(b), Kind::Dlss, "", on, "made up 1.0, Quality (1.5x)"});
        cells.push_back(d3d11 ? Cell{"XeSS", device(b), Kind::Xess, "-", off, "XeSS on D3D11 needs an Intel Arc GPU"}
                              : Cell{"XeSS", device(b), Kind::Xess, "", on, "made up 1.0, Quality (1.5x)"});
        // SDK absent, DLL absent, the GPU, the driver, the start
        for (const std::string& why : {std::string("built without the NVIDIA DLSS SDK"), std::string("nvngx_dlss.dll not found next to the executable"),
                                       std::string("DLSS needs an NVIDIA RTX GPU"), std::string("DLSS needs driver 528.02 or newer"),
                                       std::string("DLSS failed to start: result -5")}) {
            cells.push_back({"DLSS", device(b), Kind::Dlss, why, off, why});
        }
        if (!d3d11) {
            cells.push_back({"FSR", device(b), Kind::Fsr, "built without the AMD FSR SDK", off, "built without the AMD FSR SDK"});
            cells.push_back({"XeSS", device(b), Kind::Xess, "built without the Intel XeSS SDK", off, "built without the Intel XeSS SDK"});
            for (const auto& [mode, kind] : {std::pair{"FSR", Kind::Fsr}, {"DLSS", Kind::Dlss}, {"XeSS", Kind::Xess}}) {
                cells.push_back({mode, device(b, 2, true), kind, "-", off, "software rasterizer"});
            }
        }
    }
    cells.push_back({"FSR1", device(Backend::D3D11, 0), Kind::Fsr1, "", on, "FSR 1.0.2, Quality (1.5x)"});
    cells.push_back({"DLSS", device(Backend::D3D11, 0), Kind::Dlss, "-", off, "DLSS needs feature level 11_0"});
    cells.push_back({"DLSS", device(Backend::Vulkan), Kind::Dlss, kNoExtensions, off, kNoExtensions});
    for (const Cell& c : cells) {
        CAPTURE(c.mode);
        CAPTURE(eng::rhi::toString(c.caps.backend));
        CAPTURE(c.status);
        CVarScope s;
        s.set("r.Upscaler.Mode", c.mode);
        up::StatusSet set;
        set[size_t(Kind::Fsr1)] = {.available = true, .reason = "", .provider = up::kFsr1Provider};
        up::Status& status = set[size_t(c.kind)];
        if (c.status == "-") { // what the device alone rules out
            status.reason = up::reason::unsupportedDevice(c.kind, c.caps);
        } else if (c.kind != Kind::Fsr1) {
            status = {.available = c.status.empty(), .reason = c.status, .provider = c.status.empty() ? "made up 1.0" : ""};
        }
        ResolveInput in{c.caps};
        in.upscalers = &set;
        expectRow(resolveCapabilities(in), "", "upscaler", c.state, c.detail);
        // Without a renderer the same reason, where the device alone decides.
        if (c.status == "-" || c.kind == Kind::Fsr1) {
            expectRow(resolve(c.caps, nullptr), "", "upscaler", c.state, c.detail);
        } else {
            expectRow(resolve(c.caps, nullptr), "", "upscaler", off, "not checked");
        }
    }
}

// Plan F13 Task 11. The probe of Task 2: the device of the runners has the spatial scaler and not the temporal one.
TEST_CASE("MetalFX: the rows on the paravirtual device") {
    eng::upscale::StatusSet set;
    ResolveInput in{loadCaps("metal-paravirtual.json")};
    CVarScope s;
    const std::string taa = row(resolveCapabilities(in), "TAA")->detail;
    s.set("r.Upscaler.Mode", "MetalFX");
    s.set("r.Upscaler.Quality", "Quality");
    expectRow(resolveCapabilities(in), "", "upscaler", FeatureState::Off, "not checked"); // the caps alone do not say it
    in.upscalers = &set;
    const auto support = [&](bool spatial, bool temporal) {
        set[size_t(eng::upscale::Kind::MetalFx)] = eng::upscale::metalFxStatus({true, spatial, temporal, in.caps.adapterName}, true);
    };
    support(true, false);
    expectRow(resolveCapabilities(in), "", "upscaler", FeatureState::Fallback,
              "MetalFX spatial, Quality (1.5x); temporal scaler not supported by 'Apple Paravirtual device'");
    expectRow(resolveCapabilities(in), "", "TAA", FeatureState::On, taa); // it scales the output of TAA
    expectRow(resolveCapabilities(in), "", "screen percentage", FeatureState::Off,
              "ignored: the render size is that of the upscaler MetalFX");
    support(true, true);
    expectRow(resolveCapabilities(in), "", "upscaler", FeatureState::On, "MetalFX temporal, Quality (1.5x)");
    expectRow(resolveCapabilities(in), "", "TAA", FeatureState::On, "done by the upscaler: MetalFX");
    support(false, false);
    expectRow(resolveCapabilities(in), "", "upscaler", FeatureState::Off,
              "MTLFXSpatialScalerDescriptor supportsDevice is false on 'Apple Paravirtual device'");
}

TEST_CASE("the rows that an upscaler changes") {
    namespace up = eng::upscale;
    up::StatusSet set;
    set[size_t(up::Kind::Fsr1)] = {.available = true, .reason = "", .provider = up::kFsr1Provider};
    set[size_t(up::Kind::Dlss)] = {.available = true, .reason = "", .provider = "DLSS 310"};
    set[size_t(up::Kind::Xess)].reason = "built without the Intel XeSS SDK";
    ResolveInput in{caps().t2};
    in.upscalers = &set;
    CVarScope s;
    s.set("r.ScreenPercentage", "50");
    s.set("r.Upscaler.Quality", "Performance");
    s.set("r.Upscaler.Mode", "DLSS");
    expectRow(resolveCapabilities(in), "", "upscaler", FeatureState::On, "DLSS 310, Performance (2.0x)");
    expectRow(resolveCapabilities(in), "", "TAA", FeatureState::On, "done by the upscaler: DLSS");
    expectRow(resolveCapabilities(in), "", "screen percentage", FeatureState::Off, "ignored: the render size is that of the upscaler DLSS");
    s.set("r.TAA.Enable", "0"); // the upscaler does not need it
    expectRow(resolveCapabilities(in), "", "TAA", FeatureState::On, "done by the upscaler: DLSS");
    s.set("r.Upscaler.Mode", "FSR1");
    expectRow(resolveCapabilities(in), "", "TAA", FeatureState::Off, "r.TAA.Enable = 0");
    expectRow(resolveCapabilities(in), "", "screen percentage", FeatureState::Off, "ignored: the render size is that of the upscaler FSR1");
    s.set("r.Upscaler.Quality", "Native");
    expectRow(resolveCapabilities(in), "", "upscaler", FeatureState::Off, "FSR1 does not anti-alias: nothing to do at 1.0x");
    s.set("r.Upscaler.Mode", "XeSS"); // off: as None
    expectRow(resolveCapabilities(in), "", "screen percentage", FeatureState::On, "Catmull-Rom");
    s.set("r.Upscaler.Mode", "Auto");
    expectRow(resolveCapabilities(in), "", "upscaler", FeatureState::On, "DLSS 310, Native (1.0x)");
    s.set("r.ReferenceMode", "1");
    s.set("r.Upscaler.Mode", "None"); // what reference mode sets
    expectRow(resolveCapabilities(in), "", "upscaler", FeatureState::Off, "reference mode: rendered at 100 %");
}

TEST_CASE("deformation rows keep the F4 texts: 100-joint plan CPU, 24-joint plan uniform array, T2 storage buffer") {
    const AssetUsage u = fullUsage();
    {
        const std::vector<FeatureStatus> rows = resolve(caps().t0, &u, {skinPlan(100, 0)});
        expectRow(rows, "T0", "skinning", FeatureState::Fallback,
                  "CPU skinning: mesh 0 primitive 0 (skin 0, 100 joints): 100 joints > r.Skin.T0MaxJoints 64");
        // No morph plan: the morph row is not used by this scene (the device entry).
        const FeatureStatus* m = row(rows, "morph targets");
        REQUIRE(m != nullptr);
        CHECK_FALSE(m->used);
    }
    expectRow(resolve(caps().t0, &u, {skinPlan(24, 0)}), "T0", "skinning", FeatureState::Fallback,
              "uniform array (<= 64 joints)");
    // The first CPU primitive names the detail (F4: first wins).
    expectRow(resolve(caps().t0, &u, {skinPlan(24, 0), skinPlan(100, 0), skinPlan(120, 0)}), "T0", "skinning",
              FeatureState::Fallback,
              "CPU skinning: mesh 0 primitive 0 (skin 0, 100 joints): 100 joints > r.Skin.T0MaxJoints 64");
    expectRow(resolve(caps().t2, &u, {skinPlan(100, 2)}), "T2", "skinning", FeatureState::On, "storage buffer");
    expectRow(resolve(caps().t0, &u, {morphPlan(12, 0)}), "T0", "morph targets", FeatureState::Fallback,
              "CPU morph: mesh 1 primitive 0 (12 targets): 12 targets > r.Morph.T0MaxTargets 8");
    {
        CVarScope s;
        s.set("r.Skin.T0MaxJoints", "16");
        expectRow(resolve(caps().t0, &u, {skinPlan(12, 0, 16)}), "T0", "skinning", FeatureState::Fallback,
                  "uniform array (<= 16 joints)");
    }
    {
        // r.Deform.ForceCpu: the plans say Cpu with that reason (ModelRenderer sets them); the device table names it.
        CVarScope s;
        s.set("r.Deform.ForceCpu", "1");
        DeformPlan p = skinPlan(24, 2);
        p.skin = DeformPath::Cpu;
        p.reason = "r.Deform.ForceCpu";
        expectRow(resolve(caps().t2, &u, {p}), "T2", "skinning", FeatureState::Fallback,
                  "CPU skinning: mesh 0 primitive 0 (skin 0, 24 joints): r.Deform.ForceCpu");
        expectRow(resolve(caps().t2, nullptr), "T2", "skinning", FeatureState::Fallback,
                  "CPU skinning: r.Deform.ForceCpu");
        expectRow(resolve(caps().t2, nullptr), "T2", "morph targets", FeatureState::Fallback, "CPU morph: r.Deform.ForceCpu");
    }
}

TEST_CASE("KHR_texture_basisu: T0 / WARP BC1-BC5, T1 / T2 BC7, no compressed format = Fallback RGBA8") {
    expectRow(resolveFull(caps().t0), "T0", "KHR_texture_basisu", FeatureState::On, "BC1-BC5");
    expectRow(resolveFull(caps().warp), "WARP", "KHR_texture_basisu", FeatureState::On, "BC1-BC5");
    expectRow(resolveFull(caps().t1), "T1", "KHR_texture_basisu", FeatureState::On, "BC7");
    expectRow(resolveFull(caps().t2), "T2", "KHR_texture_basisu", FeatureState::On, "BC7");
    expectRow(resolveFull(caps().t1NoCompression), "T1 no BC", "KHR_texture_basisu", FeatureState::Fallback,
              "RGBA8: no compressed format");
}

TEST_CASE("a used later-phase extension is Off \"renders from F<n>\"; no pointer Off row (plan F6 Task 9)") {
    AssetUsage u;
    u.extensionsUsed = {"KHR_materials_transmission", "KHR_animation_pointer", "ENG_test_later_phase", "EXT_unknown_thing"};
    u.pointer = true;
    const std::vector<FeatureStatus> rows = resolve(caps().t1, &u);
    // Plan F6 Task 4: a material extension has its table row (Off until its task renders it), not a dynamic row.
    // Plan F6 Task 7: KHR_materials_transmission renders (the transmission pass).
    expectRow(rows, "T1", "KHR_materials_transmission", FeatureState::On,
              "transmission pass: 1024\u00b2, mips, environment + opaque + blend");
    CHECK(std::count_if(rows.begin(), rows.end(),
                        [](const FeatureStatus& f) { return f.feature == "KHR_materials_transmission"; }) == 1);
    expectRow(rows, "T1", "ENG_test_later_phase", FeatureState::Off, "renders from F99");
    // Plan F6 Task 9: resolvePointer has no Off rule, so AssetUsage has no pointer Off extensions and the resolver writes
    // no "KHR_animation_pointer: <extension>" row.
    CHECK(std::none_of(rows.begin(), rows.end(),
                       [](const FeatureStatus& f) { return f.feature.starts_with("KHR_animation_pointer: "); }));
    CHECK(row(rows, "EXT_unknown_thing") == nullptr); // unknown extensions: the loader warns, no resolver row
    const FeatureStatus* p = row(rows, "KHR_animation_pointer");
    REQUIRE(p != nullptr);
    CHECK_FALSE(p->used); // nothing it animates (F4 Task 5: no "KHR_animation_pointer" feature then)
    CHECK(row(rows, "KHR_materials_transmission")->used);
}

TEST_CASE("plan F16 Task 6: the interactivity rows are Off with the reason why the asset's graph cannot run") {
    AssetUsage u;
    u.extensionsUsed = {"KHR_interactivity", "KHR_node_hoverability"};
    for (const char* why : {"invalid graph: nodes[0]: no such declaration", "the asset has no behaviour graph"}) {
        u.graphOff = why;
        const std::vector<FeatureStatus> rows = resolve(caps().t1, &u);
        for (const char* id : {"KHR_interactivity", "KHR_node_hoverability", "KHR_node_selectability"}) {
            expectRow(rows, "T1", id, FeatureState::Off, why);
        }
        CHECK(row(rows, "KHR_interactivity")->used);
        CHECK_FALSE(row(rows, "KHR_node_selectability")->used);
    }
    CVarScope s;
    s.set("r.Interactivity.Enable", "0");
    for (const AssetUsage* usage : {static_cast<const AssetUsage*>(&u), static_cast<const AssetUsage*>(nullptr)}) {
        expectRow(resolve(caps().t1, usage), "T1", "KHR_interactivity", FeatureState::Off, "r.Interactivity.Enable = 0");
    }
}

TEST_CASE("device table (usage null): every row used = false, no dynamic rows") {
    for (const eng::rhi::DeviceCaps* c : {&caps().t0, &caps().t1, &caps().t2, &caps().warp}) {
        const std::vector<FeatureStatus> rows = resolve(*c, nullptr);
        // Plan F6 Task 2: + KHR_texture_transform; Task 3: + 5 extension rows; Task 4: "transmission" replaced by one
        // row per material extension (+ 11). Plan F6b Task 3: + KHR_gaussian_splatting. Plan F16 Task 6: + 3.
        // Plan F8 Task 9: + EXT_lights_image_based.
        CHECK(rows.size() == 47);
        for (const FeatureStatus& r : rows) {
            CAPTURE(r.feature);
            CHECK_FALSE(r.used);
            const bool tableRow = r.feature.find(':') == std::string::npos || r.feature.rfind("shadows: ", 0) == 0;
            CHECK(tableRow);
        }
        CHECK(row(rows, "skinning")->detail == (c->tier == 0 ? "uniform array (<= 64 joints)" : "storage buffer"));
        CHECK(row(rows, "KHR_animation_pointer")->detail == "node, material, light, camera properties");
    }
}

TEST_CASE("plan F6b Task 3: KHR_gaussian_splatting: sort path, budget, SH degree, r.Splat.Enable = 0") {
    const AssetUsage u = fullUsage();
    const auto splats = [&](const eng::rhi::DeviceCaps& c, uint64_t count, int degree) {
        ResolveInput in{c, &u};
        in.splatCount = count;
        in.splatDegree = degree;
        return resolveCapabilities(in);
    };
    for (const eng::rhi::DeviceCaps* c : {&caps().t1, &caps().t2}) {
        expectRow(splats(*c, 10000, 3), "T1 / T2", "KHR_gaussian_splatting", FeatureState::On,
                  "GPU sort, 10000 splats, SH degree 3, visible through transmission");
        CVarScope s;
        s.set("r.Splat.SHDegree", "1"); // the evaluated degree: the lower of cvar and file
        expectRow(splats(*c, 10000, 3), "T1 / T2", "KHR_gaussian_splatting", FeatureState::On,
                  "GPU sort, 10000 splats, SH degree 1, visible through transmission");
        s.set("r.Transmission.Splats", "0"); // plan F8 Task 11
        expectRow(splats(*c, 10000, 0), "T1 / T2", "KHR_gaussian_splatting", FeatureState::On,
                  "GPU sort, 10000 splats, SH degree 0, not visible through transmission");
        s.set("r.Splat.MaxSplats", "4000");
        expectRow(splats(*c, 10000, 3), "T1 / T2", "KHR_gaussian_splatting", FeatureState::Fallback,
                  "4000 of 10000 splats (r.Splat.MaxSplats)");
        s.set("r.Splat.Enable", "0");
        expectRow(splats(*c, 10000, 3), "T1 / T2", "KHR_gaussian_splatting", FeatureState::Off,
                  "r.Splat.Enable = 0: point cloud");
    }
    expectRow(splats(caps().t0, 10000, 3), "T0", "KHR_gaussian_splatting", FeatureState::Fallback,
              "CPU sort, 10000 of 10000 splats");
    expectRow(splats(caps().t0, 100000, 3), "T0", "KHR_gaussian_splatting", FeatureState::Fallback,
              "CPU sort, 65536 of 100000 splats");
    CVarScope s;
    s.set("r.Splat.MaxSplats", "4000"); // the smaller of the two budgets
    expectRow(splats(caps().t0, 100000, 3), "T0", "KHR_gaussian_splatting", FeatureState::Fallback,
              "CPU sort, 4000 of 100000 splats");
}

TEST_CASE("plan F8 Task 7: hardware instancing row: r.Instancing.Enable = 0; T0 keeps its own reason") {
    CVarScope s;
    s.set("r.Instancing.Enable", "0");
    for (const eng::rhi::DeviceCaps* c : {&caps().t1, &caps().t2}) {
        expectRow(resolveFull(*c), "any", "EXT_mesh_gpu_instancing", FeatureState::Fallback,
                  "per-instance draws: r.Instancing.Enable = 0");
    }
    expectRow(resolveFull(caps().t0), "T0", "EXT_mesh_gpu_instancing", FeatureState::Fallback,
              "per-instance draws: no vertex storage buffers");
}

TEST_CASE("Review Focus 4 property test: 6 caps x every value of each switching cvar x 8 usages") {
    const eng::rhi::DeviceCaps* all[] = {&caps().t0, &caps().t1, &caps().t2, &caps().warp, &caps().t1NoCompression,
                                         &caps().vulkan11};
    std::vector<AssetUsage> usages(8);
    usages[1] = fullUsage();
    usages[2].skins = true;
    usages[3].morphs = true;
    usages[4].directionalLights = 2;
    usages[4].extensionsUsed = {"KHR_lights_punctual"};
    usages[5].ktx2 = true;
    usages[5].extensionsUsed = {"KHR_texture_basisu"};
    usages[6].extensionsUsed = {"KHR_materials_clearcoat", "KHR_materials_sheen", "KHR_texture_transform",
                                "EXT_mesh_gpu_instancing", "KHR_gaussian_splatting"};
    usages[7].pointer = true;
    usages[7].pointerKinds = {"camera"};
    usages[7].spotLights = usages[7].pointLights = 3;
    // Values per switching cvar: every value of a bool / value-set string, and min, default, max (+ one inside) of a
    // numeric range.
    const std::map<std::string, std::vector<std::string>> values = {
        {"r.Deform.ForceCpu", {"0", "1"}},
        {"r.Lighting.Punctual", {"0", "1"}},
        {"r.Lighting.Clustered", {"0", "1"}},
        {"r.Lighting.Specular", {"0", "1"}},
        {"r.IBL.DiffuseMode", {"IrradianceMap", "SH"}},
        {"r.IBL.AssetLight", {"0", "1"}},
        {"r.AO.Mode", {"Material", "SSAO"}},
        {"r.Shadow.Enable", {"0", "1"}},
        {"r.Shadow.PointLights", {"0", "1"}},
        {"r.Shadow.Filter", {"Hard", "PCF", "PCSS"}},
        {"r.Transmission.Quality", {"0", "1", "2", "3"}},
        {"r.Transmission.Splats", {"0", "1"}},
        {"r.TAA.Enable", {"0", "1"}},
        {"r.Bloom.Quality", {"0", "1", "2", "3"}},
        {"r.ScreenPercentage", {"25", "100", "150", "200"}},
        {"r.Upscaler.Mode", {"None", "FSR1", "FSR", "DLSS", "XeSS", "MetalFX", "Auto"}},
        {"r.Texture.MaxAnisotropy", {"1", "8", "16"}},
        {"r.ReferenceMode", {"0", "1"}},
        {"r.ReferenceMode.Punctual", {"0", "1"}},
        {"r.Lighting.MaxLights", {"0", "1", "8", "64", "1024"}},
        {"r.Shadow.CascadeCount", {"1", "4"}},
        {"r.Shadow.MapResolution", {"16", "16384"}},
        {"r.Skin.T0MaxJoints", {"0", "64"}},
        {"r.Morph.T0MaxTargets", {"0", "8"}},
        {"r.IBL.Environment", {"builtin", "Cannon_Exterior"}},
        {"r.Splat.Enable", {"0", "1"}}, // plan F6b Task 3
        {"r.Splat.ForceCpu", {"0", "1"}},
        {"r.Material.Unlit", {"0", "1"}}, // plan F6 Task 3
        {"r.Material.EmissiveStrength", {"0", "1"}},
        {"r.Material.Ior", {"0", "1"}},
        {"r.Material.Clearcoat", {"0", "1"}}, // plan F6 Task 4
        {"r.Material.Sheen", {"0", "1"}},
        {"r.Material.Specular", {"0", "1"}},
        {"r.Material.Iridescence", {"0", "1"}},
        {"r.Material.Anisotropy", {"0", "1"}},
        {"r.Material.Retroreflection", {"0", "1"}},
        {"r.Material.Volume", {"0", "1"}},
        {"r.Material.Dispersion", {"0", "1"}},
        {"r.Material.DiffuseTransmission", {"0", "1"}},
        {"r.Transmission.Enable", {"0", "1"}},
        {"r.Interactivity.Enable", {"0", "1"}}, // plan F16 Task 6
        {"r.Instancing.Enable", {"0", "1"}},    // plan F8 Task 7
    };
    // Every switching cvar of the table is stepped.
    for (std::string_view c : eng::renderer::capabilitySwitchCVars()) {
        CAPTURE(std::string(c));
        CHECK(values.count(std::string(c)) == 1);
    }
    const std::vector<FeatureStatus> device = resolve(caps().t2, nullptr);
    size_t checked = 0;
    for (const auto& [cvar, vals] : values) {
        for (const std::string& v : vals) {
            CVarScope s;
            s.set(cvar, v);
            for (const eng::rhi::DeviceCaps* c : all) {
                for (size_t ui = 0; ui < usages.size(); ++ui) {
                    const AssetUsage& u = usages[ui];
                    std::vector<DeformPlan> plans;
                    if (u.skins) {
                        plans.push_back(skinPlan(ui == 1 ? 100 : 24, c->tier));
                    }
                    if (u.morphs) {
                        plans.push_back(morphPlan(ui == 3 ? 12 : 2, c->tier));
                    }
                    const std::vector<FeatureStatus> rows = resolve(*c, ui == 0 ? nullptr : &u, plans);
                    std::set<std::string> ids;
                    for (const FeatureStatus& r : rows) {
                        CAPTURE(cvar);
                        CAPTURE(v);
                        CAPTURE(ui);
                        CAPTURE(r.feature);
                        if (r.state != FeatureState::On) {
                            CHECK_FALSE(r.detail.empty());
                        }
                        CHECK(ids.insert(r.feature).second);
                        ++checked;
                    }
                    for (const FeatureStatus& d : device) { // the table rows are always there
                        CHECK(ids.count(d.feature) == 1);
                    }
                }
            }
        }
    }
    CHECK(checked > 10000);
}

// Plan F10 Task 13 (section 1.3): a GLES 3.2 device with the smallest values of the specification. It is a tier 1 device
// without storage buffers in the vertex stage and with 4 of them in a compute shader.
TEST_CASE("capability rows of a minimum GLES 3.2 device") {
    const eng::rhi::DeviceCaps c = loadCaps("gles32-minimum.json");
    REQUIRE(c.tier == 1);
    const std::vector<FeatureStatus> t = resolve(c, nullptr);
    expectRow(t, "device", "skinning", FeatureState::Fallback, "CPU skinning: no vertex storage buffers");
    expectRow(t, "device", "morph targets", FeatureState::Fallback, "CPU morph: no vertex storage buffers");
    expectRow(t, "device", "EXT_mesh_gpu_instancing", FeatureState::Fallback,
              "per-instance draws: no vertex storage buffers");
    expectRow(t, "device", "KHR_gaussian_splatting", FeatureState::Fallback,
              "CPU sort: 4 storage buffers per compute stage, 7 needed");
    // 4 storage buffers in the fragment stage are enough for the 3 of the clustered lights.
    expectRow(t, "device", "clustered lighting", FeatureState::On, "16 x 9 x 24 clusters, <= 1024 lights");
    // A scene: the CPU sort has the budget of the CPU sort on T0.
    const AssetUsage u = fullUsage();
    ResolveInput in{c, &u, {}};
    in.splatCount = 100000;
    expectRow(resolveCapabilities(in), "scene", "KHR_gaussian_splatting", FeatureState::Fallback,
              "CPU sort: 4 storage buffers per compute stage, 7 needed; 65536 of 100000 splats");
    // The cvars still win over the missing limits.
    CVarScope s;
    s.set("r.Splat.Enable", "0");
    s.set("r.Lighting.Clustered", "0");
    const std::vector<FeatureStatus> off = resolve(c, nullptr);
    expectRow(off, "cvars", "KHR_gaussian_splatting", FeatureState::Off, "r.Splat.Enable = 0: point cloud");
    expectRow(off, "cvars", "clustered lighting", FeatureState::Off, "r.Lighting.Clustered = 0");
}

TEST_CASE("plan F10 Task 13: the splat sort and the clustered lights ask for their storage buffers") {
    struct Case {
        const char* name;
        void (*edit)(eng::rhi::DeviceCaps&);
        FeatureState state;
        const char* detail;
    };
    const Case splats[] = {
        {"all", [](eng::rhi::DeviceCaps&) {}, FeatureState::On, "GPU sort"},
        {"7", [](eng::rhi::DeviceCaps& c) { c.maxStorageBuffers.compute = 7; }, FeatureState::On, "GPU sort"},
        {"6", [](eng::rhi::DeviceCaps& c) { c.maxStorageBuffers.compute = 6; }, FeatureState::Fallback,
         "CPU sort: 6 storage buffers per compute stage, 7 needed"},
        {"no compute", [](eng::rhi::DeviceCaps& c) { c.computeShaders = false; }, FeatureState::Fallback,
         "CPU sort: no compute shaders"},
        {"no vertex storage", [](eng::rhi::DeviceCaps& c) { c.vertexStorageBuffers = false; }, FeatureState::Fallback,
         "CPU sort: no vertex storage buffers"}};
    for (const Case& e : splats) {
        eng::rhi::DeviceCaps c = caps().t1;
        e.edit(c);
        expectRow(resolve(c, nullptr), e.name, "KHR_gaussian_splatting", e.state, e.detail);
    }
    eng::rhi::DeviceCaps c = caps().t1;
    c.maxStorageBuffers.fragment = 3;
    expectRow(resolve(c, nullptr), "3", "clustered lighting", FeatureState::On, "16 x 9 x 24 clusters, <= 1024 lights");
    c.maxStorageBuffers.fragment = 2;
    const std::vector<FeatureStatus> two = resolve(c, nullptr);
    expectRow(two, "2", "clustered lighting", FeatureState::Fallback,
              "forward, 64 lights: 2 storage buffers per fragment stage, 3 needed");
    expectRow(two, "2", "KHR_lights_punctual", FeatureState::On, "forward, <= 64 lights per object (r.Lighting.MaxLights)");
}

TEST_CASE("plan F10 Task 13: an OpenGL ES 3.2 driver with 2 storage buffers in the fragment stage: tier 0, and the row has the count") {
    eng::rhi::DeviceCaps c = loadCaps("gles32-minimum.json"); // as GlesDevice reports it
    c.tier = 0;
    c.computeShaders = c.storageBuffers = false;
    c.maxBindingsPerStage.storage = 0;
    c.maxStorageBuffers.fragment = 2;
    const std::vector<FeatureStatus> two = resolve(c, nullptr);
    expectRow(two, "2", "clustered lighting", FeatureState::Fallback,
              "forward, 8 lights: 2 storage buffers per fragment stage, 3 needed");
    expectRow(two, "2", "KHR_lights_punctual", FeatureState::On, "forward, <= 8 lights per object (r.Lighting.MaxLights)");
    expectRow(two, "2", "KHR_gaussian_splatting", FeatureState::Fallback, "CPU sort");
    c.maxStorageBuffers.fragment = 0;
    expectRow(resolve(c, nullptr), "0", "clustered lighting", FeatureState::Fallback,
              "forward, 8 lights: 0 storage buffers per fragment stage, 3 needed");
    c.maxStorageBuffers = {}; // OpenGL ES 3.0
    expectRow(resolve(c, nullptr), "3.0", "clustered lighting", FeatureState::Fallback, "forward, 8 lights: no storage buffers");
    expectRow(resolve(caps().t0, nullptr), "d3d11", "clustered lighting", FeatureState::Fallback,
              "forward, 8 lights: no storage buffers");
}

// The wgsl and GLSL ES builds of a LAYER1 / TRANS1 key have 8 units for the textures of a material (MaterialSlots.h).
TEST_CASE("plan F10 Task 14: LAYER and TRANS are ON where the slots are packed; a material with 9 textures drops a group, with the count") {
    using enum eng::renderer::ExtBit;
    AssetUsage u;
    u.extensionsUsed = {"KHR_materials_clearcoat", "KHR_materials_transmission", "KHR_materials_volume"};
    u.materialExtensions = {kExtClearcoat, kExtTransmission | kExtVolume | kExtDiffuseTransmission | kExtClearcoat};
    const auto textures = [](std::initializer_list<uint32_t> list) {
        eng::renderer::MaterialSlots s = eng::renderer::emptySlots();
        for (const uint32_t i : list) {
            s[i].texture.id = i + 1;
            s[i].sampler.id = 1;
            s[i].present = true;
        }
        return s;
    };
    for (const eng::rhi::Backend b : {eng::rhi::Backend::WebGPU, eng::rhi::Backend::GLES}) {
        eng::rhi::DeviceCaps c = caps().t1;
        c.backend = b;
        u.materialTextures = {};
        for (const AssetUsage* usage : {static_cast<const AssetUsage*>(nullptr), static_cast<const AssetUsage*>(&u)}) {
            const std::vector<FeatureStatus> t = resolve(c, usage);
            expectRow(t, "packed", "KHR_materials_clearcoat", FeatureState::On, "shader-only (LAYER group)");
            expectRow(t, "packed", "KHR_materials_transmission", FeatureState::On,
                      "transmission pass: 1024\u00b2, mips, environment + opaque + blend");
            expectRow(t, "packed", "KHR_materials_volume", FeatureState::On, "shader-only (TRANS group)");
        }
        // The first material has 8 textures, the second 9: five base slots and the four of TRANS.
        u.materialTextures = {textures({0, 1, 2, 3, 4, 5, 6, 7}), textures({0, 1, 2, 3, 4, 15, 16, 17, 18})};
        const char* nine = "base PBR: TRANS dropped (9 distinct textures > 8 units)";
        const std::vector<FeatureStatus> t = resolve(c, &u);
        expectRow(t, "nine", "KHR_materials_clearcoat", FeatureState::On, "shader-only (LAYER group)");
        expectRow(t, "nine", "KHR_materials_transmission", FeatureState::Fallback, nine);
        expectRow(t, "nine", "KHR_materials_volume", FeatureState::Fallback, nine);
        // A switched off extension needs no texture.
        {
            CVarScope sc;
            sc.set("r.Material.DiffuseTransmission", "0");
            expectRow(resolve(c, &u), "seven", "KHR_materials_volume", FeatureState::On, "shader-only (TRANS group)");
        }
        // The text is that of the material with the most textures.
        u.materialExtensions.push_back(kExtClearcoat | kExtSheen);
        u.materialTextures.push_back(textures({0, 1, 2, 3, 4, 5, 6, 7, 8, 9}));
        expectRow(resolve(c, &u), "ten", "KHR_materials_clearcoat", FeatureState::Fallback,
                  "base PBR: LAYER dropped (10 distinct textures > 8 units)");
        u.materialExtensions.pop_back();
    }
}

TEST_CASE("IBL without filterable 32-bit float uses 16-bit") {
    using eng::renderer::ibl::iblFormat;
    using eng::rhi::Format;
    CHECK((iblFormat(caps().d3d12) == Format::RGBA32_FLOAT));
    CHECK((iblFormat(caps().t0) == Format::RGBA32_FLOAT));
    CHECK((iblFormat(loadCaps("gles32-minimum.json")) == Format::RGBA16_FLOAT));
    for (const bool filter : {false, true}) { // filterable alone is not enough: the GPU path renders into it
        eng::rhi::DeviceCaps c = caps().d3d12;
        for (auto& [format, f] : c.formatSupport) {
            if (format == Format::RGBA32_FLOAT) {
                f.filter = filter;
                f.render = !filter;
            }
        }
        CHECK((iblFormat(c) == Format::RGBA16_FLOAT));
    }
}

} // TEST_SUITE
