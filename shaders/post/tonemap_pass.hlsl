// Last pass of the HDR path (plan F8 Task 3): linear scene colour at output size -> exposure, tonemap operator and output
// encode, the same function the direct path runs in its fragment shaders (tonemap.hlsl). Alpha passes unchanged.
#include "fullscreen.hlsli"
#include "tonemap.hlsl"

cbuffer TonemapPass : register(b0, space0)
{
    float4 tonemapParams; // x: exposure
    uint4 tonemapFlags;   // x = 1: gamma 2.2 encode (UNORM target), y: operator
};
Texture2D<float4> sceneColor : register(t1, space0);

float4 PSMain(VSOutput input) : SV_Target0
{
    const float4 scene = sceneColor.Load(int3(int2(input.position.xy), 0));
    // Aces takes negative components (a colour outside its input primaries, inverseAcesHill); the others have none.
    const float3 color = tonemapFlags.y == 1u ? scene.rgb : max(scene.rgb, 0.0);
    return float4(toneMapOutput(color, tonemapParams.x, tonemapFlags.x, tonemapFlags.y), scene.a);
}
