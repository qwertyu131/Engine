// generateMips of the D3D12 backend (plan F7 Task 3): one level from the previous one, one layer per draw. A bilinear
// sample at the centre of the target texel is the exact 2 x 2 box average for even source sizes.
// Compiled to MipDownsampleDxil.h by scripts/gen_mip_dxil.py; the root signature is in D3D12Mips.cpp.
Texture2DArray<float4> sourceLevel : register(t0, space0); // one mip, one layer
SamplerState linearClamp : register(s1, space0);

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    VSOutput o;
    o.uv = float2((vertexId << 1) & 2, vertexId & 2); // (0, 0), (2, 0), (0, 2)
    o.position = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    return sourceLevel.SampleLevel(linearClamp, float3(input.uv, 0.0), 0.0);
}
