// Foreign access tests (plan F9 Task 2, tests/unit/rhi/test_foreign.cpp).
//   VSMain / PSColor   full-screen triangle in probeColor;
//   VSMain / PSSample  the texture under the pixel with an implicit level of detail: a texture as large as the viewport is
//                      read at level 0 plus the bias of the sampler;
//   CSRead             the red channel of a texture as bits, one element per texel.
cbuffer ProbeParams : register(b0, space3)
{
    float4 probeColor; // CSRead: x = width of the texture
};
Texture2D<float4> probeTexture : register(t1, space3);
SamplerState probeSampler : register(s2, space3);
RWStructuredBuffer<uint> probeOutput : register(u3, space3);

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOutput VSMain(uint id : SV_VertexID)
{
    VSOutput o;
    o.uv = float2(float((id << 1) & 2u), float(id & 2u));
    o.position = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float4 PSColor(VSOutput input) : SV_Target0
{
    return probeColor;
}

float4 PSSample(VSOutput input) : SV_Target0
{
    return probeTexture.Sample(probeSampler, input.uv);
}

[numthreads(8, 8, 1)]
void CSRead(uint3 id : SV_DispatchThreadID)
{
    probeOutput[id.y * uint(probeColor.x) + id.x] = asuint(probeTexture.Load(int3(int2(id.xy), 0)).x);
}
