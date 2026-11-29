// Dynamic-buffer test shader (plan F4 Task 3, tests/unit/rhi/test_dynamic_buffer.cpp): the vertex stage reads a cbuffer
// (red), a storage buffer (green) and a vertex stream (the triangle's x offset), so every per-frame value a frame
// writes with IDevice::updateBuffer shows in its readback. Compiled by tests/unit/CMakeLists.txt from
// tests/unit/rhi/shaders/library.json (not part of shaders/library.json: the shader library counts stay as F3).
cbuffer Params : register(b0, space3)
{
    float4 cbValue; // x -> red
};
StructuredBuffer<float4> storageValues : register(t1, space3); // [0].x -> green

struct VSInput
{
    float2 position : POSITION;
};

struct VSOutput
{
    float4 position : SV_Position;
    float4 color : COLOR0;
};

VSOutput VSMain(VSInput input)
{
    VSOutput o;
    o.position = float4(input.position, 0.0, 1.0);
    o.color = float4(cbValue.x, storageValues[0].x, 0.0, 1.0);
    return o;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    return input.color;
}
