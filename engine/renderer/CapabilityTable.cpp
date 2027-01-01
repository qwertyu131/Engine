// Capability table (plan F5 Task 3): the executable form of the spec 6.2 table (one row per kRows entry, its id first on
// the line). See Capabilities.h for the evaluation order.
#include "Capabilities.h"
#include "DeviceLimits.h"
#include "GpuModel.h"

#include "Lights.h"
#include "Permutation.h"
#include "PostChain.h"
#include "RenderSettings.h"
#include "TextureUpload.h"
#include "Splats.h"
#include "Transmission.h"
#include "UpscalePass.h"
#include "asset/Extensions.h"

#include <algorithm>
#include <format>

namespace eng::renderer {

namespace {

using S = FeatureState;

// What the tier entry needs from the device; without it the row takes its `missing` entry.
enum class CapsReq : uint8_t {
    None,
    VertexStorageBuffers, // skin joints / morph deltas in vertex-stage storage buffers (T1 / T2 path)
    DepthD32,             // the D32_FLOAT shadow atlas
    SplatCompute,         // plan F10 Task 13: DeviceLimits.h lacksSplatCompute
    ClusterStorage,       // plan F10 Task 13: DeviceLimits.h lacksClusterStorage
};

// Which asset use makes the row `used` (a null usage: the device table, never used).
enum class Use : uint8_t {
    Always,       // every glTF scene goes through it
    AlphaModes,   // a MASK or BLEND material
    SkinPlans,    // a skinned primitive in the scene (ResolveInput::deformPlans)
    MorphPlans,   // a morphed primitive in the scene
    PointerKinds, // a KHR_animation_pointer channel the renderer animates
    AnyLight,     // a KHR_lights_punctual light of any type
    Directional,
    Spot,
    Point,
    Extension, // CapabilityRow::extension in extensionsUsed
};

// Computed detail (and, for the shadow / light rows, the reference-mode and r.Shadow.Enable checks).
enum class Detail : uint8_t {
    None,
    Skin,              // F4 texts: "CPU skinning: <where>: <reason>", "uniform array (<= N joints)", "storage buffer"
    Morph,             // "CPU morph: ...", "vertex attributes (<= N position-only targets)", "storage buffer"
    Pointer,           // "<kinds> properties"
    Lights,            // reference mode / r.Lighting.Punctual / r.Lighting.MaxLights, "forward, <= N lights per object" or clustered
    Ibl,               // r.IBL.Environment = builtin: the CPU gradient
    ShadowDirectional, // "<n> cascades, <res> px tiles, <filter>, <distance> m"
    ShadowSpot,        // "<res> px tile, <filter>"
    ShadowPoint,       // "6 x <res> px cube tiles, <filter>"
    ShadowFilter,      // Hard | PCF (3 x 3) | Fallback PCF for PCSS
    Basisu,            // the KTX2 transcode target (TextureUpload.cpp transcodeSupport, Ktx2.cpp order)
    Anisotropy,        // plan F6 Task 2: "<n>x, LINEAR mag + MIPMAP_LINEAR min" or the reason it is off
    MaterialExt,       // plan F6 Task 4: the binding-budget group drop, then "renders from F6, Task <n>" (kMaterialExt)
    Transmission,      // plan F6 Task 7: the group drop, then the transmission pass of r.Transmission.Quality / tier
    TransmissionFollow, // plan F6 Task 7: volume / dispersion follow the transmission row ("needs ..." without it)
    Variants,          // plan F6 Task 8: "<n> variants, active <name|default>"
    Splats,            // plan F6b Task 3: the sort path, the budget and the SH degree
    Graph,             // plan F16 Task 6: Off with AssetUsage::graphOff
    ScreenPercentage,  // plan F8 Task 3: the filter to the output size; Off while an upscaler is active (plan F9 Task 8)
    Upscaler,          // plan F9 Task 8: the provider and the quality, or the reason of upscale::choose()
    Taa,               // plan F9 Task 8: a temporal upscaler does it
    Clustered,         // plan F10 Task 13: the forward fallback and its reason
    AmbientOcclusion,  // plan F8 Task 10: SSAO on T1 / T2
    AssetLight,        // plan F8 Task 9: Off without a light the scene can use
};

struct Cell {
    S state;
    std::string_view detail;
};

// A cvar value that overrides the tier entry (e.g. r.Lighting.Clustered = 0 -> Off). An empty text means
// "<cvar> = <value>".
struct When {
    std::string_view value;
    S state;
    std::string_view text;
};

struct CapabilityRow {
    std::string_view id;
    Cell tier[3];       // T0, T1, T2
    CapsReq caps;       // what the T1 / T2 entry needs
    Cell missing;       // the entry without it
    std::string_view cvar; // the switching cvar ("" = none)
    When when;          // its overriding value (value "" = none)
    Use use;
    std::string_view extension; // Use::Extension
    Detail detail;
};

constexpr Cell kPbr{S::On, "metallic-roughness, normal, occlusion, emissive"};
constexpr Cell kAlpha{S::On, "MASK alpha test, BLEND sorted back to front"};
constexpr Cell kStorage{S::On, "storage buffer"};
constexpr Cell kComputed{S::On, ""};
constexpr Cell kComputedFallback{S::Fallback, ""};
constexpr Cell kDecode{S::On, "CPU decode"};
constexpr Cell kClustered{S::On, "16 x 9 x 24 clusters, <= 1024 lights"}; // plan F8 Task 8
constexpr Cell kForward{S::Fallback, ""}; // Detail::Clustered
constexpr Cell kSpecular{S::On, "GGX specular lobe"};
constexpr Cell kIrradiance{S::On, "irradiance map"};
constexpr Cell kOcclusion{S::On, "glTF occlusion texture"};
constexpr Cell kLayer{S::On, "shader-only (LAYER group)"}; // plan F6 Task 4
constexpr Cell kTrans{S::On, "shader-only (TRANS group)"};
constexpr Cell kTransmissionPass{S::On, "transmission pass (TRANS group)"}; // Detail::Transmission (plan F6 Task 7)
constexpr Cell kVariants{S::On, "material variants (key rebuild per selection)"};
constexpr Cell kUvTransform{S::On, "shader-only UV matrix (base texture slots; extension slots with their extension)"};
constexpr Cell kUnlit{S::On, "shader-only (UNLIT key)"};          // plan F6 Task 3
constexpr Cell kUniform{S::On, "shader-only (uniform)"};            // plan F6 Task 3: a base-key uniform
constexpr Cell kVisibility{S::On, "per-frame: hidden subtrees skip draws, shadow casters and lights"};
constexpr Cell kInstancing{S::On, "instanced draws (storage buffer)"}; // plan F8 Task 7
constexpr Cell kNoInstancing{S::Fallback, "per-instance draws: no vertex storage buffers"};
constexpr Cell kSplatCpu{S::Fallback, "CPU sort"}; // Detail::Splats (plan F6b Task 3)
constexpr Cell kSplatGpu{S::On, "GPU sort"};       // plan F6b Task 4
constexpr Cell kGraph{S::On, "behaviour graph"}; // plan F16 Task 6
constexpr Cell kHover{S::On, "hover events of the behaviour graph"};
constexpr Cell kSelect{S::On, "select events of the behaviour graph"};
constexpr Cell kTaa{S::On, "jitter, motion vectors, reactive mask"}; // plan F8 Task 5
constexpr Cell kFxaa{S::Fallback, "FXAA: T0 budget, no motion vector pass"};
constexpr Cell kBloom{S::On, "r.Bloom.Quality: 3, 5 or 6 levels"}; // plan F8 Task 6
constexpr Cell kBloomT0{S::On, "quality 1: T0 budget"};
constexpr Cell kAssetLight{S::On, "the scene's light: specular cube, 9 irradiance coefficients"}; // plan F8 Task 9
constexpr Cell kNoDepth{S::Off, "no D32_FLOAT depth attachment"};
constexpr When kNone{"", S::On, ""};

// clang-format off
constexpr CapabilityRow kRows[] = {
    {"core PBR", {kPbr, kPbr, kPbr}, CapsReq::None, kPbr, "", kNone, Use::Always, "", Detail::None},
    {"alpha mask / blend", {kAlpha, kAlpha, kAlpha}, CapsReq::None, kAlpha, "", kNone, Use::AlphaModes, "", Detail::None},
    {"skinning", {kComputedFallback, kStorage, kStorage}, CapsReq::VertexStorageBuffers, kComputedFallback,
        "r.Deform.ForceCpu", kNone, Use::SkinPlans, "", Detail::Skin},
    {"morph targets", {kComputedFallback, kStorage, kStorage}, CapsReq::VertexStorageBuffers, kComputedFallback,
        "r.Deform.ForceCpu", kNone, Use::MorphPlans, "", Detail::Morph},
    {"KHR_animation_pointer", {kComputed, kComputed, kComputed}, CapsReq::None, kComputed, "", kNone, Use::PointerKinds,
        "", Detail::Pointer},
    {"KHR_lights_punctual", {kComputed, kComputed, kComputed}, CapsReq::None, kComputed, "r.Lighting.Punctual", kNone,
        Use::AnyLight, "", Detail::Lights},
    {"clustered lighting", {kForward, kClustered, kClustered}, CapsReq::ClusterStorage, kForward, "r.Lighting.Clustered",
        {"0", S::Off, ""}, Use::AnyLight, "", Detail::Clustered},
    {"punctual specular", {kSpecular, kSpecular, kSpecular}, CapsReq::None, kSpecular, "r.Lighting.Specular",
        {"0", S::Off, ""}, Use::AnyLight, "", Detail::None},
    {"IBL", {{S::On, "CPU prefilter"}, {S::On, "GPU prefilter"}, {S::On, "GPU prefilter"}}, CapsReq::None,
        {S::On, "CPU prefilter"}, "", kNone, Use::Always, "", Detail::Ibl},
    {"IBL diffuse", {kIrradiance, kIrradiance, kIrradiance}, CapsReq::None, kIrradiance, "r.IBL.DiffuseMode",
        {"SH", S::On, "spherical harmonics, 9 coefficients"}, Use::Always, "", Detail::None},
    {"EXT_lights_image_based", {kAssetLight, kAssetLight, kAssetLight}, CapsReq::None, kAssetLight, "r.IBL.AssetLight",
        {"0", S::Off, ""}, Use::Extension, "EXT_lights_image_based", Detail::AssetLight},
    {"ambient occlusion", {kOcclusion, kOcclusion, kOcclusion}, CapsReq::None, kOcclusion, "r.AO.Mode",
        {"SSAO", S::On, ""}, Use::Always, "", Detail::AmbientOcclusion},
    {"shadows: directional CSM", {kComputed, kComputed, kComputed}, CapsReq::DepthD32, kNoDepth, "r.Shadow.Enable",
        {"0", S::Off, ""}, Use::Directional, "", Detail::ShadowDirectional},
    {"shadows: spot", {kComputed, kComputed, kComputed}, CapsReq::DepthD32, kNoDepth, "r.Shadow.Enable",
        {"0", S::Off, ""}, Use::Spot, "", Detail::ShadowSpot},
    {"shadows: point", {kComputed, kComputed, kComputed}, CapsReq::DepthD32, kNoDepth, "r.Shadow.PointLights",
        {"0", S::Off, ""}, Use::Point, "", Detail::ShadowPoint},
    {"shadow filter", {kComputed, kComputed, kComputed}, CapsReq::DepthD32, kNoDepth, "r.Shadow.Filter", kNone,
        Use::AnyLight, "", Detail::ShadowFilter},
    {"KHR_texture_basisu", {kComputed, kComputed, kComputed}, CapsReq::None, kComputed, "", kNone, Use::Extension,
        "KHR_texture_basisu", Detail::Basisu},
    {"KHR_draco_mesh_compression", {kDecode, kDecode, kDecode}, CapsReq::None, kDecode, "", kNone, Use::Extension,
        "KHR_draco_mesh_compression", Detail::None},
    {"EXT_meshopt_compression", {kDecode, kDecode, kDecode}, CapsReq::None, kDecode, "", kNone, Use::Extension,
        "EXT_meshopt_compression", Detail::None},
    {"KHR_meshopt_compression", {kDecode, kDecode, kDecode}, CapsReq::None, kDecode, "", kNone, Use::Extension,
        "KHR_meshopt_compression", Detail::None},
    {"KHR_mesh_quantization", {kDecode, kDecode, kDecode}, CapsReq::None, kDecode, "", kNone, Use::Extension,
        "KHR_mesh_quantization", Detail::None},
    {"TAA", {kFxaa, kTaa, kTaa}, CapsReq::None, kFxaa, "r.TAA.Enable", {"0", S::Off, ""}, Use::Always, "", Detail::Taa},
    {"bloom", {kBloomT0, kBloom, kBloom}, CapsReq::None, kBloomT0, "r.Bloom.Quality", {"0", S::Off, ""}, Use::Always, "", Detail::None},
    {"screen percentage", {kComputed, kComputed, kComputed}, CapsReq::None, kComputed, "r.ScreenPercentage", kNone, Use::Always,
        "", Detail::ScreenPercentage},
    {"upscaler", {kComputed, kComputed, kComputed}, CapsReq::None, kComputed, "r.Upscaler.Mode", {"None", S::Off, ""}, Use::Always,
        "", Detail::Upscaler},
    {"texture anisotropy", {kComputed, kComputed, kComputed}, CapsReq::None, kComputed, "r.Texture.MaxAnisotropy", kNone,
        Use::Always, "", Detail::Anisotropy},
    {"KHR_texture_transform", {kUvTransform, kUvTransform, kUvTransform}, CapsReq::None, kUvTransform, "", kNone,
        Use::Extension, "KHR_texture_transform", Detail::None},
    // Plan F6 Task 3 (ids = the extension names, as the Task 4 per-extension rows).
    {"KHR_materials_unlit", {kUnlit, kUnlit, kUnlit}, CapsReq::None, kUnlit, "r.Material.Unlit", {"0", S::Off, ""},
        Use::Extension, "KHR_materials_unlit", Detail::None},
    {"KHR_materials_emissive_strength", {kUniform, kUniform, kUniform}, CapsReq::None, kUniform,
        "r.Material.EmissiveStrength", {"0", S::Off, ""}, Use::Extension, "KHR_materials_emissive_strength",
        Detail::None},
    {"KHR_materials_ior", {kUniform, kUniform, kUniform}, CapsReq::None, kUniform, "r.Material.Ior", {"0", S::Off, ""},
        Use::Extension, "KHR_materials_ior", Detail::None},
    {"KHR_node_visibility", {kVisibility, kVisibility, kVisibility}, CapsReq::None, kVisibility, "", kNone,
        Use::Extension, "KHR_node_visibility", Detail::None},
    {"EXT_mesh_gpu_instancing", {kNoInstancing, kInstancing, kInstancing}, CapsReq::VertexStorageBuffers, kNoInstancing,
        "r.Instancing.Enable", {"0", S::Fallback, "per-instance draws: r.Instancing.Enable = 0"},
        Use::Extension, "EXT_mesh_gpu_instancing", Detail::None},
    // Plan F6 Task 4: one row per remaining material extension (they replace the F5 "transmission" row). Each is OFF
    // "renders from F6, Task <n>" until its task renders it (kMaterialExt), which wins over its cvar's 0 (the cvar cannot
    // enable what does not render yet); a group the device cannot bind is the FALLBACK of the binding budget first.
    {"KHR_materials_clearcoat", {kLayer, kLayer, kLayer}, CapsReq::None, kLayer, "r.Material.Clearcoat",
        {"0", S::Off, ""}, Use::Extension, "KHR_materials_clearcoat", Detail::MaterialExt},
    {"KHR_materials_sheen", {kLayer, kLayer, kLayer}, CapsReq::None, kLayer, "r.Material.Sheen", {"0", S::Off, ""},
        Use::Extension, "KHR_materials_sheen", Detail::MaterialExt},
    {"KHR_materials_specular", {kLayer, kLayer, kLayer}, CapsReq::None, kLayer, "r.Material.Specular",
        {"0", S::Off, ""}, Use::Extension, "KHR_materials_specular", Detail::MaterialExt},
    {"KHR_materials_iridescence", {kLayer, kLayer, kLayer}, CapsReq::None, kLayer, "r.Material.Iridescence",
        {"0", S::Off, ""}, Use::Extension, "KHR_materials_iridescence", Detail::MaterialExt},
    {"KHR_materials_anisotropy", {kLayer, kLayer, kLayer}, CapsReq::None, kLayer, "r.Material.Anisotropy",
        {"0", S::Off, ""}, Use::Extension, "KHR_materials_anisotropy", Detail::MaterialExt},
    {"KHR_materials_retroreflection", {kLayer, kLayer, kLayer}, CapsReq::None, kLayer, "r.Material.Retroreflection",
        {"0", S::Off, ""}, Use::Extension, "KHR_materials_retroreflection", Detail::MaterialExt},
    {"KHR_materials_transmission", {kTransmissionPass, kTransmissionPass, kTransmissionPass}, CapsReq::None,
        kTransmissionPass, "r.Transmission.Enable", {"0", S::Off, ""}, Use::Extension, "KHR_materials_transmission",
        Detail::Transmission},
    {"KHR_materials_volume", {kTrans, kTrans, kTrans}, CapsReq::None, kTrans, "r.Material.Volume", {"0", S::Off, ""},
        Use::Extension, "KHR_materials_volume", Detail::TransmissionFollow},
    {"KHR_materials_dispersion", {kTrans, kTrans, kTrans}, CapsReq::None, kTrans, "r.Material.Dispersion",
        {"0", S::Off, ""}, Use::Extension, "KHR_materials_dispersion", Detail::TransmissionFollow},
    {"KHR_materials_diffuse_transmission", {kTrans, kTrans, kTrans}, CapsReq::None, kTrans,
        "r.Material.DiffuseTransmission", {"0", S::Off, ""}, Use::Extension, "KHR_materials_diffuse_transmission",
        Detail::MaterialExt},
    {"KHR_materials_variants", {kVariants, kVariants, kVariants}, CapsReq::None, kVariants, "", kNone, Use::Extension,
        "KHR_materials_variants", Detail::Variants},
    // Plan F6b Task 3.
    {"KHR_gaussian_splatting", {kSplatCpu, kSplatGpu, kSplatGpu}, CapsReq::SplatCompute, kSplatCpu, "r.Splat.Enable",
        {"0", S::Off, "r.Splat.Enable = 0: point cloud"}, Use::Extension, "KHR_gaussian_splatting", Detail::Splats},
    {"KHR_interactivity", {kGraph, kGraph, kGraph}, CapsReq::None, kGraph, "r.Interactivity.Enable", {"0", S::Off, ""},
        Use::Extension, "KHR_interactivity", Detail::Graph}, // plan F16 Task 6
    {"KHR_node_hoverability", {kHover, kHover, kHover}, CapsReq::None, kHover, "r.Interactivity.Enable", {"0", S::Off, ""},
        Use::Extension, "KHR_node_hoverability", Detail::Graph},
    {"KHR_node_selectability", {kSelect, kSelect, kSelect}, CapsReq::None, kSelect, "r.Interactivity.Enable",
        {"0", S::Off, ""}, Use::Extension, "KHR_node_selectability", Detail::Graph},
};

// Plan F6 Task 4: per Detail::MaterialExt row, its feature group and the plan F6 task that renders it (0 = rendered).
// A task flips its rows by setting `task` to 0.
enum class Group : uint8_t { None, Layer, Trans };
struct MaterialExtRow {
    std::string_view id;
    Group group;
    int task;
};
constexpr MaterialExtRow kMaterialExt[] = {
    {"KHR_materials_clearcoat", Group::Layer, 0},       {"KHR_materials_sheen", Group::Layer, 0}, // Task 5: rendered
    {"KHR_materials_specular", Group::Layer, 0},        {"KHR_materials_iridescence", Group::Layer, 0}, // Task 6
    {"KHR_materials_anisotropy", Group::Layer, 0},      {"KHR_materials_retroreflection", Group::Layer, 0},
    {"KHR_materials_transmission", Group::Trans, 0},    {"KHR_materials_volume", Group::Trans, 0}, // Task 7
    {"KHR_materials_dispersion", Group::Trans, 0},      {"KHR_materials_diffuse_transmission", Group::Trans, 0}, // Task 8
    {"KHR_materials_variants", Group::None, 0},
};
const MaterialExtRow* materialExtRow(std::string_view id) {
    for (const MaterialExtRow& r : kMaterialExt) {
        if (r.id == id) {
            return &r;
        }
    }
    return nullptr;
}

// The group-drop text of `group` for an asset (the binding budget, MaterialSlots.h fitMaterial). Plan F6 Task 4
// review: each drawn material's key (AssetUsage::materialExtensions, the r.Material.* / r.Transmission.Enable switches
// applied by materialKeyBits) is fitted as the draws fit it (GpuModel.cpp), so the row says FALLBACK exactly when some
// draw's key drops the group; the text gives the largest such key's count, or its count of distinct textures where the slots are
// packed (plan F10 Task 14). Empty: every draw keeps the group.
std::string groupDrop(Group group, const ResolveInput& in) {
    if (group == Group::None || !in.usage) {
        return {};
    }
    const MaterialSettings s = materialSettings();
    MaterialKeyBits worst; // the largest key that drops `group`
    bool dropped = false;
    MaterialFit packedDrop; // the packed material with the most textures that drops `group`
    for (size_t i = 0; i < in.usage->materialExtensions.size(); ++i) {
        const uint32_t bits = in.usage->materialExtensions[i];
        const MaterialKeyBits want = materialKeyBits(bits & ~kUsageUnlit, (bits & kUsageUnlit) != 0, s);
        const MaterialSlots& slots = i < in.usage->materialTextures.size() ? in.usage->materialTextures[i] : emptySlots();
        MaterialFit fit = fitMaterial(want, slots, bits & materialExtSwitches(s), in.caps);
        const MaterialKeyBits kept = fit.key;
        const bool drops = group == Group::Layer ? want.layer && !kept.layer : want.transmission && !kept.transmission;
        if (hasPackedSlots(in.caps)) {
            if (drops && fit.distinct > packedDrop.distinct) {
                packedDrop = std::move(fit);
            }
            continue;
        }
        if (group == Group::Layer && want.layer && !kept.layer) {
            worst.layer = dropped = true;
            worst.transmission = worst.transmission || want.transmission;
        }
        if (group == Group::Trans && want.transmission && !kept.transmission) {
            worst.transmission = dropped = true; // alone: LAYER went first
        }
    }
    if (!dropped) {
        return packedDrop.reason;
    }
    return std::format("base PBR: {} group dropped ({})", group == Group::Layer ? "LAYER" : "TRANS",
                       bindingExcess(worst, in.caps));
}
// clang-format on

// Plan F6 Task 7: the KHR_materials_transmission row past its r.Transmission.Enable = 0 entry: the TRANS group drop,
// then the transmission pass of this device tier and r.Transmission.Quality (Transmission.h transmissionSettings;
// reference mode forces quality 3).
std::pair<S, std::string> transmissionCell(const ResolveInput& in) {
    if (std::string drop = groupDrop(Group::Trans, in); !drop.empty()) {
        return {S::Fallback, std::move(drop)};
    }
    const RenderCVars& c = renderCVars();
    const int quality = c.transmissionQuality->getInt();
    const TransmissionSettings t = transmissionSettings(quality, c.referenceMode->getBool(), in.caps.tier);
    if (in.caps.tier == 0) {
        return {S::Fallback, "single-level screen copy, approximate blur (no mips)"};
    }
    if (t.approximateBlur) {
        return {S::Fallback, std::format("{}² copy without mips (r.Transmission.Quality = {})", t.size, quality)};
    }
    return {S::On, std::format("transmission pass: {}², mips, {}", t.size,
                               t.blendInCopy ? "environment + opaque + blend" : "environment + opaque")};
}

std::string valueText(const CVar& c) {
    const CVarValue& v = c.value();
    if (const bool* b = std::get_if<bool>(&v)) {
        return *b ? "1" : "0";
    }
    if (const int32_t* i = std::get_if<int32_t>(&v)) {
        return std::to_string(*i);
    }
    if (const float* f = std::get_if<float>(&v)) {
        return std::format("{}", *f);
    }
    return std::get<std::string>(v);
}

std::string cvarText(std::string_view name) {
    const CVar* c = CVarRegistry::get().find(name);
    return c ? valueText(*c) : std::string();
}

bool capsHave(const rhi::DeviceCaps& caps, CapsReq r) {
    switch (r) {
    case CapsReq::None: return true;
    case CapsReq::VertexStorageBuffers: return lacksVertexStorage(caps).empty();
    case CapsReq::SplatCompute: return lacksSplatCompute(caps).empty();
    case CapsReq::ClusterStorage: return lacksClusterStorage(caps).empty();
    case CapsReq::DepthD32: return caps.format(rhi::Format::D32_FLOAT).depth;
    }
    return true;
}

// Whether the overriding cvar value counts without the caps: a fallback that the cvar switches off as well.
bool whenApplies(const rhi::DeviceCaps& caps, CapsReq r) {
    return r == CapsReq::SplatCompute || r == CapsReq::ClusterStorage || capsHave(caps, r);
}

bool contains(const std::vector<std::string>& list, std::string_view v) {
    return std::find(list.begin(), list.end(), v) != list.end();
}

bool usedBy(const CapabilityRow& row, const ResolveInput& in) {
    if (!in.usage) {
        return false;
    }
    const AssetUsage& u = *in.usage;
    switch (row.use) {
    case Use::Always: return true;
    case Use::AlphaModes: return u.alphaBlend || u.alphaMask;
    case Use::SkinPlans:
        return std::any_of(in.deformPlans.begin(), in.deformPlans.end(), [](const DeformPlan& p) { return p.skinned; });
    case Use::MorphPlans:
        return std::any_of(in.deformPlans.begin(), in.deformPlans.end(), [](const DeformPlan& p) { return p.morphed; });
    case Use::PointerKinds: return !u.pointerKinds.empty();
    case Use::AnyLight: return u.directionalLights + u.spotLights + u.pointLights > 0;
    case Use::Directional: return u.directionalLights > 0;
    case Use::Spot: return u.spotLights > 0;
    case Use::Point: return u.pointLights > 0;
    case Use::Extension: return contains(u.extensionsUsed, row.extension);
    }
    return false;
}

std::string filterText(const LightingSettings& l) {
    return l.pcf ? "PCF (3 x 3)" : "Hard";
}

// Shadow rows: reference mode first (Sample-Viewer has no shadows), then r.Shadow.Enable. Empty: shadows are drawn.
std::string shadowsOff() {
    const RenderCVars& c = renderCVars();
    if (c.referenceMode->getBool()) {
        return "reference mode: Sample-Viewer has no shadows";
    }
    if (!c.shadowEnable->getBool()) {
        return "r.Shadow.Enable = 0";
    }
    return {};
}

// Deformation rows (plan F4 Task 4 texts, kept byte for byte): the scene's plans when it has a skinned / morphed
// primitive (the first CPU one names the detail), else the device entry.
void deformRow(FeatureStatus& out, const ResolveInput& in, bool skin) {
    const RenderCVars& c = renderCVars();
    const bool anyPlan = std::any_of(in.deformPlans.begin(), in.deformPlans.end(),
                                     [&](const DeformPlan& p) { return skin ? p.skinned : p.morphed; });
    if (anyPlan) {
        for (const DeformPlan& p : in.deformPlans) {
            const bool cpu = skin ? (p.skinned && p.skin == DeformPath::Cpu) : (p.morphed && p.morph == DeformPath::Cpu);
            if (!cpu) {
                continue;
            }
            out.state = S::Fallback;
            out.detail = skin ? std::format("CPU skinning: mesh {} primitive {} (skin {}, {} joints): {}", p.mesh,
                                            p.primitive, p.skinIndex, p.joints, p.reason)
                              : std::format("CPU morph: mesh {} primitive {} ({} targets): {}", p.mesh, p.primitive,
                                            p.targets, p.reason);
            return;
        }
    } else if (c.deformForceCpu->getBool()) {
        out.state = S::Fallback;
        out.detail = skin ? "CPU skinning: r.Deform.ForceCpu" : "CPU morph: r.Deform.ForceCpu";
        return;
    }
    if (out.state == S::Fallback && in.caps.tier > 0) { // plan F10 Task 13: planDeform gives such a device the CPU path
        out.detail = (skin ? "CPU skinning: " : "CPU morph: ") + lacksVertexStorage(in.caps);
        return;
    }
    if (out.state == S::Fallback) { // the T0 entry: uniform array / vertex attributes within the cvar limit
        out.detail = skin ? std::format("uniform array (<= {} joints)", std::max(0, c.skinT0MaxJoints->getInt()))
                          : std::format("vertex attributes (<= {} position-only targets)",
                                        std::max(0, c.morphT0MaxTargets->getInt()));
    }
}

// Plan F8 Task 1: the rows of the effects that reference mode forces to the Sample-Viewer behaviour. False when reference
// mode is off, or when the cvar has another value (Console outranks reference mode).
bool referenceRow(FeatureStatus& out, const CapabilityRow& row) {
    struct ReferenceRow {
        std::string_view cvar;
        S state;
        std::string_view detail;
    };
    static constexpr ReferenceRow kEffectRows[] = {
        {"r.TAA.Enable", S::Off, "reference mode: Sample-Viewer has no TAA"},
        {"r.Bloom.Quality", S::Off, "reference mode: Sample-Viewer has no bloom"},
        {"r.ScreenPercentage", S::Off, "reference mode: rendered at 100 %"},
        {"r.Upscaler.Mode", S::Off, "reference mode: rendered at 100 %"},
        {"r.AO.Mode", S::On, "reference mode: glTF occlusion texture only"},
        {"r.IBL.DiffuseMode", S::On, "reference mode: irradiance map"},
        {"r.IBL.AssetLight", S::Off, "reference mode: Sample-Viewer ignores the extension"},
        {"r.Lighting.Clustered", S::Off, "reference mode: forward lighting"},
        {"r.Instancing.Enable", S::Fallback, "reference mode: per-instance draws"},
    };
    if (row.cvar.empty() || !renderCVars().referenceMode->getBool()) {
        return false;
    }
    const auto r = std::find_if(std::begin(kEffectRows), std::end(kEffectRows), [&](const ReferenceRow& x) { return x.cvar == row.cvar; });
    if (r == std::end(kEffectRows)) {
        return false;
    }
    const std::span<const ReferenceValue> values = referenceModeValues();
    const auto v = std::find_if(values.begin(), values.end(), [&](const ReferenceValue& x) { return x.cvar == row.cvar; });
    if (v == values.end() || cvarText(row.cvar) != v->value) {
        return false;
    }
    out.state = r->state;
    out.detail = r->detail;
    return true;
}

// Plan F9 Task 8.
upscale::StatusSet upscalerStatus(const ResolveInput& in) {
    if (in.upscalers) {
        return *in.upscalers;
    }
    upscale::StatusSet set;
    for (const upscale::Kind k : {upscale::Kind::Fsr1, upscale::Kind::Fsr, upscale::Kind::Dlss, upscale::Kind::Xess, upscale::Kind::MetalFx}) {
        upscale::Status& s = set[size_t(k)];
        s.reason = upscale::reason::unsupportedDevice(k, in.caps);
        if (k == upscale::Kind::Fsr1) {
            s.available = true;
            s.provider = upscale::kFsr1Provider;
        } else if (s.reason.empty()) {
            s.reason = upscale::reason::notChecked();
        }
    }
    return set;
}

upscale::Choice upscalerInUse(const ResolveInput& in) {
    const upscale::Mode mode = upscalerMode();
    return mode == upscale::Mode::None ? upscale::Choice{} : upscale::choose(mode, upscalerQuality(), upscalerStatus(in));
}

void computeDetail(FeatureStatus& out, const CapabilityRow& row, const ResolveInput& in, bool whenApplied) {
    const RenderCVars& c = renderCVars();
    switch (row.detail) {
    case Detail::None: return;
    case Detail::Skin: deformRow(out, in, true); return;
    case Detail::Morph: deformRow(out, in, false); return;
    case Detail::Upscaler: {
        if (whenApplied) { // r.Upscaler.Mode = None
            return;
        }
        if (upscalerMode() == upscale::Mode::None) { // before the first frame of reference mode, or a value that does not parse
            out.state = S::Off;
            out.detail = "r.Upscaler.Mode = None";
            return;
        }
        const upscale::Choice choice = upscalerInUse(in);
        const upscale::Quality quality = upscalerQuality();
        if (choice.kind == upscale::Kind::None) {
            out.state = S::Off;
            out.detail = choice.reason;
            return;
        }
        const upscale::Status used = upscalerStatus(in)[size_t(choice.kind)];
        out.state = used.fallback.empty() ? S::On : S::Fallback;
        out.detail = std::format("{}, {} ({:.1f}x){}{}", used.provider, upscale::qualityName(quality), upscale::ratio(quality),
                                 used.fallback.empty() ? "" : "; ", used.fallback);
        return;
    }
    case Detail::Taa: {
        const upscale::Kind kind = upscalerInUse(in).kind;
        if (kind != upscale::Kind::None && kind != upscale::Kind::Fsr1 && !upscalerStatus(in)[size_t(kind)].spatial) {
            out.state = S::On;
            out.detail = std::format("done by the upscaler: {}", upscale::kindName(kind));
        }
        return;
    }
    case Detail::ScreenPercentage: {
        const upscale::Kind kind = upscalerInUse(in).kind;
        if (kind != upscale::Kind::None) {
            out.state = S::Off;
            out.detail = std::format("ignored: the render size is that of the upscaler {}", upscale::kindName(kind));
            return;
        }
        const PostSettings p = resolvePostSettings(in.caps);
        out.detail = p.screenPercentage > 100 ? "box filter" : p.catmullRom ? "Catmull-Rom" : "bilinear";
        return;
    }
    case Detail::Pointer: {
        if (!in.usage || in.usage->pointerKinds.empty()) {
            out.detail = "node, material, light, camera properties";
            return;
        }
        std::string d;
        for (const std::string& k : in.usage->pointerKinds) {
            d += (d.empty() ? "" : ", ") + k;
        }
        out.detail = d + " properties";
        return;
    }
    case Detail::Lights: {
        if (c.referenceMode->getBool()) {
            if (!c.referencePunctual->getBool()) {
                out = {out.feature, S::Off, "reference mode: r.ReferenceMode.Punctual = 0", out.cvar, out.used};
                return;
            }
        } else if (!c.punctual->getBool()) {
            out = {out.feature, S::Off, "r.Lighting.Punctual = 0", out.cvar, out.used};
            return;
        }
        const int maxLights = std::max(0, c.maxLights->getInt());
        if (maxLights == 0) {
            out = {out.feature, S::Off, "r.Lighting.MaxLights = 0", out.cvar, out.used};
            return;
        }
        const uint32_t tierMax = in.caps.tier == 0 ? kMaxLightsT0 : kMaxLightsT12;
        out.state = S::On;
        out.detail = std::format("{} (r.Lighting.MaxLights)",
                                 lacksClusterStorage(in.caps).empty() && c.clustered->getBool()
                                     ? std::format("clustered, <= {} lights per cluster", std::min<uint32_t>(uint32_t(maxLights), tierMax))
                                     : std::format("forward, <= {} lights per object", std::min<uint32_t>(uint32_t(maxLights), tierMax)));
        return;
    }
    case Detail::Clustered:
        if (out.state == S::Fallback) {
            out.detail = std::format("forward, {} lights: {}", in.caps.tier == 0 ? kMaxLightsT0 : kMaxLightsT12,
                                     lacksClusterStorage(in.caps));
        }
        return;
    case Detail::AmbientOcclusion:
        if (whenApplied && in.caps.tier == 0) {
            out.state = S::Fallback;
            out.detail = "glTF occlusion only: T0 budget, no depth prepass";
        } else if (whenApplied) {
            out.detail = std::format("glTF occlusion and SSAO, radius {:g} (r.AO.Radius)", c.aoRadius->getFloat());
        }
        return;
    case Detail::AssetLight:
        if (!whenApplied && !in.sceneLight.value_or(true)) {
            out.state = S::Off;
            out.detail = "the scene has no usable light";
        }
        return;
    case Detail::Ibl:
        if (c.environment->getString() == "builtin") {
            out.detail = "builtin gradient, CPU prefilter";
        } else if (const std::string lacks = lacksIblPasses(in.caps); lacks.empty()) {
            out.detail = "GPU prefilter";
        } else if (in.caps.backend == rhi::Backend::GLES) {
            out.state = S::Fallback;
            out.detail = "CPU prefilter: " + lacks;
        }
        return;
    case Detail::ShadowDirectional:
    case Detail::ShadowSpot:
    case Detail::ShadowPoint:
    case Detail::ShadowFilter: {
        if (out.state == S::Off && !whenApplied) { // no D32 depth attachment
            return;
        }
        if (const std::string off = shadowsOff(); !off.empty()) {
            out.state = S::Off;
            out.detail = off;
            return;
        }
        if (whenApplied) { // r.Shadow.PointLights = 0
            return;
        }
        const LightingSettings l = effectiveLighting();
        if (row.detail == Detail::ShadowDirectional) {
            out.detail = std::format("{} cascade{}, {} px tiles, {}, {} m", l.cascadeCount, l.cascadeCount == 1 ? "" : "s",
                                     l.shadowResolution, filterText(l), l.shadowDistance);
        } else if (row.detail == Detail::ShadowSpot) {
            out.detail = std::format("{} px tile, {}", l.shadowResolution, filterText(l));
        } else if (row.detail == Detail::ShadowPoint) {
            if (l.maxPointShadows == 0) { // plan F5 Task 5: the point-shadow budget is empty
                out.state = S::Off;
                out.detail = "r.Shadow.MaxPointLights = 0";
                return;
            }
            out.detail = std::format("6 x {} px cube tiles, {}", l.shadowResolution, filterText(l));
        } else {
            const std::string& f = c.shadowFilter->getString();
            if (f == "Hard" || f == "PCF") {
                out.detail = filterText(l);
            } else {
                out.state = S::Fallback;
                out.detail = f == "PCSS" ? "PCF (3 x 3): PCSS not implemented"
                                         : std::format("PCF (3 x 3): '{}' is not Hard or PCF", f);
            }
        }
        return;
    }
    case Detail::Anisotropy: {
        if (in.caps.maxSamplerAnisotropy < 2) {
            out = {out.feature, S::Off, "device has no anisotropic filtering", out.cvar, out.used};
            return;
        }
        // A scene reports the value its samplers were built with; a different cvar value applies to a new instance
        // (or a rebuild for another reason), named in the detail.
        const uint32_t live = effectiveMaxAnisotropy(in.caps);
        const uint32_t n = in.sceneAnisotropy > 0 ? in.sceneAnisotropy : live;
        const std::string pending =
            n == live ? std::string()
                      : std::format(" (r.Texture.MaxAnisotropy = {} applies when the scene is instantiated again)", live);
        if (n < 2) {
            // The scene's samplers were built without anisotropy; with a different pending cvar value the detail
            // names the built value, not the cvar (which already holds the pending value).
            out = {out.feature, S::Off,
                   pending.empty() ? std::string("r.Texture.MaxAnisotropy = 1") : "scene built with anisotropy 1" + pending,
                   out.cvar, out.used};
            return;
        }
        out = {out.feature, S::On, std::format("{}x, LINEAR mag + MIPMAP_LINEAR min{}", n, pending), out.cvar, out.used};
        return;
    }
    case Detail::MaterialExt: {
        const MaterialExtRow* e = materialExtRow(row.id);
        if (!e) {
            return;
        }
        if (const std::string drop = groupDrop(e->group, in); !drop.empty()) {
            out = {out.feature, S::Fallback, drop, out.cvar, out.used};
            return;
        }
        if (e->task > 0) {
            out = {out.feature, S::Off, std::format("renders from F6, Task {}", e->task), out.cvar, out.used};
        }
        return;
    }
    case Detail::Transmission: {
        if (whenApplied) { // r.Transmission.Enable = 0
            return;
        }
        auto [state, detail] = transmissionCell(in);
        out = {out.feature, state, std::move(detail), out.cvar, out.used};
        return;
    }
    case Detail::TransmissionFollow: {
        // KHR_materials_volume / KHR_materials_dispersion act through the transmission pass (pbrShader: the volume and
        // dispersion terms are inside MATERIAL_TRANSMISSION's getIBLVolumeRefraction and the punctual transmission ray),
        // so the row follows the KHR_materials_transmission row; a material with the extension but no transmission gets
        // nothing from it (Sample-Viewer: OFF "needs KHR_materials_transmission").
        if (whenApplied) { // its own r.Material.* = 0
            return;
        }
        if (std::string drop = groupDrop(Group::Trans, in); !drop.empty()) {
            out = {out.feature, S::Fallback, std::move(drop), out.cvar, out.used};
            return;
        }
        const uint32_t own = row.id == "KHR_materials_volume" ? kExtVolume : kExtDispersion;
        if (in.usage) {
            for (const uint32_t bits : in.usage->materialExtensions) {
                // Plan F6 Task 8: volume also attenuates diffuse transmission (pbrShader MATERIAL_DIFFUSE_TRANSMISSION with
                // MATERIAL_VOLUME), so a material with volume and diffuse transmission has a use for it.
                const bool used = (bits & kExtTransmission) != 0 ||
                                  (own == kExtVolume && (bits & kExtDiffuseTransmission) != 0);
                if ((bits & own) != 0 && !used) {
                    out = {out.feature, S::Off, "needs KHR_materials_transmission", out.cvar, out.used};
                    return;
                }
            }
        }
        // Plan F6 Task 8: a volume used only by diffuse transmission (no material with transmission) is shader-only:
        // the transmission pass does not matter to it.
        bool anyTransmission = !in.usage || in.usage->materialExtensions.empty();
        if (in.usage) {
            for (const uint32_t bits : in.usage->materialExtensions) {
                anyTransmission = anyTransmission || ((bits & own) != 0 && (bits & kExtTransmission) != 0);
            }
        }
        if (!anyTransmission) {
            return; // ON "shader-only (TRANS group)"
        }
        if (!renderCVars().transmissionEnable->getBool()) {
            out = {out.feature, S::Off, "r.Transmission.Enable = 0", out.cvar, out.used};
            return;
        }
        auto [state, detail] = transmissionCell(in);
        if (state != S::On) {
            out = {out.feature, state, "with the transmission pass: " + detail, out.cvar, out.used};
        }
        return;
    }
    case Detail::Variants: {
        if (!in.usage || in.usage->variants.empty()) { // the device table (or no names known): the generic cell
            return;
        }
        const std::vector<std::string>& v = in.usage->variants;
        const std::string active = in.activeVariant >= 0 && static_cast<size_t>(in.activeVariant) < v.size()
                                       ? v[static_cast<size_t>(in.activeVariant)]
                                       : std::string("default");
        out = {out.feature, S::On, std::format("{} variants, active {}", v.size(), active), out.cvar, out.used};
        return;
    }
    case Detail::Splats: {
        if (whenApplied) { // r.Splat.Enable = 0
            return;
        }
        const std::string lacks = lacksSplatCompute(in.caps);
        const bool gpu = splatGpuSort(in.caps);
        if (!gpu) {
            out.state = S::Fallback;
            out.detail = "CPU sort";
        }
        const bool limited = in.caps.tier != 0 && !lacks.empty(); // plan F10 Task 13: T1 without the GPU sort
        if (limited) {
            out.detail += ": " + lacks;
        }
        if (in.splatCount == 0) { // the device table
            return;
        }
        const uint32_t budget = splatBudget(in.caps);
        if (in.caps.tier == 0) {
            out.detail = std::format("CPU sort, {} of {} splats", std::min<uint64_t>(budget, in.splatCount), in.splatCount);
        } else if (limited) {
            out.detail += std::format("; {} of {} splats", std::min<uint64_t>(budget, in.splatCount), in.splatCount);
        } else if (budget < in.splatCount) {
            out = {out.feature, S::Fallback, std::format("{} of {} splats (r.Splat.MaxSplats)", budget, in.splatCount),
                   out.cvar, out.used};
        } else {
            out.detail = std::format("{} sort, {} splats, SH degree {}, {}visible through transmission", gpu ? "GPU" : "CPU",
                                     in.splatCount, std::min(in.splatDegree, splatCVars().shDegree->getInt()),
                                     renderCVars().transmissionSplats->getBool() ? "" : "not ");
        }
        return;
    }
    case Detail::Graph:
        if (!whenApplied && in.usage && !in.usage->graphOff.empty()) {
            out.state = S::Off;
            out.detail = in.usage->graphOff;
        }
        return;
    case Detail::Basisu: {
        const asset::TranscodeSupport s = transcodeSupport(in.caps);
        if (s.bc7) {
            out = {out.feature, S::On, "BC7", out.cvar, out.used};
        } else if (s.bc1bc3) {
            out = {out.feature, S::On, "BC1-BC5", out.cvar, out.used};
        } else if (s.astc) {
            out = {out.feature, S::On, "ASTC 4x4", out.cvar, out.used};
        } else if (s.etc2) {
            out = {out.feature, S::On, "ETC2", out.cvar, out.used};
        } else {
            out = {out.feature, S::Fallback, "RGBA8: no compressed format", out.cvar, out.used};
        }
        return;
    }
    }
}

std::string laterPhaseText(std::string_view extension) {
    const asset::ExtensionInfo e = asset::extensionInfo(extension);
    return std::format("renders from {}", e.status == asset::ExtensionInfo::Status::LaterPhase ? e.phase : "F6");
}

} // namespace

std::vector<FeatureStatus> resolveCapabilities(const ResolveInput& in) {
    (void)renderCVars(); // registers the renderer and settings cvars
    std::vector<FeatureStatus> out;
    out.reserve(std::size(kRows) + 8);
    const int tier = std::clamp(in.caps.tier, 0, 2);
    const bool assetLight = in.sceneLight.value_or(false) && renderCVars().iblAssetLight->getBool();
    for (const CapabilityRow& row : kRows) {
        const Cell cell = capsHave(in.caps, row.caps) ? row.tier[tier] : row.missing;
        FeatureStatus f{std::string(row.id), cell.state, std::string(cell.detail), std::string(row.cvar),
                        usedBy(row, in)};
        bool whenApplied = false;
        if (!row.when.value.empty() && whenApplies(in.caps, row.caps)) {
            const std::string v = cvarText(row.cvar);
            if (v == row.when.value) {
                f.state = row.when.state;
                f.detail = row.when.text.empty() ? std::format("{} = {}", row.cvar, v) : std::string(row.when.text);
                whenApplied = true;
            }
        }
        if (assetLight && row.id == "IBL") {
            f.detail = "EXT_lights_image_based: the cube of the asset";
        } else if (assetLight && row.id == "IBL diffuse") {
            f.detail = "EXT_lights_image_based: the coefficients of the asset";
        } else if (!referenceRow(f, row)) {
            computeDetail(f, row, in, whenApplied);
        }
        out.push_back(std::move(f));
    }
    if (in.usage) {
        for (const std::string& e : in.usage->extensionsUsed) {
            if (asset::extensionInfo(e).status != asset::ExtensionInfo::Status::LaterPhase) {
                continue;
            }
            if (std::any_of(out.begin(), out.end(), [&](const FeatureStatus& f) { return f.feature == e; })) {
                continue; // a duplicate extensionsUsed entry
            }
            out.push_back({e, S::Off, laterPhaseText(e), "", true});
        }
    }
    return out;
}

std::vector<std::string_view> capabilitySwitchCVars() {
    std::vector<std::string_view> out;
    for (const CapabilityRow& row : kRows) {
        if (!row.cvar.empty() && std::find(out.begin(), out.end(), row.cvar) == out.end()) {
            out.push_back(row.cvar);
        }
    }
    return out;
}

} // namespace eng::renderer
