#pragma once
// Permutation keys (plan F5 Task 4, spec K-A / 6): a tier plus a feature-group bitmask, derived from the deformation
// plan the capability resolver reports (Capabilities.h). name() reproduces the scripts/compile_shaders.py key of a
// shader's axis list (KEY_NAMES: TIER -> T, FG_SKIN -> SKIN, FG_MORPH -> MORPH, FG_UNLIT -> UNLIT), the key a
// .shaderpack entry / loose library directory carries:
//   pbr    {TIER, FG_SKIN, FG_MORPH, FG_UNLIT, FG_CLEARCOAT_SHEEN_SPEC, FG_TRANSMISSION_VOLUME, FG_INSTANCED}
//          "T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST0" (plan F6 Task 4: KEY_NAMES LAYER / TRANS)
//   shadow {TIER, FG_SKIN, FG_MORPH, FG_INSTANCED} "T2_SKIN1_MORPH0_INST0"
// Plan F8 Task 7: FG_INSTANCED comes from the frame (InstanceBatches.h), never from permutationFor.
// Fine features stay uniform branches inside a permutation (r.Lighting.Specular, sg.LightingQuality, ...): they never
// change a key. Plan F6 Task 4: FG_CLEARCOAT_SHEEN_SPEC / FG_TRANSMISSION_VOLUME from the material (MaterialKeyBits).
// Plan F6 Task 3: FG_UNLIT comes from the draw's material (MaterialKeyBits: KHR_materials_unlit and r.Material.Unlit).
#include "Deform.h"

#include <engine/rhi/DeviceCaps.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace eng::renderer {

enum FeatureGroup : uint8_t {
    FG_SKIN = 1,
    FG_MORPH = 2,
    FG_UNLIT = 4,
    FG_CLEARCOAT_SHEEN_SPEC = 8,
    FG_TRANSMISSION_VOLUME = 16,
    FG_INSTANCED = 32, // plan F8 Task 7: not with FG_SKIN, not at T0
};

struct PermutationKey {
    uint8_t tier = 0;   // DeviceCaps::tier (Vulkan: 2)
    uint8_t groups = 0; // FeatureGroup bits
    // The compile_shaders.py key for a shader's axis list. Groups not in the list must be 0 (assert).
    std::string name(std::span<const std::string_view> axes) const;
    friend bool operator==(const PermutationKey&, const PermutationKey&) = default;
};

inline constexpr std::string_view kPbrAxes[] = {"TIER", "FG_SKIN", "FG_MORPH", "FG_UNLIT",
                                                "FG_CLEARCOAT_SHEEN_SPEC", "FG_TRANSMISSION_VOLUME", "FG_INSTANCED"};
inline constexpr std::string_view kShadowAxes[] = {"TIER", "FG_SKIN", "FG_MORPH", "FG_INSTANCED"};
inline constexpr std::string_view kVelocityAxes[] = {"TIER", "FG_SKIN", "FG_MORPH"};

// The material part of a draw's key (plan F6 Task 3). unlit = KHR_materials_unlit with r.Material.Unlit = 1; plan F6
// Task 4: layer / transmission = the LAYER / TRANS feature groups (GpuModel.h materialKeyBits).
struct MaterialKeyBits {
    bool unlit = false;
    bool layer = false;
    bool transmission = false;
};

// A draw's key: SKIN / MORPH only when its DeformPlan path is not Cpu (a CPU-deformed primitive draws its own stream 0
// with SKIN0 MORPH0); UNLIT, LAYER, TRANS from `material` (plan F6 Task 3 / 4). Asserts !(unlit && (layer ||
// transmission)) (the permutations.json "exclusive" rule).
PermutationKey permutationFor(int tier, const DeformPlan& plan, bool skinned, bool morphed,
                              const MaterialKeyBits& material);

// Plan F6 Task 4 (spec §6.2 "FALLBACK by texture count", Review Focus 4): the samplers per stage a pbr key binds
// once every group body samples its textures: 8 base (frame env + LUT, shadow atlas, 5 material), + 5 LAYER (clearcoat,
// sheen, specular, iridescence, anisotropy), + 3 TRANS (transmission, diffuse transmission, the transmission target; + 2 of
// the LAYER registers in a key without LAYER, material_ext.hlsli).
uint32_t pbrSamplerBudget(const MaterialKeyBits& material);
// The textures the pixel stage of a pbr key binds at T1 / T2 (plan F11 Task 5): 10 base, + 14 LAYER, + 6 TRANS. Vulkan
// guarantees 16 per stage, so the smallest device keeps TRANS and drops LAYER.
uint32_t pbrTextureBudget(const MaterialKeyBits& material);
// "<n> samplers > <limit>" or "<n> textures > <limit>": what `material` needs more of than the device has; empty = it fits.
std::string bindingExcess(const MaterialKeyBits& material, const rhi::DeviceCaps& caps);
// Plan F10 Task 13: shaders/pbr/permutations.json builds the LAYER1 and TRANS1 keys of wgsl and GLSL ES with
// PACKED_MATERIAL_TEXTURES (material_slots.hlsli). The renderer binds these slots from plan F10 Task 14 on; until then no draw
// on such a backend has one of the two groups.
bool packedMaterialSlots(rhi::Backend backend);
std::string packedGroupDrop(std::string_view group); // the text of the rows; `group` = "LAYER" | "TRANS"
// The groups of `material` a device can bind (none of the two with packedMaterialSlots): while bindingExcess is not empty, LAYER is
// dropped first, then TRANS. `why` (optional) gets the first drop: "base PBR: <LAYER|TRANS> group dropped (<bindingExcess>)",
// empty when nothing is dropped.
MaterialKeyBits fitMaterialBindings(MaterialKeyBits material, const rhi::DeviceCaps& caps, std::string* why);

// The inverse of name() for `axes` (pbr "T2_SKIN1_MORPH0_UNLIT0_LAYER0_TRANS0_INST0", shadow "T2_SKIN1_MORPH0_INST0"); nullopt when
// the text is not exactly such a key.
std::optional<PermutationKey> parsePermutationKey(std::string_view key, std::span<const std::string_view> axes);

} // namespace eng::renderer
