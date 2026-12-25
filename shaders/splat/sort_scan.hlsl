// Radix sort, step 2 (plan F6b Task 4, engine/renderer/SplatSort.h): the exclusive prefix sum of up to 256 * 256 counters.
//   CSReduce  one group per 256 counters: their sum into scanSums[group];
//   CSSums    one group: the exclusive prefix sum of scanSums;
//   CSScan    one group per 256 counters: their exclusive prefix sum plus scanSums[group].
// Counters past scanParams.x count as 0 and are not written.
cbuffer ScanParams : register(b0, space3)
{
    uint4 scanParams; // x = counters
};
RWStructuredBuffer<uint> scanCounters : register(u1, space3);
RWStructuredBuffer<uint> scanSums : register(u2, space3);

groupshared uint scanFrom[256];
groupshared uint scanTo[256];
groupshared uint scanTotal;

uint counterOrZero(uint i)
{
    return i < scanParams.x ? scanCounters[i] : 0u;
}

[numthreads(256, 1, 1)]
void CSReduce(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    if (thread == 0u)
    {
        scanTotal = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    uint previous;
    InterlockedAdd(scanTotal, counterOrZero(group.x * 256u + thread), previous);
    GroupMemoryBarrierWithGroupSync();
    if (thread == 0u)
    {
        scanSums[group.x] = scanTotal;
    }
}

// One step of the inclusive scan: every element adds the one `distance` before it.
#define SCAN_STEP(source, destination, distance)                                                       \
    destination[thread] = source[thread] + (thread >= distance ? source[thread - distance] : 0u);      \
    GroupMemoryBarrierWithGroupSync();

// scanFrom[thread] is set by every thread; returns the exclusive prefix sum.
uint exclusiveScan(uint thread)
{
    GroupMemoryBarrierWithGroupSync();
    const uint own = scanFrom[thread];
    SCAN_STEP(scanFrom, scanTo, 1u)
    SCAN_STEP(scanTo, scanFrom, 2u)
    SCAN_STEP(scanFrom, scanTo, 4u)
    SCAN_STEP(scanTo, scanFrom, 8u)
    SCAN_STEP(scanFrom, scanTo, 16u)
    SCAN_STEP(scanTo, scanFrom, 32u)
    SCAN_STEP(scanFrom, scanTo, 64u)
    SCAN_STEP(scanTo, scanFrom, 128u)
    return scanFrom[thread] - own;
}

[numthreads(256, 1, 1)]
void CSSums(uint thread : SV_GroupIndex)
{
    scanFrom[thread] = thread * 256u < scanParams.x ? scanSums[thread] : 0u;
    scanSums[thread] = exclusiveScan(thread);
}

[numthreads(256, 1, 1)]
void CSScan(uint3 group : SV_GroupID, uint thread : SV_GroupIndex)
{
    const uint i = group.x * 256u + thread;
    scanFrom[thread] = counterOrZero(i);
    const uint before = exclusiveScan(thread) + scanSums[group.x];
    if (i < scanParams.x)
    {
        scanCounters[i] = before;
    }
}
