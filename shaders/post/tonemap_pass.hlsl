// Last pass of the HDR path (plan F8 Task 3): linear scene colour at output size -> bloom (Task 6) -> exposure, tonemap operator and output
// encode, the same function the direct path runs in its fragment shaders (tonemap.hlsl). Alpha passes unchanged, except after an
// upscaler SDK (plan F9 Task 8), whose alpha means nothing.
#include "fullscreen.hlsli"
#include "tonemap.hlsl"

cbuffer TonemapPass : register(b0, space0)
{
    float4 tonemapParams; // x: exposure, y: share of the bloom, z, w: 1 / output size
    uint4 tonemapFlags;   // x = 1: gamma 2.2 encode (UNORM target), y: operator, z = 1: there is bloom, w = 1: alpha 1
};
Texture2D<float4> sceneColor : register(t1, space0);
Texture2D<float4> bloomColor : register(t2, space0); // half size
SamplerState linearClamp : register(s3, space0);

float4 PSMain(VSOutput input) : SV_Target0
{
    float4 scene = sceneColor.Load(int3(int2(input.position.xy), 0));
    if (tonemapFlags.z != 0u)
    {
        const float3 bloom = bloomColor.SampleLevel(linearClamp, input.position.xy * tonemapParams.zw, 0.0).rgb;
        scene.rgb = lerp(scene.rgb, bloom, tonemapParams.y);
    }
    // Aces takes negative components (a colour outside its input primaries, inverseAcesHill); the others have none.
    const float3 color = tonemapFlags.y == 1u ? scene.rgb : max(scene.rgb, 0.0);
    return float4(toneMapOutput(color, tonemapParams.x, tonemapFlags.x, tonemapFlags.y), tonemapFlags.w != 0u ? 1.0 : scene.a);
}
