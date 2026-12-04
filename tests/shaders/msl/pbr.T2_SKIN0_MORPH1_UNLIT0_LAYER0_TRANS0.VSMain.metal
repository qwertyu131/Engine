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
};

struct type_Object
{
    float4x4 world;
    float4x4 normalMatrix;
    uint4 morphInfo;
    float4 morphWeights[2];
};

struct type_StructuredBuffer_v4float
{
    float4 _m0[1];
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
};

struct VSMain_in
{
    float3 in_var_POSITION [[attribute(0)]];
    float3 in_var_NORMAL [[attribute(1)]];
    float4 in_var_TANGENT [[attribute(2)]];
    float2 in_var_TEXCOORD0 [[attribute(3)]];
    float2 in_var_TEXCOORD1 [[attribute(4)]];
    float4 in_var_COLOR0 [[attribute(5)]];
};

vertex VSMain_out VSMain(VSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Object& Object [[buffer(1)]], const device type_StructuredBuffer_v4float& morphDeltas [[buffer(2)]], const device type_StructuredBuffer_float& morphTargetWeights [[buffer(3)]], uint gl_VertexIndex [[vertex_id]])
{
    VSMain_out out = {};
    float3 _83;
    float3 _86;
    float3 _88;
    float2 _90;
    float2 _92;
    float4 _94;
    _83 = float3(0.0);
    _86 = float3(0.0);
    _88 = float3(0.0);
    _90 = float2(0.0);
    _92 = float2(0.0);
    _94 = float4(0.0);
    float3 _84;
    float3 _87;
    float3 _89;
    float2 _91;
    float2 _93;
    float4 _95;
    for (uint _96 = 0u; _96 < Object.morphInfo.x; _83 = _84, _86 = _87, _88 = _89, _90 = _91, _92 = _93, _94 = _95, _96++)
    {
        uint _107 = ((_96 * Object.morphInfo.y) + gl_VertexIndex) * Object.morphInfo.z;
        _84 = _83 + (morphDeltas._m0[_107].xyz * morphTargetWeights._m0[_96]);
        _87 = _86 + (morphDeltas._m0[_107 + 1u].xyz * morphTargetWeights._m0[_96]);
        _89 = _88 + (morphDeltas._m0[_107 + 2u].xyz * morphTargetWeights._m0[_96]);
        if (Object.morphInfo.z >= 5u)
        {
            uint _127 = _107 + 3u;
            _91 = _90 + (morphDeltas._m0[_127].xy * morphTargetWeights._m0[_96]);
            _93 = _92 + (morphDeltas._m0[_127].zw * morphTargetWeights._m0[_96]);
            _95 = _94 + (morphDeltas._m0[_107 + 4u] * morphTargetWeights._m0[_96]);
        }
        else
        {
            _91 = _90;
            _93 = _92;
            _95 = _94;
        }
    }
    float4 _153 = Object.world * float4(in.in_var_POSITION + _83, 1.0);
    float3 _169 = fast::normalize((Object.normalMatrix * float4(fast::normalize(in.in_var_NORMAL + _86), 0.0)).xyz);
    float3 _176 = fast::normalize((Object.world * float4(fast::normalize(in.in_var_TANGENT.xyz + _88), 0.0)).xyz);
    out.gl_Position = Frame.viewProj * _153;
    out.out_var_WORLD_POSITION = _153.xyz / float3(_153.w);
    out.out_var_TANGENT = _176;
    out.out_var_BINORMAL = cross(_169, _176) * in.in_var_TANGENT.w;
    out.out_var_NORMAL = _169;
    out.out_var_TEXCOORD0 = in.in_var_TEXCOORD0 + _90;
    out.out_var_TEXCOORD1 = in.in_var_TEXCOORD1 + _92;
    out.out_var_COLOR0 = in.in_var_COLOR0 + _94;
    out.out_var_DRAWFLAGS = Object.morphInfo.w;
    return out;
}

