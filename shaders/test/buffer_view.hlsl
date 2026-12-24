// Makes a storage buffer readable in a test (plan F6b Task 2): the RHI reads back textures only.
//   VSMain / PSMain    full-screen triangle; the pixel (x, y) shows viewValues[y * width + x], byte 0 in red ... byte 3
//                      in alpha (RGBA8_UNORM stores n / 255 exactly);
//   VSValue / PSValue  the vertex stage reads viewValues[0], so the picture shows that a draw sees a dispatch's result;
//   PSColor            writes viewColor (premultiplied blending test).
cbuffer ViewParams : register(b0, space3)
{
    uint4 viewParams; // x = width in pixels, y = element count
    float4 viewColor;
};
StructuredBuffer<uint> viewValues : register(t1, space3);

struct VSOutput
{
    float4 position : SV_Position;
};

struct VSValueOutput
{
    float4 position : SV_Position;
    nointerpolation float4 color : COLOR0;
};

float4 fullscreen(uint id)
{
    return float4(float2(float((id << 1) & 2u), float(id & 2u)) * 2.0 - 1.0, 0.0, 1.0);
}

float4 unpackBytes(uint v)
{
    return float4(float(v & 255u), float((v >> 8u) & 255u), float((v >> 16u) & 255u), float(v >> 24u)) / 255.0;
}

VSOutput VSMain(uint id : SV_VertexID)
{
    VSOutput o;
    o.position = fullscreen(id);
    return o;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    const uint2 p = uint2(input.position.xy);
    const uint i = p.y * viewParams.x + p.x;
    return i < viewParams.y ? unpackBytes(viewValues[i]) : float4(0.0, 0.0, 0.0, 0.0);
}

VSValueOutput VSValue(uint id : SV_VertexID)
{
    VSValueOutput o;
    o.position = fullscreen(id);
    o.color = unpackBytes(viewValues[0]);
    return o;
}

float4 PSValue(VSValueOutput input) : SV_Target0
{
    return input.color;
}

float4 PSColor(VSOutput input) : SV_Target0
{
    return viewColor;
}
