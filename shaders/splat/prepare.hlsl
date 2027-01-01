// KHR_gaussian_splatting, GPU path (plan F6b Task 4): the sort key and the SplatView of every element of the frame. The same
// maths as engine/renderer/SplatMath.cpp (splatKey, splatView); the keys are equal bit for bit, which `precise` keeps
// through DXC -> SPIRV-Cross -> FXC (tests/unit/renderer/test_splat_sort.cpp).
//
// The elements of a frame are the visible instances' splats, instance after instance. An instance row (SplatInstanceRow,
// engine/renderer/Splats.cpp) covers the elements [first, first + count); a binary search finds the element's row.
#define EXACT_COUNT frameCounts.x
#include "../common/exact.hlsli"

cbuffer PrepareParams : register(b0, space3)
{
    float4 viewRows[3];
    float4 projX;         // clip x = projX.x * x + projX.y * z + projX.z; w: 1 = orthographic
    float4 projY;         // clip y = projY.x * y + projY.y * z + projY.z; w: the near plane distance
    float4 projZ;         // clip z = projZ.x * z + projZ.y; zw: the viewport in pixels
    float4 cameraPosition; // xyz
    float4 keyCamera;     // xyz: splatKeyFrame
    uint4 frameCounts;    // x = elements, y = instance rows, z = highest SH degree to evaluate
};
StructuredBuffer<uint> splatRefs : register(t1, space3);      // the budgeted splats of every instance, cloud-relative
StructuredBuffer<uint4> splatInstances : register(t2, space3); // SPLAT_INSTANCE_STRIDE rows each
StructuredBuffer<float4> splatGeometry : register(t3, space3); // 4 per splat: position + opacity; covariance; SH degree 0
StructuredBuffer<uint> splatSh : register(t4, space3);        // SH degrees 1 to 3: packed halves
RWStructuredBuffer<uint> splatKeys : register(u5, space3);
RWStructuredBuffer<uint> splatOrder : register(u6, space3);
RWStructuredBuffer<float4> splatViews : register(u7, space3); // 3 per element: SplatView

static const uint SPLAT_INSTANCE_STRIDE = 14u;
static const float SPLAT_LOW_PASS = 0.3;
static const uint SPLAT_NO_KEY = 0xFFFFFFFFu;

float4 instanceRow(uint instance, uint row)
{
    return asfloat(splatInstances[instance * SPLAT_INSTANCE_STRIDE + row]);
}

float keyAxis(float4 row, float3 p, float camera)
{
    PRECISE float a = EXACT(row.x * p.x);
    PRECISE float b = EXACT(row.y * p.y);
    PRECISE float c = EXACT(row.z * p.z);
    PRECISE float ab = EXACT(a + b);
    PRECISE float abc = EXACT(ab + c);
    PRECISE float w = EXACT(abc + row.w);
    PRECISE float d = EXACT(w - camera);
    return d;
}

uint splatKey(uint instance, float3 p)
{
    PRECISE float dx = keyAxis(instanceRow(instance, 0u), p, keyCamera.x);
    PRECISE float dy = keyAxis(instanceRow(instance, 1u), p, keyCamera.y);
    PRECISE float dz = keyAxis(instanceRow(instance, 2u), p, keyCamera.z);
    PRECISE float xx = EXACT(dx * dx);
    PRECISE float yy = EXACT(dy * dy);
    PRECISE float zz = EXACT(dz * dz);
    PRECISE float xy = EXACT(xx + yy);
    PRECISE float d2 = xy + zz;
    const uint bits = asuint(d2);
    if ((bits & 0x7F800000u) == 0x7F800000u) // not finite
    {
        return SPLAT_NO_KEY;
    }
    return 0x7FFFFFFFu - (bits < 0x00800000u ? 0u : bits); // below the smallest normal float: 0
}

float shHalf(uint first, uint i)
{
    const uint v = splatSh[first + (i >> 1u)];
    return f16tof32((i & 1u) != 0u ? v >> 16u : v & 0xFFFFu);
}

float3 shCoefficient(uint first, uint i)
{
    return float3(shHalf(first, i * 3u), shHalf(first, i * 3u + 1u), shHalf(first, i * 3u + 2u));
}

float3 shColor(float3 sh0, uint first, uint degree, float3 d)
{
    const float x = d.x, y = d.y, z = d.z;
    float3 c = 0.5 + 0.2820947917738781 * sh0;
    if (degree >= 1u)
    {
        c += -0.4886025119029199 * y * shCoefficient(first, 0u);
        c += 0.4886025119029199 * z * shCoefficient(first, 1u);
        c += -0.4886025119029199 * x * shCoefficient(first, 2u);
    }
    if (degree >= 2u)
    {
        c += 1.092548430592079 * (x * y) * shCoefficient(first, 3u);
        c += -1.092548430592079 * (y * z) * shCoefficient(first, 4u);
        c += 0.3153915652525200 * (2.0 * z * z - x * x - y * y) * shCoefficient(first, 5u);
        c += -1.092548430592079 * (x * z) * shCoefficient(first, 6u);
        c += 0.5462742152960395 * (x * x - y * y) * shCoefficient(first, 7u);
    }
    if (degree >= 3u)
    {
        c += -0.5900435899266435 * (y * (3.0 * x * x - y * y)) * shCoefficient(first, 8u);
        c += 2.890611442640554 * (x * y * z) * shCoefficient(first, 9u);
        c += -0.4570457994644657 * (y * (4.0 * z * z - x * x - y * y)) * shCoefficient(first, 10u);
        c += 0.3731763325901154 * (z * (2.0 * z * z - 3.0 * x * x - 3.0 * y * y)) * shCoefficient(first, 11u);
        c += -0.4570457994644657 * (x * (4.0 * z * z - x * x - y * y)) * shCoefficient(first, 12u);
        c += 1.445305721320277 * (z * (x * x - y * y)) * shCoefficient(first, 13u);
        c += -0.5900435899266435 * (x * (x * x - 3.0 * y * y)) * shCoefficient(first, 14u);
    }
    return c;
}

bool4 isFinite4(float4 v)
{
    return (asuint(v) & 0x7F800000u) != 0x7F800000u;
}

[numthreads(256, 1, 1)]
void CSPrepare(uint3 id : SV_DispatchThreadID)
{
    const uint element = id.x;
    if (element >= frameCounts.x)
    {
        return;
    }
    // The last instance row whose first element is not after this one.
    uint instance = 0u;
    uint end = frameCounts.y;
    for (uint step = 0u; step < 32u && end - instance > 1u; ++step)
    {
        const uint middle = (instance + end) >> 1u;
        if (splatInstances[middle * SPLAT_INSTANCE_STRIDE + 12u].x <= element)
        {
            instance = middle;
        }
        else
        {
            end = middle;
        }
    }
    const uint4 range = splatInstances[instance * SPLAT_INSTANCE_STRIDE + 12u]; // first element, first ref, first splat, first SH uint
    const uint4 cloud = splatInstances[instance * SPLAT_INSTANCE_STRIDE + 13u]; // SH uints per splat, SH degree, drawable
    const uint splat = splatRefs[range.y + (element - range.x)];
    const uint g = (range.z + splat) * 4u;
    const float4 g0 = splatGeometry[g];      // position, opacity
    const float4 g1 = splatGeometry[g + 1u]; // covariance xx, xy, xz, yy
    const float4 g2 = splatGeometry[g + 2u]; // covariance yz, zz; SH degree 0 r, g
    const float4 g3 = splatGeometry[g + 3u]; // SH degree 0 b
    splatKeys[element] = splatKey(instance, g0.xyz);
    splatOrder[element] = element;

    const float4 local = float4(g0.xyz, 1.0);
    const float4 position = float4(dot(instanceRow(instance, 3u), local), dot(instanceRow(instance, 4u), local),
                                   dot(instanceRow(instance, 5u), local), 1.0);
    const float3 v = float3(dot(viewRows[0], position), dot(viewRows[1], position), dot(viewRows[2], position));
    const bool orthographic = projX.w != 0.0;
    const float w = orthographic ? 1.0 : -v.z;
    const float4 center = float4((projX.x * v.x + projX.y * v.z + projX.z) / w, (projY.x * v.y + projY.y * v.z + projY.z) / w,
                                 (projZ.x * v.z + projZ.y) / w, 0.0);
    // T = J * W (2 x 3), pixels, y up.
    const float2 viewport = projZ.zw;
    const float fx = projX.x * viewport.x * 0.5 / w;
    const float fy = projY.x * viewport.y * 0.5 / w;
    const float jx = orthographic ? 0.0 : fx * (v.x / w);
    const float jy = orthographic ? 0.0 : fy * (v.y / w);
    const float3 vw2 = instanceRow(instance, 8u).xyz;
    const float3 tx = fx * instanceRow(instance, 6u).xyz + jx * vw2;
    const float3 ty = fy * instanceRow(instance, 7u).xyz + jy * vw2;
    const float3 s0 = float3(g1.x, g1.y, g1.z);
    const float3 s1 = float3(g1.y, g1.w, g2.x);
    const float3 s2 = float3(g1.z, g2.x, g2.y);
    const float3 sx = float3(dot(s0, tx), dot(s1, tx), dot(s2, tx));
    const float3 sy = float3(dot(s0, ty), dot(s1, ty), dot(s2, ty));
    const float xx = dot(tx, sx) + SPLAT_LOW_PASS;
    const float xy = dot(ty, sx);
    const float yy = dot(ty, sy) + SPLAT_LOW_PASS;
    // Eigenvectors of Sigma', scaled so that the squares of a huge splat do not overflow.
    const float halfDifference = (xx - yy) * 0.5;
    const float largest = max(abs(halfDifference), abs(xy));
    const float hs = largest > 0.0 ? halfDifference / largest : 0.0;
    const float os = largest > 0.0 ? xy / largest : 0.0;
    const float rs = sqrt(hs * hs + os * os);
    const float radius = largest * rs;
    const float mid = (xx + yy) * 0.5;
    float2 u = hs >= 0.0 ? float2(hs + rs, os) : float2(os, rs - hs);
    const float uLength = sqrt(u.x * u.x + u.y * u.y);
    u = uLength > 0.0 ? u / uLength : float2(1.0, 0.0);
    const float major = sqrt(mid + radius);
    const float minor = sqrt(max(mid - radius, SPLAT_LOW_PASS)); // never below the low-pass
    const float2 toNdc = 2.0 / viewport;
    const float4 axes = float4(u * major * toNdc, float2(-u.y, u.x) * minor * toNdc);
    // SH: the direction from the camera to the splat, in the splat's frame.
    const float3 away = orthographic ? -viewRows[2].xyz : normalize(position.xyz - cameraPosition.xyz);
    const float3 direction = normalize(float3(dot(instanceRow(instance, 9u).xyz, away), dot(instanceRow(instance, 10u).xyz, away),
                                              dot(instanceRow(instance, 11u).xyz, away)));
    const float3 rgb = shColor(float3(g2.z, g2.w, g3.x), range.w + splat * cloud.x, min(cloud.y, frameCounts.z), direction);
    const bool shown = cloud.z != 0u && g0.w > 0.0 && -v.z >= projY.w && all(isFinite4(center)) && all(isFinite4(axes)) &&
                       all(isFinite4(float4(rgb, 0.0)));
    const uint o = element * 3u;
    splatViews[o] = shown ? float4(center.xyz, g0.w) : float4(0.0, 0.0, 0.0, 0.0);
    splatViews[o + 1u] = shown ? axes : float4(0.0, 0.0, 0.0, 0.0);
    splatViews[o + 2u] = shown ? float4(clamp(rgb, 0.0, 65504.0), 0.0) : float4(0.0, 0.0, 0.0, 0.0);
}
