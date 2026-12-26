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

struct type_Lights
{
    uint4 lightInfo;
    float4 shadowInfo;
    float4 viewForward;
    float4 lights[256];
};

struct type_Shadows
{
    float4x4 shadowMatrices[64];
    float4 shadowRects[64];
    float4 shadowParams[64];
};

struct type_StructuredBuffer_v4float
{
    float4 _m0[1];
};

struct type_StructuredBuffer_v2uint
{
    uint2 _m0[1];
};

struct type_StructuredBuffer_uint
{
    uint _m0[1];
};

struct type_Material
{
    float4 baseColorFactor;
    float4 emissiveFactor;
    float4 pbrParams;
    float4 alphaParams;
    uint4 materialFlags;
    uint4 texCoordSets;
    uint4 texCoordSets2;
    float4 uvTransform[10];
    uint4 materialFlags2;
    float4 extParams0;
};

struct type_MaterialExt
{
    uint4 extFlags;
    float4 clearcoat;
    float4 sheen;
    float4 specular;
    float4 iridescence;
    float4 anisotropy;
    float4 transmission;
    float4 attenuation;
    float4 diffuseTransmission;
    float4 retroreflection;
    float4 uvTransformExt[30];
    uint4 texCoordSetsExt[4];
};

constant float4 _290 = {};

struct PSMain_out
{
    float4 out_var_SV_Target0 [[color(0)]];
};

struct PSMain_in
{
    float3 in_var_WORLD_POSITION [[user(locn0)]];
    float3 in_var_TANGENT [[user(locn1)]];
    float3 in_var_BINORMAL [[user(locn2)]];
    float3 in_var_NORMAL [[user(locn3)]];
    float2 in_var_TEXCOORD0 [[user(locn4)]];
    float2 in_var_TEXCOORD1 [[user(locn5)]];
    float4 in_var_COLOR0 [[user(locn6)]];
    uint in_var_DRAWFLAGS [[user(locn7)]];
};

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], const device type_StructuredBuffer_v4float& clusterLights [[buffer(3)]], const device type_StructuredBuffer_v2uint& clusterCells [[buffer(4)]], const device type_StructuredBuffer_uint& clusterIndices [[buffer(5)]], constant type_Material& Material [[buffer(6)]], constant type_MaterialExt& MaterialExt [[buffer(7)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> baseColorTexture [[texture(7)]], texture2d<float> metallicRoughnessTexture [[texture(8)]], texture2d<float> normalTexture [[texture(9)]], texture2d<float> occlusionTexture [[texture(10)]], texture2d<float> emissiveTexture [[texture(11)]], texture2d<float> clearcoatTexture [[texture(12)]], texture2d<float> clearcoatRoughnessTexture [[texture(13)]], texture2d<float> clearcoatNormalTexture [[texture(14)]], texture2d<float> sheenColorTexture [[texture(15)]], texture2d<float> sheenRoughnessTexture [[texture(16)]], texture2d<float> specularTexture [[texture(17)]], texture2d<float> specularColorTexture [[texture(18)]], texture2d<float> iridescenceTexture [[texture(19)]], texture2d<float> iridescenceThicknessTexture [[texture(20)]], texture2d<float> anisotropyTexture [[texture(21)]], texture2d<float> retroreflectionTexture [[texture(22)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler baseColorSampler [[sampler(3)]], sampler metallicRoughnessSampler [[sampler(4)]], sampler normalSampler [[sampler(5)]], sampler occlusionSampler [[sampler(6)]], sampler emissiveSampler [[sampler(7)]], sampler clearcoatSampler [[sampler(8)]], sampler sheenSampler [[sampler(9)]], sampler specularSampler [[sampler(10)]], sampler iridescenceSampler [[sampler(11)]], sampler anisotropySampler [[sampler(12)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _3012;
    do
    {
        float2 _316 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _331 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _316) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _316) + Material.uvTransform[1u].z));
        float4 _333 = (Material.baseColorFactor * _331) * in.in_var_COLOR0;
        float4 _340;
        if (Material.materialFlags.x == 0u)
        {
            float4 _339 = _333;
            _339.w = 1.0;
            _340 = _339;
        }
        else
        {
            _340 = _333;
        }
        float3 _344 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _345 = fast::normalize(_344);
        float3 _346 = fast::normalize(in.in_var_TANGENT);
        float3 _347 = fast::normalize(in.in_var_BINORMAL);
        float3 _348 = fast::normalize(in.in_var_NORMAL);
        float3 _349 = dfdx(in.in_var_WORLD_POSITION);
        float3 _350 = dfdy(in.in_var_WORLD_POSITION);
        float3 _351 = cross(_349, _350);
        float3 _369;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _368;
            if (dot(_351, _351) > 1.0000000031710768509710513471353e-30)
            {
                float3 _360 = fast::normalize(_351);
                float3 _367;
                if (dot(_360, _344) < 0.0)
                {
                    _367 = -_360;
                }
                else
                {
                    _367 = _360;
                }
                _368 = _367;
            }
            else
            {
                _368 = _348;
            }
            _369 = _368;
        }
        else
        {
            _369 = _348;
        }
        float3 _376;
        float3 _377;
        float3 _378;
        if (!gl_FrontFacing)
        {
            _376 = -_347;
            _377 = -_346;
            _378 = -_369;
        }
        else
        {
            _376 = _347;
            _377 = _346;
            _378 = _369;
        }
        float2 _385 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _400 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _385) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _385) + Material.uvTransform[5u].z));
        bool _409;
        if (Material.materialFlags.z != 0u)
        {
            _409 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _409 = false;
        }
        float3 _428;
        if (_409)
        {
            float3 _418 = fast::normalize(((_400.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _428 = fast::normalize(((_377 * _418.x) + (_376 * _418.y)) + (_378 * _418.z));
        }
        else
        {
            _428 = _378;
        }
        float2 _435 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _450 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _435) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _435) + Material.uvTransform[3u].z));
        float2 _466 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _479 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _466) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _466) + MaterialExt.uvTransformExt[1u].z);
        bool _482 = MaterialExt.extFlags.z == 0u;
        float4 _531;
        if (_482)
        {
            _531 = clearcoatTexture.sample(clearcoatSampler, _479);
        }
        else
        {
            uint _490 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _498;
            if (_490 == 0u)
            {
                _498 = clearcoatTexture.sample(clearcoatSampler, _479);
            }
            else
            {
                _498 = float4(0.0);
            }
            float4 _506;
            if (_490 == 1u)
            {
                _506 = clearcoatTexture.sample(sheenSampler, _479);
            }
            else
            {
                _506 = _498;
            }
            float4 _514;
            if (_490 == 2u)
            {
                _514 = clearcoatTexture.sample(specularSampler, _479);
            }
            else
            {
                _514 = _506;
            }
            float4 _522;
            if (_490 == 3u)
            {
                _522 = clearcoatTexture.sample(iridescenceSampler, _479);
            }
            else
            {
                _522 = _514;
            }
            float4 _530;
            if (_490 == 4u)
            {
                _530 = clearcoatTexture.sample(anisotropySampler, _479);
            }
            else
            {
                _530 = _522;
            }
            _531 = _530;
        }
        float2 _537 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _550 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _537) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _537) + MaterialExt.uvTransformExt[3u].z);
        float4 _599;
        if (_482)
        {
            _599 = clearcoatRoughnessTexture.sample(clearcoatSampler, _550);
        }
        else
        {
            uint _558 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _566;
            if (_558 == 0u)
            {
                _566 = clearcoatRoughnessTexture.sample(clearcoatSampler, _550);
            }
            else
            {
                _566 = float4(0.0);
            }
            float4 _574;
            if (_558 == 1u)
            {
                _574 = clearcoatRoughnessTexture.sample(sheenSampler, _550);
            }
            else
            {
                _574 = _566;
            }
            float4 _582;
            if (_558 == 2u)
            {
                _582 = clearcoatRoughnessTexture.sample(specularSampler, _550);
            }
            else
            {
                _582 = _574;
            }
            float4 _590;
            if (_558 == 3u)
            {
                _590 = clearcoatRoughnessTexture.sample(iridescenceSampler, _550);
            }
            else
            {
                _590 = _582;
            }
            float4 _598;
            if (_558 == 4u)
            {
                _598 = clearcoatRoughnessTexture.sample(anisotropySampler, _550);
            }
            else
            {
                _598 = _590;
            }
            _599 = _598;
        }
        float2 _605 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _618 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _605) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _605) + MaterialExt.uvTransformExt[5u].z);
        float4 _667;
        if (_482)
        {
            _667 = clearcoatNormalTexture.sample(clearcoatSampler, _618);
        }
        else
        {
            uint _626 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _634;
            if (_626 == 0u)
            {
                _634 = clearcoatNormalTexture.sample(clearcoatSampler, _618);
            }
            else
            {
                _634 = float4(0.0);
            }
            float4 _642;
            if (_626 == 1u)
            {
                _642 = clearcoatNormalTexture.sample(sheenSampler, _618);
            }
            else
            {
                _642 = _634;
            }
            float4 _650;
            if (_626 == 2u)
            {
                _650 = clearcoatNormalTexture.sample(specularSampler, _618);
            }
            else
            {
                _650 = _642;
            }
            float4 _658;
            if (_626 == 3u)
            {
                _658 = clearcoatNormalTexture.sample(iridescenceSampler, _618);
            }
            else
            {
                _658 = _650;
            }
            float4 _666;
            if (_626 == 4u)
            {
                _666 = clearcoatNormalTexture.sample(anisotropySampler, _618);
            }
            else
            {
                _666 = _658;
            }
            _667 = _666;
        }
        float2 _673 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _686 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _673) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _673) + MaterialExt.uvTransformExt[7u].z);
        float4 _735;
        if (_482)
        {
            _735 = sheenColorTexture.sample(sheenSampler, _686);
        }
        else
        {
            uint _694 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _702;
            if (_694 == 0u)
            {
                _702 = sheenColorTexture.sample(clearcoatSampler, _686);
            }
            else
            {
                _702 = float4(0.0);
            }
            float4 _710;
            if (_694 == 1u)
            {
                _710 = sheenColorTexture.sample(sheenSampler, _686);
            }
            else
            {
                _710 = _702;
            }
            float4 _718;
            if (_694 == 2u)
            {
                _718 = sheenColorTexture.sample(specularSampler, _686);
            }
            else
            {
                _718 = _710;
            }
            float4 _726;
            if (_694 == 3u)
            {
                _726 = sheenColorTexture.sample(iridescenceSampler, _686);
            }
            else
            {
                _726 = _718;
            }
            float4 _734;
            if (_694 == 4u)
            {
                _734 = sheenColorTexture.sample(anisotropySampler, _686);
            }
            else
            {
                _734 = _726;
            }
            _735 = _734;
        }
        float2 _741 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _754 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _741) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _741) + MaterialExt.uvTransformExt[9u].z);
        float4 _803;
        if (_482)
        {
            _803 = sheenRoughnessTexture.sample(sheenSampler, _754);
        }
        else
        {
            uint _762 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _770;
            if (_762 == 0u)
            {
                _770 = sheenRoughnessTexture.sample(clearcoatSampler, _754);
            }
            else
            {
                _770 = float4(0.0);
            }
            float4 _778;
            if (_762 == 1u)
            {
                _778 = sheenRoughnessTexture.sample(sheenSampler, _754);
            }
            else
            {
                _778 = _770;
            }
            float4 _786;
            if (_762 == 2u)
            {
                _786 = sheenRoughnessTexture.sample(specularSampler, _754);
            }
            else
            {
                _786 = _778;
            }
            float4 _794;
            if (_762 == 3u)
            {
                _794 = sheenRoughnessTexture.sample(iridescenceSampler, _754);
            }
            else
            {
                _794 = _786;
            }
            float4 _802;
            if (_762 == 4u)
            {
                _802 = sheenRoughnessTexture.sample(anisotropySampler, _754);
            }
            else
            {
                _802 = _794;
            }
            _803 = _802;
        }
        float2 _809 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _822 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _809) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _809) + MaterialExt.uvTransformExt[11u].z);
        float4 _871;
        if (_482)
        {
            _871 = specularTexture.sample(specularSampler, _822);
        }
        else
        {
            uint _830 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _838;
            if (_830 == 0u)
            {
                _838 = specularTexture.sample(clearcoatSampler, _822);
            }
            else
            {
                _838 = float4(0.0);
            }
            float4 _846;
            if (_830 == 1u)
            {
                _846 = specularTexture.sample(sheenSampler, _822);
            }
            else
            {
                _846 = _838;
            }
            float4 _854;
            if (_830 == 2u)
            {
                _854 = specularTexture.sample(specularSampler, _822);
            }
            else
            {
                _854 = _846;
            }
            float4 _862;
            if (_830 == 3u)
            {
                _862 = specularTexture.sample(iridescenceSampler, _822);
            }
            else
            {
                _862 = _854;
            }
            float4 _870;
            if (_830 == 4u)
            {
                _870 = specularTexture.sample(anisotropySampler, _822);
            }
            else
            {
                _870 = _862;
            }
            _871 = _870;
        }
        float2 _877 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _890 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _877) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _877) + MaterialExt.uvTransformExt[13u].z);
        float4 _939;
        if (_482)
        {
            _939 = specularColorTexture.sample(specularSampler, _890);
        }
        else
        {
            uint _898 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _906;
            if (_898 == 0u)
            {
                _906 = specularColorTexture.sample(clearcoatSampler, _890);
            }
            else
            {
                _906 = float4(0.0);
            }
            float4 _914;
            if (_898 == 1u)
            {
                _914 = specularColorTexture.sample(sheenSampler, _890);
            }
            else
            {
                _914 = _906;
            }
            float4 _922;
            if (_898 == 2u)
            {
                _922 = specularColorTexture.sample(specularSampler, _890);
            }
            else
            {
                _922 = _914;
            }
            float4 _930;
            if (_898 == 3u)
            {
                _930 = specularColorTexture.sample(iridescenceSampler, _890);
            }
            else
            {
                _930 = _922;
            }
            float4 _938;
            if (_898 == 4u)
            {
                _938 = specularColorTexture.sample(anisotropySampler, _890);
            }
            else
            {
                _938 = _930;
            }
            _939 = _938;
        }
        float2 _945 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _958 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _945) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _945) + MaterialExt.uvTransformExt[15u].z);
        float4 _1007;
        if (_482)
        {
            _1007 = iridescenceTexture.sample(iridescenceSampler, _958);
        }
        else
        {
            uint _966 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _974;
            if (_966 == 0u)
            {
                _974 = iridescenceTexture.sample(clearcoatSampler, _958);
            }
            else
            {
                _974 = float4(0.0);
            }
            float4 _982;
            if (_966 == 1u)
            {
                _982 = iridescenceTexture.sample(sheenSampler, _958);
            }
            else
            {
                _982 = _974;
            }
            float4 _990;
            if (_966 == 2u)
            {
                _990 = iridescenceTexture.sample(specularSampler, _958);
            }
            else
            {
                _990 = _982;
            }
            float4 _998;
            if (_966 == 3u)
            {
                _998 = iridescenceTexture.sample(iridescenceSampler, _958);
            }
            else
            {
                _998 = _990;
            }
            float4 _1006;
            if (_966 == 4u)
            {
                _1006 = iridescenceTexture.sample(anisotropySampler, _958);
            }
            else
            {
                _1006 = _998;
            }
            _1007 = _1006;
        }
        float2 _1013 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1026 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _1013) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _1013) + MaterialExt.uvTransformExt[17u].z);
        float4 _1075;
        if (_482)
        {
            _1075 = iridescenceThicknessTexture.sample(iridescenceSampler, _1026);
        }
        else
        {
            uint _1034 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1042;
            if (_1034 == 0u)
            {
                _1042 = iridescenceThicknessTexture.sample(clearcoatSampler, _1026);
            }
            else
            {
                _1042 = float4(0.0);
            }
            float4 _1050;
            if (_1034 == 1u)
            {
                _1050 = iridescenceThicknessTexture.sample(sheenSampler, _1026);
            }
            else
            {
                _1050 = _1042;
            }
            float4 _1058;
            if (_1034 == 2u)
            {
                _1058 = iridescenceThicknessTexture.sample(specularSampler, _1026);
            }
            else
            {
                _1058 = _1050;
            }
            float4 _1066;
            if (_1034 == 3u)
            {
                _1066 = iridescenceThicknessTexture.sample(iridescenceSampler, _1026);
            }
            else
            {
                _1066 = _1058;
            }
            float4 _1074;
            if (_1034 == 4u)
            {
                _1074 = iridescenceThicknessTexture.sample(anisotropySampler, _1026);
            }
            else
            {
                _1074 = _1066;
            }
            _1075 = _1074;
        }
        float2 _1081 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1094 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1081) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1081) + MaterialExt.uvTransformExt[19u].z);
        float4 _1143;
        if (_482)
        {
            _1143 = anisotropyTexture.sample(anisotropySampler, _1094);
        }
        else
        {
            uint _1102 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1110;
            if (_1102 == 0u)
            {
                _1110 = anisotropyTexture.sample(clearcoatSampler, _1094);
            }
            else
            {
                _1110 = float4(0.0);
            }
            float4 _1118;
            if (_1102 == 1u)
            {
                _1118 = anisotropyTexture.sample(sheenSampler, _1094);
            }
            else
            {
                _1118 = _1110;
            }
            float4 _1126;
            if (_1102 == 2u)
            {
                _1126 = anisotropyTexture.sample(specularSampler, _1094);
            }
            else
            {
                _1126 = _1118;
            }
            float4 _1134;
            if (_1102 == 3u)
            {
                _1134 = anisotropyTexture.sample(iridescenceSampler, _1094);
            }
            else
            {
                _1134 = _1126;
            }
            float4 _1142;
            if (_1102 == 4u)
            {
                _1142 = anisotropyTexture.sample(anisotropySampler, _1094);
            }
            else
            {
                _1142 = _1134;
            }
            _1143 = _1142;
        }
        float2 _1149 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1162 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1149) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1149) + MaterialExt.uvTransformExt[29u].z);
        float4 _1211;
        if (_482)
        {
            _1211 = retroreflectionTexture.sample(anisotropySampler, _1162);
        }
        else
        {
            uint _1170 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1178;
            if (_1170 == 0u)
            {
                _1178 = retroreflectionTexture.sample(clearcoatSampler, _1162);
            }
            else
            {
                _1178 = float4(0.0);
            }
            float4 _1186;
            if (_1170 == 1u)
            {
                _1186 = retroreflectionTexture.sample(sheenSampler, _1162);
            }
            else
            {
                _1186 = _1178;
            }
            float4 _1194;
            if (_1170 == 2u)
            {
                _1194 = retroreflectionTexture.sample(specularSampler, _1162);
            }
            else
            {
                _1194 = _1186;
            }
            float4 _1202;
            if (_1170 == 3u)
            {
                _1202 = retroreflectionTexture.sample(iridescenceSampler, _1162);
            }
            else
            {
                _1202 = _1194;
            }
            float4 _1210;
            if (_1170 == 4u)
            {
                _1210 = retroreflectionTexture.sample(anisotropySampler, _1162);
            }
            else
            {
                _1210 = _1202;
            }
            _1211 = _1210;
        }
        float2 _1218 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1233 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1218) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1218) + Material.uvTransform[7u].z));
        float3 _1250;
        if (Material.materialFlags2.x != 0u)
        {
            _1250 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1250 = float3(0.039999999105930328369140625);
        }
        bool _1252 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1276;
        float3 _1277;
        if (_1252)
        {
            float3 _1268;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1268 = MaterialExt.sheen.xyz * _735.xyz;
            }
            else
            {
                _1268 = MaterialExt.sheen.xyz;
            }
            float _1275;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1275 = MaterialExt.sheen.w * _803.w;
            }
            else
            {
                _1275 = MaterialExt.sheen.w;
            }
            _1276 = _1275;
            _1277 = _1268;
        }
        else
        {
            _1276 = 0.0;
            _1277 = float3(0.0);
        }
        bool _1279 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1331;
        float3 _1332;
        float _1333;
        if (_1279)
        {
            float _1295;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1295 = MaterialExt.clearcoat.x * _531.x;
            }
            else
            {
                _1295 = MaterialExt.clearcoat.x;
            }
            float _1302;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1302 = MaterialExt.clearcoat.y * _599.y;
            }
            else
            {
                _1302 = MaterialExt.clearcoat.y;
            }
            float3 _1329;
            do
            {
                bool _1310;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1310 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1310 = false;
                }
                if (_1310)
                {
                    float3 _1320 = fast::normalize(((_667.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1329 = ((_377 * _1320.x) + (_376 * _1320.y)) + (_378 * _1320.z);
                    break;
                }
                _1329 = _378;
                break;
            } while(false);
            _1331 = _1295;
            _1332 = _1329;
            _1333 = fast::clamp(_1302, 0.0, 1.0);
        }
        else
        {
            _1331 = 0.0;
            _1332 = _378;
            _1333 = 0.0;
        }
        bool3 _1334 = bool3(_1279);
        float3 _1367;
        float3 _1368;
        float _1369;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1348;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1347 = float4(1.0);
                _1347.w = _871.w;
                _1348 = _1347;
            }
            else
            {
                _1348 = float4(1.0);
            }
            float4 _1354;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1354 = float4(_939.x, _939.y, _939.z, _1348.w);
            }
            else
            {
                _1354 = _1348;
            }
            float _1365 = MaterialExt.specular.w * _1354.w;
            _1367 = precise::min((_1250 * MaterialExt.specular.xyz) * _1354.xyz, float3(1.0));
            _1368 = float3(_1365);
            _1369 = _1365;
        }
        else
        {
            _1367 = _1250;
            _1368 = float3(1.0);
            _1369 = 1.0;
        }
        bool _1371 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _1398;
        float _1399;
        float _1400;
        if (_1371)
        {
            float _1388;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _1388 = MaterialExt.iridescence.x * _1007.x;
            }
            else
            {
                _1388 = MaterialExt.iridescence.x;
            }
            float _1397;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _1397 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1075.y);
            }
            else
            {
                _1397 = MaterialExt.iridescence.w;
            }
            _1398 = _1388;
            _1399 = MaterialExt.iridescence.y;
            _1400 = _1397;
        }
        else
        {
            _1398 = 0.0;
            _1399 = 1.2999999523162841796875;
            _1400 = 0.0;
        }
        bool _1402 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _1444;
        float3 _1445;
        float _1446;
        if (_1402)
        {
            float2 _1415;
            float _1416;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _1415 = (_1143.xy * 2.0) - float2(1.0);
                _1416 = _1143.z;
            }
            else
            {
                _1415 = float2(1.0, 0.0);
                _1416 = 1.0;
            }
            float _1419 = cos(MaterialExt.anisotropy.y);
            float _1420 = sin(MaterialExt.anisotropy.y);
            float3 _1430 = fast::normalize(float3((_1419 * _1415.x) - (_1420 * _1415.y), (_1420 * _1415.x) + (_1419 * _1415.y), 0.0));
            float3 _1438 = ((_377 * _1430.x) + (_376 * _1430.y)) + (_428 * _1430.z);
            _1444 = _1438;
            _1445 = cross(_378, _1438);
            _1446 = fast::clamp(MaterialExt.anisotropy.x * _1416, 0.0, 1.0);
        }
        else
        {
            _1444 = _377;
            _1445 = _376;
            _1446 = 0.0;
        }
        float _1462;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _1461;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _1461 = MaterialExt.retroreflection.x * _1211.x;
            }
            else
            {
                _1461 = MaterialExt.retroreflection.x;
            }
            _1462 = _1461;
        }
        else
        {
            _1462 = 0.0;
        }
        float _1463 = fast::clamp(fast::clamp(Material.pbrParams.y * _450.y, 0.0, 1.0), 0.0, 1.0);
        float _1465 = _1463 * _1463;
        float _1466 = dot(_428, _345);
        float _1467 = fast::clamp(_1466, 0.0, 1.0);
        float3 _1741;
        float3 _1742;
        float _1743;
        if (_1371)
        {
            float _1473;
            float _1479;
            bool _1480;
            float3 _1608;
            do
            {
                _1473 = mix(1.0, _1399, smoothstep(0.0, 0.02999999932944774627685546875, _1400));
                _1479 = 1.0 - ((1.0 / (_1473 * _1473)) * (1.0 - (_1467 * _1467)));
                _1480 = _1479 < 0.0;
                if (_1480)
                {
                    _1608 = float3(1.0);
                    break;
                }
                float _1483 = sqrt(_1479);
                float _1486 = (_1473 - 1.0) / (_1473 + 1.0);
                float _1487 = _1486 * _1486;
                float _1489 = fast::clamp(1.0 - _1467, 0.0, 1.0);
                float _1490 = _1489 * _1489;
                float _1495 = _1487 + ((1.0 - _1487) * ((_1489 * _1490) * _1490));
                float _1496 = 1.0 - _1495;
                bool _1497 = _1473 < 1.0;
                float _1499 = 0.0;
                float _1500 = 3.1415927410125732421875;
                float3 _1503 = sqrt(fast::clamp(_1367, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1506 = (float3(1.0) + _1503) / (float3(1.0) - _1503);
                float3 _1507 = float3(_1473);
                float3 _1510 = (_1506 - _1507) / (_1506 + _1507);
                float3 _1511 = _1510 * _1510;
                float _1513 = fast::clamp(1.0 - _1483, 0.0, 1.0);
                float _1514 = _1513 * _1513;
                float3 _1519 = _1511 + ((float3(1.0) - _1511) * ((_1513 * _1514) * _1514));
                float3 _1523 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1506.x < _1473));
                float3 _1529;
                if (_1506.y < _1473)
                {
                    float3 _1528 = _1523;
                    _1528.y = 3.1415927410125732421875;
                    _1529 = _1528;
                }
                else
                {
                    _1529 = _1523;
                }
                float3 _1535;
                if (_1506.z < _1473)
                {
                    float3 _1534 = _1529;
                    _1534.z = 3.1415927410125732421875;
                    _1535 = _1534;
                }
                else
                {
                    _1535 = _1529;
                }
                float _1538 = ((2.0 * _1473) * _1400) * _1483;
                float3 _1540 = float3(_1497 ? 0.0 : 3.1415927410125732421875) + _1535;
                float3 _1542 = fast::clamp(_1519 * _1495, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1543 = sqrt(_1542);
                float3 _1547 = (_1519 * (_1496 * _1496)) / (float3(1.0) - _1542);
                float3 _1552 = (_1547 - float3(_1496)) * _1543;
                float3 _1553 = _1540 * 1.0;
                float _1559 = _1538 * _1538;
                float3 _1563 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1538 * 6.2831850833333646733080968260765e-09)) + _1553)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1559 * (-3.9478415652677374052086090028268e-17)));
                _1563.x = _1563.x + ((1.6440829142538859741762280464172e-08 * cos((_1538 * 0.014073706232011318206787109375) + _1553.x)) * exp(_1559 * (-1.7876617164347408106550574302673e-07)));
                float3 _1581 = _1540 * 2.0;
                float3 _1590 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1538 * 1.2566370166666729346616193652153e-08)) + _1581)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1559 * (-1.5791366261070949620834436011307e-16)));
                _1590.x = _1590.x + ((1.6440829142538859741762280464172e-08 * cos((_1538 * 0.02814741246402263641357421875) + _1581.x)) * exp(_1559 * (-7.1506468657389632426202297210693e-07)));
                _1608 = precise::max(((float3(_1495) + _1547) + (_1552 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1563 * float3(9358914.0))) * 2.0))) + ((_1552 * _1543) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1590 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1738;
            do
            {
                if (_1480)
                {
                    _1738 = float3(1.0);
                    break;
                }
                float _1613 = sqrt(_1479);
                float _1616 = (_1473 - 1.0) / (_1473 + 1.0);
                float _1617 = _1616 * _1616;
                float _1619 = fast::clamp(1.0 - _1467, 0.0, 1.0);
                float _1620 = _1619 * _1619;
                float _1625 = _1617 + ((1.0 - _1617) * ((_1619 * _1620) * _1620));
                float _1626 = 1.0 - _1625;
                bool _1627 = _1473 < 1.0;
                float _1629 = 0.0;
                float _1630 = 3.1415927410125732421875;
                float3 _1633 = sqrt(fast::clamp(_340.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1636 = (float3(1.0) + _1633) / (float3(1.0) - _1633);
                float3 _1637 = float3(_1473);
                float3 _1640 = (_1636 - _1637) / (_1636 + _1637);
                float3 _1641 = _1640 * _1640;
                float _1643 = fast::clamp(1.0 - _1613, 0.0, 1.0);
                float _1644 = _1643 * _1643;
                float3 _1649 = _1641 + ((float3(1.0) - _1641) * ((_1643 * _1644) * _1644));
                float3 _1653 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1636.x < _1473));
                float3 _1659;
                if (_1636.y < _1473)
                {
                    float3 _1658 = _1653;
                    _1658.y = 3.1415927410125732421875;
                    _1659 = _1658;
                }
                else
                {
                    _1659 = _1653;
                }
                float3 _1665;
                if (_1636.z < _1473)
                {
                    float3 _1664 = _1659;
                    _1664.z = 3.1415927410125732421875;
                    _1665 = _1664;
                }
                else
                {
                    _1665 = _1659;
                }
                float _1668 = ((2.0 * _1473) * _1400) * _1613;
                float3 _1670 = float3(_1627 ? 0.0 : 3.1415927410125732421875) + _1665;
                float3 _1672 = fast::clamp(_1649 * _1625, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1673 = sqrt(_1672);
                float3 _1677 = (_1649 * (_1626 * _1626)) / (float3(1.0) - _1672);
                float3 _1682 = (_1677 - float3(_1626)) * _1673;
                float3 _1683 = _1670 * 1.0;
                float _1689 = _1668 * _1668;
                float3 _1693 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1668 * 6.2831850833333646733080968260765e-09)) + _1683)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1689 * (-3.9478415652677374052086090028268e-17)));
                _1693.x = _1693.x + ((1.6440829142538859741762280464172e-08 * cos((_1668 * 0.014073706232011318206787109375) + _1683.x)) * exp(_1689 * (-1.7876617164347408106550574302673e-07)));
                float3 _1711 = _1670 * 2.0;
                float3 _1720 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1668 * 1.2566370166666729346616193652153e-08)) + _1711)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1689 * (-1.5791366261070949620834436011307e-16)));
                _1720.x = _1720.x + ((1.6440829142538859741762280464172e-08 * cos((_1668 * 0.02814741246402263641357421875) + _1711.x)) * exp(_1689 * (-7.1506468657389632426202297210693e-07)));
                _1738 = precise::max(((float3(_1625) + _1677) + (_1682 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1693 * float3(9358914.0))) * 2.0))) + ((_1682 * _1673) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1720 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1741 = _1738;
            _1742 = _1608;
            _1743 = (_1400 == 0.0) ? 0.0 : _1398;
        }
        else
        {
            _1741 = float3(0.0);
            _1742 = float3(0.0);
            _1743 = _1398;
        }
        float3 _1756;
        if (_1279)
        {
            float3 _1748 = float3(0.959999978542327880859375);
            float3 _1749 = float3(1.0);
            _1756 = select(float3(0.0), float3(0.039999999105930328369140625), _1334) + (select(float3(1.0), float3(0.959999978542327880859375), _1334) * powr(fast::clamp(1.0 - fast::clamp(dot(_1332, _345), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1756 = float3(0.0);
        }
        float3x3 _1768 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _1771 = irradianceEnvTexture.sample(envSampler, (_428 * _1768));
        float3 _1776 = (_1771.xyz * Frame.iblParams.y) * _340.xyz;
        float2 _1778 = fast::clamp(float2(_1467, _1463), float2(0.0), float2(1.0));
        float4 _1782 = brdfLutTexture.sample(brdfLutSampler, _1778);
        float _1783 = 1.0 - _1463;
        float3 _1784 = float3(_1783);
        float _1787 = 1.0 - _1467;
        float _1788 = powr(_1787, 5.0);
        float _1791 = _1782.x;
        float _1793 = _1782.y;
        float3 _1796 = (((_340.xyz + ((precise::max(_1784, _340.xyz) - _340.xyz) * _1788)) * _1791) + float3(_1793)) * 1.0;
        float _1798 = 1.0 - (_1791 + _1793);
        float3 _1799 = float3(1.0) - _340.xyz;
        float3 _1802 = (_340.xyz + (_1799 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1808 = _1796 + (((_1796 * _1798) * _1802) / (float3(1.0) - (_1802 * _1798)));
        float4 _1812 = brdfLutTexture.sample(brdfLutSampler, _1778);
        float _1817 = _1812.x;
        float _1819 = _1812.y;
        float3 _1822 = (((_1367 + ((precise::max(_1784, _1367) - _1367) * _1788)) * _1817) + float3(_1819)) * _1369;
        float _1824 = 1.0 - (_1817 + _1819);
        float3 _1828 = (_1367 + ((float3(1.0) - _1367) * float3(0.0476190485060214996337890625))) * _1369;
        float3 _1834 = _1822 + (((_1822 * _1824) * _1828) / (float3(1.0) - (_1828 * _1824)));
        float3 _1878;
        if (_1402)
        {
            float _1841 = 1.0 - (_1446 * _1783);
            _1878 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_345, fast::normalize(mix(cross(cross(_1445, _345), _1445), _428, float3(((_1841 * _1841) * _1841) * _1841))))) * _1768), level(_1463 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1878 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_345, _428)) * _1768), level(_1463 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _1879 = _1808 * _1878;
        float3 _1880 = mix(_1776, _1878, _1834);
        float3 _1896;
        float3 _1897;
        if (_1371)
        {
            float3 _1884 = float3(_1743);
            _1896 = mix(_1880, (_1776 * (1.0 - precise::max(_1742.x, precise::max(_1742.y, _1742.z)))) + (_1742 * _1878), _1884);
            _1897 = mix(_1879, _1878 * _1741, _1884);
        }
        else
        {
            _1896 = _1880;
            _1897 = _1879;
        }
        bool _1898 = _1462 != 0.0;
        float3 _1970;
        float3 _1971;
        if (_1898)
        {
            float3 _1903 = ((_428 * 2.0) * _1466) - _345;
            float3 _1947;
            if (_1402)
            {
                float _1910 = 1.0 - (_1446 * _1783);
                _1947 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1903, fast::normalize(mix(cross(cross(_1445, _1903), _1445), _428, float3(((_1910 * _1910) * _1910) * _1910))))) * _1768), level(_1463 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _1947 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1903, _428)) * _1768), level(_1463 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _1948 = _1808 * _1947;
            float3 _1949 = mix(_1776, _1947, _1834);
            float3 _1965;
            float3 _1966;
            if (_1371)
            {
                float3 _1953 = float3(_1743);
                _1965 = mix(_1949, (_1776 * (1.0 - precise::max(_1742.x, precise::max(_1742.y, _1742.z)))) + (_1742 * _1947), _1953);
                _1966 = mix(_1948, _1947 * _1741, _1953);
            }
            else
            {
                _1965 = _1949;
                _1966 = _1948;
            }
            float3 _1967 = float3(_1462);
            _1970 = mix(_1897, _1966, _1967);
            _1971 = mix(_1896, _1965, _1967);
        }
        else
        {
            _1970 = _1897;
            _1971 = _1896;
        }
        float3 _1989;
        if (_1279)
        {
            _1989 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_345, _1332)) * _1768), level(_1333 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1989 = float3(0.0);
        }
        float _2028;
        float3 _2029;
        if (_1252)
        {
            float2 _1999 = float2(_1467, _1276);
            _2028 = 1.0 - (precise::max(precise::max(_1277.x, _1277.y), _1277.z) * sheenELutTexture.sample(brdfLutSampler, _1999, level(0.0)).x);
            _2029 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_345, _428)) * _1768), level(_1276 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1277) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_1999, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _2028 = 1.0;
            _2029 = float3(0.0);
        }
        float3 _2030 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _450.z, 0.0, 1.0), 0.0, 1.0));
        float3 _2034 = _1756 * (_1279 ? _1331 : 0.0);
        float3 _2041 = mix(_2029 + (mix(_1971, _1970, _2030) * _2028), _1989, _2034) * (1.0 + (Material.pbrParams.w * (_1233.x - 1.0)));
        float3 _2875;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _2050 = ((_428 * 2.0) * _1466) - _345;
            bool _2056 = (Frame.featureFlags.x & 4u) != 0u;
            uint2 _2100;
            if (_2056)
            {
                uint2 _2074 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                _2100 = clusterCells._m0[_2074.x + (Frame.clusterDim.x * (_2074.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
            }
            else
            {
                _2100 = uint2(0u, min(Lights.lightInfo.x, 64u));
            }
            float3 _2102;
            _2102 = float3(0.0);
            float3 _2103;
            for (uint _2105 = 0u; _2105 < _2100.y; _2102 = _2103, _2105++)
            {
                uint _2112 = _2100.x + _2105;
                float4 _2142;
                float4 _2143;
                float4 _2144;
                float4 _2145;
                if (_2056)
                {
                    uint _2118 = 4u * clusterIndices._m0[_2112];
                    _2142 = clusterLights._m0[_2118];
                    _2143 = clusterLights._m0[_2118 + 1u];
                    _2144 = clusterLights._m0[_2118 + 2u];
                    _2145 = clusterLights._m0[_2118 + 3u];
                }
                else
                {
                    uint _2130 = 4u * _2112;
                    _2142 = Lights.lights[_2130];
                    _2143 = Lights.lights[_2130 + 1u];
                    _2144 = Lights.lights[_2130 + 2u];
                    _2145 = Lights.lights[_2130 + 3u];
                }
                uint _2147 = uint(_2145.y);
                bool _2148 = _2147 != 0u;
                float3 _2156;
                if (_2148)
                {
                    _2156 = _2144.xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _2156 = -_2142.xyz;
                }
                float3 _2157 = fast::normalize(_2156);
                float3 _2159 = fast::normalize(_2157 + _345);
                float _2161 = fast::clamp(dot(_428, _2157), 0.0, 1.0);
                float _2162 = dot(_428, _2159);
                float _2163 = fast::clamp(_2162, 0.0, 1.0);
                float _2183;
                if (_2148)
                {
                    float _2167 = length(_2156);
                    float _2182;
                    do
                    {
                        if (_2142.w <= 0.0)
                        {
                            _2182 = 1.0 / powr(_2167, 2.0);
                            break;
                        }
                        _2182 = precise::max(precise::min(1.0 - powr(_2167 / _2142.w, 4.0), 1.0), 0.0) / powr(_2167, 2.0);
                        break;
                    } while(false);
                    _2183 = _2182;
                }
                else
                {
                    _2183 = 1.0;
                }
                float _2207;
                if (_2147 == 2u)
                {
                    float _2206;
                    do
                    {
                        float _2195 = dot(fast::normalize(_2142.xyz), fast::normalize(-_2156));
                        if (_2195 > _2145.x)
                        {
                            if (_2195 < _2144.w)
                            {
                                float _2204 = (_2195 - _2145.x) / (_2144.w - _2145.x);
                                _2206 = _2204 * _2204;
                                break;
                            }
                            _2206 = 1.0;
                            break;
                        }
                        _2206 = 0.0;
                        break;
                    } while(false);
                    _2207 = _2206;
                }
                else
                {
                    _2207 = 1.0;
                }
                float3 _2212 = _2143.xyz * ((_2183 * _2207) * _2143.w);
                float3 _2213 = _2212 * _2161;
                float3 _2215 = _2213 * (_340.xyz * float3(0.3183098733425140380859375));
                float3 _2218 = _1367 * _1369;
                float3 _2220 = _1368 - _2218;
                float _2223 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_345, _2159), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _2230 = Lights.lightInfo.y != 0u;
                float3 _2305;
                if (_2230)
                {
                    float3 _2304;
                    if (_1402)
                    {
                        float _2236 = precise::max(_1465, 0.00202500005252659320831298828125);
                        float _2238 = mix(_2236, 1.0, _1446 * _1446);
                        float _2239 = precise::min(_2236, 1.0);
                        float _2260 = _2238 * _2239;
                        float3 _2264 = float3(_2239 * dot(_1444, _2159), _2238 * dot(_1445, _2159), _2260 * fast::clamp(_2162, 0.001000000047497451305389404296875, 1.0));
                        float _2266 = _2260 / dot(_2264, _2264);
                        _2304 = _2213 * float3(fast::clamp(0.5 / ((_2161 * length(float3(_2238 * dot(_1444, _345), _2239 * dot(_1445, _345), _1466))) + (_1466 * length(float3(_2238 * dot(_1444, _2157), _2239 * dot(_1445, _2157), _2161)))), 0.0, 1.0) * (((_2260 * _2266) * _2266) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _2276;
                        float _2273 = precise::max(_1465, 0.00202500005252659320831298828125);
                        float _2293;
                        do
                        {
                            _2276 = _2273 * _2273;
                            float _2278 = 1.0 - _2276;
                            float _2288 = (_2161 * sqrt(((_1467 * _1467) * _2278) + _2276)) + (_1467 * sqrt(((_2161 * _2161) * _2278) + _2276));
                            if (_2288 > 0.0)
                            {
                                _2293 = 0.5 / _2288;
                                break;
                            }
                            _2293 = 0.0;
                            break;
                        } while(false);
                        float _2297 = ((_2163 * _2163) * (_2276 - 1.0)) + 1.0;
                        _2304 = _2213 * float3(_2293 * (_2276 / ((3.1415927410125732421875 * _2297) * _2297)));
                    }
                    _2305 = _2304;
                }
                else
                {
                    _2305 = float3(0.0);
                }
                float3 _2306 = (_340.xyz + (_1799 * _2223)) * _2305;
                float3 _2307 = mix(_2215, _2305, _2218 + (_2220 * _2223));
                float3 _2323;
                float3 _2324;
                if (_1371)
                {
                    float3 _2311 = float3(_1743);
                    _2323 = mix(_2307, (_2215 * (1.0 - precise::max(_1742.x, precise::max(_1742.y, _1742.z)))) + (_1742 * _2305), _2311);
                    _2324 = mix(_2306, _2305 * _1741, _2311);
                }
                else
                {
                    _2323 = _2307;
                    _2324 = _2306;
                }
                float3 _2440;
                float3 _2441;
                if (_1898)
                {
                    float3 _2328 = fast::normalize(_2157 + _2050);
                    float _2329 = dot(_428, _2050);
                    float _2330 = fast::clamp(_2329, 0.0, 1.0);
                    float _2331 = dot(_428, _2328);
                    float _2332 = fast::clamp(_2331, 0.0, 1.0);
                    float _2338 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_2050, _2328), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _2417;
                    if (_2230)
                    {
                        float3 _2416;
                        if (_1402)
                        {
                            float _2348 = precise::max(_1465, 0.00202500005252659320831298828125);
                            float _2350 = mix(_2348, 1.0, _1446 * _1446);
                            float _2351 = precise::min(_2348, 1.0);
                            float _2372 = _2350 * _2351;
                            float3 _2376 = float3(_2351 * dot(_1444, _2328), _2350 * dot(_1445, _2328), _2372 * fast::clamp(_2331, 0.001000000047497451305389404296875, 1.0));
                            float _2378 = _2372 / dot(_2376, _2376);
                            _2416 = _2213 * float3(fast::clamp(0.5 / ((_2161 * length(float3(_2350 * dot(_1444, _2050), _2351 * dot(_1445, _2050), _2329))) + (_2329 * length(float3(_2350 * dot(_1444, _2157), _2351 * dot(_1445, _2157), _2161)))), 0.0, 1.0) * (((_2372 * _2378) * _2378) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _2388;
                            float _2385 = precise::max(_1465, 0.00202500005252659320831298828125);
                            float _2405;
                            do
                            {
                                _2388 = _2385 * _2385;
                                float _2390 = 1.0 - _2388;
                                float _2400 = (_2161 * sqrt(((_2330 * _2330) * _2390) + _2388)) + (_2330 * sqrt(((_2161 * _2161) * _2390) + _2388));
                                if (_2400 > 0.0)
                                {
                                    _2405 = 0.5 / _2400;
                                    break;
                                }
                                _2405 = 0.0;
                                break;
                            } while(false);
                            float _2409 = ((_2332 * _2332) * (_2388 - 1.0)) + 1.0;
                            _2416 = _2213 * float3(_2405 * (_2388 / ((3.1415927410125732421875 * _2409) * _2409)));
                        }
                        _2417 = _2416;
                    }
                    else
                    {
                        _2417 = float3(0.0);
                    }
                    float3 _2418 = (_340.xyz + (_1799 * _2338)) * _2417;
                    float3 _2419 = mix(_2215, _2417, _2218 + (_2220 * _2338));
                    float3 _2435;
                    float3 _2436;
                    if (_1371)
                    {
                        float3 _2423 = float3(_1743);
                        _2435 = mix(_2419, (_2215 * (1.0 - precise::max(_1742.x, precise::max(_1742.y, _1742.z)))) + (_1742 * _2417), _2423);
                        _2436 = mix(_2418, _2417 * _1741, _2423);
                    }
                    else
                    {
                        _2435 = _2419;
                        _2436 = _2418;
                    }
                    float3 _2437 = float3(_1462);
                    _2440 = mix(_2324, _2436, _2437);
                    _2441 = mix(_2323, _2435, _2437);
                }
                else
                {
                    _2440 = _2324;
                    _2441 = _2323;
                }
                float3 _2483;
                if (_1279)
                {
                    float _2454;
                    float _2445 = fast::clamp(dot(_1332, _2157), 0.0, 1.0);
                    float _2447 = fast::clamp(dot(_1332, _345), 0.0, 1.0);
                    float _2449 = fast::clamp(dot(_1332, _2159), 0.0, 1.0);
                    float _2451 = precise::max(_1333 * _1333, 0.00202500005252659320831298828125);
                    float _2471;
                    do
                    {
                        _2454 = _2451 * _2451;
                        float _2456 = 1.0 - _2454;
                        float _2466 = (_2445 * sqrt(((_2447 * _2447) * _2456) + _2454)) + (_2447 * sqrt(((_2445 * _2445) * _2456) + _2454));
                        if (_2466 > 0.0)
                        {
                            _2471 = 0.5 / _2466;
                            break;
                        }
                        _2471 = 0.0;
                        break;
                    } while(false);
                    float _2475 = ((_2449 * _2449) * (_2454 - 1.0)) + 1.0;
                    _2483 = _2212 * (float3(_2471 * (_2454 / ((3.1415927410125732421875 * _2475) * _2475))) * _2445);
                }
                else
                {
                    _2483 = float3(0.0);
                }
                float _2622;
                float3 _2623;
                if (_1252)
                {
                    float _2486 = precise::max(_1276, 9.9999999747524270787835121154785e-07);
                    float _2487 = _2486 * _2486;
                    float _2541;
                    do
                    {
                        if (abs(_1467) < 0.5)
                        {
                            float _2502 = 1.0 - _2487;
                            float _2503 = _2502 * _2502;
                            _2541 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2503) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2503) * powr(_1467, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2503))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2503) * _1467)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2503));
                            break;
                        }
                        float _2517 = 1.0 - _2487;
                        float _2518 = _2517 * _2517;
                        float _2519 = mix(21.5473003387451171875, 25.3244991302490234375, _2518);
                        float _2520 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2518);
                        float _2521 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2518);
                        float _2522 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2518);
                        float _2523 = mix(-4.320539951324462890625, -4.859670162200927734375, _2518);
                        _2541 = exp((2.0 * (((_2519 / (1.0 + (_2520 * powr(0.5, _2521)))) + (_2522 * 0.5)) + _2523)) - (((_2519 / (1.0 + (_2520 * powr(_1787, _2521)))) + (_2522 * _1787)) + _2523));
                        break;
                    } while(false);
                    float _2589;
                    do
                    {
                        if (abs(_2161) < 0.5)
                        {
                            float _2549 = 1.0 - _2487;
                            float _2550 = _2549 * _2549;
                            _2589 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2550) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2550) * powr(_2161, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2550))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2550) * _2161)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2550));
                            break;
                        }
                        float _2564 = 1.0 - _2487;
                        float _2565 = _2564 * _2564;
                        float _2566 = mix(21.5473003387451171875, 25.3244991302490234375, _2565);
                        float _2567 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2565);
                        float _2568 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2565);
                        float _2569 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2565);
                        float _2570 = mix(-4.320539951324462890625, -4.859670162200927734375, _2565);
                        float _2579 = 1.0 - _2161;
                        _2589 = exp((2.0 * (((_2566 / (1.0 + (_2567 * powr(0.5, _2568)))) + (_2569 * 0.5)) + _2570)) - (((_2566 / (1.0 + (_2567 * powr(_2579, _2568)))) + (_2569 * _2579)) + _2570));
                        break;
                    } while(false);
                    float _2604 = precise::max(precise::max(_1277.x, _1277.y), _1277.z);
                    _2622 = precise::min(1.0 - (_2604 * sheenELutTexture.sample(brdfLutSampler, float2(_1467, _1276), level(0.0)).x), 1.0 - (_2604 * sheenELutTexture.sample(brdfLutSampler, float2(_2161, _1276), level(0.0)).x));
                    _2623 = _2212 * (((_1277 * (((2.0 + (1.0 / _2487)) * powr(1.0 - (_2163 * _2163), 0.5 / _2487)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _2541) + _2589) * ((4.0 * _1467) * _2161)), 0.0, 1.0)) * _2161);
                }
                else
                {
                    _2622 = 1.0;
                    _2623 = float3(0.0);
                }
                uint _2631 = uint(precise::max(_2145.z, 0.0));
                uint _2634 = uint(precise::max(_2145.w, 1.0));
                bool _2635 = _2145.z >= 0.0;
                uint _2702;
                bool _2703;
                if (_2147 == 0u)
                {
                    float _2644 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2646;
                    bool _2649;
                    _2646 = _2631;
                    _2649 = false;
                    bool _2650;
                    uint _2647;
                    for (uint _2651 = 0u; _2651 < _2634; _2646 = _2647, _2649 = _2650, _2651++)
                    {
                        bool _2656 = !_2649;
                        bool _2663;
                        if (_2656)
                        {
                            _2663 = _2644 <= Shadows.shadowRects[_2631 + _2651].w;
                        }
                        else
                        {
                            _2663 = false;
                        }
                        if (_2663)
                        {
                            _2647 = _2631 + _2651;
                        }
                        else
                        {
                            _2647 = _2646;
                        }
                        _2650 = _2656 ? _2663 : true;
                    }
                    _2702 = _2646;
                    _2703 = _2635 ? _2649 : false;
                }
                else
                {
                    uint _2701;
                    if (_2147 == 1u)
                    {
                        float3 _2672 = in.in_var_WORLD_POSITION - _2144.xyz;
                        float3 _2673 = abs(_2672);
                        float _2683 = _2673.x;
                        float _2684 = _2673.y;
                        bool _2690;
                        if (_2683 >= _2684)
                        {
                            _2690 = _2683 >= _2673.z;
                        }
                        else
                        {
                            _2690 = false;
                        }
                        uint _2697;
                        if (_2690)
                        {
                            _2697 = (_2672.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _2697 = (_2684 >= _2673.z) ? ((_2672.y >= 0.0) ? 2u : 3u) : ((_2672.z >= 0.0) ? 4u : 5u);
                        }
                        _2701 = _2631 + min(_2697, (_2634 - 1u));
                    }
                    else
                    {
                        _2701 = _2631;
                    }
                    _2702 = _2701;
                    _2703 = _2635;
                }
                float _2872;
                if (_2703)
                {
                    bool _2711 = Shadows.shadowParams[_2702].y > 0.5;
                    float _2721;
                    if (_2711)
                    {
                        _2721 = Shadows.shadowParams[_2702].x * precise::max(length(in.in_var_WORLD_POSITION - _2144.xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _2721 = Shadows.shadowParams[_2702].x;
                    }
                    float4 _2733 = Shadows.shadowMatrices[_2702] * float4(in.in_var_WORLD_POSITION + (_378 * (Lights.shadowInfo.x * _2721)), 1.0);
                    float _2735 = _2733.w;
                    float3 _2739 = _2733.xyz / float3(precise::max(abs(_2735), 9.9999996826552253889678874634872e-21));
                    bool _2745;
                    if (_2735 > 0.0)
                    {
                        _2745 = _2739.z >= 0.0;
                    }
                    else
                    {
                        _2745 = false;
                    }
                    bool _2750;
                    if (_2745)
                    {
                        _2750 = _2739.z <= 1.0;
                    }
                    else
                    {
                        _2750 = false;
                    }
                    bool _2756;
                    if (_2750)
                    {
                        _2756 = abs(_2739.x) <= 1.0;
                    }
                    else
                    {
                        _2756 = false;
                    }
                    bool _2762;
                    if (_2756)
                    {
                        _2762 = abs(_2739.y) <= 1.0;
                    }
                    else
                    {
                        _2762 = false;
                    }
                    float _2764 = fast::clamp(_2739.z, 0.0, 1.0);
                    float _2782;
                    do
                    {
                        if (_2711)
                        {
                            float _2771 = Shadows.shadowParams[_2702].z - Shadows.shadowParams[_2702].w;
                            _2782 = ((Shadows.shadowParams[_2702].z * Shadows.shadowParams[_2702].w) / _2771) / (_2764 + (Shadows.shadowParams[_2702].w / _2771));
                            break;
                        }
                        _2782 = Shadows.shadowParams[_2702].z + (_2764 * (Shadows.shadowParams[_2702].w - Shadows.shadowParams[_2702].z));
                        break;
                    } while(false);
                    float _2786 = _2782 - (Lights.shadowInfo.y * _2721);
                    int2 _2800 = int2(Shadows.shadowRects[_2702].xy);
                    int2 _2804 = (_2800 + int2(Shadows.shadowRects[_2702].zz)) - int2(1);
                    int2 _2807 = clamp(int2(floor(Shadows.shadowRects[_2702].xy + (float2(fast::clamp((_2739.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2739.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2702].z))), _2800, _2804);
                    int _2811 = int(Lights.lightInfo.z != 0u);
                    int _2812 = -_2811;
                    float _2814;
                    float _2817;
                    _2814 = 0.0;
                    _2817 = 0.0;
                    float _2815;
                    float _2818;
                    for (int _2819 = _2812; _2819 <= _2811; _2814 = _2815, _2817 = _2818, _2819++)
                    {
                        _2815 = _2814;
                        _2818 = _2817;
                        float _2825;
                        float _2827;
                        for (int _2828 = _2812; _2828 <= _2811; _2815 = _2825, _2818 = _2827, _2828++)
                        {
                            float4 _2845 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_2807 + int2(_2828, _2819), _2800, _2804)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _2846 = _2845.x;
                            float _2864;
                            do
                            {
                                if (_2711)
                                {
                                    float _2853 = Shadows.shadowParams[_2702].z - Shadows.shadowParams[_2702].w;
                                    _2864 = ((Shadows.shadowParams[_2702].z * Shadows.shadowParams[_2702].w) / _2853) / (_2846 + (Shadows.shadowParams[_2702].w / _2853));
                                    break;
                                }
                                _2864 = Shadows.shadowParams[_2702].z + (_2846 * (Shadows.shadowParams[_2702].w - Shadows.shadowParams[_2702].z));
                                break;
                            } while(false);
                            _2827 = _2818 + float(_2864 >= _2786);
                            _2825 = _2815 + 1.0;
                        }
                    }
                    float _2871;
                    if (_2762)
                    {
                        _2871 = _2817 / _2814;
                    }
                    else
                    {
                        _2871 = 1.0;
                    }
                    _2872 = _2871;
                }
                else
                {
                    _2872 = 1.0;
                }
                _2103 = _2102 + (mix(_2623 + (mix(_2441, _2440, _2030) * _2622), _2483, _2034) * _2872);
            }
            _2875 = _2041 + _2102;
        }
        else
        {
            _2875 = _2041;
        }
        float2 _2882 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2897 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2882) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2882) + Material.uvTransform[9u].z));
        float3 _2905 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2897.xyz;
        float3 _2914;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2914 = _2905 + _340.xyz;
        }
        else
        {
            _2914 = (_2905 * (float3(1.0) - _2034)) + _2875;
        }
        float4 _2925;
        if (Material.materialFlags.x == 1u)
        {
            if (_340.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2924;
            _2924.w = 1.0;
            _2925 = _2924;
        }
        else
        {
            _2925 = _340;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _3012 = float4(_2914, _2925.w);
            break;
        }
        float3 _2942 = _2914 * Frame.iblParams.x;
        float3 _3001;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2985;
            do
            {
                float _2953 = precise::min(_2942.x, precise::min(_2942.y, _2942.z));
                float _2961;
                if (_2953 < 0.07999999821186065673828125)
                {
                    _2961 = _2953 - ((6.25 * _2953) * _2953);
                }
                else
                {
                    _2961 = 0.039999999105930328369140625;
                }
                float3 _2963 = _2942 - float3(_2961);
                float _2968 = precise::max(_2963.x, precise::max(_2963.y, _2963.z));
                if (_2968 < 0.7599999904632568359375)
                {
                    _2985 = _2963;
                    break;
                }
                float _2974 = 1.0 - (0.0576000027358531951904296875 / (_2968 + (-0.519999980926513671875)));
                _2985 = mix(_2963 * (_2974 / _2968), float3(1.0) * _2974, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2968 - _2974)) + 1.0))));
                break;
            } while(false);
            _3001 = _2985;
        }
        else
        {
            float3 _3000;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2989 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2942;
                _3000 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2989 * (_2989 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2989 * ((_2989 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _3000 = _2942;
            }
            _3001 = _3000;
        }
        float3 _3006;
        if (Frame.frameFlags.x != 0u)
        {
            _3006 = powr(_3001, float3(0.454545438289642333984375));
        }
        else
        {
            _3006 = _3001;
        }
        _3012 = float4(_3006, _2925.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _3012;
    return out;
}

