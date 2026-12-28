// Material-extension bindings of the LAYER / TRANS feature groups (plan F6 Task 4, spec K-A): the MaterialExt cbuffer,
// the extension textures and samplers, the frame (space0) and transmission (space1) bindings the groups add. Declared
// only under #if FG_CLEARCOAT_SHEEN_SPEC / FG_TRANSMISSION_VOLUME, so a base key (LAYER0_TRANS0) keeps exactly the
// Task 3 bindings (tests/unit/renderer/test_binding_budget.cpp).
//
// Binding convention (bindings.hlsli): register index unique per space across b / t / s / u. space2 holds the base
// Material cbuffer b0, textures t1..t5 and samplers s6..s10, so MaterialExt takes b11 (the plan's "b1" would collide
// with baseColorTexture t1; shaderc rejects such a pair, shaders/test/bindings_collide.hlsl), then the extension
// textures and samplers follow. space0 (frame) adds t6..t8 after the IBL bindings b0, t1..t3, s4, s5; space1 (lights /
// shadows: b0, b1, t2, s3) adds the transmission target t4 and its sampler s5, and the opaque-caster shadow atlas t6.
//
// Every texture is sampled unconditionally once its task fills the group body (1 x 1 defaults bound for absent
// textures); extFlags.y has one "has texture" bit per slot (Sample-Viewer HAS_*_MAP): without it the shader uses the
// materialInfoShader no-map value. In Task 4 the group bodies are stubs (the base result), so DXC / FXC strip these
// bindings from the reflection until Tasks 5-8 sample them.
#ifndef MATERIAL_EXT_HLSLI
#define MATERIAL_EXT_HLSLI

// Extension texture slots: the index into MaterialExt.uvTransformExt (2 rows each) and texCoordSetsExt.
#define TEX_EXT_CLEARCOAT 0
#define TEX_EXT_CLEARCOAT_ROUGHNESS 1
#define TEX_EXT_CLEARCOAT_NORMAL 2
#define TEX_EXT_SHEEN_COLOR 3
#define TEX_EXT_SHEEN_ROUGHNESS 4
#define TEX_EXT_SPECULAR 5
#define TEX_EXT_SPECULAR_COLOR 6
#define TEX_EXT_IRIDESCENCE 7
#define TEX_EXT_IRIDESCENCE_THICKNESS 8
#define TEX_EXT_ANISOTROPY 9
#define TEX_EXT_TRANSMISSION 10
#define TEX_EXT_THICKNESS 11
#define TEX_EXT_DIFFUSE_TRANSMISSION 12
#define TEX_EXT_DIFFUSE_TRANSMISSION_COLOR 13
#define TEX_EXT_RETROREFLECTION 14 // plan F6 Task 6 (appended: the TRANS slots keep their indices)
#define TEX_EXT_SLOTS 15

// MaterialExt.extFlags.x bits (engine/renderer/GpuModel.h ExtBit): the extension is on for this material.
#define EXT_CLEARCOAT 1u
#define EXT_SHEEN 2u
#define EXT_SPECULAR 4u
#define EXT_IRIDESCENCE 8u
#define EXT_ANISOTROPY 16u
#define EXT_RETROREFLECTION 32u
#define EXT_TRANSMISSION 64u
#define EXT_VOLUME 128u
#define EXT_DISPERSION 256u
#define EXT_DIFFUSE_TRANSMISSION 512u

#if FG_CLEARCOAT_SHEEN_SPEC || FG_TRANSMISSION_VOLUME
cbuffer MaterialExt : register(b11, space2)
{
    uint4 extFlags;              // x = EXT_* bits, y = has-texture bit per TEX_EXT_* slot, z = 1: every slot picks its
                                 // sampler by index (texCoordSetsExt), 0: one sampler per extension; w reserved 0
    float4 clearcoat;            // factor, roughnessFactor, normal scale, -
    float4 sheen;                // colour rgb, roughnessFactor
    float4 specular;             // colour rgb, factor
    float4 iridescence;          // factor, ior, thicknessMin, thicknessMax
    float4 anisotropy;           // strength, rotation, -, -
    float4 transmission;         // factor, dispersion, thicknessFactor, attenuationDistance (0 = infinite)
    float4 attenuation;          // attenuationColor rgb, -
    float4 diffuseTransmission;  // colour rgb, factor
    float4 retroreflection;      // retroreflectionFactor, -, -, - (plan F6 Task 6, README "Extending Materials")
    float4 uvTransformExt[2 * TEX_EXT_SLOTS]; // KHR_texture_transform rows of each extension slot
    uint4 texCoordSetsExt[4];    // per slot, 4 per uint4: the UV input (0 / 1) in bits 0..7, the sampler index (EXT_SAMPLER_*
                                 // below; read when extFlags.z = 1) in bits 8..15
};
#endif

// Plan F10 Task 5: the web targets read the material textures and the lookup tables through these bindings instead of the
// ones below.
#include "material_slots.hlsli"

#if FG_CLEARCOAT_SHEEN_SPEC
#if !PACKED_MATERIAL_TEXTURES
// LAYER: clearcoat x 3, sheen x 2, specular x 2, iridescence x 2, anisotropy x 1, retroreflection x 1 (plan F6 Task 6);
// one sampler per extension, except retroreflection, which shares the anisotropy sampler (16-sampler budget). A material
// whose extension uses several glTF samplers takes the same registers as a list of its distinct samplers instead
// (extFlags.z = 1): its slots pick theirs by index, so the budget holds and no texture gets another one's wrap or filter.
Texture2D<float4> clearcoatTexture : register(t12, space2);
Texture2D<float4> clearcoatRoughnessTexture : register(t13, space2);
Texture2D<float4> clearcoatNormalTexture : register(t14, space2);
Texture2D<float4> sheenColorTexture : register(t15, space2);
Texture2D<float4> sheenRoughnessTexture : register(t16, space2);
Texture2D<float4> specularTexture : register(t17, space2);
Texture2D<float4> specularColorTexture : register(t18, space2);
Texture2D<float4> iridescenceTexture : register(t19, space2);
Texture2D<float4> iridescenceThicknessTexture : register(t20, space2);
Texture2D<float4> anisotropyTexture : register(t21, space2);
Texture2D<float4> retroreflectionTexture : register(t33, space2); // plan F6 Task 6 (anisotropySampler)
SamplerState clearcoatSampler : register(s22, space2);
SamplerState sheenSampler : register(s23, space2);
SamplerState specularSampler : register(s24, space2);
SamplerState iridescenceSampler : register(s25, space2);
SamplerState anisotropySampler : register(s26, space2);
#endif
// Frame: the sheen Charlie IBL (plan F6 Task 5), sampled through envSampler / brdfLutSampler.
TextureCube<float4> charlieEnvTexture : register(t6, space0); // u_CharlieEnvSampler
#if !PACKED_MATERIAL_TEXTURES
Texture2D<float4> charlieLutTexture : register(t7, space0);   // u_CharlieLUT
Texture2D<float4> sheenELutTexture : register(t8, space0);    // u_SheenELUT
#endif
#endif

#if FG_TRANSMISSION_VOLUME
#if !PACKED_MATERIAL_TEXTURES
// TRANS: transmission, thickness (volume), diffuse transmission x 2; the transmission sampler is shared by thickness. Without
// the LAYER group two of its sampler registers are declared too: with them the four textures can have four samplers.
Texture2D<float4> transmissionTexture : register(t27, space2);
Texture2D<float4> thicknessTexture : register(t28, space2);
Texture2D<float4> diffuseTransmissionTexture : register(t29, space2);
Texture2D<float4> diffuseTransmissionColorTexture : register(t30, space2);
SamplerState transmissionSampler : register(s31, space2);
SamplerState diffuseTransmissionSampler : register(s32, space2);
#if !FG_CLEARCOAT_SHEEN_SPEC
SamplerState clearcoatSampler : register(s22, space2);
SamplerState sheenSampler : register(s23, space2);
#endif
#endif
// View / pass: the transmission target (u_TransmissionFramebufferSampler, plan F6 Task 7).
Texture2D<float4> transmissionFramebufferTexture : register(t4, space1);
SamplerState transmissionFramebufferSampler : register(s5, space1);
// The shadow atlas without the casters that transmit light (engine/renderer/Passes.h opaqueAtlas_), read through
// shadowSampler: lights.hlsli shadows the light that passes through the object with it.
Texture2D<float> shadowAtlasOpaque : register(t6, space1);
#endif

// The sampler index of a slot (texCoordSetsExt bits 8..15; engine/renderer/GpuModel.h extSamplers order).
#define EXT_SAMPLER_CLEARCOAT 0u
#define EXT_SAMPLER_SHEEN 1u
#define EXT_SAMPLER_SPECULAR 2u
#define EXT_SAMPLER_IRIDESCENCE 3u
#define EXT_SAMPLER_ANISOTROPY 4u
#define EXT_SAMPLER_TRANSMISSION 5u
#define EXT_SAMPLER_DIFFUSE_TRANSMISSION 6u

#endif // MATERIAL_EXT_HLSLI
