// Colour helpers of the post passes (plan F8).
#ifndef POST_COLOR_HLSLI
#define POST_COLOR_HLSLI

// NaN -> 0, infinite -> the largest half float. By the bits: compilers remove isnan() and x != x.
float finite(float v)
{
    const uint magnitude = asuint(v) & 0x7fffffffu;
    return magnitude > 0x7f800000u ? 0.0 : clamp(v, -65504.0, 65504.0);
}

float4 finite4(float4 c)
{
    return float4(finite(c.r), finite(c.g), finite(c.b), finite(c.a));
}

float luma(float3 c)
{
    return dot(c, float3(0.2126, 0.7152, 0.0722));
}

// c / (1 + luma) and back: one very bright texel does not decide an average. A negative luma counts as 0.
float3 compress(float3 c)
{
    return c / (1.0 + max(luma(c), 0.0));
}

float3 expand(float3 c)
{
    return c / max(1.0 - max(luma(c), 0.0), 1.0 / 65505.0);
}

#endif // POST_COLOR_HLSLI
