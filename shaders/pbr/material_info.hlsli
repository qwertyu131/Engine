// MaterialInfo and the get*Info functions of the LAYER feature group (plan F6 Task 5; Task 6 adds iridescence,
// anisotropy and retroreflection) and of the TRANS group (plan F6 Task 7: getTransmissionInfo, getVolumeInfo; Task 8:
// getDiffuseTransmissionInfo), ported by value from glTF-Sample-Renderer v1.1.0 (d59d1d6, the
// @khronosgroup/gltf-viewer 1.1.0 bundle of spec K-B):
//   materialInfoShader (material_info.glsl)  struct MaterialInfo, getIorInfo, getSheenInfo, getClearCoatInfo,
//                                            getClearcoatNormal, getSpecularInfo, albedoSheenScalingLUT; plan F6 Task 6:
//                                            getIridescenceInfo, getAnisotropyInfo; plan F6 Task 7: getTransmissionInfo,
//                                            getVolumeInfo; plan F6 Task 8: getDiffuseTransmissionInfo;
//   iblShader          (ibl.glsl)            getSheenSample, getIBLRadianceCharlie; plan F6 Task 6:
//                                            getIBLRadianceAnisotropy;
//   KHR_materials_retroreflection README (KhronosGroup/glTF da88a3b; Sample-Renderer has no retroreflection):
//                                            getRetroreflectionWeight ("Extending Materials").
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
#include "iridescence.hlsli"

#if FG_CLEARCOAT_SHEEN_SPEC || FG_TRANSMISSION_VOLUME

// material_info.glsl struct MaterialInfo (the members the LAYER / TRANS groups use). Members a group does not set keep
// the zero WebGL gives an uninitialised local (pbr.hlsl extColor initialises them so).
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
    // Plan F6 Task 6.
    float iridescenceFactor;
    float iridescenceIor;
    float iridescenceThickness;
    float3 anisotropicT;
    float3 anisotropicB;
    float anisotropyStrength;
    float retroreflectionWeight; // README "Extending Materials" w (0 without the extension)
    // Plan F6 Task 7.
    float transmissionFactor;
    float dispersion;
    float thickness;
    float3 attenuationColor;
    float attenuationDistance; // 0 = infinite (Sample-Renderer's "0 means infinite distance")
    // Plan F6 Task 8.
    float diffuseTransmissionFactor;
    float3 diffuseTransmissionColorFactor;
    float diffuseTransmissionThickness; // pbrShader's local: thickness x the mean model scale (MATERIAL_VOLUME), else 1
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

// material_info.glsl getIorInfo (MATERIAL_IOR = Material.materialFlags2.x, plan F6 Task 3)
MaterialInfo getIorInfo(MaterialInfo info)
{
    const float ior = extParams0.y;
    info.f0_dielectric = pow((ior - 1.0) / (ior + 1.0), 2.0).xxx;
    info.ior = ior;
    return info;
}

#endif // FG_CLEARCOAT_SHEEN_SPEC || FG_TRANSMISSION_VOLUME

#if FG_CLEARCOAT_SHEEN_SPEC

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
    float4 iridescence; // plan F6 Task 6
    float4 iridescenceThickness;
    float4 anisotropy;
    float4 retroreflection;
};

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
    s.iridescence = iridescenceTexture.Sample(iridescenceSampler, textureUVExt(uv0, uv1, TEX_EXT_IRIDESCENCE));
    s.iridescenceThickness =
        iridescenceThicknessTexture.Sample(iridescenceSampler, textureUVExt(uv0, uv1, TEX_EXT_IRIDESCENCE_THICKNESS));
    s.anisotropy = anisotropyTexture.Sample(anisotropySampler, textureUVExt(uv0, uv1, TEX_EXT_ANISOTROPY));
    s.retroreflection =
        retroreflectionTexture.Sample(anisotropySampler, textureUVExt(uv0, uv1, TEX_EXT_RETROREFLECTION));
    return s;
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
    // KHR_materials_clearcoat: the coat has a fixed ior of 1.5, so F0 = ((1.5 - 1) / (1.5 + 1))^2 = 0.04, whatever the base
    // material's KHR_materials_ior is. Sample-Viewer takes that ior here (0.111 for ior 2, NaN for its special value 0).
    info.clearcoatF0 = float3(0.04, 0.04, 0.04);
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

// material_info.glsl getIridescenceInfo (plan F6 Task 6)
MaterialInfo getIridescenceInfo(MaterialInfo info, LayerSamples s)
{
    info.iridescenceFactor = iridescence.x;    // u_IridescenceFactor
    info.iridescenceIor = iridescence.y;       // u_IridescenceIor
    info.iridescenceThickness = iridescence.w; // u_IridescenceThicknessMaximum
    if (hasExtTexture(TEX_EXT_IRIDESCENCE)) // HAS_IRIDESCENCE_MAP
    {
        info.iridescenceFactor *= s.iridescence.r;
    }
    if (hasExtTexture(TEX_EXT_IRIDESCENCE_THICKNESS)) // HAS_IRIDESCENCE_THICKNESS_MAP
    {
        const float thicknessSampled = s.iridescenceThickness.g;
        const float thickness = lerp(iridescence.z, iridescence.w, thicknessSampled);
        info.iridescenceThickness = thickness;
    }
    return info;
}

// material_info.glsl getAnisotropyInfo (plan F6 Task 6). u_Anisotropy = (cos(rotation), sin(rotation), strength)
// (renderer.js); mat2(c, s, -s, c) * d = (c d.x - s d.y, s d.x + c d.y); mat3(t, b, n) * normalize(vec3(d, 0)).
MaterialInfo getAnisotropyInfo(MaterialInfo info, float3 t, float3 b, float3 n, float3 ng, LayerSamples s)
{
    float2 direction = float2(1.0, 0.0);
    float strengthFactor = 1.0;
    if (hasExtTexture(TEX_EXT_ANISOTROPY)) // HAS_ANISOTROPY_MAP
    {
        const float3 anisotropySample = s.anisotropy.xyz;
        direction = anisotropySample.xy * 2.0 - float2(1.0, 1.0);
        strengthFactor = anisotropySample.z;
    }
    const float2 directionRotation = float2(cos(anisotropy.y), sin(anisotropy.y)); // u_Anisotropy.xy
    direction = float2(directionRotation.x * direction.x - directionRotation.y * direction.y,
                       directionRotation.y * direction.x + directionRotation.x * direction.y);
    const float3 d = normalize(float3(direction, 0.0));
    info.anisotropicT = d.x * t + d.y * b + d.z * n;
    info.anisotropicB = cross(ng, info.anisotropicT);
    info.anisotropyStrength = clamp(anisotropy.x * strengthFactor, 0.0, 1.0); // u_Anisotropy.z
    return info;
}

// KHR_materials_retroreflection README "Extending Materials" (plan F6 Task 6): w = retroreflectionFactor *
// retroreflectionTexture.r if the texture is present, retroreflectionFactor otherwise.
float getRetroreflectionWeight(LayerSamples s)
{
    float w = retroreflection.x;
    if (hasExtTexture(TEX_EXT_RETROREFLECTION))
    {
        w *= s.retroreflection.r;
    }
    return w;
}

// ibl.glsl getIBLRadianceAnisotropy (plan F6 Task 6)
float3 getIBLRadianceAnisotropy(float3 n, float3 v, float roughness, float anisotropy, float3 anisotropyDirection)
{
    // (ibl.glsl also computes NdotV and tangentRoughness here; neither is used.)
    const float3 anisotropicTangent = cross(anisotropyDirection, v);
    const float3 anisotropicNormal = cross(anisotropicTangent, anisotropyDirection);
    const float bendFactor = 1.0 - anisotropy * (1.0 - roughness);
    const float bendFactorPow4 = bendFactor * bendFactor * bendFactor * bendFactor;
    const float3 bentNormal = normalize(lerp(anisotropicNormal, n, bendFactorPow4));
    const float lod = roughness * (iblParams.z - 1.0); // float(u_MipCount - 1)
    const float3 reflection = normalize(reflect(-v, bentNormal));
    return getSpecularSample(reflection, lod).rgb;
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

#if FG_TRANSMISSION_VOLUME

// The TRANS group's texture samples (plan F6 Task 7; textures.glsl get<Slot>UV + texture()): transmission and thickness
// through the transmission sampler (the thickness texture shares it, plan F6 Task 4), the diffuse-transmission pair
// through its own (plan F6 Task 8: getDiffuseTransmissionInfo).
struct TransSamples
{
    float4 transmission;
    float4 thickness;
    float4 diffuseTransmission;
    float4 diffuseTransmissionColor;
};

TransSamples sampleTrans(float2 uv0, float2 uv1)
{
    TransSamples s;
    s.transmission = transmissionTexture.Sample(transmissionSampler, textureUVExt(uv0, uv1, TEX_EXT_TRANSMISSION));
    s.thickness = thicknessTexture.Sample(transmissionSampler, textureUVExt(uv0, uv1, TEX_EXT_THICKNESS));
    s.diffuseTransmission = diffuseTransmissionTexture.Sample(diffuseTransmissionSampler,
                                                              textureUVExt(uv0, uv1, TEX_EXT_DIFFUSE_TRANSMISSION));
    s.diffuseTransmissionColor = diffuseTransmissionColorTexture.Sample(
        diffuseTransmissionSampler, textureUVExt(uv0, uv1, TEX_EXT_DIFFUSE_TRANSMISSION_COLOR));
    return s;
}

// material_info.glsl getTransmissionInfo: u_TransmissionFactor (* the map's .r); MATERIAL_DISPERSION: u_Dispersion
// (MaterialExt.transmission.y, 0 without the extension or with r.Material.Dispersion = 0: the EXT_DISPERSION bit).
MaterialInfo getTransmissionInfo(MaterialInfo info, TransSamples s, uint ext)
{
    info.transmissionFactor = transmission.x;
    if (hasExtTexture(TEX_EXT_TRANSMISSION)) // HAS_TRANSMISSION_MAP
    {
        info.transmissionFactor *= s.transmission.r;
    }
    info.dispersion = (ext & EXT_DISPERSION) != 0u ? transmission.y : 0.0;
    return info;
}

// material_info.glsl getVolumeInfo: u_ThicknessFactor (* the map's .g), u_AttenuationColor, u_AttenuationDistance
// (0 = infinite: GpuModel writes 0 for the schema default +inf, as Sample-Renderer's KHR_materials_volume default).
MaterialInfo getVolumeInfo(MaterialInfo info, TransSamples s)
{
    info.thickness = transmission.z;
    info.attenuationColor = attenuation.rgb;
    info.attenuationDistance = transmission.w;
    if (hasExtTexture(TEX_EXT_THICKNESS)) // HAS_THICKNESS_MAP
    {
        info.thickness *= s.thickness.g;
    }
    return info;
}

// material_info.glsl getDiffuseTransmissionInfo (plan F6 Task 8): u_DiffuseTransmissionFactor (* the map's .a),
// u_DiffuseTransmissionColorFactor (* the colour map's .rgb).
MaterialInfo getDiffuseTransmissionInfo(MaterialInfo info, TransSamples s)
{
    info.diffuseTransmissionFactor = diffuseTransmission.w;
    info.diffuseTransmissionColorFactor = diffuseTransmission.rgb;
    if (hasExtTexture(TEX_EXT_DIFFUSE_TRANSMISSION)) // HAS_DIFFUSE_TRANSMISSION_MAP
    {
        info.diffuseTransmissionFactor *= s.diffuseTransmission.a;
    }
    if (hasExtTexture(TEX_EXT_DIFFUSE_TRANSMISSION_COLOR)) // HAS_DIFFUSE_TRANSMISSION_COLOR_MAP
    {
        info.diffuseTransmissionColorFactor *= s.diffuseTransmissionColor.rgb;
    }
    return info;
}

#endif // FG_TRANSMISSION_VOLUME

#endif // MATERIAL_INFO_HLSLI
