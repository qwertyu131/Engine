// Radix sort, step 3 (plan F6b Task 4, engine/renderer/SplatSort.h): one group per block of 1024 elements moves its elements
// to their places. An element's rank among the block's elements of its digit is the number of mask bits before its own, so
// it does not depend on the order in which the threads run and the sort is stable.
cbuffer SortParams : register(b0, space3)
{
    uint4 sortParams; // x = element count, y = blocks, z = digit shift
    uint4 sortRange;  // x = first element of the source, y = first element of the destination
};
StructuredBuffer<uint> sortKeys : register(t1, space3);
StructuredBuffer<uint> sortValues : register(t2, space3);
StructuredBuffer<uint> sortOffsets : register(t3, space3); // sort_count's counters after sort_scan
RWStructuredBuffer<uint> sortKeysOut : register(u4, space3);
RWStructuredBuffer<uint> sortValuesOut : register(u5, space3);

groupshared uint digitMask[512]; // 16 digits x 32 words, one bit per element of the block

[numthreads(256, 1, 1)]
void CSScatter(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    digitMask[thread] = 0u;
    digitMask[thread + 256u] = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint keys[4] = { 0u, 0u, 0u, 0u };
    uint k;
    for (k = 0u; k < 4u; ++k)
    {
        const uint local = thread * 4u + k;
        const uint i = group.x * 1024u + local;
        if (i < sortParams.x)
        {
            keys[k] = sortKeys[sortRange.x + i];
            uint previous;
            InterlockedOr(digitMask[((keys[k] >> sortParams.z) & 15u) * 32u + (local >> 5u)], 1u << (local & 31u), previous);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    for (k = 0u; k < 4u; ++k)
    {
        const uint local = thread * 4u + k;
        const uint i = group.x * 1024u + local;
        if (i < sortParams.x)
        {
            const uint digit = (keys[k] >> sortParams.z) & 15u;
            const uint word = local >> 5u;
            uint rank = countbits(digitMask[digit * 32u + word] & ((1u << (local & 31u)) - 1u));
            for (uint w = 0u; w < word; ++w)
            {
                rank += countbits(digitMask[digit * 32u + w]);
            }
            const uint at = sortRange.y + sortOffsets[digit * sortParams.y + group.x] + rank;
            sortKeysOut[at] = keys[k];
            sortValuesOut[at] = sortValues[sortRange.x + i];
        }
    }
}
