// shaderc test fixture (plan F10 Task 3): texture units and block bindings of the GLSL ES targets.
//   PSUnits      a texture with two samplers and a Load (3 units), one with a Load only (1), an array of 2 (2 units)
//   PSBlocks     2 uniform blocks, 3 storage blocks; two of them have the same element type
//   PSTooMany    4 storage blocks: a fragment shader has the bindings 0..2
//   VSBlocks     5 storage blocks: a vertex shader has the bindings 3..7
//   VSTooMany    6 storage blocks
//   CSBlocks     8 storage blocks and a storage image: a compute shader counts from 0
//   PSImage, VSImage   a storage image in a graphics stage: refused (wgsl too)
cbuffer Second : register(b9, space1)
{
    float4 second;
};
cbuffer First : register(b3, space0)
{
    float4 first;
};
Texture2D<float4> pairs : register(t20, space2);
Texture2D<float4> loaded : register(t1, space2);
Texture2D<float4> list[2] : register(t30, space2);
SamplerState samplerB : register(s6, space0);
SamplerState samplerA : register(s5, space0);

StructuredBuffer<float4> buffer0 : register(t0, space3);
StructuredBuffer<float4> buffer1 : register(t1, space3);
StructuredBuffer<uint> buffer2 : register(t2, space3);
StructuredBuffer<uint2> buffer3 : register(t3, space3);
StructuredBuffer<float2> buffer4 : register(t4, space3);
StructuredBuffer<uint4> buffer5 : register(t5, space3);
StructuredBuffer<int> buffer6 : register(t6, space3);
RWStructuredBuffer<float4> result : register(u7, space3);
RWTexture2D<float4> image : register(u8, space3);

float4 PSUnits(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    return pairs.Sample(samplerB, uv) + pairs.Sample(samplerA, uv) + pairs.Load(int3(pos.xy, 0)) +
           loaded.Load(int3(pos.xy, 0)) + list[0].Sample(samplerA, uv) + list[1].Sample(samplerA, uv);
}

float4 PSBlocks(float4 pos : SV_Position) : SV_Target0
{
    const uint i = uint(pos.x);
    return first + second + buffer0[i] + buffer1[i] + float(buffer2[i]);
}

float4 PSTooMany(float4 pos : SV_Position) : SV_Target0
{
    const uint i = uint(pos.x);
    return buffer0[i] + buffer1[i] + float(buffer2[i]) + float(buffer3[i].x);
}

float4 VSBlocks(float4 pos : POSITION, uint i : SV_VertexID) : SV_Position
{
    return pos + buffer0[i] + buffer1[i] + float(buffer2[i]) + float(buffer3[i].x) + buffer4[i].x;
}

float4 VSTooMany(float4 pos : POSITION, uint i : SV_VertexID) : SV_Position
{
    return VSBlocks(pos, i) + float4(buffer5[i]);
}

float4 PSImage(float4 pos : SV_Position) : SV_Target0
{
    image[uint2(pos.xy)] = first;
    return first;
}

float4 VSImage(float4 pos : POSITION, uint i : SV_VertexID) : SV_Position
{
    image[uint2(i, 0)] = first;
    return pos;
}

[numthreads(1, 1, 1)]
void CSBlocks(uint3 id : SV_DispatchThreadID)
{
    const uint i = id.x;
    result[i] = buffer0[i] + buffer1[i] + float(buffer2[i]) + float(buffer3[i].x) + buffer4[i].x +
                float4(buffer5[i]) + float(buffer6[i]);
    image[id.xy] = first;
}
