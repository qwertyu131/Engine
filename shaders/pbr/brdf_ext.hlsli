// BRDF terms of the F6 material extensions (plan F6 Task 5; Task 6 adds the anisotropic GGX), ported by value from
// glTF-Sample-Renderer v1.1.0 (d59d1d6, the @khronosgroup/gltf-viewer 1.1.0 bundle of spec K-B):
//   brdfShader       (brdf.glsl)      F_Schlick (float overloads), D_Charlie, V_Sheen, lambdaSheen,
//                                     lambdaSheenNumericHelper, BRDF_specularSheen; plan F6 Task 6:
//                                     D_GGX_anisotropic, V_GGX_anisotropic, BRDF_specularGGXAnisotropy (MATERIAL_ANISOTROPY);
//   shaderFunctions  (functions.glsl) max3, sq, rgb_mix;
//   punctualShader   (punctual.glsl)  getPunctualRadianceSheen, getPunctualRadianceClearCoat.
// GLSL overloads get a suffix here (F_Schlick_f: float f0 / f90), so the HLSL -> SPIR-V -> GLSL / MSL cross paths see
// one function per name; GLSL mix() is HLSL lerp().
#ifndef BRDF_EXT_HLSLI
#define BRDF_EXT_HLSLI

#include "../common/brdf.hlsli"

// functions.glsl max3
float max3(float3 v)
{
    return max(max(v.x, v.y), v.z);
}

// functions.glsl sq (float / float3 overloads)
float sq(float t)
{
    return t * t;
}
float3 sq3(float3 t)
{
    return t * t;
}

// functions.glsl rgb_mix
float3 rgb_mix(float3 base, float3 layer, float3 rgb_alpha)
{
    const float rgb_alpha_max = max(rgb_alpha.r, max(rgb_alpha.g, rgb_alpha.b));
    return (1.0 - rgb_alpha_max) * base + rgb_alpha * layer;
}

// brdf.glsl float F_Schlick(float f0, float f90, float VdotH)
float F_Schlick_f(float f0, float f90, float VdotH)
{
    const float x = clamp(1.0 - VdotH, 0.0, 1.0);
    const float x2 = x * x;
    const float x5 = x * x2 * x2;
    return f0 + (f90 - f0) * x5;
}

// brdf.glsl lambdaSheenNumericHelper (Estevez and Kulla 2017, "Production Friendly Microfacet Sheen BRDF")
float lambdaSheenNumericHelper(float x, float alphaG)
{
    const float oneMinusAlphaSq = (1.0 - alphaG) * (1.0 - alphaG);
    const float a = lerp(21.5473, 25.3245, oneMinusAlphaSq);
    const float b = lerp(3.82987, 3.32435, oneMinusAlphaSq);
    const float c = lerp(0.19823, 0.16801, oneMinusAlphaSq);
    const float d = lerp(-1.97760, -1.27393, oneMinusAlphaSq);
    const float e = lerp(-4.32054, -4.85967, oneMinusAlphaSq);
    return a / (1.0 + b * pow(x, c)) + d * x + e;
}

// brdf.glsl lambdaSheen
float lambdaSheen(float cosTheta, float alphaG)
{
    if (abs(cosTheta) < 0.5)
    {
        return exp(lambdaSheenNumericHelper(cosTheta, alphaG));
    }
    return exp(2.0 * lambdaSheenNumericHelper(0.5, alphaG) - lambdaSheenNumericHelper(1.0 - cosTheta, alphaG));
}

// brdf.glsl V_Sheen
float V_Sheen(float NdotL, float NdotV, float sheenRoughness)
{
    sheenRoughness = max(sheenRoughness, 0.000001); // clamp (0,1]
    const float alphaG = sheenRoughness * sheenRoughness;
    return clamp(1.0 / ((1.0 + lambdaSheen(NdotV, alphaG) + lambdaSheen(NdotL, alphaG)) * (4.0 * NdotV * NdotL)), 0.0,
                 1.0);
}

// brdf.glsl D_Charlie (alphaG = sheenRoughness^2; the IBL filter's D_Charlie differs: shaders/ibl/ibl_filtering.hlsli)
float D_Charlie(float sheenRoughness, float NdotH)
{
    sheenRoughness = max(sheenRoughness, 0.000001); // clamp (0,1]
    const float alphaG = sheenRoughness * sheenRoughness;
    const float invR = 1.0 / alphaG;
    const float cos2h = NdotH * NdotH;
    const float sin2h = 1.0 - cos2h;
    return (2.0 + invR) * pow(sin2h, invR * 0.5) / (2.0 * M_PI);
}

// brdf.glsl BRDF_specularSheen
float3 BRDF_specularSheen(float3 sheenColor, float sheenRoughness, float NdotL, float NdotV, float NdotH)
{
    const float sheenDistribution = D_Charlie(sheenRoughness, NdotH);
    const float sheenVisibility = V_Sheen(NdotL, NdotV, sheenRoughness);
    return sheenColor * sheenDistribution * sheenVisibility;
}

// brdf.glsl D_GGX_anisotropic (plan F6 Task 6; the `anisotropy` parameter is unused there too)
float D_GGX_anisotropic(float NdotH, float TdotH, float BdotH, float anisotropy, float at, float ab)
{
    const float a2 = at * ab;
    const float3 f = float3(ab * TdotH, at * BdotH, a2 * NdotH);
    const float w2 = a2 / dot(f, f);
    return a2 * w2 * w2 / M_PI;
}

// brdf.glsl V_GGX_anisotropic
float V_GGX_anisotropic(float NdotL, float NdotV, float BdotV, float TdotV, float TdotL, float BdotL, float at, float ab)
{
    const float GGXV = NdotL * length(float3(at * TdotV, ab * BdotV, NdotV));
    const float GGXL = NdotV * length(float3(at * TdotL, ab * BdotL, NdotL));
    const float v = 0.5 / (GGXV + GGXL);
    return clamp(v, 0.0, 1.0);
}

// brdf.glsl BRDF_specularGGXAnisotropy
float3 BRDF_specularGGXAnisotropy(float alphaRoughness, float anisotropy, float3 n, float3 v, float3 l, float3 h, float3 t,
                                  float3 b)
{
    // Roughness along the anisotropy bitangent is the material roughness, while the tangent roughness increases with
    // anisotropy. Engine addition: the alpha bound of brdf.hlsli punctualAlpha for both (the GLSL has 0.001 for ab only,
    // so at = ab = 0 stays possible with anisotropyStrength 0).
    const float alpha = punctualAlpha(alphaRoughness);
    const float at = lerp(alpha, 1.0, anisotropy * anisotropy);
    const float ab = min(alpha, 1.0);
    const float NdotL = clamp(dot(n, l), 0.0, 1.0);
    const float NdotH = clamp(dot(n, h), 0.001, 1.0);
    const float NdotV = dot(n, v);
    const float V = V_GGX_anisotropic(NdotL, NdotV, dot(b, v), dot(t, v), dot(t, l), dot(b, l), at, ab);
    const float D = D_GGX_anisotropic(NdotH, dot(t, h), dot(b, h), anisotropy, at, ab);
    return float3(V * D, V * D, V * D);
}

// punctual.glsl getPunctualRadianceSheen
float3 getPunctualRadianceSheen(float3 sheenColor, float sheenRoughness, float NdotL, float NdotV, float NdotH)
{
    return NdotL * BRDF_specularSheen(sheenColor, sheenRoughness, NdotL, NdotV, NdotH);
}

// punctual.glsl getPunctualRadianceClearCoat (VdotH, f0 and f90 are parameters there too, unused by its body)
float3 getPunctualRadianceClearCoat(float3 clearcoatNormal, float3 v, float3 l, float3 h, float VdotH, float3 f0,
                                    float3 f90, float clearcoatRoughness)
{
    const float NdotL = clampedDot(clearcoatNormal, l);
    const float NdotV = clampedDot(clearcoatNormal, v);
    const float NdotH = clampedDot(clearcoatNormal, h);
    return NdotL * BRDF_specularGGX(clearcoatRoughness * clearcoatRoughness, NdotL, NdotV, NdotH);
}

#endif // BRDF_EXT_HLSLI
