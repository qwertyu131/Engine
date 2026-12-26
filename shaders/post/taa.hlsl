// Temporal anti-aliasing at render size (plan F8 Task 5). The scene is rendered with a subpixel jitter (Jitter.h); this pass
// blends it with the frame before, which lies where the motion vectors say. The output is the next frame's history.
//   - motion of the nearest depth in a 3 x 3 neighbourhood, so an edge moves with the object in front;
//   - history with a Catmull-Rom filter (5 bilinear taps, the corner taps left out), clipped to mean +- 1.25 sigma of the
//     neighbourhood in YCoCg;
//   - blended in c / (1 + luma); weight of the history = taaParams.x * (1 - reactive), 0 outside of the last image.
// Linear colour in and out, not sharpened.
#include "fullscreen.hlsli"
#include "color.hlsli"

cbuffer Taa : register(b0, space0)
{
    uint4 taaFlags;   // xy: render size, z = 1: there is a history, w = 1: there is a reactive mask
    float4 taaParams; // x: weight of the history
};
Texture2D<float4> sceneColor : register(t1, space0);
Texture2D<float> sceneDepth : register(t2, space0);
Texture2D<float2> motionVectors : register(t3, space0);
Texture2D<float4> reactiveMask : register(t4, space0); // .r
Texture2D<float4> historyColor : register(t5, space0);
SamplerState linearClamp : register(s6, space0);

float3 toYCoCg(float3 c)
{
    return float3(0.25 * c.r + 0.5 * c.g + 0.25 * c.b, 0.5 * c.r - 0.5 * c.b, -0.25 * c.r + 0.5 * c.g - 0.25 * c.b);
}

float3 fromYCoCg(float3 c)
{
    return float3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z);
}

float4 history(float2 uv, float2 size)
{
    const float2 position = uv * size;
    const float2 centre = floor(position - 0.5) + 0.5;
    const float2 f = position - centre;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    const float2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const float2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    const float2 w3 = f * f * (-0.5 + 0.5 * f);
    const float2 w12 = w1 + w2;
    const float2 p0 = (centre - 1.0) / size, p12 = (centre + w2 / w12) / size, p3 = (centre + 2.0) / size;
    float4 sum = historyColor.SampleLevel(linearClamp, p12, 0.0) * (w12.x * w12.y);
    sum += historyColor.SampleLevel(linearClamp, float2(p12.x, p0.y), 0.0) * (w12.x * w0.y);
    sum += historyColor.SampleLevel(linearClamp, float2(p0.x, p12.y), 0.0) * (w0.x * w12.y);
    sum += historyColor.SampleLevel(linearClamp, float2(p3.x, p12.y), 0.0) * (w3.x * w12.y);
    sum += historyColor.SampleLevel(linearClamp, float2(p12.x, p3.y), 0.0) * (w12.x * w3.y);
    return sum / (w12.x * w12.y + w12.x * (w0.y + w3.y) + w12.y * (w0.x + w3.x));
}

// The nearest value that RGBA16_FLOAT holds. The target's own conversion may cut the rest off, which every frame repeats: the
// history would get darker by up to ten steps.
float4 nearestHalf(float4 c)
{
    return clamp(asfloat((asuint(c) + 0x1000u) & 0xffffe000u), -65504.0, 65504.0);
}

float4 PSMain(VSOutput input) : SV_Target0
{
    const int2 pixel = int2(input.position.xy);
    const float4 current = finite4(sceneColor.Load(int3(pixel, 0)));
    if (taaFlags.z == 0u)
    {
        return current;
    }
    float3 sum = 0.0, squares = 0.0;
    float2 alpha = current.aa; // least, most
    float reactive = 0.0;
    int2 nearest = pixel;
    float nearestDepth = 2.0;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            const int2 p = clamp(pixel + int2(x, y), int2(0, 0), int2(taaFlags.xy) - 1);
            const float4 c = finite4(sceneColor.Load(int3(p, 0)));
            const float3 v = toYCoCg(compress(c.rgb));
            sum += v;
            squares += v * v;
            alpha = float2(min(alpha.x, c.a), max(alpha.y, c.a));
            // The most of the neighbourhood: where a moving texture has the colour behind it, the history has that of its neighbour.
            reactive = max(reactive, taaFlags.w != 0u ? reactiveMask.Load(int3(p, 0)).r : 0.0);
            const float depth = sceneDepth.Load(int3(p, 0));
            if (depth < nearestDepth)
            {
                nearestDepth = depth;
                nearest = p;
            }
        }
    }
    const float2 size = float2(taaFlags.xy);
    const float2 uv = input.position.xy / size - motionVectors.Load(int3(nearest, 0));
    if (any(uv < 0.0) || any(uv > 1.0))
    {
        return current;
    }
    const float4 last = history(uv, size);
    const float3 mean = sum / 9.0;
    const float3 extent = 1.25 * sqrt(max(squares / 9.0 - mean * mean, 0.0));
    // Each axis by itself. Moving the colour on the line to the mean can take two close colours further apart where the box is
    // thin: a still image then never settles.
    const float3 clipped = fromYCoCg(clamp(toYCoCg(compress(last.rgb)), mean - extent, mean + extent));

    const float weight = taaParams.x * (1.0 - reactive);
    return nearestHalf(float4(expand(lerp(compress(current.rgb), clipped, weight)),
                              lerp(current.a, clamp(last.a, alpha.x, alpha.y), weight)));
}
