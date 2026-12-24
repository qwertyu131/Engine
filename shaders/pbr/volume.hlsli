// KHR_materials_transmission / volume / dispersion terms of the TRANS feature group (plan F6 Task 7), ported by value
// from glTF-Sample-Renderer v1.1.0 (d59d1d6, the @khronosgroup/gltf-viewer 1.1.0 bundle of spec K-B,
// dist/gltf-viewer.module.js):
//   shaderFunctions (functions.glsl, l. 3818)  applyIorToRoughness (the plan names brdfShader; the function is in
//                                              functions.glsl);
//   iblShader       (ibl.glsl, l. 3808)        getTransmissionSample, getIBLVolumeRefraction (MATERIAL_DISPERSION: the
//                                              three-ray RGB path);
//   punctualShader  (punctual.glsl, l. 3810)   getPunctualRadianceTransmission, applyVolumeAttenuation,
//                                              getVolumeTransmissionRay.
// The transmission target (u_TransmissionFramebufferSampler, material_ext.hlsli space1 t4 / s5) is the opaque scene
// rendered with LINEAR_OUTPUT (engine/renderer/Transmission.h); its size and method come from Frame.frameFlags.z:
//   bits 0..15 = the target edge in texels (u_TransmissionFramebufferSize.x, square), bit 16 = 1: the approximate blur
//   of T0 and r.Transmission.Quality = 0 (no mips, plan F6 Task 7 "T0 and quality-0 approximate blur").
// Engine additions (each only where the GLSL is undefined: a NaN pixel, Review Focus 1):
//   getVolumeTransmissionRay: a refraction GLSL refract() cannot give (total internal reflection, or a non-finite
//     1 / ior such as the schema's ior 0) has a zero or non-finite vector, whose normalize() is NaN; the ray then goes
//     along -n (the eta -> 0 limit of refract()) instead;
//   applyVolumeAttenuation: pow(attenuationColor, 0) for a zero transmission distance (a thin wall) is pow(0, 0) = NaN
//     in HLSL for a zero channel; a zero distance transmits everything (the limit of x^d for d -> 0, and the GLSL value
//     for every non-zero channel); an infinite Beer exponent (a tiny attenuationDistance) is clamped to 3e38.
#ifndef VOLUME_HLSLI
#define VOLUME_HLSLI

#include "../common/bindings.hlsli"
#include "../common/brdf.hlsli"
#include "material_ext.hlsli"

// functions.glsl applyIorToRoughness
float applyIorToRoughness(float roughness, float ior)
{
    // Scale roughness with IOR so that an IOR of 1.0 results in no microfacet refraction and an IOR of 1.5 results in
    // the default amount of microfacet refraction.
    return roughness * clamp(ior * 2.0 - 2.0, 0.0, 1.0);
}

// punctual.glsl applyVolumeAttenuation (attenuationDistance 0 = infinite: no attenuation).
float3 applyVolumeAttenuation(float3 radiance, float transmissionDistance, float3 attenuationColor,
                              float attenuationDistance)
{
    if (attenuationDistance == 0.0)
    {
        return radiance;
    }
    if (transmissionDistance == 0.0)
    {
        return radiance; // engine addition: pow(0, 0) (see the file comment)
    }
    // Compute light attenuation using Beer's law. Engine addition: the exponent is clamped to a finite 3e38 (an infinite
    // one gives pow(1, inf) = NaN for a white channel; every finite exponent is unchanged).
    const float exponent = min(transmissionDistance / attenuationDistance, 3.0e38);
    const float3 transmittance = pow(attenuationColor, exponent.xxx);
    return transmittance * radiance;
}

// punctual.glsl getVolumeTransmissionRay. modelMatrix = the node's world matrix (Object.world, u_ModelMatrix):
// modelScale = the lengths of its first three columns (GLSL modelMatrix[i].xyz = column i = HLSL world[0..2][i]).
float3 getVolumeTransmissionRay(float3 n, float3 v, float thickness, float ior, float4x4 modelMatrix)
{
    // Direction of refracted light.
    const float3 refractionVector = refract(-v, normalize(n), 1.0 / ior);
    float3 direction = -normalize(n); // engine addition: no finite refraction (see the file comment)
    const float len2 = dot(refractionVector, refractionVector);
    if (len2 > 0.0 && len2 < 3.0e38)
    {
        direction = normalize(refractionVector);
    }
    // Compute rotation-independent scaling of the model matrix.
    float3 modelScale;
    modelScale.x = length(float3(modelMatrix[0][0], modelMatrix[1][0], modelMatrix[2][0]));
    modelScale.y = length(float3(modelMatrix[0][1], modelMatrix[1][1], modelMatrix[2][1]));
    modelScale.z = length(float3(modelMatrix[0][2], modelMatrix[1][2], modelMatrix[2][2]));
    // The thickness is specified in local space.
    return direction * thickness * modelScale;
}

// punctual.glsl getPunctualRadianceTransmission
float3 getPunctualRadianceTransmission(float3 normal, float3 view, float3 pointToLight, float alphaRoughness, float3 f0,
                                       float3 f90, float3 baseColor, float ior)
{
    // Engine addition: punctualAlpha (brdf.hlsli), after the ior scale, which is 0 for ior 1.
    const float transmissionRougness = punctualAlpha(applyIorToRoughness(alphaRoughness, ior));
    const float3 n = normalize(normal);
    const float3 v = normalize(view);
    const float3 l = normalize(pointToLight);
    const float3 l_mirror = normalize(l + 2.0 * n * dot(-l, n)); // Mirror light reflection vector on surface
    const float3 h = normalize(l_mirror + v);                    // Halfway vector between transmission light vector and v
    const float D = D_GGX(clamp(dot(n, h), 0.0, 1.0), transmissionRougness);
    const float3 F = F_Schlick(f0, f90, clamp(dot(v, h), 0.0, 1.0));
    const float Vis = V_GGX(clamp(dot(n, l_mirror), 0.0, 1.0), clamp(dot(n, v), 0.0, 1.0), transmissionRougness);
    // Transmission BTDF
    return (1.0 - F) * baseColor * D * Vis;
}

// The transmission target's edge in texels (u_TransmissionFramebufferSize.x) and the approximate-blur bit.
uint transmissionTargetSize()
{
    return frameFlags.z & 0xFFFFu;
}

bool transmissionApproximateBlur()
{
    return (frameFlags.z & 0x10000u) != 0u;
}

#if FG_TRANSMISSION_VOLUME
// ibl.glsl getTransmissionSample: textureLod(u_TransmissionFramebufferSampler, fragCoord, log2(size) *
// applyIorToRoughness(roughness, ior)). The target's sampler is Sample-Renderer's (min LINEAR_MIPMAP_LINEAR, mag
// NEAREST, clamp to edge: TransmissionPass). Plan F6 Task 7 approximate blur (T0 and r.Transmission.Quality = 0: mip 0
// only, a linear-filtered sampler): lod as above, radius r = 2^lod - 1 texels of the target; 4 bilinear taps at
// (+-0.5 r, +-0.5 r) averaged; r < 0.5: 1 tap.
float3 getTransmissionSample(float2 fragCoord, float roughness, float ior)
{
    const float size = float(transmissionTargetSize());
    const float framebufferLod = log2(size) * applyIorToRoughness(roughness, ior);
    if (!transmissionApproximateBlur())
    {
        return transmissionFramebufferTexture.SampleLevel(transmissionFramebufferSampler, fragCoord.xy, framebufferLod)
            .rgb;
    }
    const float r = exp2(framebufferLod) - 1.0;
    if (r < 0.5)
    {
        return transmissionFramebufferTexture.SampleLevel(transmissionFramebufferSampler, fragCoord.xy, 0.0).rgb;
    }
    const float2 d = (0.5 * r / size).xx;
    float3 sum = transmissionFramebufferTexture.SampleLevel(transmissionFramebufferSampler, fragCoord + float2(-d.x, -d.y),
                                                            0.0).rgb;
    sum += transmissionFramebufferTexture.SampleLevel(transmissionFramebufferSampler, fragCoord + float2(d.x, -d.y), 0.0)
               .rgb;
    sum += transmissionFramebufferTexture.SampleLevel(transmissionFramebufferSampler, fragCoord + float2(-d.x, d.y), 0.0)
               .rgb;
    sum += transmissionFramebufferTexture.SampleLevel(transmissionFramebufferSampler, fragCoord + float2(d.x, d.y), 0.0)
               .rgb;
    return sum * 0.25;
}

// The refraction exit point in the target: ibl.glsl ndcPos = projMatrix * viewMatrix * exit (Frame.viewProj), then
// (ndc + 1) / 2. GL samples that with v = 0 at the bottom row; this target's row 0 is the top (NDC +Y up on both
// backends, rhi Viewport), so v = (1 - ndc.y) / 2.
float2 refractionCoords(float3 refractedRayExit)
{
    const float4 ndcPos = mul(viewProj, float4(refractedRayExit, 1.0));
    const float2 ndc = ndcPos.xy / ndcPos.w;
    return float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
}

// ibl.glsl getIBLVolumeRefraction (MATERIAL_DISPERSION when dispersion != 0: getTransmissionInfo leaves it 0 without
// the extension, and the GLSL dispersion path with dispersion 0 samples the same point three times). The GGX LUT is
// read with SampleLevel 0 (one level: = texture(), legal in this non-uniform branch).
float3 getIBLVolumeRefraction(float3 n, float3 v, float perceptualRoughness, float3 baseColor, float3 f0, float3 f90,
                              float3 position, float4x4 modelMatrix, float ior, float thickness,
                              float3 attenuationColor, float attenuationDistance, float dispersion)
{
    float3 transmittedLight = float3(0.0, 0.0, 0.0);
    float transmissionRayLength = 0.0;
    [branch] if (dispersion != 0.0)
    {
        // Dispersion will spread out the ior values for each r,g,b channel
        const float halfSpread = (ior - 1.0) * 0.025 * dispersion;
        const float3 iors = float3(ior - halfSpread, ior, ior + halfSpread);
        [unroll] for (int i = 0; i < 3; i++)
        {
            const float3 transmissionRay = getVolumeTransmissionRay(n, v, thickness, iors[i], modelMatrix);
            // TODO: taking length of blue ray, ideally we would take the length of the green ray. For now overwriting
            // seems ok (the GLSL keeps the last ray's length, as here)
            transmissionRayLength = length(transmissionRay);
            const float3 refractedRayExit = position + transmissionRay;
            // Sample framebuffer to get pixel the refracted ray hits for this color channel.
            transmittedLight[i] =
                getTransmissionSample(refractionCoords(refractedRayExit), perceptualRoughness, iors[i])[i];
        }
    }
    else
    {
        const float3 transmissionRay = getVolumeTransmissionRay(n, v, thickness, ior, modelMatrix);
        transmissionRayLength = length(transmissionRay);
        const float3 refractedRayExit = position + transmissionRay;
        // Sample framebuffer to get pixel the refracted ray hits.
        transmittedLight = getTransmissionSample(refractionCoords(refractedRayExit), perceptualRoughness, ior);
    }
    const float3 attenuatedColor =
        applyVolumeAttenuation(transmittedLight, transmissionRayLength, attenuationColor, attenuationDistance);
    // Sample GGX LUT to get the specular component.
    const float NdotV = clampedDot(n, v);
    const float2 brdfSamplePoint = clamp(float2(NdotV, perceptualRoughness), float2(0.0, 0.0), float2(1.0, 1.0));
    const float2 brdf = brdfLutTexture.SampleLevel(brdfLutSampler, brdfSamplePoint, 0.0).rg;
    const float3 specularColor = f0 * brdf.x + f90 * brdf.y;
    return (1.0 - specularColor) * attenuatedColor * baseColor;
}
#endif

#endif // VOLUME_HLSLI
