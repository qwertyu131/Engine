// Render size -> output size of the HDR path (plan F8 Task 3, r.ScreenPercentage). Above 100 % a box filter (the average of
// the render texels under an output pixel, weighted by area), below it bilinear or Catmull-Rom (r.Upscale.Filter).
// Every filter works on c / (1 + max(c)) and undoes that at the end: one very bright texel would otherwise decide the
// whole footprint. A constant colour stays constant. Catmull-Rom is clamped to the four nearest texels (no ringing).
#include "fullscreen.hlsli"

cbuffer Upscale : register(b0, space0)
{
    uint4 upscaleSizes; // render width, height, output width, height
    uint4 upscaleMode;  // x: 0 = bilinear, 1 = Catmull-Rom, 2 = box, 3 = copy (equal sizes)
};
Texture2D<float4> sceneColor : register(t1, space0);

float4 texel(int2 p)
{
    float4 c = sceneColor.Load(int3(clamp(p, int2(0, 0), int2(upscaleSizes.xy) - 1), 0));
    c.rgb = clamp(c.rgb, -65504.0, 65504.0);
    return float4(c.rgb / (1.0 + max(max(c.r, c.g), max(c.b, 0.0))), c.a);
}

float4 undo(float4 c)
{
    return float4(c.rgb / max(1.0 - max(max(c.r, c.g), max(c.b, 0.0)), 1.0 / 65505.0), c.a);
}

float4 catmullRomWeights(float t)
{
    const float t2 = t * t, t3 = t2 * t;
    return 0.5 * float4(-t3 + 2.0 * t2 - t, 3.0 * t3 - 5.0 * t2 + 2.0, -3.0 * t3 + 4.0 * t2 + t, t3 - t2);
}

float4 box(float2 pixel, float2 scale)
{
    const float2 from = pixel * scale, to = from + scale;
    const int2 first = int2(floor(from));
    float4 sum = 0.0;
    float area = 0.0;
    for (int y = 0; y < 3; ++y) // scale <= 2: at most three texels per axis
    {
        for (int x = 0; x < 3; ++x)
        {
            const float2 lo = float2(first + int2(x, y));
            const float2 covered = max(min(to, lo + 1.0) - max(from, lo), 0.0);
            const float w = covered.x * covered.y;
            sum += texel(first + int2(x, y)) * w;
            area += w;
        }
    }
    return sum / area;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    if (upscaleMode.x == 3u)
    {
        return sceneColor.Load(int3(int2(input.position.xy), 0));
    }
    const float2 scale = float2(upscaleSizes.xy) / float2(upscaleSizes.zw);
    if (upscaleMode.x == 2u)
    {
        return undo(box(floor(input.position.xy), scale));
    }
    const float2 p = input.position.xy * scale - 0.5;
    const int2 base = int2(floor(p));
    const float2 t = p - floor(p);
    const float4 a = texel(base), b = texel(base + int2(1, 0)), c = texel(base + int2(0, 1)), d = texel(base + int2(1, 1));
    if (upscaleMode.x == 0u)
    {
        return undo(lerp(lerp(a, b, t.x), lerp(c, d, t.x), t.y));
    }
    const float4 wx = catmullRomWeights(t.x), wy = catmullRomWeights(t.y);
    float4 sum = 0.0;
    for (int y = 0; y < 4; ++y)
    {
        for (int x = 0; x < 4; ++x)
        {
            sum += texel(base + int2(x - 1, y - 1)) * (wx[x] * wy[y]);
        }
    }
    return undo(clamp(sum, min(min(a, b), min(c, d)), max(max(a, b), max(c, d))));
}
