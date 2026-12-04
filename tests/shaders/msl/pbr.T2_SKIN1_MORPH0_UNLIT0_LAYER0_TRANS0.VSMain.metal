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

vertex VSMain_out VSMain(VSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Object& Object [[buffer(1)]], const device type_StructuredBuffer_mat4v4float& jointMatrices [[buffer(2)]])
{
    VSMain_out out = {};
    uint _86 = in.in_var_BLENDINDICES0.x * 2u;
    float4x4 _90 = jointMatrices._m0[_86] * in.in_var_BLENDWEIGHT0.x;
    uint _92 = in.in_var_BLENDINDICES0.y * 2u;
    float4x4 _96 = jointMatrices._m0[_92] * in.in_var_BLENDWEIGHT0.y;
    uint _110 = in.in_var_BLENDINDICES0.z * 2u;
    float4x4 _114 = jointMatrices._m0[_110] * in.in_var_BLENDWEIGHT0.z;
    uint _124 = in.in_var_BLENDINDICES0.w * 2u;
    float4x4 _128 = jointMatrices._m0[_124] * in.in_var_BLENDWEIGHT0.w;
    uint _139 = in.in_var_BLENDINDICES1.x * 2u;
    float4x4 _143 = jointMatrices._m0[_139] * in.in_var_BLENDWEIGHT1.x;
    uint _145 = in.in_var_BLENDINDICES1.y * 2u;
    float4x4 _149 = jointMatrices._m0[_145] * in.in_var_BLENDWEIGHT1.y;
    uint _163 = in.in_var_BLENDINDICES1.z * 2u;
    float4x4 _167 = jointMatrices._m0[_163] * in.in_var_BLENDWEIGHT1.z;
    uint _177 = in.in_var_BLENDINDICES1.w * 2u;
    float4x4 _181 = jointMatrices._m0[_177] * in.in_var_BLENDWEIGHT1.w;
    bool _197 = (dot(in.in_var_BLENDWEIGHT0, float4(1.0)) + dot(in.in_var_BLENDWEIGHT1, float4(1.0))) == 0.0;
    float4x4 _200;
    if (_197)
    {
        _200 = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        _200 = float4x4((((float4(_90[0][0], _90[1][0], _90[2][0], _90[3][0]) + float4(_96[0][0], _96[1][0], _96[2][0], _96[3][0])) + float4(_114[0][0], _114[1][0], _114[2][0], _114[3][0])) + float4(_128[0][0], _128[1][0], _128[2][0], _128[3][0])) + (((float4(_143[0][0], _143[1][0], _143[2][0], _143[3][0]) + float4(_149[0][0], _149[1][0], _149[2][0], _149[3][0])) + float4(_167[0][0], _167[1][0], _167[2][0], _167[3][0])) + float4(_181[0][0], _181[1][0], _181[2][0], _181[3][0])), (((float4(_90[0][1], _90[1][1], _90[2][1], _90[3][1]) + float4(_96[0][1], _96[1][1], _96[2][1], _96[3][1])) + float4(_114[0][1], _114[1][1], _114[2][1], _114[3][1])) + float4(_128[0][1], _128[1][1], _128[2][1], _128[3][1])) + (((float4(_143[0][1], _143[1][1], _143[2][1], _143[3][1]) + float4(_149[0][1], _149[1][1], _149[2][1], _149[3][1])) + float4(_167[0][1], _167[1][1], _167[2][1], _167[3][1])) + float4(_181[0][1], _181[1][1], _181[2][1], _181[3][1])), (((float4(_90[0][2], _90[1][2], _90[2][2], _90[3][2]) + float4(_96[0][2], _96[1][2], _96[2][2], _96[3][2])) + float4(_114[0][2], _114[1][2], _114[2][2], _114[3][2])) + float4(_128[0][2], _128[1][2], _128[2][2], _128[3][2])) + (((float4(_143[0][2], _143[1][2], _143[2][2], _143[3][2]) + float4(_149[0][2], _149[1][2], _149[2][2], _149[3][2])) + float4(_167[0][2], _167[1][2], _167[2][2], _167[3][2])) + float4(_181[0][2], _181[1][2], _181[2][2], _181[3][2])), (((float4(_90[0][3], _90[1][3], _90[2][3], _90[3][3]) + float4(_96[0][3], _96[1][3], _96[2][3], _96[3][3])) + float4(_114[0][3], _114[1][3], _114[2][3], _114[3][3])) + float4(_128[0][3], _128[1][3], _128[2][3], _128[3][3])) + (((float4(_143[0][3], _143[1][3], _143[2][3], _143[3][3]) + float4(_149[0][3], _149[1][3], _149[2][3], _149[3][3])) + float4(_167[0][3], _167[1][3], _167[2][3], _167[3][3])) + float4(_181[0][3], _181[1][3], _181[2][3], _181[3][3])));
    }
    float4x4 _204 = jointMatrices._m0[_86 + 1u] * in.in_var_BLENDWEIGHT0.x;
    float4x4 _208 = jointMatrices._m0[_92 + 1u] * in.in_var_BLENDWEIGHT0.y;
    float4x4 _224 = jointMatrices._m0[_110 + 1u] * in.in_var_BLENDWEIGHT0.z;
    float4x4 _236 = jointMatrices._m0[_124 + 1u] * in.in_var_BLENDWEIGHT0.w;
    float4x4 _248 = jointMatrices._m0[_139 + 1u] * in.in_var_BLENDWEIGHT1.x;
    float4x4 _252 = jointMatrices._m0[_145 + 1u] * in.in_var_BLENDWEIGHT1.y;
    float4x4 _268 = jointMatrices._m0[_163 + 1u] * in.in_var_BLENDWEIGHT1.z;
    float4x4 _280 = jointMatrices._m0[_177 + 1u] * in.in_var_BLENDWEIGHT1.w;
    float4x4 _296;
    if (_197)
    {
        _296 = float4x4(float4(1.0, 0.0, 0.0, 0.0), float4(0.0, 1.0, 0.0, 0.0), float4(0.0, 0.0, 1.0, 0.0), float4(0.0, 0.0, 0.0, 1.0));
    }
    else
    {
        _296 = float4x4((((float4(_204[0][0], _204[1][0], _204[2][0], _204[3][0]) + float4(_208[0][0], _208[1][0], _208[2][0], _208[3][0])) + float4(_224[0][0], _224[1][0], _224[2][0], _224[3][0])) + float4(_236[0][0], _236[1][0], _236[2][0], _236[3][0])) + (((float4(_248[0][0], _248[1][0], _248[2][0], _248[3][0]) + float4(_252[0][0], _252[1][0], _252[2][0], _252[3][0])) + float4(_268[0][0], _268[1][0], _268[2][0], _268[3][0])) + float4(_280[0][0], _280[1][0], _280[2][0], _280[3][0])), (((float4(_204[0][1], _204[1][1], _204[2][1], _204[3][1]) + float4(_208[0][1], _208[1][1], _208[2][1], _208[3][1])) + float4(_224[0][1], _224[1][1], _224[2][1], _224[3][1])) + float4(_236[0][1], _236[1][1], _236[2][1], _236[3][1])) + (((float4(_248[0][1], _248[1][1], _248[2][1], _248[3][1]) + float4(_252[0][1], _252[1][1], _252[2][1], _252[3][1])) + float4(_268[0][1], _268[1][1], _268[2][1], _268[3][1])) + float4(_280[0][1], _280[1][1], _280[2][1], _280[3][1])), (((float4(_204[0][2], _204[1][2], _204[2][2], _204[3][2]) + float4(_208[0][2], _208[1][2], _208[2][2], _208[3][2])) + float4(_224[0][2], _224[1][2], _224[2][2], _224[3][2])) + float4(_236[0][2], _236[1][2], _236[2][2], _236[3][2])) + (((float4(_248[0][2], _248[1][2], _248[2][2], _248[3][2]) + float4(_252[0][2], _252[1][2], _252[2][2], _252[3][2])) + float4(_268[0][2], _268[1][2], _268[2][2], _268[3][2])) + float4(_280[0][2], _280[1][2], _280[2][2], _280[3][2])), (((float4(_204[0][3], _204[1][3], _204[2][3], _204[3][3]) + float4(_208[0][3], _208[1][3], _208[2][3], _208[3][3])) + float4(_224[0][3], _224[1][3], _224[2][3], _224[3][3])) + float4(_236[0][3], _236[1][3], _236[2][3], _236[3][3])) + (((float4(_248[0][3], _248[1][3], _248[2][3], _248[3][3]) + float4(_252[0][3], _252[1][3], _252[2][3], _252[3][3])) + float4(_268[0][3], _268[1][3], _268[2][3], _268[3][3])) + float4(_280[0][3], _280[1][3], _280[2][3], _280[3][3])));
    }
    float4 _318 = Object.world * (float4(in.in_var_POSITION, 1.0) * _200);
    float3 _334 = fast::normalize((Object.normalMatrix * float4(fast::normalize(in.in_var_NORMAL * float3x3(_296[0].xyz, _296[1].xyz, _296[2].xyz)), 0.0)).xyz);
    float3 _341 = fast::normalize((Object.world * float4(fast::normalize(in.in_var_TANGENT.xyz * float3x3(_200[0].xyz, _200[1].xyz, _200[2].xyz)), 0.0)).xyz);
    out.gl_Position = Frame.viewProj * _318;
    out.out_var_WORLD_POSITION = _318.xyz / float3(_318.w);
    out.out_var_TANGENT = _341;
    out.out_var_BINORMAL = cross(_334, _341) * in.in_var_TANGENT.w;
    out.out_var_NORMAL = _334;
    out.out_var_TEXCOORD0 = in.in_var_TEXCOORD0;
    out.out_var_TEXCOORD1 = in.in_var_TEXCOORD1;
    out.out_var_COLOR0 = in.in_var_COLOR0;
    out.out_var_DRAWFLAGS = Object.morphInfo.w;
    return out;
}

