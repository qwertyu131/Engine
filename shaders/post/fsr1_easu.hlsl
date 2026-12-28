// FSR1, first pass (plan F9 Task 4): EASU, the edge adaptive scaling from render size to output size. Up to 2x per axis.
// The result is linear again, not the encoded colour: a half float cannot hold values just below 1, where all bright colours
// are.
#include "fsr1.hlsli"

Texture2D<float4> sceneColor : register(t1, space0);

float4 texel(int2 p)
{
    return sceneColor.Load(int3(clamp(p, int2(0, 0), int2(fsr1Sizes.xy) - 1), 0));
}

// The header asks for four texels at a time, one channel per call, red first (FsrEasuF). `p` is the corner that the four texels
// share, in texels: PSMain passes 1 x 1 as the size of the input. The order is that of a gather: lower left, lower right, upper
// right, upper left. Load does without Gather, which T0 does not have.
static float4 tapsG, tapsB;
AF4 FsrEasuRF(AF2 p)
{
    const int2 q = int2(p);
    const float3 a = encode(texel(q + int2(-1, 0)).rgb), b = encode(texel(q).rgb);
    const float3 c = encode(texel(q + int2(0, -1)).rgb), d = encode(texel(q + int2(-1, -1)).rgb);
    tapsG = float4(a.g, b.g, c.g, d.g);
    tapsB = float4(a.b, b.b, c.b, d.b);
    return float4(a.r, b.r, c.r, d.r);
}
AF4 FsrEasuGF(AF2 p) { return tapsG; }
AF4 FsrEasuBF(AF2 p) { return tapsB; }

#define FSR_EASU_F 1
#include "../../third_party/fsr1/ffx_fsr1.h"

float4 PSMain(VSOutput input) : SV_Target0
{
    const float2 render = float2(fsr1Sizes.xy), output = float2(fsr1Sizes.zw);
    uint4 con0, con1, con2, con3;
    FsrEasuCon(con0, con1, con2, con3, render.x, render.y, 1.0, 1.0, output.x, output.y);
    float3 color;
    FsrEasuF(color, uint2(input.position.xy), con0, con1, con2, con3);

    // EASU has no alpha: bilinear.
    const float2 p = input.position.xy * render / output - 0.5;
    const int2 base = int2(floor(p));
    const float2 t = p - floor(p);
    const float alpha = lerp(lerp(texel(base).a, texel(base + int2(1, 0)).a, t.x),
                             lerp(texel(base + int2(0, 1)).a, texel(base + int2(1, 1)).a, t.x), t.y);
    return float4(decode(color), alpha);
}
