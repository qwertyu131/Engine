// pow with a base that can be negative (plan F13 Task 8, test_targets.cpp), as material_info.hlsli has it for ior 0.
cbuffer Values : register(b0, space0)
{
    float base;
};

float4 PSMain() : SV_Target0
{
    return pow(base, 2.0).xxxx;
}
