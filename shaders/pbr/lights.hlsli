// Punctual lights (KHR_lights_punctual) and their shadows (plan F3 Task 7).
//
// Ported by value from glTF-Sample-Renderer v1.1.0 (d59d1d6, the @khronosgroup/gltf-viewer 1.1.0 bundle):
//   punctual.glsl  getRangeAttenuation, getSpotAttenuation, getLighIntensity (sic), struct Light;
//   pbr.frag       the USE_PUNCTUAL loop (dielectric / metal Fresnel with abs(VdotH), l_diffuse, l_specular_*,
//                  l_dielectric_brdf = mix(l_diffuse, l_specular_dielectric, dielectric_fresnel), l_metal_brdf,
//                  l_color = mix(l_dielectric_brdf, l_metal_brdf, metallic), color += l_color), without the F6 material
//                  extensions (transmission, diffuse transmission, anisotropy, iridescence, clearcoat, sheen);
//                  plan F6 Task 5: punctualLightingLayer, the same loop of the LAYER group with specular (f0 / f90 /
//                  specularWeight from MaterialInfo), clearcoat (l_clearcoat_brdf) and sheen (l_sheen,
//                  l_albedoSheenScaling) as pbrShader writes them; Task 6: anisotropy, iridescence and
//                  retroreflection (punctualMetalDielectric); Task 7: punctualLightingExt (renamed from
//                  punctualLightingLayer) for the LAYER and TRANS groups, with MATERIAL_TRANSMISSION / VOLUME
//                  (volume.hlsli: the transmission ray moves pointToLight, transmittedLight replaces l_diffuse by
//                  transmissionFactor); Task 8: MATERIAL_DIFFUSE_TRANSMISSION (diffuse_btdf, before the transmission
//                  term);
//   brdf.glsl      F_Schlick, V_GGX, D_GGX, BRDF_lambertian, BRDF_specularGGX (shaders/common/brdf.hlsli, F1).
// Light values come from light.js toUniform (direction = node rotation of (0, 0, -1), position = node translation, range
// -1 or the glTF range, cone cosines) through engine/renderer/Lights.cpp. No unit conversion (Sample-Renderer uses the
// glTF intensity as is). Occlusion applies to the IBL term only (pbr.frag), so it is applied before this loop.
//
// Additions of this renderer (normal mode only; Sample-Viewer has neither, so reference mode turns both off):
//   r.Lighting.Specular = 0 (lightInfo.y = 0): l_specular_* = 0;
//   shadows: lights[4i + 3].z >= 0 names the light's first shadow-atlas tile: directional = cascades picked by view
//   depth (shadowRects.w), spot = one tile, point = six cube-face tiles picked by the major axis of light -> point
//   (+X, -X, +Y, -Y, +Z, -Z). The lookup offsets the point along the geometric normal (shadowInfo.x texels), projects
//   it, and compares linear depths (the tile's near / far) with a bias of shadowInfo.y texels; PCF = 3 x 3 texel-centre
//   nearest samples clamped to the tile. The light a TRANS material transmits is shadowed by the casters that do not
//   transmit themselves (shadowAtlasOpaque; punctualLightingExt).
#ifndef LIGHTS_HLSLI
#define LIGHTS_HLSLI

#include "../common/bindings.hlsli"
#include "../common/brdf.hlsli"
#include "material_info.hlsli"
#include "volume.hlsli"

struct PunctualLight // the four texels of a light, bindings.hlsli lights[4i] .. lights[4i + 3]
{
    float4 l0, l1, l2, l3;
};

// Where the lights of a pixel are: x = the first, y = their number. Forward: the list of the draw's space-1 group.
// Clustered (plan F8 Task 8, engine/renderer/Clusters.h): the list of the cell that the pixel lies in.
uint2 lightRange(float2 fragCoord, float3 worldPos)
{
    uint2 range = uint2(0u, min(lightInfo.x, uint(MAX_LIGHTS)));
#if TIER >= 1
    [branch] if ((featureFlags.x & FEATURE_CLUSTERED) != 0u)
    {
        const float depth = max(dot(worldPos - cameraPosition.xyz, viewForward.xyz), 1e-20);
        const uint2 tile = min(uint2(fragCoord / clusterScale.xy), clusterDim.xy - 1u);
        const uint slice = uint(clamp(log(depth) * clusterScale.z + clusterScale.w, 0.0, float(clusterDim.z - 1u)));
        range = clusterCells[tile.x + clusterDim.x * (tile.y + clusterDim.y * slice)];
    }
#endif
    return range;
}

// Light i of lightRange(): 0 <= i - x < y.
PunctualLight punctualLight(uint i)
{
    PunctualLight light;
#if TIER >= 1
    [branch] if ((featureFlags.x & FEATURE_CLUSTERED) != 0u)
    {
        const uint k = 4u * clusterIndices[i];
        light.l0 = clusterLights[k];
        light.l1 = clusterLights[k + 1u];
        light.l2 = clusterLights[k + 2u];
        light.l3 = clusterLights[k + 3u];
    }
    else
#endif
    {
        light.l0 = lights[4u * i];
        light.l1 = lights[4u * i + 1u];
        light.l2 = lights[4u * i + 2u];
        light.l3 = lights[4u * i + 3u];
    }
    return light;
}

// punctual.glsl getRangeAttenuation
float getRangeAttenuation(float range, float distance)
{
    if (range <= 0.0)
    {
        // negative range means unlimited
        return 1.0 / pow(distance, 2.0);
    }
    return max(min(1.0 - pow(distance / range, 4.0), 1.0), 0.0) / pow(distance, 2.0);
}

// punctual.glsl getSpotAttenuation
float getSpotAttenuation(float3 pointToLight, float3 spotDirection, float outerConeCos, float innerConeCos)
{
    const float actualCos = dot(normalize(spotDirection), normalize(-pointToLight));
    if (actualCos > outerConeCos)
    {
        if (actualCos < innerConeCos)
        {
            const float angularAttenuation = (actualCos - outerConeCos) / (innerConeCos - outerConeCos);
            return angularAttenuation * angularAttenuation;
        }
        return 1.0;
    }
    return 0.0;
}

// punctual.glsl getLighIntensity
float3 getLightIntensity(PunctualLight light, float3 pointToLight)
{
    const float4 l0 = light.l0;
    const float4 l1 = light.l1;
    const float4 l2 = light.l2;
    const float4 l3 = light.l3;
    const uint type = uint(l3.y);
    float rangeAttenuation = 1.0;
    float spotAttenuation = 1.0;
    if (type != LIGHT_DIRECTIONAL)
    {
        rangeAttenuation = getRangeAttenuation(l0.w, length(pointToLight));
    }
    if (type == LIGHT_SPOT)
    {
        spotAttenuation = getSpotAttenuation(pointToLight, l0.xyz, l3.x, l2.w);
    }
    return rangeAttenuation * spotAttenuation * l1.w * l1.rgb;
}

// Linear depth (distance along the tile's view axis) of a stored / projected clip depth z of tile `tile`.
float shadowLinearDepth(uint tile, float z)
{
    const float4 p = shadowParams[tile];
    if (p.y > 0.5)
    {
        // perspective, right-handed, clip z in [0, 1]: z = -A + B / d with A = f / (n - f), B = n f / (n - f)
        const float a = p.w / (p.z - p.w);
        const float b = p.z * p.w / (p.z - p.w);
        return b / (z + a);
    }
    return p.z + z * (p.w - p.z); // orthographic
}

// The stored clip depth of the shadow atlas, or (`opaqueOnly`, TRANS group) of the atlas without the casters that
// transmit light. Both have the same tiles.
float shadowStoredDepth(float2 uv, bool opaqueOnly)
{
#if FG_TRANSMISSION_VOLUME
    if (opaqueOnly)
    {
        return shadowAtlasOpaque.SampleLevel(shadowSampler, uv, 0.0);
    }
#endif
    return shadowAtlas.SampleLevel(shadowSampler, uv, 0.0);
}

// Visibility (0 shadowed .. 1 lit) of world point `worldPos` (geometric normal `ng`) in shadow tile `tile`.
float shadowTileVisibility(uint tile, float3 worldPos, float3 ng, float3 lightPos, bool opaqueOnly)
{
    const float4 params = shadowParams[tile];
    const float4 rect = shadowRects[tile];
    const float texelWorld = params.y > 0.5 ? params.x * max(length(worldPos - lightPos), 1e-4) : params.x;
    const float3 p = worldPos + ng * (shadowInfo.x * texelWorld);
    const float4 clip = mul(shadowMatrices[tile], float4(p, 1.0));
    const float3 ndc = clip.xyz / max(abs(clip.w), 1e-20);
    // Outside the tile's volume (or behind a perspective tile's eye): no caster was rendered there, lit.
    const bool inside = clip.w > 0.0 && ndc.z >= 0.0 && ndc.z <= 1.0 && abs(ndc.x) <= 1.0 && abs(ndc.y) <= 1.0;
    const float reference = shadowLinearDepth(tile, saturate(ndc.z)) - shadowInfo.y * texelWorld;
    // Texture UV (0, 0) = the first row (RHI convention): v = 0.5 - 0.5 ndc.y.
    const float2 texel = rect.xy + float2(saturate(ndc.x * 0.5 + 0.5), saturate(0.5 - ndc.y * 0.5)) * rect.z;
    const int2 lo = int2(rect.xy);
    const int2 hi = int2(rect.xy) + int2(rect.zz) - int2(1, 1);
    const int2 centre = clamp(int2(floor(texel)), lo, hi);
    const int radius = lightInfo.z != 0u ? 1 : 0;
    float lit = 0.0;
    float taps = 0.0;
    [loop] for (int y = -radius; y <= radius; ++y)
    {
        [loop] for (int x = -radius; x <= radius; ++x)
        {
            const int2 t = clamp(centre + int2(x, y), lo, hi);
            const float2 uv = (float2(t) + 0.5) * shadowInfo.zw;
            const float stored = shadowLinearDepth(tile, shadowStoredDepth(uv, opaqueOnly));
            lit += stored >= reference ? 1.0 : 0.0;
            taps += 1.0;
        }
    }
    return inside ? lit / taps : 1.0;
}

// Visibility of a light at world point `worldPos` (1 without a shadow); opaqueOnly: shadowStoredDepth. Single exit, every
// variable initialised: the dxbc cross path (SPIR-V -> HLSL -> FXC) rejects values that are only assigned on some paths.
float lightVisibility(PunctualLight light, float3 worldPos, float3 ng, bool opaqueOnly)
{
    const float4 l3 = light.l3;
    const float3 lightPos = light.l2.xyz;
    const uint type = uint(l3.y);
    const uint first = uint(max(l3.z, 0.0));
    const uint count = uint(max(l3.w, 1.0));
    bool shadowed = l3.z >= 0.0;
    uint tile = first;
    if (type == LIGHT_DIRECTIONAL)
    {
        // The first cascade whose far view depth covers the point; none beyond r.Shadow.Distance.
        const float depth = dot(worldPos - cameraPosition.xyz, viewForward.xyz);
        bool found = false;
        [loop] for (uint c = 0u; c < count; ++c)
        {
            const bool here = !found && depth <= shadowRects[first + c].w;
            tile = here ? first + c : tile;
            found = found || here;
        }
        shadowed = shadowed && found;
    }
    else if (type == LIGHT_POINT)
    {
        // Cube face of the major axis of light -> point: +X, -X, +Y, -Y, +Z, -Z.
        const float3 d = worldPos - lightPos;
        const float3 a = abs(d);
        const uint faceX = d.x >= 0.0 ? 0u : 1u;
        const uint faceY = d.y >= 0.0 ? 2u : 3u;
        const uint faceZ = d.z >= 0.0 ? 4u : 5u;
        const uint face = (a.x >= a.y && a.x >= a.z) ? faceX : (a.y >= a.z ? faceY : faceZ);
        tile = first + min(face, count - 1u);
    }
    float visibility = 1.0;
    if (shadowed)
    {
        visibility = shadowTileVisibility(tile, worldPos, ng, lightPos, opaqueOnly);
    }
    return visibility;
}

// pbr.frag USE_PUNCTUAL loop: the sum of l_color over the lights of the pixel (lightRange).
float3 punctualLighting(float2 fragCoord, float3 worldPos, float3 n, float3 ng, float3 v, float3 baseColor, float metallic,
                        float alphaRoughness, float3 f0Dielectric, float specularWeight)
{
    float3 color = float3(0.0, 0.0, 0.0);
    const float3 f90Dielectric = float3(1.0, 1.0, 1.0);
    const uint2 range = lightRange(fragCoord, worldPos);
    [loop] for (uint i = 0u; i < range.y; ++i)
    {
        const PunctualLight light = punctualLight(range.x + i);
        const float4 l0 = light.l0;
        const float4 l2 = light.l2;
        const uint type = uint(light.l3.y);
        // pbr.frag: position - v_Position for point / spot, -direction for directional.
        const float3 pointToLight = type != LIGHT_DIRECTIONAL ? l2.xyz - worldPos : -l0.xyz;
        const float3 l = normalize(pointToLight);
        const float3 h = normalize(l + v);
        const float NdotL = clampedDot(n, l);
        const float NdotV = clampedDot(n, v);
        const float NdotH = clampedDot(n, h);
        const float VdotH = clampedDot(v, h);
        const float3 dielectric_fresnel = F_Schlick(f0Dielectric * specularWeight, f90Dielectric, abs(VdotH));
        const float3 metal_fresnel = F_Schlick(baseColor, float3(1.0, 1.0, 1.0), abs(VdotH));
        const float3 lightIntensity = getLightIntensity(light, pointToLight);
        const float3 l_diffuse = lightIntensity * NdotL * BRDF_lambertian(baseColor);
        float3 l_specular_metal = float3(0.0, 0.0, 0.0);
        if (lightInfo.y != 0u)
        {
            l_specular_metal = lightIntensity * NdotL * BRDF_specularGGX(alphaRoughness, NdotL, NdotV, NdotH);
        }
        const float3 l_specular_dielectric = l_specular_metal;
        const float3 l_metal_brdf = metal_fresnel * l_specular_metal;
        const float3 l_dielectric_brdf = lerp(l_diffuse, l_specular_dielectric, dielectric_fresnel);
        const float3 l_color = lerp(l_dielectric_brdf, l_metal_brdf, metallic);
        color += l_color * lightVisibility(light, worldPos, ng, false);
    }
    return color;
}

#if FG_CLEARCOAT_SHEEN_SPEC || FG_TRANSMISSION_VOLUME
// Plan F6 Task 6: the metal and dielectric BRDFs of one light for a view direction `v` (pbrShader's loop body:
// dielectric / metal Fresnel at V.H, l_specular_* from BRDF_specularGGXAnisotropy (MATERIAL_ANISOTROPY) or
// BRDF_specularGGX, the iridescence mix). Called with V, and with V_retro for KHR_materials_retroreflection.
// Plan F6 Task 7: h, NdotL, NdotH and VdotH come from `l` (pbrShader computes them before MATERIAL_TRANSMISSION moves
// pointToLight); `lMoved` is pbrShader's reassigned l (normalize(pointToLight - transmissionRay); = l without
// transmission), which only BRDF_specularGGXAnisotropy receives, as in the GLSL.
void punctualMetalDielectric(float3 n, float3 v, float3 l, float3 lMoved, MaterialInfo mi, uint ext, float3 intensity,
                             float3 l_diffuse, float3 iridescenceFresnel_dielectric, float3 iridescenceFresnel_metallic,
                             out float3 l_metal_brdf, out float3 l_dielectric_brdf)
{
    const float3 h = normalize(l + v);
    const float NdotL = clampedDot(n, l);
    const float NdotV = clampedDot(n, v);
    const float NdotH = clampedDot(n, h);
    const float VdotH = clampedDot(v, h);
    const float3 dielectric_fresnel = F_Schlick(mi.f0_dielectric * mi.specularWeight, mi.f90_dielectric, abs(VdotH));
    const float3 metal_fresnel = F_Schlick(mi.baseColor, float3(1.0, 1.0, 1.0), abs(VdotH));
    float3 l_specular_metal = float3(0.0, 0.0, 0.0);
    if (lightInfo.y != 0u) // r.Lighting.Specular
    {
#if FG_CLEARCOAT_SHEEN_SPEC
        if ((ext & EXT_ANISOTROPY) != 0u)
        {
            l_specular_metal = intensity * NdotL *
                               BRDF_specularGGXAnisotropy(mi.alphaRoughness, mi.anisotropyStrength, n, v, lMoved, h,
                                                          mi.anisotropicT, mi.anisotropicB);
        }
        else
#endif
        {
            l_specular_metal = intensity * NdotL * BRDF_specularGGX(mi.alphaRoughness, NdotL, NdotV, NdotH);
        }
    }
    const float3 l_specular_dielectric = l_specular_metal;
    l_metal_brdf = metal_fresnel * l_specular_metal;
    l_dielectric_brdf = lerp(l_diffuse, l_specular_dielectric, dielectric_fresnel);
#if FG_CLEARCOAT_SHEEN_SPEC
    if ((ext & EXT_IRIDESCENCE) != 0u)
    {
        l_metal_brdf = lerp(l_metal_brdf, l_specular_metal * iridescenceFresnel_metallic, mi.iridescenceFactor);
        l_dielectric_brdf = lerp(l_dielectric_brdf, rgb_mix(l_diffuse, l_specular_dielectric,
                                                            iridescenceFresnel_dielectric),
                                 mi.iridescenceFactor);
    }
#endif
}

// Plan F6 Task 5 / 6: the pbrShader USE_PUNCTUAL loop with the LAYER extensions (MATERIAL_SPECULAR through
// MaterialInfo's f0_dielectric / f90_dielectric / specularWeight, MATERIAL_ANISOTROPY, MATERIAL_IRIDESCENCE,
// MATERIAL_CLEARCOAT, MATERIAL_SHEEN; the extension bits of MaterialExt.extFlags.x replace the defines), and
// KHR_materials_retroreflection by its registry README (pbr.hlsl extColor: the metal / dielectric BRDFs blended with
// their V_retro variants by w; clearcoat and sheen keep V). Plan F6 Task 7 (TRANS group, MATERIAL_TRANSMISSION):
// transmissionRay = getVolumeTransmissionRay(n, v, thickness, ior, u_ModelMatrix); pointToLight -= transmissionRay;
// l = normalize(pointToLight); transmittedLight = lightIntensity * getPunctualRadianceTransmission(n, v, l,
// alphaRoughness, f0_dielectric, f90, baseColor, ior), MATERIAL_VOLUME: attenuated over length(transmissionRay);
// l_diffuse = mix(l_diffuse, transmittedLight, transmissionFactor); then `intensity` = getLighIntensity(light, the moved
// pointToLight), and the moved l reaches the anisotropic BRDF and the clearcoat term while h / NdotL / NdotH / VdotH stay
// those of the original l (the GLSL's order). Without transmission `intensity` = `lightIntensity` and l is unchanged.
// The two engine additions (r.Lighting.Specular, shadow visibility) apply as in punctualLighting; r.Lighting.Specular = 0
// clears l_specular_* only. TRANS group: `visible` (every caster) shadows the light that the surface reflects; the light
// that comes through the object (diffuse_btdf, transmittedLight) gets `through`, the visibility without the casters that
// transmit. With one visibility for both, an object shadowed the light it transmits: its own lit side is the first
// surface the light meets. `visible` multiplies the light of each term here, not the sum.
float3 punctualLightingExt(float2 fragCoord, float3 worldPos, float3 n, float3 ng, float3 v, MaterialInfo mi, float clearcoatFactor,
                             float3 clearcoatFresnel, float3 iridescenceFresnel_dielectric,
                             float3 iridescenceFresnel_metallic)
{
    float3 color = float3(0.0, 0.0, 0.0);
    const uint ext = extFlags.x;
    const float3 baseColor = mi.baseColor;
    const float3 vRetro = 2.0 * n * dot(v, n) - v; // README [Implementation] V_retro = 2 N (V.N) - V
    const uint2 range = lightRange(fragCoord, worldPos);
    [loop] for (uint i = 0u; i < range.y; ++i)
    {
        const PunctualLight light = punctualLight(range.x + i);
        const float4 l0 = light.l0;
        const float4 l2 = light.l2;
        const uint type = uint(light.l3.y);
        const float3 pointToLight = type != LIGHT_DIRECTIONAL ? l2.xyz - worldPos : -l0.xyz;
        const float3 l = normalize(pointToLight);
        const float3 h = normalize(l + v);
        const float NdotL = clampedDot(n, l);
        const float NdotV = clampedDot(n, v);
        const float NdotH = clampedDot(n, h);
        const float VdotH = clampedDot(v, h);
        const float3 lightIntensity = getLightIntensity(light, pointToLight);
#if FG_TRANSMISSION_VOLUME
        const float visible = lightVisibility(light, worldPos, ng, false);
        float through = visible;
        [branch] if ((ext & (EXT_TRANSMISSION | EXT_DIFFUSE_TRANSMISSION)) != 0u)
        {
            // The normal offset of the lookup goes towards the light, which is behind the surface here.
            through = lightVisibility(light, worldPos, dot(ng, l) < 0.0 ? -ng : ng, true);
        }
        const float3 throughIntensity = lightIntensity * through;
        float3 intensity = lightIntensity * visible;
        float3 l_diffuse = intensity * NdotL * BRDF_lambertian(baseColor);
        float3 lMoved = l;
        [branch] if ((ext & EXT_DIFFUSE_TRANSMISSION) != 0u) // plan F6 Task 8, pbrShader MATERIAL_DIFFUSE_TRANSMISSION
        {
            // The light arriving from behind: throughIntensity (lightIntensity, shadowed as above) * clampedDot(-n, l) * BRDF_lambertian(colour), with the
            // volume attenuation over diffuseTransmissionThickness, mixed into l_diffuse by the factor.
            float3 diffuse_btdf = throughIntensity * clampedDot(-n, l) * BRDF_lambertian(mi.diffuseTransmissionColorFactor);
            if ((ext & EXT_VOLUME) != 0u)
            {
                diffuse_btdf = applyVolumeAttenuation(diffuse_btdf, mi.diffuseTransmissionThickness, mi.attenuationColor,
                                                      mi.attenuationDistance);
            }
            l_diffuse = lerp(l_diffuse, diffuse_btdf, mi.diffuseTransmissionFactor);
        }
        [branch] if ((ext & EXT_TRANSMISSION) != 0u)
        {
            const float3 transmissionRay = getVolumeTransmissionRay(n, v, mi.thickness, mi.ior, world);
            const float3 movedPointToLight = pointToLight - transmissionRay;
            lMoved = normalize(movedPointToLight);
            float3 transmittedLight = throughIntensity * getPunctualRadianceTransmission(n, v, lMoved, mi.alphaRoughness,
                                                                                         mi.f0_dielectric, mi.f90,
                                                                                         baseColor, mi.ior);
            if ((ext & EXT_VOLUME) != 0u)
            {
                transmittedLight = applyVolumeAttenuation(transmittedLight, length(transmissionRay), mi.attenuationColor,
                                                          mi.attenuationDistance);
            }
            l_diffuse = lerp(l_diffuse, transmittedLight, mi.transmissionFactor);
            intensity = getLightIntensity(light, movedPointToLight) * visible;
        }
#else
        const float3 l_diffuse = lightIntensity * NdotL * BRDF_lambertian(baseColor);
        const float3 lMoved = l;
        const float3 intensity = lightIntensity;
#endif
        float3 l_metal_brdf, l_dielectric_brdf;
        punctualMetalDielectric(n, v, l, lMoved, mi, ext, intensity, l_diffuse, iridescenceFresnel_dielectric,
                                iridescenceFresnel_metallic, l_metal_brdf, l_dielectric_brdf);
        float3 l_clearcoat_brdf = float3(0.0, 0.0, 0.0);
        float3 l_sheen = float3(0.0, 0.0, 0.0);
        float l_albedoSheenScaling = 1.0;
#if FG_CLEARCOAT_SHEEN_SPEC
        [branch] if (mi.retroreflectionWeight != 0.0)
        {
            // README [Retroreflection]: mix(brdf, brdf_retro, w) for the metal and the dielectric BRDF.
            float3 retroMetal, retroDielectric;
            punctualMetalDielectric(n, vRetro, l, lMoved, mi, ext, intensity, l_diffuse, iridescenceFresnel_dielectric,
                                    iridescenceFresnel_metallic, retroMetal, retroDielectric);
            l_metal_brdf = lerp(l_metal_brdf, retroMetal, mi.retroreflectionWeight);
            l_dielectric_brdf = lerp(l_dielectric_brdf, retroDielectric, mi.retroreflectionWeight);
        }
        [branch] if ((ext & EXT_CLEARCOAT) != 0u)
        {
            l_clearcoat_brdf = intensity * getPunctualRadianceClearCoat(mi.clearcoatNormal, v, lMoved, h, VdotH,
                                                                        mi.clearcoatF0, mi.clearcoatF90,
                                                                        mi.clearcoatRoughness);
        }
        [branch] if ((ext & EXT_SHEEN) != 0u)
        {
            l_sheen = intensity * getPunctualRadianceSheen(mi.sheenColorFactor, mi.sheenRoughnessFactor, NdotL, NdotV,
                                                           NdotH);
            l_albedoSheenScaling =
                min(1.0 - max3(mi.sheenColorFactor) * albedoSheenScalingLUT(NdotV, mi.sheenRoughnessFactor),
                    1.0 - max3(mi.sheenColorFactor) * albedoSheenScalingLUT(NdotL, mi.sheenRoughnessFactor));
        }
#endif
        float3 l_color = lerp(l_dielectric_brdf, l_metal_brdf, mi.metallic);
        l_color = l_sheen + l_color * l_albedoSheenScaling;
        l_color = lerp(l_color, l_clearcoat_brdf, clearcoatFactor * clearcoatFresnel);
#if FG_TRANSMISSION_VOLUME
        color += l_color; // the terms above hold their visibility
#else
        color += l_color * lightVisibility(light, worldPos, ng, false);
#endif
    }
    return color;
}
#endif

#endif // LIGHTS_HLSLI
