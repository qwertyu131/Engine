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
};

vertex VSMain_out VSMain(VSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Object& Object [[buffer(1)]], const device type_StructuredBuffer_v4float& morphDeltas [[buffer(2)]], const device type_StructuredBuffer_float& morphTargetWeights [[buffer(3)]], uint gl_VertexIndex [[vertex_id]])
{
    VSMain_out out = {};
    float3 _86;
    float3 _89;
    float3 _91;
    float2 _93;
    float2 _95;
    float4 _97;
    _86 = float3(0.0);
    _89 = float3(0.0);
    _91 = float3(0.0);
    _93 = float2(0.0);
    _95 = float2(0.0);
    _97 = float4(0.0);
    float3 _87;
    float3 _90;
    float3 _92;
    float2 _94;
    float2 _96;
    float4 _98;
    for (uint _99 = 0u; _99 < Object.morphInfo.x; _86 = _87, _89 = _90, _91 = _92, _93 = _94, _95 = _96, _97 = _98, _99++)
    {
        uint _110 = ((_99 * Object.morphInfo.y) + gl_VertexIndex) * Object.morphInfo.z;
        _87 = _86 + (morphDeltas._m0[_110].xyz * morphTargetWeights._m0[_99]);
        _90 = _89 + (morphDeltas._m0[_110 + 1u].xyz * morphTargetWeights._m0[_99]);
        _92 = _91 + (morphDeltas._m0[_110 + 2u].xyz * morphTargetWeights._m0[_99]);
        if (Object.morphInfo.z >= 5u)
        {
            uint _130 = _110 + 3u;
            _94 = _93 + (morphDeltas._m0[_130].xy * morphTargetWeights._m0[_99]);
            _96 = _95 + (morphDeltas._m0[_130].zw * morphTargetWeights._m0[_99]);
            _98 = _97 + (morphDeltas._m0[_110 + 4u] * morphTargetWeights._m0[_99]);
        }
        else
        {
            _94 = _93;
            _96 = _95;
            _98 = _97;
        }
    }
    float4 _156 = Object.world * float4(in.in_var_POSITION + _86, 1.0);
    float3 _172 = fast::normalize((Object.normalMatrix * float4(fast::normalize(in.in_var_NORMAL + _89), 0.0)).xyz);
    float3 _179 = fast::normalize((Object.world * float4(fast::normalize(in.in_var_TANGENT.xyz + _91), 0.0)).xyz);
    out.gl_Position = Frame.viewProj * _156;
    out.out_var_WORLD_POSITION = _156.xyz / float3(_156.w);
    out.out_var_TANGENT = _179;
    out.out_var_BINORMAL = cross(_172, _179) * in.in_var_TANGENT.w;
    out.out_var_NORMAL = _172;
    out.out_var_TEXCOORD0 = in.in_var_TEXCOORD0 + _93;
    out.out_var_TEXCOORD1 = in.in_var_TEXCOORD1 + _95;
    out.out_var_COLOR0 = fast::clamp(in.in_var_COLOR0 + _97, float4(0.0), float4(1.0));
    out.out_var_DRAWFLAGS = Object.morphInfo.w;
    out.gl_PointSize = 1.0;
    return out;
}

