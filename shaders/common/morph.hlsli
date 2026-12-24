// Morph targets (FG_MORPH), as Sample-Viewer getTargetPosition / Normal / Tangent (plan F1 Task 4).
// T0: <= 8 active targets, position deltas only, as vertex attributes; weights in Object.morphWeights.
// T1/T2: any number of targets (Object.morphInfo.x), deltas in a StructuredBuffer, weights in a StructuredBuffer.
// Plan F4 Task 4: morphDeltas[(t * vertexCount + v) * stride + k], stride = Object.morphInfo.z:
//   stride 3: k = 0 position, 1 normal, 2 tangent;
//   stride 5: also k = 3 (TEXCOORD_0.xy, TEXCOORD_1.xy) and k = 4 COLOR_0 (Sample-Viewer getTargetTexCoord0 / 1,
//             getTargetColor0).
// T0 morphs positions only; other deltas take the CPU path (engine/renderer/Deform.h).
#ifndef MORPH_HLSLI
#define MORPH_HLSLI

#include "vertex.hlsli"

struct MorphDelta
{
    float3 position;
    float3 normal;
    float3 tangent;
    float2 uv0;
    float2 uv1;
    float4 color;
};

MorphDelta morphDelta(VSInput input)
{
    MorphDelta d;
    d.position = float3(0.0, 0.0, 0.0);
    d.normal = float3(0.0, 0.0, 0.0);
    d.tangent = float3(0.0, 0.0, 0.0);
    d.uv0 = float2(0.0, 0.0);
    d.uv1 = float2(0.0, 0.0);
    d.color = float4(0.0, 0.0, 0.0, 0.0);
#if FG_MORPH && TIER == 0
    d.position = morphWeights[0].x * input.morphPosition0 + morphWeights[0].y * input.morphPosition1 +
                 morphWeights[0].z * input.morphPosition2 + morphWeights[0].w * input.morphPosition3 +
                 morphWeights[1].x * input.morphPosition4 + morphWeights[1].y * input.morphPosition5 +
                 morphWeights[1].z * input.morphPosition6 + morphWeights[1].w * input.morphPosition7;
#elif FG_MORPH
    const uint stride = morphInfo.z;
    for (uint t = 0u; t < morphInfo.x; ++t)
    {
        const uint base = (t * morphInfo.y + input.vertexId) * stride;
        const float w = morphTargetWeights[t];
        d.position += w * morphDeltas[base].xyz;
        d.normal += w * morphDeltas[base + 1u].xyz;
        d.tangent += w * morphDeltas[base + 2u].xyz;
        if (stride >= 5u)
        {
            const float4 uv = morphDeltas[base + 3u];
            d.uv0 += w * uv.xy;
            d.uv1 += w * uv.zw;
            d.color += w * morphDeltas[base + 4u];
        }
    }
#endif
    return d;
}

// COLOR_0 of a morphed vertex: clamped to [0, 1] after the deltas (glTF 2.0, 3.7.2.2; primitive.vert v_Color).
float4 morphColor(float4 color, MorphDelta d)
{
#if FG_MORPH
    return saturate(color + d.color);
#else
    return color;
#endif
}

#endif // MORPH_HLSLI
