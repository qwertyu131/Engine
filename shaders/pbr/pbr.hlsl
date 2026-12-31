// glTF 2.0 core metal-roughness PBR (plan F1 Task 4, spec 5.4 / K-A / K-B).
// One source for all 7 shaderc targets. Matches Khronos glTF-Sample-Viewer (@khronosgroup/gltf-viewer
// 1.1.0, primitive.vert + pbr.frag) with USE_IBL, TONEMAP_KHR_PBR_NEUTRAL and USE_PUNCTUAL (plan F3 Task 7:
// shaders/pbr/lights.hlsli; the space-1 light list is empty when punctual lights are off, as for the K-B references).
//
// Permutations (shaders/pbr/permutations.json): TIER=0|1|2 x FG_SKIN x FG_MORPH x FG_UNLIT (plan F6 Task 3: UNLIT1 for a
// KHR_materials_unlit material, pbrShader MATERIAL_UNLIT).
// Plan F6 Task 4: x FG_CLEARCOAT_SHEEN_SPEC (key LAYER) x FG_TRANSMISSION_VOLUME (key TRANS), FG_UNLIT excluding both
// ("exclusive"); their bindings are shaders/pbr/material_ext.hlsli. Plan F6 Task 5: the LAYER body (extColor below:
// pbrShader with MATERIAL_IOR / SPECULAR / CLEARCOAT / SHEEN, material_info.hlsli, brdf_ext.hlsli,
// lights.hlsli punctualLightingExt); Task 6 adds MATERIAL_IRIDESCENCE / ANISOTROPY (iridescence.hlsli) and
// KHR_materials_retroreflection (README). Plan F6 Task 7: the TRANS body (extColor below: pbrShader with
// MATERIAL_TRANSMISSION / VOLUME / DISPERSION, volume.hlsli, the transmission target of engine/renderer/Transmission.h)
// and LINEAR_OUTPUT (Frame.frameFlags.w = 1: no exposure, tonemap or gamma, the transmission pass). Plan F6 Task 8:
// MATERIAL_DIFFUSE_TRANSMISSION (getDiffuseTransmissionInfo, the IBL term getDiffuseLight(-n), the punctual
// diffuse_btdf).
// Plan F8 Task 7: x FG_INSTANCED (key INST, bindings.hlsli OBJECT_WORLD): the vertex stage only.
// Plan F10 Task 5: PACKED_MATERIAL_TEXTURES (material_slots.hlsli), a define of the web targets, not an axis.
// Plan F10 Task 14b: SINGLE_LIGHTING_COPY, the same kind of define: PSMain calls litColor once.
// alphaMode, double-sided, texture-coordinate sets and KHR_texture_transform are uniforms
// (Material cbuffer), not defines, to stay within K-A's <= 64 variants per backend.
#include "../common/bindings.hlsli"
#include "material_ext.hlsli"
#include "../common/vertex.hlsli"
#include "../common/skin.hlsli"
#include "../common/morph.hlsli"
#include "../common/brdf.hlsli"
#include "lights.hlsli"
#include "volume.hlsli"
#include "../post/tonemap.hlsl"

// ----------------------------------------------------------------------------------------------
// Vertex stage (Sample-Viewer primitive.vert)
// ----------------------------------------------------------------------------------------------
VSOutput VSMain(VSInput input)
{
    const MorphDelta morph = morphDelta(input);
    float4 position = float4(input.position + morph.position, 1.0);
    float3 normal = input.normal + morph.normal;
    float3 tangent = input.tangent.xyz + morph.tangent;
#if FG_SKIN
    const float4x4 skin = skinMatrix(input, 0u);
    const float4x4 skinNormal = skinMatrix(input, 1u);
    position = mul(skin, position);
    normal = mul((float3x3)skinNormal, normal);
    tangent = mul((float3x3)skin, tangent);
#endif
    normal = normalize(normal);
    tangent = normalize(tangent);

    const float4 worldPos = mul(OBJECT_WORLD, position);
    VSOutput o;
    o.position = mul(viewProj, worldPos);
    o.worldPosition = worldPos.xyz / worldPos.w;
    o.normalW = normalize(mul(OBJECT_NORMAL_MATRIX, float4(normal, 0.0)).xyz);
    o.tangentW = normalize(mul(OBJECT_WORLD, float4(tangent, 0.0)).xyz);
    o.bitangentW = cross(o.normalW, o.tangentW) * input.tangent.w;
    o.uv0 = input.uv0 + morph.uv0; // plan F4 Task 4: TEXCOORD_0 / 1 and COLOR_0 morph deltas (zero without them)
    o.uv1 = input.uv1 + morph.uv1;
    o.color = morphColor(input.color, morph);
    o.drawFlags = morphInfo.w;
    return o;
}

// ----------------------------------------------------------------------------------------------
// Fragment stage (Sample-Viewer pbr.frag)
// ----------------------------------------------------------------------------------------------

// TEXCOORD_n selection + KHR_texture_transform for material texture `slot`.
float2 textureUV(VSOutput input, uint slot, uint texCoordSet)
{
    float2 uv = input.uv0;
    if (texCoordSet == 1u)
    {
        uv = input.uv1;
    }
    const float4 r0 = uvTransform[2u * slot];
    const float4 r1 = uvTransform[2u * slot + 1u];
    return float2(dot(r0.xy, uv) + r0.z, dot(r1.xy, uv) + r1.z);
}

#if FG_CLEARCOAT_SHEEN_SPEC || FG_TRANSMISSION_VOLUME
// Plan F6 Task 5 / 6: the IBL metal and dielectric BRDFs of pbrShader for a view direction `v` (USE_IBL:
// f_specular_* from getIBLRadianceAnisotropy (MATERIAL_ANISOTROPY) or getIBLRadianceGGX, the GGX Fresnels, the
// iridescence mix). The Fresnels depend on v only through N.V; the caller passes them, so the retroreflective variant
// (V_retro, N.V_retro = N.V) reuses them and its only new samples are explicit-LOD ones.
void iblMetalDielectric(float3 n, float3 v, MaterialInfo mi, uint ext, float3 f_diffuse, float3 f_metal_fresnel_ibl,
                        float3 f_dielectric_fresnel_ibl, float3 iridescenceFresnel_dielectric,
                        float3 iridescenceFresnel_metallic, out float3 f_metal_brdf_ibl, out float3 f_dielectric_brdf_ibl)
{
    float3 f_specular_metal;
#if FG_CLEARCOAT_SHEEN_SPEC
    [branch] if ((ext & EXT_ANISOTROPY) != 0u)
    {
        f_specular_metal =
            getIBLRadianceAnisotropy(n, v, mi.perceptualRoughness, mi.anisotropyStrength, mi.anisotropicB);
    }
    else
#endif
    {
        f_specular_metal = getIBLRadianceGGX(n, v, mi.perceptualRoughness);
    }
    const float3 f_specular_dielectric = f_specular_metal;
    f_metal_brdf_ibl = f_metal_fresnel_ibl * f_specular_metal;
    f_dielectric_brdf_ibl = lerp(f_diffuse, f_specular_dielectric, f_dielectric_fresnel_ibl);
#if FG_CLEARCOAT_SHEEN_SPEC
    [branch] if ((ext & EXT_IRIDESCENCE) != 0u)
    {
        f_metal_brdf_ibl =
            lerp(f_metal_brdf_ibl, f_specular_metal * iridescenceFresnel_metallic, mi.iridescenceFactor);
        f_dielectric_brdf_ibl = lerp(f_dielectric_brdf_ibl,
                                     rgb_mix(f_diffuse, f_specular_dielectric, iridescenceFresnel_dielectric),
                                     mi.iridescenceFactor);
    }
#endif
}

// Plan F6 Task 5 / 6 / 7: pbrShader main() from MaterialInfo to the punctual loop for the LAYER and TRANS groups. The
// getXInfo calls run in pbrShader's order (ior, metallic-roughness, sheen, clearcoat, specular, transmission, volume,
// iridescence, anisotropy), each only with its extension's bit (MaterialExt.extFlags.x, the MATERIAL_* define) and
// only in the group that has it; then the iridescence Fresnels, the IBL terms (f_diffuse, MATERIAL_TRANSMISSION:
// f_diffuse = mix(f_diffuse, getIBLVolumeRefraction(...), transmissionFactor), f_specular_*, the GGX Fresnels, the
// iridescence mix, clearcoat_brdf =
// getIBLRadianceGGX(clearcoatNormal), f_sheen = getIBLRadianceCharlie, albedoSheenScaling from u_SheenELUT),
// color = f_sheen + mix(dielectric, metal, metallic) * albedoSheenScaling, mixed with clearcoat_brdf by
// clearcoatFactor * clearcoatFresnel, occlusion, the punctual loop. `ccWeight` returns clearcoatFactor *
// clearcoatFresnel for the emissive term (f_emissive * (1 - ccWeight)).
// KHR_materials_retroreflection (registry README at KhronosGroup/glTF da88a3b; no Sample-Viewer code):
//   [Retroreflection] metal_brdf_blended = mix(metal_brdf, metal_brdf_retro, w), dielectric_brdf_blended =
//   mix(dielectric_brdf, dielectric_brdf_retro, w), material = mix(dielectric_brdf_blended, metal_brdf_blended,
//   metallic); [Interaction with other extensions] applied after anisotropy / iridescence / specular replace the BRDFs,
//   not to clearcoat or sheen ([Discussion]); [Implementation] the retroreflective variant is f(L, reflect(-V, N)):
//   "All intermediate quantities derived from V, including the half vector H and Fresnel terms, are evaluated using
//   V_retro". The image-based term is the same BRDF integrated over L, so it is evaluated with V_retro too (derived from
//   that sentence; the README does not name IBL): getIBLRadiance*(n, V_retro), Fresnels at N.V_retro = N.V.
//   Derived, accepted by the plan owner (plan F6 decision answer 1, 2026-12-05: Option A, keep the image-based term;
//   checked by own goldens and test_scene_extensions "the image-based term alone", retroreflection_ibl.gltf).
float3 extColor(VSOutput input, float3 n, float3 t, float3 b, float3 ng, float3 v, float3 baseColor, float metallic,
                float perceptualRoughness, float ao,
#if FG_CLEARCOAT_SHEEN_SPEC
                LayerSamples ls,
#endif
#if FG_TRANSMISSION_VOLUME
                TransSamples ts,
#endif
                out float3 ccWeight)
{
    const uint ext = extFlags.x;
    MaterialInfo mi;
    mi.baseColor = baseColor;
    mi.ior = 1.5;
    mi.f0_dielectric = float3(0.04, 0.04, 0.04);
    mi.specularWeight = 1.0;
    mi.f90 = float3(1.0, 1.0, 1.0);
    mi.f90_dielectric = mi.f90;
    mi.sheenRoughnessFactor = 0.0;
    mi.sheenColorFactor = float3(0.0, 0.0, 0.0);
    mi.clearcoatF0 = float3(0.0, 0.0, 0.0);
    mi.clearcoatF90 = float3(1.0, 1.0, 1.0);
    mi.clearcoatFactor = 0.0;
    mi.clearcoatNormal = ng;
    mi.clearcoatRoughness = 0.0;
    mi.iridescenceFactor = 0.0;
    mi.iridescenceIor = 1.3;
    mi.iridescenceThickness = 0.0;
    mi.anisotropicT = t;
    mi.anisotropicB = b;
    mi.anisotropyStrength = 0.0;
    mi.retroreflectionWeight = 0.0;
    mi.transmissionFactor = 0.0; // plan F6 Task 7 (the WebGL zero of an unset member)
    mi.dispersion = 0.0;
    mi.thickness = 0.0;
    mi.attenuationColor = float3(0.0, 0.0, 0.0);
    mi.attenuationDistance = 0.0;
    mi.diffuseTransmissionFactor = 0.0; // plan F6 Task 8
    mi.diffuseTransmissionColorFactor = float3(0.0, 0.0, 0.0);
    mi.diffuseTransmissionThickness = 1.0; // pbrShader: float diffuseTransmissionThickness = 1.0
    if (materialFlags2.x != 0u) // MATERIAL_IOR (plan F6 Task 3 bit, with r.Material.Ior)
    {
        mi = getIorInfo(mi);
    }
    mi.metallic = metallic; // getMetallicRoughnessInfo (sampled by PSMain)
    mi.perceptualRoughness = perceptualRoughness;
#if FG_CLEARCOAT_SHEEN_SPEC
    if ((ext & EXT_SHEEN) != 0u)
    {
        mi = getSheenInfo(mi, ls);
    }
    if ((ext & EXT_CLEARCOAT) != 0u)
    {
        mi = getClearCoatInfo(mi, t, b, ng, ls, (input.drawFlags & 2u) != 0u);
    }
    if ((ext & EXT_SPECULAR) != 0u)
    {
        mi = getSpecularInfo(mi, ls);
    }
#endif
#if FG_TRANSMISSION_VOLUME
    if ((ext & EXT_TRANSMISSION) != 0u)
    {
        mi = getTransmissionInfo(mi, ts, ext);
    }
    if ((ext & EXT_VOLUME) != 0u)
    {
        mi = getVolumeInfo(mi, ts);
    }
    // pbrShader calls getDiffuseTransmissionInfo after getIridescenceInfo; the two set disjoint members, so the order
    // within the TRANS block is equivalent.
    if ((ext & EXT_DIFFUSE_TRANSMISSION) != 0u)
    {
        mi = getDiffuseTransmissionInfo(mi, ts);
        if ((ext & EXT_VOLUME) != 0u)
        {
            // pbrShader: diffuseTransmissionThickness = thickness * (|M[0].xyz| + |M[1].xyz| + |M[2].xyz|) / 3 (the
            // columns of u_ModelMatrix = Object.world).
            const float3 c0 = float3(world[0][0], world[1][0], world[2][0]);
            const float3 c1 = float3(world[0][1], world[1][1], world[2][1]);
            const float3 c2 = float3(world[0][2], world[1][2], world[2][2]);
            mi.diffuseTransmissionThickness = mi.thickness * (length(c0) + length(c1) + length(c2)) / 3.0;
        }
    }
#endif
#if FG_CLEARCOAT_SHEEN_SPEC
    if ((ext & EXT_IRIDESCENCE) != 0u)
    {
        mi = getIridescenceInfo(mi, ls);
    }
    if ((ext & EXT_ANISOTROPY) != 0u)
    {
        mi = getAnisotropyInfo(mi, t, b, n, ng, ls);
    }
    if ((ext & EXT_RETROREFLECTION) != 0u)
    {
        mi.retroreflectionWeight = getRetroreflectionWeight(ls);
    }
#endif
    mi.perceptualRoughness = clamp(mi.perceptualRoughness, 0.0, 1.0);
    mi.metallic = clamp(mi.metallic, 0.0, 1.0);
    mi.alphaRoughness = mi.perceptualRoughness * mi.perceptualRoughness;

    const float NdotV = clampedDot(n, v);
    float3 iridescenceFresnel_dielectric = float3(0.0, 0.0, 0.0);
    float3 iridescenceFresnel_metallic = float3(0.0, 0.0, 0.0);
#if FG_CLEARCOAT_SHEEN_SPEC
    [branch] if ((ext & EXT_IRIDESCENCE) != 0u)
    {
        iridescenceFresnel_dielectric =
            evalIridescence(1.0, mi.iridescenceIor, NdotV, mi.iridescenceThickness, mi.f0_dielectric);
        iridescenceFresnel_metallic = evalIridescence(1.0, mi.iridescenceIor, NdotV, mi.iridescenceThickness, baseColor);
        if (mi.iridescenceThickness == 0.0)
        {
            mi.iridescenceFactor = 0.0;
        }
    }
#endif
    float clearcoatFactor = 0.0;
    float3 clearcoatFresnel = float3(0.0, 0.0, 0.0);
#if FG_CLEARCOAT_SHEEN_SPEC
    if ((ext & EXT_CLEARCOAT) != 0u)
    {
        clearcoatFactor = mi.clearcoatFactor;
        clearcoatFresnel = F_Schlick(mi.clearcoatF0, mi.clearcoatF90, clampedDot(mi.clearcoatNormal, v));
    }
#endif

    // USE_IBL
#if FG_TRANSMISSION_VOLUME
    float3 f_diffuse = getDiffuseLight(n) * baseColor;
    [branch] if ((ext & EXT_DIFFUSE_TRANSMISSION) != 0u) // MATERIAL_DIFFUSE_TRANSMISSION (plan F6 Task 8)
    {
        // pbrShader: the IBL light from behind (getDiffuseLight(-n)) times the diffuse-transmission colour (no base
        // colour factor: the module's code, not "colour x base colour"), attenuated by the volume over
        // diffuseTransmissionThickness, mixed into f_diffuse by diffuseTransmissionFactor.
        float3 diffuseTransmissionIBL = getDiffuseLight(-n) * mi.diffuseTransmissionColorFactor;
        if ((ext & EXT_VOLUME) != 0u)
        {
            diffuseTransmissionIBL = applyVolumeAttenuation(diffuseTransmissionIBL, mi.diffuseTransmissionThickness,
                                                            mi.attenuationColor, mi.attenuationDistance);
        }
        f_diffuse = lerp(f_diffuse, diffuseTransmissionIBL, mi.diffuseTransmissionFactor);
    }
    [branch] if ((ext & EXT_TRANSMISSION) != 0u) // MATERIAL_TRANSMISSION (u_ModelMatrix = Object.world)
    {
        const float3 f_specular_transmission = getIBLVolumeRefraction(
            n, v, mi.perceptualRoughness, baseColor, mi.f0_dielectric, mi.f90, input.worldPosition, world, mi.ior,
            mi.thickness, mi.attenuationColor, mi.attenuationDistance, mi.dispersion);
        f_diffuse = lerp(f_diffuse, f_specular_transmission, mi.transmissionFactor);
    }
#else
    const float3 f_diffuse = getDiffuseLight(n) * baseColor;
#endif
    const float3 f_metal_fresnel_ibl = getIBLGGXFresnel(n, v, mi.perceptualRoughness, baseColor, 1.0);
    const float3 f_dielectric_fresnel_ibl =
        getIBLGGXFresnel(n, v, mi.perceptualRoughness, mi.f0_dielectric, mi.specularWeight);
    float3 f_metal_brdf_ibl, f_dielectric_brdf_ibl;
    iblMetalDielectric(n, v, mi, ext, f_diffuse, f_metal_fresnel_ibl, f_dielectric_fresnel_ibl,
                       iridescenceFresnel_dielectric, iridescenceFresnel_metallic, f_metal_brdf_ibl,
                       f_dielectric_brdf_ibl);
#if FG_CLEARCOAT_SHEEN_SPEC
    [branch] if (mi.retroreflectionWeight != 0.0)
    {
        const float3 vRetro = 2.0 * n * dot(v, n) - v; // README [Implementation] V_retro = 2 N (V.N) - V
        float3 retroMetal, retroDielectric;
        iblMetalDielectric(n, vRetro, mi, ext, f_diffuse, f_metal_fresnel_ibl, f_dielectric_fresnel_ibl,
                           iridescenceFresnel_dielectric, iridescenceFresnel_metallic, retroMetal, retroDielectric);
        f_metal_brdf_ibl = lerp(f_metal_brdf_ibl, retroMetal, mi.retroreflectionWeight);
        f_dielectric_brdf_ibl = lerp(f_dielectric_brdf_ibl, retroDielectric, mi.retroreflectionWeight);
    }
    float3 clearcoat_brdf = float3(0.0, 0.0, 0.0);
    [branch] if ((ext & EXT_CLEARCOAT) != 0u)
    {
        clearcoat_brdf = getIBLRadianceGGX(mi.clearcoatNormal, v, mi.clearcoatRoughness);
    }
    float3 f_sheen = float3(0.0, 0.0, 0.0);
    float albedoSheenScaling = 1.0;
    [branch] if ((ext & EXT_SHEEN) != 0u)
    {
        f_sheen = getIBLRadianceCharlie(n, v, mi.sheenRoughnessFactor, mi.sheenColorFactor);
        albedoSheenScaling = 1.0 - max3(mi.sheenColorFactor) * albedoSheenScalingLUT(NdotV, mi.sheenRoughnessFactor);
    }
#else
    const float3 clearcoat_brdf = float3(0.0, 0.0, 0.0);
    const float3 f_sheen = float3(0.0, 0.0, 0.0);
    const float albedoSheenScaling = 1.0;
#endif
    float3 color = lerp(f_dielectric_brdf_ibl, f_metal_brdf_ibl, mi.metallic);
    color = f_sheen + color * albedoSheenScaling;
    color = lerp(color, clearcoat_brdf, clearcoatFactor * clearcoatFresnel);
    // HAS_OCCLUSION_MAP (the white default gives ao = 1: no change)
    color = color * (1.0 + pbrParams.w * (ao - 1.0));

    // USE_PUNCTUAL
    [branch] if (lightInfo.x != 0u)
    {
        color += punctualLightingExt(input.position.xy, input.worldPosition, n, ng, v, mi, clearcoatFactor, clearcoatFresnel,
                                     iridescenceFresnel_dielectric, iridescenceFresnel_metallic);
    }
    ccWeight = clearcoatFactor * clearcoatFresnel;
    return color;
}
#endif

// IBL (USE_IBL) + occlusion + USE_PUNCTUAL of pbr.frag with materialInfo.f0_dielectric = f0Dielectric and
// specularWeight 1 (plan F6 Task 3: KHR_materials_ior changes f0Dielectric).
float3 litColor(VSOutput input, float3 n, float3 ng, float3 v, float3 baseColor, float metallic, float perceptualRoughness,
                float ao, float3 f0Dielectric)
{
    const float specularWeight = 1.0;
    // IBL (USE_IBL).
    const float3 f_diffuse = getDiffuseLight(n) * baseColor;
    const float3 f_specular = getIBLRadianceGGX(n, v, perceptualRoughness);
    const float3 f_metal_fresnel_ibl = getIBLGGXFresnel(n, v, perceptualRoughness, baseColor, 1.0);
    const float3 f_metal_brdf_ibl = f_metal_fresnel_ibl * f_specular;
    const float3 f_dielectric_fresnel_ibl = getIBLGGXFresnel(n, v, perceptualRoughness, f0Dielectric, specularWeight);
    const float3 f_dielectric_brdf_ibl = lerp(f_diffuse, f_specular, f_dielectric_fresnel_ibl);
    float3 color = lerp(f_dielectric_brdf_ibl, f_metal_brdf_ibl, metallic);

    // Occlusion applies to the IBL term only.
    color = color * (1.0 + pbrParams.w * (ao - 1.0));

    // USE_PUNCTUAL (pbr.frag): every light of this draw's space-1 list (none in reference mode unless
    // r.ReferenceMode.Punctual), times its shadow visibility in normal mode (lights.hlsli).
    const float alphaRoughness = perceptualRoughness * perceptualRoughness;
    [branch] if (lightInfo.x != 0u)
    {
        color += punctualLighting(input.position.xy, input.worldPosition, n, ng, v, baseColor, metallic, alphaRoughness, f0Dielectric,
                                  specularWeight);
    }
    return color;
}

float4 PSMain(VSOutput input, bool frontFacing : SV_IsFrontFace) : SV_Target0
{
    // getBaseColor(): factor * texture * COLOR_0.
    float4 baseColor = baseColorFactor *
                       SAMPLE_MATERIAL(TEX_BASE_COLOR, baseColor, textureUV(input, TEX_BASE_COLOR, texCoordSets.x)) *
                       input.color;
    const uint alphaMode = materialFlags.x;
    if (alphaMode == 0u)
    {
        baseColor.a = 1.0; // OPAQUE
    }

    float3 color;
#if FG_UNLIT
    // KHR_materials_unlit: base color only (still tonemapped, as Sample-Viewer).
    color = baseColor.rgb;
    // MATERIAL_UNLIT ignores the NOT_TRIANGLE flags; drawFlags is still read (bit 31 is never set) so every permutation
    // keeps the vertex stage's DRAWFLAGS output matched by a pixel-stage input (Vulkan interface check).
    if ((input.drawFlags & 0x80000000u) != 0u)
    {
        discard;
    }
#else
    const float3 v = normalize(cameraPosition.xyz - input.worldPosition);

    // getNormalInfo() with vertex TBN (MikkTSpace tangents, tangent.w = bitangent sign).
    float3 t = normalize(input.tangentW);
    float3 b = normalize(input.bitangentW);
    float3 ng = normalize(input.normalW);
    // Derivatives in uniform control flow (WGSL / GLSL rule): taken for every draw, used for drawFlags bit 2.
    const float3 fn = cross(ddx(input.worldPosition), ddy(input.worldPosition));
    if ((input.drawFlags & 4u) != 0u)
    {
        // Skinned / morphed without NORMAL (plan F4 Task 6): getNormalInfo without HAS_NORMAL_VEC3, the deformed face
        // normal cross(dFdx(v_Position), dFdy(v_Position)), which faces the viewer (GL window y up; here oriented
        // towards the camera, so the framebuffer's y direction does not matter), then flipped for back faces below.
        if (dot(fn, fn) > 1e-30)
        {
            const float3 f = normalize(fn);
            ng = dot(f, cameraPosition.xyz - input.worldPosition) < 0.0 ? -f : f;
        }
    }
    if (!frontFacing)
    {
        // Double-sided back faces see the flipped frame; single-sided back faces are culled.
        t = -t;
        b = -b;
        ng = -ng;
    }
    const float3 normalSample =
        SAMPLE_MATERIAL(TEX_NORMAL, normal, textureUV(input, TEX_NORMAL, texCoordSets.z)).rgb;
    float3 n = ng;
    if (materialFlags.z != 0u && (input.drawFlags & 2u) == 0u)
    {
        const float normalScale = pbrParams.z;
        const float3 ntex = normalize((normalSample * 2.0 - 1.0) * float3(normalScale, normalScale, 1.0));
        n = normalize(ntex.x * t + ntex.y * b + ntex.z * ng); // mat3(t, b, ng) * ntex
    }

    // getMetallicRoughnessInfo(): B = metal, G = rough.
    const float4 mrSample = SAMPLE_MATERIAL(TEX_METALLIC_ROUGHNESS, metallicRoughness,
                                            textureUV(input, TEX_METALLIC_ROUGHNESS, texCoordSets.y));
    const float metallic = clamp(pbrParams.x * mrSample.b, 0.0, 1.0);
    const float perceptualRoughness = clamp(pbrParams.y * mrSample.g, 0.0, 1.0);

#if FG_CLEARCOAT_SHEEN_SPEC
    // LAYER group (plan F6 Task 5): every extension texture sampled here, in uniform control flow.
    const LayerSamples layerSamples = sampleLayer(input.uv0, input.uv1);
#endif
#if FG_TRANSMISSION_VOLUME
    // TRANS group (plan F6 Task 7): every TRANS texture sampled here, in uniform control flow.
    const TransSamples transSamples = sampleTrans(input.uv0, input.uv1);
#endif

    // Occlusion applies to the IBL term only (sampled here, in uniform control flow, for both branches below).
    float ao = SAMPLE_MATERIAL(TEX_OCCLUSION, occlusion, textureUV(input, TEX_OCCLUSION, texCoordSets.w)).r;
#if TIER >= 1
    // Plan F8 Task 10: the occlusion made from the depth of the opaque draws, so not for BLEND.
    [branch] if ((featureFlags.x & FEATURE_SSAO) != 0u && materialFlags.x != 2u)
    {
        ao = min(ao, ssaoTexture.SampleLevel(shadowSampler, input.position.xy * aoScale.xy, 0.0).r);
    }
#endif
    // materialInfo.f0_dielectric = vec3(0.04) (ior 1.5); plan F6 Task 3: KHR_materials_ior, materialInfoShader
    // getIorInfo: f0_dielectric = vec3(pow((u_Ior - 1.0) / (u_Ior + 1.0), 2.0)). A uniform branch with the lighting in
    // both arms: the arm without the extension passes the constant, so its code (and every F2-F5 render) stays as the
    // compiler folded it before (a variable f0 changed the FXC result of TextureCoordinateTest).
    // The web targets have no such older renders, and there the second copy of the light and shadow loops more than doubles the
    // link time (WebGL2 in Firefox: 8 to 12 s against 3 s, plan F10 Task 14): one copy with a variable f0.
#if FG_CLEARCOAT_SHEEN_SPEC || FG_TRANSMISSION_VOLUME
    float3 ccWeight = float3(0.0, 0.0, 0.0); // clearcoatFactor * clearcoatFresnel (plan F6 Task 5)
    color = extColor(input, n, t, b, ng, v, baseColor.rgb, metallic, perceptualRoughness, ao,
#if FG_CLEARCOAT_SHEEN_SPEC
                     layerSamples,
#endif
#if FG_TRANSMISSION_VOLUME
                     transSamples,
#endif
                     ccWeight);
#elif SINGLE_LIGHTING_COPY
    float3 f0Dielectric = float3(0.04, 0.04, 0.04);
    if (materialFlags2.x != 0u)
    {
        const float ior = extParams0.y;
        f0Dielectric = pow((ior - 1.0) / (ior + 1.0), 2.0).xxx;
    }
    color = litColor(input, n, ng, v, baseColor.rgb, metallic, perceptualRoughness, ao, f0Dielectric);
#else
    [branch] if (materialFlags2.x != 0u)
    {
        const float ior = extParams0.y;
        const float3 f0Ior = pow((ior - 1.0) / (ior + 1.0), 2.0).xxx;
        color = litColor(input, n, ng, v, baseColor.rgb, metallic, perceptualRoughness, ao, f0Ior);
    }
    else
    {
        color = litColor(input, n, ng, v, baseColor.rgb, metallic, perceptualRoughness, ao, float3(0.04, 0.04, 0.04));
    }
#endif

    const float3 emissiveSample =
        SAMPLE_MATERIAL(TEX_EMISSIVE, emissive, textureUV(input, TEX_EMISSIVE, texCoordSets2.x)).rgb;
    // pbrShader: f_emissive = u_EmissiveFactor; MATERIAL_EMISSIVE_STRENGTH: f_emissive *= u_EmissiveStrength (plan F6
    // Task 3; 1 without the extension); HAS_EMISSIVE_MAP: f_emissive *= texture(...).rgb.
    const float3 f_emissive = emissiveFactor.rgb * extParams0.x * emissiveSample;
#if FG_CLEARCOAT_SHEEN_SPEC || FG_TRANSMISSION_VOLUME
    color = f_emissive * (1.0 - ccWeight) + color; // pbrShader: f_emissive * (1.0 - clearcoatFactor * clearcoatFresnel)
#else
    color = f_emissive + color;
#endif
    if ((input.drawFlags & 1u) != 0u)
    {
        // NOT_TRIANGLE && !HAS_NORMAL_VEC3 (pbr.frag): points / lines without normals are unlit.
        color = f_emissive + baseColor.rgb;
    }
#endif

    if (alphaMode == 1u)
    {
        // MASK
        if (baseColor.a < alphaParams.x)
        {
            discard;
        }
        baseColor.a = 1.0;
    }
    if (frameFlags.w != 0u)
    {
        // LINEAR_OUTPUT (pbrShader; plan F6 Task 7 transmission pass): the linear colour, no exposure / tonemap / gamma.
        return float4(color, baseColor.a);
    }
    return float4(toneMapOutput(color, iblParams.x, frameFlags.x, frameFlags.y), baseColor.a);
}
