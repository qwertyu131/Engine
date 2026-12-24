// Compute dispatch test (plan F6b Task 2, tests/unit/rhi/test_compute.cpp).
//   CSFill    fillOutput[i] = i * fillParams.y + fillParams.z for i < fillParams.x;
//   CSModify  fillOutput[i] = fillOutput[i] * 3 + i: reads what an earlier dispatch wrote (ShaderWrite -> ShaderWrite).
cbuffer FillParams : register(b0, space3)
{
    uint4 fillParams; // x = element count, y = multiplier, z = offset
};
RWStructuredBuffer<uint> fillOutput : register(u1, space3);

[numthreads(64, 1, 1)]
void CSFill(uint3 id : SV_DispatchThreadID)
{
    if (id.x < fillParams.x)
    {
        fillOutput[id.x] = id.x * fillParams.y + fillParams.z;
    }
}

[numthreads(64, 1, 1)]
void CSModify(uint3 id : SV_DispatchThreadID)
{
    if (id.x < fillParams.x)
    {
        fillOutput[id.x] = fillOutput[id.x] * 3u + id.x;
    }
}
