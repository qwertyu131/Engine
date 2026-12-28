// Portability probe for the splat sort (plan F6b Task 2, tests/unit/rhi/test_compute.cpp).
//   CSDistance  the squared camera distance of the plan's Global Constraints, bit for bit the C++ result: the world
//               position per axis is ((m0 * x + m1 * y) + m2 * z) + m3, minus the camera, then
//               (dx * dx + dy * dy) + dz * dz. `precise` forbids fused multiply-add and reassociation; it has to
//               survive DXC -> SPIRV-Cross -> FXC on the D3D11 path.
//   CSMask      one group sets one bit per element of a groupshared mask with InterlockedOr (256 threads, 4 elements
//               each) and writes the 32 words out.
#define EXACT_COUNT probeCount.x
#include "../common/exact.hlsli"

cbuffer ProbeParams : register(b0, space3)
{
    float4 probeRows[12];  // four matrices of three rows each; element i uses matrix i & 3
    float4 probeCamera;    // xyz
    uint4 probeCount;      // x = element count
};
StructuredBuffer<float4> probeInput : register(t1, space3); // CSDistance: xyz = position; CSMask: x > 0 sets the bit
RWStructuredBuffer<uint> probeOutput : register(u2, space3);

float worldAxis(float4 row, float3 p)
{
    precise float a = EXACT(row.x * p.x);
    precise float b = EXACT(row.y * p.y);
    precise float c = EXACT(row.z * p.z);
    precise float ab = EXACT(a + b);
    precise float abc = EXACT(ab + c);
    precise float w = EXACT(abc + row.w);
    return w;
}

[numthreads(64, 1, 1)]
void CSDistance(uint3 id : SV_DispatchThreadID)
{
    const uint i = id.x;
    if (i < probeCount.x)
    {
        const float3 p = probeInput[i].xyz;
        const uint m = (i & 3u) * 3u;
        precise float dx = EXACT(worldAxis(probeRows[m + 0u], p) - probeCamera.x);
        precise float dy = EXACT(worldAxis(probeRows[m + 1u], p) - probeCamera.y);
        precise float dz = EXACT(worldAxis(probeRows[m + 2u], p) - probeCamera.z);
        precise float xx = EXACT(dx * dx);
        precise float yy = EXACT(dy * dy);
        precise float zz = EXACT(dz * dz);
        precise float xy = EXACT(xx + yy);
        precise float d2 = xy + zz;
        probeOutput[i] = asuint(d2);
    }
}

groupshared uint maskWords[32];

[numthreads(256, 1, 1)]
void CSMask(uint index : SV_GroupIndex)
{
    if (index < 32u)
    {
        maskWords[index] = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint k = 0u; k < 4u; ++k)
    {
        const uint i = index * 4u + k;
        if (probeInput[i].x > 0.0)
        {
            uint previous;
            InterlockedOr(maskWords[i >> 5u], 1u << (i & 31u), previous);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (index < 32u)
    {
        probeOutput[index] = maskWords[index];
    }
}
