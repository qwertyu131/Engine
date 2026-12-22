// KHR_gaussian_splatting, CPU path (plan F6b Task 3): one instance per splat in back-to-front order, its SplatView
// (engine/renderer/SplatMath.h, 48 bytes) as per-instance vertex data.
#include "splat_common.hlsli"

struct VSInput
{
    float4 centerOpacity : TEXCOORD0; // NDC xy, depth, opacity
    float4 axes : TEXCOORD1;          // major xy, minor xy: 1 sigma, NDC units
    float4 color : TEXCOORD2;
};

SplatVSOutput VSMain(VSInput input, uint vertexId : SV_VertexID)
{
    return splatVertex(vertexId, input.centerOpacity, input.axes, input.color.rgb);
}
