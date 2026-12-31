// shaderc test fixture (plan F10 Task 4): how the textures and samplers of the web targets are bound.
//   PSTypes      every spelling of the component type; samplers over one and over several textures
//   VSTypes      a texture in the vertex stage
//   CSTypes      a texture in the compute stage
//   PSInt, PSMultisample, PSAlias   types that the reflection has no word for, or whose channels it cannot see
//   PSCompare, CSGather   a comparison sampler, which the reflection has no field for
typedef Texture2D<float> DepthTexture;

Texture2D<float> one : register(t0, space0);
Texture2D<half> oneHalf : register(t1, space0);
Texture2D<unorm float> oneUnorm : register(t2, space0);
Texture2D<float1> oneVector : register(t3, space0);
TextureCube<float> oneCube : register(t4, space0);
Texture2D<float2> two : register(t5, space0);
Texture2D<float4> four : register(t6, space0);
Texture2D noTemplate : register(t7, space0);
Texture2D<uint> ids : register(t8, space0);
Texture2D<uint4> ids4 : register(t9, space0);
SamplerState nearestOne : register(s20, space0);  // reads one-channel textures only
SamplerState filtering : register(s21, space0);   // reads the others only
SamplerComparisonState compare : register(s22, space0);
Texture2D<int> signedIds : register(t30, space0);
Texture2DMS<float4> samples : register(t31, space0);
DepthTexture alias : register(t32, space0);
RWStructuredBuffer<float4> result : register(u40, space0);

float4 PSTypes(float4 pos : SV_Position, float3 uv : TEXCOORD0) : SV_Target0
{
    const int3 at = int3(pos.xy, 0);
    float4 c = one.Sample(nearestOne, uv.xy) + oneCube.Sample(nearestOne, uv) + one.Load(at);
    c += oneHalf.Load(at) + oneUnorm.Load(at) + oneVector.Load(at);
    c += two.Sample(filtering, uv.xy).xyxy + four.Sample(filtering, uv.xy) + noTemplate.Load(at);
    return c + float(ids.Load(at)) + float4(ids4.Load(at));
}

float4 VSTypes(float4 pos : POSITION) : SV_Position
{
    return pos + one.SampleLevel(nearestOne, pos.xy, 0.0) + four.Load(int3(0, 0, 0));
}

[numthreads(1, 1, 1)]
void CSTypes(uint3 id : SV_DispatchThreadID)
{
    result[id.x] = one.Load(int3(id.xy, 0)) + two.Load(int3(id.xy, 0)).xyxy;
}

float4 PSInt(float4 pos : SV_Position) : SV_Target0
{
    return float(signedIds.Load(int3(pos.xy, 0)));
}

float4 PSMultisample(float4 pos : SV_Position) : SV_Target0
{
    return samples.Load(int2(pos.xy), 0);
}

float4 PSAlias(float4 pos : SV_Position) : SV_Target0
{
    return alias.Load(int3(pos.xy, 0));
}

float4 PSCompare(float4 pos : SV_Position) : SV_Target0
{
    return one.SampleCmpLevelZero(compare, pos.xy, 0.5) + two.Load(int3(pos.xy, 0)).xyxy;
}

[numthreads(1, 1, 1)]
void CSGather(uint3 id : SV_DispatchThreadID)
{
    result[id.x] = one.GatherCmp(compare, float2(id.xy), 0.5);
}
