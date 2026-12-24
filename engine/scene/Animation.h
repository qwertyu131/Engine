#pragma once
// Animation sampler and pose evaluator (plan F4 Task 2). Extracted from F3's Scene.cpp (interpolate / animate, the
// t = 0 pose), so there is one sampler. Semantics follow glTF-Sample-Renderer 1.1.0 by value
// (tools/refgen/node_modules/@khronosgroup/gltf-viewer/dist/gltf-viewer.js):
//   gltfAnimation.advance   maxTime = the largest last input key over the animation's channels;
//   gltfInterpolator.interpolate
//                           t = t % maxTime (JS remainder: keeps the sign; t == maxTime wraps to 0), then clamped to
//                           the channel's [input[0], input[last]]; next key = the first i with t <= input[i], clamped
//                           to [1, n - 1]; previous key = next key - 1; tn = (t - in[prev]) / (in[next] - in[prev])
//                           (so STEP at an exact key time returns the previous key); an output of exactly `stride`
//                           elements is returned as is (no interpolation);
//                           rotation LINEAR: both keys normalized, glMatrix slerp (shortest path), normalized;
//                           rotation CUBICSPLINE: the component-wise spline, normalized; STEP: the previous key;
//                           CUBICSPLINE tangents x keyDelta, element layout in-tangent, value, out-tangent;
//   gltfAnimation.advance   a `weights` channel animates node.weights when the node has them, else mesh.weights
//                           (shared by every node of that mesh); a property without a rest value is skipped;
//   glTF.computeDisjointAnimations / nonDisjointAnimations
//                           the default set: every animation none of whose channel properties (the strings
//                           /nodes/<n>/<path>, /meshes/<m>/weights or the KHR_animation_pointer pointer) is animated
//                           by an earlier member, in index order.
// Time arithmetic (wrap, clamp, key search) is in double; values are float as in F3 (the t = 0 pose stays bit-identical:
// tests/unit/scene/anim_guard_f3.json). Deviations, both for inputs Sample-Renderer turns into NaN: maxTime <= 0 gives
// t = 0, and a single-key CUBICSPLINE sampler returns its value.
#include "asset/ModelData.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace eng::scene {

// gltfAnimation.maxTime: the largest last input key over the channels' samplers (0 without keys).
double animationDuration(const asset::Animation& animation);

// The animations Sample-Viewer plays by default (gltf.js nonDisjointAnimations, as tools/refgen): index order, every
// animation that does not overlap an earlier one.
std::vector<uint32_t> defaultAnimationSet(const asset::ModelData& model);

// loop: t % maxTime with the JS sign rule (fmod); !loop: min(t, maxTime). maxTime <= 0 -> 0. The caller guarantees a
// finite t.
double wrapTime(double t, double maxTime, bool loop);

// gltfInterpolator.interpolate for one channel at an already wrapped t: writes `stride` floats to out (out.size() >=
// stride). `rotation` = a rotation channel (stride 4: slerp / normalize). An empty sampler writes zeros.
void sampleChannel(const asset::AnimationSampler& sampler, bool rotation, uint32_t stride, double t, std::span<float> out);

// KHR_animation_pointer (plan F4 Task 5). What a channel animates: the glTF core paths (translation / rotation / scale
// / weights) and the pointer forms
//   /nodes/{n}/translation|rotation|scale|weights, /meshes/{m}/weights,
//   /materials/{m}/pbrMetallicRoughness/{baseColorFactor|metallicFactor|roughnessFactor},
//   /materials/{m}/{emissiveFactor|alphaCutoff}, /materials/{m}/normalTexture/scale,
//   /materials/{m}/occlusionTexture/strength,
//   /extensions/KHR_lights_punctual/lights/{l}/{color|intensity|range}, .../lights/{l}/spot/{innerConeAngle|outerConeAngle},
//   /cameras/{c}/perspective/{yfov|aspectRatio|znear|zfar}, /cameras/{c}/orthographic/{xmag|ymag|znear|zfar}.
// Plan F6 Task 2: /materials/{m}/pbrMetallicRoughness/{baseColorTexture|metallicRoughnessTexture}/extensions/
// KHR_texture_transform/{offset|rotation|scale} and /materials/{m}/{normalTexture|occlusionTexture|emissiveTexture}/
// extensions/KHR_texture_transform/{offset|rotation|scale} (MaterialUvOffset / Rotation / Scale with the slot; the
// texture must exist and carry the extension, Sample-Renderer's rest value, else Unsupported).
// Plan F6 Task 3: /materials/{m}/extensions/KHR_materials_emissive_strength/emissiveStrength and
// /materials/{m}/extensions/KHR_materials_ior/ior (the material must have the extension: Sample-Renderer's rest value
// material.extensions?.KHR_materials_*?.<property>, else Unsupported), and /nodes/{n}/extensions/KHR_node_visibility/
// visible (NodeVisible; every node has the rest value, default true). A bool property is sampled as a float and
// converted by the KHR_animation_pointer rule (README at da88a3b: "If the Object Model Data Type is `bool`, the output
// accessor component type **MUST** be _unsigned byte_; `0` is converted to `false`, any other value is converted to
// `true`." and "Animation samplers used with `int` or `bool` Object Model Data Types **MUST** use `STEP`
// interpolation."): visible = (sampled value != 0); the sampler's own interpolation is used as given.
// Plan F6 Task 5: /materials/{m}/extensions/<extension>/<property> for the numeric properties of the rendered
// extensions (extPointerProperties: KHR_materials_clearcoat clearcoatFactor / clearcoatRoughnessFactor /
// clearcoatNormalTexture/scale, KHR_materials_sheen sheenColorFactor / sheenRoughnessFactor, KHR_materials_specular
// specularFactor / specularColorFactor; plan F6 Task 6: KHR_materials_iridescence iridescenceFactor / iridescenceIor /
// iridescenceThicknessMinimum / iridescenceThicknessMaximum, KHR_materials_anisotropy anisotropyStrength /
// anisotropyRotation; plan F6 Task 7: KHR_materials_transmission transmissionFactor, KHR_materials_volume
// thicknessFactor / attenuationDistance / attenuationColor, KHR_materials_dispersion dispersion (Sample-Renderer's
// animatedProperties); plan F6 Task 8: KHR_materials_diffuse_transmission diffuseTransmissionFactor /
// diffuseTransmissionColorFactor (Sample-Renderer 1.1.0 lists none, "TODO: define animated properties"; the plan turns
// them on, the KHR_animation_pointer rule: every numeric property of a material extension); MaterialExtValue) and /materials/{m}/extensions/<extension>/<textureInfo>/
// extensions/KHR_texture_transform/{offset|rotation|scale} of their textures (MaterialExtUv*). The material must have
// the extension (Sample-Renderer's rest value material.extensions?.<extension>?.<property>), a textureInfo property
// its texture, a transform its KHR_texture_transform; else Unsupported.
// Plan F6 Task 9: no Off kind any more (F4 had Off "recognised, rendered from F6" for the pointers of extensions F6
// renders). Any other .../extensions/KHR_texture_transform/... and any other /materials/*/extensions/KHR_materials_*
// (an extension without animatable properties, e.g. KHR_materials_unlit, or one outside the registry) are Unsupported.
// Unsupported (reason "cannot animate <pointer>"; Sample-Renderer gltfAnimation.advance: console.warn "Cannot animate",
// the channel is skipped): any other pointer, an index out of range, a property the object does not have (a spot cone of
// a non-spot light, normalTexture/scale without a normal texture, a perspective value of an orthographic camera), a
// property without a rest value (node / mesh weights absent, light range absent, perspective aspectRatio or zfar absent:
// Sample-Renderer skips those, `restValue === undefined`; here the channel is ignored the same way, with the warning),
// and a pointer channel whose sampler has another component count per key than the property (channelTarget).
struct PointerTarget {
    enum class Kind : uint8_t {
        // Order matters: node kinds up to MeshWeights, material kinds up to MaterialUvScale, light kinds up to
        // LightSpotOuter (Capabilities.cpp / Passes.cpp group them by range).
        NodeTranslation, NodeRotation, NodeScale, NodeWeights, NodeVisible /* plan F6 Task 3 */, MeshWeights,
        MaterialBaseColorFactor, MaterialMetallicFactor, MaterialRoughnessFactor, MaterialEmissiveFactor,
        MaterialAlphaCutoff, MaterialNormalScale, MaterialOcclusionStrength,
        MaterialEmissiveStrength, MaterialIor, // plan F6 Task 3
        // Plan F6 Task 5: a numeric property of a rendered material extension (MaterialFactors::ext[slot ..
        // slot + components), extPointerProperties) and an extension texture's KHR_texture_transform (slot = the
        // extension texture slot, MaterialFactors::extUv).
        MaterialExtValue, MaterialExtUvOffset, MaterialExtUvRotation, MaterialExtUvScale,
        MaterialUvOffset, MaterialUvRotation, MaterialUvScale, // plan F6 Task 2 (KHR_texture_transform, base slots)
        LightColor, LightIntensity, LightRange, LightSpotInner, LightSpotOuter,
        CameraYfov, CameraAspectRatio, CameraXmag, CameraYmag, CameraZnear, CameraZfar,
        Unsupported // plan F6 Task 9: the F4 Off kind is gone
    };
    Kind kind = Kind::Unsupported;
    int index = -1;          // node / mesh / material / light / camera index
    int slot = -1;           // MaterialUv*: the texture slot (kUvSlot* below)
    uint32_t components = 0; // floats per key of the property (weights: the rest value's length)
    std::string reason;      // Unsupported: "cannot animate <pointer>[: why]"
};

// RFC 6901: split the pointer (as stored, still escaped) at '/', then unescape each segment (~1 -> '/', then ~0 -> '~').
// Unescaping before the split would turn an escaped ~1 into a separator. "" -> no segment.
std::vector<std::string> splitPointer(std::string_view pointer);
PointerTarget resolvePointer(const asset::ModelData& model, std::string_view pointer);
// The target of one channel: the core paths (node / mesh kinds; weights: node.weights when the node has them, else its
// mesh's), a pointer through resolvePointer plus the component check (per key = output size / (keys x (CUBICSPLINE ? 3 :
// 1)) must equal target.components). A channel with neither a node nor a pointer, or a bad sampler, is Unsupported.
PointerTarget channelTarget(const asset::ModelData& model, const asset::Animation& animation,
                            const asset::AnimationChannel& channel);
// Every channel's target, resolved once per asset: channelTargets(model)[a][c] = channelTarget(model, animations[a],
// animations[a].channels[c]). A renderer keeps it for the asset's lifetime (Task 5 review: resolvePointer splits and
// unescapes the pointer string, and an Unsupported target formats its reason; neither belongs in the per-frame path).
using ChannelTargets = std::vector<std::vector<PointerTarget>>;
ChannelTargets channelTargets(const asset::ModelData& model);

// Base texture slots of MaterialFactors::uv (the order of MaterialCB::uvTransform / bindings.hlsli TEX_* slots).
inline constexpr int kUvSlotBaseColor = 0, kUvSlotMetallicRoughness = 1, kUvSlotNormal = 2, kUvSlotOcclusion = 3,
                     kUvSlotEmissive = 4, kUvSlots = 5;

// Plan F6 Task 5: the animatable values of the rendered material extensions, MaterialFactors::ext offsets.
inline constexpr int kExtClearcoatFactor = 0, kExtClearcoatRoughness = 1, kExtClearcoatNormalScale = 2,
                     kExtSheenColor = 3 /* 3 floats */, kExtSheenRoughness = 6, kExtSpecularFactor = 7,
                     kExtSpecularColor = 8 /* 3 floats */,
                     // Plan F6 Task 6.
                     kExtIridescenceFactor = 11, kExtIridescenceIor = 12, kExtIridescenceThicknessMin = 13,
                     kExtIridescenceThicknessMax = 14, kExtAnisotropyStrength = 15, kExtAnisotropyRotation = 16,
                     // Plan F6 Task 7.
                     kExtTransmissionFactor = 17, kExtDispersion = 18, kExtThicknessFactor = 19,
                     kExtAttenuationDistance = 20, kExtAttenuationColor = 21 /* 3 floats */,
                     // Plan F6 Task 8.
                     kExtDiffuseTransmissionFactor = 24, kExtDiffuseTransmissionColor = 25 /* 3 floats */,
                     kExtValues = 28;
// Extension texture slots of MaterialFactors::extUv (shaders/pbr/material_ext.hlsli TEX_EXT_* order; plan F6 Task 6:
// slot 14 = retroreflectionTexture).
inline constexpr int kExtUvSlots = 15;
// One animatable extension property: its pointer segments, its MaterialFactors::ext offset and size, its schema range
// (the renderer clamps a posed value to it: KHR_animation_pointer values are not range-checked by the loader) and the
// value a NaN gets (the schema default). `texture`: the property belongs to that textureInfo (clearcoatNormalTexture/
// scale), which the material must have.
struct ExtPointerProperty {
    std::string_view extension;
    std::string_view texture; // empty: a property of the extension object
    std::string_view property;
    int offset;
    uint32_t components;
    float minValue, maxValue, defaultValue;
};
std::span<const ExtPointerProperty> extPointerProperties();
// The size of extPointerProperties() (static_assert in Animation.cpp). ModelRenderer::materialExtData keeps one bit per
// property in a uint32_t, so the table holds at most 32 entries (static_assert in Passes.cpp; Task 6 review).
inline constexpr std::size_t kExtPointerPropertyCount = 20;
// Plan F6 Task 6 review (Review Focus 1): the finite maxima of iridescenceIor and iridescenceThicknessMinimum / Maximum.
// The schemas give no maximum, but evalIridescence (shaders/pbr/iridescence.hlsli) computes OPD = 2 x ior x thickness x
// cosTheta2 and cos(m x 2.2e6 x 2 pi x 1e-9 x OPD) in float: 3e38 overflows to inf and cos(inf) = NaN (a black metal).
// With both values at 1e6 the largest cosine argument is about 5.6e10 and phase^2 x var about 1.5e18, all finite, and the
// Fourier terms are already 0 for any film thicker than about 10 um (exp(-phase^2 var) underflows), so the clamp keeps
// the image of every physically meaningful value. The static values (GpuModel) and the posed values (the maxValue
// below) use the same bound; ModelRenderer warns once per material and property.
inline constexpr float kMaxIridescenceIor = 1.0e6f;
inline constexpr float kMaxIridescenceThickness = 1.0e6f; // nm
// Plan F6 Task 7 (Review Focus 1, the same rule): KHR_materials_dispersion `dispersion` and KHR_materials_volume
// `thicknessFactor` have no schema maximum. shaders/pbr/volume.hlsli computes halfSpread = (ior - 1) x 0.025 x
// dispersion (an infinite dispersion with ior 1 gives 0 x inf = NaN iors) and the refracted exit point position +
// direction x thickness x modelScale (an infinite thickness projects to NaN coordinates and an infinite transmission
// distance). 1e6 keeps both finite for any finite ior / scale and is far beyond any meaningful value (dispersion = 20 /
// Abbe number, so 1e6 is an Abbe number of 2e-5; a thickness of 1e6 model units).
inline constexpr float kMaxDispersion = 1.0e6f;
inline constexpr float kMaxThickness = 1.0e6f;
// The TextureRef of extension texture slot `slot` of `m` (an invalid one without the extension).
const asset::TextureRef& extTextureRef(const asset::Material& m, int slot);

// The material values an animation can change (MaterialCB inputs).
struct MaterialFactors {
    asset::Vec4 baseColorFactor{1.0f, 1.0f, 1.0f, 1.0f};
    float metallicFactor = 1.0f;
    float roughnessFactor = 1.0f;
    asset::Vec3 emissiveFactor{0.0f, 0.0f, 0.0f};
    float alphaCutoff = 0.5f;
    float normalScale = 1.0f;       // normalTexture.scale (1 without a normal texture)
    float occlusionStrength = 1.0f; // occlusionTexture.strength (1 without an occlusion texture)
    std::array<asset::TextureTransform, kUvSlots> uv{}; // plan F6 Task 2: KHR_texture_transform of the base slots
    float emissiveStrength = 1.0f; // plan F6 Task 3: KHR_materials_emissive_strength (1 without the extension)
    float ior = 1.5f;              // plan F6 Task 3: KHR_materials_ior (1.5 without the extension)
    // Plan F6 Task 5: the extension values (kExt* offsets; the material's, else the extension defaults) and the
    // extension textures' KHR_texture_transform (MaterialExtCB inputs).
    std::array<float, kExtValues> ext{};
    std::array<asset::TextureTransform, kExtUvSlots> extUv{};
};

// Everything an animation can change.
struct Pose {
    std::vector<asset::Node> nodes;               // TRS / weights of every node
    std::vector<std::vector<float>> meshWeights;  // mesh.weights of every mesh
    std::vector<MaterialFactors> materials;       // plan F4 Task 5: every material's factors
    std::vector<asset::Light> lights;             // KHR_lights_punctual lights (colour, intensity, range, cones)
    std::vector<asset::Camera> cameras;           // projection values
    // Plan F6 Task 3: KHR_node_visibility `visible` of every node (its own value; scene::updatePose propagates the
    // ancestors' rule). 1 = visible.
    std::vector<uint8_t> visible;
};
Pose restPose(const asset::ModelData& model);

// Applies the animations `active` (indices, in the given order: a later one overrides the same property) at `time`
// seconds onto `pose` (which holds the rest pose or a previous frame's values). Every channel goes through channelTarget;
// Unsupported channels are skipped. A pointer channel is interpolated as gltfInterpolator.interpolate does for a
// target.path of "pointer": component-wise, so a pointer to /nodes/{n}/rotation is not slerped or normalized (only
// target.path "rotation" is).
void applyAnimations(const asset::ModelData& model, std::span<const uint32_t> active, double time, bool loop,
                     Pose& pose);
// The same with the targets resolved in advance (`targets` = channelTargets(model) of this model): no pointer is parsed.
void applyAnimations(const asset::ModelData& model, const ChannelTargets& targets, std::span<const uint32_t> active,
                     double time, bool loop, Pose& pose);

// Plan F16 Task 4. The floats of the pose property that `target` names, contiguous; empty for NodeVisible (a bool,
// Pose::visible) and for Unsupported.
std::span<float> poseValues(Pose& pose, const PointerTarget& target);
// Applies one animation at `effectiveTime`, which has to be in [0, animationDuration]: as applyAnimations with loop =
// false, but without wrapTime. An index out of range does nothing.
void applyAnimationAt(const asset::ModelData& model, const ChannelTargets& targets, uint32_t animation, double effectiveTime,
                      Pose& pose);

// --- animation layers (plan F4 Task 7) ----------------------------------------------------------------------------
// A layer plays one animation at its own clip time on a node mask, blended by `weight` over the layers below it. The
// facade's eng::AnimationLayer resolved once per Renderer::setAnimationLayers call (the mask as a per-node bit set).
struct ResolvedLayer {
    uint32_t animation = 0;
    double time = 0.0;  // the layer's clip time in seconds (wrapTime with `loop`)
    bool loop = true;
    float weight = 1.0f; // [0, 1]
    // True when the layer has no mask roots (a full-body layer): it also applies the targets bound to no node
    // (materials, mesh weights through a /meshes pointer, lights / cameras no node references).
    bool fullBody = true;
    std::vector<uint8_t> mask; // per node of the model: 1 = the layer drives it
};
// The mask: every node when `maskRoots` is empty, else the roots and all their descendants; then the subtrees of
// `maskExclude` are removed. Node indices >= model.nodes.size() are ignored (the facade rejects them first).
ResolvedLayer resolveLayer(const asset::ModelData& model, uint32_t animation, double time, bool loop, float weight,
                           std::span<const uint32_t> maskRoots, std::span<const uint32_t> maskExclude);
// Applies `layers` bottom (index 0) to top on `pose` (normally restPose). Per channel of a layer's animation whose
// target lies inside the layer's mask (a node property: that node; a weights channel: its node; a light / camera
// pointer: the first node, in index order, that references the light / camera; anything else: only a fullBody layer):
//   translation, scale, morph weights, material / light / camera values: lerp(current, sampled, weight);
//   rotation: shortest-path slerp from current to sampled by weight, normalized;
//   weight 1 assigns the sampled value exactly; weight 0 skips the layer; a bool (KHR_node_visibility visible, plan
//   F6 Task 3) cannot be interpolated: a layer assigns it when its weight is >= 0.5 and keeps the value below
//   otherwise. A property the layer does not animate keeps the value of the layers below. Unsupported
//   channels are skipped, as in applyAnimations.
void applyLayers(const asset::ModelData& model, std::span<const ResolvedLayer> layers, Pose& pose);
// The same with the targets resolved in advance (`targets` = channelTargets(model)).
void applyLayers(const asset::ModelData& model, const ChannelTargets& targets, std::span<const ResolvedLayer> layers,
                 Pose& pose);

} // namespace eng::scene
