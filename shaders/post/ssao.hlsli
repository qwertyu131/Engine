// What the two passes of the ambient occlusion share (plan F8 Task 10; engine/renderer/Ssao.cpp): the depth of the scene and
// the way back to view space, for any perspective or parallel projection.
#ifndef POST_SSAO_HLSLI
#define POST_SSAO_HLSLI

cbuffer Ssao : register(b0, space0)
{
    float4 ssaoDepth;   // clip z = x * z + y, clip w = z * z + w (view z < 0 in front of the camera)
    float4 ssaoProject; // clip x = x * x + z * z + ssaoOffset.x, clip y = y * y + w * z + ssaoOffset.y
    float4 ssaoOffset;
    float4 ssaoParams;  // x = radius in world units, y = intensity
    uint4 ssaoSize;     // xy = size of sceneDepth
};
Texture2D<float> sceneDepth : register(t1, space0);

float viewZ(float depth)
{
    return (ssaoDepth.y - depth * ssaoDepth.w) / (depth * ssaoDepth.z - ssaoDepth.x);
}

float clipW(float z)
{
    return ssaoDepth.z * z + ssaoDepth.w;
}

float3 viewPosition(int2 pixel, float depth)
{
    const float z = viewZ(depth);
    const float2 uv = (float2(pixel) + 0.5) / float2(ssaoSize.xy);
    const float2 clip = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0) * clipW(z);
    return float3((clip - ssaoProject.zw * z - ssaoOffset.xy) / ssaoProject.xy, z);
}

#endif // POST_SSAO_HLSLI
