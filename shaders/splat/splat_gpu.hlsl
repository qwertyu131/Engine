// KHR_gaussian_splatting, GPU path (plan F6b Task 4): instance i of a run draws element splatOrder[first + i]. `first` comes
// from a cbuffer: D3D's SV_InstanceID does not include a draw's first instance, Vulkan's does.
#include "splat_common.hlsli"

cbuffer SplatDraw : register(b0, space3)
{
    uint4 splatDraw; // x = first element of the run
};
StructuredBuffer<uint> splatOrder : register(t1, space3);
StructuredBuffer<float4> splatViews : register(t2, space3); // 3 per element: SplatView

SplatVSOutput VSMain(uint vertexId : SV_VertexID, uint instanceId : SV_InstanceID)
{
    const uint o = splatOrder[splatDraw.x + instanceId] * 3u;
    return splatVertex(vertexId, splatViews[o], splatViews[o + 1u], splatViews[o + 2u].rgb);
}
