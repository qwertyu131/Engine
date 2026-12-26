// Ambient occlusion at half size (plan F8 Task 10): eight depth samples on a spiral around the pixel, turned by its place in
// a 4 x 4 pattern, so the 4 x 4 average of ssao_blur.hlsl has 128 of them. What a sample hides is measured against the
// surface at the pixel (McGuire et al., "The Alchemy Screen-Space Ambient Obscurance Algorithm"): a point in the plane of the
// surface hides nothing, however flat the view is. Output: x = 1 open .. 0, y = distance along the view (0 = the sky).
#include "fullscreen.hlsli"
#include "ssao.hlsli"

static const float kStrength = 3.5;   // a right angle, seen at its edge, comes out near 0.5
static const float kMaxPixels = 256.0; // of the radius on screen

// The view space step from `centre` to its neighbour on the side where the depth changes less; 0 without one.
float3 edge(int2 pixel, float3 centre, int2 step)
{
    float3 best = float3(0.0, 0.0, 0.0);
    float least = 1e30;
    for (int side = -1; side <= 1; side += 2)
    {
        const int2 at = pixel + side * step;
        if (at.x >= 0 && at.y >= 0 && at.x < int(ssaoSize.x) && at.y < int(ssaoSize.y))
        {
            const float depth = sceneDepth.Load(int3(at, 0));
            const float3 to = float(side) * (viewPosition(at, depth) - centre);
            if (depth < 1.0 && abs(to.z) < least)
            {
                least = abs(to.z);
                best = to;
            }
        }
    }
    return best;
}

float2 PSMain(VSOutput input) : SV_Target0
{
    const int2 cell2 = int2(input.position.xy);
    const int2 size = int2(ssaoSize.xy);
    const int2 pixel = min(cell2 * 2, size - 1);
    const float depth = sceneDepth.Load(int3(pixel, 0));
    if (depth >= 1.0)
    {
        return float2(1.0, 0.0);
    }
    const float3 centre = viewPosition(pixel, depth);
    const float away = min(-centre.z, 65504.0);
    const float radius = ssaoParams.x;
    const float2 pixels = min(abs(ssaoProject.xy) * float2(size) * (0.5 * radius / abs(clipW(centre.z))), kMaxPixels);
    float3 n = cross(edge(pixel, centre, int2(1, 0)), edge(pixel, centre, int2(0, 1)));
    const float l = length(n);
    if (max(pixels.x, pixels.y) < 1.0 || !(l > 0.0))
    {
        return float2(1.0, away);
    }
    n /= l;
    const float3 toViewer = ssaoDepth.z != 0.0 ? -centre : float3(0.0, 0.0, 1.0);
    n = dot(n, toViewer) < 0.0 ? -n : n;
    // One step of the depth buffer, in view space.
    const float slope = depth * ssaoDepth.z - ssaoDepth.x;
    const float error = 2.4e-7 * abs((ssaoDepth.w * ssaoDepth.x - ssaoDepth.z * ssaoDepth.y) / (slope * slope));

    const uint2 cell = uint2(cell2) & 3u;
    const uint bits = cell.x ^ cell.y;
    const uint turn = ((bits & 1u) << 3) | ((cell.y & 1u) << 2) | (bits & 2u) | (cell.y >> 1); // 0 .. 15, neighbours far apart
    float hidden = 0.0;
    for (int i = 0; i < 8; ++i)
    {
        const float reach = (float(i) + (float(turn) + 0.5) / 16.0) / 8.0;
        const float angle = 2.39996323 * float(i) + 0.392699082 * float(turn);
        const int2 at = pixel + int2(round(float2(cos(angle), sin(angle)) * pixels * reach));
        if (at.x < 0 || at.y < 0 || at.x >= size.x || at.y >= size.y || all(at == pixel))
        {
            continue;
        }
        const float sampleDepth = sceneDepth.Load(int3(at, 0));
        if (sampleDepth >= 1.0)
        {
            continue;
        }
        const float3 to = viewPosition(at, sampleDepth) - centre;
        const float square = dot(to, to);
        const float within = saturate(1.0 - square / (radius * radius));
        const float above = (dot(to, n) - error) / sqrt(max(square, 1e-20));
        hidden += within * saturate((above - 0.05) / 0.95);
    }
    return float2(saturate(1.0 - ssaoParams.y * kStrength * hidden / 8.0), away);
}
