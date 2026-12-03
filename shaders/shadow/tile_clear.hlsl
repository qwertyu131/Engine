// Shadow tile clear (plan F5 Task 5, r.Shadow.Cache): the renderer redraws only the shadow-atlas tiles whose key
// changed and loads the rest of the atlas, so a changed tile is cleared inside its own rect first. Drawn with the tile's
// viewport and scissor, depth compare Always + depth write, no colour target and no resources: a fullscreen triangle at
// clip depth 1 (viewport depth range [0, 1]: exactly 1.0, the value the whole-atlas clear writes).
struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(uint id : SV_VertexID)
{
    const float2 uv = float2(float((id << 1) & 2u), float(id & 2u));
    VSOutput o;
    o.position = float4(uv * 2.0 - 1.0, 1.0, 1.0);
    return o;
}

void PSMain(VSOutput input)
{
}
