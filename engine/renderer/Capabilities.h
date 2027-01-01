#pragma once
// Capability resolver (plan F5 Task 3, spec 6 / 6.2): feature x DeviceCaps x settings x asset use gives, per row of
// CapabilityTable.cpp, On / Fallback(method) / Off(reason), plus the switching cvar and whether the asset uses it.
//
//   effective(feature) = asset_uses(feature) and backend_supports(feature, DeviceCaps) and setting_enabled(feature)
//
// The rows are one constexpr table (CapabilityTable.cpp, the executable form of the spec 6.2 table): per tier a state
// and a detail, the caps the tier entry needs (else the T0 entry applies), the switching cvar and the Off text of its
// disabled value, the asset-use predicate and an optional computed detail (deformation, KHR_animation_pointer, KTX2
// transcode target, punctual lights, shadow summary, IBL source). After the table rows come one Off row per
// KHR_animation_pointer extension that renders later and one Off row per used extension of a later phase
// (asset::extensionInfo, "renders from F<n>").
//
// The resolver reads the cvars through renderCVars() / CVarRegistry::get() at the call: Renderer::sceneInfo and
// Renderer::capabilityTable resolve on demand, so a per-frame cvar (r.Shadow.Enable) shows at once, and the deformation
// rows follow a RequiresPipelineRebuild cvar after the rebuild (the plans are the scene's ModelRenderer's).
#include "Deform.h"
#include "MaterialSlots.h"
#include "asset/ModelData.h"
#include "upscale/Upscaler.h"

#include <engine/Scene.h>
#include <engine/rhi/DeviceCaps.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace eng::renderer {

struct AssetUsage { // from asset::ModelData, computed once per asset
    bool skins = false, morphs = false, alphaBlend = false, alphaMask = false, ktx2 = false, pointer = false;
    uint32_t pointLights = 0, spotLights = 0, directionalLights = 0;
    std::vector<std::string> extensionsUsed;
    // KHR_animation_pointer channels (scene::channelTargets over every animation): the animated property kinds in
    // first-use order ("node", "material", "light", "camera"). Plan F6 Task 9: the F4 list of extensions whose pointers
    // rendered from F6 (pointerOffExtensions, the "KHR_animation_pointer: <extension>" rows) is gone with the Off rule.
    std::vector<std::string> pointerKinds;
    // Plan F6 Task 4 review: one entry per material a primitive can draw (its material or a KHR_materials_variants
    // mapping), in material order: its kExt* bits with every switch on (GpuModel.h materialExtBits(m,
    // MaterialSettings{})), | kUsageUnlit for KHR_materials_unlit. The group drop fits each material's key as the
    // draws do (GpuModel.cpp: materialKeyBits + fitMaterial per material), never the union of the asset's extensions.
    std::vector<uint32_t> materialExtensions;
    // Plan F10 Task 14: their texture slots (GpuModel.h materialSlots), in the same order; a missing entry has no texture.
    std::vector<MaterialSlots> materialTextures;
    // Plan F6 Task 8: KHR_materials_variants names (the "KHR_materials_variants" row).
    std::vector<std::string> variants;
    // Plan F16 Task 6: why the asset's behaviour graph cannot run (the KHR_interactivity, KHR_node_hoverability and
    // KHR_node_selectability rows); empty = it can. Set by Renderer::loadAsset, which parses the graph.
    std::string graphOff;
};
inline constexpr uint32_t kUsageUnlit = 1u << 31; // AssetUsage::materialExtensions: KHR_materials_unlit
AssetUsage assetUsage(const asset::ModelData& model);

struct ResolveInput {
    const rhi::DeviceCaps& caps;
    const AssetUsage* usage = nullptr;            // null: device table (used = false on every row)
    std::span<const DeformPlan> deformPlans = {}; // per skinned / morphed primitive (ModelRenderer::deformPlans)
    // Plan F6 Task 2 review: the anisotropy the scene's samplers were built with (ModelRenderer::samplerAnisotropy;
    // r.Texture.MaxAnisotropy is read when the GPU model is built). 0 = no scene (device table): the cvar value.
    uint32_t sceneAnisotropy = 0;
    // Plan F6 Task 8: the scene's KHR_materials_variants selection (-1 = the glTF default materials).
    int activeVariant = -1;
    // Plan F6b Task 3: the scene's splats (Splats.h splatTotals): their number and highest SH degree. 0 = no scene.
    uint64_t splatCount = 0;
    int splatDegree = 0;
    // Plan F8 Task 9: the scene has an EXT_lights_image_based light that can be used. Not set = no scene.
    std::optional<bool> sceneLight = {};
    // Plan F9 Task 8: UpscalerChoice::status(). Null: only what the caps rule out is known, the rest is "not checked".
    const upscale::StatusSet* upscalers = nullptr;
};

// Rows in CapabilityTable.cpp order, then the dynamic Off rows. Never an empty detail for Fallback / Off; ids unique.
std::vector<FeatureStatus> resolveCapabilities(const ResolveInput& in);

// The switching cvars of the table rows (unique, table order): the property tests step each through its values.
std::vector<std::string_view> capabilitySwitchCVars();

// "ON" | "FALLBACK" | "OFF" (log lines "feature <id>: <STATE> (<detail>)").
const char* featureStateName(FeatureState s);

} // namespace eng::renderer
