// FSR1, second pass (plan F9 Task 4): RCAS, the sharpening at output size, in the colour space of the first pass.
#include "fsr1.hlsli"

Texture2D<float4> easuColor : register(t1, space0);

#define FSR_RCAS_F 1
#define FSR_RCAS_PASSTHROUGH_ALPHA 1
AF4 FsrRcasLoadF(ASU2 p)
{
    const float4 c = easuColor.Load(int3(clamp(p, int2(0, 0), int2(fsr1Sizes.zw) - 1), 0));
    // Not 0 and not 1: RCAS divides by both ends of the range.
    return float4(clamp(encode(c.rgb), 1e-4, 1.0 - 1.0 / 65536.0), c.a);
}
void FsrRcasInputF(inout AF1 r, inout AF1 g, inout AF1 b) {}
#include "../../third_party/fsr1/ffx_fsr1.h"

float4 PSMain(VSOutput input) : SV_Target0
{
    // Not FsrRcasCon: the share of the full strength itself, so that 0 is off without a step.
    const uint4 con = uint4(asuint(fsr1Params.y), 0u, 0u, 0u);
    float4 c;
    FsrRcasF(c.r, c.g, c.b, c.a, uint2(input.position.xy), con);
    return float4(decode(max(c.rgb, 0.0)), c.a);
}
