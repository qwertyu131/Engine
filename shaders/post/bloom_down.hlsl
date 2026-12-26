// Bloom, one step down to half the size (plan F8 Task 6): 13 bilinear taps, five overlapping 4 x 4 boxes (J. Jimenez, "Next
// Generation Post Processing in Call of Duty: Advanced Warfare"). A constant colour stays constant and, away from the
// border, the sum of the light stays.
#include "fullscreen.hlsli"
#include "color.hlsli"

cbuffer BloomDown : register(b0, space0)
{
    float4 bloomDownSize; // 1 / size of the source, 1 / size of the target
    uint4 bloomDownFlags; // x = 1, the first step: each box weighs 1 / (1 + luma), so one very bright texel does not flicker
};
Texture2D<float4> bloomSource : register(t1, space0);
SamplerState linearClamp : register(s2, space0);

float3 tap(float2 uv, float x, float y)
{
    return finite4(bloomSource.SampleLevel(linearClamp, uv + float2(x, y) * bloomDownSize.xy, 0.0)).rgb;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    const float2 uv = input.position.xy * bloomDownSize.zw;
    const float3 centre = tap(uv, 0.0, 0.0);
    const float3 n = tap(uv, 0.0, -2.0), s = tap(uv, 0.0, 2.0), w = tap(uv, -2.0, 0.0), e = tap(uv, 2.0, 0.0);
    float4 boxes[5]; // colour, weight
    boxes[0] = float4(0.25 * (tap(uv, -1.0, -1.0) + tap(uv, 1.0, -1.0) + tap(uv, -1.0, 1.0) + tap(uv, 1.0, 1.0)), 0.5);
    boxes[1] = float4(0.25 * (tap(uv, -2.0, -2.0) + n + w + centre), 0.125);
    boxes[2] = float4(0.25 * (tap(uv, 2.0, -2.0) + n + e + centre), 0.125);
    boxes[3] = float4(0.25 * (tap(uv, -2.0, 2.0) + s + w + centre), 0.125);
    boxes[4] = float4(0.25 * (tap(uv, 2.0, 2.0) + s + e + centre), 0.125);
    float4 sum = 0.0;
    for (int i = 0; i < 5; ++i)
    {
        const float weight = bloomDownFlags.x != 0u ? boxes[i].w / (1.0 + max(luma(boxes[i].rgb), 0.0)) : boxes[i].w;
        sum += float4(boxes[i].rgb * weight, weight);
    }
    return float4(sum.rgb / sum.w, 1.0);
}
