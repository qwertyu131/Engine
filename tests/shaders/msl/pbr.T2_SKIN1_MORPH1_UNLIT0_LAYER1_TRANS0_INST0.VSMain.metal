#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct type_Frame
{
    float4x4 viewProj;
    float4x4 envRotation;
    float4 cameraPosition;
    float4 iblParams;
    uint4 frameFlags;
    float4 shIrradiance[9];
    uint4 featureFlags;
    float4 clusterScale;
    uint4 clusterDim;
    float4 aoScale;
};

struct type_StructuredBuffer_v4float
{
    float4 _m0[1];
};

struct type_Object
{
    float4x4 world;
    float4x4 normalMatrix;
    uint4 morphInfo;
    float4 morphWeights[2];
};

struct type_StructuredBuffer_mat4v4float
{
    float4x4 _m0[1];
};

struct type_StructuredBuffer_float
{
    float _m0[1];
};

struct VSMain_out
{
    float3 out_var_WORLD_POSITION [[user(locn0)]];
    float3 out_var_TANGENT [[user(locn1)]];
    float3 out_var_BINORMAL [[user(locn2)]];
    float3 out_var_NORMAL [[user(locn3)]];
    float2 out_var_TEXCOORD0 [[user(locn4)]];
    float2 out_var_TEXCOORD1 [[user(locn5)]];
    float4 out_var_COLOR0 [[user(locn6)]];
    uint out_var_DRAWFLAGS [[user(locn7)]];
    float4 gl_Position [[position]];
    float gl_PointSize [[point_size]];
};

struct VSMain_in
{
    float3 in_var_POSITION [[attribute(0)]];
    float3 in_var_NORMAL [[attribute(1)]];
    float4 in_var_TANGENT [[attribute(2)]];
    float2 in_var_TEXCOORD0 [[attribute(3)]];
    float2 in_var_TEXCOORD1 [[attribute(4)]];
    float4 in_var_COLOR0 [[attribute(5)]];
    uint4 in_var_BLENDINDICES0 [[attribute(6)]];
    float4 in_var_BLENDWEIGHT0 [[attribute(7)]];
    uint4 in_var_BLENDINDICES1 [[attribute(8)]];
    float4 in_var_BLENDWEIGHT1 [[attribute(9)]];
};

vertex VSMain_out VSMain(VSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Object& Object [[buffer(1)]], const device type_StructuredBuffer_mat4v4float& jointMatrices [[buffer(2)]], const device type_StructuredBuffer_v4float& morphDeltas [[buffer(3)]], const device type_StructuredBuffer_float& morphTargetWeights [[buffer(4)]], uint gl_VertexIndex [[vertex_id]])
{
    VSMain_out out = {};
    float3 _105;
    float3 _108;
    float3 _110;
    float2 _112;
    float2 _114;
    float4 _116;
    _105 = float3(0.0);
    _108 = float3(0.0);
    _110 = float3(0.0);
    _112 = float2(0.0);
    _114 = float2(0.0);
    _116 = float4(0.0);
    float3 _106;
    float3 _109;
    float3 _111;
    float2 _113;
    float2 _115;
    float4 _117;
    for (uint _118 = 0u; _118 < Object.morphInfo.x; _105 = _106, _108 = _109, _110 = _111, _112 = _113, _114 = _115, _116 = _117, _118++)
    {
        uint _129 = ((_118 * Object.morphInfo.y) + gl_VertexIndex) * Object.morphInfo.z;
        _106 = _105 + (morphDeltas._m0[_129].xyz * morphTargetWeights._m0[_118]);
        _109 = _108 + (morphDeltas._m0[_129 + 1u].xyz * morphTargetWeights._m0[_118]);
        _111 = _110 + (morphDeltas._m0[_129 + 2u].xyz * morphTargetWeights._m0[_118]);
        if (Object.morphInfo.z >= 5u)
        {
            uint _149 = _129 + 3u;
            _113 = _112 + (morphDeltas._m0[_149].xy * morphTargetWeights._m0[_118]);
            _115 = _114 + (morphDeltas._m0[_149].zw * morphTargetWeights._m0[_118]);
            _117 = _116 + (morphDeltas._m0[_129 + 4u] * morphTargetWeights._m0[_118]);
        }
        else
        {
            _113 = _112;
            _115 = _114;
            _117 = _116;
        }
    }
    uint _172 = in.in_var_BLENDINDICES0.x * 2u;
    float4x4 _176 = jointMatrices._m0[_172] * in.in_var_BLENDWEIGHT0.x;
    uint _178 = in.in_var_BLENDINDICES0.y * 2u;
    float4x4 _182 = jointMatrices._m0[_178] * in.in_var_BLENDWEIGHT0.y;
    uint _196 = in.in_var_BLENDINDICES0.z * 2u;
    float4x4 _200 = jointMatrices._m0[_196] * in.in_var_BLENDWEIGHT0.z;
    uint _210 = in.in_var_BLENDINDICES0.w * 2u;
    float4x4 _214 = jointMatrices._m0[_210] * in.in_var_BLENDWEIGHT0.w;
    uint _225 = in.in_var_BLENDINDICES1.x * 2u;
    float4x4 _229 = jointMatrices._m0[_225] * in.in_var_BLENDWEIGHT1.x;
    uint _231 = in.in_var_BLENDINDICES1.y * 2u;
    float4x4 _235 = jointMatrices._m0[_231] * in.in_var_BLENDWEIGHT1.y;
    uint _249 = in.in_var_BLENDINDICES1.z * 2u;
    float4x4 _253 = jointMatrices._m0[_249] * in.in_var_BLENDWEIGHT1.z;
    uint _263 = in.in_var_BLENDINDICES1.w * 2u;
    float4x4 _267 = jointMatrices._m0[_263] * in.in_var_BLENDWEIGHT1.w;
    bool _283 = (dot(in.in_var_BLENDWEIGHT0, float4(1.0)) + dot(in.in_var_BLENDWEIGHT1, float4(1.0))) == 0.0;
    float4x4 _286;
    if (_283)
    {
        _286 = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        _286 = float4x4((((float4(_176[0][0], _176[1][0], _176[2][0], _176[3][0]) + float4(_182[0][0], _182[1][0], _182[2][0], _182[3][0])) + float4(_200[0][0], _200[1][0], _200[2][0], _200[3][0])) + float4(_214[0][0], _214[1][0], _214[2][0], _214[3][0])) + (((float4(_229[0][0], _229[1][0], _229[2][0], _229[3][0]) + float4(_235[0][0], _235[1][0], _235[2][0], _235[3][0])) + float4(_253[0][0], _253[1][0], _253[2][0], _253[3][0])) + float4(_267[0][0], _267[1][0], _267[2][0], _267[3][0])), (((float4(_176[0][1], _176[1][1], _176[2][1], _176[3][1]) + float4(_182[0][1], _182[1][1], _182[2][1], _182[3][1])) + float4(_200[0][1], _200[1][1], _200[2][1], _200[3][1])) + float4(_214[0][1], _214[1][1], _214[2][1], _214[3][1])) + (((float4(_229[0][1], _229[1][1], _229[2][1], _229[3][1]) + float4(_235[0][1], _235[1][1], _235[2][1], _235[3][1])) + float4(_253[0][1], _253[1][1], _253[2][1], _253[3][1])) + float4(_267[0][1], _267[1][1], _267[2][1], _267[3][1])), (((float4(_176[0][2], _176[1][2], _176[2][2], _176[3][2]) + float4(_182[0][2], _182[1][2], _182[2][2], _182[3][2])) + float4(_200[0][2], _200[1][2], _200[2][2], _200[3][2])) + float4(_214[0][2], _214[1][2], _214[2][2], _214[3][2])) + (((float4(_229[0][2], _229[1][2], _229[2][2], _229[3][2]) + float4(_235[0][2], _235[1][2], _235[2][2], _235[3][2])) + float4(_253[0][2], _253[1][2], _253[2][2], _253[3][2])) + float4(_267[0][2], _267[1][2], _267[2][2], _267[3][2])), (((float4(_176[0][3], _176[1][3], _176[2][3], _176[3][3]) + float4(_182[0][3], _182[1][3], _182[2][3], _182[3][3])) + float4(_200[0][3], _200[1][3], _200[2][3], _200[3][3])) + float4(_214[0][3], _214[1][3], _214[2][3], _214[3][3])) + (((float4(_229[0][3], _229[1][3], _229[2][3], _229[3][3]) + float4(_235[0][3], _235[1][3], _235[2][3], _235[3][3])) + float4(_253[0][3], _253[1][3], _253[2][3], _253[3][3])) + float4(_267[0][3], _267[1][3], _267[2][3], _267[3][3])));
    }
    float4x4 _290 = jointMatrices._m0[_172 + 1u] * in.in_var_BLENDWEIGHT0.x;
    float4x4 _294 = jointMatrices._m0[_178 + 1u] * in.in_var_BLENDWEIGHT0.y;
    float4x4 _310 = jointMatrices._m0[_196 + 1u] * in.in_var_BLENDWEIGHT0.z;
    float4x4 _322 = jointMatrices._m0[_210 + 1u] * in.in_var_BLENDWEIGHT0.w;
    float4x4 _334 = jointMatrices._m0[_225 + 1u] * in.in_var_BLENDWEIGHT1.x;
    float4x4 _338 = jointMatrices._m0[_231 + 1u] * in.in_var_BLENDWEIGHT1.y;
    float4x4 _354 = jointMatrices._m0[_249 + 1u] * in.in_var_BLENDWEIGHT1.z;
    float4x4 _366 = jointMatrices._m0[_263 + 1u] * in.in_var_BLENDWEIGHT1.w;
    float4x4 _382;
    if (_283)
    {
        _382 = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        _382 = float4x4((((float4(_290[0][0], _290[1][0], _290[2][0], _290[3][0]) + float4(_294[0][0], _294[1][0], _294[2][0], _294[3][0])) + float4(_310[0][0], _310[1][0], _310[2][0], _310[3][0])) + float4(_322[0][0], _322[1][0], _322[2][0], _322[3][0])) + (((float4(_334[0][0], _334[1][0], _334[2][0], _334[3][0]) + float4(_338[0][0], _338[1][0], _338[2][0], _338[3][0])) + float4(_354[0][0], _354[1][0], _354[2][0], _354[3][0])) + float4(_366[0][0], _366[1][0], _366[2][0], _366[3][0])), (((float4(_290[0][1], _290[1][1], _290[2][1], _290[3][1]) + float4(_294[0][1], _294[1][1], _294[2][1], _294[3][1])) + float4(_310[0][1], _310[1][1], _310[2][1], _310[3][1])) + float4(_322[0][1], _322[1][1], _322[2][1], _322[3][1])) + (((float4(_334[0][1], _334[1][1], _334[2][1], _334[3][1]) + float4(_338[0][1], _338[1][1], _338[2][1], _338[3][1])) + float4(_354[0][1], _354[1][1], _354[2][1], _354[3][1])) + float4(_366[0][1], _366[1][1], _366[2][1], _366[3][1])), (((float4(_290[0][2], _290[1][2], _290[2][2], _290[3][2]) + float4(_294[0][2], _294[1][2], _294[2][2], _294[3][2])) + float4(_310[0][2], _310[1][2], _310[2][2], _310[3][2])) + float4(_322[0][2], _322[1][2], _322[2][2], _322[3][2])) + (((float4(_334[0][2], _334[1][2], _334[2][2], _334[3][2]) + float4(_338[0][2], _338[1][2], _338[2][2], _338[3][2])) + float4(_354[0][2], _354[1][2], _354[2][2], _354[3][2])) + float4(_366[0][2], _366[1][2], _366[2][2], _366[3][2])), (((float4(_290[0][3], _290[1][3], _290[2][3], _290[3][3]) + float4(_294[0][3], _294[1][3], _294[2][3], _294[3][3])) + float4(_310[0][3], _310[1][3], _310[2][3], _310[3][3])) + float4(_322[0][3], _322[1][3], _322[2][3], _322[3][3])) + (((float4(_334[0][3], _334[1][3], _334[2][3], _334[3][3]) + float4(_338[0][3], _338[1][3], _338[2][3], _338[3][3])) + float4(_354[0][3], _354[1][3], _354[2][3], _354[3][3])) + float4(_366[0][3], _366[1][3], _366[2][3], _366[3][3])));
    }
    float4 _404 = Object.world * (float4(in.in_var_POSITION + _105, 1.0) * _286);
    float3 _420 = fast::normalize((Object.normalMatrix * float4(fast::normalize((in.in_var_NORMAL + _108) * float3x3(_382[0].xyz, _382[1].xyz, _382[2].xyz)), 0.0)).xyz);
    float3 _427 = fast::normalize((Object.world * float4(fast::normalize((in.in_var_TANGENT.xyz + _110) * float3x3(_286[0].xyz, _286[1].xyz, _286[2].xyz)), 0.0)).xyz);
    out.gl_Position = Frame.viewProj * _404;
    out.out_var_WORLD_POSITION = _404.xyz / float3(_404.w);
    out.out_var_TANGENT = _427;
    out.out_var_BINORMAL = cross(_420, _427) * in.in_var_TANGENT.w;
    out.out_var_NORMAL = _420;
    out.out_var_TEXCOORD0 = in.in_var_TEXCOORD0 + _112;
    out.out_var_TEXCOORD1 = in.in_var_TEXCOORD1 + _114;
    out.out_var_COLOR0 = fast::clamp(in.in_var_COLOR0 + _116, float4(0.0), float4(1.0));
    out.out_var_DRAWFLAGS = Object.morphInfo.w;
    out.gl_PointSize = 1.0;
    return out;
}

