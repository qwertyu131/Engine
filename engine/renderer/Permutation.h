#pragma once
// Permutation keys (plan F5 Task 4, spec K-A / 6): a tier plus a feature-group bitmask, derived from the deformation
// plan the capability resolver reports (Capabilities.h). name() reproduces the scripts/compile_shaders.py key of a
// shader's axis list (KEY_NAMES: TIER -> T, FG_SKIN -> SKIN, FG_MORPH -> MORPH, FG_UNLIT -> UNLIT), the key a
// .shaderpack entry / loose library directory carries:
//   pbr    {TIER, FG_SKIN, FG_MORPH, FG_UNLIT}  "T2_SKIN1_MORPH0_UNLIT0"
//   shadow {TIER, FG_SKIN, FG_MORPH}            "T2_SKIN1_MORPH0"
// Fine features stay uniform branches inside a permutation (r.Lighting.Specular, sg.LightingQuality, ...): they never
// change a key. FG_CLEARCOAT_SHEEN_SPEC / FG_TRANSMISSION_VOLUME are reserved for F6 (always 0 until plan F6 Task 4).
// Plan F6 Task 3: FG_UNLIT comes from the draw's material (MaterialKeyBits: KHR_materials_unlit and r.Material.Unlit).
#include "Deform.h"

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
};

struct PermutationKey {
    uint8_t tier = 0;   // DeviceCaps::tier (Vulkan: 2)
    uint8_t groups = 0; // FeatureGroup bits
    // The compile_shaders.py key for a shader's axis list. Groups not in the list must be 0 (assert).
    std::string name(std::span<const std::string_view> axes) const;
    friend bool operator==(const PermutationKey&, const PermutationKey&) = default;
};

inline constexpr std::string_view kPbrAxes[] = {"TIER", "FG_SKIN", "FG_MORPH", "FG_UNLIT"};
inline constexpr std::string_view kShadowAxes[] = {"TIER", "FG_SKIN", "FG_MORPH"};

// The material part of a draw's key (plan F6 Task 3). unlit = KHR_materials_unlit with r.Material.Unlit = 1; layer /
// transmission stay false until plan F6 Task 4 (the LAYER / TRANS feature groups).
struct MaterialKeyBits {
    bool unlit = false;
    bool layer = false;
    bool transmission = false;
};

// A draw's key: SKIN / MORPH only when its DeformPlan path is not Cpu (a CPU-deformed primitive draws its own stream 0
// with SKIN0 MORPH0); UNLIT from `material` (plan F6 Task 3: pbrShader MATERIAL_UNLIT).
PermutationKey permutationFor(int tier, const DeformPlan& plan, bool skinned, bool morphed,
                              const MaterialKeyBits& material);

// The inverse of name() for `axes` ("T2_SKIN1_MORPH0_UNLIT0"); nullopt when the text is not exactly such a key.
std::optional<PermutationKey> parsePermutationKey(std::string_view key, std::span<const std::string_view> axes);

} // namespace eng::renderer
