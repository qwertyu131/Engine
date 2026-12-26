// Fast approximate anti-aliasing (plan F8 Task 5), the T0 stand-in for TAA: our own code of the algorithm that T. Lottes
// published as FXAA 3 "quality". On the display-referred image: find an edge by its luma contrast, follow it both ways to
// its ends, and shift the sample across the edge by how near the closer end is. Pixels without contrast keep their value.
#include "fullscreen.hlsli"

cbuffer Fxaa : register(b0, space0)
{
    float4 fxaaSize; // 1 / size, size
    uint4 fxaaFlags; // x = 1: the image is stored encoded (UNORM), 0: reading it gives linear colour (sRGB format)
};
Texture2D<float4> displayColor : register(t1, space0);
SamplerState linearClamp : register(s2, space0);

static const float EDGE_THRESHOLD = 0.125;     // of the local maximum
static const float EDGE_THRESHOLD_MIN = 0.0312; // dark areas
static const float SUBPIXEL = 0.75;
static const int SEARCH_STEPS = 10;
static const float STEPS[10] = { 1.0, 1.0, 1.0, 1.0, 1.5, 2.0, 2.0, 2.0, 4.0, 8.0 };

float perceived(float3 c)
{
    const float l = dot(c, float3(0.299, 0.587, 0.114));
    return fxaaFlags.x != 0u ? l : sqrt(max(l, 0.0));
}

float lumaAt(int2 p)
{
    return perceived(displayColor.Load(int3(clamp(p, int2(0, 0), int2(fxaaSize.zw) - 1), 0)).rgb);
}

float4 PSMain(VSOutput input) : SV_Target0
{
    const int2 p = int2(input.position.xy);
    const float4 color = displayColor.Load(int3(p, 0));
    const float m = perceived(color.rgb);
    const float n = lumaAt(p + int2(0, -1)), s = lumaAt(p + int2(0, 1));
    const float w = lumaAt(p + int2(-1, 0)), e = lumaAt(p + int2(1, 0));
    const float most = max(m, max(max(n, s), max(w, e)));
    const float range = most - min(m, min(min(n, s), min(w, e)));
    if (range < max(EDGE_THRESHOLD_MIN, most * EDGE_THRESHOLD))
    {
        return color;
    }
    const float nw = lumaAt(p + int2(-1, -1)), ne = lumaAt(p + int2(1, -1));
    const float sw = lumaAt(p + int2(-1, 1)), se = lumaAt(p + int2(1, 1));

    // The edge runs along x (horizontal) or y.
    const float alongX = abs(nw + sw - 2.0 * w) + 2.0 * abs(n + s - 2.0 * m) + abs(ne + se - 2.0 * e);
    const float alongY = abs(nw + ne - 2.0 * n) + 2.0 * abs(w + e - 2.0 * m) + abs(sw + se - 2.0 * s);
    const bool horizontal = alongX >= alongY;

    // Its side with the larger step, and the luma in the middle of that step.
    const float before = horizontal ? n : w, after = horizontal ? s : e;
    const bool towardsBefore = abs(before - m) >= abs(after - m);
    const float gradient = 0.25 * max(abs(before - m), abs(after - m));
    const float edge = 0.5 * (m + (towardsBefore ? before : after));
    const float2 texel = fxaaSize.xy;
    const float2 across = (horizontal ? float2(0.0, texel.y) : float2(texel.x, 0.0)) * (towardsBefore ? -1.0 : 1.0);
    const float2 along = horizontal ? float2(texel.x, 0.0) : float2(0.0, texel.y);

    // Both ways along the edge, half a pixel across, until the luma leaves the middle.
    const float2 uv = input.position.xy * texel;
    float2 distances = 0.0, ends = 0.0; // to the ends in pixels; luma there minus the middle
    for (int side = 0; side < 2; ++side)
    {
        const float direction = side == 0 ? -1.0 : 1.0;
        float distance = 0.0, end = 0.0;
        for (int i = 0; i < SEARCH_STEPS; ++i)
        {
            distance += STEPS[i];
            end = perceived(displayColor.SampleLevel(linearClamp, uv + 0.5 * across + along * (direction * distance), 0.0).rgb) - edge;
            if (abs(end) >= gradient)
            {
                break;
            }
        }
        if (side == 0)
        {
            distances.x = distance;
            ends.x = end;
        }
        else
        {
            distances.y = distance;
            ends.y = end;
        }
    }
    const bool first = distances.x < distances.y;
    const float nearEnd = first ? ends.x : ends.y;
    // Shift only when the luma at the nearer end is on the other side of the middle than this pixel.
    const float shift = (nearEnd < 0.0) != (m - edge < 0.0) ? 0.5 - min(distances.x, distances.y) / (distances.x + distances.y) : 0.0;

    // A single pixel or a thin line: by its contrast to the mean of the neighbourhood.
    const float average = (2.0 * (n + s + w + e) + nw + ne + sw + se) / 12.0;
    const float detail = smoothstep(0.0, 1.0, saturate(abs(average - m) / range));
    const float offset = max(shift, detail * detail * SUBPIXEL);
    return displayColor.SampleLevel(linearClamp, uv + across * offset, 0.0);
}
