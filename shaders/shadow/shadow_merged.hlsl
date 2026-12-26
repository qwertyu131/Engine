// Shadow-map depth pass of the merged casters (plan F8 Task 8, engine/renderer/Shadows.h MergedCasters): every rigid opaque
// caster of the scene in one vertex and one index buffer, so a tile takes few draws. A vertex names its caster, whose world
// matrix comes from a storage buffer; the position is multiplied as in shadow.hlsl, so the depth is the same. No material:
// MASK casters keep their own draws. T1 / T2 only.
#include "../common/bindings.hlsli"

StructuredBuffer<float4x4> casterMatrices : register(t5, space3); // world matrix per caster

struct MergedVSInput
{
    float3 position : POSITION;
    uint caster : BLENDINDICES0;
};
struct MergedVSOutput
{
    float4 position : SV_Position;
};

MergedVSOutput VSMain(MergedVSInput input)
{
    MergedVSOutput o;
    o.position = mul(viewProj, mul(casterMatrices[input.caster], float4(input.position, 1.0)));
    return o;
}

void PSMain(MergedVSOutput input)
{
}
