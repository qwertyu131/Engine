// Vertex shader of the full-screen post passes (plan F8 Task 3): draw(3), no vertex buffer. The pixel shaders address their
// inputs by SV_Position (texel centres), so there is no texture coordinate.
#ifndef POST_FULLSCREEN_HLSLI
#define POST_FULLSCREEN_HLSLI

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

#endif // POST_FULLSCREEN_HLSLI
