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
    float3 _84;
    float3 _87;
    float3 _89;
    float2 _91;
    float2 _93;
    float4 _95;
    _84 = float3(0.0);
    _87 = float3(0.0);
    _89 = float3(0.0);
    _91 = float2(0.0);
    _93 = float2(0.0);
    _95 = float4(0.0);
    float3 _85;
    float3 _88;
    float3 _90;
    float2 _92;
    float2 _94;
    float4 _96;
    for (uint _97 = 0u; _97 < Object.morphInfo.x; _84 = _85, _87 = _88, _89 = _90, _91 = _92, _93 = _94, _95 = _96, _97++)
    {
        uint _108 = ((_97 * Object.morphInfo.y) + gl_VertexIndex) * Object.morphInfo.z;
        _85 = _84 + (morphDeltas._m0[_108].xyz * morphTargetWeights._m0[_97]);
        _88 = _87 + (morphDeltas._m0[_108 + 1u].xyz * morphTargetWeights._m0[_97]);
        _90 = _89 + (morphDeltas._m0[_108 + 2u].xyz * morphTargetWeights._m0[_97]);
        if (Object.morphInfo.z >= 5u)
        {
            uint _128 = _108 + 3u;
            _92 = _91 + (morphDeltas._m0[_128].xy * morphTargetWeights._m0[_97]);
            _94 = _93 + (morphDeltas._m0[_128].zw * morphTargetWeights._m0[_97]);
            _96 = _95 + (morphDeltas._m0[_108 + 4u] * morphTargetWeights._m0[_97]);
        }
        else
        {
            _92 = _91;
            _94 = _93;
            _96 = _95;
        }
    }
    float4 _154 = Object.world * float4(in.in_var_POSITION + _84, 1.0);
    float3 _170 = fast::normalize((Object.normalMatrix * float4(fast::normalize(in.in_var_NORMAL + _87), 0.0)).xyz);
    float3 _177 = fast::normalize((Object.world * float4(fast::normalize(in.in_var_TANGENT.xyz + _89), 0.0)).xyz);
    out.gl_Position = Frame.viewProj * _154;
    out.out_var_WORLD_POSITION = _154.xyz / float3(_154.w);
    out.out_var_TANGENT = _177;
    out.out_var_BINORMAL = cross(_170, _177) * in.in_var_TANGENT.w;
    out.out_var_NORMAL = _170;
    out.out_var_TEXCOORD0 = in.in_var_TEXCOORD0 + _91;
    out.out_var_TEXCOORD1 = in.in_var_TEXCOORD1 + _93;
    out.out_var_COLOR0 = fast::clamp(in.in_var_COLOR0 + _95, float4(0.0), float4(1.0));
    out.out_var_DRAWFLAGS = Object.morphInfo.w;
    return out;
}

