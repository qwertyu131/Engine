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

struct type_StructuredBuffer_mat4v4float
{
    float4x4 _m0[1];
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
    uint4 in_var_BLENDINDICES0 [[attribute(6)]];
    float4 in_var_BLENDWEIGHT0 [[attribute(7)]];
    uint4 in_var_BLENDINDICES1 [[attribute(8)]];
    float4 in_var_BLENDWEIGHT1 [[attribute(9)]];
};

vertex VSMain_out VSMain(VSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Object& Object [[buffer(1)]], const device type_StructuredBuffer_mat4v4float& jointMatrices [[buffer(2)]], const device type_StructuredBuffer_v4float& morphDeltas [[buffer(3)]], const device type_StructuredBuffer_float& morphTargetWeights [[buffer(4)]], uint gl_VertexIndex [[vertex_id]])
{
    VSMain_out out = {};
    float3 _103;
    float3 _106;
    float3 _108;
    float2 _110;
    float2 _112;
    float4 _114;
    _103 = float3(0.0);
    _106 = float3(0.0);
    _108 = float3(0.0);
    _110 = float2(0.0);
    _112 = float2(0.0);
    _114 = float4(0.0);
    float3 _104;
    float3 _107;
    float3 _109;
    float2 _111;
    float2 _113;
    float4 _115;
    for (uint _116 = 0u; _116 < Object.morphInfo.x; _103 = _104, _106 = _107, _108 = _109, _110 = _111, _112 = _113, _114 = _115, _116++)
    {
        uint _127 = ((_116 * Object.morphInfo.y) + gl_VertexIndex) * Object.morphInfo.z;
        _104 = _103 + (morphDeltas._m0[_127].xyz * morphTargetWeights._m0[_116]);
        _107 = _106 + (morphDeltas._m0[_127 + 1u].xyz * morphTargetWeights._m0[_116]);
        _109 = _108 + (morphDeltas._m0[_127 + 2u].xyz * morphTargetWeights._m0[_116]);
        if (Object.morphInfo.z >= 5u)
        {
            uint _147 = _127 + 3u;
            _111 = _110 + (morphDeltas._m0[_147].xy * morphTargetWeights._m0[_116]);
            _113 = _112 + (morphDeltas._m0[_147].zw * morphTargetWeights._m0[_116]);
            _115 = _114 + (morphDeltas._m0[_127 + 4u] * morphTargetWeights._m0[_116]);
        }
        else
        {
            _111 = _110;
            _113 = _112;
            _115 = _114;
        }
    }
    uint _170 = in.in_var_BLENDINDICES0.x * 2u;
    float4x4 _174 = jointMatrices._m0[_170] * in.in_var_BLENDWEIGHT0.x;
    uint _176 = in.in_var_BLENDINDICES0.y * 2u;
    float4x4 _180 = jointMatrices._m0[_176] * in.in_var_BLENDWEIGHT0.y;
    uint _194 = in.in_var_BLENDINDICES0.z * 2u;
    float4x4 _198 = jointMatrices._m0[_194] * in.in_var_BLENDWEIGHT0.z;
    uint _208 = in.in_var_BLENDINDICES0.w * 2u;
    float4x4 _212 = jointMatrices._m0[_208] * in.in_var_BLENDWEIGHT0.w;
    uint _223 = in.in_var_BLENDINDICES1.x * 2u;
    float4x4 _227 = jointMatrices._m0[_223] * in.in_var_BLENDWEIGHT1.x;
    uint _229 = in.in_var_BLENDINDICES1.y * 2u;
    float4x4 _233 = jointMatrices._m0[_229] * in.in_var_BLENDWEIGHT1.y;
    uint _247 = in.in_var_BLENDINDICES1.z * 2u;
    float4x4 _251 = jointMatrices._m0[_247] * in.in_var_BLENDWEIGHT1.z;
    uint _261 = in.in_var_BLENDINDICES1.w * 2u;
    float4x4 _265 = jointMatrices._m0[_261] * in.in_var_BLENDWEIGHT1.w;
    bool _281 = (dot(in.in_var_BLENDWEIGHT0, float4(1.0)) + dot(in.in_var_BLENDWEIGHT1, float4(1.0))) == 0.0;
    float4x4 _284;
    if (_281)
    {
        _284 = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        _284 = float4x4((((float4(_174[0][0], _174[1][0], _174[2][0], _174[3][0]) + float4(_180[0][0], _180[1][0], _180[2][0], _180[3][0])) + float4(_198[0][0], _198[1][0], _198[2][0], _198[3][0])) + float4(_212[0][0], _212[1][0], _212[2][0], _212[3][0])) + (((float4(_227[0][0], _227[1][0], _227[2][0], _227[3][0]) + float4(_233[0][0], _233[1][0], _233[2][0], _233[3][0])) + float4(_251[0][0], _251[1][0], _251[2][0], _251[3][0])) + float4(_265[0][0], _265[1][0], _265[2][0], _265[3][0])), (((float4(_174[0][1], _174[1][1], _174[2][1], _174[3][1]) + float4(_180[0][1], _180[1][1], _180[2][1], _180[3][1])) + float4(_198[0][1], _198[1][1], _198[2][1], _198[3][1])) + float4(_212[0][1], _212[1][1], _212[2][1], _212[3][1])) + (((float4(_227[0][1], _227[1][1], _227[2][1], _227[3][1]) + float4(_233[0][1], _233[1][1], _233[2][1], _233[3][1])) + float4(_251[0][1], _251[1][1], _251[2][1], _251[3][1])) + float4(_265[0][1], _265[1][1], _265[2][1], _265[3][1])), (((float4(_174[0][2], _174[1][2], _174[2][2], _174[3][2]) + float4(_180[0][2], _180[1][2], _180[2][2], _180[3][2])) + float4(_198[0][2], _198[1][2], _198[2][2], _198[3][2])) + float4(_212[0][2], _212[1][2], _212[2][2], _212[3][2])) + (((float4(_227[0][2], _227[1][2], _227[2][2], _227[3][2]) + float4(_233[0][2], _233[1][2], _233[2][2], _233[3][2])) + float4(_251[0][2], _251[1][2], _251[2][2], _251[3][2])) + float4(_265[0][2], _265[1][2], _265[2][2], _265[3][2])), (((float4(_174[0][3], _174[1][3], _174[2][3], _174[3][3]) + float4(_180[0][3], _180[1][3], _180[2][3], _180[3][3])) + float4(_198[0][3], _198[1][3], _198[2][3], _198[3][3])) + float4(_212[0][3], _212[1][3], _212[2][3], _212[3][3])) + (((float4(_227[0][3], _227[1][3], _227[2][3], _227[3][3]) + float4(_233[0][3], _233[1][3], _233[2][3], _233[3][3])) + float4(_251[0][3], _251[1][3], _251[2][3], _251[3][3])) + float4(_265[0][3], _265[1][3], _265[2][3], _265[3][3])));
    }
    float4x4 _288 = jointMatrices._m0[_170 + 1u] * in.in_var_BLENDWEIGHT0.x;
    float4x4 _292 = jointMatrices._m0[_176 + 1u] * in.in_var_BLENDWEIGHT0.y;
    float4x4 _308 = jointMatrices._m0[_194 + 1u] * in.in_var_BLENDWEIGHT0.z;
    float4x4 _320 = jointMatrices._m0[_208 + 1u] * in.in_var_BLENDWEIGHT0.w;
    float4x4 _332 = jointMatrices._m0[_223 + 1u] * in.in_var_BLENDWEIGHT1.x;
    float4x4 _336 = jointMatrices._m0[_229 + 1u] * in.in_var_BLENDWEIGHT1.y;
    float4x4 _352 = jointMatrices._m0[_247 + 1u] * in.in_var_BLENDWEIGHT1.z;
    float4x4 _364 = jointMatrices._m0[_261 + 1u] * in.in_var_BLENDWEIGHT1.w;
    float4x4 _380;
    if (_281)
    {
        _380 = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        _380 = float4x4((((float4(_288[0][0], _288[1][0], _288[2][0], _288[3][0]) + float4(_292[0][0], _292[1][0], _292[2][0], _292[3][0])) + float4(_308[0][0], _308[1][0], _308[2][0], _308[3][0])) + float4(_320[0][0], _320[1][0], _320[2][0], _320[3][0])) + (((float4(_332[0][0], _332[1][0], _332[2][0], _332[3][0]) + float4(_336[0][0], _336[1][0], _336[2][0], _336[3][0])) + float4(_352[0][0], _352[1][0], _352[2][0], _352[3][0])) + float4(_364[0][0], _364[1][0], _364[2][0], _364[3][0])), (((float4(_288[0][1], _288[1][1], _288[2][1], _288[3][1]) + float4(_292[0][1], _292[1][1], _292[2][1], _292[3][1])) + float4(_308[0][1], _308[1][1], _308[2][1], _308[3][1])) + float4(_320[0][1], _320[1][1], _320[2][1], _320[3][1])) + (((float4(_332[0][1], _332[1][1], _332[2][1], _332[3][1]) + float4(_336[0][1], _336[1][1], _336[2][1], _336[3][1])) + float4(_352[0][1], _352[1][1], _352[2][1], _352[3][1])) + float4(_364[0][1], _364[1][1], _364[2][1], _364[3][1])), (((float4(_288[0][2], _288[1][2], _288[2][2], _288[3][2]) + float4(_292[0][2], _292[1][2], _292[2][2], _292[3][2])) + float4(_308[0][2], _308[1][2], _308[2][2], _308[3][2])) + float4(_320[0][2], _320[1][2], _320[2][2], _320[3][2])) + (((float4(_332[0][2], _332[1][2], _332[2][2], _332[3][2]) + float4(_336[0][2], _336[1][2], _336[2][2], _336[3][2])) + float4(_352[0][2], _352[1][2], _352[2][2], _352[3][2])) + float4(_364[0][2], _364[1][2], _364[2][2], _364[3][2])), (((float4(_288[0][3], _288[1][3], _288[2][3], _288[3][3]) + float4(_292[0][3], _292[1][3], _292[2][3], _292[3][3])) + float4(_308[0][3], _308[1][3], _308[2][3], _308[3][3])) + float4(_320[0][3], _320[1][3], _320[2][3], _320[3][3])) + (((float4(_332[0][3], _332[1][3], _332[2][3], _332[3][3]) + float4(_336[0][3], _336[1][3], _336[2][3], _336[3][3])) + float4(_352[0][3], _352[1][3], _352[2][3], _352[3][3])) + float4(_364[0][3], _364[1][3], _364[2][3], _364[3][3])));
    }
    float4 _402 = Object.world * (float4(in.in_var_POSITION + _103, 1.0) * _284);
    float3 _418 = fast::normalize((Object.normalMatrix * float4(fast::normalize((in.in_var_NORMAL + _106) * float3x3(_380[0].xyz, _380[1].xyz, _380[2].xyz)), 0.0)).xyz);
    float3 _425 = fast::normalize((Object.world * float4(fast::normalize((in.in_var_TANGENT.xyz + _108) * float3x3(_284[0].xyz, _284[1].xyz, _284[2].xyz)), 0.0)).xyz);
    out.gl_Position = Frame.viewProj * _402;
    out.out_var_WORLD_POSITION = _402.xyz / float3(_402.w);
    out.out_var_TANGENT = _425;
    out.out_var_BINORMAL = cross(_418, _425) * in.in_var_TANGENT.w;
    out.out_var_NORMAL = _418;
    out.out_var_TEXCOORD0 = in.in_var_TEXCOORD0 + _110;
    out.out_var_TEXCOORD1 = in.in_var_TEXCOORD1 + _112;
    out.out_var_COLOR0 = fast::clamp(in.in_var_COLOR0 + _114, float4(0.0), float4(1.0));
    out.out_var_DRAWFLAGS = Object.morphInfo.w;
    return out;
}

