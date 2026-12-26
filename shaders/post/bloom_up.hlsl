// Bloom, one step up to twice the size (plan F8 Task 6): a 3 x 3 tent filter of the smaller level, mixed with the level of the
// target's size.
#include "fullscreen.hlsli"

cbuffer BloomUp : register(b0, space0)
{
    float4 bloomUpSize;   // 1 / size of the smaller level, 1 / size of the target
    float4 bloomUpParams; // x: share of the smaller level
};
Texture2D<float4> bloomSmaller : register(t1, space0);
Texture2D<float4> bloomLevel : register(t2, space0);
SamplerState linearClamp : register(s3, space0);

float4 PSMain(VSOutput input) : SV_Target0
{
    static const float WEIGHTS[3] = { 0.25, 0.5, 0.25 };
    const float2 uv = input.position.xy * bloomUpSize.zw;
    float3 sum = 0.0;
    for (int y = 0; y < 3; ++y)
    {
        for (int x = 0; x < 3; ++x)
        {
            const float2 at = uv + float2(x - 1, y - 1) * bloomUpSize.xy;
            sum += bloomSmaller.SampleLevel(linearClamp, at, 0.0).rgb * (WEIGHTS[x] * WEIGHTS[y]);
        }
    }
    return float4(lerp(bloomLevel.Load(int3(int2(input.position.xy), 0)).rgb, sum, bloomUpParams.x), 1.0);
}
