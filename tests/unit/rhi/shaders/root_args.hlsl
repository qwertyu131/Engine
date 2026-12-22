// Root-argument test shader (plan F7 Task 3, tests/unit/rhi/test_d3d12.cpp): VSLeft and VSDraw give two pipelines with
// different root signatures (only VSDraw reads space3) and the same space0 layout.
cbuffer Frame : register(b0, space0)
{
    float4 frameColor;
};
cbuffer Draw : register(b0, space3)
{
    float4 drawOffset; // x: added to the clip-space x of the quad
};

struct VSOutput
{
    float4 position : SV_Position;
};

// Two triangles covering x in [-1, 0], y in [-1, 1].
float4 leftHalf(uint id)
{
    const float2 corner = float2(id == 1 || id == 4 || id == 5, id == 2 || id == 3 || id == 5);
    return float4(corner.x - 1.0, corner.y * 2.0 - 1.0, 0.0, 1.0);
}

VSOutput VSLeft(uint id : SV_VertexID)
{
    VSOutput o;
    o.position = leftHalf(id);
    return o;
}

VSOutput VSDraw(uint id : SV_VertexID)
{
    VSOutput o;
    o.position = leftHalf(id) + float4(drawOffset.x, 0.0, 0.0, 0.0);
    return o;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    return frameColor;
}
