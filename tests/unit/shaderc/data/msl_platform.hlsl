// What SPIRV-Cross writes differently for macOS and iOS (plan F13 Task 4b, test_targets.cpp).
RWByteAddressBuffer result : register(u0, space0);

float4 VSMain([[vk::builtin("BaseInstance")]] uint base : BASE) : SV_Position
{
    return float4(base, 0.0, 0.0, 1.0);
}

[numthreads(4, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    result.Store(id.x * 4, WaveReadLaneFirst(id.x));
}
