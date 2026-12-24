// KHR_gaussian_splatting composite (plan F6b Task 3): the isolation target of one run over the scene colour, full screen,
// premultiplied blend. The target holds the run's splats blended in the splat colour space (README: blending MUST happen
// there): accumulated premultiplied colour C and coverage A. The run's colour C / A is converted once to the space the
// scene target blends in, then written premultiplied; the blend unit adds the scene x (1 - A).
#include "../post/tonemap.hlsl"

cbuffer SplatComposite : register(b0, space0)
{
    uint4 compositeMode; // x: 0 = unchanged, 1 = linear -> gamma 2.2 (UNORM target), 2 = sRGB -> linear (sRGB target)
};
Texture2D<float4> splatLayer : register(t1, space0);

struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    VSOutput o;
    o.position = float4(vertexId == 1u ? 3.0 : -1.0, vertexId == 2u ? 3.0 : -1.0, 0.0, 1.0);
    return o;
}

float srgbToLinear(float c)
{
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

float4 PSMain(VSOutput input) : SV_Target0
{
    const float4 layer = splatLayer.Load(int3(int2(input.position.xy), 0));
    if (compositeMode.x == 0u || !(layer.a > 0.0))
    {
        return layer;
    }
    float3 c = max(layer.rgb / layer.a, 0.0);
    if (compositeMode.x == 1u)
    {
        c = linearTosRGB(c);
    }
    else
    {
        c = float3(srgbToLinear(c.r), srgbToLinear(c.g), srgbToLinear(c.b));
    }
    return float4(c * layer.a, layer.a);
}
