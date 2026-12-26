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

constant float4 _323 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], const device type_StructuredBuffer_v4float& clusterLights [[buffer(3)]], const device type_StructuredBuffer_v2uint& clusterCells [[buffer(4)]], const device type_StructuredBuffer_uint& clusterIndices [[buffer(5)]], constant type_Material& Material [[buffer(6)]], constant type_MaterialExt& MaterialExt [[buffer(7)]], constant type_Object& Object [[buffer(8)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> transmissionFramebufferTexture [[texture(7)]], texture2d<float> shadowAtlasOpaque [[texture(8)]], texture2d<float> baseColorTexture [[texture(9)]], texture2d<float> metallicRoughnessTexture [[texture(10)]], texture2d<float> normalTexture [[texture(11)]], texture2d<float> occlusionTexture [[texture(12)]], texture2d<float> emissiveTexture [[texture(13)]], texture2d<float> clearcoatTexture [[texture(14)]], texture2d<float> clearcoatRoughnessTexture [[texture(15)]], texture2d<float> clearcoatNormalTexture [[texture(16)]], texture2d<float> sheenColorTexture [[texture(17)]], texture2d<float> sheenRoughnessTexture [[texture(18)]], texture2d<float> specularTexture [[texture(19)]], texture2d<float> specularColorTexture [[texture(20)]], texture2d<float> iridescenceTexture [[texture(21)]], texture2d<float> iridescenceThicknessTexture [[texture(22)]], texture2d<float> anisotropyTexture [[texture(23)]], texture2d<float> transmissionTexture [[texture(24)]], texture2d<float> thicknessTexture [[texture(25)]], texture2d<float> diffuseTransmissionTexture [[texture(26)]], texture2d<float> diffuseTransmissionColorTexture [[texture(27)]], texture2d<float> retroreflectionTexture [[texture(28)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler clearcoatSampler [[sampler(9)]], sampler sheenSampler [[sampler(10)]], sampler specularSampler [[sampler(11)]], sampler iridescenceSampler [[sampler(12)]], sampler anisotropySampler [[sampler(13)]], sampler transmissionSampler [[sampler(14)]], sampler diffuseTransmissionSampler [[sampler(15)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _4622;
    do
    {
        float2 _349 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _364 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _349) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _349) + Material.uvTransform[1u].z));
        float4 _366 = (Material.baseColorFactor * _364) * in.in_var_COLOR0;
        float4 _373;
        if (Material.materialFlags.x == 0u)
        {
            float4 _372 = _366;
            _372.w = 1.0;
            _373 = _372;
        }
        else
        {
            _373 = _366;
        }
        float3 _377 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _378 = fast::normalize(_377);
        float3 _379 = fast::normalize(in.in_var_TANGENT);
        float3 _380 = fast::normalize(in.in_var_BINORMAL);
        float3 _381 = fast::normalize(in.in_var_NORMAL);
        float3 _382 = dfdx(in.in_var_WORLD_POSITION);
        float3 _383 = dfdy(in.in_var_WORLD_POSITION);
        float3 _384 = cross(_382, _383);
        float3 _402;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _401;
            if (dot(_384, _384) > 1.0000000031710768509710513471353e-30)
            {
                float3 _393 = fast::normalize(_384);
                float3 _400;
                if (dot(_393, _377) < 0.0)
                {
                    _400 = -_393;
                }
                else
                {
                    _400 = _393;
                }
                _401 = _400;
            }
            else
            {
                _401 = _381;
            }
            _402 = _401;
        }
        else
        {
            _402 = _381;
        }
        float3 _409;
        float3 _410;
        float3 _411;
        if (!gl_FrontFacing)
        {
            _409 = -_380;
            _410 = -_379;
            _411 = -_402;
        }
        else
        {
            _409 = _380;
            _410 = _379;
            _411 = _402;
        }
        float2 _418 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _433 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _418) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _418) + Material.uvTransform[5u].z));
        bool _442;
        if (Material.materialFlags.z != 0u)
        {
            _442 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _442 = false;
        }
        float3 _461;
        if (_442)
        {
            float3 _451 = fast::normalize(((_433.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _461 = fast::normalize(((_410 * _451.x) + (_409 * _451.y)) + (_411 * _451.z));
        }
        else
        {
            _461 = _411;
        }
        float2 _468 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _483 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _468) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _468) + Material.uvTransform[3u].z));
        float2 _499 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _512 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _499) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _499) + MaterialExt.uvTransformExt[1u].z);
        bool _515 = MaterialExt.extFlags.z == 0u;
        float4 _580;
        if (_515)
        {
            _580 = clearcoatTexture.sample(clearcoatSampler, _512);
        }
        else
        {
            uint _519 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _527;
            if (_519 == 0u)
            {
                _527 = clearcoatTexture.sample(clearcoatSampler, _512);
            }
            else
            {
                _527 = float4(0.0);
            }
            float4 _535;
            if (_519 == 1u)
            {
                _535 = clearcoatTexture.sample(sheenSampler, _512);
            }
            else
            {
                _535 = _527;
            }
            float4 _543;
            if (_519 == 2u)
            {
                _543 = clearcoatTexture.sample(specularSampler, _512);
            }
            else
            {
                _543 = _535;
            }
            float4 _551;
            if (_519 == 3u)
            {
                _551 = clearcoatTexture.sample(iridescenceSampler, _512);
            }
            else
            {
                _551 = _543;
            }
            float4 _559;
            if (_519 == 4u)
            {
                _559 = clearcoatTexture.sample(anisotropySampler, _512);
            }
            else
            {
                _559 = _551;
            }
            float4 _567;
            if (_519 == 5u)
            {
                _567 = clearcoatTexture.sample(transmissionSampler, _512);
            }
            else
            {
                _567 = _559;
            }
            float4 _575;
            if (_519 == 6u)
            {
                _575 = clearcoatTexture.sample(diffuseTransmissionSampler, _512);
            }
            else
            {
                _575 = _567;
            }
            _580 = _575;
        }
        float2 _586 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _599 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _586) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _586) + MaterialExt.uvTransformExt[3u].z);
        float4 _664;
        if (_515)
        {
            _664 = clearcoatRoughnessTexture.sample(clearcoatSampler, _599);
        }
        else
        {
            uint _603 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _611;
            if (_603 == 0u)
            {
                _611 = clearcoatRoughnessTexture.sample(clearcoatSampler, _599);
            }
            else
            {
                _611 = float4(0.0);
            }
            float4 _619;
            if (_603 == 1u)
            {
                _619 = clearcoatRoughnessTexture.sample(sheenSampler, _599);
            }
            else
            {
                _619 = _611;
            }
            float4 _627;
            if (_603 == 2u)
            {
                _627 = clearcoatRoughnessTexture.sample(specularSampler, _599);
            }
            else
            {
                _627 = _619;
            }
            float4 _635;
            if (_603 == 3u)
            {
                _635 = clearcoatRoughnessTexture.sample(iridescenceSampler, _599);
            }
            else
            {
                _635 = _627;
            }
            float4 _643;
            if (_603 == 4u)
            {
                _643 = clearcoatRoughnessTexture.sample(anisotropySampler, _599);
            }
            else
            {
                _643 = _635;
            }
            float4 _651;
            if (_603 == 5u)
            {
                _651 = clearcoatRoughnessTexture.sample(transmissionSampler, _599);
            }
            else
            {
                _651 = _643;
            }
            float4 _659;
            if (_603 == 6u)
            {
                _659 = clearcoatRoughnessTexture.sample(diffuseTransmissionSampler, _599);
            }
            else
            {
                _659 = _651;
            }
            _664 = _659;
        }
        float2 _670 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _683 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _670) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _670) + MaterialExt.uvTransformExt[5u].z);
        float4 _748;
        if (_515)
        {
            _748 = clearcoatNormalTexture.sample(clearcoatSampler, _683);
        }
        else
        {
            uint _687 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _695;
            if (_687 == 0u)
            {
                _695 = clearcoatNormalTexture.sample(clearcoatSampler, _683);
            }
            else
            {
                _695 = float4(0.0);
            }
            float4 _703;
            if (_687 == 1u)
            {
                _703 = clearcoatNormalTexture.sample(sheenSampler, _683);
            }
            else
            {
                _703 = _695;
            }
            float4 _711;
            if (_687 == 2u)
            {
                _711 = clearcoatNormalTexture.sample(specularSampler, _683);
            }
            else
            {
                _711 = _703;
            }
            float4 _719;
            if (_687 == 3u)
            {
                _719 = clearcoatNormalTexture.sample(iridescenceSampler, _683);
            }
            else
            {
                _719 = _711;
            }
            float4 _727;
            if (_687 == 4u)
            {
                _727 = clearcoatNormalTexture.sample(anisotropySampler, _683);
            }
            else
            {
                _727 = _719;
            }
            float4 _735;
            if (_687 == 5u)
            {
                _735 = clearcoatNormalTexture.sample(transmissionSampler, _683);
            }
            else
            {
                _735 = _727;
            }
            float4 _743;
            if (_687 == 6u)
            {
                _743 = clearcoatNormalTexture.sample(diffuseTransmissionSampler, _683);
            }
            else
            {
                _743 = _735;
            }
            _748 = _743;
        }
        float2 _754 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _767 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _754) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _754) + MaterialExt.uvTransformExt[7u].z);
        float4 _832;
        if (_515)
        {
            _832 = sheenColorTexture.sample(sheenSampler, _767);
        }
        else
        {
            uint _771 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _779;
            if (_771 == 0u)
            {
                _779 = sheenColorTexture.sample(clearcoatSampler, _767);
            }
            else
            {
                _779 = float4(0.0);
            }
            float4 _787;
            if (_771 == 1u)
            {
                _787 = sheenColorTexture.sample(sheenSampler, _767);
            }
            else
            {
                _787 = _779;
            }
            float4 _795;
            if (_771 == 2u)
            {
                _795 = sheenColorTexture.sample(specularSampler, _767);
            }
            else
            {
                _795 = _787;
            }
            float4 _803;
            if (_771 == 3u)
            {
                _803 = sheenColorTexture.sample(iridescenceSampler, _767);
            }
            else
            {
                _803 = _795;
            }
            float4 _811;
            if (_771 == 4u)
            {
                _811 = sheenColorTexture.sample(anisotropySampler, _767);
            }
            else
            {
                _811 = _803;
            }
            float4 _819;
            if (_771 == 5u)
            {
                _819 = sheenColorTexture.sample(transmissionSampler, _767);
            }
            else
            {
                _819 = _811;
            }
            float4 _827;
            if (_771 == 6u)
            {
                _827 = sheenColorTexture.sample(diffuseTransmissionSampler, _767);
            }
            else
            {
                _827 = _819;
            }
            _832 = _827;
        }
        float2 _838 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _851 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _838) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _838) + MaterialExt.uvTransformExt[9u].z);
        float4 _916;
        if (_515)
        {
            _916 = sheenRoughnessTexture.sample(sheenSampler, _851);
        }
        else
        {
            uint _855 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _863;
            if (_855 == 0u)
            {
                _863 = sheenRoughnessTexture.sample(clearcoatSampler, _851);
            }
            else
            {
                _863 = float4(0.0);
            }
            float4 _871;
            if (_855 == 1u)
            {
                _871 = sheenRoughnessTexture.sample(sheenSampler, _851);
            }
            else
            {
                _871 = _863;
            }
            float4 _879;
            if (_855 == 2u)
            {
                _879 = sheenRoughnessTexture.sample(specularSampler, _851);
            }
            else
            {
                _879 = _871;
            }
            float4 _887;
            if (_855 == 3u)
            {
                _887 = sheenRoughnessTexture.sample(iridescenceSampler, _851);
            }
            else
            {
                _887 = _879;
            }
            float4 _895;
            if (_855 == 4u)
            {
                _895 = sheenRoughnessTexture.sample(anisotropySampler, _851);
            }
            else
            {
                _895 = _887;
            }
            float4 _903;
            if (_855 == 5u)
            {
                _903 = sheenRoughnessTexture.sample(transmissionSampler, _851);
            }
            else
            {
                _903 = _895;
            }
            float4 _911;
            if (_855 == 6u)
            {
                _911 = sheenRoughnessTexture.sample(diffuseTransmissionSampler, _851);
            }
            else
            {
                _911 = _903;
            }
            _916 = _911;
        }
        float2 _922 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _935 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _922) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _922) + MaterialExt.uvTransformExt[11u].z);
        float4 _1000;
        if (_515)
        {
            _1000 = specularTexture.sample(specularSampler, _935);
        }
        else
        {
            uint _939 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _947;
            if (_939 == 0u)
            {
                _947 = specularTexture.sample(clearcoatSampler, _935);
            }
            else
            {
                _947 = float4(0.0);
            }
            float4 _955;
            if (_939 == 1u)
            {
                _955 = specularTexture.sample(sheenSampler, _935);
            }
            else
            {
                _955 = _947;
            }
            float4 _963;
            if (_939 == 2u)
            {
                _963 = specularTexture.sample(specularSampler, _935);
            }
            else
            {
                _963 = _955;
            }
            float4 _971;
            if (_939 == 3u)
            {
                _971 = specularTexture.sample(iridescenceSampler, _935);
            }
            else
            {
                _971 = _963;
            }
            float4 _979;
            if (_939 == 4u)
            {
                _979 = specularTexture.sample(anisotropySampler, _935);
            }
            else
            {
                _979 = _971;
            }
            float4 _987;
            if (_939 == 5u)
            {
                _987 = specularTexture.sample(transmissionSampler, _935);
            }
            else
            {
                _987 = _979;
            }
            float4 _995;
            if (_939 == 6u)
            {
                _995 = specularTexture.sample(diffuseTransmissionSampler, _935);
            }
            else
            {
                _995 = _987;
            }
            _1000 = _995;
        }
        float2 _1006 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _1019 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _1006) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _1006) + MaterialExt.uvTransformExt[13u].z);
        float4 _1084;
        if (_515)
        {
            _1084 = specularColorTexture.sample(specularSampler, _1019);
        }
        else
        {
            uint _1023 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _1031;
            if (_1023 == 0u)
            {
                _1031 = specularColorTexture.sample(clearcoatSampler, _1019);
            }
            else
            {
                _1031 = float4(0.0);
            }
            float4 _1039;
            if (_1023 == 1u)
            {
                _1039 = specularColorTexture.sample(sheenSampler, _1019);
            }
            else
            {
                _1039 = _1031;
            }
            float4 _1047;
            if (_1023 == 2u)
            {
                _1047 = specularColorTexture.sample(specularSampler, _1019);
            }
            else
            {
                _1047 = _1039;
            }
            float4 _1055;
            if (_1023 == 3u)
            {
                _1055 = specularColorTexture.sample(iridescenceSampler, _1019);
            }
            else
            {
                _1055 = _1047;
            }
            float4 _1063;
            if (_1023 == 4u)
            {
                _1063 = specularColorTexture.sample(anisotropySampler, _1019);
            }
            else
            {
                _1063 = _1055;
            }
            float4 _1071;
            if (_1023 == 5u)
            {
                _1071 = specularColorTexture.sample(transmissionSampler, _1019);
            }
            else
            {
                _1071 = _1063;
            }
            float4 _1079;
            if (_1023 == 6u)
            {
                _1079 = specularColorTexture.sample(diffuseTransmissionSampler, _1019);
            }
            else
            {
                _1079 = _1071;
            }
            _1084 = _1079;
        }
        float2 _1090 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _1103 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _1090) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _1090) + MaterialExt.uvTransformExt[15u].z);
        float4 _1168;
        if (_515)
        {
            _1168 = iridescenceTexture.sample(iridescenceSampler, _1103);
        }
        else
        {
            uint _1107 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _1115;
            if (_1107 == 0u)
            {
                _1115 = iridescenceTexture.sample(clearcoatSampler, _1103);
            }
            else
            {
                _1115 = float4(0.0);
            }
            float4 _1123;
            if (_1107 == 1u)
            {
                _1123 = iridescenceTexture.sample(sheenSampler, _1103);
            }
            else
            {
                _1123 = _1115;
            }
            float4 _1131;
            if (_1107 == 2u)
            {
                _1131 = iridescenceTexture.sample(specularSampler, _1103);
            }
            else
            {
                _1131 = _1123;
            }
            float4 _1139;
            if (_1107 == 3u)
            {
                _1139 = iridescenceTexture.sample(iridescenceSampler, _1103);
            }
            else
            {
                _1139 = _1131;
            }
            float4 _1147;
            if (_1107 == 4u)
            {
                _1147 = iridescenceTexture.sample(anisotropySampler, _1103);
            }
            else
            {
                _1147 = _1139;
            }
            float4 _1155;
            if (_1107 == 5u)
            {
                _1155 = iridescenceTexture.sample(transmissionSampler, _1103);
            }
            else
            {
                _1155 = _1147;
            }
            float4 _1163;
            if (_1107 == 6u)
            {
                _1163 = iridescenceTexture.sample(diffuseTransmissionSampler, _1103);
            }
            else
            {
                _1163 = _1155;
            }
            _1168 = _1163;
        }
        float2 _1174 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1187 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _1174) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _1174) + MaterialExt.uvTransformExt[17u].z);
        float4 _1252;
        if (_515)
        {
            _1252 = iridescenceThicknessTexture.sample(iridescenceSampler, _1187);
        }
        else
        {
            uint _1191 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1199;
            if (_1191 == 0u)
            {
                _1199 = iridescenceThicknessTexture.sample(clearcoatSampler, _1187);
            }
            else
            {
                _1199 = float4(0.0);
            }
            float4 _1207;
            if (_1191 == 1u)
            {
                _1207 = iridescenceThicknessTexture.sample(sheenSampler, _1187);
            }
            else
            {
                _1207 = _1199;
            }
            float4 _1215;
            if (_1191 == 2u)
            {
                _1215 = iridescenceThicknessTexture.sample(specularSampler, _1187);
            }
            else
            {
                _1215 = _1207;
            }
            float4 _1223;
            if (_1191 == 3u)
            {
                _1223 = iridescenceThicknessTexture.sample(iridescenceSampler, _1187);
            }
            else
            {
                _1223 = _1215;
            }
            float4 _1231;
            if (_1191 == 4u)
            {
                _1231 = iridescenceThicknessTexture.sample(anisotropySampler, _1187);
            }
            else
            {
                _1231 = _1223;
            }
            float4 _1239;
            if (_1191 == 5u)
            {
                _1239 = iridescenceThicknessTexture.sample(transmissionSampler, _1187);
            }
            else
            {
                _1239 = _1231;
            }
            float4 _1247;
            if (_1191 == 6u)
            {
                _1247 = iridescenceThicknessTexture.sample(diffuseTransmissionSampler, _1187);
            }
            else
            {
                _1247 = _1239;
            }
            _1252 = _1247;
        }
        float2 _1258 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1271 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1258) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1258) + MaterialExt.uvTransformExt[19u].z);
        float4 _1336;
        if (_515)
        {
            _1336 = anisotropyTexture.sample(anisotropySampler, _1271);
        }
        else
        {
            uint _1275 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1283;
            if (_1275 == 0u)
            {
                _1283 = anisotropyTexture.sample(clearcoatSampler, _1271);
            }
            else
            {
                _1283 = float4(0.0);
            }
            float4 _1291;
            if (_1275 == 1u)
            {
                _1291 = anisotropyTexture.sample(sheenSampler, _1271);
            }
            else
            {
                _1291 = _1283;
            }
            float4 _1299;
            if (_1275 == 2u)
            {
                _1299 = anisotropyTexture.sample(specularSampler, _1271);
            }
            else
            {
                _1299 = _1291;
            }
            float4 _1307;
            if (_1275 == 3u)
            {
                _1307 = anisotropyTexture.sample(iridescenceSampler, _1271);
            }
            else
            {
                _1307 = _1299;
            }
            float4 _1315;
            if (_1275 == 4u)
            {
                _1315 = anisotropyTexture.sample(anisotropySampler, _1271);
            }
            else
            {
                _1315 = _1307;
            }
            float4 _1323;
            if (_1275 == 5u)
            {
                _1323 = anisotropyTexture.sample(transmissionSampler, _1271);
            }
            else
            {
                _1323 = _1315;
            }
            float4 _1331;
            if (_1275 == 6u)
            {
                _1331 = anisotropyTexture.sample(diffuseTransmissionSampler, _1271);
            }
            else
            {
                _1331 = _1323;
            }
            _1336 = _1331;
        }
        float2 _1342 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1355 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1342) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1342) + MaterialExt.uvTransformExt[29u].z);
        float4 _1420;
        if (_515)
        {
            _1420 = retroreflectionTexture.sample(anisotropySampler, _1355);
        }
        else
        {
            uint _1359 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1367;
            if (_1359 == 0u)
            {
                _1367 = retroreflectionTexture.sample(clearcoatSampler, _1355);
            }
            else
            {
                _1367 = float4(0.0);
            }
            float4 _1375;
            if (_1359 == 1u)
            {
                _1375 = retroreflectionTexture.sample(sheenSampler, _1355);
            }
            else
            {
                _1375 = _1367;
            }
            float4 _1383;
            if (_1359 == 2u)
            {
                _1383 = retroreflectionTexture.sample(specularSampler, _1355);
            }
            else
            {
                _1383 = _1375;
            }
            float4 _1391;
            if (_1359 == 3u)
            {
                _1391 = retroreflectionTexture.sample(iridescenceSampler, _1355);
            }
            else
            {
                _1391 = _1383;
            }
            float4 _1399;
            if (_1359 == 4u)
            {
                _1399 = retroreflectionTexture.sample(anisotropySampler, _1355);
            }
            else
            {
                _1399 = _1391;
            }
            float4 _1407;
            if (_1359 == 5u)
            {
                _1407 = retroreflectionTexture.sample(transmissionSampler, _1355);
            }
            else
            {
                _1407 = _1399;
            }
            float4 _1415;
            if (_1359 == 6u)
            {
                _1415 = retroreflectionTexture.sample(diffuseTransmissionSampler, _1355);
            }
            else
            {
                _1415 = _1407;
            }
            _1420 = _1415;
        }
        float2 _1426 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _1439 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _1426) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _1426) + MaterialExt.uvTransformExt[21u].z);
        float4 _1504;
        if (_515)
        {
            _1504 = transmissionTexture.sample(transmissionSampler, _1439);
        }
        else
        {
            uint _1443 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _1451;
            if (_1443 == 0u)
            {
                _1451 = transmissionTexture.sample(clearcoatSampler, _1439);
            }
            else
            {
                _1451 = float4(0.0);
            }
            float4 _1459;
            if (_1443 == 1u)
            {
                _1459 = transmissionTexture.sample(sheenSampler, _1439);
            }
            else
            {
                _1459 = _1451;
            }
            float4 _1467;
            if (_1443 == 2u)
            {
                _1467 = transmissionTexture.sample(specularSampler, _1439);
            }
            else
            {
                _1467 = _1459;
            }
            float4 _1475;
            if (_1443 == 3u)
            {
                _1475 = transmissionTexture.sample(iridescenceSampler, _1439);
            }
            else
            {
                _1475 = _1467;
            }
            float4 _1483;
            if (_1443 == 4u)
            {
                _1483 = transmissionTexture.sample(anisotropySampler, _1439);
            }
            else
            {
                _1483 = _1475;
            }
            float4 _1491;
            if (_1443 == 5u)
            {
                _1491 = transmissionTexture.sample(transmissionSampler, _1439);
            }
            else
            {
                _1491 = _1483;
            }
            float4 _1499;
            if (_1443 == 6u)
            {
                _1499 = transmissionTexture.sample(diffuseTransmissionSampler, _1439);
            }
            else
            {
                _1499 = _1491;
            }
            _1504 = _1499;
        }
        float2 _1510 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _1523 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _1510) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _1510) + MaterialExt.uvTransformExt[23u].z);
        float4 _1588;
        if (_515)
        {
            _1588 = thicknessTexture.sample(transmissionSampler, _1523);
        }
        else
        {
            uint _1527 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _1535;
            if (_1527 == 0u)
            {
                _1535 = thicknessTexture.sample(clearcoatSampler, _1523);
            }
            else
            {
                _1535 = float4(0.0);
            }
            float4 _1543;
            if (_1527 == 1u)
            {
                _1543 = thicknessTexture.sample(sheenSampler, _1523);
            }
            else
            {
                _1543 = _1535;
            }
            float4 _1551;
            if (_1527 == 2u)
            {
                _1551 = thicknessTexture.sample(specularSampler, _1523);
            }
            else
            {
                _1551 = _1543;
            }
            float4 _1559;
            if (_1527 == 3u)
            {
                _1559 = thicknessTexture.sample(iridescenceSampler, _1523);
            }
            else
            {
                _1559 = _1551;
            }
            float4 _1567;
            if (_1527 == 4u)
            {
                _1567 = thicknessTexture.sample(anisotropySampler, _1523);
            }
            else
            {
                _1567 = _1559;
            }
            float4 _1575;
            if (_1527 == 5u)
            {
                _1575 = thicknessTexture.sample(transmissionSampler, _1523);
            }
            else
            {
                _1575 = _1567;
            }
            float4 _1583;
            if (_1527 == 6u)
            {
                _1583 = thicknessTexture.sample(diffuseTransmissionSampler, _1523);
            }
            else
            {
                _1583 = _1575;
            }
            _1588 = _1583;
        }
        float2 _1594 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _1607 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _1594) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _1594) + MaterialExt.uvTransformExt[25u].z);
        float4 _1672;
        if (_515)
        {
            _1672 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1607);
        }
        else
        {
            uint _1611 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _1619;
            if (_1611 == 0u)
            {
                _1619 = diffuseTransmissionTexture.sample(clearcoatSampler, _1607);
            }
            else
            {
                _1619 = float4(0.0);
            }
            float4 _1627;
            if (_1611 == 1u)
            {
                _1627 = diffuseTransmissionTexture.sample(sheenSampler, _1607);
            }
            else
            {
                _1627 = _1619;
            }
            float4 _1635;
            if (_1611 == 2u)
            {
                _1635 = diffuseTransmissionTexture.sample(specularSampler, _1607);
            }
            else
            {
                _1635 = _1627;
            }
            float4 _1643;
            if (_1611 == 3u)
            {
                _1643 = diffuseTransmissionTexture.sample(iridescenceSampler, _1607);
            }
            else
            {
                _1643 = _1635;
            }
            float4 _1651;
            if (_1611 == 4u)
            {
                _1651 = diffuseTransmissionTexture.sample(anisotropySampler, _1607);
            }
            else
            {
                _1651 = _1643;
            }
            float4 _1659;
            if (_1611 == 5u)
            {
                _1659 = diffuseTransmissionTexture.sample(transmissionSampler, _1607);
            }
            else
            {
                _1659 = _1651;
            }
            float4 _1667;
            if (_1611 == 6u)
            {
                _1667 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1607);
            }
            else
            {
                _1667 = _1659;
            }
            _1672 = _1667;
        }
        float2 _1678 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _1691 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _1678) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _1678) + MaterialExt.uvTransformExt[27u].z);
        float4 _1756;
        if (_515)
        {
            _1756 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1691);
        }
        else
        {
            uint _1695 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _1703;
            if (_1695 == 0u)
            {
                _1703 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _1691);
            }
            else
            {
                _1703 = float4(0.0);
            }
            float4 _1711;
            if (_1695 == 1u)
            {
                _1711 = diffuseTransmissionColorTexture.sample(sheenSampler, _1691);
            }
            else
            {
                _1711 = _1703;
            }
            float4 _1719;
            if (_1695 == 2u)
            {
                _1719 = diffuseTransmissionColorTexture.sample(specularSampler, _1691);
            }
            else
            {
                _1719 = _1711;
            }
            float4 _1727;
            if (_1695 == 3u)
            {
                _1727 = diffuseTransmissionColorTexture.sample(iridescenceSampler, _1691);
            }
            else
            {
                _1727 = _1719;
            }
            float4 _1735;
            if (_1695 == 4u)
            {
                _1735 = diffuseTransmissionColorTexture.sample(anisotropySampler, _1691);
            }
            else
            {
                _1735 = _1727;
            }
            float4 _1743;
            if (_1695 == 5u)
            {
                _1743 = diffuseTransmissionColorTexture.sample(transmissionSampler, _1691);
            }
            else
            {
                _1743 = _1735;
            }
            float4 _1751;
            if (_1695 == 6u)
            {
                _1751 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1691);
            }
            else
            {
                _1751 = _1743;
            }
            _1756 = _1751;
        }
        float2 _1763 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1778 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1763) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1763) + Material.uvTransform[7u].z));
        float _1795;
        float3 _1796;
        if (Material.materialFlags2.x != 0u)
        {
            _1795 = Material.extParams0.y;
            _1796 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1795 = 1.5;
            _1796 = float3(0.039999999105930328369140625);
        }
        bool _1798 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1822;
        float3 _1823;
        if (_1798)
        {
            float3 _1814;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1814 = MaterialExt.sheen.xyz * _832.xyz;
            }
            else
            {
                _1814 = MaterialExt.sheen.xyz;
            }
            float _1821;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1821 = MaterialExt.sheen.w * _916.w;
            }
            else
            {
                _1821 = MaterialExt.sheen.w;
            }
            _1822 = _1821;
            _1823 = _1814;
        }
        else
        {
            _1822 = 0.0;
            _1823 = float3(0.0);
        }
        bool _1825 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1877;
        float3 _1878;
        float _1879;
        if (_1825)
        {
            float _1841;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1841 = MaterialExt.clearcoat.x * _580.x;
            }
            else
            {
                _1841 = MaterialExt.clearcoat.x;
            }
            float _1848;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1848 = MaterialExt.clearcoat.y * _664.y;
            }
            else
            {
                _1848 = MaterialExt.clearcoat.y;
            }
            float3 _1875;
            do
            {
                bool _1856;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1856 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1856 = false;
                }
                if (_1856)
                {
                    float3 _1866 = fast::normalize(((_748.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1875 = ((_410 * _1866.x) + (_409 * _1866.y)) + (_411 * _1866.z);
                    break;
                }
                _1875 = _411;
                break;
            } while(false);
            _1877 = _1841;
            _1878 = _1875;
            _1879 = fast::clamp(_1848, 0.0, 1.0);
        }
        else
        {
            _1877 = 0.0;
            _1878 = _411;
            _1879 = 0.0;
        }
        bool3 _1880 = bool3(_1825);
        float3 _1913;
        float3 _1914;
        float _1915;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1894;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1893 = float4(1.0);
                _1893.w = _1000.w;
                _1894 = _1893;
            }
            else
            {
                _1894 = float4(1.0);
            }
            float4 _1900;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1900 = float4(_1084.x, _1084.y, _1084.z, _1894.w);
            }
            else
            {
                _1900 = _1894;
            }
            float _1911 = MaterialExt.specular.w * _1900.w;
            _1913 = precise::min((_1796 * MaterialExt.specular.xyz) * _1900.xyz, float3(1.0));
            _1914 = float3(_1911);
            _1915 = _1911;
        }
        else
        {
            _1913 = _1796;
            _1914 = float3(1.0);
            _1915 = 1.0;
        }
        bool _1917 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _1939;
        float _1940;
        if (_1917)
        {
            float _1930;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _1930 = MaterialExt.transmission.x * _1504.x;
            }
            else
            {
                _1930 = MaterialExt.transmission.x;
            }
            float _1938;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _1938 = MaterialExt.transmission.y;
            }
            else
            {
                _1938 = 0.0;
            }
            _1939 = _1930;
            _1940 = _1938;
        }
        else
        {
            _1939 = 0.0;
            _1940 = 0.0;
        }
        bool _1942 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _1961;
        float3 _1962;
        float _1963;
        if (_1942)
        {
            float _1960;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _1960 = MaterialExt.transmission.z * _1588.y;
            }
            else
            {
                _1960 = MaterialExt.transmission.z;
            }
            _1961 = _1960;
            _1962 = MaterialExt.attenuation.xyz;
            _1963 = MaterialExt.transmission.w;
        }
        else
        {
            _1961 = 0.0;
            _1962 = float3(0.0);
            _1963 = 0.0;
        }
        bool _1965 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _2020;
        float3 _2021;
        float _2022;
        if (_1965)
        {
            float _1981;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _1981 = MaterialExt.diffuseTransmission.w * _1672.w;
            }
            else
            {
                _1981 = MaterialExt.diffuseTransmission.w;
            }
            float3 _1988;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _1988 = MaterialExt.diffuseTransmission.xyz * _1756.xyz;
            }
            else
            {
                _1988 = MaterialExt.diffuseTransmission.xyz;
            }
            float _2019;
            if (_1942)
            {
                _2019 = (_1961 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _2019 = 1.0;
            }
            _2020 = _1981;
            _2021 = _1988;
            _2022 = _2019;
        }
        else
        {
            _2020 = 0.0;
            _2021 = float3(0.0);
            _2022 = 1.0;
        }
        bool _2024 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _2051;
        float _2052;
        float _2053;
        if (_2024)
        {
            float _2041;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _2041 = MaterialExt.iridescence.x * _1168.x;
            }
            else
            {
                _2041 = MaterialExt.iridescence.x;
            }
            float _2050;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _2050 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1252.y);
            }
            else
            {
                _2050 = MaterialExt.iridescence.w;
            }
            _2051 = _2041;
            _2052 = MaterialExt.iridescence.y;
            _2053 = _2050;
        }
        else
        {
            _2051 = 0.0;
            _2052 = 1.2999999523162841796875;
            _2053 = 0.0;
        }
        bool _2055 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _2097;
        float3 _2098;
        float _2099;
        if (_2055)
        {
            float2 _2068;
            float _2069;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _2068 = (_1336.xy * 2.0) - float2(1.0);
                _2069 = _1336.z;
            }
            else
            {
                _2068 = float2(1.0, 0.0);
                _2069 = 1.0;
            }
            float _2072 = cos(MaterialExt.anisotropy.y);
            float _2073 = sin(MaterialExt.anisotropy.y);
            float3 _2083 = fast::normalize(float3((_2072 * _2068.x) - (_2073 * _2068.y), (_2073 * _2068.x) + (_2072 * _2068.y), 0.0));
            float3 _2091 = ((_410 * _2083.x) + (_409 * _2083.y)) + (_461 * _2083.z);
            _2097 = _2091;
            _2098 = cross(_411, _2091);
            _2099 = fast::clamp(MaterialExt.anisotropy.x * _2069, 0.0, 1.0);
        }
        else
        {
            _2097 = _410;
            _2098 = _409;
            _2099 = 0.0;
        }
        float _2115;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _2114;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _2114 = MaterialExt.retroreflection.x * _1420.x;
            }
            else
            {
                _2114 = MaterialExt.retroreflection.x;
            }
            _2115 = _2114;
        }
        else
        {
            _2115 = 0.0;
        }
        float _2116 = fast::clamp(fast::clamp(Material.pbrParams.y * _483.y, 0.0, 1.0), 0.0, 1.0);
        float _2118 = _2116 * _2116;
        float _2119 = dot(_461, _378);
        float _2120 = fast::clamp(_2119, 0.0, 1.0);
        float3 _2394;
        float3 _2395;
        float _2396;
        if (_2024)
        {
            float _2126;
            float _2132;
            bool _2133;
            float3 _2261;
            do
            {
                _2126 = mix(1.0, _2052, smoothstep(0.0, 0.02999999932944774627685546875, _2053));
                _2132 = 1.0 - ((1.0 / (_2126 * _2126)) * (1.0 - (_2120 * _2120)));
                _2133 = _2132 < 0.0;
                if (_2133)
                {
                    _2261 = float3(1.0);
                    break;
                }
                float _2136 = sqrt(_2132);
                float _2139 = (_2126 - 1.0) / (_2126 + 1.0);
                float _2140 = _2139 * _2139;
                float _2142 = fast::clamp(1.0 - _2120, 0.0, 1.0);
                float _2143 = _2142 * _2142;
                float _2148 = _2140 + ((1.0 - _2140) * ((_2142 * _2143) * _2143));
                float _2149 = 1.0 - _2148;
                bool _2150 = _2126 < 1.0;
                float _2152 = 0.0;
                float _2153 = 3.1415927410125732421875;
                float3 _2156 = sqrt(fast::clamp(_1913, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2159 = (float3(1.0) + _2156) / (float3(1.0) - _2156);
                float3 _2160 = float3(_2126);
                float3 _2163 = (_2159 - _2160) / (_2159 + _2160);
                float3 _2164 = _2163 * _2163;
                float _2166 = fast::clamp(1.0 - _2136, 0.0, 1.0);
                float _2167 = _2166 * _2166;
                float3 _2172 = _2164 + ((float3(1.0) - _2164) * ((_2166 * _2167) * _2167));
                float3 _2176 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2159.x < _2126));
                float3 _2182;
                if (_2159.y < _2126)
                {
                    float3 _2181 = _2176;
                    _2181.y = 3.1415927410125732421875;
                    _2182 = _2181;
                }
                else
                {
                    _2182 = _2176;
                }
                float3 _2188;
                if (_2159.z < _2126)
                {
                    float3 _2187 = _2182;
                    _2187.z = 3.1415927410125732421875;
                    _2188 = _2187;
                }
                else
                {
                    _2188 = _2182;
                }
                float _2191 = ((2.0 * _2126) * _2053) * _2136;
                float3 _2193 = float3(_2150 ? 0.0 : 3.1415927410125732421875) + _2188;
                float3 _2195 = fast::clamp(_2172 * _2148, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2196 = sqrt(_2195);
                float3 _2200 = (_2172 * (_2149 * _2149)) / (float3(1.0) - _2195);
                float3 _2205 = (_2200 - float3(_2149)) * _2196;
                float3 _2206 = _2193 * 1.0;
                float _2212 = _2191 * _2191;
                float3 _2216 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2191 * 6.2831850833333646733080968260765e-09)) + _2206)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2212 * (-3.9478415652677374052086090028268e-17)));
                _2216.x = _2216.x + ((1.6440829142538859741762280464172e-08 * cos((_2191 * 0.014073706232011318206787109375) + _2206.x)) * exp(_2212 * (-1.7876617164347408106550574302673e-07)));
                float3 _2234 = _2193 * 2.0;
                float3 _2243 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2191 * 1.2566370166666729346616193652153e-08)) + _2234)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2212 * (-1.5791366261070949620834436011307e-16)));
                _2243.x = _2243.x + ((1.6440829142538859741762280464172e-08 * cos((_2191 * 0.02814741246402263641357421875) + _2234.x)) * exp(_2212 * (-7.1506468657389632426202297210693e-07)));
                _2261 = precise::max(((float3(_2148) + _2200) + (_2205 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2216 * float3(9358914.0))) * 2.0))) + ((_2205 * _2196) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2243 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _2391;
            do
            {
                if (_2133)
                {
                    _2391 = float3(1.0);
                    break;
                }
                float _2266 = sqrt(_2132);
                float _2269 = (_2126 - 1.0) / (_2126 + 1.0);
                float _2270 = _2269 * _2269;
                float _2272 = fast::clamp(1.0 - _2120, 0.0, 1.0);
                float _2273 = _2272 * _2272;
                float _2278 = _2270 + ((1.0 - _2270) * ((_2272 * _2273) * _2273));
                float _2279 = 1.0 - _2278;
                bool _2280 = _2126 < 1.0;
                float _2282 = 0.0;
                float _2283 = 3.1415927410125732421875;
                float3 _2286 = sqrt(fast::clamp(_373.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2289 = (float3(1.0) + _2286) / (float3(1.0) - _2286);
                float3 _2290 = float3(_2126);
                float3 _2293 = (_2289 - _2290) / (_2289 + _2290);
                float3 _2294 = _2293 * _2293;
                float _2296 = fast::clamp(1.0 - _2266, 0.0, 1.0);
                float _2297 = _2296 * _2296;
                float3 _2302 = _2294 + ((float3(1.0) - _2294) * ((_2296 * _2297) * _2297));
                float3 _2306 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2289.x < _2126));
                float3 _2312;
                if (_2289.y < _2126)
                {
                    float3 _2311 = _2306;
                    _2311.y = 3.1415927410125732421875;
                    _2312 = _2311;
                }
                else
                {
                    _2312 = _2306;
                }
                float3 _2318;
                if (_2289.z < _2126)
                {
                    float3 _2317 = _2312;
                    _2317.z = 3.1415927410125732421875;
                    _2318 = _2317;
                }
                else
                {
                    _2318 = _2312;
                }
                float _2321 = ((2.0 * _2126) * _2053) * _2266;
                float3 _2323 = float3(_2280 ? 0.0 : 3.1415927410125732421875) + _2318;
                float3 _2325 = fast::clamp(_2302 * _2278, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2326 = sqrt(_2325);
                float3 _2330 = (_2302 * (_2279 * _2279)) / (float3(1.0) - _2325);
                float3 _2335 = (_2330 - float3(_2279)) * _2326;
                float3 _2336 = _2323 * 1.0;
                float _2342 = _2321 * _2321;
                float3 _2346 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2321 * 6.2831850833333646733080968260765e-09)) + _2336)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2342 * (-3.9478415652677374052086090028268e-17)));
                _2346.x = _2346.x + ((1.6440829142538859741762280464172e-08 * cos((_2321 * 0.014073706232011318206787109375) + _2336.x)) * exp(_2342 * (-1.7876617164347408106550574302673e-07)));
                float3 _2364 = _2323 * 2.0;
                float3 _2373 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2321 * 1.2566370166666729346616193652153e-08)) + _2364)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2342 * (-1.5791366261070949620834436011307e-16)));
                _2373.x = _2373.x + ((1.6440829142538859741762280464172e-08 * cos((_2321 * 0.02814741246402263641357421875) + _2364.x)) * exp(_2342 * (-7.1506468657389632426202297210693e-07)));
                _2391 = precise::max(((float3(_2278) + _2330) + (_2335 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2346 * float3(9358914.0))) * 2.0))) + ((_2335 * _2326) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2373 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _2394 = _2391;
            _2395 = _2261;
            _2396 = (_2053 == 0.0) ? 0.0 : _2051;
        }
        else
        {
            _2394 = float3(0.0);
            _2395 = float3(0.0);
            _2396 = _2051;
        }
        float3 _2409;
        if (_1825)
        {
            float3 _2401 = float3(0.959999978542327880859375);
            float3 _2402 = float3(1.0);
            _2409 = select(float3(0.0), float3(0.039999999105930328369140625), _1880) + (select(float3(1.0), float3(0.959999978542327880859375), _1880) * powr(fast::clamp(1.0 - fast::clamp(dot(_1878, _378), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _2409 = float3(0.0);
        }
        float3x3 _2421 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _2424 = irradianceEnvTexture.sample(envSampler, (_461 * _2421));
        float3 _2429 = (_2424.xyz * Frame.iblParams.y) * _373.xyz;
        float3 _2460;
        if (_1965)
        {
            float4 _2437 = irradianceEnvTexture.sample(envSampler, ((-_461) * _2421));
            float3 _2440 = (_2437.xyz * Frame.iblParams.y) * _2021;
            float3 _2457;
            if (_1942)
            {
                float3 _2456;
                do
                {
                    if (_1963 == 0.0)
                    {
                        _2456 = _2440;
                        break;
                    }
                    if (_2022 == 0.0)
                    {
                        _2456 = _2440;
                        break;
                    }
                    _2456 = powr(_1962, float3(precise::min(_2022 / _1963, 3.0000000054977557577780399428115e+38))) * _2440;
                    break;
                } while(false);
                _2457 = _2456;
            }
            else
            {
                _2457 = _2440;
            }
            _2460 = mix(_2429, _2457, float3(_2020));
        }
        else
        {
            _2460 = _2429;
        }
        float3 _2932;
        if (_1917)
        {
            float3 _2900;
            float _2901;
            if (_1940 != 0.0)
            {
                float _2591 = ((_1795 - 1.0) * 0.02500000037252902984619140625) * _1940;
                float _2592 = _1795 - _2591;
                float _2593 = _1795 + _2591;
                float3 _2594 = -_378;
                float3 _2595 = fast::normalize(_461);
                float3 _2597 = refract(_2594, _2595, 1.0 / _2592);
                float3 _2598 = -_2595;
                float _2599 = dot(_2597, _2597);
                bool _2604;
                if (_2599 > 0.0)
                {
                    _2604 = _2599 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2604 = false;
                }
                float3 _2608;
                if (_2604)
                {
                    _2608 = fast::normalize(_2597);
                }
                else
                {
                    _2608 = _2598;
                }
                float _2651;
                float _2652;
                bool _2659;
                float3 _2624 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2634 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2608 * _1961) * _2624), 1.0);
                float2 _2638 = _2634.xy / float2(_2634.w);
                float2 _2645 = float2((_2638.x * 0.5) + 0.5, 0.5 - (_2638.y * 0.5));
                float3 _2712;
                do
                {
                    _2651 = float(Frame.frameFlags.z & 65535u);
                    _2652 = log2(_2651);
                    float _2657 = _2652 * (_2116 * fast::clamp((_2592 * 2.0) - 2.0, 0.0, 1.0));
                    _2659 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_2659)
                    {
                        _2712 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2645, level(_2657)).xyz;
                        break;
                    }
                    float _2668 = exp2(_2657) - 1.0;
                    if (_2668 < 0.5)
                    {
                        _2712 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2645, level(0.0)).xyz;
                        break;
                    }
                    float _2678 = (0.5 * _2668) / _2651;
                    float _2681 = -_2678;
                    _2712 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2645 + float2(_2681)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2645 + float2(_2678, _2681)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2645 + float2(_2681, _2678)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2645 + float2(_2678)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2715 = refract(_2594, _2595, 1.0 / _1795);
                float _2716 = dot(_2715, _2715);
                bool _2721;
                if (_2716 > 0.0)
                {
                    _2721 = _2716 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2721 = false;
                }
                float3 _2725;
                if (_2721)
                {
                    _2725 = fast::normalize(_2715);
                }
                else
                {
                    _2725 = _2598;
                }
                float4 _2733 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2725 * _1961) * _2624), 1.0);
                float2 _2737 = _2733.xy / float2(_2733.w);
                float2 _2744 = float2((_2737.x * 0.5) + 0.5, 0.5 - (_2737.y * 0.5));
                float3 _2804;
                do
                {
                    float _2751 = _2652 * (_2116 * fast::clamp((_1795 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2659)
                    {
                        _2804 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2744, level(_2751)).xyz;
                        break;
                    }
                    float _2760 = exp2(_2751) - 1.0;
                    if (_2760 < 0.5)
                    {
                        _2804 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2744, level(0.0)).xyz;
                        break;
                    }
                    float _2770 = (0.5 * _2760) / _2651;
                    float _2773 = -_2770;
                    _2804 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2744 + float2(_2773)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2744 + float2(_2770, _2773)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2744 + float2(_2773, _2770)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2744 + float2(_2770)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2807 = refract(_2594, _2595, 1.0 / _2593);
                float _2808 = dot(_2807, _2807);
                bool _2813;
                if (_2808 > 0.0)
                {
                    _2813 = _2808 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2813 = false;
                }
                float3 _2817;
                if (_2813)
                {
                    _2817 = fast::normalize(_2807);
                }
                else
                {
                    _2817 = _2598;
                }
                float3 _2819 = (_2817 * _1961) * _2624;
                float4 _2826 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2819, 1.0);
                float2 _2830 = _2826.xy / float2(_2826.w);
                float2 _2837 = float2((_2830.x * 0.5) + 0.5, 0.5 - (_2830.y * 0.5));
                float3 _2897;
                do
                {
                    float _2844 = _2652 * (_2116 * fast::clamp((_2593 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2659)
                    {
                        _2897 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2837, level(_2844)).xyz;
                        break;
                    }
                    float _2853 = exp2(_2844) - 1.0;
                    if (_2853 < 0.5)
                    {
                        _2897 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2837, level(0.0)).xyz;
                        break;
                    }
                    float _2863 = (0.5 * _2853) / _2651;
                    float _2866 = -_2863;
                    _2897 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2837 + float2(_2866)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2837 + float2(_2863, _2866)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2837 + float2(_2866, _2863)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2837 + float2(_2863)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _2900 = float3(_2712.x, _2804.y, _2897.z);
                _2901 = length(_2819);
            }
            else
            {
                float3 _2470 = fast::normalize(_461);
                float3 _2472 = refract(-_378, _2470, 1.0 / _1795);
                float _2474 = dot(_2472, _2472);
                bool _2479;
                if (_2474 > 0.0)
                {
                    _2479 = _2474 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2479 = false;
                }
                float3 _2483;
                if (_2479)
                {
                    _2483 = fast::normalize(_2472);
                }
                else
                {
                    _2483 = -_2470;
                }
                float3 _2501 = (_2483 * _1961) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2510 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2501, 1.0);
                float2 _2514 = _2510.xy / float2(_2510.w);
                float2 _2521 = float2((_2514.x * 0.5) + 0.5, 0.5 - (_2514.y * 0.5));
                float3 _2588;
                do
                {
                    float _2527 = float(Frame.frameFlags.z & 65535u);
                    float _2533 = log2(_2527) * (_2116 * fast::clamp((_1795 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _2588 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2521, level(_2533)).xyz;
                        break;
                    }
                    float _2544 = exp2(_2533) - 1.0;
                    if (_2544 < 0.5)
                    {
                        _2588 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2521, level(0.0)).xyz;
                        break;
                    }
                    float _2554 = (0.5 * _2544) / _2527;
                    float _2557 = -_2554;
                    _2588 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2521 + float2(_2557)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2521 + float2(_2554, _2557)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2521 + float2(_2557, _2554)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2521 + float2(_2554)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _2900 = _2588;
                _2901 = length(_2501);
            }
            float3 _2915;
            do
            {
                if (_1963 == 0.0)
                {
                    _2915 = _2900;
                    break;
                }
                if (_2901 == 0.0)
                {
                    _2915 = _2900;
                    break;
                }
                _2915 = powr(_1962, float3(precise::min(_2901 / _1963, 3.0000000054977557577780399428115e+38))) * _2900;
                break;
            } while(false);
            float4 _2921 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(_2120, _2116), float2(0.0), float2(1.0)), level(0.0));
            _2932 = mix(_2460, ((float3(1.0) - ((_1913 * _2921.x) + (float3(1.0) * _2921.y))) * _2915) * _373.xyz, float3(_1939));
        }
        else
        {
            _2932 = _2460;
        }
        float2 _2934 = fast::clamp(float2(_2120, _2116), float2(0.0), float2(1.0));
        float4 _2938 = brdfLutTexture.sample(brdfLutSampler, _2934);
        float _2939 = 1.0 - _2116;
        float3 _2940 = float3(_2939);
        float _2943 = 1.0 - _2120;
        float _2944 = powr(_2943, 5.0);
        float _2947 = _2938.x;
        float _2949 = _2938.y;
        float3 _2952 = (((_373.xyz + ((precise::max(_2940, _373.xyz) - _373.xyz) * _2944)) * _2947) + float3(_2949)) * 1.0;
        float _2954 = 1.0 - (_2947 + _2949);
        float3 _2955 = float3(1.0) - _373.xyz;
        float3 _2958 = (_373.xyz + (_2955 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _2964 = _2952 + (((_2952 * _2954) * _2958) / (float3(1.0) - (_2958 * _2954)));
        float4 _2968 = brdfLutTexture.sample(brdfLutSampler, _2934);
        float _2973 = _2968.x;
        float _2975 = _2968.y;
        float3 _2978 = (((_1913 + ((precise::max(_2940, _1913) - _1913) * _2944)) * _2973) + float3(_2975)) * _1915;
        float _2980 = 1.0 - (_2973 + _2975);
        float3 _2981 = float3(1.0) - _1913;
        float3 _2984 = (_1913 + (_2981 * float3(0.0476190485060214996337890625))) * _1915;
        float3 _2990 = _2978 + (((_2978 * _2980) * _2984) / (float3(1.0) - (_2984 * _2980)));
        float3 _3034;
        if (_2055)
        {
            float _3012 = 1.0 - (_2099 * _2939);
            _3034 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_378, fast::normalize(mix(cross(cross(_2098, _378), _2098), _461, float3(((_3012 * _3012) * _3012) * _3012))))) * _2421), level(_2116 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3034 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_378, _461)) * _2421), level(_2116 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _3035 = _2964 * _3034;
        float3 _3036 = mix(_2932, _3034, _2990);
        float3 _3052;
        float3 _3053;
        if (_2024)
        {
            float3 _3040 = float3(_2396);
            _3052 = mix(_3036, (_2932 * (1.0 - precise::max(_2395.x, precise::max(_2395.y, _2395.z)))) + (_2395 * _3034), _3040);
            _3053 = mix(_3035, _3034 * _2394, _3040);
        }
        else
        {
            _3052 = _3036;
            _3053 = _3035;
        }
        bool _3054 = _2115 != 0.0;
        float3 _3126;
        float3 _3127;
        if (_3054)
        {
            float3 _3059 = ((_461 * 2.0) * _2119) - _378;
            float3 _3103;
            if (_2055)
            {
                float _3081 = 1.0 - (_2099 * _2939);
                _3103 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3059, fast::normalize(mix(cross(cross(_2098, _3059), _2098), _461, float3(((_3081 * _3081) * _3081) * _3081))))) * _2421), level(_2116 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _3103 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3059, _461)) * _2421), level(_2116 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _3104 = _2964 * _3103;
            float3 _3105 = mix(_2932, _3103, _2990);
            float3 _3121;
            float3 _3122;
            if (_2024)
            {
                float3 _3109 = float3(_2396);
                _3121 = mix(_3105, (_2932 * (1.0 - precise::max(_2395.x, precise::max(_2395.y, _2395.z)))) + (_2395 * _3103), _3109);
                _3122 = mix(_3104, _3103 * _2394, _3109);
            }
            else
            {
                _3121 = _3105;
                _3122 = _3104;
            }
            float3 _3123 = float3(_2115);
            _3126 = mix(_3053, _3122, _3123);
            _3127 = mix(_3052, _3121, _3123);
        }
        else
        {
            _3126 = _3053;
            _3127 = _3052;
        }
        float3 _3145;
        if (_1825)
        {
            _3145 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_378, _1878)) * _2421), level(_1879 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3145 = float3(0.0);
        }
        float _3184;
        float3 _3185;
        if (_1798)
        {
            float2 _3155 = float2(_2120, _1822);
            _3184 = 1.0 - (precise::max(precise::max(_1823.x, _1823.y), _1823.z) * sheenELutTexture.sample(brdfLutSampler, _3155, level(0.0)).x);
            _3185 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_378, _461)) * _2421), level(_1822 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1823) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_3155, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _3184 = 1.0;
            _3185 = float3(0.0);
        }
        float3 _3186 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _483.z, 0.0, 1.0), 0.0, 1.0));
        float3 _3190 = _2409 * (_1825 ? _1877 : 0.0);
        float3 _3197 = mix(_3185 + (mix(_3127, _3126, _3186) * _3184), _3145, _3190) * (1.0 + (Material.pbrParams.w * (_1778.x - 1.0)));
        float3 _4485;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _3206 = ((_461 * 2.0) * _2119) - _378;
            bool _3212 = (Frame.featureFlags.x & 4u) != 0u;
            uint2 _3256;
            if (_3212)
            {
                uint2 _3230 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                _3256 = clusterCells._m0[_3230.x + (Frame.clusterDim.x * (_3230.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
            }
            else
            {
                _3256 = uint2(0u, min(Lights.lightInfo.x, 64u));
            }
            float3 _3258;
            _3258 = float3(0.0);
            float3 _3259;
            for (uint _3261 = 0u; _3261 < _3256.y; _3258 = _3259, _3261++)
            {
                uint _3268 = _3256.x + _3261;
                float4 _3298;
                float4 _3299;
                float4 _3300;
                float4 _3301;
                if (_3212)
                {
                    uint _3286 = 4u * clusterIndices._m0[_3268];
                    _3298 = clusterLights._m0[_3286];
                    _3299 = clusterLights._m0[_3286 + 1u];
                    _3300 = clusterLights._m0[_3286 + 2u];
                    _3301 = clusterLights._m0[_3286 + 3u];
                }
                else
                {
                    uint _3272 = 4u * _3268;
                    _3298 = Lights.lights[_3272];
                    _3299 = Lights.lights[_3272 + 1u];
                    _3300 = Lights.lights[_3272 + 2u];
                    _3301 = Lights.lights[_3272 + 3u];
                }
                uint _3303 = uint(_3301.y);
                bool _3304 = _3303 != 0u;
                float3 _3312;
                if (_3304)
                {
                    _3312 = _3300.xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _3312 = -_3298.xyz;
                }
                float3 _3313 = fast::normalize(_3312);
                float3 _3315 = fast::normalize(_3313 + _378);
                float _3317 = fast::clamp(dot(_461, _3313), 0.0, 1.0);
                float _3318 = dot(_461, _3315);
                float _3319 = fast::clamp(_3318, 0.0, 1.0);
                float _3339;
                if (_3304)
                {
                    float _3323 = length(_3312);
                    float _3338;
                    do
                    {
                        if (_3298.w <= 0.0)
                        {
                            _3338 = 1.0 / powr(_3323, 2.0);
                            break;
                        }
                        _3338 = precise::max(precise::min(1.0 - powr(_3323 / _3298.w, 4.0), 1.0), 0.0) / powr(_3323, 2.0);
                        break;
                    } while(false);
                    _3339 = _3338;
                }
                else
                {
                    _3339 = 1.0;
                }
                bool _3340 = _3303 == 2u;
                float _3363;
                if (_3340)
                {
                    float _3362;
                    do
                    {
                        float _3351 = dot(fast::normalize(_3298.xyz), fast::normalize(-_3312));
                        if (_3351 > _3301.x)
                        {
                            if (_3351 < _3300.w)
                            {
                                float _3360 = (_3351 - _3301.x) / (_3300.w - _3301.x);
                                _3362 = _3360 * _3360;
                                break;
                            }
                            _3362 = 1.0;
                            break;
                        }
                        _3362 = 0.0;
                        break;
                    } while(false);
                    _3363 = _3362;
                }
                else
                {
                    _3363 = 1.0;
                }
                float3 _3368 = _3299.xyz * ((_3339 * _3363) * _3299.w);
                uint _3372 = uint(precise::max(_3301.z, 0.0));
                uint _3375 = uint(precise::max(_3301.w, 1.0));
                bool _3376 = _3301.z >= 0.0;
                bool _3377 = _3303 == 0u;
                uint _3443;
                bool _3444;
                if (_3377)
                {
                    float _3418 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _3420;
                    bool _3423;
                    _3420 = _3372;
                    _3423 = false;
                    bool _3424;
                    uint _3421;
                    for (uint _3425 = 0u; _3425 < _3375; _3420 = _3421, _3423 = _3424, _3425++)
                    {
                        bool _3430 = !_3423;
                        bool _3437;
                        if (_3430)
                        {
                            _3437 = _3418 <= Shadows.shadowRects[_3372 + _3425].w;
                        }
                        else
                        {
                            _3437 = false;
                        }
                        if (_3437)
                        {
                            _3421 = _3372 + _3425;
                        }
                        else
                        {
                            _3421 = _3420;
                        }
                        _3424 = _3430 ? _3437 : true;
                    }
                    _3443 = _3420;
                    _3444 = _3376 ? _3423 : false;
                }
                else
                {
                    uint _3413;
                    if (_3303 == 1u)
                    {
                        float3 _3384 = in.in_var_WORLD_POSITION - _3300.xyz;
                        float3 _3385 = abs(_3384);
                        float _3395 = _3385.x;
                        float _3396 = _3385.y;
                        bool _3402;
                        if (_3395 >= _3396)
                        {
                            _3402 = _3395 >= _3385.z;
                        }
                        else
                        {
                            _3402 = false;
                        }
                        uint _3409;
                        if (_3402)
                        {
                            _3409 = (_3384.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _3409 = (_3396 >= _3385.z) ? ((_3384.y >= 0.0) ? 2u : 3u) : ((_3384.z >= 0.0) ? 4u : 5u);
                        }
                        _3413 = _3372 + min(_3409, (_3375 - 1u));
                    }
                    else
                    {
                        _3413 = _3372;
                    }
                    _3443 = _3413;
                    _3444 = _3376;
                }
                float _3613;
                if (_3444)
                {
                    bool _3452 = Shadows.shadowParams[_3443].y > 0.5;
                    float _3462;
                    if (_3452)
                    {
                        _3462 = Shadows.shadowParams[_3443].x * precise::max(length(in.in_var_WORLD_POSITION - _3300.xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _3462 = Shadows.shadowParams[_3443].x;
                    }
                    float4 _3474 = Shadows.shadowMatrices[_3443] * float4(in.in_var_WORLD_POSITION + (_411 * (Lights.shadowInfo.x * _3462)), 1.0);
                    float _3476 = _3474.w;
                    float3 _3480 = _3474.xyz / float3(precise::max(abs(_3476), 9.9999996826552253889678874634872e-21));
                    bool _3486;
                    if (_3476 > 0.0)
                    {
                        _3486 = _3480.z >= 0.0;
                    }
                    else
                    {
                        _3486 = false;
                    }
                    bool _3491;
                    if (_3486)
                    {
                        _3491 = _3480.z <= 1.0;
                    }
                    else
                    {
                        _3491 = false;
                    }
                    bool _3497;
                    if (_3491)
                    {
                        _3497 = abs(_3480.x) <= 1.0;
                    }
                    else
                    {
                        _3497 = false;
                    }
                    bool _3503;
                    if (_3497)
                    {
                        _3503 = abs(_3480.y) <= 1.0;
                    }
                    else
                    {
                        _3503 = false;
                    }
                    float _3505 = fast::clamp(_3480.z, 0.0, 1.0);
                    float _3523;
                    do
                    {
                        if (_3452)
                        {
                            float _3512 = Shadows.shadowParams[_3443].z - Shadows.shadowParams[_3443].w;
                            _3523 = ((Shadows.shadowParams[_3443].z * Shadows.shadowParams[_3443].w) / _3512) / (_3505 + (Shadows.shadowParams[_3443].w / _3512));
                            break;
                        }
                        _3523 = Shadows.shadowParams[_3443].z + (_3505 * (Shadows.shadowParams[_3443].w - Shadows.shadowParams[_3443].z));
                        break;
                    } while(false);
                    float _3527 = _3523 - (Lights.shadowInfo.y * _3462);
                    int2 _3541 = int2(Shadows.shadowRects[_3443].xy);
                    int2 _3545 = (_3541 + int2(Shadows.shadowRects[_3443].zz)) - int2(1);
                    int2 _3548 = clamp(int2(floor(Shadows.shadowRects[_3443].xy + (float2(fast::clamp((_3480.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3480.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3443].z))), _3541, _3545);
                    int _3552 = int(Lights.lightInfo.z != 0u);
                    int _3553 = -_3552;
                    float _3555;
                    float _3558;
                    _3555 = 0.0;
                    _3558 = 0.0;
                    float _3556;
                    float _3559;
                    for (int _3560 = _3553; _3560 <= _3552; _3555 = _3556, _3558 = _3559, _3560++)
                    {
                        _3556 = _3555;
                        _3559 = _3558;
                        float _3566;
                        float _3568;
                        for (int _3569 = _3553; _3569 <= _3552; _3556 = _3566, _3559 = _3568, _3569++)
                        {
                            float4 _3586 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_3548 + int2(_3569, _3560), _3541, _3545)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _3587 = _3586.x;
                            float _3605;
                            do
                            {
                                if (_3452)
                                {
                                    float _3594 = Shadows.shadowParams[_3443].z - Shadows.shadowParams[_3443].w;
                                    _3605 = ((Shadows.shadowParams[_3443].z * Shadows.shadowParams[_3443].w) / _3594) / (_3587 + (Shadows.shadowParams[_3443].w / _3594));
                                    break;
                                }
                                _3605 = Shadows.shadowParams[_3443].z + (_3587 * (Shadows.shadowParams[_3443].w - Shadows.shadowParams[_3443].z));
                                break;
                            } while(false);
                            _3568 = _3559 + float(_3605 >= _3527);
                            _3566 = _3556 + 1.0;
                        }
                    }
                    float _3612;
                    if (_3503)
                    {
                        _3612 = _3558 / _3555;
                    }
                    else
                    {
                        _3612 = 1.0;
                    }
                    _3613 = _3612;
                }
                else
                {
                    _3613 = 1.0;
                }
                float _3861;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _3624;
                    if (dot(_411, _3313) < 0.0)
                    {
                        _3624 = -_411;
                    }
                    else
                    {
                        _3624 = _411;
                    }
                    uint _3690;
                    bool _3691;
                    if (_3377)
                    {
                        float _3665 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _3667;
                        bool _3670;
                        _3667 = _3372;
                        _3670 = false;
                        bool _3671;
                        uint _3668;
                        for (uint _3672 = 0u; _3672 < _3375; _3667 = _3668, _3670 = _3671, _3672++)
                        {
                            bool _3677 = !_3670;
                            bool _3684;
                            if (_3677)
                            {
                                _3684 = _3665 <= Shadows.shadowRects[_3372 + _3672].w;
                            }
                            else
                            {
                                _3684 = false;
                            }
                            if (_3684)
                            {
                                _3668 = _3372 + _3672;
                            }
                            else
                            {
                                _3668 = _3667;
                            }
                            _3671 = _3677 ? _3684 : true;
                        }
                        _3690 = _3667;
                        _3691 = _3376 ? _3670 : false;
                    }
                    else
                    {
                        uint _3660;
                        if (_3303 == 1u)
                        {
                            float3 _3631 = in.in_var_WORLD_POSITION - _3300.xyz;
                            float3 _3632 = abs(_3631);
                            float _3642 = _3632.x;
                            float _3643 = _3632.y;
                            bool _3649;
                            if (_3642 >= _3643)
                            {
                                _3649 = _3642 >= _3632.z;
                            }
                            else
                            {
                                _3649 = false;
                            }
                            uint _3656;
                            if (_3649)
                            {
                                _3656 = (_3631.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _3656 = (_3643 >= _3632.z) ? ((_3631.y >= 0.0) ? 2u : 3u) : ((_3631.z >= 0.0) ? 4u : 5u);
                            }
                            _3660 = _3372 + min(_3656, (_3375 - 1u));
                        }
                        else
                        {
                            _3660 = _3372;
                        }
                        _3690 = _3660;
                        _3691 = _3376;
                    }
                    float _3860;
                    if (_3691)
                    {
                        bool _3699 = Shadows.shadowParams[_3690].y > 0.5;
                        float _3709;
                        if (_3699)
                        {
                            _3709 = Shadows.shadowParams[_3690].x * precise::max(length(in.in_var_WORLD_POSITION - _3300.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _3709 = Shadows.shadowParams[_3690].x;
                        }
                        float4 _3721 = Shadows.shadowMatrices[_3690] * float4(in.in_var_WORLD_POSITION + (_3624 * (Lights.shadowInfo.x * _3709)), 1.0);
                        float _3723 = _3721.w;
                        float3 _3727 = _3721.xyz / float3(precise::max(abs(_3723), 9.9999996826552253889678874634872e-21));
                        bool _3733;
                        if (_3723 > 0.0)
                        {
                            _3733 = _3727.z >= 0.0;
                        }
                        else
                        {
                            _3733 = false;
                        }
                        bool _3738;
                        if (_3733)
                        {
                            _3738 = _3727.z <= 1.0;
                        }
                        else
                        {
                            _3738 = false;
                        }
                        bool _3744;
                        if (_3738)
                        {
                            _3744 = abs(_3727.x) <= 1.0;
                        }
                        else
                        {
                            _3744 = false;
                        }
                        bool _3750;
                        if (_3744)
                        {
                            _3750 = abs(_3727.y) <= 1.0;
                        }
                        else
                        {
                            _3750 = false;
                        }
                        float _3752 = fast::clamp(_3727.z, 0.0, 1.0);
                        float _3770;
                        do
                        {
                            if (_3699)
                            {
                                float _3759 = Shadows.shadowParams[_3690].z - Shadows.shadowParams[_3690].w;
                                _3770 = ((Shadows.shadowParams[_3690].z * Shadows.shadowParams[_3690].w) / _3759) / (_3752 + (Shadows.shadowParams[_3690].w / _3759));
                                break;
                            }
                            _3770 = Shadows.shadowParams[_3690].z + (_3752 * (Shadows.shadowParams[_3690].w - Shadows.shadowParams[_3690].z));
                            break;
                        } while(false);
                        float _3774 = _3770 - (Lights.shadowInfo.y * _3709);
                        int2 _3788 = int2(Shadows.shadowRects[_3690].xy);
                        int2 _3792 = (_3788 + int2(Shadows.shadowRects[_3690].zz)) - int2(1);
                        int2 _3795 = clamp(int2(floor(Shadows.shadowRects[_3690].xy + (float2(fast::clamp((_3727.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3727.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3690].z))), _3788, _3792);
                        int _3799 = int(Lights.lightInfo.z != 0u);
                        int _3800 = -_3799;
                        float _3802;
                        float _3805;
                        _3802 = 0.0;
                        _3805 = 0.0;
                        float _3803;
                        float _3806;
                        for (int _3807 = _3800; _3807 <= _3799; _3802 = _3803, _3805 = _3806, _3807++)
                        {
                            _3803 = _3802;
                            _3806 = _3805;
                            float _3813;
                            float _3815;
                            for (int _3816 = _3800; _3816 <= _3799; _3803 = _3813, _3806 = _3815, _3816++)
                            {
                                float4 _3833 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_3795 + int2(_3816, _3807), _3788, _3792)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _3834 = _3833.x;
                                float _3852;
                                do
                                {
                                    if (_3699)
                                    {
                                        float _3841 = Shadows.shadowParams[_3690].z - Shadows.shadowParams[_3690].w;
                                        _3852 = ((Shadows.shadowParams[_3690].z * Shadows.shadowParams[_3690].w) / _3841) / (_3834 + (Shadows.shadowParams[_3690].w / _3841));
                                        break;
                                    }
                                    _3852 = Shadows.shadowParams[_3690].z + (_3834 * (Shadows.shadowParams[_3690].w - Shadows.shadowParams[_3690].z));
                                    break;
                                } while(false);
                                _3815 = _3806 + float(_3852 >= _3774);
                                _3813 = _3803 + 1.0;
                            }
                        }
                        float _3859;
                        if (_3750)
                        {
                            _3859 = _3805 / _3802;
                        }
                        else
                        {
                            _3859 = 1.0;
                        }
                        _3860 = _3859;
                    }
                    else
                    {
                        _3860 = 1.0;
                    }
                    _3861 = _3860;
                }
                else
                {
                    _3861 = _3613;
                }
                float3 _3862 = _3368 * _3861;
                float3 _3863 = _3368 * _3613;
                float3 _3866 = (_3863 * _3317) * (_373.xyz * float3(0.3183098733425140380859375));
                float3 _3894;
                if (_1965)
                {
                    float3 _3874 = (_3862 * fast::clamp(dot(-_461, _3313), 0.0, 1.0)) * (_2021 * float3(0.3183098733425140380859375));
                    float3 _3891;
                    if (_1942)
                    {
                        float3 _3890;
                        do
                        {
                            if (_1963 == 0.0)
                            {
                                _3890 = _3874;
                                break;
                            }
                            if (_2022 == 0.0)
                            {
                                _3890 = _3874;
                                break;
                            }
                            _3890 = powr(_1962, float3(precise::min(_2022 / _1963, 3.0000000054977557577780399428115e+38))) * _3874;
                            break;
                        } while(false);
                        _3891 = _3890;
                    }
                    else
                    {
                        _3891 = _3874;
                    }
                    _3894 = mix(_3866, _3891, float3(_2020));
                }
                else
                {
                    _3894 = _3866;
                }
                float3 _4061;
                float3 _4062;
                float3 _4063;
                if (_1917)
                {
                    float3 _3900 = fast::normalize(_461);
                    float3 _3902 = refract(-_378, _3900, 1.0 / _1795);
                    float _3904 = dot(_3902, _3902);
                    bool _3909;
                    if (_3904 > 0.0)
                    {
                        _3909 = _3904 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _3909 = false;
                    }
                    float3 _3913;
                    if (_3909)
                    {
                        _3913 = fast::normalize(_3902);
                    }
                    else
                    {
                        _3913 = -_3900;
                    }
                    float3 _3931 = (_3913 * _1961) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _3932 = _3312 - _3931;
                    float3 _3933 = fast::normalize(_3932);
                    float _3938 = precise::max(_2118 * fast::clamp((_1795 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _3939 = fast::normalize(_378);
                    float3 _3940 = fast::normalize(_3933);
                    float3 _3946 = fast::normalize(_3940 + ((_3900 * 2.0) * dot(-_3940, _3900)));
                    float3 _3948 = fast::normalize(_3946 + _3939);
                    float _3950 = fast::clamp(dot(_3900, _3948), 0.0, 1.0);
                    float _3951 = _3938 * _3938;
                    float _3955 = ((_3950 * _3950) * (_3951 - 1.0)) + 1.0;
                    float _3967 = fast::clamp(dot(_3900, _3946), 0.0, 1.0);
                    float _3969 = fast::clamp(dot(_3900, _3939), 0.0, 1.0);
                    float _3988;
                    do
                    {
                        float _3973 = 1.0 - _3951;
                        float _3983 = (_3967 * sqrt(((_3969 * _3969) * _3973) + _3951)) + (_3969 * sqrt(((_3967 * _3967) * _3973) + _3951));
                        if (_3983 > 0.0)
                        {
                            _3988 = 0.5 / _3983;
                            break;
                        }
                        _3988 = 0.0;
                        break;
                    } while(false);
                    float3 _3993 = _3862 * ((((float3(1.0) - (_1913 + (_2981 * powr(fast::clamp(1.0 - fast::clamp(dot(_3939, _3948), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _373.xyz) * (_3951 / ((3.1415927410125732421875 * _3955) * _3955))) * _3988);
                    float3 _4011;
                    if (_1942)
                    {
                        float _3996 = length(_3931);
                        float3 _4010;
                        do
                        {
                            if (_1963 == 0.0)
                            {
                                _4010 = _3993;
                                break;
                            }
                            if (_3996 == 0.0)
                            {
                                _4010 = _3993;
                                break;
                            }
                            _4010 = powr(_1962, float3(precise::min(_3996 / _1963, 3.0000000054977557577780399428115e+38))) * _3993;
                            break;
                        } while(false);
                        _4011 = _4010;
                    }
                    else
                    {
                        _4011 = _3993;
                    }
                    float _4033;
                    if (_3304)
                    {
                        float _4017 = length(_3932);
                        float _4032;
                        do
                        {
                            if (_3298.w <= 0.0)
                            {
                                _4032 = 1.0 / powr(_4017, 2.0);
                                break;
                            }
                            _4032 = precise::max(precise::min(1.0 - powr(_4017 / _3298.w, 4.0), 1.0), 0.0) / powr(_4017, 2.0);
                            break;
                        } while(false);
                        _4033 = _4032;
                    }
                    else
                    {
                        _4033 = 1.0;
                    }
                    float _4056;
                    if (_3340)
                    {
                        float _4055;
                        do
                        {
                            float _4044 = dot(fast::normalize(_3298.xyz), fast::normalize(-_3932));
                            if (_4044 > _3301.x)
                            {
                                if (_4044 < _3300.w)
                                {
                                    float _4053 = (_4044 - _3301.x) / (_3300.w - _3301.x);
                                    _4055 = _4053 * _4053;
                                    break;
                                }
                                _4055 = 1.0;
                                break;
                            }
                            _4055 = 0.0;
                            break;
                        } while(false);
                        _4056 = _4055;
                    }
                    else
                    {
                        _4056 = 1.0;
                    }
                    _4061 = mix(_3894, _4011, float3(_1939));
                    _4062 = (_3299.xyz * ((_4033 * _4056) * _3299.w)) * _3613;
                    _4063 = _3933;
                }
                else
                {
                    _4061 = _3894;
                    _4062 = _3863;
                    _4063 = _3313;
                }
                float3 _4066 = _1913 * _1915;
                float3 _4068 = _1914 - _4066;
                float _4071 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_378, _3315), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _4078 = Lights.lightInfo.y != 0u;
                float3 _4157;
                if (_4078)
                {
                    float3 _4156;
                    if (_2055)
                    {
                        float _4117 = precise::max(_2118, 0.00202500005252659320831298828125);
                        float _4119 = mix(_4117, 1.0, _2099 * _2099);
                        float _4120 = precise::min(_4117, 1.0);
                        float _4122 = fast::clamp(dot(_461, _4063), 0.0, 1.0);
                        float _4143 = _4119 * _4120;
                        float3 _4147 = float3(_4120 * dot(_2097, _3315), _4119 * dot(_2098, _3315), _4143 * fast::clamp(_3318, 0.001000000047497451305389404296875, 1.0));
                        float _4149 = _4143 / dot(_4147, _4147);
                        _4156 = (_4062 * _3317) * float3(fast::clamp(0.5 / ((_4122 * length(float3(_4119 * dot(_2097, _378), _4120 * dot(_2098, _378), _2119))) + (_2119 * length(float3(_4119 * dot(_2097, _4063), _4120 * dot(_2098, _4063), _4122)))), 0.0, 1.0) * (((_4143 * _4149) * _4149) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _4088;
                        float _4085 = precise::max(_2118, 0.00202500005252659320831298828125);
                        float _4105;
                        do
                        {
                            _4088 = _4085 * _4085;
                            float _4090 = 1.0 - _4088;
                            float _4100 = (_3317 * sqrt(((_2120 * _2120) * _4090) + _4088)) + (_2120 * sqrt(((_3317 * _3317) * _4090) + _4088));
                            if (_4100 > 0.0)
                            {
                                _4105 = 0.5 / _4100;
                                break;
                            }
                            _4105 = 0.0;
                            break;
                        } while(false);
                        float _4109 = ((_3319 * _3319) * (_4088 - 1.0)) + 1.0;
                        _4156 = (_4062 * _3317) * float3(_4105 * (_4088 / ((3.1415927410125732421875 * _4109) * _4109)));
                    }
                    _4157 = _4156;
                }
                else
                {
                    _4157 = float3(0.0);
                }
                float3 _4158 = (_373.xyz + (_2955 * _4071)) * _4157;
                float3 _4159 = mix(_4061, _4157, _4066 + (_4068 * _4071));
                float3 _4175;
                float3 _4176;
                if (_2024)
                {
                    float3 _4163 = float3(_2396);
                    _4175 = mix(_4159, (_4061 * (1.0 - precise::max(_2395.x, precise::max(_2395.y, _2395.z)))) + (_2395 * _4157), _4163);
                    _4176 = mix(_4158, _4157 * _2394, _4163);
                }
                else
                {
                    _4175 = _4159;
                    _4176 = _4158;
                }
                float3 _4296;
                float3 _4297;
                if (_3054)
                {
                    float3 _4180 = fast::normalize(_3313 + _3206);
                    float _4181 = dot(_461, _3206);
                    float _4182 = fast::clamp(_4181, 0.0, 1.0);
                    float _4183 = dot(_461, _4180);
                    float _4184 = fast::clamp(_4183, 0.0, 1.0);
                    float _4190 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_3206, _4180), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _4273;
                    if (_4078)
                    {
                        float3 _4272;
                        if (_2055)
                        {
                            float _4233 = precise::max(_2118, 0.00202500005252659320831298828125);
                            float _4235 = mix(_4233, 1.0, _2099 * _2099);
                            float _4236 = precise::min(_4233, 1.0);
                            float _4238 = fast::clamp(dot(_461, _4063), 0.0, 1.0);
                            float _4259 = _4235 * _4236;
                            float3 _4263 = float3(_4236 * dot(_2097, _4180), _4235 * dot(_2098, _4180), _4259 * fast::clamp(_4183, 0.001000000047497451305389404296875, 1.0));
                            float _4265 = _4259 / dot(_4263, _4263);
                            _4272 = (_4062 * _3317) * float3(fast::clamp(0.5 / ((_4238 * length(float3(_4235 * dot(_2097, _3206), _4236 * dot(_2098, _3206), _4181))) + (_4181 * length(float3(_4235 * dot(_2097, _4063), _4236 * dot(_2098, _4063), _4238)))), 0.0, 1.0) * (((_4259 * _4265) * _4265) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _4204;
                            float _4201 = precise::max(_2118, 0.00202500005252659320831298828125);
                            float _4221;
                            do
                            {
                                _4204 = _4201 * _4201;
                                float _4206 = 1.0 - _4204;
                                float _4216 = (_3317 * sqrt(((_4182 * _4182) * _4206) + _4204)) + (_4182 * sqrt(((_3317 * _3317) * _4206) + _4204));
                                if (_4216 > 0.0)
                                {
                                    _4221 = 0.5 / _4216;
                                    break;
                                }
                                _4221 = 0.0;
                                break;
                            } while(false);
                            float _4225 = ((_4184 * _4184) * (_4204 - 1.0)) + 1.0;
                            _4272 = (_4062 * _3317) * float3(_4221 * (_4204 / ((3.1415927410125732421875 * _4225) * _4225)));
                        }
                        _4273 = _4272;
                    }
                    else
                    {
                        _4273 = float3(0.0);
                    }
                    float3 _4274 = (_373.xyz + (_2955 * _4190)) * _4273;
                    float3 _4275 = mix(_4061, _4273, _4066 + (_4068 * _4190));
                    float3 _4291;
                    float3 _4292;
                    if (_2024)
                    {
                        float3 _4279 = float3(_2396);
                        _4291 = mix(_4275, (_4061 * (1.0 - precise::max(_2395.x, precise::max(_2395.y, _2395.z)))) + (_2395 * _4273), _4279);
                        _4292 = mix(_4274, _4273 * _2394, _4279);
                    }
                    else
                    {
                        _4291 = _4275;
                        _4292 = _4274;
                    }
                    float3 _4293 = float3(_2115);
                    _4296 = mix(_4176, _4292, _4293);
                    _4297 = mix(_4175, _4291, _4293);
                }
                else
                {
                    _4296 = _4176;
                    _4297 = _4175;
                }
                float3 _4339;
                if (_1825)
                {
                    float _4310;
                    float _4301 = fast::clamp(dot(_1878, _4063), 0.0, 1.0);
                    float _4303 = fast::clamp(dot(_1878, _378), 0.0, 1.0);
                    float _4305 = fast::clamp(dot(_1878, _3315), 0.0, 1.0);
                    float _4307 = precise::max(_1879 * _1879, 0.00202500005252659320831298828125);
                    float _4327;
                    do
                    {
                        _4310 = _4307 * _4307;
                        float _4312 = 1.0 - _4310;
                        float _4322 = (_4301 * sqrt(((_4303 * _4303) * _4312) + _4310)) + (_4303 * sqrt(((_4301 * _4301) * _4312) + _4310));
                        if (_4322 > 0.0)
                        {
                            _4327 = 0.5 / _4322;
                            break;
                        }
                        _4327 = 0.0;
                        break;
                    } while(false);
                    float _4331 = ((_4305 * _4305) * (_4310 - 1.0)) + 1.0;
                    _4339 = _4062 * (float3(_4327 * (_4310 / ((3.1415927410125732421875 * _4331) * _4331))) * _4301);
                }
                else
                {
                    _4339 = float3(0.0);
                }
                float _4478;
                float3 _4479;
                if (_1798)
                {
                    float _4342 = precise::max(_1822, 9.9999999747524270787835121154785e-07);
                    float _4343 = _4342 * _4342;
                    float _4397;
                    do
                    {
                        if (abs(_2120) < 0.5)
                        {
                            float _4358 = 1.0 - _4343;
                            float _4359 = _4358 * _4358;
                            _4397 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4359) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4359) * powr(_2120, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4359))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4359) * _2120)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4359));
                            break;
                        }
                        float _4373 = 1.0 - _4343;
                        float _4374 = _4373 * _4373;
                        float _4375 = mix(21.5473003387451171875, 25.3244991302490234375, _4374);
                        float _4376 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4374);
                        float _4377 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4374);
                        float _4378 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4374);
                        float _4379 = mix(-4.320539951324462890625, -4.859670162200927734375, _4374);
                        _4397 = exp((2.0 * (((_4375 / (1.0 + (_4376 * powr(0.5, _4377)))) + (_4378 * 0.5)) + _4379)) - (((_4375 / (1.0 + (_4376 * powr(_2943, _4377)))) + (_4378 * _2943)) + _4379));
                        break;
                    } while(false);
                    float _4445;
                    do
                    {
                        if (abs(_3317) < 0.5)
                        {
                            float _4405 = 1.0 - _4343;
                            float _4406 = _4405 * _4405;
                            _4445 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4406) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4406) * powr(_3317, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4406))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4406) * _3317)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4406));
                            break;
                        }
                        float _4420 = 1.0 - _4343;
                        float _4421 = _4420 * _4420;
                        float _4422 = mix(21.5473003387451171875, 25.3244991302490234375, _4421);
                        float _4423 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4421);
                        float _4424 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4421);
                        float _4425 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4421);
                        float _4426 = mix(-4.320539951324462890625, -4.859670162200927734375, _4421);
                        float _4435 = 1.0 - _3317;
                        _4445 = exp((2.0 * (((_4422 / (1.0 + (_4423 * powr(0.5, _4424)))) + (_4425 * 0.5)) + _4426)) - (((_4422 / (1.0 + (_4423 * powr(_4435, _4424)))) + (_4425 * _4435)) + _4426));
                        break;
                    } while(false);
                    float _4460 = precise::max(precise::max(_1823.x, _1823.y), _1823.z);
                    _4478 = precise::min(1.0 - (_4460 * sheenELutTexture.sample(brdfLutSampler, float2(_2120, _1822), level(0.0)).x), 1.0 - (_4460 * sheenELutTexture.sample(brdfLutSampler, float2(_3317, _1822), level(0.0)).x));
                    _4479 = _4062 * (((_1823 * (((2.0 + (1.0 / _4343)) * powr(1.0 - (_3319 * _3319), 0.5 / _4343)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _4397) + _4445) * ((4.0 * _2120) * _3317)), 0.0, 1.0)) * _3317);
                }
                else
                {
                    _4478 = 1.0;
                    _4479 = float3(0.0);
                }
                _3259 = _3258 + mix(_4479 + (mix(_4297, _4296, _3186) * _4478), _4339, _3190);
            }
            _4485 = _3197 + _3258;
        }
        else
        {
            _4485 = _3197;
        }
        float2 _4492 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _4507 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _4492) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _4492) + Material.uvTransform[9u].z));
        float3 _4515 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _4507.xyz;
        float3 _4524;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _4524 = _4515 + _373.xyz;
        }
        else
        {
            _4524 = (_4515 * (float3(1.0) - _3190)) + _4485;
        }
        float4 _4535;
        if (Material.materialFlags.x == 1u)
        {
            if (_373.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _4534;
            _4534.w = 1.0;
            _4535 = _4534;
        }
        else
        {
            _4535 = _373;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _4622 = float4(_4524, _4535.w);
            break;
        }
        float3 _4552 = _4524 * Frame.iblParams.x;
        float3 _4611;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _4610;
            do
            {
                float _4578 = precise::min(_4552.x, precise::min(_4552.y, _4552.z));
                float _4586;
                if (_4578 < 0.07999999821186065673828125)
                {
                    _4586 = _4578 - ((6.25 * _4578) * _4578);
                }
                else
                {
                    _4586 = 0.039999999105930328369140625;
                }
                float3 _4588 = _4552 - float3(_4586);
                float _4593 = precise::max(_4588.x, precise::max(_4588.y, _4588.z));
                if (_4593 < 0.7599999904632568359375)
                {
                    _4610 = _4588;
                    break;
                }
                float _4599 = 1.0 - (0.0576000027358531951904296875 / (_4593 + (-0.519999980926513671875)));
                _4610 = mix(_4588 * (_4599 / _4593), float3(1.0) * _4599, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_4593 - _4599)) + 1.0))));
                break;
            } while(false);
            _4611 = _4610;
        }
        else
        {
            float3 _4571;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _4560 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _4552;
                _4571 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_4560 * (_4560 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_4560 * ((_4560 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _4571 = _4552;
            }
            _4611 = _4571;
        }
        float3 _4616;
        if (Frame.frameFlags.x != 0u)
        {
            _4616 = powr(_4611, float3(0.454545438289642333984375));
        }
        else
        {
            _4616 = _4611;
        }
        _4622 = float4(_4616, _4535.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _4622;
    return out;
}

