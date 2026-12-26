// The occlusion at render size (plan F8 Task 10): the mean of the 4 x 4 half size values around the pixel, one of each turn
// of ssao.hlsl, those on its own surface only: a value counts less the farther it is behind or before the pixel, and nothing
// at the radius. So it is the blur and the scaling up in one pass.
#include "fullscreen.hlsli"
#include "ssao.hlsli"

Texture2D<float2> halfOcclusion : register(t2, space0);

float4 PSMain(VSOutput input) : SV_Target0
{
    const int2 pixel = int2(input.position.xy);
    const float depth = sceneDepth.Load(int3(pixel, 0));
    if (depth >= 1.0)
    {
        return float4(1.0, 1.0, 1.0, 1.0);
    }
    const float away = -viewZ(depth);
    const int2 size = int2(ssaoSize.xy + 1u) / 2;
    float2 sum = float2(0.0, 0.0); // occlusion, weight
    for (int y = -1; y <= 2; ++y)
    {
        for (int x = -1; x <= 2; ++x)
        {
            const int2 at = pixel / 2 + int2(x, y);
            if (at.x >= 0 && at.y >= 0 && at.x < size.x && at.y < size.y)
            {
                const float2 value = halfOcclusion.Load(int3(at, 0));
                const float weight = value.y > 0.0 ? saturate(1.0 - abs(value.y - away) / ssaoParams.x) : 0.0;
                sum += float2(value.x * weight, weight);
            }
        }
    }
    const float open = sum.y > 0.01 ? sum.x / sum.y : 1.0;
    return float4(open, open, open, 1.0);
}
