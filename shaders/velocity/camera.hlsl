// Motion of the camera for every pixel (plan F8 Task 4): the depth of the scene and two matrices from this frame's
// unjittered clip space to the last frame's. Output uv(current) - uv(previous), unjittered. Moving draws are drawn over it
// (velocity.hlsl). A still camera has two identity matrices and gives exactly 0.
#include "../post/fullscreen.hlsli"

cbuffer CameraMotion : register(b0, space0)
{
    float4x4 reproject;           // a point at the depth of the scene
    float4x4 reprojectBackground; // a direction (depth 1): the background is infinitely far away
    float4 cameraMotionParams;    // xy = 1 / size, zw = this frame's jitter in ndc
};
Texture2D<float> sceneDepth : register(t1, space0);

float2 PSMain(VSOutput input) : SV_Target0
{
    const float2 uv = input.position.xy * cameraMotionParams.xy;
    const float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0) - cameraMotionParams.zw;
    const float depth = sceneDepth.Load(int3(int2(input.position.xy), 0));
    const float4 clip = float4(ndc, depth, 1.0);
    const float4 previous = depth < 1.0 ? mul(reproject, clip) : mul(reprojectBackground, clip);
    if (previous.w <= 0.0)
    {
        return float2(4.0, 4.0); // behind the last camera: outside of its image
    }
    return clamp((ndc - previous.xy / previous.w) * float2(0.5, -0.5), -4.0, 4.0);
}
