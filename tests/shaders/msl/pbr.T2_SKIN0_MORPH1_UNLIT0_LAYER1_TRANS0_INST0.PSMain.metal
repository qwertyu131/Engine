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

constant float4 _291 = {};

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
    float4 _3139;
    do
    {
        float2 _317 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _332 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _317) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _317) + Material.uvTransform[1u].z));
        float4 _334 = (Material.baseColorFactor * _332) * in.in_var_COLOR0;
        float4 _341;
        if (Material.materialFlags.x == 0u)
        {
            float4 _340 = _334;
            _340.w = 1.0;
            _341 = _340;
        }
        else
        {
            _341 = _334;
        }
        float3 _345 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _346 = fast::normalize(_345);
        float3 _347 = fast::normalize(in.in_var_TANGENT);
        float3 _348 = fast::normalize(in.in_var_BINORMAL);
        float3 _349 = fast::normalize(in.in_var_NORMAL);
        float3 _350 = dfdx(in.in_var_WORLD_POSITION);
        float3 _351 = dfdy(in.in_var_WORLD_POSITION);
        float3 _352 = cross(_350, _351);
        float3 _370;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _369;
            if (dot(_352, _352) > 1.0000000031710768509710513471353e-30)
            {
                float3 _361 = fast::normalize(_352);
                float3 _368;
                if (dot(_361, _345) < 0.0)
                {
                    _368 = -_361;
                }
                else
                {
                    _368 = _361;
                }
                _369 = _368;
            }
            else
            {
                _369 = _349;
            }
            _370 = _369;
        }
        else
        {
            _370 = _349;
        }
        float3 _377;
        float3 _378;
        float3 _379;
        if (!gl_FrontFacing)
        {
            _377 = -_348;
            _378 = -_347;
            _379 = -_370;
        }
        else
        {
            _377 = _348;
            _378 = _347;
            _379 = _370;
        }
        float2 _386 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _401 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _386) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _386) + Material.uvTransform[5u].z));
        bool _410;
        if (Material.materialFlags.z != 0u)
        {
            _410 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _410 = false;
        }
        float3 _429;
        if (_410)
        {
            float3 _419 = fast::normalize(((_401.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _429 = fast::normalize(((_378 * _419.x) + (_377 * _419.y)) + (_379 * _419.z));
        }
        else
        {
            _429 = _379;
        }
        float2 _436 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _451 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _436) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _436) + Material.uvTransform[3u].z));
        float2 _467 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _480 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _467) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _467) + MaterialExt.uvTransformExt[1u].z);
        bool _483 = MaterialExt.extFlags.z == 0u;
        float4 _532;
        if (_483)
        {
            _532 = clearcoatTexture.sample(clearcoatSampler, _480);
        }
        else
        {
            uint _491 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _499;
            if (_491 == 0u)
            {
                _499 = clearcoatTexture.sample(clearcoatSampler, _480);
            }
            else
            {
                _499 = float4(0.0);
            }
            float4 _507;
            if (_491 == 1u)
            {
                _507 = clearcoatTexture.sample(sheenSampler, _480);
            }
            else
            {
                _507 = _499;
            }
            float4 _515;
            if (_491 == 2u)
            {
                _515 = clearcoatTexture.sample(specularSampler, _480);
            }
            else
            {
                _515 = _507;
            }
            float4 _523;
            if (_491 == 3u)
            {
                _523 = clearcoatTexture.sample(iridescenceSampler, _480);
            }
            else
            {
                _523 = _515;
            }
            float4 _531;
            if (_491 == 4u)
            {
                _531 = clearcoatTexture.sample(anisotropySampler, _480);
            }
            else
            {
                _531 = _523;
            }
            _532 = _531;
        }
        float2 _538 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _551 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _538) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _538) + MaterialExt.uvTransformExt[3u].z);
        float4 _600;
        if (_483)
        {
            _600 = clearcoatRoughnessTexture.sample(clearcoatSampler, _551);
        }
        else
        {
            uint _559 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _567;
            if (_559 == 0u)
            {
                _567 = clearcoatRoughnessTexture.sample(clearcoatSampler, _551);
            }
            else
            {
                _567 = float4(0.0);
            }
            float4 _575;
            if (_559 == 1u)
            {
                _575 = clearcoatRoughnessTexture.sample(sheenSampler, _551);
            }
            else
            {
                _575 = _567;
            }
            float4 _583;
            if (_559 == 2u)
            {
                _583 = clearcoatRoughnessTexture.sample(specularSampler, _551);
            }
            else
            {
                _583 = _575;
            }
            float4 _591;
            if (_559 == 3u)
            {
                _591 = clearcoatRoughnessTexture.sample(iridescenceSampler, _551);
            }
            else
            {
                _591 = _583;
            }
            float4 _599;
            if (_559 == 4u)
            {
                _599 = clearcoatRoughnessTexture.sample(anisotropySampler, _551);
            }
            else
            {
                _599 = _591;
            }
            _600 = _599;
        }
        float2 _606 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _619 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _606) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _606) + MaterialExt.uvTransformExt[5u].z);
        float4 _668;
        if (_483)
        {
            _668 = clearcoatNormalTexture.sample(clearcoatSampler, _619);
        }
        else
        {
            uint _627 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _635;
            if (_627 == 0u)
            {
                _635 = clearcoatNormalTexture.sample(clearcoatSampler, _619);
            }
            else
            {
                _635 = float4(0.0);
            }
            float4 _643;
            if (_627 == 1u)
            {
                _643 = clearcoatNormalTexture.sample(sheenSampler, _619);
            }
            else
            {
                _643 = _635;
            }
            float4 _651;
            if (_627 == 2u)
            {
                _651 = clearcoatNormalTexture.sample(specularSampler, _619);
            }
            else
            {
                _651 = _643;
            }
            float4 _659;
            if (_627 == 3u)
            {
                _659 = clearcoatNormalTexture.sample(iridescenceSampler, _619);
            }
            else
            {
                _659 = _651;
            }
            float4 _667;
            if (_627 == 4u)
            {
                _667 = clearcoatNormalTexture.sample(anisotropySampler, _619);
            }
            else
            {
                _667 = _659;
            }
            _668 = _667;
        }
        float2 _674 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _687 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _674) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _674) + MaterialExt.uvTransformExt[7u].z);
        float4 _736;
        if (_483)
        {
            _736 = sheenColorTexture.sample(sheenSampler, _687);
        }
        else
        {
            uint _695 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _703;
            if (_695 == 0u)
            {
                _703 = sheenColorTexture.sample(clearcoatSampler, _687);
            }
            else
            {
                _703 = float4(0.0);
            }
            float4 _711;
            if (_695 == 1u)
            {
                _711 = sheenColorTexture.sample(sheenSampler, _687);
            }
            else
            {
                _711 = _703;
            }
            float4 _719;
            if (_695 == 2u)
            {
                _719 = sheenColorTexture.sample(specularSampler, _687);
            }
            else
            {
                _719 = _711;
            }
            float4 _727;
            if (_695 == 3u)
            {
                _727 = sheenColorTexture.sample(iridescenceSampler, _687);
            }
            else
            {
                _727 = _719;
            }
            float4 _735;
            if (_695 == 4u)
            {
                _735 = sheenColorTexture.sample(anisotropySampler, _687);
            }
            else
            {
                _735 = _727;
            }
            _736 = _735;
        }
        float2 _742 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _755 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _742) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _742) + MaterialExt.uvTransformExt[9u].z);
        float4 _804;
        if (_483)
        {
            _804 = sheenRoughnessTexture.sample(sheenSampler, _755);
        }
        else
        {
            uint _763 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _771;
            if (_763 == 0u)
            {
                _771 = sheenRoughnessTexture.sample(clearcoatSampler, _755);
            }
            else
            {
                _771 = float4(0.0);
            }
            float4 _779;
            if (_763 == 1u)
            {
                _779 = sheenRoughnessTexture.sample(sheenSampler, _755);
            }
            else
            {
                _779 = _771;
            }
            float4 _787;
            if (_763 == 2u)
            {
                _787 = sheenRoughnessTexture.sample(specularSampler, _755);
            }
            else
            {
                _787 = _779;
            }
            float4 _795;
            if (_763 == 3u)
            {
                _795 = sheenRoughnessTexture.sample(iridescenceSampler, _755);
            }
            else
            {
                _795 = _787;
            }
            float4 _803;
            if (_763 == 4u)
            {
                _803 = sheenRoughnessTexture.sample(anisotropySampler, _755);
            }
            else
            {
                _803 = _795;
            }
            _804 = _803;
        }
        float2 _810 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _823 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _810) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _810) + MaterialExt.uvTransformExt[11u].z);
        float4 _872;
        if (_483)
        {
            _872 = specularTexture.sample(specularSampler, _823);
        }
        else
        {
            uint _831 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _839;
            if (_831 == 0u)
            {
                _839 = specularTexture.sample(clearcoatSampler, _823);
            }
            else
            {
                _839 = float4(0.0);
            }
            float4 _847;
            if (_831 == 1u)
            {
                _847 = specularTexture.sample(sheenSampler, _823);
            }
            else
            {
                _847 = _839;
            }
            float4 _855;
            if (_831 == 2u)
            {
                _855 = specularTexture.sample(specularSampler, _823);
            }
            else
            {
                _855 = _847;
            }
            float4 _863;
            if (_831 == 3u)
            {
                _863 = specularTexture.sample(iridescenceSampler, _823);
            }
            else
            {
                _863 = _855;
            }
            float4 _871;
            if (_831 == 4u)
            {
                _871 = specularTexture.sample(anisotropySampler, _823);
            }
            else
            {
                _871 = _863;
            }
            _872 = _871;
        }
        float2 _878 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _891 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _878) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _878) + MaterialExt.uvTransformExt[13u].z);
        float4 _940;
        if (_483)
        {
            _940 = specularColorTexture.sample(specularSampler, _891);
        }
        else
        {
            uint _899 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _907;
            if (_899 == 0u)
            {
                _907 = specularColorTexture.sample(clearcoatSampler, _891);
            }
            else
            {
                _907 = float4(0.0);
            }
            float4 _915;
            if (_899 == 1u)
            {
                _915 = specularColorTexture.sample(sheenSampler, _891);
            }
            else
            {
                _915 = _907;
            }
            float4 _923;
            if (_899 == 2u)
            {
                _923 = specularColorTexture.sample(specularSampler, _891);
            }
            else
            {
                _923 = _915;
            }
            float4 _931;
            if (_899 == 3u)
            {
                _931 = specularColorTexture.sample(iridescenceSampler, _891);
            }
            else
            {
                _931 = _923;
            }
            float4 _939;
            if (_899 == 4u)
            {
                _939 = specularColorTexture.sample(anisotropySampler, _891);
            }
            else
            {
                _939 = _931;
            }
            _940 = _939;
        }
        float2 _946 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _959 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _946) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _946) + MaterialExt.uvTransformExt[15u].z);
        float4 _1008;
        if (_483)
        {
            _1008 = iridescenceTexture.sample(iridescenceSampler, _959);
        }
        else
        {
            uint _967 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _975;
            if (_967 == 0u)
            {
                _975 = iridescenceTexture.sample(clearcoatSampler, _959);
            }
            else
            {
                _975 = float4(0.0);
            }
            float4 _983;
            if (_967 == 1u)
            {
                _983 = iridescenceTexture.sample(sheenSampler, _959);
            }
            else
            {
                _983 = _975;
            }
            float4 _991;
            if (_967 == 2u)
            {
                _991 = iridescenceTexture.sample(specularSampler, _959);
            }
            else
            {
                _991 = _983;
            }
            float4 _999;
            if (_967 == 3u)
            {
                _999 = iridescenceTexture.sample(iridescenceSampler, _959);
            }
            else
            {
                _999 = _991;
            }
            float4 _1007;
            if (_967 == 4u)
            {
                _1007 = iridescenceTexture.sample(anisotropySampler, _959);
            }
            else
            {
                _1007 = _999;
            }
            _1008 = _1007;
        }
        float2 _1014 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1027 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _1014) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _1014) + MaterialExt.uvTransformExt[17u].z);
        float4 _1076;
        if (_483)
        {
            _1076 = iridescenceThicknessTexture.sample(iridescenceSampler, _1027);
        }
        else
        {
            uint _1035 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1043;
            if (_1035 == 0u)
            {
                _1043 = iridescenceThicknessTexture.sample(clearcoatSampler, _1027);
            }
            else
            {
                _1043 = float4(0.0);
            }
            float4 _1051;
            if (_1035 == 1u)
            {
                _1051 = iridescenceThicknessTexture.sample(sheenSampler, _1027);
            }
            else
            {
                _1051 = _1043;
            }
            float4 _1059;
            if (_1035 == 2u)
            {
                _1059 = iridescenceThicknessTexture.sample(specularSampler, _1027);
            }
            else
            {
                _1059 = _1051;
            }
            float4 _1067;
            if (_1035 == 3u)
            {
                _1067 = iridescenceThicknessTexture.sample(iridescenceSampler, _1027);
            }
            else
            {
                _1067 = _1059;
            }
            float4 _1075;
            if (_1035 == 4u)
            {
                _1075 = iridescenceThicknessTexture.sample(anisotropySampler, _1027);
            }
            else
            {
                _1075 = _1067;
            }
            _1076 = _1075;
        }
        float2 _1082 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1095 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1082) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1082) + MaterialExt.uvTransformExt[19u].z);
        float4 _1144;
        if (_483)
        {
            _1144 = anisotropyTexture.sample(anisotropySampler, _1095);
        }
        else
        {
            uint _1103 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1111;
            if (_1103 == 0u)
            {
                _1111 = anisotropyTexture.sample(clearcoatSampler, _1095);
            }
            else
            {
                _1111 = float4(0.0);
            }
            float4 _1119;
            if (_1103 == 1u)
            {
                _1119 = anisotropyTexture.sample(sheenSampler, _1095);
            }
            else
            {
                _1119 = _1111;
            }
            float4 _1127;
            if (_1103 == 2u)
            {
                _1127 = anisotropyTexture.sample(specularSampler, _1095);
            }
            else
            {
                _1127 = _1119;
            }
            float4 _1135;
            if (_1103 == 3u)
            {
                _1135 = anisotropyTexture.sample(iridescenceSampler, _1095);
            }
            else
            {
                _1135 = _1127;
            }
            float4 _1143;
            if (_1103 == 4u)
            {
                _1143 = anisotropyTexture.sample(anisotropySampler, _1095);
            }
            else
            {
                _1143 = _1135;
            }
            _1144 = _1143;
        }
        float2 _1150 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1163 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1150) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1150) + MaterialExt.uvTransformExt[29u].z);
        float4 _1212;
        if (_483)
        {
            _1212 = retroreflectionTexture.sample(anisotropySampler, _1163);
        }
        else
        {
            uint _1171 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1179;
            if (_1171 == 0u)
            {
                _1179 = retroreflectionTexture.sample(clearcoatSampler, _1163);
            }
            else
            {
                _1179 = float4(0.0);
            }
            float4 _1187;
            if (_1171 == 1u)
            {
                _1187 = retroreflectionTexture.sample(sheenSampler, _1163);
            }
            else
            {
                _1187 = _1179;
            }
            float4 _1195;
            if (_1171 == 2u)
            {
                _1195 = retroreflectionTexture.sample(specularSampler, _1163);
            }
            else
            {
                _1195 = _1187;
            }
            float4 _1203;
            if (_1171 == 3u)
            {
                _1203 = retroreflectionTexture.sample(iridescenceSampler, _1163);
            }
            else
            {
                _1203 = _1195;
            }
            float4 _1211;
            if (_1171 == 4u)
            {
                _1211 = retroreflectionTexture.sample(anisotropySampler, _1163);
            }
            else
            {
                _1211 = _1203;
            }
            _1212 = _1211;
        }
        float2 _1219 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1234 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1219) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1219) + Material.uvTransform[7u].z));
        float3 _1251;
        if (Material.materialFlags2.x != 0u)
        {
            _1251 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1251 = float3(0.039999999105930328369140625);
        }
        bool _1253 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1277;
        float3 _1278;
        if (_1253)
        {
            float3 _1269;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1269 = MaterialExt.sheen.xyz * _736.xyz;
            }
            else
            {
                _1269 = MaterialExt.sheen.xyz;
            }
            float _1276;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1276 = MaterialExt.sheen.w * _804.w;
            }
            else
            {
                _1276 = MaterialExt.sheen.w;
            }
            _1277 = _1276;
            _1278 = _1269;
        }
        else
        {
            _1277 = 0.0;
            _1278 = float3(0.0);
        }
        bool _1280 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1332;
        float3 _1333;
        float _1334;
        if (_1280)
        {
            float _1296;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1296 = MaterialExt.clearcoat.x * _532.x;
            }
            else
            {
                _1296 = MaterialExt.clearcoat.x;
            }
            float _1303;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1303 = MaterialExt.clearcoat.y * _600.y;
            }
            else
            {
                _1303 = MaterialExt.clearcoat.y;
            }
            float3 _1330;
            do
            {
                bool _1311;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1311 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1311 = false;
                }
                if (_1311)
                {
                    float3 _1321 = fast::normalize(((_668.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1330 = ((_378 * _1321.x) + (_377 * _1321.y)) + (_379 * _1321.z);
                    break;
                }
                _1330 = _379;
                break;
            } while(false);
            _1332 = _1296;
            _1333 = _1330;
            _1334 = fast::clamp(_1303, 0.0, 1.0);
        }
        else
        {
            _1332 = 0.0;
            _1333 = _379;
            _1334 = 0.0;
        }
        bool3 _1335 = bool3(_1280);
        float3 _1368;
        float3 _1369;
        float _1370;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1349;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1348 = float4(1.0);
                _1348.w = _872.w;
                _1349 = _1348;
            }
            else
            {
                _1349 = float4(1.0);
            }
            float4 _1355;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1355 = float4(_940.x, _940.y, _940.z, _1349.w);
            }
            else
            {
                _1355 = _1349;
            }
            float _1366 = MaterialExt.specular.w * _1355.w;
            _1368 = precise::min((_1251 * MaterialExt.specular.xyz) * _1355.xyz, float3(1.0));
            _1369 = float3(_1366);
            _1370 = _1366;
        }
        else
        {
            _1368 = _1251;
            _1369 = float3(1.0);
            _1370 = 1.0;
        }
        bool _1372 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _1399;
        float _1400;
        float _1401;
        if (_1372)
        {
            float _1389;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _1389 = MaterialExt.iridescence.x * _1008.x;
            }
            else
            {
                _1389 = MaterialExt.iridescence.x;
            }
            float _1398;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _1398 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1076.y);
            }
            else
            {
                _1398 = MaterialExt.iridescence.w;
            }
            _1399 = _1389;
            _1400 = MaterialExt.iridescence.y;
            _1401 = _1398;
        }
        else
        {
            _1399 = 0.0;
            _1400 = 1.2999999523162841796875;
            _1401 = 0.0;
        }
        bool _1403 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _1445;
        float3 _1446;
        float _1447;
        if (_1403)
        {
            float2 _1416;
            float _1417;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _1416 = (_1144.xy * 2.0) - float2(1.0);
                _1417 = _1144.z;
            }
            else
            {
                _1416 = float2(1.0, 0.0);
                _1417 = 1.0;
            }
            float _1420 = cos(MaterialExt.anisotropy.y);
            float _1421 = sin(MaterialExt.anisotropy.y);
            float3 _1431 = fast::normalize(float3((_1420 * _1416.x) - (_1421 * _1416.y), (_1421 * _1416.x) + (_1420 * _1416.y), 0.0));
            float3 _1439 = ((_378 * _1431.x) + (_377 * _1431.y)) + (_429 * _1431.z);
            _1445 = _1439;
            _1446 = cross(_379, _1439);
            _1447 = fast::clamp(MaterialExt.anisotropy.x * _1417, 0.0, 1.0);
        }
        else
        {
            _1445 = _378;
            _1446 = _377;
            _1447 = 0.0;
        }
        float _1463;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _1462;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _1462 = MaterialExt.retroreflection.x * _1212.x;
            }
            else
            {
                _1462 = MaterialExt.retroreflection.x;
            }
            _1463 = _1462;
        }
        else
        {
            _1463 = 0.0;
        }
        float _1464 = fast::clamp(fast::clamp(Material.pbrParams.y * _451.y, 0.0, 1.0), 0.0, 1.0);
        float _1466 = _1464 * _1464;
        float _1467 = dot(_429, _346);
        float _1468 = fast::clamp(_1467, 0.0, 1.0);
        float3 _1742;
        float3 _1743;
        float _1744;
        if (_1372)
        {
            float _1474;
            float _1480;
            bool _1481;
            float3 _1609;
            do
            {
                _1474 = mix(1.0, _1400, smoothstep(0.0, 0.02999999932944774627685546875, _1401));
                _1480 = 1.0 - ((1.0 / (_1474 * _1474)) * (1.0 - (_1468 * _1468)));
                _1481 = _1480 < 0.0;
                if (_1481)
                {
                    _1609 = float3(1.0);
                    break;
                }
                float _1484 = sqrt(_1480);
                float _1487 = (_1474 - 1.0) / (_1474 + 1.0);
                float _1488 = _1487 * _1487;
                float _1490 = fast::clamp(1.0 - _1468, 0.0, 1.0);
                float _1491 = _1490 * _1490;
                float _1496 = _1488 + ((1.0 - _1488) * ((_1490 * _1491) * _1491));
                float _1497 = 1.0 - _1496;
                bool _1498 = _1474 < 1.0;
                float _1500 = 0.0;
                float _1501 = 3.1415927410125732421875;
                float3 _1504 = sqrt(fast::clamp(_1368, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1507 = (float3(1.0) + _1504) / (float3(1.0) - _1504);
                float3 _1508 = float3(_1474);
                float3 _1511 = (_1507 - _1508) / (_1507 + _1508);
                float3 _1512 = _1511 * _1511;
                float _1514 = fast::clamp(1.0 - _1484, 0.0, 1.0);
                float _1515 = _1514 * _1514;
                float3 _1520 = _1512 + ((float3(1.0) - _1512) * ((_1514 * _1515) * _1515));
                float3 _1524 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1507.x < _1474));
                float3 _1530;
                if (_1507.y < _1474)
                {
                    float3 _1529 = _1524;
                    _1529.y = 3.1415927410125732421875;
                    _1530 = _1529;
                }
                else
                {
                    _1530 = _1524;
                }
                float3 _1536;
                if (_1507.z < _1474)
                {
                    float3 _1535 = _1530;
                    _1535.z = 3.1415927410125732421875;
                    _1536 = _1535;
                }
                else
                {
                    _1536 = _1530;
                }
                float _1539 = ((2.0 * _1474) * _1401) * _1484;
                float3 _1541 = float3(_1498 ? 0.0 : 3.1415927410125732421875) + _1536;
                float3 _1543 = fast::clamp(_1520 * _1496, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1544 = sqrt(_1543);
                float3 _1548 = (_1520 * (_1497 * _1497)) / (float3(1.0) - _1543);
                float3 _1553 = (_1548 - float3(_1497)) * _1544;
                float3 _1554 = _1541 * 1.0;
                float _1560 = _1539 * _1539;
                float3 _1564 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1539 * 6.2831850833333646733080968260765e-09)) + _1554)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1560 * (-3.9478415652677374052086090028268e-17)));
                _1564.x = _1564.x + ((1.6440829142538859741762280464172e-08 * cos((_1539 * 0.014073706232011318206787109375) + _1554.x)) * exp(_1560 * (-1.7876617164347408106550574302673e-07)));
                float3 _1582 = _1541 * 2.0;
                float3 _1591 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1539 * 1.2566370166666729346616193652153e-08)) + _1582)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1560 * (-1.5791366261070949620834436011307e-16)));
                _1591.x = _1591.x + ((1.6440829142538859741762280464172e-08 * cos((_1539 * 0.02814741246402263641357421875) + _1582.x)) * exp(_1560 * (-7.1506468657389632426202297210693e-07)));
                _1609 = precise::max(((float3(_1496) + _1548) + (_1553 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1564 * float3(9358914.0))) * 2.0))) + ((_1553 * _1544) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1591 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1739;
            do
            {
                if (_1481)
                {
                    _1739 = float3(1.0);
                    break;
                }
                float _1614 = sqrt(_1480);
                float _1617 = (_1474 - 1.0) / (_1474 + 1.0);
                float _1618 = _1617 * _1617;
                float _1620 = fast::clamp(1.0 - _1468, 0.0, 1.0);
                float _1621 = _1620 * _1620;
                float _1626 = _1618 + ((1.0 - _1618) * ((_1620 * _1621) * _1621));
                float _1627 = 1.0 - _1626;
                bool _1628 = _1474 < 1.0;
                float _1630 = 0.0;
                float _1631 = 3.1415927410125732421875;
                float3 _1634 = sqrt(fast::clamp(_341.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1637 = (float3(1.0) + _1634) / (float3(1.0) - _1634);
                float3 _1638 = float3(_1474);
                float3 _1641 = (_1637 - _1638) / (_1637 + _1638);
                float3 _1642 = _1641 * _1641;
                float _1644 = fast::clamp(1.0 - _1614, 0.0, 1.0);
                float _1645 = _1644 * _1644;
                float3 _1650 = _1642 + ((float3(1.0) - _1642) * ((_1644 * _1645) * _1645));
                float3 _1654 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1637.x < _1474));
                float3 _1660;
                if (_1637.y < _1474)
                {
                    float3 _1659 = _1654;
                    _1659.y = 3.1415927410125732421875;
                    _1660 = _1659;
                }
                else
                {
                    _1660 = _1654;
                }
                float3 _1666;
                if (_1637.z < _1474)
                {
                    float3 _1665 = _1660;
                    _1665.z = 3.1415927410125732421875;
                    _1666 = _1665;
                }
                else
                {
                    _1666 = _1660;
                }
                float _1669 = ((2.0 * _1474) * _1401) * _1614;
                float3 _1671 = float3(_1628 ? 0.0 : 3.1415927410125732421875) + _1666;
                float3 _1673 = fast::clamp(_1650 * _1626, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1674 = sqrt(_1673);
                float3 _1678 = (_1650 * (_1627 * _1627)) / (float3(1.0) - _1673);
                float3 _1683 = (_1678 - float3(_1627)) * _1674;
                float3 _1684 = _1671 * 1.0;
                float _1690 = _1669 * _1669;
                float3 _1694 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1669 * 6.2831850833333646733080968260765e-09)) + _1684)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1690 * (-3.9478415652677374052086090028268e-17)));
                _1694.x = _1694.x + ((1.6440829142538859741762280464172e-08 * cos((_1669 * 0.014073706232011318206787109375) + _1684.x)) * exp(_1690 * (-1.7876617164347408106550574302673e-07)));
                float3 _1712 = _1671 * 2.0;
                float3 _1721 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1669 * 1.2566370166666729346616193652153e-08)) + _1712)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1690 * (-1.5791366261070949620834436011307e-16)));
                _1721.x = _1721.x + ((1.6440829142538859741762280464172e-08 * cos((_1669 * 0.02814741246402263641357421875) + _1712.x)) * exp(_1690 * (-7.1506468657389632426202297210693e-07)));
                _1739 = precise::max(((float3(_1626) + _1678) + (_1683 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1694 * float3(9358914.0))) * 2.0))) + ((_1683 * _1674) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1721 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1742 = _1739;
            _1743 = _1609;
            _1744 = (_1401 == 0.0) ? 0.0 : _1399;
        }
        else
        {
            _1742 = float3(0.0);
            _1743 = float3(0.0);
            _1744 = _1399;
        }
        float3 _1757;
        if (_1280)
        {
            float3 _1749 = float3(0.959999978542327880859375);
            float3 _1750 = float3(1.0);
            _1757 = select(float3(0.0), float3(0.039999999105930328369140625), _1335) + (select(float3(1.0), float3(0.959999978542327880859375), _1335) * powr(fast::clamp(1.0 - fast::clamp(dot(_1333, _346), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1757 = float3(0.0);
        }
        float3 _1847;
        if ((Frame.featureFlags.x & 1u) != 0u)
        {
            float3 _1775 = _429 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float _1782 = _1775.y;
            float _1788 = _1775.z;
            float _1794 = _1775.x;
            _1847 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _1782)) + (Frame.shIrradiance[2].xyz * _1788)) + (Frame.shIrradiance[3].xyz * _1794)) + (Frame.shIrradiance[4].xyz * (_1794 * _1782))) + (Frame.shIrradiance[5].xyz * (_1782 * _1788))) + (Frame.shIrradiance[6].xyz * (((3.0 * _1788) * _1788) - 1.0))) + (Frame.shIrradiance[7].xyz * (_1794 * _1788))) + (Frame.shIrradiance[8].xyz * ((_1794 * _1794) - (_1782 * _1782))), float3(0.0));
        }
        else
        {
            _1847 = irradianceEnvTexture.sample(envSampler, (_429 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
        }
        float3 _1851 = (_1847 * Frame.iblParams.y) * _341.xyz;
        float2 _1853 = fast::clamp(float2(_1468, _1464), float2(0.0), float2(1.0));
        float4 _1857 = brdfLutTexture.sample(brdfLutSampler, _1853);
        float _1858 = 1.0 - _1464;
        float3 _1859 = float3(_1858);
        float _1862 = 1.0 - _1468;
        float _1863 = powr(_1862, 5.0);
        float _1866 = _1857.x;
        float _1868 = _1857.y;
        float3 _1871 = (((_341.xyz + ((precise::max(_1859, _341.xyz) - _341.xyz) * _1863)) * _1866) + float3(_1868)) * 1.0;
        float _1873 = 1.0 - (_1866 + _1868);
        float3 _1874 = float3(1.0) - _341.xyz;
        float3 _1877 = (_341.xyz + (_1874 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1883 = _1871 + (((_1871 * _1873) * _1877) / (float3(1.0) - (_1877 * _1873)));
        float4 _1887 = brdfLutTexture.sample(brdfLutSampler, _1853);
        float _1892 = _1887.x;
        float _1894 = _1887.y;
        float3 _1897 = (((_1368 + ((precise::max(_1859, _1368) - _1368) * _1863)) * _1892) + float3(_1894)) * _1370;
        float _1899 = 1.0 - (_1892 + _1894);
        float3 _1903 = (_1368 + ((float3(1.0) - _1368) * float3(0.0476190485060214996337890625))) * _1370;
        float3 _1909 = _1897 + (((_1897 * _1899) * _1903) / (float3(1.0) - (_1903 * _1899)));
        float3 _1971;
        if (_1403)
        {
            float _1916 = 1.0 - (_1447 * _1858);
            _1971 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_346, fast::normalize(mix(cross(cross(_1446, _346), _1446), _429, float3(((_1916 * _1916) * _1916) * _1916))))) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1464 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1971 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_346, _429)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1464 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _1972 = _1883 * _1971;
        float3 _1973 = mix(_1851, _1971, _1909);
        float3 _1989;
        float3 _1990;
        if (_1372)
        {
            float3 _1977 = float3(_1744);
            _1989 = mix(_1973, (_1851 * (1.0 - precise::max(_1743.x, precise::max(_1743.y, _1743.z)))) + (_1743 * _1971), _1977);
            _1990 = mix(_1972, _1971 * _1742, _1977);
        }
        else
        {
            _1989 = _1973;
            _1990 = _1972;
        }
        bool _1991 = _1463 != 0.0;
        float3 _2081;
        float3 _2082;
        if (_1991)
        {
            float3 _1996 = ((_429 * 2.0) * _1467) - _346;
            float3 _2058;
            if (_1403)
            {
                float _2003 = 1.0 - (_1447 * _1858);
                _2058 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1996, fast::normalize(mix(cross(cross(_1446, _1996), _1446), _429, float3(((_2003 * _2003) * _2003) * _2003))))) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1464 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _2058 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1996, _429)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1464 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _2059 = _1883 * _2058;
            float3 _2060 = mix(_1851, _2058, _1909);
            float3 _2076;
            float3 _2077;
            if (_1372)
            {
                float3 _2064 = float3(_1744);
                _2076 = mix(_2060, (_1851 * (1.0 - precise::max(_1743.x, precise::max(_1743.y, _1743.z)))) + (_1743 * _2058), _2064);
                _2077 = mix(_2059, _2058 * _1742, _2064);
            }
            else
            {
                _2076 = _2060;
                _2077 = _2059;
            }
            float3 _2078 = float3(_1463);
            _2081 = mix(_1990, _2077, _2078);
            _2082 = mix(_1989, _2076, _2078);
        }
        else
        {
            _2081 = _1990;
            _2082 = _1989;
        }
        float3 _2109;
        if (_1280)
        {
            _2109 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_346, _1333)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1334 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _2109 = float3(0.0);
        }
        float _2157;
        float3 _2158;
        if (_1253)
        {
            float2 _2119 = float2(_1468, _1277);
            _2157 = 1.0 - (precise::max(precise::max(_1278.x, _1278.y), _1278.z) * sheenELutTexture.sample(brdfLutSampler, _2119, level(0.0)).x);
            _2158 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_346, _429)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1277 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1278) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_2119, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _2157 = 1.0;
            _2158 = float3(0.0);
        }
        float3 _2159 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _451.z, 0.0, 1.0), 0.0, 1.0));
        float3 _2163 = _1757 * (_1280 ? _1332 : 0.0);
        float3 _2170 = mix(_2158 + (mix(_2082, _2081, _2159) * _2157), _2109, _2163) * (1.0 + (Material.pbrParams.w * (_1234.x - 1.0)));
        float3 _3002;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _2179 = ((_429 * 2.0) * _1467) - _346;
            bool _2183 = (Frame.featureFlags.x & 4u) != 0u;
            uint2 _2227;
            if (_2183)
            {
                uint2 _2201 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                _2227 = clusterCells._m0[_2201.x + (Frame.clusterDim.x * (_2201.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
            }
            else
            {
                _2227 = uint2(0u, min(Lights.lightInfo.x, 64u));
            }
            float3 _2229;
            _2229 = float3(0.0);
            float3 _2230;
            for (uint _2232 = 0u; _2232 < _2227.y; _2229 = _2230, _2232++)
            {
                uint _2239 = _2227.x + _2232;
                float4 _2269;
                float4 _2270;
                float4 _2271;
                float4 _2272;
                if (_2183)
                {
                    uint _2245 = 4u * clusterIndices._m0[_2239];
                    _2269 = clusterLights._m0[_2245];
                    _2270 = clusterLights._m0[_2245 + 1u];
                    _2271 = clusterLights._m0[_2245 + 2u];
                    _2272 = clusterLights._m0[_2245 + 3u];
                }
                else
                {
                    uint _2257 = 4u * _2239;
                    _2269 = Lights.lights[_2257];
                    _2270 = Lights.lights[_2257 + 1u];
                    _2271 = Lights.lights[_2257 + 2u];
                    _2272 = Lights.lights[_2257 + 3u];
                }
                uint _2274 = uint(_2272.y);
                bool _2275 = _2274 != 0u;
                float3 _2283;
                if (_2275)
                {
                    _2283 = _2271.xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _2283 = -_2269.xyz;
                }
                float3 _2284 = fast::normalize(_2283);
                float3 _2286 = fast::normalize(_2284 + _346);
                float _2288 = fast::clamp(dot(_429, _2284), 0.0, 1.0);
                float _2289 = dot(_429, _2286);
                float _2290 = fast::clamp(_2289, 0.0, 1.0);
                float _2310;
                if (_2275)
                {
                    float _2294 = length(_2283);
                    float _2309;
                    do
                    {
                        if (_2269.w <= 0.0)
                        {
                            _2309 = 1.0 / powr(_2294, 2.0);
                            break;
                        }
                        _2309 = precise::max(precise::min(1.0 - powr(_2294 / _2269.w, 4.0), 1.0), 0.0) / powr(_2294, 2.0);
                        break;
                    } while(false);
                    _2310 = _2309;
                }
                else
                {
                    _2310 = 1.0;
                }
                float _2334;
                if (_2274 == 2u)
                {
                    float _2333;
                    do
                    {
                        float _2322 = dot(fast::normalize(_2269.xyz), fast::normalize(-_2283));
                        if (_2322 > _2272.x)
                        {
                            if (_2322 < _2271.w)
                            {
                                float _2331 = (_2322 - _2272.x) / (_2271.w - _2272.x);
                                _2333 = _2331 * _2331;
                                break;
                            }
                            _2333 = 1.0;
                            break;
                        }
                        _2333 = 0.0;
                        break;
                    } while(false);
                    _2334 = _2333;
                }
                else
                {
                    _2334 = 1.0;
                }
                float3 _2339 = _2270.xyz * ((_2310 * _2334) * _2270.w);
                float3 _2340 = _2339 * _2288;
                float3 _2342 = _2340 * (_341.xyz * float3(0.3183098733425140380859375));
                float3 _2345 = _1368 * _1370;
                float3 _2347 = _1369 - _2345;
                float _2350 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_346, _2286), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _2357 = Lights.lightInfo.y != 0u;
                float3 _2432;
                if (_2357)
                {
                    float3 _2431;
                    if (_1403)
                    {
                        float _2363 = precise::max(_1466, 0.00202500005252659320831298828125);
                        float _2365 = mix(_2363, 1.0, _1447 * _1447);
                        float _2366 = precise::min(_2363, 1.0);
                        float _2387 = _2365 * _2366;
                        float3 _2391 = float3(_2366 * dot(_1445, _2286), _2365 * dot(_1446, _2286), _2387 * fast::clamp(_2289, 0.001000000047497451305389404296875, 1.0));
                        float _2393 = _2387 / dot(_2391, _2391);
                        _2431 = _2340 * float3(fast::clamp(0.5 / ((_2288 * length(float3(_2365 * dot(_1445, _346), _2366 * dot(_1446, _346), _1467))) + (_1467 * length(float3(_2365 * dot(_1445, _2284), _2366 * dot(_1446, _2284), _2288)))), 0.0, 1.0) * (((_2387 * _2393) * _2393) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _2403;
                        float _2400 = precise::max(_1466, 0.00202500005252659320831298828125);
                        float _2420;
                        do
                        {
                            _2403 = _2400 * _2400;
                            float _2405 = 1.0 - _2403;
                            float _2415 = (_2288 * sqrt(((_1468 * _1468) * _2405) + _2403)) + (_1468 * sqrt(((_2288 * _2288) * _2405) + _2403));
                            if (_2415 > 0.0)
                            {
                                _2420 = 0.5 / _2415;
                                break;
                            }
                            _2420 = 0.0;
                            break;
                        } while(false);
                        float _2424 = ((_2290 * _2290) * (_2403 - 1.0)) + 1.0;
                        _2431 = _2340 * float3(_2420 * (_2403 / ((3.1415927410125732421875 * _2424) * _2424)));
                    }
                    _2432 = _2431;
                }
                else
                {
                    _2432 = float3(0.0);
                }
                float3 _2433 = (_341.xyz + (_1874 * _2350)) * _2432;
                float3 _2434 = mix(_2342, _2432, _2345 + (_2347 * _2350));
                float3 _2450;
                float3 _2451;
                if (_1372)
                {
                    float3 _2438 = float3(_1744);
                    _2450 = mix(_2434, (_2342 * (1.0 - precise::max(_1743.x, precise::max(_1743.y, _1743.z)))) + (_1743 * _2432), _2438);
                    _2451 = mix(_2433, _2432 * _1742, _2438);
                }
                else
                {
                    _2450 = _2434;
                    _2451 = _2433;
                }
                float3 _2567;
                float3 _2568;
                if (_1991)
                {
                    float3 _2455 = fast::normalize(_2284 + _2179);
                    float _2456 = dot(_429, _2179);
                    float _2457 = fast::clamp(_2456, 0.0, 1.0);
                    float _2458 = dot(_429, _2455);
                    float _2459 = fast::clamp(_2458, 0.0, 1.0);
                    float _2465 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_2179, _2455), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _2544;
                    if (_2357)
                    {
                        float3 _2543;
                        if (_1403)
                        {
                            float _2475 = precise::max(_1466, 0.00202500005252659320831298828125);
                            float _2477 = mix(_2475, 1.0, _1447 * _1447);
                            float _2478 = precise::min(_2475, 1.0);
                            float _2499 = _2477 * _2478;
                            float3 _2503 = float3(_2478 * dot(_1445, _2455), _2477 * dot(_1446, _2455), _2499 * fast::clamp(_2458, 0.001000000047497451305389404296875, 1.0));
                            float _2505 = _2499 / dot(_2503, _2503);
                            _2543 = _2340 * float3(fast::clamp(0.5 / ((_2288 * length(float3(_2477 * dot(_1445, _2179), _2478 * dot(_1446, _2179), _2456))) + (_2456 * length(float3(_2477 * dot(_1445, _2284), _2478 * dot(_1446, _2284), _2288)))), 0.0, 1.0) * (((_2499 * _2505) * _2505) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _2515;
                            float _2512 = precise::max(_1466, 0.00202500005252659320831298828125);
                            float _2532;
                            do
                            {
                                _2515 = _2512 * _2512;
                                float _2517 = 1.0 - _2515;
                                float _2527 = (_2288 * sqrt(((_2457 * _2457) * _2517) + _2515)) + (_2457 * sqrt(((_2288 * _2288) * _2517) + _2515));
                                if (_2527 > 0.0)
                                {
                                    _2532 = 0.5 / _2527;
                                    break;
                                }
                                _2532 = 0.0;
                                break;
                            } while(false);
                            float _2536 = ((_2459 * _2459) * (_2515 - 1.0)) + 1.0;
                            _2543 = _2340 * float3(_2532 * (_2515 / ((3.1415927410125732421875 * _2536) * _2536)));
                        }
                        _2544 = _2543;
                    }
                    else
                    {
                        _2544 = float3(0.0);
                    }
                    float3 _2545 = (_341.xyz + (_1874 * _2465)) * _2544;
                    float3 _2546 = mix(_2342, _2544, _2345 + (_2347 * _2465));
                    float3 _2562;
                    float3 _2563;
                    if (_1372)
                    {
                        float3 _2550 = float3(_1744);
                        _2562 = mix(_2546, (_2342 * (1.0 - precise::max(_1743.x, precise::max(_1743.y, _1743.z)))) + (_1743 * _2544), _2550);
                        _2563 = mix(_2545, _2544 * _1742, _2550);
                    }
                    else
                    {
                        _2562 = _2546;
                        _2563 = _2545;
                    }
                    float3 _2564 = float3(_1463);
                    _2567 = mix(_2451, _2563, _2564);
                    _2568 = mix(_2450, _2562, _2564);
                }
                else
                {
                    _2567 = _2451;
                    _2568 = _2450;
                }
                float3 _2610;
                if (_1280)
                {
                    float _2581;
                    float _2572 = fast::clamp(dot(_1333, _2284), 0.0, 1.0);
                    float _2574 = fast::clamp(dot(_1333, _346), 0.0, 1.0);
                    float _2576 = fast::clamp(dot(_1333, _2286), 0.0, 1.0);
                    float _2578 = precise::max(_1334 * _1334, 0.00202500005252659320831298828125);
                    float _2598;
                    do
                    {
                        _2581 = _2578 * _2578;
                        float _2583 = 1.0 - _2581;
                        float _2593 = (_2572 * sqrt(((_2574 * _2574) * _2583) + _2581)) + (_2574 * sqrt(((_2572 * _2572) * _2583) + _2581));
                        if (_2593 > 0.0)
                        {
                            _2598 = 0.5 / _2593;
                            break;
                        }
                        _2598 = 0.0;
                        break;
                    } while(false);
                    float _2602 = ((_2576 * _2576) * (_2581 - 1.0)) + 1.0;
                    _2610 = _2339 * (float3(_2598 * (_2581 / ((3.1415927410125732421875 * _2602) * _2602))) * _2572);
                }
                else
                {
                    _2610 = float3(0.0);
                }
                float _2749;
                float3 _2750;
                if (_1253)
                {
                    float _2613 = precise::max(_1277, 9.9999999747524270787835121154785e-07);
                    float _2614 = _2613 * _2613;
                    float _2668;
                    do
                    {
                        if (abs(_1468) < 0.5)
                        {
                            float _2629 = 1.0 - _2614;
                            float _2630 = _2629 * _2629;
                            _2668 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2630) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2630) * powr(_1468, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2630))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2630) * _1468)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2630));
                            break;
                        }
                        float _2644 = 1.0 - _2614;
                        float _2645 = _2644 * _2644;
                        float _2646 = mix(21.5473003387451171875, 25.3244991302490234375, _2645);
                        float _2647 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2645);
                        float _2648 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2645);
                        float _2649 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2645);
                        float _2650 = mix(-4.320539951324462890625, -4.859670162200927734375, _2645);
                        _2668 = exp((2.0 * (((_2646 / (1.0 + (_2647 * powr(0.5, _2648)))) + (_2649 * 0.5)) + _2650)) - (((_2646 / (1.0 + (_2647 * powr(_1862, _2648)))) + (_2649 * _1862)) + _2650));
                        break;
                    } while(false);
                    float _2716;
                    do
                    {
                        if (abs(_2288) < 0.5)
                        {
                            float _2676 = 1.0 - _2614;
                            float _2677 = _2676 * _2676;
                            _2716 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2677) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2677) * powr(_2288, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2677))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2677) * _2288)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2677));
                            break;
                        }
                        float _2691 = 1.0 - _2614;
                        float _2692 = _2691 * _2691;
                        float _2693 = mix(21.5473003387451171875, 25.3244991302490234375, _2692);
                        float _2694 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2692);
                        float _2695 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2692);
                        float _2696 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2692);
                        float _2697 = mix(-4.320539951324462890625, -4.859670162200927734375, _2692);
                        float _2706 = 1.0 - _2288;
                        _2716 = exp((2.0 * (((_2693 / (1.0 + (_2694 * powr(0.5, _2695)))) + (_2696 * 0.5)) + _2697)) - (((_2693 / (1.0 + (_2694 * powr(_2706, _2695)))) + (_2696 * _2706)) + _2697));
                        break;
                    } while(false);
                    float _2731 = precise::max(precise::max(_1278.x, _1278.y), _1278.z);
                    _2749 = precise::min(1.0 - (_2731 * sheenELutTexture.sample(brdfLutSampler, float2(_1468, _1277), level(0.0)).x), 1.0 - (_2731 * sheenELutTexture.sample(brdfLutSampler, float2(_2288, _1277), level(0.0)).x));
                    _2750 = _2339 * (((_1278 * (((2.0 + (1.0 / _2614)) * powr(1.0 - (_2290 * _2290), 0.5 / _2614)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _2668) + _2716) * ((4.0 * _1468) * _2288)), 0.0, 1.0)) * _2288);
                }
                else
                {
                    _2749 = 1.0;
                    _2750 = float3(0.0);
                }
                uint _2758 = uint(precise::max(_2272.z, 0.0));
                uint _2761 = uint(precise::max(_2272.w, 1.0));
                bool _2762 = _2272.z >= 0.0;
                uint _2829;
                bool _2830;
                if (_2274 == 0u)
                {
                    float _2771 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2773;
                    bool _2776;
                    _2773 = _2758;
                    _2776 = false;
                    bool _2777;
                    uint _2774;
                    for (uint _2778 = 0u; _2778 < _2761; _2773 = _2774, _2776 = _2777, _2778++)
                    {
                        bool _2783 = !_2776;
                        bool _2790;
                        if (_2783)
                        {
                            _2790 = _2771 <= Shadows.shadowRects[_2758 + _2778].w;
                        }
                        else
                        {
                            _2790 = false;
                        }
                        if (_2790)
                        {
                            _2774 = _2758 + _2778;
                        }
                        else
                        {
                            _2774 = _2773;
                        }
                        _2777 = _2783 ? _2790 : true;
                    }
                    _2829 = _2773;
                    _2830 = _2762 ? _2776 : false;
                }
                else
                {
                    uint _2828;
                    if (_2274 == 1u)
                    {
                        float3 _2799 = in.in_var_WORLD_POSITION - _2271.xyz;
                        float3 _2800 = abs(_2799);
                        float _2810 = _2800.x;
                        float _2811 = _2800.y;
                        bool _2817;
                        if (_2810 >= _2811)
                        {
                            _2817 = _2810 >= _2800.z;
                        }
                        else
                        {
                            _2817 = false;
                        }
                        uint _2824;
                        if (_2817)
                        {
                            _2824 = (_2799.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _2824 = (_2811 >= _2800.z) ? ((_2799.y >= 0.0) ? 2u : 3u) : ((_2799.z >= 0.0) ? 4u : 5u);
                        }
                        _2828 = _2758 + min(_2824, (_2761 - 1u));
                    }
                    else
                    {
                        _2828 = _2758;
                    }
                    _2829 = _2828;
                    _2830 = _2762;
                }
                float _2999;
                if (_2830)
                {
                    bool _2838 = Shadows.shadowParams[_2829].y > 0.5;
                    float _2848;
                    if (_2838)
                    {
                        _2848 = Shadows.shadowParams[_2829].x * precise::max(length(in.in_var_WORLD_POSITION - _2271.xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _2848 = Shadows.shadowParams[_2829].x;
                    }
                    float4 _2860 = Shadows.shadowMatrices[_2829] * float4(in.in_var_WORLD_POSITION + (_379 * (Lights.shadowInfo.x * _2848)), 1.0);
                    float _2862 = _2860.w;
                    float3 _2866 = _2860.xyz / float3(precise::max(abs(_2862), 9.9999996826552253889678874634872e-21));
                    bool _2872;
                    if (_2862 > 0.0)
                    {
                        _2872 = _2866.z >= 0.0;
                    }
                    else
                    {
                        _2872 = false;
                    }
                    bool _2877;
                    if (_2872)
                    {
                        _2877 = _2866.z <= 1.0;
                    }
                    else
                    {
                        _2877 = false;
                    }
                    bool _2883;
                    if (_2877)
                    {
                        _2883 = abs(_2866.x) <= 1.0;
                    }
                    else
                    {
                        _2883 = false;
                    }
                    bool _2889;
                    if (_2883)
                    {
                        _2889 = abs(_2866.y) <= 1.0;
                    }
                    else
                    {
                        _2889 = false;
                    }
                    float _2891 = fast::clamp(_2866.z, 0.0, 1.0);
                    float _2909;
                    do
                    {
                        if (_2838)
                        {
                            float _2898 = Shadows.shadowParams[_2829].z - Shadows.shadowParams[_2829].w;
                            _2909 = ((Shadows.shadowParams[_2829].z * Shadows.shadowParams[_2829].w) / _2898) / (_2891 + (Shadows.shadowParams[_2829].w / _2898));
                            break;
                        }
                        _2909 = Shadows.shadowParams[_2829].z + (_2891 * (Shadows.shadowParams[_2829].w - Shadows.shadowParams[_2829].z));
                        break;
                    } while(false);
                    float _2913 = _2909 - (Lights.shadowInfo.y * _2848);
                    int2 _2927 = int2(Shadows.shadowRects[_2829].xy);
                    int2 _2931 = (_2927 + int2(Shadows.shadowRects[_2829].zz)) - int2(1);
                    int2 _2934 = clamp(int2(floor(Shadows.shadowRects[_2829].xy + (float2(fast::clamp((_2866.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2866.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2829].z))), _2927, _2931);
                    int _2938 = int(Lights.lightInfo.z != 0u);
                    int _2939 = -_2938;
                    float _2941;
                    float _2944;
                    _2941 = 0.0;
                    _2944 = 0.0;
                    float _2942;
                    float _2945;
                    for (int _2946 = _2939; _2946 <= _2938; _2941 = _2942, _2944 = _2945, _2946++)
                    {
                        _2942 = _2941;
                        _2945 = _2944;
                        float _2952;
                        float _2954;
                        for (int _2955 = _2939; _2955 <= _2938; _2942 = _2952, _2945 = _2954, _2955++)
                        {
                            float4 _2972 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_2934 + int2(_2955, _2946), _2927, _2931)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _2973 = _2972.x;
                            float _2991;
                            do
                            {
                                if (_2838)
                                {
                                    float _2980 = Shadows.shadowParams[_2829].z - Shadows.shadowParams[_2829].w;
                                    _2991 = ((Shadows.shadowParams[_2829].z * Shadows.shadowParams[_2829].w) / _2980) / (_2973 + (Shadows.shadowParams[_2829].w / _2980));
                                    break;
                                }
                                _2991 = Shadows.shadowParams[_2829].z + (_2973 * (Shadows.shadowParams[_2829].w - Shadows.shadowParams[_2829].z));
                                break;
                            } while(false);
                            _2954 = _2945 + float(_2991 >= _2913);
                            _2952 = _2942 + 1.0;
                        }
                    }
                    float _2998;
                    if (_2889)
                    {
                        _2998 = _2944 / _2941;
                    }
                    else
                    {
                        _2998 = 1.0;
                    }
                    _2999 = _2998;
                }
                else
                {
                    _2999 = 1.0;
                }
                _2230 = _2229 + (mix(_2750 + (mix(_2568, _2567, _2159) * _2749), _2610, _2163) * _2999);
            }
            _3002 = _2170 + _2229;
        }
        else
        {
            _3002 = _2170;
        }
        float2 _3009 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _3024 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _3009) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _3009) + Material.uvTransform[9u].z));
        float3 _3032 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _3024.xyz;
        float3 _3041;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _3041 = _3032 + _341.xyz;
        }
        else
        {
            _3041 = (_3032 * (float3(1.0) - _2163)) + _3002;
        }
        float4 _3052;
        if (Material.materialFlags.x == 1u)
        {
            if (_341.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _3051;
            _3051.w = 1.0;
            _3052 = _3051;
        }
        else
        {
            _3052 = _341;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _3139 = float4(_3041, _3052.w);
            break;
        }
        float3 _3069 = _3041 * Frame.iblParams.x;
        float3 _3128;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _3112;
            do
            {
                float _3080 = precise::min(_3069.x, precise::min(_3069.y, _3069.z));
                float _3088;
                if (_3080 < 0.07999999821186065673828125)
                {
                    _3088 = _3080 - ((6.25 * _3080) * _3080);
                }
                else
                {
                    _3088 = 0.039999999105930328369140625;
                }
                float3 _3090 = _3069 - float3(_3088);
                float _3095 = precise::max(_3090.x, precise::max(_3090.y, _3090.z));
                if (_3095 < 0.7599999904632568359375)
                {
                    _3112 = _3090;
                    break;
                }
                float _3101 = 1.0 - (0.0576000027358531951904296875 / (_3095 + (-0.519999980926513671875)));
                _3112 = mix(_3090 * (_3101 / _3095), float3(1.0) * _3101, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_3095 - _3101)) + 1.0))));
                break;
            } while(false);
            _3128 = _3112;
        }
        else
        {
            float3 _3127;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _3116 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _3069;
                _3127 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_3116 * (_3116 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_3116 * ((_3116 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _3127 = _3069;
            }
            _3128 = _3127;
        }
        float3 _3133;
        if (Frame.frameFlags.x != 0u)
        {
            _3133 = powr(_3128, float3(0.454545438289642333984375));
        }
        else
        {
            _3133 = _3128;
        }
        _3139 = float4(_3133, _3052.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _3139;
    return out;
}

