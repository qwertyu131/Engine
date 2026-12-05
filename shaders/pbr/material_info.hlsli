// MaterialInfo and the get*Info functions of the LAYER feature group (plan F6 Task 5; Task 6 adds iridescence,
// anisotropy and retroreflection), ported by value from glTF-Sample-Renderer v1.1.0 (d59d1d6, the
// @khronosgroup/gltf-viewer 1.1.0 bundle of spec K-B):
//   materialInfoShader (material_info.glsl)  struct MaterialInfo, getIorInfo, getSheenInfo, getClearCoatInfo,
//                                            getClearcoatNormal, getSpecularInfo, albedoSheenScalingLUT;
//   iblShader          (ibl.glsl)            getSheenSample, getIBLRadianceCharlie;
//   texturesShader     (textures.glsl)       get<Slot>UV: TEXCOORD_n + the KHR_texture_transform matrix of the slot.
// The extension textures are sampled once, unconditionally, in uniform control flow (sampleLayer, the F1 rule:
// implicit-LOD samples outside branches); the functions take the samples as parameters and apply the
// Sample-Viewer HAS_*_MAP rule through the slot's has-texture bit (MaterialExt.extFlags.y): without it the no-map value
// is used, as the GLSL does without the define. The extension's own bit (extFlags.x) replaces its MATERIAL_* define:
// the caller only calls get<X>Info when it is set (pbrShader's #ifdef order kept).
#ifndef MATERIAL_INFO_HLSLI
#define MATERIAL_INFO_HLSLI

#include "../common/bindings.hlsli"
#include "material_ext.hlsli"
#include "brdf_ext.hlsli"

#if FG_CLEARCOAT_SHEEN_SPEC

// material_info.glsl struct MaterialInfo (the members the LAYER group uses).
struct MaterialInfo
{
    float ior;
    float perceptualRoughness;
    float3 f0_dielectric;
    float alphaRoughness;
    float3 f90;
    float3 f90_dielectric;
    float metallic;
    float3 baseColor;
    float sheenRoughnessFactor;
    float3 sheenColorFactor;
    float3 clearcoatF0;
    float3 clearcoatF90;
    float clearcoatFactor;
    float3 clearcoatNormal;
    float clearcoatRoughness;
    float specularWeight;
};

// The LAYER group's texture samples (textures.glsl get<Slot>UV + texture()).
struct LayerSamples
{
    float4 clearcoat;
    float4 clearcoatRoughness;
    float4 clearcoatNormal;
    float4 sheenColor;
    float4 sheenRoughness;
    float4 specular;
    float4 specularColor;
};

// TEXCOORD_n of extension slot `slot` + its KHR_texture_transform rows (textures.glsl get<Slot>UV, u_<Slot>UVSet,
// u_<Slot>UVTransform).
float2 textureUVExt(float2 uv0, float2 uv1, uint slot)
{
    const uint set = texCoordSetsExt[slot >> 2u][slot & 3u];
    const float2 uv = set == 1u ? uv1 : uv0;
    const float4 r0 = uvTransformExt[2u * slot];
    const float4 r1 = uvTransformExt[2u * slot + 1u];
    return float2(dot(r0.xy, uv) + r0.z, dot(r1.xy, uv) + r1.z);
}

bool hasExtTexture(uint slot)
{
    return (extFlags.y & (1u << slot)) != 0u;
}

LayerSamples sampleLayer(float2 uv0, float2 uv1)
{
    LayerSamples s;
    s.clearcoat = clearcoatTexture.Sample(clearcoatSampler, textureUVExt(uv0, uv1, TEX_EXT_CLEARCOAT));
    s.clearcoatRoughness =
        clearcoatRoughnessTexture.Sample(clearcoatSampler, textureUVExt(uv0, uv1, TEX_EXT_CLEARCOAT_ROUGHNESS));
    s.clearcoatNormal =
        clearcoatNormalTexture.Sample(clearcoatSampler, textureUVExt(uv0, uv1, TEX_EXT_CLEARCOAT_NORMAL));
    s.sheenColor = sheenColorTexture.Sample(sheenSampler, textureUVExt(uv0, uv1, TEX_EXT_SHEEN_COLOR));
    s.sheenRoughness = sheenRoughnessTexture.Sample(sheenSampler, textureUVExt(uv0, uv1, TEX_EXT_SHEEN_ROUGHNESS));
    s.specular = specularTexture.Sample(specularSampler, textureUVExt(uv0, uv1, TEX_EXT_SPECULAR));
    s.specularColor = specularColorTexture.Sample(specularSampler, textureUVExt(uv0, uv1, TEX_EXT_SPECULAR_COLOR));
    return s;
}

// material_info.glsl getIorInfo (MATERIAL_IOR = Material.materialFlags2.x, plan F6 Task 3)
MaterialInfo getIorInfo(MaterialInfo info)
{
    const float ior = extParams0.y;
    info.f0_dielectric = pow((ior - 1.0) / (ior + 1.0), 2.0).xxx;
    info.ior = ior;
    return info;
}

// material_info.glsl getSheenInfo
MaterialInfo getSheenInfo(MaterialInfo info, LayerSamples s)
{
    info.sheenColorFactor = sheen.rgb; // u_SheenColorFactor
    info.sheenRoughnessFactor = sheen.w;
    if (hasExtTexture(TEX_EXT_SHEEN_COLOR)) // HAS_SHEEN_COLOR_MAP
    {
        info.sheenColorFactor *= s.sheenColor.rgb;
    }
    if (hasExtTexture(TEX_EXT_SHEEN_ROUGHNESS)) // HAS_SHEEN_ROUGHNESS_MAP
    {
        info.sheenRoughnessFactor *= s.sheenRoughness.a;
    }
    return info;
}

// material_info.glsl getClearcoatNormal: the tangent-space map through mat3(t, b, ng), NOT renormalised (as the
// GLSL); without the map (or a NOT_TRIANGLE primitive without TANGENT: drawFlags bit 1, which drops
// HAS_CLEARCOAT_NORMAL_MAP) the geometric normal ng.
float3 getClearcoatNormal(float3 t, float3 b, float3 ng, LayerSamples s, bool ignoreNormalMap)
{
    if (hasExtTexture(TEX_EXT_CLEARCOAT_NORMAL) && !ignoreNormalMap)
    {
        float3 n = s.clearcoatNormal.rgb * 2.0 - 1.0;
        n *= float3(clearcoat.z, clearcoat.z, 1.0); // u_ClearcoatNormalScale
        n = normalize(n);
        return n.x * t + n.y * b + n.z * ng;
    }
    return ng;
}

// material_info.glsl getClearCoatInfo
MaterialInfo getClearCoatInfo(MaterialInfo info, float3 t, float3 b, float3 ng, LayerSamples s, bool ignoreNormalMap)
{
    info.clearcoatFactor = clearcoat.x; // u_ClearcoatFactor
    info.clearcoatRoughness = clearcoat.y; // u_ClearcoatRoughnessFactor
    info.clearcoatF0 = pow((info.ior - 1.0) / (info.ior + 1.0), 2.0).xxx;
    info.clearcoatF90 = float3(1.0, 1.0, 1.0);
    if (hasExtTexture(TEX_EXT_CLEARCOAT)) // HAS_CLEARCOAT_MAP
    {
        info.clearcoatFactor *= s.clearcoat.r;
    }
    if (hasExtTexture(TEX_EXT_CLEARCOAT_ROUGHNESS)) // HAS_CLEARCOAT_ROUGHNESS_MAP
    {
        info.clearcoatRoughness *= s.clearcoatRoughness.g;
    }
    info.clearcoatNormal = getClearcoatNormal(t, b, ng, s, ignoreNormalMap);
    info.clearcoatRoughness = clamp(info.clearcoatRoughness, 0.0, 1.0);
    return info;
}

// material_info.glsl getSpecularInfo
MaterialInfo getSpecularInfo(MaterialInfo info, LayerSamples s)
{
    float4 specularTex = float4(1.0, 1.0, 1.0, 1.0);
    if (hasExtTexture(TEX_EXT_SPECULAR)) // HAS_SPECULAR_MAP
    {
        specularTex.a = s.specular.a;
    }
    if (hasExtTexture(TEX_EXT_SPECULAR_COLOR)) // HAS_SPECULAR_COLOR_MAP
    {
        specularTex.rgb = s.specularColor.rgb;
    }
    // u_KHR_materials_specular_specularColorFactor / _specularFactor
    info.f0_dielectric = min(info.f0_dielectric * specular.rgb * specularTex.rgb, float3(1.0, 1.0, 1.0));
    info.specularWeight = specular.w * specularTex.a;
    info.f90_dielectric = info.specularWeight.xxx;
    return info;
}

// material_info.glsl albedoSheenScalingLUT: texture(u_SheenELUT, ...).r. The LUT has one level, so the explicit-LOD
// sample equals texture() and is legal in the light loop.
float albedoSheenScalingLUT(float NdotV, float sheenRoughnessFactor)
{
    return sheenELutTexture.SampleLevel(brdfLutSampler, float2(NdotV, sheenRoughnessFactor), 0.0).r;
}

// ibl.glsl getSheenSample
float4 getSheenSample(float3 reflection, float lod)
{
    float4 textureSample = charlieEnvTexture.SampleLevel(envSampler, envDirection(reflection), lod);
    textureSample.rgb *= iblParams.y; // u_EnvIntensity
    return textureSample;
}

// ibl.glsl getIBLRadianceCharlie (u_CharlieLUT .b through the LUT sampler, one level: SampleLevel 0 = texture())
float3 getIBLRadianceCharlie(float3 n, float3 v, float sheenRoughness, float3 sheenColor)
{
    const float NdotV = clampedDot(n, v);
    const float lod = sheenRoughness * (iblParams.z - 1.0); // float(u_MipCount - 1)
    const float3 reflection = normalize(reflect(-v, n));
    const float2 brdfSamplePoint = clamp(float2(NdotV, sheenRoughness), float2(0.0, 0.0), float2(1.0, 1.0));
    const float brdf = charlieLutTexture.SampleLevel(brdfLutSampler, brdfSamplePoint, 0.0).b;
    const float4 sheenSample = getSheenSample(reflection, lod);
    const float3 sheenLight = sheenSample.rgb;
    return sheenLight * sheenColor * brdf;
}

#endif // FG_CLEARCOAT_SHEEN_SPEC

#endif // MATERIAL_INFO_HLSLI
