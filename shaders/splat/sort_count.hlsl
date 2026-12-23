// Radix sort, step 1 (plan F6b Task 4, engine/renderer/SplatSort.h): one group per block of 1024 elements writes the block's
// 16 digit counts, digit-major: sortCounters[digit * blocks + block].
cbuffer SortParams : register(b0, space3)
{
    uint4 sortParams; // x = element count, y = blocks, z = digit shift
    uint4 sortRange;  // x = first element of the source, y = first element of the destination
};
StructuredBuffer<uint> sortKeys : register(t1, space3);
RWStructuredBuffer<uint> sortCounters : register(u2, space3);

groupshared uint digitCount[16];

[numthreads(256, 1, 1)]
void CSCount(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    if (thread < 16u)
    {
        digitCount[thread] = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint k = 0u; k < 4u; ++k)
    {
        const uint i = group.x * 1024u + thread * 4u + k;
        if (i < sortParams.x)
        {
            uint previous;
            InterlockedAdd(digitCount[(sortKeys[sortRange.x + i] >> sortParams.z) & 15u], 1u, previous);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (thread < 16u)
    {
        sortCounters[thread * sortParams.y + group.x] = digitCount[thread];
    }
}
