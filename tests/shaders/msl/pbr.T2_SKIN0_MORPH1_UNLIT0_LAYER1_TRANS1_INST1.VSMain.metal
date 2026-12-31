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

struct type_StructuredBuffer_mat4v4float
{
    float4x4 _m0[1];
};

struct type_Instance
{
    uint4 instanceInfo;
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

vertex VSMain_out VSMain(VSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Object& Object [[buffer(1)]], const device type_StructuredBuffer_v4float& morphDeltas [[buffer(2)]], const device type_StructuredBuffer_float& morphTargetWeights [[buffer(3)]], const device type_StructuredBuffer_mat4v4float& instanceMatrices [[buffer(4)]], constant type_Instance& Instance [[buffer(5)]], uint gl_VertexIndex [[vertex_id]], uint gl_InstanceIndex [[instance_id]])
{
    VSMain_out out = {};
    float3 _95;
    float3 _98;
    float3 _100;
    float2 _102;
    float2 _104;
    float4 _106;
    _95 = float3(0.0);
    _98 = float3(0.0);
    _100 = float3(0.0);
    _102 = float2(0.0);
    _104 = float2(0.0);
    _106 = float4(0.0);
    float3 _96;
    float3 _99;
    float3 _101;
    float2 _103;
    float2 _105;
    float4 _107;
    for (uint _108 = 0u; _108 < Object.morphInfo.x; _95 = _96, _98 = _99, _100 = _101, _102 = _103, _104 = _105, _106 = _107, _108++)
    {
        uint _119 = ((_108 * Object.morphInfo.y) + gl_VertexIndex) * Object.morphInfo.z;
        _96 = _95 + (morphDeltas._m0[_119].xyz * morphTargetWeights._m0[_108]);
        _99 = _98 + (morphDeltas._m0[_119 + 1u].xyz * morphTargetWeights._m0[_108]);
        _101 = _100 + (morphDeltas._m0[_119 + 2u].xyz * morphTargetWeights._m0[_108]);
        if (Object.morphInfo.z >= 5u)
        {
            uint _139 = _119 + 3u;
            _103 = _102 + (morphDeltas._m0[_139].xy * morphTargetWeights._m0[_108]);
            _105 = _104 + (morphDeltas._m0[_139].zw * morphTargetWeights._m0[_108]);
            _107 = _106 + (morphDeltas._m0[_119 + 4u] * morphTargetWeights._m0[_108]);
        }
        else
        {
            _103 = _102;
            _105 = _104;
            _107 = _106;
        }
    }
    uint _166 = 2u * (Instance.instanceInfo.x + gl_InstanceIndex);
    float4 _169 = instanceMatrices._m0[_166] * float4(in.in_var_POSITION + _95, 1.0);
    float3 _186 = fast::normalize((instanceMatrices._m0[_166 + 1u] * float4(fast::normalize(in.in_var_NORMAL + _98), 0.0)).xyz);
    float3 _194 = fast::normalize((instanceMatrices._m0[_166] * float4(fast::normalize(in.in_var_TANGENT.xyz + _100), 0.0)).xyz);
    out.gl_Position = Frame.viewProj * _169;
    out.out_var_WORLD_POSITION = _169.xyz / float3(_169.w);
    out.out_var_TANGENT = _194;
    out.out_var_BINORMAL = cross(_186, _194) * in.in_var_TANGENT.w;
    out.out_var_NORMAL = _186;
    out.out_var_TEXCOORD0 = in.in_var_TEXCOORD0 + _102;
    out.out_var_TEXCOORD1 = in.in_var_TEXCOORD1 + _104;
    out.out_var_COLOR0 = fast::clamp(in.in_var_COLOR0 + _106, float4(0.0), float4(1.0));
    out.out_var_DRAWFLAGS = Object.morphInfo.w;
    out.gl_PointSize = 1.0;
    return out;
}

