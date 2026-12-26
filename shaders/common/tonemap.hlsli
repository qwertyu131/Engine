// Output transform, as Sample-Viewer toneMap() with TONEMAP_KHR_PBR_NEUTRAL (spec K-B reference mode):
// exposure -> Khronos PBR Neutral -> linearTosRGB (gamma 2.2, INV_GAMMA = 1 / 2.2).
#ifndef TONEMAP_HLSLI
#define TONEMAP_HLSLI

float3 toneMapKhronosPbrNeutral(float3 color)
{
    const float startCompression = 0.8 - 0.04;
    const float desaturation = 0.15;
    const float x = min(color.r, min(color.g, color.b));
    const float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;
    const float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression)
    {
        return color;
    }
    const float d = 1.0 - startCompression;
    const float newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;
    const float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return lerp(color, newPeak * float3(1.0, 1.0, 1.0), g);
}

float3 linearToSrgbGamma22(float3 color)
{
    return pow(color, float3(1.0 / 2.2, 1.0 / 2.2, 1.0 / 2.2));
}

// exposure: Frame.iblParams.x; applyGamma: Frame.frameFlags.x.
float3 toneMap(float3 color, float exposure, uint applyGamma)
{
    color = toneMapKhronosPbrNeutral(color * exposure);
    if (applyGamma != 0u)
    {
        color = linearToSrgbGamma22(color);
    }
    return color;
}

// Plan F8 Task 3: the inverse of the operators of shaders/post/tonemap.hlsl, for display-referred colours that go into the
// linear scene colour (the HDR path): op(inverseToneMapOutput(d, e, op) * e) = d. `display` is linear (without the output
// encoding), op as there. The same functions on the CPU: engine/renderer/Tonemap.cpp, which explains them.
// PbrNeutral has no finite inverse at 1 (clamped to 0.995), and it never makes a bright saturated colour: such a colour
// is darkened to the brightest one of its hue and saturation that the operator can make.
float3 inversePbrNeutral(float3 color)
{
    color = clamp(color, 0.0, 0.995);
    float peak = max(color.r, max(color.g, color.b));
    if (peak > 0.76)
    {
        const float ratio = min(color.r, min(color.g, color.b)) / peak;
        const float t = ratio / (max(1.0 - ratio, 1e-6) * 0.15);
        const float reachable = 0.76 + 0.48 * t / (sqrt(t * t + 0.96 * t) + t + 1e-20);
        const float newPeak = min(peak, reachable);
        color *= newPeak / peak;
        peak = 0.0576 / (1.0 - newPeak) + 0.52;
        const float g = 1.0 - 1.0 / (0.15 * (peak - newPeak) + 1.0);
        color = max((color - newPeak * g) / (1.0 - g), 0.0) * (peak / newPeak);
    }
    const float x = min(color.r, min(color.g, color.b));
    return color + (x < 0.04 ? 0.4 * sqrt(max(x, 0.0)) - x : 0.04);
}

float3 inverseAcesHill(float3 color)
{
    color = clamp(color, 0.0, 1.0);
    // Rows of the inverses of ACESOutputMat and ACESInputMat (as mul(v, M), shaders/post/tonemap.hlsl).
    color = float3(dot(color, float3(0.643038, 0.311187, 0.045775)), dot(color, float3(0.059269, 0.931436, 0.009295)),
                   dot(color, float3(0.005962, 0.063930, 0.930118)));
    // y = (x (x + 0.0245786) - 0.000090537) / (x (0.983729 x + 0.4329510) + 0.238081), the positive root.
    const float3 a = 1.0 - 0.983729 * color;
    const float3 b = 0.0245786 - 0.4329510 * color;
    const float3 c = -0.000090537 - 0.238081 * color;
    color = (sqrt(b * b - 4.0 * a * c) - b) / (2.0 * a);
    return float3(dot(color, float3(1.764742, -0.675778, -0.088963)), dot(color, float3(-0.147028, 1.160252, -0.013224)),
                  dot(color, float3(-0.036337, -0.162436, 1.198773)));
}

float3 inverseToneMapOutput(float3 display, float exposure, uint op)
{
    if (op == 0u)
    {
        display = inversePbrNeutral(display);
    }
    else if (op == 1u)
    {
        display = inverseAcesHill(display);
    }
    return display / max(exposure, 1e-4);
}

#endif // TONEMAP_HLSLI
