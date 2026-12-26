// Reactive mask (plan F8 Task 5): how much the BLEND, transmissive and splat draws changed a pixel. They write no motion
// vectors, so the history does not follow them. 0 = trust the history.
#include "fullscreen.hlsli"
#include "color.hlsli"

cbuffer Reactive : register(b0, space0)
{
    float4 reactiveParams; // x: scale, y: most
};
Texture2D<float4> opaqueColor : register(t1, space0); // before those draws
Texture2D<float4> sceneColor : register(t2, space0);

float4 PSMain(VSOutput input) : SV_Target0
{
    const int3 pixel = int3(int2(input.position.xy), 0);
    const float3 d = abs(compress(finite4(sceneColor.Load(pixel)).rgb) - compress(finite4(opaqueColor.Load(pixel)).rgb));
    return min(max(d.r, max(d.g, d.b)) * reactiveParams.x, reactiveParams.y);
}
