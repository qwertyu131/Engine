// One cbuffer read by both stages, with a different Metal buffer index in each (plan F13 Task 6, tests/unit/rhi/
// test_metal_draw.mm): indices count per stage, so Shared is buffer 0 of the vertex stage and buffer 1 of the pixel stage,
// where First is buffer 0.
cbuffer First : register(b0, space0)
{
    float4 firstValue;
};
cbuffer Shared : register(b0, space3)
{
    float4 sharedValue;
};

struct VSOutput
{
    float4 position : SV_Position;
    nointerpolation float4 color : COLOR0;
};

VSOutput VSMain(uint id : SV_VertexID)
{
    VSOutput o;
    o.position = float4(float2(float((id << 1) & 2u), float(id & 2u)) * 2.0 - 1.0, 0.0, 1.0);
    o.color = sharedValue;
    return o;
}

// red: Shared as the vertex stage sees it; green: as the pixel stage does; blue: First.
float4 PSMain(VSOutput input) : SV_Target0
{
    return float4(input.color.x, sharedValue.x, firstValue.x, 1.0);
}
