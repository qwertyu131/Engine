// glTF vertex input and the VS -> FS interface of the PBR shader (plan F1 Task 4).
// One shared VSOutput struct for both stages: GLSL ES 3.00 links varyings by name and shaderc names
// them from their locations, so both stages must declare the same list in the same order.
//
// Vertex attributes (glTF -> HLSL semantic). The renderer supplies missing optional attributes
// (COLOR_0 = white, TEXCOORD_1 = 0, TANGENT = MikkTSpace-generated in F3).
//   POSITION, NORMAL, TANGENT (w = bitangent sign), TEXCOORD_0, TEXCOORD_1, COLOR_0
//   FG_SKIN:            JOINTS_0 -> BLENDINDICES0, WEIGHTS_0 -> BLENDWEIGHT0; plan F4 Task 4: JOINTS_1 ->
//                       BLENDINDICES1, WEIGHTS_1 -> BLENDWEIGHT1 (8 influences) except at TIER 0 with FG_MORPH
//                       (SKIN_EIGHT_INFLUENCES below)
//   FG_MORPH, TIER = 0: position deltas of the <= 8 active targets -> MORPH_POSITION0..7
// Attribute counts at T0: SKIN1 MORPH0 = 6 + 4 = 10; SKIN1 MORPH1 = 6 + 2 + 8 = 16 (4 influences) = the GLES 3.0 /
// WebGL2 / D3D10 minimum.
#ifndef VERTEX_HLSLI
#define VERTEX_HLSLI

#include "bindings.hlsli"

// Plan F4 Task 4: JOINTS_1 / WEIGHTS_1 are vertex inputs unless T0 already spends its 16 attributes on morph targets.
#if FG_SKIN && !(TIER == 0 && FG_MORPH)
#define SKIN_EIGHT_INFLUENCES 1
#else
#define SKIN_EIGHT_INFLUENCES 0
#endif

struct VSInput
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float4 tangent : TANGENT;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float4 color : COLOR0;
#if FG_SKIN
    uint4 joints : BLENDINDICES0;
    float4 weights : BLENDWEIGHT0;
#endif
#if SKIN_EIGHT_INFLUENCES
    uint4 joints1 : BLENDINDICES1;
    float4 weights1 : BLENDWEIGHT1;
#endif
#if FG_MORPH && TIER == 0
    float3 morphPosition0 : MORPH_POSITION0;
    float3 morphPosition1 : MORPH_POSITION1;
    float3 morphPosition2 : MORPH_POSITION2;
    float3 morphPosition3 : MORPH_POSITION3;
    float3 morphPosition4 : MORPH_POSITION4;
    float3 morphPosition5 : MORPH_POSITION5;
    float3 morphPosition6 : MORPH_POSITION6;
    float3 morphPosition7 : MORPH_POSITION7;
#endif
#if FG_MORPH && TIER >= 1
    uint vertexId : SV_VertexID;
#endif
#if FG_INSTANCED
    uint instanceId : SV_InstanceID;
#endif
};

struct VSOutput
{
    float4 position : SV_Position;
    float3 worldPosition : WORLD_POSITION; // Sample-Viewer v_Position
    float3 tangentW : TANGENT;             // v_TBN[0]
    float3 bitangentW : BINORMAL;          // v_TBN[1]
    float3 normalW : NORMAL;               // v_TBN[2]
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float4 color : COLOR0;
    // Object.morphInfo.w passed on by the vertex stage (bit 0 unlit points / lines, bit 1 no normal texture, bit 2 face
    // normal from derivatives: skinned / morphed without NORMAL), so the
    // pixel stage reads no space-3 cbuffer and the space-3 layout stays the same in every permutation.
    nointerpolation uint drawFlags : DRAWFLAGS;
};

#endif // VERTEX_HLSLI
