// shaderc test fixture (plan F10 Task 6): what ANGLE does with loops on D3D11. In a loop with a `break`, `continue`,
// `return` or `discard` it reads every texture at level 0, and SPIRV-Cross writes an early return as such a loop.
Texture2D<float4> color : register(t0, space0);
SamplerState linearClamp : register(s1, space0);
cbuffer Params : register(b2, space0)
{
    uint mode;
    uint count;
};

struct Input
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

struct Output
{
    float4 first : SV_Target0;
    float4 second : SV_Target1;
};

// Two outputs, a return inside a switch, and one after it.
Output PSReturns(Input input)
{
    Output o;
    o.first = color.Sample(linearClamp, input.uv);
    o.second = 0.0;
    switch (mode)
    {
    case 1u: o.second = 1.0; return o;
    case 2u: o.second = 2.0; break;
    default: break;
    }
    if (o.first.a < 0.5)
    {
        return o;
    }
    o.first *= 2.0;
    return o;
}

// The loop itself is left early: no rewrite can help.
float4 PSLoop(Input input) : SV_Target0
{
    float4 sum = 0.0;
    for (uint i = 0u; i < count; ++i)
    {
        if (i == mode)
        {
            break;
        }
        sum += color.Sample(linearClamp, input.uv * float(i));
    }
    return sum;
}

// The same loop with an explicit level is fine, and so is a loop that nothing leaves.
float4 PSLoopLevel(Input input) : SV_Target0
{
    float4 sum = 0.0;
    for (uint i = 0u; i < count; ++i)
    {
        if (i == mode)
        {
            break;
        }
        sum += color.SampleLevel(linearClamp, input.uv * float(i), 0.0);
    }
    for (uint j = 0u; j < count; ++j)
    {
        sum += color.Sample(linearClamp, input.uv * float(j));
    }
    return sum;
}

// The early returns of a helper that runs before main (a global initialiser), then one of main: two loops, main's is the second.
float4 shade(uint m)
{
    if (m == 1u)
    {
        return color.SampleLevel(linearClamp, 0.5, 1.0);
    }
    if (m == 2u)
    {
        return color.SampleLevel(linearClamp, 0.25, 2.0);
    }
    return 3.0;
}
static const float4 tint = shade(mode);
float4 PSHelperThenReturn(Input input) : SV_Target0
{
    float4 c = tint * color.Sample(linearClamp, input.uv);
    if (count == 3u)
    {
        return c;
    }
    c *= color.Sample(linearClamp, input.uv * 2.0);
    return c;
}
