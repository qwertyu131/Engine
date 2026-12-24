// KHR_gaussian_splatting (plan F6b Task 3): the quad of one splat and its pixel shader, shared by splat.hlsl (views as
// per-instance vertex data, CPU path) and splat_gpu.hlsl (views from a storage buffer). The view of a splat is
// SplatView of engine/renderer/SplatMath.h.
//
// The quad spans +-3 sigma along both ellipse axes at the splat centre's depth. uv is in sigma units and w is 1, so it
// interpolates linearly on the screen and dot(uv, uv) is the squared Mahalanobis distance of the pixel centre.
#ifndef SPLAT_COMMON_HLSLI
#define SPLAT_COMMON_HLSLI

static const float SPLAT_CUTOFF = 3.0;

struct SplatVSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation float4 color : TEXCOORD1; // rgb in the splat colour space, a = opacity
};

static const float2 kSplatCorners[6] = {
    float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1),
};

SplatVSOutput splatVertex(uint vertexId, float4 centerOpacity, float4 axes, float3 color)
{
    SplatVSOutput o;
    const float2 corner = kSplatCorners[vertexId] * SPLAT_CUTOFF;
    o.uv = corner;
    o.color = float4(color, centerOpacity.w);
    o.position = float4(centerOpacity.xy + corner.x * axes.xy + corner.y * axes.zw, centerOpacity.z, 1.0);
    if (!(centerOpacity.w > 0.0))
    {
        o.position = float4(2.0, 2.0, 0.0, 1.0); // culled: every corner on one point outside the clip volume
    }
    return o;
}

// Premultiplied colour for the premultiplied blend into the isolation target.
float4 PSMain(SplatVSOutput input) : SV_Target0
{
    const float d2 = dot(input.uv, input.uv);
    if (d2 > SPLAT_CUTOFF * SPLAT_CUTOFF)
    {
        discard;
    }
    const float alpha = exp(-0.5 * d2) * input.color.a;
    return float4(input.color.rgb * alpha, alpha);
}

#endif
