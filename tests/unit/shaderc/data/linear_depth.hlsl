// shaderc test fixture (plan F10 Task 4): `depth` has one channel, so WebGPU binds it as unfilterable; `linearClamp` also
// reads `color`, so it is a filtering sampler. WebGPU refuses that pair.
Texture2D<float> depth : register(t0, space0);
Texture2D<float4> color : register(t1, space0);
SamplerState linearClamp : register(s2, space0);

float4 PSMain(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target0
{
    return color.Sample(linearClamp, uv) * depth.Sample(linearClamp, uv);
}
