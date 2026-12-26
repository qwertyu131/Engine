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

struct type_Object
{
    float4x4 world;
    float4x4 normalMatrix;
    uint4 morphInfo;
    float4 morphWeights[2];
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

constant float4 _306 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], constant type_MaterialExt& MaterialExt [[buffer(4)]], constant type_Object& Object [[buffer(5)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> transmissionFramebufferTexture [[texture(7)]], texture2d<float> shadowAtlasOpaque [[texture(8)]], texture2d<float> baseColorTexture [[texture(9)]], texture2d<float> metallicRoughnessTexture [[texture(10)]], texture2d<float> normalTexture [[texture(11)]], texture2d<float> occlusionTexture [[texture(12)]], texture2d<float> emissiveTexture [[texture(13)]], texture2d<float> clearcoatTexture [[texture(14)]], texture2d<float> clearcoatRoughnessTexture [[texture(15)]], texture2d<float> clearcoatNormalTexture [[texture(16)]], texture2d<float> sheenColorTexture [[texture(17)]], texture2d<float> sheenRoughnessTexture [[texture(18)]], texture2d<float> specularTexture [[texture(19)]], texture2d<float> specularColorTexture [[texture(20)]], texture2d<float> iridescenceTexture [[texture(21)]], texture2d<float> iridescenceThicknessTexture [[texture(22)]], texture2d<float> anisotropyTexture [[texture(23)]], texture2d<float> transmissionTexture [[texture(24)]], texture2d<float> thicknessTexture [[texture(25)]], texture2d<float> diffuseTransmissionTexture [[texture(26)]], texture2d<float> diffuseTransmissionColorTexture [[texture(27)]], texture2d<float> retroreflectionTexture [[texture(28)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler clearcoatSampler [[sampler(9)]], sampler sheenSampler [[sampler(10)]], sampler specularSampler [[sampler(11)]], sampler iridescenceSampler [[sampler(12)]], sampler anisotropySampler [[sampler(13)]], sampler transmissionSampler [[sampler(14)]], sampler diffuseTransmissionSampler [[sampler(15)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _4534;
    do
    {
        float2 _331 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _346 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _331) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _331) + Material.uvTransform[1u].z));
        float4 _348 = (Material.baseColorFactor * _346) * in.in_var_COLOR0;
        float4 _355;
        if (Material.materialFlags.x == 0u)
        {
            float4 _354 = _348;
            _354.w = 1.0;
            _355 = _354;
        }
        else
        {
            _355 = _348;
        }
        float3 _359 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _360 = fast::normalize(_359);
        float3 _361 = fast::normalize(in.in_var_TANGENT);
        float3 _362 = fast::normalize(in.in_var_BINORMAL);
        float3 _363 = fast::normalize(in.in_var_NORMAL);
        float3 _364 = dfdx(in.in_var_WORLD_POSITION);
        float3 _365 = dfdy(in.in_var_WORLD_POSITION);
        float3 _366 = cross(_364, _365);
        float3 _384;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _383;
            if (dot(_366, _366) > 1.0000000031710768509710513471353e-30)
            {
                float3 _375 = fast::normalize(_366);
                float3 _382;
                if (dot(_375, _359) < 0.0)
                {
                    _382 = -_375;
                }
                else
                {
                    _382 = _375;
                }
                _383 = _382;
            }
            else
            {
                _383 = _363;
            }
            _384 = _383;
        }
        else
        {
            _384 = _363;
        }
        float3 _391;
        float3 _392;
        float3 _393;
        if (!gl_FrontFacing)
        {
            _391 = -_362;
            _392 = -_361;
            _393 = -_384;
        }
        else
        {
            _391 = _362;
            _392 = _361;
            _393 = _384;
        }
        float2 _400 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _415 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _400) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _400) + Material.uvTransform[5u].z));
        bool _424;
        if (Material.materialFlags.z != 0u)
        {
            _424 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _424 = false;
        }
        float3 _443;
        if (_424)
        {
            float3 _433 = fast::normalize(((_415.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _443 = fast::normalize(((_392 * _433.x) + (_391 * _433.y)) + (_393 * _433.z));
        }
        else
        {
            _443 = _393;
        }
        float2 _450 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _465 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _450) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _450) + Material.uvTransform[3u].z));
        float2 _481 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _494 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _481) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _481) + MaterialExt.uvTransformExt[1u].z);
        bool _497 = MaterialExt.extFlags.z == 0u;
        float4 _562;
        if (_497)
        {
            _562 = clearcoatTexture.sample(clearcoatSampler, _494);
        }
        else
        {
            uint _501 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _509;
            if (_501 == 0u)
            {
                _509 = clearcoatTexture.sample(clearcoatSampler, _494);
            }
            else
            {
                _509 = float4(0.0);
            }
            float4 _517;
            if (_501 == 1u)
            {
                _517 = clearcoatTexture.sample(sheenSampler, _494);
            }
            else
            {
                _517 = _509;
            }
            float4 _525;
            if (_501 == 2u)
            {
                _525 = clearcoatTexture.sample(specularSampler, _494);
            }
            else
            {
                _525 = _517;
            }
            float4 _533;
            if (_501 == 3u)
            {
                _533 = clearcoatTexture.sample(iridescenceSampler, _494);
            }
            else
            {
                _533 = _525;
            }
            float4 _541;
            if (_501 == 4u)
            {
                _541 = clearcoatTexture.sample(anisotropySampler, _494);
            }
            else
            {
                _541 = _533;
            }
            float4 _549;
            if (_501 == 5u)
            {
                _549 = clearcoatTexture.sample(transmissionSampler, _494);
            }
            else
            {
                _549 = _541;
            }
            float4 _557;
            if (_501 == 6u)
            {
                _557 = clearcoatTexture.sample(diffuseTransmissionSampler, _494);
            }
            else
            {
                _557 = _549;
            }
            _562 = _557;
        }
        float2 _568 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _581 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _568) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _568) + MaterialExt.uvTransformExt[3u].z);
        float4 _646;
        if (_497)
        {
            _646 = clearcoatRoughnessTexture.sample(clearcoatSampler, _581);
        }
        else
        {
            uint _585 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _593;
            if (_585 == 0u)
            {
                _593 = clearcoatRoughnessTexture.sample(clearcoatSampler, _581);
            }
            else
            {
                _593 = float4(0.0);
            }
            float4 _601;
            if (_585 == 1u)
            {
                _601 = clearcoatRoughnessTexture.sample(sheenSampler, _581);
            }
            else
            {
                _601 = _593;
            }
            float4 _609;
            if (_585 == 2u)
            {
                _609 = clearcoatRoughnessTexture.sample(specularSampler, _581);
            }
            else
            {
                _609 = _601;
            }
            float4 _617;
            if (_585 == 3u)
            {
                _617 = clearcoatRoughnessTexture.sample(iridescenceSampler, _581);
            }
            else
            {
                _617 = _609;
            }
            float4 _625;
            if (_585 == 4u)
            {
                _625 = clearcoatRoughnessTexture.sample(anisotropySampler, _581);
            }
            else
            {
                _625 = _617;
            }
            float4 _633;
            if (_585 == 5u)
            {
                _633 = clearcoatRoughnessTexture.sample(transmissionSampler, _581);
            }
            else
            {
                _633 = _625;
            }
            float4 _641;
            if (_585 == 6u)
            {
                _641 = clearcoatRoughnessTexture.sample(diffuseTransmissionSampler, _581);
            }
            else
            {
                _641 = _633;
            }
            _646 = _641;
        }
        float2 _652 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _665 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _652) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _652) + MaterialExt.uvTransformExt[5u].z);
        float4 _730;
        if (_497)
        {
            _730 = clearcoatNormalTexture.sample(clearcoatSampler, _665);
        }
        else
        {
            uint _669 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _677;
            if (_669 == 0u)
            {
                _677 = clearcoatNormalTexture.sample(clearcoatSampler, _665);
            }
            else
            {
                _677 = float4(0.0);
            }
            float4 _685;
            if (_669 == 1u)
            {
                _685 = clearcoatNormalTexture.sample(sheenSampler, _665);
            }
            else
            {
                _685 = _677;
            }
            float4 _693;
            if (_669 == 2u)
            {
                _693 = clearcoatNormalTexture.sample(specularSampler, _665);
            }
            else
            {
                _693 = _685;
            }
            float4 _701;
            if (_669 == 3u)
            {
                _701 = clearcoatNormalTexture.sample(iridescenceSampler, _665);
            }
            else
            {
                _701 = _693;
            }
            float4 _709;
            if (_669 == 4u)
            {
                _709 = clearcoatNormalTexture.sample(anisotropySampler, _665);
            }
            else
            {
                _709 = _701;
            }
            float4 _717;
            if (_669 == 5u)
            {
                _717 = clearcoatNormalTexture.sample(transmissionSampler, _665);
            }
            else
            {
                _717 = _709;
            }
            float4 _725;
            if (_669 == 6u)
            {
                _725 = clearcoatNormalTexture.sample(diffuseTransmissionSampler, _665);
            }
            else
            {
                _725 = _717;
            }
            _730 = _725;
        }
        float2 _736 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _749 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _736) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _736) + MaterialExt.uvTransformExt[7u].z);
        float4 _814;
        if (_497)
        {
            _814 = sheenColorTexture.sample(sheenSampler, _749);
        }
        else
        {
            uint _753 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _761;
            if (_753 == 0u)
            {
                _761 = sheenColorTexture.sample(clearcoatSampler, _749);
            }
            else
            {
                _761 = float4(0.0);
            }
            float4 _769;
            if (_753 == 1u)
            {
                _769 = sheenColorTexture.sample(sheenSampler, _749);
            }
            else
            {
                _769 = _761;
            }
            float4 _777;
            if (_753 == 2u)
            {
                _777 = sheenColorTexture.sample(specularSampler, _749);
            }
            else
            {
                _777 = _769;
            }
            float4 _785;
            if (_753 == 3u)
            {
                _785 = sheenColorTexture.sample(iridescenceSampler, _749);
            }
            else
            {
                _785 = _777;
            }
            float4 _793;
            if (_753 == 4u)
            {
                _793 = sheenColorTexture.sample(anisotropySampler, _749);
            }
            else
            {
                _793 = _785;
            }
            float4 _801;
            if (_753 == 5u)
            {
                _801 = sheenColorTexture.sample(transmissionSampler, _749);
            }
            else
            {
                _801 = _793;
            }
            float4 _809;
            if (_753 == 6u)
            {
                _809 = sheenColorTexture.sample(diffuseTransmissionSampler, _749);
            }
            else
            {
                _809 = _801;
            }
            _814 = _809;
        }
        float2 _820 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _833 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _820) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _820) + MaterialExt.uvTransformExt[9u].z);
        float4 _898;
        if (_497)
        {
            _898 = sheenRoughnessTexture.sample(sheenSampler, _833);
        }
        else
        {
            uint _837 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _845;
            if (_837 == 0u)
            {
                _845 = sheenRoughnessTexture.sample(clearcoatSampler, _833);
            }
            else
            {
                _845 = float4(0.0);
            }
            float4 _853;
            if (_837 == 1u)
            {
                _853 = sheenRoughnessTexture.sample(sheenSampler, _833);
            }
            else
            {
                _853 = _845;
            }
            float4 _861;
            if (_837 == 2u)
            {
                _861 = sheenRoughnessTexture.sample(specularSampler, _833);
            }
            else
            {
                _861 = _853;
            }
            float4 _869;
            if (_837 == 3u)
            {
                _869 = sheenRoughnessTexture.sample(iridescenceSampler, _833);
            }
            else
            {
                _869 = _861;
            }
            float4 _877;
            if (_837 == 4u)
            {
                _877 = sheenRoughnessTexture.sample(anisotropySampler, _833);
            }
            else
            {
                _877 = _869;
            }
            float4 _885;
            if (_837 == 5u)
            {
                _885 = sheenRoughnessTexture.sample(transmissionSampler, _833);
            }
            else
            {
                _885 = _877;
            }
            float4 _893;
            if (_837 == 6u)
            {
                _893 = sheenRoughnessTexture.sample(diffuseTransmissionSampler, _833);
            }
            else
            {
                _893 = _885;
            }
            _898 = _893;
        }
        float2 _904 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _917 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _904) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _904) + MaterialExt.uvTransformExt[11u].z);
        float4 _982;
        if (_497)
        {
            _982 = specularTexture.sample(specularSampler, _917);
        }
        else
        {
            uint _921 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _929;
            if (_921 == 0u)
            {
                _929 = specularTexture.sample(clearcoatSampler, _917);
            }
            else
            {
                _929 = float4(0.0);
            }
            float4 _937;
            if (_921 == 1u)
            {
                _937 = specularTexture.sample(sheenSampler, _917);
            }
            else
            {
                _937 = _929;
            }
            float4 _945;
            if (_921 == 2u)
            {
                _945 = specularTexture.sample(specularSampler, _917);
            }
            else
            {
                _945 = _937;
            }
            float4 _953;
            if (_921 == 3u)
            {
                _953 = specularTexture.sample(iridescenceSampler, _917);
            }
            else
            {
                _953 = _945;
            }
            float4 _961;
            if (_921 == 4u)
            {
                _961 = specularTexture.sample(anisotropySampler, _917);
            }
            else
            {
                _961 = _953;
            }
            float4 _969;
            if (_921 == 5u)
            {
                _969 = specularTexture.sample(transmissionSampler, _917);
            }
            else
            {
                _969 = _961;
            }
            float4 _977;
            if (_921 == 6u)
            {
                _977 = specularTexture.sample(diffuseTransmissionSampler, _917);
            }
            else
            {
                _977 = _969;
            }
            _982 = _977;
        }
        float2 _988 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _1001 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _988) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _988) + MaterialExt.uvTransformExt[13u].z);
        float4 _1066;
        if (_497)
        {
            _1066 = specularColorTexture.sample(specularSampler, _1001);
        }
        else
        {
            uint _1005 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _1013;
            if (_1005 == 0u)
            {
                _1013 = specularColorTexture.sample(clearcoatSampler, _1001);
            }
            else
            {
                _1013 = float4(0.0);
            }
            float4 _1021;
            if (_1005 == 1u)
            {
                _1021 = specularColorTexture.sample(sheenSampler, _1001);
            }
            else
            {
                _1021 = _1013;
            }
            float4 _1029;
            if (_1005 == 2u)
            {
                _1029 = specularColorTexture.sample(specularSampler, _1001);
            }
            else
            {
                _1029 = _1021;
            }
            float4 _1037;
            if (_1005 == 3u)
            {
                _1037 = specularColorTexture.sample(iridescenceSampler, _1001);
            }
            else
            {
                _1037 = _1029;
            }
            float4 _1045;
            if (_1005 == 4u)
            {
                _1045 = specularColorTexture.sample(anisotropySampler, _1001);
            }
            else
            {
                _1045 = _1037;
            }
            float4 _1053;
            if (_1005 == 5u)
            {
                _1053 = specularColorTexture.sample(transmissionSampler, _1001);
            }
            else
            {
                _1053 = _1045;
            }
            float4 _1061;
            if (_1005 == 6u)
            {
                _1061 = specularColorTexture.sample(diffuseTransmissionSampler, _1001);
            }
            else
            {
                _1061 = _1053;
            }
            _1066 = _1061;
        }
        float2 _1072 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _1085 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _1072) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _1072) + MaterialExt.uvTransformExt[15u].z);
        float4 _1150;
        if (_497)
        {
            _1150 = iridescenceTexture.sample(iridescenceSampler, _1085);
        }
        else
        {
            uint _1089 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _1097;
            if (_1089 == 0u)
            {
                _1097 = iridescenceTexture.sample(clearcoatSampler, _1085);
            }
            else
            {
                _1097 = float4(0.0);
            }
            float4 _1105;
            if (_1089 == 1u)
            {
                _1105 = iridescenceTexture.sample(sheenSampler, _1085);
            }
            else
            {
                _1105 = _1097;
            }
            float4 _1113;
            if (_1089 == 2u)
            {
                _1113 = iridescenceTexture.sample(specularSampler, _1085);
            }
            else
            {
                _1113 = _1105;
            }
            float4 _1121;
            if (_1089 == 3u)
            {
                _1121 = iridescenceTexture.sample(iridescenceSampler, _1085);
            }
            else
            {
                _1121 = _1113;
            }
            float4 _1129;
            if (_1089 == 4u)
            {
                _1129 = iridescenceTexture.sample(anisotropySampler, _1085);
            }
            else
            {
                _1129 = _1121;
            }
            float4 _1137;
            if (_1089 == 5u)
            {
                _1137 = iridescenceTexture.sample(transmissionSampler, _1085);
            }
            else
            {
                _1137 = _1129;
            }
            float4 _1145;
            if (_1089 == 6u)
            {
                _1145 = iridescenceTexture.sample(diffuseTransmissionSampler, _1085);
            }
            else
            {
                _1145 = _1137;
            }
            _1150 = _1145;
        }
        float2 _1156 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1169 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _1156) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _1156) + MaterialExt.uvTransformExt[17u].z);
        float4 _1234;
        if (_497)
        {
            _1234 = iridescenceThicknessTexture.sample(iridescenceSampler, _1169);
        }
        else
        {
            uint _1173 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1181;
            if (_1173 == 0u)
            {
                _1181 = iridescenceThicknessTexture.sample(clearcoatSampler, _1169);
            }
            else
            {
                _1181 = float4(0.0);
            }
            float4 _1189;
            if (_1173 == 1u)
            {
                _1189 = iridescenceThicknessTexture.sample(sheenSampler, _1169);
            }
            else
            {
                _1189 = _1181;
            }
            float4 _1197;
            if (_1173 == 2u)
            {
                _1197 = iridescenceThicknessTexture.sample(specularSampler, _1169);
            }
            else
            {
                _1197 = _1189;
            }
            float4 _1205;
            if (_1173 == 3u)
            {
                _1205 = iridescenceThicknessTexture.sample(iridescenceSampler, _1169);
            }
            else
            {
                _1205 = _1197;
            }
            float4 _1213;
            if (_1173 == 4u)
            {
                _1213 = iridescenceThicknessTexture.sample(anisotropySampler, _1169);
            }
            else
            {
                _1213 = _1205;
            }
            float4 _1221;
            if (_1173 == 5u)
            {
                _1221 = iridescenceThicknessTexture.sample(transmissionSampler, _1169);
            }
            else
            {
                _1221 = _1213;
            }
            float4 _1229;
            if (_1173 == 6u)
            {
                _1229 = iridescenceThicknessTexture.sample(diffuseTransmissionSampler, _1169);
            }
            else
            {
                _1229 = _1221;
            }
            _1234 = _1229;
        }
        float2 _1240 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1253 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1240) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1240) + MaterialExt.uvTransformExt[19u].z);
        float4 _1318;
        if (_497)
        {
            _1318 = anisotropyTexture.sample(anisotropySampler, _1253);
        }
        else
        {
            uint _1257 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1265;
            if (_1257 == 0u)
            {
                _1265 = anisotropyTexture.sample(clearcoatSampler, _1253);
            }
            else
            {
                _1265 = float4(0.0);
            }
            float4 _1273;
            if (_1257 == 1u)
            {
                _1273 = anisotropyTexture.sample(sheenSampler, _1253);
            }
            else
            {
                _1273 = _1265;
            }
            float4 _1281;
            if (_1257 == 2u)
            {
                _1281 = anisotropyTexture.sample(specularSampler, _1253);
            }
            else
            {
                _1281 = _1273;
            }
            float4 _1289;
            if (_1257 == 3u)
            {
                _1289 = anisotropyTexture.sample(iridescenceSampler, _1253);
            }
            else
            {
                _1289 = _1281;
            }
            float4 _1297;
            if (_1257 == 4u)
            {
                _1297 = anisotropyTexture.sample(anisotropySampler, _1253);
            }
            else
            {
                _1297 = _1289;
            }
            float4 _1305;
            if (_1257 == 5u)
            {
                _1305 = anisotropyTexture.sample(transmissionSampler, _1253);
            }
            else
            {
                _1305 = _1297;
            }
            float4 _1313;
            if (_1257 == 6u)
            {
                _1313 = anisotropyTexture.sample(diffuseTransmissionSampler, _1253);
            }
            else
            {
                _1313 = _1305;
            }
            _1318 = _1313;
        }
        float2 _1324 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1337 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1324) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1324) + MaterialExt.uvTransformExt[29u].z);
        float4 _1402;
        if (_497)
        {
            _1402 = retroreflectionTexture.sample(anisotropySampler, _1337);
        }
        else
        {
            uint _1341 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1349;
            if (_1341 == 0u)
            {
                _1349 = retroreflectionTexture.sample(clearcoatSampler, _1337);
            }
            else
            {
                _1349 = float4(0.0);
            }
            float4 _1357;
            if (_1341 == 1u)
            {
                _1357 = retroreflectionTexture.sample(sheenSampler, _1337);
            }
            else
            {
                _1357 = _1349;
            }
            float4 _1365;
            if (_1341 == 2u)
            {
                _1365 = retroreflectionTexture.sample(specularSampler, _1337);
            }
            else
            {
                _1365 = _1357;
            }
            float4 _1373;
            if (_1341 == 3u)
            {
                _1373 = retroreflectionTexture.sample(iridescenceSampler, _1337);
            }
            else
            {
                _1373 = _1365;
            }
            float4 _1381;
            if (_1341 == 4u)
            {
                _1381 = retroreflectionTexture.sample(anisotropySampler, _1337);
            }
            else
            {
                _1381 = _1373;
            }
            float4 _1389;
            if (_1341 == 5u)
            {
                _1389 = retroreflectionTexture.sample(transmissionSampler, _1337);
            }
            else
            {
                _1389 = _1381;
            }
            float4 _1397;
            if (_1341 == 6u)
            {
                _1397 = retroreflectionTexture.sample(diffuseTransmissionSampler, _1337);
            }
            else
            {
                _1397 = _1389;
            }
            _1402 = _1397;
        }
        float2 _1408 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _1421 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _1408) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _1408) + MaterialExt.uvTransformExt[21u].z);
        float4 _1486;
        if (_497)
        {
            _1486 = transmissionTexture.sample(transmissionSampler, _1421);
        }
        else
        {
            uint _1425 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _1433;
            if (_1425 == 0u)
            {
                _1433 = transmissionTexture.sample(clearcoatSampler, _1421);
            }
            else
            {
                _1433 = float4(0.0);
            }
            float4 _1441;
            if (_1425 == 1u)
            {
                _1441 = transmissionTexture.sample(sheenSampler, _1421);
            }
            else
            {
                _1441 = _1433;
            }
            float4 _1449;
            if (_1425 == 2u)
            {
                _1449 = transmissionTexture.sample(specularSampler, _1421);
            }
            else
            {
                _1449 = _1441;
            }
            float4 _1457;
            if (_1425 == 3u)
            {
                _1457 = transmissionTexture.sample(iridescenceSampler, _1421);
            }
            else
            {
                _1457 = _1449;
            }
            float4 _1465;
            if (_1425 == 4u)
            {
                _1465 = transmissionTexture.sample(anisotropySampler, _1421);
            }
            else
            {
                _1465 = _1457;
            }
            float4 _1473;
            if (_1425 == 5u)
            {
                _1473 = transmissionTexture.sample(transmissionSampler, _1421);
            }
            else
            {
                _1473 = _1465;
            }
            float4 _1481;
            if (_1425 == 6u)
            {
                _1481 = transmissionTexture.sample(diffuseTransmissionSampler, _1421);
            }
            else
            {
                _1481 = _1473;
            }
            _1486 = _1481;
        }
        float2 _1492 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _1505 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _1492) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _1492) + MaterialExt.uvTransformExt[23u].z);
        float4 _1570;
        if (_497)
        {
            _1570 = thicknessTexture.sample(transmissionSampler, _1505);
        }
        else
        {
            uint _1509 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _1517;
            if (_1509 == 0u)
            {
                _1517 = thicknessTexture.sample(clearcoatSampler, _1505);
            }
            else
            {
                _1517 = float4(0.0);
            }
            float4 _1525;
            if (_1509 == 1u)
            {
                _1525 = thicknessTexture.sample(sheenSampler, _1505);
            }
            else
            {
                _1525 = _1517;
            }
            float4 _1533;
            if (_1509 == 2u)
            {
                _1533 = thicknessTexture.sample(specularSampler, _1505);
            }
            else
            {
                _1533 = _1525;
            }
            float4 _1541;
            if (_1509 == 3u)
            {
                _1541 = thicknessTexture.sample(iridescenceSampler, _1505);
            }
            else
            {
                _1541 = _1533;
            }
            float4 _1549;
            if (_1509 == 4u)
            {
                _1549 = thicknessTexture.sample(anisotropySampler, _1505);
            }
            else
            {
                _1549 = _1541;
            }
            float4 _1557;
            if (_1509 == 5u)
            {
                _1557 = thicknessTexture.sample(transmissionSampler, _1505);
            }
            else
            {
                _1557 = _1549;
            }
            float4 _1565;
            if (_1509 == 6u)
            {
                _1565 = thicknessTexture.sample(diffuseTransmissionSampler, _1505);
            }
            else
            {
                _1565 = _1557;
            }
            _1570 = _1565;
        }
        float2 _1576 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _1589 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _1576) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _1576) + MaterialExt.uvTransformExt[25u].z);
        float4 _1654;
        if (_497)
        {
            _1654 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1589);
        }
        else
        {
            uint _1593 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _1601;
            if (_1593 == 0u)
            {
                _1601 = diffuseTransmissionTexture.sample(clearcoatSampler, _1589);
            }
            else
            {
                _1601 = float4(0.0);
            }
            float4 _1609;
            if (_1593 == 1u)
            {
                _1609 = diffuseTransmissionTexture.sample(sheenSampler, _1589);
            }
            else
            {
                _1609 = _1601;
            }
            float4 _1617;
            if (_1593 == 2u)
            {
                _1617 = diffuseTransmissionTexture.sample(specularSampler, _1589);
            }
            else
            {
                _1617 = _1609;
            }
            float4 _1625;
            if (_1593 == 3u)
            {
                _1625 = diffuseTransmissionTexture.sample(iridescenceSampler, _1589);
            }
            else
            {
                _1625 = _1617;
            }
            float4 _1633;
            if (_1593 == 4u)
            {
                _1633 = diffuseTransmissionTexture.sample(anisotropySampler, _1589);
            }
            else
            {
                _1633 = _1625;
            }
            float4 _1641;
            if (_1593 == 5u)
            {
                _1641 = diffuseTransmissionTexture.sample(transmissionSampler, _1589);
            }
            else
            {
                _1641 = _1633;
            }
            float4 _1649;
            if (_1593 == 6u)
            {
                _1649 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1589);
            }
            else
            {
                _1649 = _1641;
            }
            _1654 = _1649;
        }
        float2 _1660 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _1673 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _1660) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _1660) + MaterialExt.uvTransformExt[27u].z);
        float4 _1738;
        if (_497)
        {
            _1738 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1673);
        }
        else
        {
            uint _1677 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _1685;
            if (_1677 == 0u)
            {
                _1685 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _1673);
            }
            else
            {
                _1685 = float4(0.0);
            }
            float4 _1693;
            if (_1677 == 1u)
            {
                _1693 = diffuseTransmissionColorTexture.sample(sheenSampler, _1673);
            }
            else
            {
                _1693 = _1685;
            }
            float4 _1701;
            if (_1677 == 2u)
            {
                _1701 = diffuseTransmissionColorTexture.sample(specularSampler, _1673);
            }
            else
            {
                _1701 = _1693;
            }
            float4 _1709;
            if (_1677 == 3u)
            {
                _1709 = diffuseTransmissionColorTexture.sample(iridescenceSampler, _1673);
            }
            else
            {
                _1709 = _1701;
            }
            float4 _1717;
            if (_1677 == 4u)
            {
                _1717 = diffuseTransmissionColorTexture.sample(anisotropySampler, _1673);
            }
            else
            {
                _1717 = _1709;
            }
            float4 _1725;
            if (_1677 == 5u)
            {
                _1725 = diffuseTransmissionColorTexture.sample(transmissionSampler, _1673);
            }
            else
            {
                _1725 = _1717;
            }
            float4 _1733;
            if (_1677 == 6u)
            {
                _1733 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1673);
            }
            else
            {
                _1733 = _1725;
            }
            _1738 = _1733;
        }
        float2 _1745 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1760 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1745) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1745) + Material.uvTransform[7u].z));
        float _1777;
        float3 _1778;
        if (Material.materialFlags2.x != 0u)
        {
            _1777 = Material.extParams0.y;
            _1778 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1777 = 1.5;
            _1778 = float3(0.039999999105930328369140625);
        }
        bool _1780 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1804;
        float3 _1805;
        if (_1780)
        {
            float3 _1796;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1796 = MaterialExt.sheen.xyz * _814.xyz;
            }
            else
            {
                _1796 = MaterialExt.sheen.xyz;
            }
            float _1803;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1803 = MaterialExt.sheen.w * _898.w;
            }
            else
            {
                _1803 = MaterialExt.sheen.w;
            }
            _1804 = _1803;
            _1805 = _1796;
        }
        else
        {
            _1804 = 0.0;
            _1805 = float3(0.0);
        }
        bool _1807 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1859;
        float3 _1860;
        float _1861;
        if (_1807)
        {
            float _1823;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1823 = MaterialExt.clearcoat.x * _562.x;
            }
            else
            {
                _1823 = MaterialExt.clearcoat.x;
            }
            float _1830;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1830 = MaterialExt.clearcoat.y * _646.y;
            }
            else
            {
                _1830 = MaterialExt.clearcoat.y;
            }
            float3 _1857;
            do
            {
                bool _1838;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1838 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1838 = false;
                }
                if (_1838)
                {
                    float3 _1848 = fast::normalize(((_730.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1857 = ((_392 * _1848.x) + (_391 * _1848.y)) + (_393 * _1848.z);
                    break;
                }
                _1857 = _393;
                break;
            } while(false);
            _1859 = _1823;
            _1860 = _1857;
            _1861 = fast::clamp(_1830, 0.0, 1.0);
        }
        else
        {
            _1859 = 0.0;
            _1860 = _393;
            _1861 = 0.0;
        }
        bool3 _1862 = bool3(_1807);
        float3 _1895;
        float3 _1896;
        float _1897;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1876;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1875 = float4(1.0);
                _1875.w = _982.w;
                _1876 = _1875;
            }
            else
            {
                _1876 = float4(1.0);
            }
            float4 _1882;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1882 = float4(_1066.x, _1066.y, _1066.z, _1876.w);
            }
            else
            {
                _1882 = _1876;
            }
            float _1893 = MaterialExt.specular.w * _1882.w;
            _1895 = precise::min((_1778 * MaterialExt.specular.xyz) * _1882.xyz, float3(1.0));
            _1896 = float3(_1893);
            _1897 = _1893;
        }
        else
        {
            _1895 = _1778;
            _1896 = float3(1.0);
            _1897 = 1.0;
        }
        bool _1899 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _1921;
        float _1922;
        if (_1899)
        {
            float _1912;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _1912 = MaterialExt.transmission.x * _1486.x;
            }
            else
            {
                _1912 = MaterialExt.transmission.x;
            }
            float _1920;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _1920 = MaterialExt.transmission.y;
            }
            else
            {
                _1920 = 0.0;
            }
            _1921 = _1912;
            _1922 = _1920;
        }
        else
        {
            _1921 = 0.0;
            _1922 = 0.0;
        }
        bool _1924 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _1943;
        float3 _1944;
        float _1945;
        if (_1924)
        {
            float _1942;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _1942 = MaterialExt.transmission.z * _1570.y;
            }
            else
            {
                _1942 = MaterialExt.transmission.z;
            }
            _1943 = _1942;
            _1944 = MaterialExt.attenuation.xyz;
            _1945 = MaterialExt.transmission.w;
        }
        else
        {
            _1943 = 0.0;
            _1944 = float3(0.0);
            _1945 = 0.0;
        }
        bool _1947 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _2002;
        float3 _2003;
        float _2004;
        if (_1947)
        {
            float _1963;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _1963 = MaterialExt.diffuseTransmission.w * _1654.w;
            }
            else
            {
                _1963 = MaterialExt.diffuseTransmission.w;
            }
            float3 _1970;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _1970 = MaterialExt.diffuseTransmission.xyz * _1738.xyz;
            }
            else
            {
                _1970 = MaterialExt.diffuseTransmission.xyz;
            }
            float _2001;
            if (_1924)
            {
                _2001 = (_1943 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _2001 = 1.0;
            }
            _2002 = _1963;
            _2003 = _1970;
            _2004 = _2001;
        }
        else
        {
            _2002 = 0.0;
            _2003 = float3(0.0);
            _2004 = 1.0;
        }
        bool _2006 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _2033;
        float _2034;
        float _2035;
        if (_2006)
        {
            float _2023;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _2023 = MaterialExt.iridescence.x * _1150.x;
            }
            else
            {
                _2023 = MaterialExt.iridescence.x;
            }
            float _2032;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _2032 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1234.y);
            }
            else
            {
                _2032 = MaterialExt.iridescence.w;
            }
            _2033 = _2023;
            _2034 = MaterialExt.iridescence.y;
            _2035 = _2032;
        }
        else
        {
            _2033 = 0.0;
            _2034 = 1.2999999523162841796875;
            _2035 = 0.0;
        }
        bool _2037 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _2079;
        float3 _2080;
        float _2081;
        if (_2037)
        {
            float2 _2050;
            float _2051;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _2050 = (_1318.xy * 2.0) - float2(1.0);
                _2051 = _1318.z;
            }
            else
            {
                _2050 = float2(1.0, 0.0);
                _2051 = 1.0;
            }
            float _2054 = cos(MaterialExt.anisotropy.y);
            float _2055 = sin(MaterialExt.anisotropy.y);
            float3 _2065 = fast::normalize(float3((_2054 * _2050.x) - (_2055 * _2050.y), (_2055 * _2050.x) + (_2054 * _2050.y), 0.0));
            float3 _2073 = ((_392 * _2065.x) + (_391 * _2065.y)) + (_443 * _2065.z);
            _2079 = _2073;
            _2080 = cross(_393, _2073);
            _2081 = fast::clamp(MaterialExt.anisotropy.x * _2051, 0.0, 1.0);
        }
        else
        {
            _2079 = _392;
            _2080 = _391;
            _2081 = 0.0;
        }
        float _2097;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _2096;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _2096 = MaterialExt.retroreflection.x * _1402.x;
            }
            else
            {
                _2096 = MaterialExt.retroreflection.x;
            }
            _2097 = _2096;
        }
        else
        {
            _2097 = 0.0;
        }
        float _2098 = fast::clamp(fast::clamp(Material.pbrParams.y * _465.y, 0.0, 1.0), 0.0, 1.0);
        float _2100 = _2098 * _2098;
        float _2101 = dot(_443, _360);
        float _2102 = fast::clamp(_2101, 0.0, 1.0);
        float3 _2376;
        float3 _2377;
        float _2378;
        if (_2006)
        {
            float _2108;
            float _2114;
            bool _2115;
            float3 _2243;
            do
            {
                _2108 = mix(1.0, _2034, smoothstep(0.0, 0.02999999932944774627685546875, _2035));
                _2114 = 1.0 - ((1.0 / (_2108 * _2108)) * (1.0 - (_2102 * _2102)));
                _2115 = _2114 < 0.0;
                if (_2115)
                {
                    _2243 = float3(1.0);
                    break;
                }
                float _2118 = sqrt(_2114);
                float _2121 = (_2108 - 1.0) / (_2108 + 1.0);
                float _2122 = _2121 * _2121;
                float _2124 = fast::clamp(1.0 - _2102, 0.0, 1.0);
                float _2125 = _2124 * _2124;
                float _2130 = _2122 + ((1.0 - _2122) * ((_2124 * _2125) * _2125));
                float _2131 = 1.0 - _2130;
                bool _2132 = _2108 < 1.0;
                float _2134 = 0.0;
                float _2135 = 3.1415927410125732421875;
                float3 _2138 = sqrt(fast::clamp(_1895, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2141 = (float3(1.0) + _2138) / (float3(1.0) - _2138);
                float3 _2142 = float3(_2108);
                float3 _2145 = (_2141 - _2142) / (_2141 + _2142);
                float3 _2146 = _2145 * _2145;
                float _2148 = fast::clamp(1.0 - _2118, 0.0, 1.0);
                float _2149 = _2148 * _2148;
                float3 _2154 = _2146 + ((float3(1.0) - _2146) * ((_2148 * _2149) * _2149));
                float3 _2158 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2141.x < _2108));
                float3 _2164;
                if (_2141.y < _2108)
                {
                    float3 _2163 = _2158;
                    _2163.y = 3.1415927410125732421875;
                    _2164 = _2163;
                }
                else
                {
                    _2164 = _2158;
                }
                float3 _2170;
                if (_2141.z < _2108)
                {
                    float3 _2169 = _2164;
                    _2169.z = 3.1415927410125732421875;
                    _2170 = _2169;
                }
                else
                {
                    _2170 = _2164;
                }
                float _2173 = ((2.0 * _2108) * _2035) * _2118;
                float3 _2175 = float3(_2132 ? 0.0 : 3.1415927410125732421875) + _2170;
                float3 _2177 = fast::clamp(_2154 * _2130, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2178 = sqrt(_2177);
                float3 _2182 = (_2154 * (_2131 * _2131)) / (float3(1.0) - _2177);
                float3 _2187 = (_2182 - float3(_2131)) * _2178;
                float3 _2188 = _2175 * 1.0;
                float _2194 = _2173 * _2173;
                float3 _2198 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2173 * 6.2831850833333646733080968260765e-09)) + _2188)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2194 * (-3.9478415652677374052086090028268e-17)));
                _2198.x = _2198.x + ((1.6440829142538859741762280464172e-08 * cos((_2173 * 0.014073706232011318206787109375) + _2188.x)) * exp(_2194 * (-1.7876617164347408106550574302673e-07)));
                float3 _2216 = _2175 * 2.0;
                float3 _2225 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2173 * 1.2566370166666729346616193652153e-08)) + _2216)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2194 * (-1.5791366261070949620834436011307e-16)));
                _2225.x = _2225.x + ((1.6440829142538859741762280464172e-08 * cos((_2173 * 0.02814741246402263641357421875) + _2216.x)) * exp(_2194 * (-7.1506468657389632426202297210693e-07)));
                _2243 = precise::max(((float3(_2130) + _2182) + (_2187 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2198 * float3(9358914.0))) * 2.0))) + ((_2187 * _2178) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2225 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _2373;
            do
            {
                if (_2115)
                {
                    _2373 = float3(1.0);
                    break;
                }
                float _2248 = sqrt(_2114);
                float _2251 = (_2108 - 1.0) / (_2108 + 1.0);
                float _2252 = _2251 * _2251;
                float _2254 = fast::clamp(1.0 - _2102, 0.0, 1.0);
                float _2255 = _2254 * _2254;
                float _2260 = _2252 + ((1.0 - _2252) * ((_2254 * _2255) * _2255));
                float _2261 = 1.0 - _2260;
                bool _2262 = _2108 < 1.0;
                float _2264 = 0.0;
                float _2265 = 3.1415927410125732421875;
                float3 _2268 = sqrt(fast::clamp(_355.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2271 = (float3(1.0) + _2268) / (float3(1.0) - _2268);
                float3 _2272 = float3(_2108);
                float3 _2275 = (_2271 - _2272) / (_2271 + _2272);
                float3 _2276 = _2275 * _2275;
                float _2278 = fast::clamp(1.0 - _2248, 0.0, 1.0);
                float _2279 = _2278 * _2278;
                float3 _2284 = _2276 + ((float3(1.0) - _2276) * ((_2278 * _2279) * _2279));
                float3 _2288 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2271.x < _2108));
                float3 _2294;
                if (_2271.y < _2108)
                {
                    float3 _2293 = _2288;
                    _2293.y = 3.1415927410125732421875;
                    _2294 = _2293;
                }
                else
                {
                    _2294 = _2288;
                }
                float3 _2300;
                if (_2271.z < _2108)
                {
                    float3 _2299 = _2294;
                    _2299.z = 3.1415927410125732421875;
                    _2300 = _2299;
                }
                else
                {
                    _2300 = _2294;
                }
                float _2303 = ((2.0 * _2108) * _2035) * _2248;
                float3 _2305 = float3(_2262 ? 0.0 : 3.1415927410125732421875) + _2300;
                float3 _2307 = fast::clamp(_2284 * _2260, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2308 = sqrt(_2307);
                float3 _2312 = (_2284 * (_2261 * _2261)) / (float3(1.0) - _2307);
                float3 _2317 = (_2312 - float3(_2261)) * _2308;
                float3 _2318 = _2305 * 1.0;
                float _2324 = _2303 * _2303;
                float3 _2328 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2303 * 6.2831850833333646733080968260765e-09)) + _2318)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2324 * (-3.9478415652677374052086090028268e-17)));
                _2328.x = _2328.x + ((1.6440829142538859741762280464172e-08 * cos((_2303 * 0.014073706232011318206787109375) + _2318.x)) * exp(_2324 * (-1.7876617164347408106550574302673e-07)));
                float3 _2346 = _2305 * 2.0;
                float3 _2355 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2303 * 1.2566370166666729346616193652153e-08)) + _2346)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2324 * (-1.5791366261070949620834436011307e-16)));
                _2355.x = _2355.x + ((1.6440829142538859741762280464172e-08 * cos((_2303 * 0.02814741246402263641357421875) + _2346.x)) * exp(_2324 * (-7.1506468657389632426202297210693e-07)));
                _2373 = precise::max(((float3(_2260) + _2312) + (_2317 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2328 * float3(9358914.0))) * 2.0))) + ((_2317 * _2308) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2355 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _2376 = _2373;
            _2377 = _2243;
            _2378 = (_2035 == 0.0) ? 0.0 : _2033;
        }
        else
        {
            _2376 = float3(0.0);
            _2377 = float3(0.0);
            _2378 = _2033;
        }
        float3 _2391;
        if (_1807)
        {
            float3 _2383 = float3(0.959999978542327880859375);
            float3 _2384 = float3(1.0);
            _2391 = select(float3(0.0), float3(0.039999999105930328369140625), _1862) + (select(float3(1.0), float3(0.959999978542327880859375), _1862) * powr(fast::clamp(1.0 - fast::clamp(dot(_1860, _360), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _2391 = float3(0.0);
        }
        float3x3 _2403 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _2406 = irradianceEnvTexture.sample(envSampler, (_443 * _2403));
        float3 _2411 = (_2406.xyz * Frame.iblParams.y) * _355.xyz;
        float3 _2442;
        if (_1947)
        {
            float4 _2419 = irradianceEnvTexture.sample(envSampler, ((-_443) * _2403));
            float3 _2422 = (_2419.xyz * Frame.iblParams.y) * _2003;
            float3 _2439;
            if (_1924)
            {
                float3 _2438;
                do
                {
                    if (_1945 == 0.0)
                    {
                        _2438 = _2422;
                        break;
                    }
                    if (_2004 == 0.0)
                    {
                        _2438 = _2422;
                        break;
                    }
                    _2438 = powr(_1944, float3(precise::min(_2004 / _1945, 3.0000000054977557577780399428115e+38))) * _2422;
                    break;
                } while(false);
                _2439 = _2438;
            }
            else
            {
                _2439 = _2422;
            }
            _2442 = mix(_2411, _2439, float3(_2002));
        }
        else
        {
            _2442 = _2411;
        }
        float3 _2914;
        if (_1899)
        {
            float3 _2882;
            float _2883;
            if (_1922 != 0.0)
            {
                float _2573 = ((_1777 - 1.0) * 0.02500000037252902984619140625) * _1922;
                float _2574 = _1777 - _2573;
                float _2575 = _1777 + _2573;
                float3 _2576 = -_360;
                float3 _2577 = fast::normalize(_443);
                float3 _2579 = refract(_2576, _2577, 1.0 / _2574);
                float3 _2580 = -_2577;
                float _2581 = dot(_2579, _2579);
                bool _2586;
                if (_2581 > 0.0)
                {
                    _2586 = _2581 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2586 = false;
                }
                float3 _2590;
                if (_2586)
                {
                    _2590 = fast::normalize(_2579);
                }
                else
                {
                    _2590 = _2580;
                }
                float _2633;
                float _2634;
                bool _2641;
                float3 _2606 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2616 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2590 * _1943) * _2606), 1.0);
                float2 _2620 = _2616.xy / float2(_2616.w);
                float2 _2627 = float2((_2620.x * 0.5) + 0.5, 0.5 - (_2620.y * 0.5));
                float3 _2694;
                do
                {
                    _2633 = float(Frame.frameFlags.z & 65535u);
                    _2634 = log2(_2633);
                    float _2639 = _2634 * (_2098 * fast::clamp((_2574 * 2.0) - 2.0, 0.0, 1.0));
                    _2641 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_2641)
                    {
                        _2694 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2627, level(_2639)).xyz;
                        break;
                    }
                    float _2650 = exp2(_2639) - 1.0;
                    if (_2650 < 0.5)
                    {
                        _2694 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2627, level(0.0)).xyz;
                        break;
                    }
                    float _2660 = (0.5 * _2650) / _2633;
                    float _2663 = -_2660;
                    _2694 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2627 + float2(_2663)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2627 + float2(_2660, _2663)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2627 + float2(_2663, _2660)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2627 + float2(_2660)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2697 = refract(_2576, _2577, 1.0 / _1777);
                float _2698 = dot(_2697, _2697);
                bool _2703;
                if (_2698 > 0.0)
                {
                    _2703 = _2698 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2703 = false;
                }
                float3 _2707;
                if (_2703)
                {
                    _2707 = fast::normalize(_2697);
                }
                else
                {
                    _2707 = _2580;
                }
                float4 _2715 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2707 * _1943) * _2606), 1.0);
                float2 _2719 = _2715.xy / float2(_2715.w);
                float2 _2726 = float2((_2719.x * 0.5) + 0.5, 0.5 - (_2719.y * 0.5));
                float3 _2786;
                do
                {
                    float _2733 = _2634 * (_2098 * fast::clamp((_1777 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2641)
                    {
                        _2786 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2726, level(_2733)).xyz;
                        break;
                    }
                    float _2742 = exp2(_2733) - 1.0;
                    if (_2742 < 0.5)
                    {
                        _2786 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2726, level(0.0)).xyz;
                        break;
                    }
                    float _2752 = (0.5 * _2742) / _2633;
                    float _2755 = -_2752;
                    _2786 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2726 + float2(_2755)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2726 + float2(_2752, _2755)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2726 + float2(_2755, _2752)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2726 + float2(_2752)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2789 = refract(_2576, _2577, 1.0 / _2575);
                float _2790 = dot(_2789, _2789);
                bool _2795;
                if (_2790 > 0.0)
                {
                    _2795 = _2790 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2795 = false;
                }
                float3 _2799;
                if (_2795)
                {
                    _2799 = fast::normalize(_2789);
                }
                else
                {
                    _2799 = _2580;
                }
                float3 _2801 = (_2799 * _1943) * _2606;
                float4 _2808 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2801, 1.0);
                float2 _2812 = _2808.xy / float2(_2808.w);
                float2 _2819 = float2((_2812.x * 0.5) + 0.5, 0.5 - (_2812.y * 0.5));
                float3 _2879;
                do
                {
                    float _2826 = _2634 * (_2098 * fast::clamp((_2575 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2641)
                    {
                        _2879 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2819, level(_2826)).xyz;
                        break;
                    }
                    float _2835 = exp2(_2826) - 1.0;
                    if (_2835 < 0.5)
                    {
                        _2879 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2819, level(0.0)).xyz;
                        break;
                    }
                    float _2845 = (0.5 * _2835) / _2633;
                    float _2848 = -_2845;
                    _2879 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2819 + float2(_2848)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2819 + float2(_2845, _2848)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2819 + float2(_2848, _2845)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2819 + float2(_2845)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _2882 = float3(_2694.x, _2786.y, _2879.z);
                _2883 = length(_2801);
            }
            else
            {
                float3 _2452 = fast::normalize(_443);
                float3 _2454 = refract(-_360, _2452, 1.0 / _1777);
                float _2456 = dot(_2454, _2454);
                bool _2461;
                if (_2456 > 0.0)
                {
                    _2461 = _2456 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2461 = false;
                }
                float3 _2465;
                if (_2461)
                {
                    _2465 = fast::normalize(_2454);
                }
                else
                {
                    _2465 = -_2452;
                }
                float3 _2483 = (_2465 * _1943) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2492 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2483, 1.0);
                float2 _2496 = _2492.xy / float2(_2492.w);
                float2 _2503 = float2((_2496.x * 0.5) + 0.5, 0.5 - (_2496.y * 0.5));
                float3 _2570;
                do
                {
                    float _2509 = float(Frame.frameFlags.z & 65535u);
                    float _2515 = log2(_2509) * (_2098 * fast::clamp((_1777 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _2570 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2503, level(_2515)).xyz;
                        break;
                    }
                    float _2526 = exp2(_2515) - 1.0;
                    if (_2526 < 0.5)
                    {
                        _2570 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2503, level(0.0)).xyz;
                        break;
                    }
                    float _2536 = (0.5 * _2526) / _2509;
                    float _2539 = -_2536;
                    _2570 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2503 + float2(_2539)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2503 + float2(_2536, _2539)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2503 + float2(_2539, _2536)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2503 + float2(_2536)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _2882 = _2570;
                _2883 = length(_2483);
            }
            float3 _2897;
            do
            {
                if (_1945 == 0.0)
                {
                    _2897 = _2882;
                    break;
                }
                if (_2883 == 0.0)
                {
                    _2897 = _2882;
                    break;
                }
                _2897 = powr(_1944, float3(precise::min(_2883 / _1945, 3.0000000054977557577780399428115e+38))) * _2882;
                break;
            } while(false);
            float4 _2903 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(_2102, _2098), float2(0.0), float2(1.0)), level(0.0));
            _2914 = mix(_2442, ((float3(1.0) - ((_1895 * _2903.x) + (float3(1.0) * _2903.y))) * _2897) * _355.xyz, float3(_1921));
        }
        else
        {
            _2914 = _2442;
        }
        float2 _2916 = fast::clamp(float2(_2102, _2098), float2(0.0), float2(1.0));
        float4 _2920 = brdfLutTexture.sample(brdfLutSampler, _2916);
        float _2921 = 1.0 - _2098;
        float3 _2922 = float3(_2921);
        float _2925 = 1.0 - _2102;
        float _2926 = powr(_2925, 5.0);
        float _2929 = _2920.x;
        float _2931 = _2920.y;
        float3 _2934 = (((_355.xyz + ((precise::max(_2922, _355.xyz) - _355.xyz) * _2926)) * _2929) + float3(_2931)) * 1.0;
        float _2936 = 1.0 - (_2929 + _2931);
        float3 _2937 = float3(1.0) - _355.xyz;
        float3 _2940 = (_355.xyz + (_2937 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _2946 = _2934 + (((_2934 * _2936) * _2940) / (float3(1.0) - (_2940 * _2936)));
        float4 _2950 = brdfLutTexture.sample(brdfLutSampler, _2916);
        float _2955 = _2950.x;
        float _2957 = _2950.y;
        float3 _2960 = (((_1895 + ((precise::max(_2922, _1895) - _1895) * _2926)) * _2955) + float3(_2957)) * _1897;
        float _2962 = 1.0 - (_2955 + _2957);
        float3 _2963 = float3(1.0) - _1895;
        float3 _2966 = (_1895 + (_2963 * float3(0.0476190485060214996337890625))) * _1897;
        float3 _2972 = _2960 + (((_2960 * _2962) * _2966) / (float3(1.0) - (_2966 * _2962)));
        float3 _3016;
        if (_2037)
        {
            float _2994 = 1.0 - (_2081 * _2921);
            _3016 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_360, fast::normalize(mix(cross(cross(_2080, _360), _2080), _443, float3(((_2994 * _2994) * _2994) * _2994))))) * _2403), level(_2098 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3016 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_360, _443)) * _2403), level(_2098 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _3017 = _2946 * _3016;
        float3 _3018 = mix(_2914, _3016, _2972);
        float3 _3034;
        float3 _3035;
        if (_2006)
        {
            float3 _3022 = float3(_2378);
            _3034 = mix(_3018, (_2914 * (1.0 - precise::max(_2377.x, precise::max(_2377.y, _2377.z)))) + (_2377 * _3016), _3022);
            _3035 = mix(_3017, _3016 * _2376, _3022);
        }
        else
        {
            _3034 = _3018;
            _3035 = _3017;
        }
        bool _3036 = _2097 != 0.0;
        float3 _3108;
        float3 _3109;
        if (_3036)
        {
            float3 _3041 = ((_443 * 2.0) * _2101) - _360;
            float3 _3085;
            if (_2037)
            {
                float _3063 = 1.0 - (_2081 * _2921);
                _3085 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3041, fast::normalize(mix(cross(cross(_2080, _3041), _2080), _443, float3(((_3063 * _3063) * _3063) * _3063))))) * _2403), level(_2098 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _3085 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3041, _443)) * _2403), level(_2098 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _3086 = _2946 * _3085;
            float3 _3087 = mix(_2914, _3085, _2972);
            float3 _3103;
            float3 _3104;
            if (_2006)
            {
                float3 _3091 = float3(_2378);
                _3103 = mix(_3087, (_2914 * (1.0 - precise::max(_2377.x, precise::max(_2377.y, _2377.z)))) + (_2377 * _3085), _3091);
                _3104 = mix(_3086, _3085 * _2376, _3091);
            }
            else
            {
                _3103 = _3087;
                _3104 = _3086;
            }
            float3 _3105 = float3(_2097);
            _3108 = mix(_3035, _3104, _3105);
            _3109 = mix(_3034, _3103, _3105);
        }
        else
        {
            _3108 = _3035;
            _3109 = _3034;
        }
        float3 _3127;
        if (_1807)
        {
            _3127 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_360, _1860)) * _2403), level(_1861 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3127 = float3(0.0);
        }
        float _3166;
        float3 _3167;
        if (_1780)
        {
            float2 _3137 = float2(_2102, _1804);
            _3166 = 1.0 - (precise::max(precise::max(_1805.x, _1805.y), _1805.z) * sheenELutTexture.sample(brdfLutSampler, _3137, level(0.0)).x);
            _3167 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_360, _443)) * _2403), level(_1804 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1805) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_3137, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _3166 = 1.0;
            _3167 = float3(0.0);
        }
        float3 _3168 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _465.z, 0.0, 1.0), 0.0, 1.0));
        float3 _3172 = _2391 * (_1807 ? _1859 : 0.0);
        float3 _3179 = mix(_3167 + (mix(_3109, _3108, _3168) * _3166), _3127, _3172) * (1.0 + (Material.pbrParams.w * (_1760.x - 1.0)));
        float3 _4397;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _3187 = ((_443 * 2.0) * _2101) - _360;
            uint _3188 = min(Lights.lightInfo.x, 64u);
            float3 _3190;
            _3190 = float3(0.0);
            float3 _3191;
            for (uint _3193 = 0u; _3193 < _3188; _3190 = _3191, _3193++)
            {
                uint _3198 = 4u * _3193;
                uint _3201 = _3198 + 2u;
                uint _3204 = _3198 + 3u;
                float3 _3216;
                if (uint(Lights.lights[_3204].y) != 0u)
                {
                    _3216 = Lights.lights[_3201].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _3216 = -Lights.lights[_3198].xyz;
                }
                float3 _3217 = fast::normalize(_3216);
                float3 _3219 = fast::normalize(_3217 + _360);
                float _3221 = fast::clamp(dot(_443, _3217), 0.0, 1.0);
                float _3222 = dot(_443, _3219);
                float _3223 = fast::clamp(_3222, 0.0, 1.0);
                uint _3224 = _3198 + 1u;
                uint _3230 = uint(Lights.lights[_3204].y);
                bool _3231 = _3230 != 0u;
                float _3251;
                if (_3231)
                {
                    float _3235 = length(_3216);
                    float _3250;
                    do
                    {
                        if (Lights.lights[_3198].w <= 0.0)
                        {
                            _3250 = 1.0 / powr(_3235, 2.0);
                            break;
                        }
                        _3250 = precise::max(precise::min(1.0 - powr(_3235 / Lights.lights[_3198].w, 4.0), 1.0), 0.0) / powr(_3235, 2.0);
                        break;
                    } while(false);
                    _3251 = _3250;
                }
                else
                {
                    _3251 = 1.0;
                }
                bool _3252 = _3230 == 2u;
                float _3275;
                if (_3252)
                {
                    float _3274;
                    do
                    {
                        float _3263 = dot(fast::normalize(Lights.lights[_3198].xyz), fast::normalize(-_3216));
                        if (_3263 > Lights.lights[_3204].x)
                        {
                            if (_3263 < Lights.lights[_3201].w)
                            {
                                float _3272 = (_3263 - Lights.lights[_3204].x) / (Lights.lights[_3201].w - Lights.lights[_3204].x);
                                _3274 = _3272 * _3272;
                                break;
                            }
                            _3274 = 1.0;
                            break;
                        }
                        _3274 = 0.0;
                        break;
                    } while(false);
                    _3275 = _3274;
                }
                else
                {
                    _3275 = 1.0;
                }
                float3 _3280 = Lights.lights[_3224].xyz * ((_3251 * _3275) * Lights.lights[_3224].w);
                uint _3284 = uint(precise::max(Lights.lights[_3204].z, 0.0));
                uint _3287 = uint(precise::max(Lights.lights[_3204].w, 1.0));
                bool _3288 = Lights.lights[_3204].z >= 0.0;
                bool _3289 = _3230 == 0u;
                uint _3355;
                bool _3356;
                if (_3289)
                {
                    float _3330 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _3332;
                    bool _3335;
                    _3332 = _3284;
                    _3335 = false;
                    bool _3336;
                    uint _3333;
                    for (uint _3337 = 0u; _3337 < _3287; _3332 = _3333, _3335 = _3336, _3337++)
                    {
                        bool _3342 = !_3335;
                        bool _3349;
                        if (_3342)
                        {
                            _3349 = _3330 <= Shadows.shadowRects[_3284 + _3337].w;
                        }
                        else
                        {
                            _3349 = false;
                        }
                        if (_3349)
                        {
                            _3333 = _3284 + _3337;
                        }
                        else
                        {
                            _3333 = _3332;
                        }
                        _3336 = _3342 ? _3349 : true;
                    }
                    _3355 = _3332;
                    _3356 = _3288 ? _3335 : false;
                }
                else
                {
                    uint _3325;
                    if (_3230 == 1u)
                    {
                        float3 _3296 = in.in_var_WORLD_POSITION - Lights.lights[_3201].xyz;
                        float3 _3297 = abs(_3296);
                        float _3307 = _3297.x;
                        float _3308 = _3297.y;
                        bool _3314;
                        if (_3307 >= _3308)
                        {
                            _3314 = _3307 >= _3297.z;
                        }
                        else
                        {
                            _3314 = false;
                        }
                        uint _3321;
                        if (_3314)
                        {
                            _3321 = (_3296.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _3321 = (_3308 >= _3297.z) ? ((_3296.y >= 0.0) ? 2u : 3u) : ((_3296.z >= 0.0) ? 4u : 5u);
                        }
                        _3325 = _3284 + min(_3321, (_3287 - 1u));
                    }
                    else
                    {
                        _3325 = _3284;
                    }
                    _3355 = _3325;
                    _3356 = _3288;
                }
                float _3525;
                if (_3356)
                {
                    bool _3364 = Shadows.shadowParams[_3355].y > 0.5;
                    float _3374;
                    if (_3364)
                    {
                        _3374 = Shadows.shadowParams[_3355].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_3201].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _3374 = Shadows.shadowParams[_3355].x;
                    }
                    float4 _3386 = Shadows.shadowMatrices[_3355] * float4(in.in_var_WORLD_POSITION + (_393 * (Lights.shadowInfo.x * _3374)), 1.0);
                    float _3388 = _3386.w;
                    float3 _3392 = _3386.xyz / float3(precise::max(abs(_3388), 9.9999996826552253889678874634872e-21));
                    bool _3398;
                    if (_3388 > 0.0)
                    {
                        _3398 = _3392.z >= 0.0;
                    }
                    else
                    {
                        _3398 = false;
                    }
                    bool _3403;
                    if (_3398)
                    {
                        _3403 = _3392.z <= 1.0;
                    }
                    else
                    {
                        _3403 = false;
                    }
                    bool _3409;
                    if (_3403)
                    {
                        _3409 = abs(_3392.x) <= 1.0;
                    }
                    else
                    {
                        _3409 = false;
                    }
                    bool _3415;
                    if (_3409)
                    {
                        _3415 = abs(_3392.y) <= 1.0;
                    }
                    else
                    {
                        _3415 = false;
                    }
                    float _3417 = fast::clamp(_3392.z, 0.0, 1.0);
                    float _3435;
                    do
                    {
                        if (_3364)
                        {
                            float _3424 = Shadows.shadowParams[_3355].z - Shadows.shadowParams[_3355].w;
                            _3435 = ((Shadows.shadowParams[_3355].z * Shadows.shadowParams[_3355].w) / _3424) / (_3417 + (Shadows.shadowParams[_3355].w / _3424));
                            break;
                        }
                        _3435 = Shadows.shadowParams[_3355].z + (_3417 * (Shadows.shadowParams[_3355].w - Shadows.shadowParams[_3355].z));
                        break;
                    } while(false);
                    float _3439 = _3435 - (Lights.shadowInfo.y * _3374);
                    int2 _3453 = int2(Shadows.shadowRects[_3355].xy);
                    int2 _3457 = (_3453 + int2(Shadows.shadowRects[_3355].zz)) - int2(1);
                    int2 _3460 = clamp(int2(floor(Shadows.shadowRects[_3355].xy + (float2(fast::clamp((_3392.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3392.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3355].z))), _3453, _3457);
                    int _3464 = int(Lights.lightInfo.z != 0u);
                    int _3465 = -_3464;
                    float _3467;
                    float _3470;
                    _3467 = 0.0;
                    _3470 = 0.0;
                    float _3468;
                    float _3471;
                    for (int _3472 = _3465; _3472 <= _3464; _3467 = _3468, _3470 = _3471, _3472++)
                    {
                        _3468 = _3467;
                        _3471 = _3470;
                        float _3478;
                        float _3480;
                        for (int _3481 = _3465; _3481 <= _3464; _3468 = _3478, _3471 = _3480, _3481++)
                        {
                            float4 _3498 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_3460 + int2(_3481, _3472), _3453, _3457)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _3499 = _3498.x;
                            float _3517;
                            do
                            {
                                if (_3364)
                                {
                                    float _3506 = Shadows.shadowParams[_3355].z - Shadows.shadowParams[_3355].w;
                                    _3517 = ((Shadows.shadowParams[_3355].z * Shadows.shadowParams[_3355].w) / _3506) / (_3499 + (Shadows.shadowParams[_3355].w / _3506));
                                    break;
                                }
                                _3517 = Shadows.shadowParams[_3355].z + (_3499 * (Shadows.shadowParams[_3355].w - Shadows.shadowParams[_3355].z));
                                break;
                            } while(false);
                            _3480 = _3471 + float(_3517 >= _3439);
                            _3478 = _3468 + 1.0;
                        }
                    }
                    float _3524;
                    if (_3415)
                    {
                        _3524 = _3470 / _3467;
                    }
                    else
                    {
                        _3524 = 1.0;
                    }
                    _3525 = _3524;
                }
                else
                {
                    _3525 = 1.0;
                }
                float _3773;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _3536;
                    if (dot(_393, _3217) < 0.0)
                    {
                        _3536 = -_393;
                    }
                    else
                    {
                        _3536 = _393;
                    }
                    uint _3602;
                    bool _3603;
                    if (_3289)
                    {
                        float _3577 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _3579;
                        bool _3582;
                        _3579 = _3284;
                        _3582 = false;
                        bool _3583;
                        uint _3580;
                        for (uint _3584 = 0u; _3584 < _3287; _3579 = _3580, _3582 = _3583, _3584++)
                        {
                            bool _3589 = !_3582;
                            bool _3596;
                            if (_3589)
                            {
                                _3596 = _3577 <= Shadows.shadowRects[_3284 + _3584].w;
                            }
                            else
                            {
                                _3596 = false;
                            }
                            if (_3596)
                            {
                                _3580 = _3284 + _3584;
                            }
                            else
                            {
                                _3580 = _3579;
                            }
                            _3583 = _3589 ? _3596 : true;
                        }
                        _3602 = _3579;
                        _3603 = _3288 ? _3582 : false;
                    }
                    else
                    {
                        uint _3572;
                        if (_3230 == 1u)
                        {
                            float3 _3543 = in.in_var_WORLD_POSITION - Lights.lights[_3201].xyz;
                            float3 _3544 = abs(_3543);
                            float _3554 = _3544.x;
                            float _3555 = _3544.y;
                            bool _3561;
                            if (_3554 >= _3555)
                            {
                                _3561 = _3554 >= _3544.z;
                            }
                            else
                            {
                                _3561 = false;
                            }
                            uint _3568;
                            if (_3561)
                            {
                                _3568 = (_3543.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _3568 = (_3555 >= _3544.z) ? ((_3543.y >= 0.0) ? 2u : 3u) : ((_3543.z >= 0.0) ? 4u : 5u);
                            }
                            _3572 = _3284 + min(_3568, (_3287 - 1u));
                        }
                        else
                        {
                            _3572 = _3284;
                        }
                        _3602 = _3572;
                        _3603 = _3288;
                    }
                    float _3772;
                    if (_3603)
                    {
                        bool _3611 = Shadows.shadowParams[_3602].y > 0.5;
                        float _3621;
                        if (_3611)
                        {
                            _3621 = Shadows.shadowParams[_3602].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_3201].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _3621 = Shadows.shadowParams[_3602].x;
                        }
                        float4 _3633 = Shadows.shadowMatrices[_3602] * float4(in.in_var_WORLD_POSITION + (_3536 * (Lights.shadowInfo.x * _3621)), 1.0);
                        float _3635 = _3633.w;
                        float3 _3639 = _3633.xyz / float3(precise::max(abs(_3635), 9.9999996826552253889678874634872e-21));
                        bool _3645;
                        if (_3635 > 0.0)
                        {
                            _3645 = _3639.z >= 0.0;
                        }
                        else
                        {
                            _3645 = false;
                        }
                        bool _3650;
                        if (_3645)
                        {
                            _3650 = _3639.z <= 1.0;
                        }
                        else
                        {
                            _3650 = false;
                        }
                        bool _3656;
                        if (_3650)
                        {
                            _3656 = abs(_3639.x) <= 1.0;
                        }
                        else
                        {
                            _3656 = false;
                        }
                        bool _3662;
                        if (_3656)
                        {
                            _3662 = abs(_3639.y) <= 1.0;
                        }
                        else
                        {
                            _3662 = false;
                        }
                        float _3664 = fast::clamp(_3639.z, 0.0, 1.0);
                        float _3682;
                        do
                        {
                            if (_3611)
                            {
                                float _3671 = Shadows.shadowParams[_3602].z - Shadows.shadowParams[_3602].w;
                                _3682 = ((Shadows.shadowParams[_3602].z * Shadows.shadowParams[_3602].w) / _3671) / (_3664 + (Shadows.shadowParams[_3602].w / _3671));
                                break;
                            }
                            _3682 = Shadows.shadowParams[_3602].z + (_3664 * (Shadows.shadowParams[_3602].w - Shadows.shadowParams[_3602].z));
                            break;
                        } while(false);
                        float _3686 = _3682 - (Lights.shadowInfo.y * _3621);
                        int2 _3700 = int2(Shadows.shadowRects[_3602].xy);
                        int2 _3704 = (_3700 + int2(Shadows.shadowRects[_3602].zz)) - int2(1);
                        int2 _3707 = clamp(int2(floor(Shadows.shadowRects[_3602].xy + (float2(fast::clamp((_3639.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3639.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3602].z))), _3700, _3704);
                        int _3711 = int(Lights.lightInfo.z != 0u);
                        int _3712 = -_3711;
                        float _3714;
                        float _3717;
                        _3714 = 0.0;
                        _3717 = 0.0;
                        float _3715;
                        float _3718;
                        for (int _3719 = _3712; _3719 <= _3711; _3714 = _3715, _3717 = _3718, _3719++)
                        {
                            _3715 = _3714;
                            _3718 = _3717;
                            float _3725;
                            float _3727;
                            for (int _3728 = _3712; _3728 <= _3711; _3715 = _3725, _3718 = _3727, _3728++)
                            {
                                float4 _3745 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_3707 + int2(_3728, _3719), _3700, _3704)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _3746 = _3745.x;
                                float _3764;
                                do
                                {
                                    if (_3611)
                                    {
                                        float _3753 = Shadows.shadowParams[_3602].z - Shadows.shadowParams[_3602].w;
                                        _3764 = ((Shadows.shadowParams[_3602].z * Shadows.shadowParams[_3602].w) / _3753) / (_3746 + (Shadows.shadowParams[_3602].w / _3753));
                                        break;
                                    }
                                    _3764 = Shadows.shadowParams[_3602].z + (_3746 * (Shadows.shadowParams[_3602].w - Shadows.shadowParams[_3602].z));
                                    break;
                                } while(false);
                                _3727 = _3718 + float(_3764 >= _3686);
                                _3725 = _3715 + 1.0;
                            }
                        }
                        float _3771;
                        if (_3662)
                        {
                            _3771 = _3717 / _3714;
                        }
                        else
                        {
                            _3771 = 1.0;
                        }
                        _3772 = _3771;
                    }
                    else
                    {
                        _3772 = 1.0;
                    }
                    _3773 = _3772;
                }
                else
                {
                    _3773 = _3525;
                }
                float3 _3774 = _3280 * _3773;
                float3 _3775 = _3280 * _3525;
                float3 _3778 = (_3775 * _3221) * (_355.xyz * float3(0.3183098733425140380859375));
                float3 _3806;
                if (_1947)
                {
                    float3 _3786 = (_3774 * fast::clamp(dot(-_443, _3217), 0.0, 1.0)) * (_2003 * float3(0.3183098733425140380859375));
                    float3 _3803;
                    if (_1924)
                    {
                        float3 _3802;
                        do
                        {
                            if (_1945 == 0.0)
                            {
                                _3802 = _3786;
                                break;
                            }
                            if (_2004 == 0.0)
                            {
                                _3802 = _3786;
                                break;
                            }
                            _3802 = powr(_1944, float3(precise::min(_2004 / _1945, 3.0000000054977557577780399428115e+38))) * _3786;
                            break;
                        } while(false);
                        _3803 = _3802;
                    }
                    else
                    {
                        _3803 = _3786;
                    }
                    _3806 = mix(_3778, _3803, float3(_2002));
                }
                else
                {
                    _3806 = _3778;
                }
                float3 _3973;
                float3 _3974;
                float3 _3975;
                if (_1899)
                {
                    float3 _3812 = fast::normalize(_443);
                    float3 _3814 = refract(-_360, _3812, 1.0 / _1777);
                    float _3816 = dot(_3814, _3814);
                    bool _3821;
                    if (_3816 > 0.0)
                    {
                        _3821 = _3816 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _3821 = false;
                    }
                    float3 _3825;
                    if (_3821)
                    {
                        _3825 = fast::normalize(_3814);
                    }
                    else
                    {
                        _3825 = -_3812;
                    }
                    float3 _3843 = (_3825 * _1943) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _3844 = _3216 - _3843;
                    float3 _3845 = fast::normalize(_3844);
                    float _3850 = precise::max(_2100 * fast::clamp((_1777 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _3851 = fast::normalize(_360);
                    float3 _3852 = fast::normalize(_3845);
                    float3 _3858 = fast::normalize(_3852 + ((_3812 * 2.0) * dot(-_3852, _3812)));
                    float3 _3860 = fast::normalize(_3858 + _3851);
                    float _3862 = fast::clamp(dot(_3812, _3860), 0.0, 1.0);
                    float _3863 = _3850 * _3850;
                    float _3867 = ((_3862 * _3862) * (_3863 - 1.0)) + 1.0;
                    float _3879 = fast::clamp(dot(_3812, _3858), 0.0, 1.0);
                    float _3881 = fast::clamp(dot(_3812, _3851), 0.0, 1.0);
                    float _3900;
                    do
                    {
                        float _3885 = 1.0 - _3863;
                        float _3895 = (_3879 * sqrt(((_3881 * _3881) * _3885) + _3863)) + (_3881 * sqrt(((_3879 * _3879) * _3885) + _3863));
                        if (_3895 > 0.0)
                        {
                            _3900 = 0.5 / _3895;
                            break;
                        }
                        _3900 = 0.0;
                        break;
                    } while(false);
                    float3 _3905 = _3774 * ((((float3(1.0) - (_1895 + (_2963 * powr(fast::clamp(1.0 - fast::clamp(dot(_3851, _3860), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _355.xyz) * (_3863 / ((3.1415927410125732421875 * _3867) * _3867))) * _3900);
                    float3 _3923;
                    if (_1924)
                    {
                        float _3908 = length(_3843);
                        float3 _3922;
                        do
                        {
                            if (_1945 == 0.0)
                            {
                                _3922 = _3905;
                                break;
                            }
                            if (_3908 == 0.0)
                            {
                                _3922 = _3905;
                                break;
                            }
                            _3922 = powr(_1944, float3(precise::min(_3908 / _1945, 3.0000000054977557577780399428115e+38))) * _3905;
                            break;
                        } while(false);
                        _3923 = _3922;
                    }
                    else
                    {
                        _3923 = _3905;
                    }
                    float _3945;
                    if (_3231)
                    {
                        float _3929 = length(_3844);
                        float _3944;
                        do
                        {
                            if (Lights.lights[_3198].w <= 0.0)
                            {
                                _3944 = 1.0 / powr(_3929, 2.0);
                                break;
                            }
                            _3944 = precise::max(precise::min(1.0 - powr(_3929 / Lights.lights[_3198].w, 4.0), 1.0), 0.0) / powr(_3929, 2.0);
                            break;
                        } while(false);
                        _3945 = _3944;
                    }
                    else
                    {
                        _3945 = 1.0;
                    }
                    float _3968;
                    if (_3252)
                    {
                        float _3967;
                        do
                        {
                            float _3956 = dot(fast::normalize(Lights.lights[_3198].xyz), fast::normalize(-_3844));
                            if (_3956 > Lights.lights[_3204].x)
                            {
                                if (_3956 < Lights.lights[_3201].w)
                                {
                                    float _3965 = (_3956 - Lights.lights[_3204].x) / (Lights.lights[_3201].w - Lights.lights[_3204].x);
                                    _3967 = _3965 * _3965;
                                    break;
                                }
                                _3967 = 1.0;
                                break;
                            }
                            _3967 = 0.0;
                            break;
                        } while(false);
                        _3968 = _3967;
                    }
                    else
                    {
                        _3968 = 1.0;
                    }
                    _3973 = mix(_3806, _3923, float3(_1921));
                    _3974 = (Lights.lights[_3224].xyz * ((_3945 * _3968) * Lights.lights[_3224].w)) * _3525;
                    _3975 = _3845;
                }
                else
                {
                    _3973 = _3806;
                    _3974 = _3775;
                    _3975 = _3217;
                }
                float3 _3978 = _1895 * _1897;
                float3 _3980 = _1896 - _3978;
                float _3983 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_360, _3219), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _3990 = Lights.lightInfo.y != 0u;
                float3 _4069;
                if (_3990)
                {
                    float3 _4068;
                    if (_2037)
                    {
                        float _4029 = precise::max(_2100, 0.00202500005252659320831298828125);
                        float _4031 = mix(_4029, 1.0, _2081 * _2081);
                        float _4032 = precise::min(_4029, 1.0);
                        float _4034 = fast::clamp(dot(_443, _3975), 0.0, 1.0);
                        float _4055 = _4031 * _4032;
                        float3 _4059 = float3(_4032 * dot(_2079, _3219), _4031 * dot(_2080, _3219), _4055 * fast::clamp(_3222, 0.001000000047497451305389404296875, 1.0));
                        float _4061 = _4055 / dot(_4059, _4059);
                        _4068 = (_3974 * _3221) * float3(fast::clamp(0.5 / ((_4034 * length(float3(_4031 * dot(_2079, _360), _4032 * dot(_2080, _360), _2101))) + (_2101 * length(float3(_4031 * dot(_2079, _3975), _4032 * dot(_2080, _3975), _4034)))), 0.0, 1.0) * (((_4055 * _4061) * _4061) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _4000;
                        float _3997 = precise::max(_2100, 0.00202500005252659320831298828125);
                        float _4017;
                        do
                        {
                            _4000 = _3997 * _3997;
                            float _4002 = 1.0 - _4000;
                            float _4012 = (_3221 * sqrt(((_2102 * _2102) * _4002) + _4000)) + (_2102 * sqrt(((_3221 * _3221) * _4002) + _4000));
                            if (_4012 > 0.0)
                            {
                                _4017 = 0.5 / _4012;
                                break;
                            }
                            _4017 = 0.0;
                            break;
                        } while(false);
                        float _4021 = ((_3223 * _3223) * (_4000 - 1.0)) + 1.0;
                        _4068 = (_3974 * _3221) * float3(_4017 * (_4000 / ((3.1415927410125732421875 * _4021) * _4021)));
                    }
                    _4069 = _4068;
                }
                else
                {
                    _4069 = float3(0.0);
                }
                float3 _4070 = (_355.xyz + (_2937 * _3983)) * _4069;
                float3 _4071 = mix(_3973, _4069, _3978 + (_3980 * _3983));
                float3 _4087;
                float3 _4088;
                if (_2006)
                {
                    float3 _4075 = float3(_2378);
                    _4087 = mix(_4071, (_3973 * (1.0 - precise::max(_2377.x, precise::max(_2377.y, _2377.z)))) + (_2377 * _4069), _4075);
                    _4088 = mix(_4070, _4069 * _2376, _4075);
                }
                else
                {
                    _4087 = _4071;
                    _4088 = _4070;
                }
                float3 _4208;
                float3 _4209;
                if (_3036)
                {
                    float3 _4092 = fast::normalize(_3217 + _3187);
                    float _4093 = dot(_443, _3187);
                    float _4094 = fast::clamp(_4093, 0.0, 1.0);
                    float _4095 = dot(_443, _4092);
                    float _4096 = fast::clamp(_4095, 0.0, 1.0);
                    float _4102 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_3187, _4092), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _4185;
                    if (_3990)
                    {
                        float3 _4184;
                        if (_2037)
                        {
                            float _4145 = precise::max(_2100, 0.00202500005252659320831298828125);
                            float _4147 = mix(_4145, 1.0, _2081 * _2081);
                            float _4148 = precise::min(_4145, 1.0);
                            float _4150 = fast::clamp(dot(_443, _3975), 0.0, 1.0);
                            float _4171 = _4147 * _4148;
                            float3 _4175 = float3(_4148 * dot(_2079, _4092), _4147 * dot(_2080, _4092), _4171 * fast::clamp(_4095, 0.001000000047497451305389404296875, 1.0));
                            float _4177 = _4171 / dot(_4175, _4175);
                            _4184 = (_3974 * _3221) * float3(fast::clamp(0.5 / ((_4150 * length(float3(_4147 * dot(_2079, _3187), _4148 * dot(_2080, _3187), _4093))) + (_4093 * length(float3(_4147 * dot(_2079, _3975), _4148 * dot(_2080, _3975), _4150)))), 0.0, 1.0) * (((_4171 * _4177) * _4177) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _4116;
                            float _4113 = precise::max(_2100, 0.00202500005252659320831298828125);
                            float _4133;
                            do
                            {
                                _4116 = _4113 * _4113;
                                float _4118 = 1.0 - _4116;
                                float _4128 = (_3221 * sqrt(((_4094 * _4094) * _4118) + _4116)) + (_4094 * sqrt(((_3221 * _3221) * _4118) + _4116));
                                if (_4128 > 0.0)
                                {
                                    _4133 = 0.5 / _4128;
                                    break;
                                }
                                _4133 = 0.0;
                                break;
                            } while(false);
                            float _4137 = ((_4096 * _4096) * (_4116 - 1.0)) + 1.0;
                            _4184 = (_3974 * _3221) * float3(_4133 * (_4116 / ((3.1415927410125732421875 * _4137) * _4137)));
                        }
                        _4185 = _4184;
                    }
                    else
                    {
                        _4185 = float3(0.0);
                    }
                    float3 _4186 = (_355.xyz + (_2937 * _4102)) * _4185;
                    float3 _4187 = mix(_3973, _4185, _3978 + (_3980 * _4102));
                    float3 _4203;
                    float3 _4204;
                    if (_2006)
                    {
                        float3 _4191 = float3(_2378);
                        _4203 = mix(_4187, (_3973 * (1.0 - precise::max(_2377.x, precise::max(_2377.y, _2377.z)))) + (_2377 * _4185), _4191);
                        _4204 = mix(_4186, _4185 * _2376, _4191);
                    }
                    else
                    {
                        _4203 = _4187;
                        _4204 = _4186;
                    }
                    float3 _4205 = float3(_2097);
                    _4208 = mix(_4088, _4204, _4205);
                    _4209 = mix(_4087, _4203, _4205);
                }
                else
                {
                    _4208 = _4088;
                    _4209 = _4087;
                }
                float3 _4251;
                if (_1807)
                {
                    float _4222;
                    float _4213 = fast::clamp(dot(_1860, _3975), 0.0, 1.0);
                    float _4215 = fast::clamp(dot(_1860, _360), 0.0, 1.0);
                    float _4217 = fast::clamp(dot(_1860, _3219), 0.0, 1.0);
                    float _4219 = precise::max(_1861 * _1861, 0.00202500005252659320831298828125);
                    float _4239;
                    do
                    {
                        _4222 = _4219 * _4219;
                        float _4224 = 1.0 - _4222;
                        float _4234 = (_4213 * sqrt(((_4215 * _4215) * _4224) + _4222)) + (_4215 * sqrt(((_4213 * _4213) * _4224) + _4222));
                        if (_4234 > 0.0)
                        {
                            _4239 = 0.5 / _4234;
                            break;
                        }
                        _4239 = 0.0;
                        break;
                    } while(false);
                    float _4243 = ((_4217 * _4217) * (_4222 - 1.0)) + 1.0;
                    _4251 = _3974 * (float3(_4239 * (_4222 / ((3.1415927410125732421875 * _4243) * _4243))) * _4213);
                }
                else
                {
                    _4251 = float3(0.0);
                }
                float _4390;
                float3 _4391;
                if (_1780)
                {
                    float _4254 = precise::max(_1804, 9.9999999747524270787835121154785e-07);
                    float _4255 = _4254 * _4254;
                    float _4309;
                    do
                    {
                        if (abs(_2102) < 0.5)
                        {
                            float _4270 = 1.0 - _4255;
                            float _4271 = _4270 * _4270;
                            _4309 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4271) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4271) * powr(_2102, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4271))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4271) * _2102)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4271));
                            break;
                        }
                        float _4285 = 1.0 - _4255;
                        float _4286 = _4285 * _4285;
                        float _4287 = mix(21.5473003387451171875, 25.3244991302490234375, _4286);
                        float _4288 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4286);
                        float _4289 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4286);
                        float _4290 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4286);
                        float _4291 = mix(-4.320539951324462890625, -4.859670162200927734375, _4286);
                        _4309 = exp((2.0 * (((_4287 / (1.0 + (_4288 * powr(0.5, _4289)))) + (_4290 * 0.5)) + _4291)) - (((_4287 / (1.0 + (_4288 * powr(_2925, _4289)))) + (_4290 * _2925)) + _4291));
                        break;
                    } while(false);
                    float _4357;
                    do
                    {
                        if (abs(_3221) < 0.5)
                        {
                            float _4317 = 1.0 - _4255;
                            float _4318 = _4317 * _4317;
                            _4357 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4318) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4318) * powr(_3221, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4318))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4318) * _3221)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4318));
                            break;
                        }
                        float _4332 = 1.0 - _4255;
                        float _4333 = _4332 * _4332;
                        float _4334 = mix(21.5473003387451171875, 25.3244991302490234375, _4333);
                        float _4335 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4333);
                        float _4336 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4333);
                        float _4337 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4333);
                        float _4338 = mix(-4.320539951324462890625, -4.859670162200927734375, _4333);
                        float _4347 = 1.0 - _3221;
                        _4357 = exp((2.0 * (((_4334 / (1.0 + (_4335 * powr(0.5, _4336)))) + (_4337 * 0.5)) + _4338)) - (((_4334 / (1.0 + (_4335 * powr(_4347, _4336)))) + (_4337 * _4347)) + _4338));
                        break;
                    } while(false);
                    float _4372 = precise::max(precise::max(_1805.x, _1805.y), _1805.z);
                    _4390 = precise::min(1.0 - (_4372 * sheenELutTexture.sample(brdfLutSampler, float2(_2102, _1804), level(0.0)).x), 1.0 - (_4372 * sheenELutTexture.sample(brdfLutSampler, float2(_3221, _1804), level(0.0)).x));
                    _4391 = _3974 * (((_1805 * (((2.0 + (1.0 / _4255)) * powr(1.0 - (_3223 * _3223), 0.5 / _4255)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _4309) + _4357) * ((4.0 * _2102) * _3221)), 0.0, 1.0)) * _3221);
                }
                else
                {
                    _4390 = 1.0;
                    _4391 = float3(0.0);
                }
                _3191 = _3190 + mix(_4391 + (mix(_4209, _4208, _3168) * _4390), _4251, _3172);
            }
            _4397 = _3179 + _3190;
        }
        else
        {
            _4397 = _3179;
        }
        float2 _4404 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _4419 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _4404) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _4404) + Material.uvTransform[9u].z));
        float3 _4427 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _4419.xyz;
        float3 _4436;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _4436 = _4427 + _355.xyz;
        }
        else
        {
            _4436 = (_4427 * (float3(1.0) - _3172)) + _4397;
        }
        float4 _4447;
        if (Material.materialFlags.x == 1u)
        {
            if (_355.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _4446;
            _4446.w = 1.0;
            _4447 = _4446;
        }
        else
        {
            _4447 = _355;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _4534 = float4(_4436, _4447.w);
            break;
        }
        float3 _4464 = _4436 * Frame.iblParams.x;
        float3 _4523;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _4522;
            do
            {
                float _4490 = precise::min(_4464.x, precise::min(_4464.y, _4464.z));
                float _4498;
                if (_4490 < 0.07999999821186065673828125)
                {
                    _4498 = _4490 - ((6.25 * _4490) * _4490);
                }
                else
                {
                    _4498 = 0.039999999105930328369140625;
                }
                float3 _4500 = _4464 - float3(_4498);
                float _4505 = precise::max(_4500.x, precise::max(_4500.y, _4500.z));
                if (_4505 < 0.7599999904632568359375)
                {
                    _4522 = _4500;
                    break;
                }
                float _4511 = 1.0 - (0.0576000027358531951904296875 / (_4505 + (-0.519999980926513671875)));
                _4522 = mix(_4500 * (_4511 / _4505), float3(1.0) * _4511, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_4505 - _4511)) + 1.0))));
                break;
            } while(false);
            _4523 = _4522;
        }
        else
        {
            float3 _4483;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _4472 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _4464;
                _4483 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_4472 * (_4472 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_4472 * ((_4472 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _4483 = _4464;
            }
            _4523 = _4483;
        }
        float3 _4528;
        if (Frame.frameFlags.x != 0u)
        {
            _4528 = powr(_4523, float3(0.454545438289642333984375));
        }
        else
        {
            _4528 = _4523;
        }
        _4534 = float4(_4528, _4447.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _4534;
    return out;
}

