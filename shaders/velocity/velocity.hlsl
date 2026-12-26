// Motion of the draws that moved since the last frame (plan F8 Task 4), drawn over the camera motion with the depth of the
// scene (LessEqual, no depth write). The vertex stage is the position path of pbr.hlsl, once with this frame's world matrix,
// joints and weights and once with the last frame's. Output uv(current) - uv(previous), both unjittered. MASK materials
// discard as pbr.hlsl does, with the same texture sample.
//
// Permutations (velocity.permutations.json): TIER x FG_SKIN x FG_MORPH, without TIER 0. The bindings are those of the PBR
// shader (shaders/common/bindings.hlsli: space2 Material + base colour, space3 Object / joints / morph) and the ones below.
#include "../common/bindings.hlsli"
#include "../common/vertex.hlsli"
#include "../common/skin.hlsli"
#include "../common/morph.hlsli"

cbuffer Velocity : register(b6, space0)
{
    float4x4 rasterViewProj; // jittered, as the main pass
    float4x4 currentViewProj;
    float4x4 previousViewProj;
    float4x4 previousWorld;
};
#if FG_SKIN
StructuredBuffer<float4x4> previousJointMatrices : register(t5, space3); // the layout of jointMatrices
#endif
#if FG_MORPH
StructuredBuffer<float> previousMorphTargetWeights : register(t6, space3);
#endif

struct VelocityVSInput
{
    VSInput vertex;
    float3 previousPosition : PREVIOUS_POSITION; // POSITION; the last frame's in a CPU-deformed draw
};

struct VelocityVSOutput
{
    float4 position : SV_Position;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float4 color : COLOR0;
    float4 currentClip : CURRENT_CLIP;
    float4 previousClip : PREVIOUS_CLIP;
};

#if FG_SKIN
float4x4 previousJoint(uint joint, float weight)
{
    return weight * previousJointMatrices[joint * 2u];
}

float4x4 previousSkinMatrix(VSInput v)
{
    const float weightSum = dot(v.weights, float4(1.0, 1.0, 1.0, 1.0)) + dot(v.weights1, float4(1.0, 1.0, 1.0, 1.0));
    if (weightSum == 0.0)
    {
        return float4x4(1.0, 0.0, 0.0, 0.0,
                        0.0, 1.0, 0.0, 0.0,
                        0.0, 0.0, 1.0, 0.0,
                        0.0, 0.0, 0.0, 1.0);
    }
    return previousJoint(v.joints.x, v.weights.x) + previousJoint(v.joints.y, v.weights.y) +
           previousJoint(v.joints.z, v.weights.z) + previousJoint(v.joints.w, v.weights.w) +
           previousJoint(v.joints1.x, v.weights1.x) + previousJoint(v.joints1.y, v.weights1.y) +
           previousJoint(v.joints1.z, v.weights1.z) + previousJoint(v.joints1.w, v.weights1.w);
}
#endif

VelocityVSOutput VSMain(VelocityVSInput input)
{
    const MorphDelta morph = morphDelta(input.vertex);
    float4 position = float4(input.vertex.position + morph.position, 1.0);
    float4 previous = float4(input.previousPosition, 1.0);
#if FG_MORPH
    for (uint t = 0u; t < morphInfo.x; ++t)
    {
        previous.xyz += previousMorphTargetWeights[t] * morphDeltas[(t * morphInfo.y + input.vertex.vertexId) * morphInfo.z].xyz;
    }
#endif
#if FG_SKIN
    position = mul(skinMatrix(input.vertex, 0u), position);
    previous = mul(previousSkinMatrix(input.vertex), previous);
#endif
    const float4 worldPosition = mul(world, position);
    VelocityVSOutput o;
    o.position = mul(rasterViewProj, worldPosition);
    o.position.z -= 1e-6 * o.position.w; // the main pass drew the same surface: equal depths pass
    o.uv0 = input.vertex.uv0 + morph.uv0;
    o.uv1 = input.vertex.uv1 + morph.uv1;
    o.color = morphColor(input.vertex.color, morph);
    o.currentClip = mul(currentViewProj, worldPosition);
    o.previousClip = mul(previousViewProj, mul(previousWorld, previous));
    return o;
}

float2 PSMain(VelocityVSOutput input) : SV_Target0
{
    const float2 uv = texCoordSets.x == 1u ? input.uv1 : input.uv0;
    const float4 r0 = uvTransform[2u * TEX_BASE_COLOR];
    const float4 r1 = uvTransform[2u * TEX_BASE_COLOR + 1u];
    const float2 tuv = float2(dot(r0.xy, uv) + r0.z, dot(r1.xy, uv) + r1.z);
    const float alpha = baseColorFactor.a * baseColorTexture.Sample(baseColorSampler, tuv).a * input.color.a;
    if (materialFlags.x == 1u && alpha < alphaParams.x)
    {
        discard;
    }
    if (input.previousClip.w <= 0.0)
    {
        return float2(4.0, 4.0); // behind the last camera: outside of its image
    }
    const float2 motion = input.currentClip.xy / input.currentClip.w - input.previousClip.xy / input.previousClip.w;
    return clamp(motion * float2(0.5, -0.5), -4.0, 4.0);
}
