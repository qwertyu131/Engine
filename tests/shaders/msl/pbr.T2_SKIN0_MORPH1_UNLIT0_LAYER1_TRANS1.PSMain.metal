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

constant float4 _305 = {};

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
    float4 _4533;
    do
    {
        float2 _330 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _345 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _330) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _330) + Material.uvTransform[1u].z));
        float4 _347 = (Material.baseColorFactor * _345) * in.in_var_COLOR0;
        float4 _354;
        if (Material.materialFlags.x == 0u)
        {
            float4 _353 = _347;
            _353.w = 1.0;
            _354 = _353;
        }
        else
        {
            _354 = _347;
        }
        float3 _358 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _359 = fast::normalize(_358);
        float3 _360 = fast::normalize(in.in_var_TANGENT);
        float3 _361 = fast::normalize(in.in_var_BINORMAL);
        float3 _362 = fast::normalize(in.in_var_NORMAL);
        float3 _363 = dfdx(in.in_var_WORLD_POSITION);
        float3 _364 = dfdy(in.in_var_WORLD_POSITION);
        float3 _365 = cross(_363, _364);
        float3 _383;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _382;
            if (dot(_365, _365) > 1.0000000031710768509710513471353e-30)
            {
                float3 _374 = fast::normalize(_365);
                float3 _381;
                if (dot(_374, _358) < 0.0)
                {
                    _381 = -_374;
                }
                else
                {
                    _381 = _374;
                }
                _382 = _381;
            }
            else
            {
                _382 = _362;
            }
            _383 = _382;
        }
        else
        {
            _383 = _362;
        }
        float3 _390;
        float3 _391;
        float3 _392;
        if (!gl_FrontFacing)
        {
            _390 = -_361;
            _391 = -_360;
            _392 = -_383;
        }
        else
        {
            _390 = _361;
            _391 = _360;
            _392 = _383;
        }
        float2 _399 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _414 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _399) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _399) + Material.uvTransform[5u].z));
        bool _423;
        if (Material.materialFlags.z != 0u)
        {
            _423 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _423 = false;
        }
        float3 _442;
        if (_423)
        {
            float3 _432 = fast::normalize(((_414.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _442 = fast::normalize(((_391 * _432.x) + (_390 * _432.y)) + (_392 * _432.z));
        }
        else
        {
            _442 = _392;
        }
        float2 _449 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _464 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _449) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _449) + Material.uvTransform[3u].z));
        float2 _480 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _493 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _480) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _480) + MaterialExt.uvTransformExt[1u].z);
        bool _496 = MaterialExt.extFlags.z == 0u;
        float4 _561;
        if (_496)
        {
            _561 = clearcoatTexture.sample(clearcoatSampler, _493);
        }
        else
        {
            uint _500 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _508;
            if (_500 == 0u)
            {
                _508 = clearcoatTexture.sample(clearcoatSampler, _493);
            }
            else
            {
                _508 = float4(0.0);
            }
            float4 _516;
            if (_500 == 1u)
            {
                _516 = clearcoatTexture.sample(sheenSampler, _493);
            }
            else
            {
                _516 = _508;
            }
            float4 _524;
            if (_500 == 2u)
            {
                _524 = clearcoatTexture.sample(specularSampler, _493);
            }
            else
            {
                _524 = _516;
            }
            float4 _532;
            if (_500 == 3u)
            {
                _532 = clearcoatTexture.sample(iridescenceSampler, _493);
            }
            else
            {
                _532 = _524;
            }
            float4 _540;
            if (_500 == 4u)
            {
                _540 = clearcoatTexture.sample(anisotropySampler, _493);
            }
            else
            {
                _540 = _532;
            }
            float4 _548;
            if (_500 == 5u)
            {
                _548 = clearcoatTexture.sample(transmissionSampler, _493);
            }
            else
            {
                _548 = _540;
            }
            float4 _556;
            if (_500 == 6u)
            {
                _556 = clearcoatTexture.sample(diffuseTransmissionSampler, _493);
            }
            else
            {
                _556 = _548;
            }
            _561 = _556;
        }
        float2 _567 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _580 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _567) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _567) + MaterialExt.uvTransformExt[3u].z);
        float4 _645;
        if (_496)
        {
            _645 = clearcoatRoughnessTexture.sample(clearcoatSampler, _580);
        }
        else
        {
            uint _584 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _592;
            if (_584 == 0u)
            {
                _592 = clearcoatRoughnessTexture.sample(clearcoatSampler, _580);
            }
            else
            {
                _592 = float4(0.0);
            }
            float4 _600;
            if (_584 == 1u)
            {
                _600 = clearcoatRoughnessTexture.sample(sheenSampler, _580);
            }
            else
            {
                _600 = _592;
            }
            float4 _608;
            if (_584 == 2u)
            {
                _608 = clearcoatRoughnessTexture.sample(specularSampler, _580);
            }
            else
            {
                _608 = _600;
            }
            float4 _616;
            if (_584 == 3u)
            {
                _616 = clearcoatRoughnessTexture.sample(iridescenceSampler, _580);
            }
            else
            {
                _616 = _608;
            }
            float4 _624;
            if (_584 == 4u)
            {
                _624 = clearcoatRoughnessTexture.sample(anisotropySampler, _580);
            }
            else
            {
                _624 = _616;
            }
            float4 _632;
            if (_584 == 5u)
            {
                _632 = clearcoatRoughnessTexture.sample(transmissionSampler, _580);
            }
            else
            {
                _632 = _624;
            }
            float4 _640;
            if (_584 == 6u)
            {
                _640 = clearcoatRoughnessTexture.sample(diffuseTransmissionSampler, _580);
            }
            else
            {
                _640 = _632;
            }
            _645 = _640;
        }
        float2 _651 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _664 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _651) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _651) + MaterialExt.uvTransformExt[5u].z);
        float4 _729;
        if (_496)
        {
            _729 = clearcoatNormalTexture.sample(clearcoatSampler, _664);
        }
        else
        {
            uint _668 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _676;
            if (_668 == 0u)
            {
                _676 = clearcoatNormalTexture.sample(clearcoatSampler, _664);
            }
            else
            {
                _676 = float4(0.0);
            }
            float4 _684;
            if (_668 == 1u)
            {
                _684 = clearcoatNormalTexture.sample(sheenSampler, _664);
            }
            else
            {
                _684 = _676;
            }
            float4 _692;
            if (_668 == 2u)
            {
                _692 = clearcoatNormalTexture.sample(specularSampler, _664);
            }
            else
            {
                _692 = _684;
            }
            float4 _700;
            if (_668 == 3u)
            {
                _700 = clearcoatNormalTexture.sample(iridescenceSampler, _664);
            }
            else
            {
                _700 = _692;
            }
            float4 _708;
            if (_668 == 4u)
            {
                _708 = clearcoatNormalTexture.sample(anisotropySampler, _664);
            }
            else
            {
                _708 = _700;
            }
            float4 _716;
            if (_668 == 5u)
            {
                _716 = clearcoatNormalTexture.sample(transmissionSampler, _664);
            }
            else
            {
                _716 = _708;
            }
            float4 _724;
            if (_668 == 6u)
            {
                _724 = clearcoatNormalTexture.sample(diffuseTransmissionSampler, _664);
            }
            else
            {
                _724 = _716;
            }
            _729 = _724;
        }
        float2 _735 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _748 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _735) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _735) + MaterialExt.uvTransformExt[7u].z);
        float4 _813;
        if (_496)
        {
            _813 = sheenColorTexture.sample(sheenSampler, _748);
        }
        else
        {
            uint _752 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _760;
            if (_752 == 0u)
            {
                _760 = sheenColorTexture.sample(clearcoatSampler, _748);
            }
            else
            {
                _760 = float4(0.0);
            }
            float4 _768;
            if (_752 == 1u)
            {
                _768 = sheenColorTexture.sample(sheenSampler, _748);
            }
            else
            {
                _768 = _760;
            }
            float4 _776;
            if (_752 == 2u)
            {
                _776 = sheenColorTexture.sample(specularSampler, _748);
            }
            else
            {
                _776 = _768;
            }
            float4 _784;
            if (_752 == 3u)
            {
                _784 = sheenColorTexture.sample(iridescenceSampler, _748);
            }
            else
            {
                _784 = _776;
            }
            float4 _792;
            if (_752 == 4u)
            {
                _792 = sheenColorTexture.sample(anisotropySampler, _748);
            }
            else
            {
                _792 = _784;
            }
            float4 _800;
            if (_752 == 5u)
            {
                _800 = sheenColorTexture.sample(transmissionSampler, _748);
            }
            else
            {
                _800 = _792;
            }
            float4 _808;
            if (_752 == 6u)
            {
                _808 = sheenColorTexture.sample(diffuseTransmissionSampler, _748);
            }
            else
            {
                _808 = _800;
            }
            _813 = _808;
        }
        float2 _819 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _832 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _819) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _819) + MaterialExt.uvTransformExt[9u].z);
        float4 _897;
        if (_496)
        {
            _897 = sheenRoughnessTexture.sample(sheenSampler, _832);
        }
        else
        {
            uint _836 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _844;
            if (_836 == 0u)
            {
                _844 = sheenRoughnessTexture.sample(clearcoatSampler, _832);
            }
            else
            {
                _844 = float4(0.0);
            }
            float4 _852;
            if (_836 == 1u)
            {
                _852 = sheenRoughnessTexture.sample(sheenSampler, _832);
            }
            else
            {
                _852 = _844;
            }
            float4 _860;
            if (_836 == 2u)
            {
                _860 = sheenRoughnessTexture.sample(specularSampler, _832);
            }
            else
            {
                _860 = _852;
            }
            float4 _868;
            if (_836 == 3u)
            {
                _868 = sheenRoughnessTexture.sample(iridescenceSampler, _832);
            }
            else
            {
                _868 = _860;
            }
            float4 _876;
            if (_836 == 4u)
            {
                _876 = sheenRoughnessTexture.sample(anisotropySampler, _832);
            }
            else
            {
                _876 = _868;
            }
            float4 _884;
            if (_836 == 5u)
            {
                _884 = sheenRoughnessTexture.sample(transmissionSampler, _832);
            }
            else
            {
                _884 = _876;
            }
            float4 _892;
            if (_836 == 6u)
            {
                _892 = sheenRoughnessTexture.sample(diffuseTransmissionSampler, _832);
            }
            else
            {
                _892 = _884;
            }
            _897 = _892;
        }
        float2 _903 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _916 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _903) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _903) + MaterialExt.uvTransformExt[11u].z);
        float4 _981;
        if (_496)
        {
            _981 = specularTexture.sample(specularSampler, _916);
        }
        else
        {
            uint _920 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _928;
            if (_920 == 0u)
            {
                _928 = specularTexture.sample(clearcoatSampler, _916);
            }
            else
            {
                _928 = float4(0.0);
            }
            float4 _936;
            if (_920 == 1u)
            {
                _936 = specularTexture.sample(sheenSampler, _916);
            }
            else
            {
                _936 = _928;
            }
            float4 _944;
            if (_920 == 2u)
            {
                _944 = specularTexture.sample(specularSampler, _916);
            }
            else
            {
                _944 = _936;
            }
            float4 _952;
            if (_920 == 3u)
            {
                _952 = specularTexture.sample(iridescenceSampler, _916);
            }
            else
            {
                _952 = _944;
            }
            float4 _960;
            if (_920 == 4u)
            {
                _960 = specularTexture.sample(anisotropySampler, _916);
            }
            else
            {
                _960 = _952;
            }
            float4 _968;
            if (_920 == 5u)
            {
                _968 = specularTexture.sample(transmissionSampler, _916);
            }
            else
            {
                _968 = _960;
            }
            float4 _976;
            if (_920 == 6u)
            {
                _976 = specularTexture.sample(diffuseTransmissionSampler, _916);
            }
            else
            {
                _976 = _968;
            }
            _981 = _976;
        }
        float2 _987 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _1000 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _987) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _987) + MaterialExt.uvTransformExt[13u].z);
        float4 _1065;
        if (_496)
        {
            _1065 = specularColorTexture.sample(specularSampler, _1000);
        }
        else
        {
            uint _1004 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _1012;
            if (_1004 == 0u)
            {
                _1012 = specularColorTexture.sample(clearcoatSampler, _1000);
            }
            else
            {
                _1012 = float4(0.0);
            }
            float4 _1020;
            if (_1004 == 1u)
            {
                _1020 = specularColorTexture.sample(sheenSampler, _1000);
            }
            else
            {
                _1020 = _1012;
            }
            float4 _1028;
            if (_1004 == 2u)
            {
                _1028 = specularColorTexture.sample(specularSampler, _1000);
            }
            else
            {
                _1028 = _1020;
            }
            float4 _1036;
            if (_1004 == 3u)
            {
                _1036 = specularColorTexture.sample(iridescenceSampler, _1000);
            }
            else
            {
                _1036 = _1028;
            }
            float4 _1044;
            if (_1004 == 4u)
            {
                _1044 = specularColorTexture.sample(anisotropySampler, _1000);
            }
            else
            {
                _1044 = _1036;
            }
            float4 _1052;
            if (_1004 == 5u)
            {
                _1052 = specularColorTexture.sample(transmissionSampler, _1000);
            }
            else
            {
                _1052 = _1044;
            }
            float4 _1060;
            if (_1004 == 6u)
            {
                _1060 = specularColorTexture.sample(diffuseTransmissionSampler, _1000);
            }
            else
            {
                _1060 = _1052;
            }
            _1065 = _1060;
        }
        float2 _1071 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _1084 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _1071) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _1071) + MaterialExt.uvTransformExt[15u].z);
        float4 _1149;
        if (_496)
        {
            _1149 = iridescenceTexture.sample(iridescenceSampler, _1084);
        }
        else
        {
            uint _1088 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _1096;
            if (_1088 == 0u)
            {
                _1096 = iridescenceTexture.sample(clearcoatSampler, _1084);
            }
            else
            {
                _1096 = float4(0.0);
            }
            float4 _1104;
            if (_1088 == 1u)
            {
                _1104 = iridescenceTexture.sample(sheenSampler, _1084);
            }
            else
            {
                _1104 = _1096;
            }
            float4 _1112;
            if (_1088 == 2u)
            {
                _1112 = iridescenceTexture.sample(specularSampler, _1084);
            }
            else
            {
                _1112 = _1104;
            }
            float4 _1120;
            if (_1088 == 3u)
            {
                _1120 = iridescenceTexture.sample(iridescenceSampler, _1084);
            }
            else
            {
                _1120 = _1112;
            }
            float4 _1128;
            if (_1088 == 4u)
            {
                _1128 = iridescenceTexture.sample(anisotropySampler, _1084);
            }
            else
            {
                _1128 = _1120;
            }
            float4 _1136;
            if (_1088 == 5u)
            {
                _1136 = iridescenceTexture.sample(transmissionSampler, _1084);
            }
            else
            {
                _1136 = _1128;
            }
            float4 _1144;
            if (_1088 == 6u)
            {
                _1144 = iridescenceTexture.sample(diffuseTransmissionSampler, _1084);
            }
            else
            {
                _1144 = _1136;
            }
            _1149 = _1144;
        }
        float2 _1155 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1168 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _1155) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _1155) + MaterialExt.uvTransformExt[17u].z);
        float4 _1233;
        if (_496)
        {
            _1233 = iridescenceThicknessTexture.sample(iridescenceSampler, _1168);
        }
        else
        {
            uint _1172 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1180;
            if (_1172 == 0u)
            {
                _1180 = iridescenceThicknessTexture.sample(clearcoatSampler, _1168);
            }
            else
            {
                _1180 = float4(0.0);
            }
            float4 _1188;
            if (_1172 == 1u)
            {
                _1188 = iridescenceThicknessTexture.sample(sheenSampler, _1168);
            }
            else
            {
                _1188 = _1180;
            }
            float4 _1196;
            if (_1172 == 2u)
            {
                _1196 = iridescenceThicknessTexture.sample(specularSampler, _1168);
            }
            else
            {
                _1196 = _1188;
            }
            float4 _1204;
            if (_1172 == 3u)
            {
                _1204 = iridescenceThicknessTexture.sample(iridescenceSampler, _1168);
            }
            else
            {
                _1204 = _1196;
            }
            float4 _1212;
            if (_1172 == 4u)
            {
                _1212 = iridescenceThicknessTexture.sample(anisotropySampler, _1168);
            }
            else
            {
                _1212 = _1204;
            }
            float4 _1220;
            if (_1172 == 5u)
            {
                _1220 = iridescenceThicknessTexture.sample(transmissionSampler, _1168);
            }
            else
            {
                _1220 = _1212;
            }
            float4 _1228;
            if (_1172 == 6u)
            {
                _1228 = iridescenceThicknessTexture.sample(diffuseTransmissionSampler, _1168);
            }
            else
            {
                _1228 = _1220;
            }
            _1233 = _1228;
        }
        float2 _1239 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1252 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1239) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1239) + MaterialExt.uvTransformExt[19u].z);
        float4 _1317;
        if (_496)
        {
            _1317 = anisotropyTexture.sample(anisotropySampler, _1252);
        }
        else
        {
            uint _1256 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1264;
            if (_1256 == 0u)
            {
                _1264 = anisotropyTexture.sample(clearcoatSampler, _1252);
            }
            else
            {
                _1264 = float4(0.0);
            }
            float4 _1272;
            if (_1256 == 1u)
            {
                _1272 = anisotropyTexture.sample(sheenSampler, _1252);
            }
            else
            {
                _1272 = _1264;
            }
            float4 _1280;
            if (_1256 == 2u)
            {
                _1280 = anisotropyTexture.sample(specularSampler, _1252);
            }
            else
            {
                _1280 = _1272;
            }
            float4 _1288;
            if (_1256 == 3u)
            {
                _1288 = anisotropyTexture.sample(iridescenceSampler, _1252);
            }
            else
            {
                _1288 = _1280;
            }
            float4 _1296;
            if (_1256 == 4u)
            {
                _1296 = anisotropyTexture.sample(anisotropySampler, _1252);
            }
            else
            {
                _1296 = _1288;
            }
            float4 _1304;
            if (_1256 == 5u)
            {
                _1304 = anisotropyTexture.sample(transmissionSampler, _1252);
            }
            else
            {
                _1304 = _1296;
            }
            float4 _1312;
            if (_1256 == 6u)
            {
                _1312 = anisotropyTexture.sample(diffuseTransmissionSampler, _1252);
            }
            else
            {
                _1312 = _1304;
            }
            _1317 = _1312;
        }
        float2 _1323 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1336 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1323) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1323) + MaterialExt.uvTransformExt[29u].z);
        float4 _1401;
        if (_496)
        {
            _1401 = retroreflectionTexture.sample(anisotropySampler, _1336);
        }
        else
        {
            uint _1340 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1348;
            if (_1340 == 0u)
            {
                _1348 = retroreflectionTexture.sample(clearcoatSampler, _1336);
            }
            else
            {
                _1348 = float4(0.0);
            }
            float4 _1356;
            if (_1340 == 1u)
            {
                _1356 = retroreflectionTexture.sample(sheenSampler, _1336);
            }
            else
            {
                _1356 = _1348;
            }
            float4 _1364;
            if (_1340 == 2u)
            {
                _1364 = retroreflectionTexture.sample(specularSampler, _1336);
            }
            else
            {
                _1364 = _1356;
            }
            float4 _1372;
            if (_1340 == 3u)
            {
                _1372 = retroreflectionTexture.sample(iridescenceSampler, _1336);
            }
            else
            {
                _1372 = _1364;
            }
            float4 _1380;
            if (_1340 == 4u)
            {
                _1380 = retroreflectionTexture.sample(anisotropySampler, _1336);
            }
            else
            {
                _1380 = _1372;
            }
            float4 _1388;
            if (_1340 == 5u)
            {
                _1388 = retroreflectionTexture.sample(transmissionSampler, _1336);
            }
            else
            {
                _1388 = _1380;
            }
            float4 _1396;
            if (_1340 == 6u)
            {
                _1396 = retroreflectionTexture.sample(diffuseTransmissionSampler, _1336);
            }
            else
            {
                _1396 = _1388;
            }
            _1401 = _1396;
        }
        float2 _1407 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _1420 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _1407) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _1407) + MaterialExt.uvTransformExt[21u].z);
        float4 _1485;
        if (_496)
        {
            _1485 = transmissionTexture.sample(transmissionSampler, _1420);
        }
        else
        {
            uint _1424 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _1432;
            if (_1424 == 0u)
            {
                _1432 = transmissionTexture.sample(clearcoatSampler, _1420);
            }
            else
            {
                _1432 = float4(0.0);
            }
            float4 _1440;
            if (_1424 == 1u)
            {
                _1440 = transmissionTexture.sample(sheenSampler, _1420);
            }
            else
            {
                _1440 = _1432;
            }
            float4 _1448;
            if (_1424 == 2u)
            {
                _1448 = transmissionTexture.sample(specularSampler, _1420);
            }
            else
            {
                _1448 = _1440;
            }
            float4 _1456;
            if (_1424 == 3u)
            {
                _1456 = transmissionTexture.sample(iridescenceSampler, _1420);
            }
            else
            {
                _1456 = _1448;
            }
            float4 _1464;
            if (_1424 == 4u)
            {
                _1464 = transmissionTexture.sample(anisotropySampler, _1420);
            }
            else
            {
                _1464 = _1456;
            }
            float4 _1472;
            if (_1424 == 5u)
            {
                _1472 = transmissionTexture.sample(transmissionSampler, _1420);
            }
            else
            {
                _1472 = _1464;
            }
            float4 _1480;
            if (_1424 == 6u)
            {
                _1480 = transmissionTexture.sample(diffuseTransmissionSampler, _1420);
            }
            else
            {
                _1480 = _1472;
            }
            _1485 = _1480;
        }
        float2 _1491 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _1504 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _1491) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _1491) + MaterialExt.uvTransformExt[23u].z);
        float4 _1569;
        if (_496)
        {
            _1569 = thicknessTexture.sample(transmissionSampler, _1504);
        }
        else
        {
            uint _1508 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _1516;
            if (_1508 == 0u)
            {
                _1516 = thicknessTexture.sample(clearcoatSampler, _1504);
            }
            else
            {
                _1516 = float4(0.0);
            }
            float4 _1524;
            if (_1508 == 1u)
            {
                _1524 = thicknessTexture.sample(sheenSampler, _1504);
            }
            else
            {
                _1524 = _1516;
            }
            float4 _1532;
            if (_1508 == 2u)
            {
                _1532 = thicknessTexture.sample(specularSampler, _1504);
            }
            else
            {
                _1532 = _1524;
            }
            float4 _1540;
            if (_1508 == 3u)
            {
                _1540 = thicknessTexture.sample(iridescenceSampler, _1504);
            }
            else
            {
                _1540 = _1532;
            }
            float4 _1548;
            if (_1508 == 4u)
            {
                _1548 = thicknessTexture.sample(anisotropySampler, _1504);
            }
            else
            {
                _1548 = _1540;
            }
            float4 _1556;
            if (_1508 == 5u)
            {
                _1556 = thicknessTexture.sample(transmissionSampler, _1504);
            }
            else
            {
                _1556 = _1548;
            }
            float4 _1564;
            if (_1508 == 6u)
            {
                _1564 = thicknessTexture.sample(diffuseTransmissionSampler, _1504);
            }
            else
            {
                _1564 = _1556;
            }
            _1569 = _1564;
        }
        float2 _1575 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _1588 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _1575) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _1575) + MaterialExt.uvTransformExt[25u].z);
        float4 _1653;
        if (_496)
        {
            _1653 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1588);
        }
        else
        {
            uint _1592 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _1600;
            if (_1592 == 0u)
            {
                _1600 = diffuseTransmissionTexture.sample(clearcoatSampler, _1588);
            }
            else
            {
                _1600 = float4(0.0);
            }
            float4 _1608;
            if (_1592 == 1u)
            {
                _1608 = diffuseTransmissionTexture.sample(sheenSampler, _1588);
            }
            else
            {
                _1608 = _1600;
            }
            float4 _1616;
            if (_1592 == 2u)
            {
                _1616 = diffuseTransmissionTexture.sample(specularSampler, _1588);
            }
            else
            {
                _1616 = _1608;
            }
            float4 _1624;
            if (_1592 == 3u)
            {
                _1624 = diffuseTransmissionTexture.sample(iridescenceSampler, _1588);
            }
            else
            {
                _1624 = _1616;
            }
            float4 _1632;
            if (_1592 == 4u)
            {
                _1632 = diffuseTransmissionTexture.sample(anisotropySampler, _1588);
            }
            else
            {
                _1632 = _1624;
            }
            float4 _1640;
            if (_1592 == 5u)
            {
                _1640 = diffuseTransmissionTexture.sample(transmissionSampler, _1588);
            }
            else
            {
                _1640 = _1632;
            }
            float4 _1648;
            if (_1592 == 6u)
            {
                _1648 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1588);
            }
            else
            {
                _1648 = _1640;
            }
            _1653 = _1648;
        }
        float2 _1659 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _1672 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _1659) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _1659) + MaterialExt.uvTransformExt[27u].z);
        float4 _1737;
        if (_496)
        {
            _1737 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1672);
        }
        else
        {
            uint _1676 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _1684;
            if (_1676 == 0u)
            {
                _1684 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _1672);
            }
            else
            {
                _1684 = float4(0.0);
            }
            float4 _1692;
            if (_1676 == 1u)
            {
                _1692 = diffuseTransmissionColorTexture.sample(sheenSampler, _1672);
            }
            else
            {
                _1692 = _1684;
            }
            float4 _1700;
            if (_1676 == 2u)
            {
                _1700 = diffuseTransmissionColorTexture.sample(specularSampler, _1672);
            }
            else
            {
                _1700 = _1692;
            }
            float4 _1708;
            if (_1676 == 3u)
            {
                _1708 = diffuseTransmissionColorTexture.sample(iridescenceSampler, _1672);
            }
            else
            {
                _1708 = _1700;
            }
            float4 _1716;
            if (_1676 == 4u)
            {
                _1716 = diffuseTransmissionColorTexture.sample(anisotropySampler, _1672);
            }
            else
            {
                _1716 = _1708;
            }
            float4 _1724;
            if (_1676 == 5u)
            {
                _1724 = diffuseTransmissionColorTexture.sample(transmissionSampler, _1672);
            }
            else
            {
                _1724 = _1716;
            }
            float4 _1732;
            if (_1676 == 6u)
            {
                _1732 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1672);
            }
            else
            {
                _1732 = _1724;
            }
            _1737 = _1732;
        }
        float2 _1744 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1759 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1744) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1744) + Material.uvTransform[7u].z));
        float _1776;
        float3 _1777;
        if (Material.materialFlags2.x != 0u)
        {
            _1776 = Material.extParams0.y;
            _1777 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1776 = 1.5;
            _1777 = float3(0.039999999105930328369140625);
        }
        bool _1779 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1803;
        float3 _1804;
        if (_1779)
        {
            float3 _1795;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1795 = MaterialExt.sheen.xyz * _813.xyz;
            }
            else
            {
                _1795 = MaterialExt.sheen.xyz;
            }
            float _1802;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1802 = MaterialExt.sheen.w * _897.w;
            }
            else
            {
                _1802 = MaterialExt.sheen.w;
            }
            _1803 = _1802;
            _1804 = _1795;
        }
        else
        {
            _1803 = 0.0;
            _1804 = float3(0.0);
        }
        bool _1806 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1858;
        float3 _1859;
        float _1860;
        if (_1806)
        {
            float _1822;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1822 = MaterialExt.clearcoat.x * _561.x;
            }
            else
            {
                _1822 = MaterialExt.clearcoat.x;
            }
            float _1829;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1829 = MaterialExt.clearcoat.y * _645.y;
            }
            else
            {
                _1829 = MaterialExt.clearcoat.y;
            }
            float3 _1856;
            do
            {
                bool _1837;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1837 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1837 = false;
                }
                if (_1837)
                {
                    float3 _1847 = fast::normalize(((_729.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1856 = ((_391 * _1847.x) + (_390 * _1847.y)) + (_392 * _1847.z);
                    break;
                }
                _1856 = _392;
                break;
            } while(false);
            _1858 = _1822;
            _1859 = _1856;
            _1860 = fast::clamp(_1829, 0.0, 1.0);
        }
        else
        {
            _1858 = 0.0;
            _1859 = _392;
            _1860 = 0.0;
        }
        bool3 _1861 = bool3(_1806);
        float3 _1894;
        float3 _1895;
        float _1896;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1875;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1874 = float4(1.0);
                _1874.w = _981.w;
                _1875 = _1874;
            }
            else
            {
                _1875 = float4(1.0);
            }
            float4 _1881;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1881 = float4(_1065.x, _1065.y, _1065.z, _1875.w);
            }
            else
            {
                _1881 = _1875;
            }
            float _1892 = MaterialExt.specular.w * _1881.w;
            _1894 = precise::min((_1777 * MaterialExt.specular.xyz) * _1881.xyz, float3(1.0));
            _1895 = float3(_1892);
            _1896 = _1892;
        }
        else
        {
            _1894 = _1777;
            _1895 = float3(1.0);
            _1896 = 1.0;
        }
        bool _1898 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _1920;
        float _1921;
        if (_1898)
        {
            float _1911;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _1911 = MaterialExt.transmission.x * _1485.x;
            }
            else
            {
                _1911 = MaterialExt.transmission.x;
            }
            float _1919;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _1919 = MaterialExt.transmission.y;
            }
            else
            {
                _1919 = 0.0;
            }
            _1920 = _1911;
            _1921 = _1919;
        }
        else
        {
            _1920 = 0.0;
            _1921 = 0.0;
        }
        bool _1923 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _1942;
        float3 _1943;
        float _1944;
        if (_1923)
        {
            float _1941;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _1941 = MaterialExt.transmission.z * _1569.y;
            }
            else
            {
                _1941 = MaterialExt.transmission.z;
            }
            _1942 = _1941;
            _1943 = MaterialExt.attenuation.xyz;
            _1944 = MaterialExt.transmission.w;
        }
        else
        {
            _1942 = 0.0;
            _1943 = float3(0.0);
            _1944 = 0.0;
        }
        bool _1946 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _2001;
        float3 _2002;
        float _2003;
        if (_1946)
        {
            float _1962;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _1962 = MaterialExt.diffuseTransmission.w * _1653.w;
            }
            else
            {
                _1962 = MaterialExt.diffuseTransmission.w;
            }
            float3 _1969;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _1969 = MaterialExt.diffuseTransmission.xyz * _1737.xyz;
            }
            else
            {
                _1969 = MaterialExt.diffuseTransmission.xyz;
            }
            float _2000;
            if (_1923)
            {
                _2000 = (_1942 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _2000 = 1.0;
            }
            _2001 = _1962;
            _2002 = _1969;
            _2003 = _2000;
        }
        else
        {
            _2001 = 0.0;
            _2002 = float3(0.0);
            _2003 = 1.0;
        }
        bool _2005 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _2032;
        float _2033;
        float _2034;
        if (_2005)
        {
            float _2022;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _2022 = MaterialExt.iridescence.x * _1149.x;
            }
            else
            {
                _2022 = MaterialExt.iridescence.x;
            }
            float _2031;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _2031 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1233.y);
            }
            else
            {
                _2031 = MaterialExt.iridescence.w;
            }
            _2032 = _2022;
            _2033 = MaterialExt.iridescence.y;
            _2034 = _2031;
        }
        else
        {
            _2032 = 0.0;
            _2033 = 1.2999999523162841796875;
            _2034 = 0.0;
        }
        bool _2036 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _2078;
        float3 _2079;
        float _2080;
        if (_2036)
        {
            float2 _2049;
            float _2050;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _2049 = (_1317.xy * 2.0) - float2(1.0);
                _2050 = _1317.z;
            }
            else
            {
                _2049 = float2(1.0, 0.0);
                _2050 = 1.0;
            }
            float _2053 = cos(MaterialExt.anisotropy.y);
            float _2054 = sin(MaterialExt.anisotropy.y);
            float3 _2064 = fast::normalize(float3((_2053 * _2049.x) - (_2054 * _2049.y), (_2054 * _2049.x) + (_2053 * _2049.y), 0.0));
            float3 _2072 = ((_391 * _2064.x) + (_390 * _2064.y)) + (_442 * _2064.z);
            _2078 = _2072;
            _2079 = cross(_392, _2072);
            _2080 = fast::clamp(MaterialExt.anisotropy.x * _2050, 0.0, 1.0);
        }
        else
        {
            _2078 = _391;
            _2079 = _390;
            _2080 = 0.0;
        }
        float _2096;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _2095;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _2095 = MaterialExt.retroreflection.x * _1401.x;
            }
            else
            {
                _2095 = MaterialExt.retroreflection.x;
            }
            _2096 = _2095;
        }
        else
        {
            _2096 = 0.0;
        }
        float _2097 = fast::clamp(fast::clamp(Material.pbrParams.y * _464.y, 0.0, 1.0), 0.0, 1.0);
        float _2099 = _2097 * _2097;
        float _2100 = dot(_442, _359);
        float _2101 = fast::clamp(_2100, 0.0, 1.0);
        float3 _2375;
        float3 _2376;
        float _2377;
        if (_2005)
        {
            float _2107;
            float _2113;
            bool _2114;
            float3 _2242;
            do
            {
                _2107 = mix(1.0, _2033, smoothstep(0.0, 0.02999999932944774627685546875, _2034));
                _2113 = 1.0 - ((1.0 / (_2107 * _2107)) * (1.0 - (_2101 * _2101)));
                _2114 = _2113 < 0.0;
                if (_2114)
                {
                    _2242 = float3(1.0);
                    break;
                }
                float _2117 = sqrt(_2113);
                float _2120 = (_2107 - 1.0) / (_2107 + 1.0);
                float _2121 = _2120 * _2120;
                float _2123 = fast::clamp(1.0 - _2101, 0.0, 1.0);
                float _2124 = _2123 * _2123;
                float _2129 = _2121 + ((1.0 - _2121) * ((_2123 * _2124) * _2124));
                float _2130 = 1.0 - _2129;
                bool _2131 = _2107 < 1.0;
                float _2133 = 0.0;
                float _2134 = 3.1415927410125732421875;
                float3 _2137 = sqrt(fast::clamp(_1894, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2140 = (float3(1.0) + _2137) / (float3(1.0) - _2137);
                float3 _2141 = float3(_2107);
                float3 _2144 = (_2140 - _2141) / (_2140 + _2141);
                float3 _2145 = _2144 * _2144;
                float _2147 = fast::clamp(1.0 - _2117, 0.0, 1.0);
                float _2148 = _2147 * _2147;
                float3 _2153 = _2145 + ((float3(1.0) - _2145) * ((_2147 * _2148) * _2148));
                float3 _2157 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2140.x < _2107));
                float3 _2163;
                if (_2140.y < _2107)
                {
                    float3 _2162 = _2157;
                    _2162.y = 3.1415927410125732421875;
                    _2163 = _2162;
                }
                else
                {
                    _2163 = _2157;
                }
                float3 _2169;
                if (_2140.z < _2107)
                {
                    float3 _2168 = _2163;
                    _2168.z = 3.1415927410125732421875;
                    _2169 = _2168;
                }
                else
                {
                    _2169 = _2163;
                }
                float _2172 = ((2.0 * _2107) * _2034) * _2117;
                float3 _2174 = float3(_2131 ? 0.0 : 3.1415927410125732421875) + _2169;
                float3 _2176 = fast::clamp(_2153 * _2129, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2177 = sqrt(_2176);
                float3 _2181 = (_2153 * (_2130 * _2130)) / (float3(1.0) - _2176);
                float3 _2186 = (_2181 - float3(_2130)) * _2177;
                float3 _2187 = _2174 * 1.0;
                float _2193 = _2172 * _2172;
                float3 _2197 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2172 * 6.2831850833333646733080968260765e-09)) + _2187)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2193 * (-3.9478415652677374052086090028268e-17)));
                _2197.x = _2197.x + ((1.6440829142538859741762280464172e-08 * cos((_2172 * 0.014073706232011318206787109375) + _2187.x)) * exp(_2193 * (-1.7876617164347408106550574302673e-07)));
                float3 _2215 = _2174 * 2.0;
                float3 _2224 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2172 * 1.2566370166666729346616193652153e-08)) + _2215)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2193 * (-1.5791366261070949620834436011307e-16)));
                _2224.x = _2224.x + ((1.6440829142538859741762280464172e-08 * cos((_2172 * 0.02814741246402263641357421875) + _2215.x)) * exp(_2193 * (-7.1506468657389632426202297210693e-07)));
                _2242 = precise::max(((float3(_2129) + _2181) + (_2186 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2197 * float3(9358914.0))) * 2.0))) + ((_2186 * _2177) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2224 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _2372;
            do
            {
                if (_2114)
                {
                    _2372 = float3(1.0);
                    break;
                }
                float _2247 = sqrt(_2113);
                float _2250 = (_2107 - 1.0) / (_2107 + 1.0);
                float _2251 = _2250 * _2250;
                float _2253 = fast::clamp(1.0 - _2101, 0.0, 1.0);
                float _2254 = _2253 * _2253;
                float _2259 = _2251 + ((1.0 - _2251) * ((_2253 * _2254) * _2254));
                float _2260 = 1.0 - _2259;
                bool _2261 = _2107 < 1.0;
                float _2263 = 0.0;
                float _2264 = 3.1415927410125732421875;
                float3 _2267 = sqrt(fast::clamp(_354.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2270 = (float3(1.0) + _2267) / (float3(1.0) - _2267);
                float3 _2271 = float3(_2107);
                float3 _2274 = (_2270 - _2271) / (_2270 + _2271);
                float3 _2275 = _2274 * _2274;
                float _2277 = fast::clamp(1.0 - _2247, 0.0, 1.0);
                float _2278 = _2277 * _2277;
                float3 _2283 = _2275 + ((float3(1.0) - _2275) * ((_2277 * _2278) * _2278));
                float3 _2287 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2270.x < _2107));
                float3 _2293;
                if (_2270.y < _2107)
                {
                    float3 _2292 = _2287;
                    _2292.y = 3.1415927410125732421875;
                    _2293 = _2292;
                }
                else
                {
                    _2293 = _2287;
                }
                float3 _2299;
                if (_2270.z < _2107)
                {
                    float3 _2298 = _2293;
                    _2298.z = 3.1415927410125732421875;
                    _2299 = _2298;
                }
                else
                {
                    _2299 = _2293;
                }
                float _2302 = ((2.0 * _2107) * _2034) * _2247;
                float3 _2304 = float3(_2261 ? 0.0 : 3.1415927410125732421875) + _2299;
                float3 _2306 = fast::clamp(_2283 * _2259, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2307 = sqrt(_2306);
                float3 _2311 = (_2283 * (_2260 * _2260)) / (float3(1.0) - _2306);
                float3 _2316 = (_2311 - float3(_2260)) * _2307;
                float3 _2317 = _2304 * 1.0;
                float _2323 = _2302 * _2302;
                float3 _2327 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2302 * 6.2831850833333646733080968260765e-09)) + _2317)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2323 * (-3.9478415652677374052086090028268e-17)));
                _2327.x = _2327.x + ((1.6440829142538859741762280464172e-08 * cos((_2302 * 0.014073706232011318206787109375) + _2317.x)) * exp(_2323 * (-1.7876617164347408106550574302673e-07)));
                float3 _2345 = _2304 * 2.0;
                float3 _2354 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2302 * 1.2566370166666729346616193652153e-08)) + _2345)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2323 * (-1.5791366261070949620834436011307e-16)));
                _2354.x = _2354.x + ((1.6440829142538859741762280464172e-08 * cos((_2302 * 0.02814741246402263641357421875) + _2345.x)) * exp(_2323 * (-7.1506468657389632426202297210693e-07)));
                _2372 = precise::max(((float3(_2259) + _2311) + (_2316 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2327 * float3(9358914.0))) * 2.0))) + ((_2316 * _2307) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2354 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _2375 = _2372;
            _2376 = _2242;
            _2377 = (_2034 == 0.0) ? 0.0 : _2032;
        }
        else
        {
            _2375 = float3(0.0);
            _2376 = float3(0.0);
            _2377 = _2032;
        }
        float3 _2390;
        if (_1806)
        {
            float3 _2382 = float3(0.959999978542327880859375);
            float3 _2383 = float3(1.0);
            _2390 = select(float3(0.0), float3(0.039999999105930328369140625), _1861) + (select(float3(1.0), float3(0.959999978542327880859375), _1861) * powr(fast::clamp(1.0 - fast::clamp(dot(_1859, _359), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _2390 = float3(0.0);
        }
        float3x3 _2402 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _2405 = irradianceEnvTexture.sample(envSampler, (_442 * _2402));
        float3 _2410 = (_2405.xyz * Frame.iblParams.y) * _354.xyz;
        float3 _2441;
        if (_1946)
        {
            float4 _2418 = irradianceEnvTexture.sample(envSampler, ((-_442) * _2402));
            float3 _2421 = (_2418.xyz * Frame.iblParams.y) * _2002;
            float3 _2438;
            if (_1923)
            {
                float3 _2437;
                do
                {
                    if (_1944 == 0.0)
                    {
                        _2437 = _2421;
                        break;
                    }
                    if (_2003 == 0.0)
                    {
                        _2437 = _2421;
                        break;
                    }
                    _2437 = powr(_1943, float3(precise::min(_2003 / _1944, 3.0000000054977557577780399428115e+38))) * _2421;
                    break;
                } while(false);
                _2438 = _2437;
            }
            else
            {
                _2438 = _2421;
            }
            _2441 = mix(_2410, _2438, float3(_2001));
        }
        else
        {
            _2441 = _2410;
        }
        float3 _2913;
        if (_1898)
        {
            float3 _2881;
            float _2882;
            if (_1921 != 0.0)
            {
                float _2572 = ((_1776 - 1.0) * 0.02500000037252902984619140625) * _1921;
                float _2573 = _1776 - _2572;
                float _2574 = _1776 + _2572;
                float3 _2575 = -_359;
                float3 _2576 = fast::normalize(_442);
                float3 _2578 = refract(_2575, _2576, 1.0 / _2573);
                float3 _2579 = -_2576;
                float _2580 = dot(_2578, _2578);
                bool _2585;
                if (_2580 > 0.0)
                {
                    _2585 = _2580 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2585 = false;
                }
                float3 _2589;
                if (_2585)
                {
                    _2589 = fast::normalize(_2578);
                }
                else
                {
                    _2589 = _2579;
                }
                float _2632;
                float _2633;
                bool _2640;
                float3 _2605 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2615 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2589 * _1942) * _2605), 1.0);
                float2 _2619 = _2615.xy / float2(_2615.w);
                float2 _2626 = float2((_2619.x * 0.5) + 0.5, 0.5 - (_2619.y * 0.5));
                float3 _2693;
                do
                {
                    _2632 = float(Frame.frameFlags.z & 65535u);
                    _2633 = log2(_2632);
                    float _2638 = _2633 * (_2097 * fast::clamp((_2573 * 2.0) - 2.0, 0.0, 1.0));
                    _2640 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_2640)
                    {
                        _2693 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2626, level(_2638)).xyz;
                        break;
                    }
                    float _2649 = exp2(_2638) - 1.0;
                    if (_2649 < 0.5)
                    {
                        _2693 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2626, level(0.0)).xyz;
                        break;
                    }
                    float _2659 = (0.5 * _2649) / _2632;
                    float _2662 = -_2659;
                    _2693 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2626 + float2(_2662)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2626 + float2(_2659, _2662)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2626 + float2(_2662, _2659)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2626 + float2(_2659)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2696 = refract(_2575, _2576, 1.0 / _1776);
                float _2697 = dot(_2696, _2696);
                bool _2702;
                if (_2697 > 0.0)
                {
                    _2702 = _2697 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2702 = false;
                }
                float3 _2706;
                if (_2702)
                {
                    _2706 = fast::normalize(_2696);
                }
                else
                {
                    _2706 = _2579;
                }
                float4 _2714 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2706 * _1942) * _2605), 1.0);
                float2 _2718 = _2714.xy / float2(_2714.w);
                float2 _2725 = float2((_2718.x * 0.5) + 0.5, 0.5 - (_2718.y * 0.5));
                float3 _2785;
                do
                {
                    float _2732 = _2633 * (_2097 * fast::clamp((_1776 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2640)
                    {
                        _2785 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2725, level(_2732)).xyz;
                        break;
                    }
                    float _2741 = exp2(_2732) - 1.0;
                    if (_2741 < 0.5)
                    {
                        _2785 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2725, level(0.0)).xyz;
                        break;
                    }
                    float _2751 = (0.5 * _2741) / _2632;
                    float _2754 = -_2751;
                    _2785 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2725 + float2(_2754)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2725 + float2(_2751, _2754)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2725 + float2(_2754, _2751)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2725 + float2(_2751)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2788 = refract(_2575, _2576, 1.0 / _2574);
                float _2789 = dot(_2788, _2788);
                bool _2794;
                if (_2789 > 0.0)
                {
                    _2794 = _2789 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2794 = false;
                }
                float3 _2798;
                if (_2794)
                {
                    _2798 = fast::normalize(_2788);
                }
                else
                {
                    _2798 = _2579;
                }
                float3 _2800 = (_2798 * _1942) * _2605;
                float4 _2807 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2800, 1.0);
                float2 _2811 = _2807.xy / float2(_2807.w);
                float2 _2818 = float2((_2811.x * 0.5) + 0.5, 0.5 - (_2811.y * 0.5));
                float3 _2878;
                do
                {
                    float _2825 = _2633 * (_2097 * fast::clamp((_2574 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2640)
                    {
                        _2878 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2818, level(_2825)).xyz;
                        break;
                    }
                    float _2834 = exp2(_2825) - 1.0;
                    if (_2834 < 0.5)
                    {
                        _2878 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2818, level(0.0)).xyz;
                        break;
                    }
                    float _2844 = (0.5 * _2834) / _2632;
                    float _2847 = -_2844;
                    _2878 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2818 + float2(_2847)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2818 + float2(_2844, _2847)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2818 + float2(_2847, _2844)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2818 + float2(_2844)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _2881 = float3(_2693.x, _2785.y, _2878.z);
                _2882 = length(_2800);
            }
            else
            {
                float3 _2451 = fast::normalize(_442);
                float3 _2453 = refract(-_359, _2451, 1.0 / _1776);
                float _2455 = dot(_2453, _2453);
                bool _2460;
                if (_2455 > 0.0)
                {
                    _2460 = _2455 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2460 = false;
                }
                float3 _2464;
                if (_2460)
                {
                    _2464 = fast::normalize(_2453);
                }
                else
                {
                    _2464 = -_2451;
                }
                float3 _2482 = (_2464 * _1942) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2491 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2482, 1.0);
                float2 _2495 = _2491.xy / float2(_2491.w);
                float2 _2502 = float2((_2495.x * 0.5) + 0.5, 0.5 - (_2495.y * 0.5));
                float3 _2569;
                do
                {
                    float _2508 = float(Frame.frameFlags.z & 65535u);
                    float _2514 = log2(_2508) * (_2097 * fast::clamp((_1776 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _2569 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2502, level(_2514)).xyz;
                        break;
                    }
                    float _2525 = exp2(_2514) - 1.0;
                    if (_2525 < 0.5)
                    {
                        _2569 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2502, level(0.0)).xyz;
                        break;
                    }
                    float _2535 = (0.5 * _2525) / _2508;
                    float _2538 = -_2535;
                    _2569 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2502 + float2(_2538)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2502 + float2(_2535, _2538)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2502 + float2(_2538, _2535)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2502 + float2(_2535)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _2881 = _2569;
                _2882 = length(_2482);
            }
            float3 _2896;
            do
            {
                if (_1944 == 0.0)
                {
                    _2896 = _2881;
                    break;
                }
                if (_2882 == 0.0)
                {
                    _2896 = _2881;
                    break;
                }
                _2896 = powr(_1943, float3(precise::min(_2882 / _1944, 3.0000000054977557577780399428115e+38))) * _2881;
                break;
            } while(false);
            float4 _2902 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(_2101, _2097), float2(0.0), float2(1.0)), level(0.0));
            _2913 = mix(_2441, ((float3(1.0) - ((_1894 * _2902.x) + (float3(1.0) * _2902.y))) * _2896) * _354.xyz, float3(_1920));
        }
        else
        {
            _2913 = _2441;
        }
        float2 _2915 = fast::clamp(float2(_2101, _2097), float2(0.0), float2(1.0));
        float4 _2919 = brdfLutTexture.sample(brdfLutSampler, _2915);
        float _2920 = 1.0 - _2097;
        float3 _2921 = float3(_2920);
        float _2924 = 1.0 - _2101;
        float _2925 = powr(_2924, 5.0);
        float _2928 = _2919.x;
        float _2930 = _2919.y;
        float3 _2933 = (((_354.xyz + ((precise::max(_2921, _354.xyz) - _354.xyz) * _2925)) * _2928) + float3(_2930)) * 1.0;
        float _2935 = 1.0 - (_2928 + _2930);
        float3 _2936 = float3(1.0) - _354.xyz;
        float3 _2939 = (_354.xyz + (_2936 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _2945 = _2933 + (((_2933 * _2935) * _2939) / (float3(1.0) - (_2939 * _2935)));
        float4 _2949 = brdfLutTexture.sample(brdfLutSampler, _2915);
        float _2954 = _2949.x;
        float _2956 = _2949.y;
        float3 _2959 = (((_1894 + ((precise::max(_2921, _1894) - _1894) * _2925)) * _2954) + float3(_2956)) * _1896;
        float _2961 = 1.0 - (_2954 + _2956);
        float3 _2962 = float3(1.0) - _1894;
        float3 _2965 = (_1894 + (_2962 * float3(0.0476190485060214996337890625))) * _1896;
        float3 _2971 = _2959 + (((_2959 * _2961) * _2965) / (float3(1.0) - (_2965 * _2961)));
        float3 _3015;
        if (_2036)
        {
            float _2993 = 1.0 - (_2080 * _2920);
            _3015 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_359, fast::normalize(mix(cross(cross(_2079, _359), _2079), _442, float3(((_2993 * _2993) * _2993) * _2993))))) * _2402), level(_2097 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3015 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_359, _442)) * _2402), level(_2097 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _3016 = _2945 * _3015;
        float3 _3017 = mix(_2913, _3015, _2971);
        float3 _3033;
        float3 _3034;
        if (_2005)
        {
            float3 _3021 = float3(_2377);
            _3033 = mix(_3017, (_2913 * (1.0 - precise::max(_2376.x, precise::max(_2376.y, _2376.z)))) + (_2376 * _3015), _3021);
            _3034 = mix(_3016, _3015 * _2375, _3021);
        }
        else
        {
            _3033 = _3017;
            _3034 = _3016;
        }
        bool _3035 = _2096 != 0.0;
        float3 _3107;
        float3 _3108;
        if (_3035)
        {
            float3 _3040 = ((_442 * 2.0) * _2100) - _359;
            float3 _3084;
            if (_2036)
            {
                float _3062 = 1.0 - (_2080 * _2920);
                _3084 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3040, fast::normalize(mix(cross(cross(_2079, _3040), _2079), _442, float3(((_3062 * _3062) * _3062) * _3062))))) * _2402), level(_2097 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _3084 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3040, _442)) * _2402), level(_2097 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _3085 = _2945 * _3084;
            float3 _3086 = mix(_2913, _3084, _2971);
            float3 _3102;
            float3 _3103;
            if (_2005)
            {
                float3 _3090 = float3(_2377);
                _3102 = mix(_3086, (_2913 * (1.0 - precise::max(_2376.x, precise::max(_2376.y, _2376.z)))) + (_2376 * _3084), _3090);
                _3103 = mix(_3085, _3084 * _2375, _3090);
            }
            else
            {
                _3102 = _3086;
                _3103 = _3085;
            }
            float3 _3104 = float3(_2096);
            _3107 = mix(_3034, _3103, _3104);
            _3108 = mix(_3033, _3102, _3104);
        }
        else
        {
            _3107 = _3034;
            _3108 = _3033;
        }
        float3 _3126;
        if (_1806)
        {
            _3126 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_359, _1859)) * _2402), level(_1860 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3126 = float3(0.0);
        }
        float _3165;
        float3 _3166;
        if (_1779)
        {
            float2 _3136 = float2(_2101, _1803);
            _3165 = 1.0 - (precise::max(precise::max(_1804.x, _1804.y), _1804.z) * sheenELutTexture.sample(brdfLutSampler, _3136, level(0.0)).x);
            _3166 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_359, _442)) * _2402), level(_1803 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1804) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_3136, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _3165 = 1.0;
            _3166 = float3(0.0);
        }
        float3 _3167 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _464.z, 0.0, 1.0), 0.0, 1.0));
        float3 _3171 = _2390 * (_1806 ? _1858 : 0.0);
        float3 _3178 = mix(_3166 + (mix(_3108, _3107, _3167) * _3165), _3126, _3171) * (1.0 + (Material.pbrParams.w * (_1759.x - 1.0)));
        float3 _4396;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _3186 = ((_442 * 2.0) * _2100) - _359;
            uint _3187 = min(Lights.lightInfo.x, 64u);
            float3 _3189;
            _3189 = float3(0.0);
            float3 _3190;
            for (uint _3192 = 0u; _3192 < _3187; _3189 = _3190, _3192++)
            {
                uint _3197 = 4u * _3192;
                uint _3200 = _3197 + 2u;
                uint _3203 = _3197 + 3u;
                float3 _3215;
                if (uint(Lights.lights[_3203].y) != 0u)
                {
                    _3215 = Lights.lights[_3200].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _3215 = -Lights.lights[_3197].xyz;
                }
                float3 _3216 = fast::normalize(_3215);
                float3 _3218 = fast::normalize(_3216 + _359);
                float _3220 = fast::clamp(dot(_442, _3216), 0.0, 1.0);
                float _3221 = dot(_442, _3218);
                float _3222 = fast::clamp(_3221, 0.0, 1.0);
                uint _3223 = _3197 + 1u;
                uint _3229 = uint(Lights.lights[_3203].y);
                bool _3230 = _3229 != 0u;
                float _3250;
                if (_3230)
                {
                    float _3234 = length(_3215);
                    float _3249;
                    do
                    {
                        if (Lights.lights[_3197].w <= 0.0)
                        {
                            _3249 = 1.0 / powr(_3234, 2.0);
                            break;
                        }
                        _3249 = precise::max(precise::min(1.0 - powr(_3234 / Lights.lights[_3197].w, 4.0), 1.0), 0.0) / powr(_3234, 2.0);
                        break;
                    } while(false);
                    _3250 = _3249;
                }
                else
                {
                    _3250 = 1.0;
                }
                bool _3251 = _3229 == 2u;
                float _3274;
                if (_3251)
                {
                    float _3273;
                    do
                    {
                        float _3262 = dot(fast::normalize(Lights.lights[_3197].xyz), fast::normalize(-_3215));
                        if (_3262 > Lights.lights[_3203].x)
                        {
                            if (_3262 < Lights.lights[_3200].w)
                            {
                                float _3271 = (_3262 - Lights.lights[_3203].x) / (Lights.lights[_3200].w - Lights.lights[_3203].x);
                                _3273 = _3271 * _3271;
                                break;
                            }
                            _3273 = 1.0;
                            break;
                        }
                        _3273 = 0.0;
                        break;
                    } while(false);
                    _3274 = _3273;
                }
                else
                {
                    _3274 = 1.0;
                }
                float3 _3279 = Lights.lights[_3223].xyz * ((_3250 * _3274) * Lights.lights[_3223].w);
                uint _3283 = uint(precise::max(Lights.lights[_3203].z, 0.0));
                uint _3286 = uint(precise::max(Lights.lights[_3203].w, 1.0));
                bool _3287 = Lights.lights[_3203].z >= 0.0;
                bool _3288 = _3229 == 0u;
                uint _3354;
                bool _3355;
                if (_3288)
                {
                    float _3329 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _3331;
                    bool _3334;
                    _3331 = _3283;
                    _3334 = false;
                    bool _3335;
                    uint _3332;
                    for (uint _3336 = 0u; _3336 < _3286; _3331 = _3332, _3334 = _3335, _3336++)
                    {
                        bool _3341 = !_3334;
                        bool _3348;
                        if (_3341)
                        {
                            _3348 = _3329 <= Shadows.shadowRects[_3283 + _3336].w;
                        }
                        else
                        {
                            _3348 = false;
                        }
                        if (_3348)
                        {
                            _3332 = _3283 + _3336;
                        }
                        else
                        {
                            _3332 = _3331;
                        }
                        _3335 = _3341 ? _3348 : true;
                    }
                    _3354 = _3331;
                    _3355 = _3287 ? _3334 : false;
                }
                else
                {
                    uint _3324;
                    if (_3229 == 1u)
                    {
                        float3 _3295 = in.in_var_WORLD_POSITION - Lights.lights[_3200].xyz;
                        float3 _3296 = abs(_3295);
                        float _3306 = _3296.x;
                        float _3307 = _3296.y;
                        bool _3313;
                        if (_3306 >= _3307)
                        {
                            _3313 = _3306 >= _3296.z;
                        }
                        else
                        {
                            _3313 = false;
                        }
                        uint _3320;
                        if (_3313)
                        {
                            _3320 = (_3295.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _3320 = (_3307 >= _3296.z) ? ((_3295.y >= 0.0) ? 2u : 3u) : ((_3295.z >= 0.0) ? 4u : 5u);
                        }
                        _3324 = _3283 + min(_3320, (_3286 - 1u));
                    }
                    else
                    {
                        _3324 = _3283;
                    }
                    _3354 = _3324;
                    _3355 = _3287;
                }
                float _3524;
                if (_3355)
                {
                    bool _3363 = Shadows.shadowParams[_3354].y > 0.5;
                    float _3373;
                    if (_3363)
                    {
                        _3373 = Shadows.shadowParams[_3354].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_3200].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _3373 = Shadows.shadowParams[_3354].x;
                    }
                    float4 _3385 = Shadows.shadowMatrices[_3354] * float4(in.in_var_WORLD_POSITION + (_392 * (Lights.shadowInfo.x * _3373)), 1.0);
                    float _3387 = _3385.w;
                    float3 _3391 = _3385.xyz / float3(precise::max(abs(_3387), 9.9999996826552253889678874634872e-21));
                    bool _3397;
                    if (_3387 > 0.0)
                    {
                        _3397 = _3391.z >= 0.0;
                    }
                    else
                    {
                        _3397 = false;
                    }
                    bool _3402;
                    if (_3397)
                    {
                        _3402 = _3391.z <= 1.0;
                    }
                    else
                    {
                        _3402 = false;
                    }
                    bool _3408;
                    if (_3402)
                    {
                        _3408 = abs(_3391.x) <= 1.0;
                    }
                    else
                    {
                        _3408 = false;
                    }
                    bool _3414;
                    if (_3408)
                    {
                        _3414 = abs(_3391.y) <= 1.0;
                    }
                    else
                    {
                        _3414 = false;
                    }
                    float _3416 = fast::clamp(_3391.z, 0.0, 1.0);
                    float _3434;
                    do
                    {
                        if (_3363)
                        {
                            float _3423 = Shadows.shadowParams[_3354].z - Shadows.shadowParams[_3354].w;
                            _3434 = ((Shadows.shadowParams[_3354].z * Shadows.shadowParams[_3354].w) / _3423) / (_3416 + (Shadows.shadowParams[_3354].w / _3423));
                            break;
                        }
                        _3434 = Shadows.shadowParams[_3354].z + (_3416 * (Shadows.shadowParams[_3354].w - Shadows.shadowParams[_3354].z));
                        break;
                    } while(false);
                    float _3438 = _3434 - (Lights.shadowInfo.y * _3373);
                    int2 _3452 = int2(Shadows.shadowRects[_3354].xy);
                    int2 _3456 = (_3452 + int2(Shadows.shadowRects[_3354].zz)) - int2(1);
                    int2 _3459 = clamp(int2(floor(Shadows.shadowRects[_3354].xy + (float2(fast::clamp((_3391.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3391.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3354].z))), _3452, _3456);
                    int _3463 = int(Lights.lightInfo.z != 0u);
                    int _3464 = -_3463;
                    float _3466;
                    float _3469;
                    _3466 = 0.0;
                    _3469 = 0.0;
                    float _3467;
                    float _3470;
                    for (int _3471 = _3464; _3471 <= _3463; _3466 = _3467, _3469 = _3470, _3471++)
                    {
                        _3467 = _3466;
                        _3470 = _3469;
                        float _3477;
                        float _3479;
                        for (int _3480 = _3464; _3480 <= _3463; _3467 = _3477, _3470 = _3479, _3480++)
                        {
                            float4 _3497 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_3459 + int2(_3480, _3471), _3452, _3456)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _3498 = _3497.x;
                            float _3516;
                            do
                            {
                                if (_3363)
                                {
                                    float _3505 = Shadows.shadowParams[_3354].z - Shadows.shadowParams[_3354].w;
                                    _3516 = ((Shadows.shadowParams[_3354].z * Shadows.shadowParams[_3354].w) / _3505) / (_3498 + (Shadows.shadowParams[_3354].w / _3505));
                                    break;
                                }
                                _3516 = Shadows.shadowParams[_3354].z + (_3498 * (Shadows.shadowParams[_3354].w - Shadows.shadowParams[_3354].z));
                                break;
                            } while(false);
                            _3479 = _3470 + float(_3516 >= _3438);
                            _3477 = _3467 + 1.0;
                        }
                    }
                    float _3523;
                    if (_3414)
                    {
                        _3523 = _3469 / _3466;
                    }
                    else
                    {
                        _3523 = 1.0;
                    }
                    _3524 = _3523;
                }
                else
                {
                    _3524 = 1.0;
                }
                float _3772;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _3535;
                    if (dot(_392, _3216) < 0.0)
                    {
                        _3535 = -_392;
                    }
                    else
                    {
                        _3535 = _392;
                    }
                    uint _3601;
                    bool _3602;
                    if (_3288)
                    {
                        float _3576 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _3578;
                        bool _3581;
                        _3578 = _3283;
                        _3581 = false;
                        bool _3582;
                        uint _3579;
                        for (uint _3583 = 0u; _3583 < _3286; _3578 = _3579, _3581 = _3582, _3583++)
                        {
                            bool _3588 = !_3581;
                            bool _3595;
                            if (_3588)
                            {
                                _3595 = _3576 <= Shadows.shadowRects[_3283 + _3583].w;
                            }
                            else
                            {
                                _3595 = false;
                            }
                            if (_3595)
                            {
                                _3579 = _3283 + _3583;
                            }
                            else
                            {
                                _3579 = _3578;
                            }
                            _3582 = _3588 ? _3595 : true;
                        }
                        _3601 = _3578;
                        _3602 = _3287 ? _3581 : false;
                    }
                    else
                    {
                        uint _3571;
                        if (_3229 == 1u)
                        {
                            float3 _3542 = in.in_var_WORLD_POSITION - Lights.lights[_3200].xyz;
                            float3 _3543 = abs(_3542);
                            float _3553 = _3543.x;
                            float _3554 = _3543.y;
                            bool _3560;
                            if (_3553 >= _3554)
                            {
                                _3560 = _3553 >= _3543.z;
                            }
                            else
                            {
                                _3560 = false;
                            }
                            uint _3567;
                            if (_3560)
                            {
                                _3567 = (_3542.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _3567 = (_3554 >= _3543.z) ? ((_3542.y >= 0.0) ? 2u : 3u) : ((_3542.z >= 0.0) ? 4u : 5u);
                            }
                            _3571 = _3283 + min(_3567, (_3286 - 1u));
                        }
                        else
                        {
                            _3571 = _3283;
                        }
                        _3601 = _3571;
                        _3602 = _3287;
                    }
                    float _3771;
                    if (_3602)
                    {
                        bool _3610 = Shadows.shadowParams[_3601].y > 0.5;
                        float _3620;
                        if (_3610)
                        {
                            _3620 = Shadows.shadowParams[_3601].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_3200].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _3620 = Shadows.shadowParams[_3601].x;
                        }
                        float4 _3632 = Shadows.shadowMatrices[_3601] * float4(in.in_var_WORLD_POSITION + (_3535 * (Lights.shadowInfo.x * _3620)), 1.0);
                        float _3634 = _3632.w;
                        float3 _3638 = _3632.xyz / float3(precise::max(abs(_3634), 9.9999996826552253889678874634872e-21));
                        bool _3644;
                        if (_3634 > 0.0)
                        {
                            _3644 = _3638.z >= 0.0;
                        }
                        else
                        {
                            _3644 = false;
                        }
                        bool _3649;
                        if (_3644)
                        {
                            _3649 = _3638.z <= 1.0;
                        }
                        else
                        {
                            _3649 = false;
                        }
                        bool _3655;
                        if (_3649)
                        {
                            _3655 = abs(_3638.x) <= 1.0;
                        }
                        else
                        {
                            _3655 = false;
                        }
                        bool _3661;
                        if (_3655)
                        {
                            _3661 = abs(_3638.y) <= 1.0;
                        }
                        else
                        {
                            _3661 = false;
                        }
                        float _3663 = fast::clamp(_3638.z, 0.0, 1.0);
                        float _3681;
                        do
                        {
                            if (_3610)
                            {
                                float _3670 = Shadows.shadowParams[_3601].z - Shadows.shadowParams[_3601].w;
                                _3681 = ((Shadows.shadowParams[_3601].z * Shadows.shadowParams[_3601].w) / _3670) / (_3663 + (Shadows.shadowParams[_3601].w / _3670));
                                break;
                            }
                            _3681 = Shadows.shadowParams[_3601].z + (_3663 * (Shadows.shadowParams[_3601].w - Shadows.shadowParams[_3601].z));
                            break;
                        } while(false);
                        float _3685 = _3681 - (Lights.shadowInfo.y * _3620);
                        int2 _3699 = int2(Shadows.shadowRects[_3601].xy);
                        int2 _3703 = (_3699 + int2(Shadows.shadowRects[_3601].zz)) - int2(1);
                        int2 _3706 = clamp(int2(floor(Shadows.shadowRects[_3601].xy + (float2(fast::clamp((_3638.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3638.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3601].z))), _3699, _3703);
                        int _3710 = int(Lights.lightInfo.z != 0u);
                        int _3711 = -_3710;
                        float _3713;
                        float _3716;
                        _3713 = 0.0;
                        _3716 = 0.0;
                        float _3714;
                        float _3717;
                        for (int _3718 = _3711; _3718 <= _3710; _3713 = _3714, _3716 = _3717, _3718++)
                        {
                            _3714 = _3713;
                            _3717 = _3716;
                            float _3724;
                            float _3726;
                            for (int _3727 = _3711; _3727 <= _3710; _3714 = _3724, _3717 = _3726, _3727++)
                            {
                                float4 _3744 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_3706 + int2(_3727, _3718), _3699, _3703)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _3745 = _3744.x;
                                float _3763;
                                do
                                {
                                    if (_3610)
                                    {
                                        float _3752 = Shadows.shadowParams[_3601].z - Shadows.shadowParams[_3601].w;
                                        _3763 = ((Shadows.shadowParams[_3601].z * Shadows.shadowParams[_3601].w) / _3752) / (_3745 + (Shadows.shadowParams[_3601].w / _3752));
                                        break;
                                    }
                                    _3763 = Shadows.shadowParams[_3601].z + (_3745 * (Shadows.shadowParams[_3601].w - Shadows.shadowParams[_3601].z));
                                    break;
                                } while(false);
                                _3726 = _3717 + float(_3763 >= _3685);
                                _3724 = _3714 + 1.0;
                            }
                        }
                        float _3770;
                        if (_3661)
                        {
                            _3770 = _3716 / _3713;
                        }
                        else
                        {
                            _3770 = 1.0;
                        }
                        _3771 = _3770;
                    }
                    else
                    {
                        _3771 = 1.0;
                    }
                    _3772 = _3771;
                }
                else
                {
                    _3772 = _3524;
                }
                float3 _3773 = _3279 * _3772;
                float3 _3774 = _3279 * _3524;
                float3 _3777 = (_3774 * _3220) * (_354.xyz * float3(0.3183098733425140380859375));
                float3 _3805;
                if (_1946)
                {
                    float3 _3785 = (_3773 * fast::clamp(dot(-_442, _3216), 0.0, 1.0)) * (_2002 * float3(0.3183098733425140380859375));
                    float3 _3802;
                    if (_1923)
                    {
                        float3 _3801;
                        do
                        {
                            if (_1944 == 0.0)
                            {
                                _3801 = _3785;
                                break;
                            }
                            if (_2003 == 0.0)
                            {
                                _3801 = _3785;
                                break;
                            }
                            _3801 = powr(_1943, float3(precise::min(_2003 / _1944, 3.0000000054977557577780399428115e+38))) * _3785;
                            break;
                        } while(false);
                        _3802 = _3801;
                    }
                    else
                    {
                        _3802 = _3785;
                    }
                    _3805 = mix(_3777, _3802, float3(_2001));
                }
                else
                {
                    _3805 = _3777;
                }
                float3 _3972;
                float3 _3973;
                float3 _3974;
                if (_1898)
                {
                    float3 _3811 = fast::normalize(_442);
                    float3 _3813 = refract(-_359, _3811, 1.0 / _1776);
                    float _3815 = dot(_3813, _3813);
                    bool _3820;
                    if (_3815 > 0.0)
                    {
                        _3820 = _3815 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _3820 = false;
                    }
                    float3 _3824;
                    if (_3820)
                    {
                        _3824 = fast::normalize(_3813);
                    }
                    else
                    {
                        _3824 = -_3811;
                    }
                    float3 _3842 = (_3824 * _1942) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _3843 = _3215 - _3842;
                    float3 _3844 = fast::normalize(_3843);
                    float _3849 = precise::max(_2099 * fast::clamp((_1776 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _3850 = fast::normalize(_359);
                    float3 _3851 = fast::normalize(_3844);
                    float3 _3857 = fast::normalize(_3851 + ((_3811 * 2.0) * dot(-_3851, _3811)));
                    float3 _3859 = fast::normalize(_3857 + _3850);
                    float _3861 = fast::clamp(dot(_3811, _3859), 0.0, 1.0);
                    float _3862 = _3849 * _3849;
                    float _3866 = ((_3861 * _3861) * (_3862 - 1.0)) + 1.0;
                    float _3878 = fast::clamp(dot(_3811, _3857), 0.0, 1.0);
                    float _3880 = fast::clamp(dot(_3811, _3850), 0.0, 1.0);
                    float _3899;
                    do
                    {
                        float _3884 = 1.0 - _3862;
                        float _3894 = (_3878 * sqrt(((_3880 * _3880) * _3884) + _3862)) + (_3880 * sqrt(((_3878 * _3878) * _3884) + _3862));
                        if (_3894 > 0.0)
                        {
                            _3899 = 0.5 / _3894;
                            break;
                        }
                        _3899 = 0.0;
                        break;
                    } while(false);
                    float3 _3904 = _3773 * ((((float3(1.0) - (_1894 + (_2962 * powr(fast::clamp(1.0 - fast::clamp(dot(_3850, _3859), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _354.xyz) * (_3862 / ((3.1415927410125732421875 * _3866) * _3866))) * _3899);
                    float3 _3922;
                    if (_1923)
                    {
                        float _3907 = length(_3842);
                        float3 _3921;
                        do
                        {
                            if (_1944 == 0.0)
                            {
                                _3921 = _3904;
                                break;
                            }
                            if (_3907 == 0.0)
                            {
                                _3921 = _3904;
                                break;
                            }
                            _3921 = powr(_1943, float3(precise::min(_3907 / _1944, 3.0000000054977557577780399428115e+38))) * _3904;
                            break;
                        } while(false);
                        _3922 = _3921;
                    }
                    else
                    {
                        _3922 = _3904;
                    }
                    float _3944;
                    if (_3230)
                    {
                        float _3928 = length(_3843);
                        float _3943;
                        do
                        {
                            if (Lights.lights[_3197].w <= 0.0)
                            {
                                _3943 = 1.0 / powr(_3928, 2.0);
                                break;
                            }
                            _3943 = precise::max(precise::min(1.0 - powr(_3928 / Lights.lights[_3197].w, 4.0), 1.0), 0.0) / powr(_3928, 2.0);
                            break;
                        } while(false);
                        _3944 = _3943;
                    }
                    else
                    {
                        _3944 = 1.0;
                    }
                    float _3967;
                    if (_3251)
                    {
                        float _3966;
                        do
                        {
                            float _3955 = dot(fast::normalize(Lights.lights[_3197].xyz), fast::normalize(-_3843));
                            if (_3955 > Lights.lights[_3203].x)
                            {
                                if (_3955 < Lights.lights[_3200].w)
                                {
                                    float _3964 = (_3955 - Lights.lights[_3203].x) / (Lights.lights[_3200].w - Lights.lights[_3203].x);
                                    _3966 = _3964 * _3964;
                                    break;
                                }
                                _3966 = 1.0;
                                break;
                            }
                            _3966 = 0.0;
                            break;
                        } while(false);
                        _3967 = _3966;
                    }
                    else
                    {
                        _3967 = 1.0;
                    }
                    _3972 = mix(_3805, _3922, float3(_1920));
                    _3973 = (Lights.lights[_3223].xyz * ((_3944 * _3967) * Lights.lights[_3223].w)) * _3524;
                    _3974 = _3844;
                }
                else
                {
                    _3972 = _3805;
                    _3973 = _3774;
                    _3974 = _3216;
                }
                float3 _3977 = _1894 * _1896;
                float3 _3979 = _1895 - _3977;
                float _3982 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_359, _3218), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _3989 = Lights.lightInfo.y != 0u;
                float3 _4068;
                if (_3989)
                {
                    float3 _4067;
                    if (_2036)
                    {
                        float _4028 = precise::max(_2099, 0.00202500005252659320831298828125);
                        float _4030 = mix(_4028, 1.0, _2080 * _2080);
                        float _4031 = precise::min(_4028, 1.0);
                        float _4033 = fast::clamp(dot(_442, _3974), 0.0, 1.0);
                        float _4054 = _4030 * _4031;
                        float3 _4058 = float3(_4031 * dot(_2078, _3218), _4030 * dot(_2079, _3218), _4054 * fast::clamp(_3221, 0.001000000047497451305389404296875, 1.0));
                        float _4060 = _4054 / dot(_4058, _4058);
                        _4067 = (_3973 * _3220) * float3(fast::clamp(0.5 / ((_4033 * length(float3(_4030 * dot(_2078, _359), _4031 * dot(_2079, _359), _2100))) + (_2100 * length(float3(_4030 * dot(_2078, _3974), _4031 * dot(_2079, _3974), _4033)))), 0.0, 1.0) * (((_4054 * _4060) * _4060) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _3999;
                        float _3996 = precise::max(_2099, 0.00202500005252659320831298828125);
                        float _4016;
                        do
                        {
                            _3999 = _3996 * _3996;
                            float _4001 = 1.0 - _3999;
                            float _4011 = (_3220 * sqrt(((_2101 * _2101) * _4001) + _3999)) + (_2101 * sqrt(((_3220 * _3220) * _4001) + _3999));
                            if (_4011 > 0.0)
                            {
                                _4016 = 0.5 / _4011;
                                break;
                            }
                            _4016 = 0.0;
                            break;
                        } while(false);
                        float _4020 = ((_3222 * _3222) * (_3999 - 1.0)) + 1.0;
                        _4067 = (_3973 * _3220) * float3(_4016 * (_3999 / ((3.1415927410125732421875 * _4020) * _4020)));
                    }
                    _4068 = _4067;
                }
                else
                {
                    _4068 = float3(0.0);
                }
                float3 _4069 = (_354.xyz + (_2936 * _3982)) * _4068;
                float3 _4070 = mix(_3972, _4068, _3977 + (_3979 * _3982));
                float3 _4086;
                float3 _4087;
                if (_2005)
                {
                    float3 _4074 = float3(_2377);
                    _4086 = mix(_4070, (_3972 * (1.0 - precise::max(_2376.x, precise::max(_2376.y, _2376.z)))) + (_2376 * _4068), _4074);
                    _4087 = mix(_4069, _4068 * _2375, _4074);
                }
                else
                {
                    _4086 = _4070;
                    _4087 = _4069;
                }
                float3 _4207;
                float3 _4208;
                if (_3035)
                {
                    float3 _4091 = fast::normalize(_3216 + _3186);
                    float _4092 = dot(_442, _3186);
                    float _4093 = fast::clamp(_4092, 0.0, 1.0);
                    float _4094 = dot(_442, _4091);
                    float _4095 = fast::clamp(_4094, 0.0, 1.0);
                    float _4101 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_3186, _4091), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _4184;
                    if (_3989)
                    {
                        float3 _4183;
                        if (_2036)
                        {
                            float _4144 = precise::max(_2099, 0.00202500005252659320831298828125);
                            float _4146 = mix(_4144, 1.0, _2080 * _2080);
                            float _4147 = precise::min(_4144, 1.0);
                            float _4149 = fast::clamp(dot(_442, _3974), 0.0, 1.0);
                            float _4170 = _4146 * _4147;
                            float3 _4174 = float3(_4147 * dot(_2078, _4091), _4146 * dot(_2079, _4091), _4170 * fast::clamp(_4094, 0.001000000047497451305389404296875, 1.0));
                            float _4176 = _4170 / dot(_4174, _4174);
                            _4183 = (_3973 * _3220) * float3(fast::clamp(0.5 / ((_4149 * length(float3(_4146 * dot(_2078, _3186), _4147 * dot(_2079, _3186), _4092))) + (_4092 * length(float3(_4146 * dot(_2078, _3974), _4147 * dot(_2079, _3974), _4149)))), 0.0, 1.0) * (((_4170 * _4176) * _4176) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _4115;
                            float _4112 = precise::max(_2099, 0.00202500005252659320831298828125);
                            float _4132;
                            do
                            {
                                _4115 = _4112 * _4112;
                                float _4117 = 1.0 - _4115;
                                float _4127 = (_3220 * sqrt(((_4093 * _4093) * _4117) + _4115)) + (_4093 * sqrt(((_3220 * _3220) * _4117) + _4115));
                                if (_4127 > 0.0)
                                {
                                    _4132 = 0.5 / _4127;
                                    break;
                                }
                                _4132 = 0.0;
                                break;
                            } while(false);
                            float _4136 = ((_4095 * _4095) * (_4115 - 1.0)) + 1.0;
                            _4183 = (_3973 * _3220) * float3(_4132 * (_4115 / ((3.1415927410125732421875 * _4136) * _4136)));
                        }
                        _4184 = _4183;
                    }
                    else
                    {
                        _4184 = float3(0.0);
                    }
                    float3 _4185 = (_354.xyz + (_2936 * _4101)) * _4184;
                    float3 _4186 = mix(_3972, _4184, _3977 + (_3979 * _4101));
                    float3 _4202;
                    float3 _4203;
                    if (_2005)
                    {
                        float3 _4190 = float3(_2377);
                        _4202 = mix(_4186, (_3972 * (1.0 - precise::max(_2376.x, precise::max(_2376.y, _2376.z)))) + (_2376 * _4184), _4190);
                        _4203 = mix(_4185, _4184 * _2375, _4190);
                    }
                    else
                    {
                        _4202 = _4186;
                        _4203 = _4185;
                    }
                    float3 _4204 = float3(_2096);
                    _4207 = mix(_4087, _4203, _4204);
                    _4208 = mix(_4086, _4202, _4204);
                }
                else
                {
                    _4207 = _4087;
                    _4208 = _4086;
                }
                float3 _4250;
                if (_1806)
                {
                    float _4221;
                    float _4212 = fast::clamp(dot(_1859, _3974), 0.0, 1.0);
                    float _4214 = fast::clamp(dot(_1859, _359), 0.0, 1.0);
                    float _4216 = fast::clamp(dot(_1859, _3218), 0.0, 1.0);
                    float _4218 = precise::max(_1860 * _1860, 0.00202500005252659320831298828125);
                    float _4238;
                    do
                    {
                        _4221 = _4218 * _4218;
                        float _4223 = 1.0 - _4221;
                        float _4233 = (_4212 * sqrt(((_4214 * _4214) * _4223) + _4221)) + (_4214 * sqrt(((_4212 * _4212) * _4223) + _4221));
                        if (_4233 > 0.0)
                        {
                            _4238 = 0.5 / _4233;
                            break;
                        }
                        _4238 = 0.0;
                        break;
                    } while(false);
                    float _4242 = ((_4216 * _4216) * (_4221 - 1.0)) + 1.0;
                    _4250 = _3973 * (float3(_4238 * (_4221 / ((3.1415927410125732421875 * _4242) * _4242))) * _4212);
                }
                else
                {
                    _4250 = float3(0.0);
                }
                float _4389;
                float3 _4390;
                if (_1779)
                {
                    float _4253 = precise::max(_1803, 9.9999999747524270787835121154785e-07);
                    float _4254 = _4253 * _4253;
                    float _4308;
                    do
                    {
                        if (abs(_2101) < 0.5)
                        {
                            float _4269 = 1.0 - _4254;
                            float _4270 = _4269 * _4269;
                            _4308 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4270) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4270) * powr(_2101, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4270))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4270) * _2101)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4270));
                            break;
                        }
                        float _4284 = 1.0 - _4254;
                        float _4285 = _4284 * _4284;
                        float _4286 = mix(21.5473003387451171875, 25.3244991302490234375, _4285);
                        float _4287 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4285);
                        float _4288 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4285);
                        float _4289 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4285);
                        float _4290 = mix(-4.320539951324462890625, -4.859670162200927734375, _4285);
                        _4308 = exp((2.0 * (((_4286 / (1.0 + (_4287 * powr(0.5, _4288)))) + (_4289 * 0.5)) + _4290)) - (((_4286 / (1.0 + (_4287 * powr(_2924, _4288)))) + (_4289 * _2924)) + _4290));
                        break;
                    } while(false);
                    float _4356;
                    do
                    {
                        if (abs(_3220) < 0.5)
                        {
                            float _4316 = 1.0 - _4254;
                            float _4317 = _4316 * _4316;
                            _4356 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4317) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4317) * powr(_3220, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4317))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4317) * _3220)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4317));
                            break;
                        }
                        float _4331 = 1.0 - _4254;
                        float _4332 = _4331 * _4331;
                        float _4333 = mix(21.5473003387451171875, 25.3244991302490234375, _4332);
                        float _4334 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4332);
                        float _4335 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4332);
                        float _4336 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4332);
                        float _4337 = mix(-4.320539951324462890625, -4.859670162200927734375, _4332);
                        float _4346 = 1.0 - _3220;
                        _4356 = exp((2.0 * (((_4333 / (1.0 + (_4334 * powr(0.5, _4335)))) + (_4336 * 0.5)) + _4337)) - (((_4333 / (1.0 + (_4334 * powr(_4346, _4335)))) + (_4336 * _4346)) + _4337));
                        break;
                    } while(false);
                    float _4371 = precise::max(precise::max(_1804.x, _1804.y), _1804.z);
                    _4389 = precise::min(1.0 - (_4371 * sheenELutTexture.sample(brdfLutSampler, float2(_2101, _1803), level(0.0)).x), 1.0 - (_4371 * sheenELutTexture.sample(brdfLutSampler, float2(_3220, _1803), level(0.0)).x));
                    _4390 = _3973 * (((_1804 * (((2.0 + (1.0 / _4254)) * powr(1.0 - (_3222 * _3222), 0.5 / _4254)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _4308) + _4356) * ((4.0 * _2101) * _3220)), 0.0, 1.0)) * _3220);
                }
                else
                {
                    _4389 = 1.0;
                    _4390 = float3(0.0);
                }
                _3190 = _3189 + mix(_4390 + (mix(_4208, _4207, _3167) * _4389), _4250, _3171);
            }
            _4396 = _3178 + _3189;
        }
        else
        {
            _4396 = _3178;
        }
        float2 _4403 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _4418 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _4403) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _4403) + Material.uvTransform[9u].z));
        float3 _4426 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _4418.xyz;
        float3 _4435;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _4435 = _4426 + _354.xyz;
        }
        else
        {
            _4435 = (_4426 * (float3(1.0) - _3171)) + _4396;
        }
        float4 _4446;
        if (Material.materialFlags.x == 1u)
        {
            if (_354.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _4445;
            _4445.w = 1.0;
            _4446 = _4445;
        }
        else
        {
            _4446 = _354;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _4533 = float4(_4435, _4446.w);
            break;
        }
        float3 _4463 = _4435 * Frame.iblParams.x;
        float3 _4522;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _4521;
            do
            {
                float _4489 = precise::min(_4463.x, precise::min(_4463.y, _4463.z));
                float _4497;
                if (_4489 < 0.07999999821186065673828125)
                {
                    _4497 = _4489 - ((6.25 * _4489) * _4489);
                }
                else
                {
                    _4497 = 0.039999999105930328369140625;
                }
                float3 _4499 = _4463 - float3(_4497);
                float _4504 = precise::max(_4499.x, precise::max(_4499.y, _4499.z));
                if (_4504 < 0.7599999904632568359375)
                {
                    _4521 = _4499;
                    break;
                }
                float _4510 = 1.0 - (0.0576000027358531951904296875 / (_4504 + (-0.519999980926513671875)));
                _4521 = mix(_4499 * (_4510 / _4504), float3(1.0) * _4510, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_4504 - _4510)) + 1.0))));
                break;
            } while(false);
            _4522 = _4521;
        }
        else
        {
            float3 _4482;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _4471 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _4463;
                _4482 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_4471 * (_4471 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_4471 * ((_4471 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _4482 = _4463;
            }
            _4522 = _4482;
        }
        float3 _4527;
        if (Frame.frameFlags.x != 0u)
        {
            _4527 = powr(_4522, float3(0.454545438289642333984375));
        }
        else
        {
            _4527 = _4522;
        }
        _4533 = float4(_4527, _4446.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _4533;
    return out;
}

