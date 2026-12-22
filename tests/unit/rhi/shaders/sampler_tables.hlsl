// Sampler-table test shader (plan F7 Task 3, tests/unit/rhi/test_d3d12.cpp): one texture read through 12 samplers, as
// many as the largest pbr material group has. u = 1.375 on a 4 x 1 texture is texel 1 with repeat, 3 with clamp and 2
// with mirrored repeat. Red = the smallest, green = the largest value the 12 samplers read.
Texture2D<float4> values : register(t0, space2);
SamplerState sampler0 : register(s1, space2);
SamplerState sampler1 : register(s2, space2);
SamplerState sampler2 : register(s3, space2);
SamplerState sampler3 : register(s4, space2);
SamplerState sampler4 : register(s5, space2);
SamplerState sampler5 : register(s6, space2);
SamplerState sampler6 : register(s7, space2);
SamplerState sampler7 : register(s8, space2);
SamplerState sampler8 : register(s9, space2);
SamplerState sampler9 : register(s10, space2);
SamplerState sampler10 : register(s11, space2);
SamplerState sampler11 : register(s12, space2);

struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(uint id : SV_VertexID)
{
    VSOutput o;
    o.position = float4(float2((id << 1) & 2, id & 2) * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

float read(SamplerState s)
{
    return values.SampleLevel(s, float2(1.375, 0.5), 0.0).x;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    const float4 a = float4(read(sampler0), read(sampler1), read(sampler2), read(sampler3));
    const float4 b = float4(read(sampler4), read(sampler5), read(sampler6), read(sampler7));
    const float4 c = float4(read(sampler8), read(sampler9), read(sampler10), read(sampler11));
    const float4 lo = min(a, min(b, c)), hi = max(a, max(b, c));
    return float4(min(min(lo.x, lo.y), min(lo.z, lo.w)), max(max(hi.x, hi.y), max(hi.z, hi.w)), 0.0, 1.0);
}
