// KHR_materials_iridescence (plan F6 Task 6): the thin-film Fresnel of glTF-Sample-Renderer v1.1.0 (d59d1d6, the
// @khronosgroup/gltf-viewer 1.1.0 bundle of spec K-B), ported by value from `iridescenceShader` (iridescence.glsl):
// XYZ_TO_REC709, Fresnel0ToIor, IorToFresnel0 (vec3 / float), evalSensitivity, evalIridescence (Belcour and Barla
// 2017, "A Practical Extension to Microfacet Theory for the Modeling of Varying Iridescence").
// GLSL mat3(...) lists columns: XYZ_TO_REC709 * xyz = mul(xyz, float3x3(the same nine numbers)) in HLSL (each GLSL
// column becomes an HLSL row, and mul(v, M) sums the rows weighted by v). Overloads get a suffix (IorToFresnel0_f).
#ifndef IRIDESCENCE_HLSLI
#define IRIDESCENCE_HLSLI

#include "brdf_ext.hlsli"

static const float3x3 XYZ_TO_REC709 = float3x3(3.2404542, -0.9692660, 0.0556434, -1.5371385, 1.8760108, -0.2040259,
                                               -0.4985314, 0.0415560, 1.0572252);

// brdf.glsl vec3 F_Schlick(vec3 f0, float f90, float VdotH) (x5 by multiplication, unlike the vec3 f90 overload's pow);
// evalIridescence calls it as F_Schlick(vec3 f0, float VdotH) with f90 = 1.
float3 F_Schlick_v3f(float3 f0, float f90, float VdotH)
{
    const float x = clamp(1.0 - VdotH, 0.0, 1.0);
    const float x2 = x * x;
    const float x5 = x * x2 * x2;
    return f0 + (f90 - f0) * x5;
}

// iridescence.glsl Fresnel0ToIor: the ior of a Fresnel f0 (assumes an outside ior of 1).
float3 Fresnel0ToIor(float3 fresnel0)
{
    const float3 sqrtF0 = sqrt(fresnel0);
    return (float3(1.0, 1.0, 1.0) + sqrtF0) / (float3(1.0, 1.0, 1.0) - sqrtF0);
}

// iridescence.glsl IorToFresnel0 (vec3 transmittedIor)
float3 IorToFresnel0(float3 transmittedIor, float incidentIor)
{
    return sq3((transmittedIor - incidentIor.xxx) / (transmittedIor + incidentIor.xxx));
}

// iridescence.glsl IorToFresnel0 (float transmittedIor)
float IorToFresnel0_f(float transmittedIor, float incidentIor)
{
    return sq((transmittedIor - incidentIor) / (transmittedIor + incidentIor));
}

// iridescence.glsl evalSensitivity: the Fourier transform of the CIE XYZ matching functions (Gaussian fit), then
// XYZ -> REC709.
float3 evalSensitivity(float OPD, float3 shift)
{
    const float phase = 2.0 * M_PI * OPD * 1.0e-9;
    const float3 val = float3(5.4856e-13, 4.4201e-13, 5.2481e-13);
    const float3 pos = float3(1.6810e+06, 1.7953e+06, 2.2084e+06);
    const float3 var = float3(4.3278e+09, 9.3046e+09, 6.6121e+09);
    float3 xyz = val * sqrt(2.0 * M_PI * var) * cos(pos * phase + shift) * exp(-sq(phase) * var);
    xyz.x += 9.7470e-14 * sqrt(2.0 * M_PI * 4.5282e+09) * cos(2.2399e+06 * phase + shift[0]) * exp(-4.5282e+09 * sq(phase));
    xyz /= 1.0685e-7;
    const float3 srgb = mul(xyz, XYZ_TO_REC709);
    return srgb;
}

// iridescence.glsl evalIridescence
float3 evalIridescence(float outsideIOR, float eta2, float cosTheta1, float thinFilmThickness, float3 baseF0)
{
    float3 I;
    // Force iridescenceIor -> outsideIOR when thinFilmThickness -> 0.0
    const float iridescenceIor = lerp(outsideIOR, eta2, smoothstep(0.0, 0.03, thinFilmThickness));
    // Evaluate the cosTheta on the base layer (Snell law)
    const float sinTheta2Sq = sq(outsideIOR / iridescenceIor) * (1.0 - sq(cosTheta1));
    // Handle TIR:
    const float cosTheta2Sq = 1.0 - sinTheta2Sq;
    if (cosTheta2Sq < 0.0)
    {
        return float3(1.0, 1.0, 1.0);
    }
    const float cosTheta2 = sqrt(cosTheta2Sq);
    // First interface
    const float R0 = IorToFresnel0_f(iridescenceIor, outsideIOR);
    const float R12 = F_Schlick_f(R0, 1.0, cosTheta1); // F_Schlick(float f0, float VdotH): f90 = 1
    const float R21 = R12;
    const float T121 = 1.0 - R12;
    float phi12 = 0.0;
    if (iridescenceIor < outsideIOR)
        phi12 = M_PI;
    const float phi21 = M_PI - phi12;
    // Second interface
    const float3 baseIOR = Fresnel0ToIor(clamp(baseF0, 0.0, 0.9999)); // guard against 1.0
    const float3 R1 = IorToFresnel0(baseIOR, iridescenceIor);
    const float3 R23 = F_Schlick_v3f(R1, 1.0, cosTheta2); // F_Schlick(vec3 f0, float VdotH): f90 = 1
    float3 phi23 = float3(0.0, 0.0, 0.0);
    if (baseIOR[0] < iridescenceIor)
        phi23[0] = M_PI;
    if (baseIOR[1] < iridescenceIor)
        phi23[1] = M_PI;
    if (baseIOR[2] < iridescenceIor)
        phi23[2] = M_PI;
    // Phase shift
    const float OPD = 2.0 * iridescenceIor * thinFilmThickness * cosTheta2;
    const float3 phi = phi21.xxx + phi23;
    // Compound terms
    const float3 R123 = clamp(R12 * R23, 1e-5, 0.9999);
    const float3 r123 = sqrt(R123);
    const float3 Rs = sq(T121) * R23 / (float3(1.0, 1.0, 1.0) - R123);
    // Reflectance term for m = 0 (DC term amplitude)
    const float3 C0 = R12 + Rs;
    I = C0;
    // Reflectance term for m > 0 (pairs of diracs)
    float3 Cm = Rs - T121;
    [unroll] for (int m = 1; m <= 2; ++m)
    {
        Cm *= r123;
        const float3 Sm = 2.0 * evalSensitivity(float(m) * OPD, float(m) * phi);
        I += Cm * Sm;
    }
    // Since out of gamut colors might be produced, negative color values are clamped to 0.
    return max(I, float3(0.0, 0.0, 0.0));
}

#endif // IRIDESCENCE_HLSLI
