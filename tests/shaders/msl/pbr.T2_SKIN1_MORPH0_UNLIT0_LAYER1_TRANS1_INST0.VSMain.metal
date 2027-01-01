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

vertex VSMain_out VSMain(VSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Object& Object [[buffer(1)]], const device type_StructuredBuffer_mat4v4float& jointMatrices [[buffer(2)]])
{
    VSMain_out out = {};
    uint _88 = in.in_var_BLENDINDICES0.x * 2u;
    float4x4 _92 = jointMatrices._m0[_88] * in.in_var_BLENDWEIGHT0.x;
    uint _94 = in.in_var_BLENDINDICES0.y * 2u;
    float4x4 _98 = jointMatrices._m0[_94] * in.in_var_BLENDWEIGHT0.y;
    uint _112 = in.in_var_BLENDINDICES0.z * 2u;
    float4x4 _116 = jointMatrices._m0[_112] * in.in_var_BLENDWEIGHT0.z;
    uint _126 = in.in_var_BLENDINDICES0.w * 2u;
    float4x4 _130 = jointMatrices._m0[_126] * in.in_var_BLENDWEIGHT0.w;
    uint _141 = in.in_var_BLENDINDICES1.x * 2u;
    float4x4 _145 = jointMatrices._m0[_141] * in.in_var_BLENDWEIGHT1.x;
    uint _147 = in.in_var_BLENDINDICES1.y * 2u;
    float4x4 _151 = jointMatrices._m0[_147] * in.in_var_BLENDWEIGHT1.y;
    uint _165 = in.in_var_BLENDINDICES1.z * 2u;
    float4x4 _169 = jointMatrices._m0[_165] * in.in_var_BLENDWEIGHT1.z;
    uint _179 = in.in_var_BLENDINDICES1.w * 2u;
    float4x4 _183 = jointMatrices._m0[_179] * in.in_var_BLENDWEIGHT1.w;
    bool _199 = (dot(in.in_var_BLENDWEIGHT0, float4(1.0)) + dot(in.in_var_BLENDWEIGHT1, float4(1.0))) == 0.0;
    float4x4 _202;
    if (_199)
    {
        _202 = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        _202 = float4x4((((float4(_92[0][0], _92[1][0], _92[2][0], _92[3][0]) + float4(_98[0][0], _98[1][0], _98[2][0], _98[3][0])) + float4(_116[0][0], _116[1][0], _116[2][0], _116[3][0])) + float4(_130[0][0], _130[1][0], _130[2][0], _130[3][0])) + (((float4(_145[0][0], _145[1][0], _145[2][0], _145[3][0]) + float4(_151[0][0], _151[1][0], _151[2][0], _151[3][0])) + float4(_169[0][0], _169[1][0], _169[2][0], _169[3][0])) + float4(_183[0][0], _183[1][0], _183[2][0], _183[3][0])), (((float4(_92[0][1], _92[1][1], _92[2][1], _92[3][1]) + float4(_98[0][1], _98[1][1], _98[2][1], _98[3][1])) + float4(_116[0][1], _116[1][1], _116[2][1], _116[3][1])) + float4(_130[0][1], _130[1][1], _130[2][1], _130[3][1])) + (((float4(_145[0][1], _145[1][1], _145[2][1], _145[3][1]) + float4(_151[0][1], _151[1][1], _151[2][1], _151[3][1])) + float4(_169[0][1], _169[1][1], _169[2][1], _169[3][1])) + float4(_183[0][1], _183[1][1], _183[2][1], _183[3][1])), (((float4(_92[0][2], _92[1][2], _92[2][2], _92[3][2]) + float4(_98[0][2], _98[1][2], _98[2][2], _98[3][2])) + float4(_116[0][2], _116[1][2], _116[2][2], _116[3][2])) + float4(_130[0][2], _130[1][2], _130[2][2], _130[3][2])) + (((float4(_145[0][2], _145[1][2], _145[2][2], _145[3][2]) + float4(_151[0][2], _151[1][2], _151[2][2], _151[3][2])) + float4(_169[0][2], _169[1][2], _169[2][2], _169[3][2])) + float4(_183[0][2], _183[1][2], _183[2][2], _183[3][2])), (((float4(_92[0][3], _92[1][3], _92[2][3], _92[3][3]) + float4(_98[0][3], _98[1][3], _98[2][3], _98[3][3])) + float4(_116[0][3], _116[1][3], _116[2][3], _116[3][3])) + float4(_130[0][3], _130[1][3], _130[2][3], _130[3][3])) + (((float4(_145[0][3], _145[1][3], _145[2][3], _145[3][3]) + float4(_151[0][3], _151[1][3], _151[2][3], _151[3][3])) + float4(_169[0][3], _169[1][3], _169[2][3], _169[3][3])) + float4(_183[0][3], _183[1][3], _183[2][3], _183[3][3])));
    }
    float4x4 _206 = jointMatrices._m0[_88 + 1u] * in.in_var_BLENDWEIGHT0.x;
    float4x4 _210 = jointMatrices._m0[_94 + 1u] * in.in_var_BLENDWEIGHT0.y;
    float4x4 _226 = jointMatrices._m0[_112 + 1u] * in.in_var_BLENDWEIGHT0.z;
    float4x4 _238 = jointMatrices._m0[_126 + 1u] * in.in_var_BLENDWEIGHT0.w;
    float4x4 _250 = jointMatrices._m0[_141 + 1u] * in.in_var_BLENDWEIGHT1.x;
    float4x4 _254 = jointMatrices._m0[_147 + 1u] * in.in_var_BLENDWEIGHT1.y;
    float4x4 _270 = jointMatrices._m0[_165 + 1u] * in.in_var_BLENDWEIGHT1.z;
    float4x4 _282 = jointMatrices._m0[_179 + 1u] * in.in_var_BLENDWEIGHT1.w;
    float4x4 _298;
    if (_199)
    {
        _298 = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        _298 = float4x4((((float4(_206[0][0], _206[1][0], _206[2][0], _206[3][0]) + float4(_210[0][0], _210[1][0], _210[2][0], _210[3][0])) + float4(_226[0][0], _226[1][0], _226[2][0], _226[3][0])) + float4(_238[0][0], _238[1][0], _238[2][0], _238[3][0])) + (((float4(_250[0][0], _250[1][0], _250[2][0], _250[3][0]) + float4(_254[0][0], _254[1][0], _254[2][0], _254[3][0])) + float4(_270[0][0], _270[1][0], _270[2][0], _270[3][0])) + float4(_282[0][0], _282[1][0], _282[2][0], _282[3][0])), (((float4(_206[0][1], _206[1][1], _206[2][1], _206[3][1]) + float4(_210[0][1], _210[1][1], _210[2][1], _210[3][1])) + float4(_226[0][1], _226[1][1], _226[2][1], _226[3][1])) + float4(_238[0][1], _238[1][1], _238[2][1], _238[3][1])) + (((float4(_250[0][1], _250[1][1], _250[2][1], _250[3][1]) + float4(_254[0][1], _254[1][1], _254[2][1], _254[3][1])) + float4(_270[0][1], _270[1][1], _270[2][1], _270[3][1])) + float4(_282[0][1], _282[1][1], _282[2][1], _282[3][1])), (((float4(_206[0][2], _206[1][2], _206[2][2], _206[3][2]) + float4(_210[0][2], _210[1][2], _210[2][2], _210[3][2])) + float4(_226[0][2], _226[1][2], _226[2][2], _226[3][2])) + float4(_238[0][2], _238[1][2], _238[2][2], _238[3][2])) + (((float4(_250[0][2], _250[1][2], _250[2][2], _250[3][2]) + float4(_254[0][2], _254[1][2], _254[2][2], _254[3][2])) + float4(_270[0][2], _270[1][2], _270[2][2], _270[3][2])) + float4(_282[0][2], _282[1][2], _282[2][2], _282[3][2])), (((float4(_206[0][3], _206[1][3], _206[2][3], _206[3][3]) + float4(_210[0][3], _210[1][3], _210[2][3], _210[3][3])) + float4(_226[0][3], _226[1][3], _226[2][3], _226[3][3])) + float4(_238[0][3], _238[1][3], _238[2][3], _238[3][3])) + (((float4(_250[0][3], _250[1][3], _250[2][3], _250[3][3]) + float4(_254[0][3], _254[1][3], _254[2][3], _254[3][3])) + float4(_270[0][3], _270[1][3], _270[2][3], _270[3][3])) + float4(_282[0][3], _282[1][3], _282[2][3], _282[3][3])));
    }
    float4 _320 = Object.world * (float4(in.in_var_POSITION, 1.0) * _202);
    float3 _336 = fast::normalize((Object.normalMatrix * float4(fast::normalize(in.in_var_NORMAL * float3x3(_298[0].xyz, _298[1].xyz, _298[2].xyz)), 0.0)).xyz);
    float3 _343 = fast::normalize((Object.world * float4(fast::normalize(in.in_var_TANGENT.xyz * float3x3(_202[0].xyz, _202[1].xyz, _202[2].xyz)), 0.0)).xyz);
    out.gl_Position = Frame.viewProj * _320;
    out.out_var_WORLD_POSITION = _320.xyz / float3(_320.w);
    out.out_var_TANGENT = _343;
    out.out_var_BINORMAL = cross(_336, _343) * in.in_var_TANGENT.w;
    out.out_var_NORMAL = _336;
    out.out_var_TEXCOORD0 = in.in_var_TEXCOORD0;
    out.out_var_TEXCOORD1 = in.in_var_TEXCOORD1;
    out.out_var_COLOR0 = in.in_var_COLOR0;
    out.out_var_DRAWFLAGS = Object.morphInfo.w;
    out.gl_PointSize = 1.0;
    return out;
}

