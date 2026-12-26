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

constant float4 _292 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], const device type_StructuredBuffer_v4float& clusterLights [[buffer(3)]], const device type_StructuredBuffer_v2uint& clusterCells [[buffer(4)]], const device type_StructuredBuffer_uint& clusterIndices [[buffer(5)]], constant type_Material& Material [[buffer(6)]], constant type_MaterialExt& MaterialExt [[buffer(7)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> ssaoTexture [[texture(7)]], texture2d<float> baseColorTexture [[texture(8)]], texture2d<float> metallicRoughnessTexture [[texture(9)]], texture2d<float> normalTexture [[texture(10)]], texture2d<float> occlusionTexture [[texture(11)]], texture2d<float> emissiveTexture [[texture(12)]], texture2d<float> clearcoatTexture [[texture(13)]], texture2d<float> clearcoatRoughnessTexture [[texture(14)]], texture2d<float> clearcoatNormalTexture [[texture(15)]], texture2d<float> sheenColorTexture [[texture(16)]], texture2d<float> sheenRoughnessTexture [[texture(17)]], texture2d<float> specularTexture [[texture(18)]], texture2d<float> specularColorTexture [[texture(19)]], texture2d<float> iridescenceTexture [[texture(20)]], texture2d<float> iridescenceThicknessTexture [[texture(21)]], texture2d<float> anisotropyTexture [[texture(22)]], texture2d<float> retroreflectionTexture [[texture(23)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler baseColorSampler [[sampler(3)]], sampler metallicRoughnessSampler [[sampler(4)]], sampler normalSampler [[sampler(5)]], sampler occlusionSampler [[sampler(6)]], sampler emissiveSampler [[sampler(7)]], sampler clearcoatSampler [[sampler(8)]], sampler sheenSampler [[sampler(9)]], sampler specularSampler [[sampler(10)]], sampler iridescenceSampler [[sampler(11)]], sampler anisotropySampler [[sampler(12)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _3160;
    do
    {
        float2 _318 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _333 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _318) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _318) + Material.uvTransform[1u].z));
        float4 _335 = (Material.baseColorFactor * _333) * in.in_var_COLOR0;
        float4 _342;
        if (Material.materialFlags.x == 0u)
        {
            float4 _341 = _335;
            _341.w = 1.0;
            _342 = _341;
        }
        else
        {
            _342 = _335;
        }
        float3 _346 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _347 = fast::normalize(_346);
        float3 _348 = fast::normalize(in.in_var_TANGENT);
        float3 _349 = fast::normalize(in.in_var_BINORMAL);
        float3 _350 = fast::normalize(in.in_var_NORMAL);
        float3 _351 = dfdx(in.in_var_WORLD_POSITION);
        float3 _352 = dfdy(in.in_var_WORLD_POSITION);
        float3 _353 = cross(_351, _352);
        float3 _371;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _370;
            if (dot(_353, _353) > 1.0000000031710768509710513471353e-30)
            {
                float3 _362 = fast::normalize(_353);
                float3 _369;
                if (dot(_362, _346) < 0.0)
                {
                    _369 = -_362;
                }
                else
                {
                    _369 = _362;
                }
                _370 = _369;
            }
            else
            {
                _370 = _350;
            }
            _371 = _370;
        }
        else
        {
            _371 = _350;
        }
        float3 _378;
        float3 _379;
        float3 _380;
        if (!gl_FrontFacing)
        {
            _378 = -_349;
            _379 = -_348;
            _380 = -_371;
        }
        else
        {
            _378 = _349;
            _379 = _348;
            _380 = _371;
        }
        float2 _387 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _402 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _387) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _387) + Material.uvTransform[5u].z));
        bool _411;
        if (Material.materialFlags.z != 0u)
        {
            _411 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _411 = false;
        }
        float3 _430;
        if (_411)
        {
            float3 _420 = fast::normalize(((_402.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _430 = fast::normalize(((_379 * _420.x) + (_378 * _420.y)) + (_380 * _420.z));
        }
        else
        {
            _430 = _380;
        }
        float2 _437 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _452 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _437) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _437) + Material.uvTransform[3u].z));
        float2 _468 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _481 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _468) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _468) + MaterialExt.uvTransformExt[1u].z);
        bool _484 = MaterialExt.extFlags.z == 0u;
        float4 _533;
        if (_484)
        {
            _533 = clearcoatTexture.sample(clearcoatSampler, _481);
        }
        else
        {
            uint _492 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _500;
            if (_492 == 0u)
            {
                _500 = clearcoatTexture.sample(clearcoatSampler, _481);
            }
            else
            {
                _500 = float4(0.0);
            }
            float4 _508;
            if (_492 == 1u)
            {
                _508 = clearcoatTexture.sample(sheenSampler, _481);
            }
            else
            {
                _508 = _500;
            }
            float4 _516;
            if (_492 == 2u)
            {
                _516 = clearcoatTexture.sample(specularSampler, _481);
            }
            else
            {
                _516 = _508;
            }
            float4 _524;
            if (_492 == 3u)
            {
                _524 = clearcoatTexture.sample(iridescenceSampler, _481);
            }
            else
            {
                _524 = _516;
            }
            float4 _532;
            if (_492 == 4u)
            {
                _532 = clearcoatTexture.sample(anisotropySampler, _481);
            }
            else
            {
                _532 = _524;
            }
            _533 = _532;
        }
        float2 _539 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _552 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _539) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _539) + MaterialExt.uvTransformExt[3u].z);
        float4 _601;
        if (_484)
        {
            _601 = clearcoatRoughnessTexture.sample(clearcoatSampler, _552);
        }
        else
        {
            uint _560 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _568;
            if (_560 == 0u)
            {
                _568 = clearcoatRoughnessTexture.sample(clearcoatSampler, _552);
            }
            else
            {
                _568 = float4(0.0);
            }
            float4 _576;
            if (_560 == 1u)
            {
                _576 = clearcoatRoughnessTexture.sample(sheenSampler, _552);
            }
            else
            {
                _576 = _568;
            }
            float4 _584;
            if (_560 == 2u)
            {
                _584 = clearcoatRoughnessTexture.sample(specularSampler, _552);
            }
            else
            {
                _584 = _576;
            }
            float4 _592;
            if (_560 == 3u)
            {
                _592 = clearcoatRoughnessTexture.sample(iridescenceSampler, _552);
            }
            else
            {
                _592 = _584;
            }
            float4 _600;
            if (_560 == 4u)
            {
                _600 = clearcoatRoughnessTexture.sample(anisotropySampler, _552);
            }
            else
            {
                _600 = _592;
            }
            _601 = _600;
        }
        float2 _607 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _620 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _607) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _607) + MaterialExt.uvTransformExt[5u].z);
        float4 _669;
        if (_484)
        {
            _669 = clearcoatNormalTexture.sample(clearcoatSampler, _620);
        }
        else
        {
            uint _628 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _636;
            if (_628 == 0u)
            {
                _636 = clearcoatNormalTexture.sample(clearcoatSampler, _620);
            }
            else
            {
                _636 = float4(0.0);
            }
            float4 _644;
            if (_628 == 1u)
            {
                _644 = clearcoatNormalTexture.sample(sheenSampler, _620);
            }
            else
            {
                _644 = _636;
            }
            float4 _652;
            if (_628 == 2u)
            {
                _652 = clearcoatNormalTexture.sample(specularSampler, _620);
            }
            else
            {
                _652 = _644;
            }
            float4 _660;
            if (_628 == 3u)
            {
                _660 = clearcoatNormalTexture.sample(iridescenceSampler, _620);
            }
            else
            {
                _660 = _652;
            }
            float4 _668;
            if (_628 == 4u)
            {
                _668 = clearcoatNormalTexture.sample(anisotropySampler, _620);
            }
            else
            {
                _668 = _660;
            }
            _669 = _668;
        }
        float2 _675 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _688 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _675) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _675) + MaterialExt.uvTransformExt[7u].z);
        float4 _737;
        if (_484)
        {
            _737 = sheenColorTexture.sample(sheenSampler, _688);
        }
        else
        {
            uint _696 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _704;
            if (_696 == 0u)
            {
                _704 = sheenColorTexture.sample(clearcoatSampler, _688);
            }
            else
            {
                _704 = float4(0.0);
            }
            float4 _712;
            if (_696 == 1u)
            {
                _712 = sheenColorTexture.sample(sheenSampler, _688);
            }
            else
            {
                _712 = _704;
            }
            float4 _720;
            if (_696 == 2u)
            {
                _720 = sheenColorTexture.sample(specularSampler, _688);
            }
            else
            {
                _720 = _712;
            }
            float4 _728;
            if (_696 == 3u)
            {
                _728 = sheenColorTexture.sample(iridescenceSampler, _688);
            }
            else
            {
                _728 = _720;
            }
            float4 _736;
            if (_696 == 4u)
            {
                _736 = sheenColorTexture.sample(anisotropySampler, _688);
            }
            else
            {
                _736 = _728;
            }
            _737 = _736;
        }
        float2 _743 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _756 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _743) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _743) + MaterialExt.uvTransformExt[9u].z);
        float4 _805;
        if (_484)
        {
            _805 = sheenRoughnessTexture.sample(sheenSampler, _756);
        }
        else
        {
            uint _764 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _772;
            if (_764 == 0u)
            {
                _772 = sheenRoughnessTexture.sample(clearcoatSampler, _756);
            }
            else
            {
                _772 = float4(0.0);
            }
            float4 _780;
            if (_764 == 1u)
            {
                _780 = sheenRoughnessTexture.sample(sheenSampler, _756);
            }
            else
            {
                _780 = _772;
            }
            float4 _788;
            if (_764 == 2u)
            {
                _788 = sheenRoughnessTexture.sample(specularSampler, _756);
            }
            else
            {
                _788 = _780;
            }
            float4 _796;
            if (_764 == 3u)
            {
                _796 = sheenRoughnessTexture.sample(iridescenceSampler, _756);
            }
            else
            {
                _796 = _788;
            }
            float4 _804;
            if (_764 == 4u)
            {
                _804 = sheenRoughnessTexture.sample(anisotropySampler, _756);
            }
            else
            {
                _804 = _796;
            }
            _805 = _804;
        }
        float2 _811 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _824 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _811) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _811) + MaterialExt.uvTransformExt[11u].z);
        float4 _873;
        if (_484)
        {
            _873 = specularTexture.sample(specularSampler, _824);
        }
        else
        {
            uint _832 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _840;
            if (_832 == 0u)
            {
                _840 = specularTexture.sample(clearcoatSampler, _824);
            }
            else
            {
                _840 = float4(0.0);
            }
            float4 _848;
            if (_832 == 1u)
            {
                _848 = specularTexture.sample(sheenSampler, _824);
            }
            else
            {
                _848 = _840;
            }
            float4 _856;
            if (_832 == 2u)
            {
                _856 = specularTexture.sample(specularSampler, _824);
            }
            else
            {
                _856 = _848;
            }
            float4 _864;
            if (_832 == 3u)
            {
                _864 = specularTexture.sample(iridescenceSampler, _824);
            }
            else
            {
                _864 = _856;
            }
            float4 _872;
            if (_832 == 4u)
            {
                _872 = specularTexture.sample(anisotropySampler, _824);
            }
            else
            {
                _872 = _864;
            }
            _873 = _872;
        }
        float2 _879 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _892 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _879) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _879) + MaterialExt.uvTransformExt[13u].z);
        float4 _941;
        if (_484)
        {
            _941 = specularColorTexture.sample(specularSampler, _892);
        }
        else
        {
            uint _900 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _908;
            if (_900 == 0u)
            {
                _908 = specularColorTexture.sample(clearcoatSampler, _892);
            }
            else
            {
                _908 = float4(0.0);
            }
            float4 _916;
            if (_900 == 1u)
            {
                _916 = specularColorTexture.sample(sheenSampler, _892);
            }
            else
            {
                _916 = _908;
            }
            float4 _924;
            if (_900 == 2u)
            {
                _924 = specularColorTexture.sample(specularSampler, _892);
            }
            else
            {
                _924 = _916;
            }
            float4 _932;
            if (_900 == 3u)
            {
                _932 = specularColorTexture.sample(iridescenceSampler, _892);
            }
            else
            {
                _932 = _924;
            }
            float4 _940;
            if (_900 == 4u)
            {
                _940 = specularColorTexture.sample(anisotropySampler, _892);
            }
            else
            {
                _940 = _932;
            }
            _941 = _940;
        }
        float2 _947 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _960 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _947) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _947) + MaterialExt.uvTransformExt[15u].z);
        float4 _1009;
        if (_484)
        {
            _1009 = iridescenceTexture.sample(iridescenceSampler, _960);
        }
        else
        {
            uint _968 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _976;
            if (_968 == 0u)
            {
                _976 = iridescenceTexture.sample(clearcoatSampler, _960);
            }
            else
            {
                _976 = float4(0.0);
            }
            float4 _984;
            if (_968 == 1u)
            {
                _984 = iridescenceTexture.sample(sheenSampler, _960);
            }
            else
            {
                _984 = _976;
            }
            float4 _992;
            if (_968 == 2u)
            {
                _992 = iridescenceTexture.sample(specularSampler, _960);
            }
            else
            {
                _992 = _984;
            }
            float4 _1000;
            if (_968 == 3u)
            {
                _1000 = iridescenceTexture.sample(iridescenceSampler, _960);
            }
            else
            {
                _1000 = _992;
            }
            float4 _1008;
            if (_968 == 4u)
            {
                _1008 = iridescenceTexture.sample(anisotropySampler, _960);
            }
            else
            {
                _1008 = _1000;
            }
            _1009 = _1008;
        }
        float2 _1015 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1028 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _1015) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _1015) + MaterialExt.uvTransformExt[17u].z);
        float4 _1077;
        if (_484)
        {
            _1077 = iridescenceThicknessTexture.sample(iridescenceSampler, _1028);
        }
        else
        {
            uint _1036 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1044;
            if (_1036 == 0u)
            {
                _1044 = iridescenceThicknessTexture.sample(clearcoatSampler, _1028);
            }
            else
            {
                _1044 = float4(0.0);
            }
            float4 _1052;
            if (_1036 == 1u)
            {
                _1052 = iridescenceThicknessTexture.sample(sheenSampler, _1028);
            }
            else
            {
                _1052 = _1044;
            }
            float4 _1060;
            if (_1036 == 2u)
            {
                _1060 = iridescenceThicknessTexture.sample(specularSampler, _1028);
            }
            else
            {
                _1060 = _1052;
            }
            float4 _1068;
            if (_1036 == 3u)
            {
                _1068 = iridescenceThicknessTexture.sample(iridescenceSampler, _1028);
            }
            else
            {
                _1068 = _1060;
            }
            float4 _1076;
            if (_1036 == 4u)
            {
                _1076 = iridescenceThicknessTexture.sample(anisotropySampler, _1028);
            }
            else
            {
                _1076 = _1068;
            }
            _1077 = _1076;
        }
        float2 _1083 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1096 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1083) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1083) + MaterialExt.uvTransformExt[19u].z);
        float4 _1145;
        if (_484)
        {
            _1145 = anisotropyTexture.sample(anisotropySampler, _1096);
        }
        else
        {
            uint _1104 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1112;
            if (_1104 == 0u)
            {
                _1112 = anisotropyTexture.sample(clearcoatSampler, _1096);
            }
            else
            {
                _1112 = float4(0.0);
            }
            float4 _1120;
            if (_1104 == 1u)
            {
                _1120 = anisotropyTexture.sample(sheenSampler, _1096);
            }
            else
            {
                _1120 = _1112;
            }
            float4 _1128;
            if (_1104 == 2u)
            {
                _1128 = anisotropyTexture.sample(specularSampler, _1096);
            }
            else
            {
                _1128 = _1120;
            }
            float4 _1136;
            if (_1104 == 3u)
            {
                _1136 = anisotropyTexture.sample(iridescenceSampler, _1096);
            }
            else
            {
                _1136 = _1128;
            }
            float4 _1144;
            if (_1104 == 4u)
            {
                _1144 = anisotropyTexture.sample(anisotropySampler, _1096);
            }
            else
            {
                _1144 = _1136;
            }
            _1145 = _1144;
        }
        float2 _1151 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1164 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1151) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1151) + MaterialExt.uvTransformExt[29u].z);
        float4 _1213;
        if (_484)
        {
            _1213 = retroreflectionTexture.sample(anisotropySampler, _1164);
        }
        else
        {
            uint _1172 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1180;
            if (_1172 == 0u)
            {
                _1180 = retroreflectionTexture.sample(clearcoatSampler, _1164);
            }
            else
            {
                _1180 = float4(0.0);
            }
            float4 _1188;
            if (_1172 == 1u)
            {
                _1188 = retroreflectionTexture.sample(sheenSampler, _1164);
            }
            else
            {
                _1188 = _1180;
            }
            float4 _1196;
            if (_1172 == 2u)
            {
                _1196 = retroreflectionTexture.sample(specularSampler, _1164);
            }
            else
            {
                _1196 = _1188;
            }
            float4 _1204;
            if (_1172 == 3u)
            {
                _1204 = retroreflectionTexture.sample(iridescenceSampler, _1164);
            }
            else
            {
                _1204 = _1196;
            }
            float4 _1212;
            if (_1172 == 4u)
            {
                _1212 = retroreflectionTexture.sample(anisotropySampler, _1164);
            }
            else
            {
                _1212 = _1204;
            }
            _1213 = _1212;
        }
        float2 _1220 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1235 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1220) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1220) + Material.uvTransform[7u].z));
        float _1236 = _1235.x;
        bool _1244;
        if ((Frame.featureFlags.x & 2u) != 0u)
        {
            _1244 = Material.materialFlags.x != 2u;
        }
        else
        {
            _1244 = false;
        }
        float _1258;
        if (_1244)
        {
            _1258 = precise::min(_1236, ssaoTexture.sample(shadowSampler, (gl_FragCoord.xy * Frame.aoScale.xy), level(0.0)).x);
        }
        else
        {
            _1258 = _1236;
        }
        float3 _1274;
        if (Material.materialFlags2.x != 0u)
        {
            _1274 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1274 = float3(0.039999999105930328369140625);
        }
        bool _1276 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1300;
        float3 _1301;
        if (_1276)
        {
            float3 _1292;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1292 = MaterialExt.sheen.xyz * _737.xyz;
            }
            else
            {
                _1292 = MaterialExt.sheen.xyz;
            }
            float _1299;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1299 = MaterialExt.sheen.w * _805.w;
            }
            else
            {
                _1299 = MaterialExt.sheen.w;
            }
            _1300 = _1299;
            _1301 = _1292;
        }
        else
        {
            _1300 = 0.0;
            _1301 = float3(0.0);
        }
        bool _1303 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1355;
        float3 _1356;
        float _1357;
        if (_1303)
        {
            float _1319;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1319 = MaterialExt.clearcoat.x * _533.x;
            }
            else
            {
                _1319 = MaterialExt.clearcoat.x;
            }
            float _1326;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1326 = MaterialExt.clearcoat.y * _601.y;
            }
            else
            {
                _1326 = MaterialExt.clearcoat.y;
            }
            float3 _1353;
            do
            {
                bool _1334;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1334 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1334 = false;
                }
                if (_1334)
                {
                    float3 _1344 = fast::normalize(((_669.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1353 = ((_379 * _1344.x) + (_378 * _1344.y)) + (_380 * _1344.z);
                    break;
                }
                _1353 = _380;
                break;
            } while(false);
            _1355 = _1319;
            _1356 = _1353;
            _1357 = fast::clamp(_1326, 0.0, 1.0);
        }
        else
        {
            _1355 = 0.0;
            _1356 = _380;
            _1357 = 0.0;
        }
        bool3 _1358 = bool3(_1303);
        float3 _1391;
        float3 _1392;
        float _1393;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1372;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1371 = float4(1.0);
                _1371.w = _873.w;
                _1372 = _1371;
            }
            else
            {
                _1372 = float4(1.0);
            }
            float4 _1378;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1378 = float4(_941.x, _941.y, _941.z, _1372.w);
            }
            else
            {
                _1378 = _1372;
            }
            float _1389 = MaterialExt.specular.w * _1378.w;
            _1391 = precise::min((_1274 * MaterialExt.specular.xyz) * _1378.xyz, float3(1.0));
            _1392 = float3(_1389);
            _1393 = _1389;
        }
        else
        {
            _1391 = _1274;
            _1392 = float3(1.0);
            _1393 = 1.0;
        }
        bool _1395 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _1422;
        float _1423;
        float _1424;
        if (_1395)
        {
            float _1412;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _1412 = MaterialExt.iridescence.x * _1009.x;
            }
            else
            {
                _1412 = MaterialExt.iridescence.x;
            }
            float _1421;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _1421 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1077.y);
            }
            else
            {
                _1421 = MaterialExt.iridescence.w;
            }
            _1422 = _1412;
            _1423 = MaterialExt.iridescence.y;
            _1424 = _1421;
        }
        else
        {
            _1422 = 0.0;
            _1423 = 1.2999999523162841796875;
            _1424 = 0.0;
        }
        bool _1426 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _1468;
        float3 _1469;
        float _1470;
        if (_1426)
        {
            float2 _1439;
            float _1440;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _1439 = (_1145.xy * 2.0) - float2(1.0);
                _1440 = _1145.z;
            }
            else
            {
                _1439 = float2(1.0, 0.0);
                _1440 = 1.0;
            }
            float _1443 = cos(MaterialExt.anisotropy.y);
            float _1444 = sin(MaterialExt.anisotropy.y);
            float3 _1454 = fast::normalize(float3((_1443 * _1439.x) - (_1444 * _1439.y), (_1444 * _1439.x) + (_1443 * _1439.y), 0.0));
            float3 _1462 = ((_379 * _1454.x) + (_378 * _1454.y)) + (_430 * _1454.z);
            _1468 = _1462;
            _1469 = cross(_380, _1462);
            _1470 = fast::clamp(MaterialExt.anisotropy.x * _1440, 0.0, 1.0);
        }
        else
        {
            _1468 = _379;
            _1469 = _378;
            _1470 = 0.0;
        }
        float _1486;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _1485;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _1485 = MaterialExt.retroreflection.x * _1213.x;
            }
            else
            {
                _1485 = MaterialExt.retroreflection.x;
            }
            _1486 = _1485;
        }
        else
        {
            _1486 = 0.0;
        }
        float _1487 = fast::clamp(fast::clamp(Material.pbrParams.y * _452.y, 0.0, 1.0), 0.0, 1.0);
        float _1489 = _1487 * _1487;
        float _1490 = dot(_430, _347);
        float _1491 = fast::clamp(_1490, 0.0, 1.0);
        float3 _1765;
        float3 _1766;
        float _1767;
        if (_1395)
        {
            float _1497;
            float _1503;
            bool _1504;
            float3 _1632;
            do
            {
                _1497 = mix(1.0, _1423, smoothstep(0.0, 0.02999999932944774627685546875, _1424));
                _1503 = 1.0 - ((1.0 / (_1497 * _1497)) * (1.0 - (_1491 * _1491)));
                _1504 = _1503 < 0.0;
                if (_1504)
                {
                    _1632 = float3(1.0);
                    break;
                }
                float _1507 = sqrt(_1503);
                float _1510 = (_1497 - 1.0) / (_1497 + 1.0);
                float _1511 = _1510 * _1510;
                float _1513 = fast::clamp(1.0 - _1491, 0.0, 1.0);
                float _1514 = _1513 * _1513;
                float _1519 = _1511 + ((1.0 - _1511) * ((_1513 * _1514) * _1514));
                float _1520 = 1.0 - _1519;
                bool _1521 = _1497 < 1.0;
                float _1523 = 0.0;
                float _1524 = 3.1415927410125732421875;
                float3 _1527 = sqrt(fast::clamp(_1391, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1530 = (float3(1.0) + _1527) / (float3(1.0) - _1527);
                float3 _1531 = float3(_1497);
                float3 _1534 = (_1530 - _1531) / (_1530 + _1531);
                float3 _1535 = _1534 * _1534;
                float _1537 = fast::clamp(1.0 - _1507, 0.0, 1.0);
                float _1538 = _1537 * _1537;
                float3 _1543 = _1535 + ((float3(1.0) - _1535) * ((_1537 * _1538) * _1538));
                float3 _1547 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1530.x < _1497));
                float3 _1553;
                if (_1530.y < _1497)
                {
                    float3 _1552 = _1547;
                    _1552.y = 3.1415927410125732421875;
                    _1553 = _1552;
                }
                else
                {
                    _1553 = _1547;
                }
                float3 _1559;
                if (_1530.z < _1497)
                {
                    float3 _1558 = _1553;
                    _1558.z = 3.1415927410125732421875;
                    _1559 = _1558;
                }
                else
                {
                    _1559 = _1553;
                }
                float _1562 = ((2.0 * _1497) * _1424) * _1507;
                float3 _1564 = float3(_1521 ? 0.0 : 3.1415927410125732421875) + _1559;
                float3 _1566 = fast::clamp(_1543 * _1519, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1567 = sqrt(_1566);
                float3 _1571 = (_1543 * (_1520 * _1520)) / (float3(1.0) - _1566);
                float3 _1576 = (_1571 - float3(_1520)) * _1567;
                float3 _1577 = _1564 * 1.0;
                float _1583 = _1562 * _1562;
                float3 _1587 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1562 * 6.2831850833333646733080968260765e-09)) + _1577)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1583 * (-3.9478415652677374052086090028268e-17)));
                _1587.x = _1587.x + ((1.6440829142538859741762280464172e-08 * cos((_1562 * 0.014073706232011318206787109375) + _1577.x)) * exp(_1583 * (-1.7876617164347408106550574302673e-07)));
                float3 _1605 = _1564 * 2.0;
                float3 _1614 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1562 * 1.2566370166666729346616193652153e-08)) + _1605)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1583 * (-1.5791366261070949620834436011307e-16)));
                _1614.x = _1614.x + ((1.6440829142538859741762280464172e-08 * cos((_1562 * 0.02814741246402263641357421875) + _1605.x)) * exp(_1583 * (-7.1506468657389632426202297210693e-07)));
                _1632 = precise::max(((float3(_1519) + _1571) + (_1576 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1587 * float3(9358914.0))) * 2.0))) + ((_1576 * _1567) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1614 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1762;
            do
            {
                if (_1504)
                {
                    _1762 = float3(1.0);
                    break;
                }
                float _1637 = sqrt(_1503);
                float _1640 = (_1497 - 1.0) / (_1497 + 1.0);
                float _1641 = _1640 * _1640;
                float _1643 = fast::clamp(1.0 - _1491, 0.0, 1.0);
                float _1644 = _1643 * _1643;
                float _1649 = _1641 + ((1.0 - _1641) * ((_1643 * _1644) * _1644));
                float _1650 = 1.0 - _1649;
                bool _1651 = _1497 < 1.0;
                float _1653 = 0.0;
                float _1654 = 3.1415927410125732421875;
                float3 _1657 = sqrt(fast::clamp(_342.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1660 = (float3(1.0) + _1657) / (float3(1.0) - _1657);
                float3 _1661 = float3(_1497);
                float3 _1664 = (_1660 - _1661) / (_1660 + _1661);
                float3 _1665 = _1664 * _1664;
                float _1667 = fast::clamp(1.0 - _1637, 0.0, 1.0);
                float _1668 = _1667 * _1667;
                float3 _1673 = _1665 + ((float3(1.0) - _1665) * ((_1667 * _1668) * _1668));
                float3 _1677 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1660.x < _1497));
                float3 _1683;
                if (_1660.y < _1497)
                {
                    float3 _1682 = _1677;
                    _1682.y = 3.1415927410125732421875;
                    _1683 = _1682;
                }
                else
                {
                    _1683 = _1677;
                }
                float3 _1689;
                if (_1660.z < _1497)
                {
                    float3 _1688 = _1683;
                    _1688.z = 3.1415927410125732421875;
                    _1689 = _1688;
                }
                else
                {
                    _1689 = _1683;
                }
                float _1692 = ((2.0 * _1497) * _1424) * _1637;
                float3 _1694 = float3(_1651 ? 0.0 : 3.1415927410125732421875) + _1689;
                float3 _1696 = fast::clamp(_1673 * _1649, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1697 = sqrt(_1696);
                float3 _1701 = (_1673 * (_1650 * _1650)) / (float3(1.0) - _1696);
                float3 _1706 = (_1701 - float3(_1650)) * _1697;
                float3 _1707 = _1694 * 1.0;
                float _1713 = _1692 * _1692;
                float3 _1717 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1692 * 6.2831850833333646733080968260765e-09)) + _1707)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1713 * (-3.9478415652677374052086090028268e-17)));
                _1717.x = _1717.x + ((1.6440829142538859741762280464172e-08 * cos((_1692 * 0.014073706232011318206787109375) + _1707.x)) * exp(_1713 * (-1.7876617164347408106550574302673e-07)));
                float3 _1735 = _1694 * 2.0;
                float3 _1744 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1692 * 1.2566370166666729346616193652153e-08)) + _1735)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1713 * (-1.5791366261070949620834436011307e-16)));
                _1744.x = _1744.x + ((1.6440829142538859741762280464172e-08 * cos((_1692 * 0.02814741246402263641357421875) + _1735.x)) * exp(_1713 * (-7.1506468657389632426202297210693e-07)));
                _1762 = precise::max(((float3(_1649) + _1701) + (_1706 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1717 * float3(9358914.0))) * 2.0))) + ((_1706 * _1697) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1744 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1765 = _1762;
            _1766 = _1632;
            _1767 = (_1424 == 0.0) ? 0.0 : _1422;
        }
        else
        {
            _1765 = float3(0.0);
            _1766 = float3(0.0);
            _1767 = _1422;
        }
        float3 _1780;
        if (_1303)
        {
            float3 _1772 = float3(0.959999978542327880859375);
            float3 _1773 = float3(1.0);
            _1780 = select(float3(0.0), float3(0.039999999105930328369140625), _1358) + (select(float3(1.0), float3(0.959999978542327880859375), _1358) * powr(fast::clamp(1.0 - fast::clamp(dot(_1356, _347), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1780 = float3(0.0);
        }
        float3 _1868;
        if ((Frame.featureFlags.x & 1u) != 0u)
        {
            float3 _1796 = _430 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float _1803 = _1796.y;
            float _1809 = _1796.z;
            float _1815 = _1796.x;
            _1868 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _1803)) + (Frame.shIrradiance[2].xyz * _1809)) + (Frame.shIrradiance[3].xyz * _1815)) + (Frame.shIrradiance[4].xyz * (_1815 * _1803))) + (Frame.shIrradiance[5].xyz * (_1803 * _1809))) + (Frame.shIrradiance[6].xyz * (((3.0 * _1809) * _1809) - 1.0))) + (Frame.shIrradiance[7].xyz * (_1815 * _1809))) + (Frame.shIrradiance[8].xyz * ((_1815 * _1815) - (_1803 * _1803))), float3(0.0));
        }
        else
        {
            _1868 = irradianceEnvTexture.sample(envSampler, (_430 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
        }
        float3 _1872 = (_1868 * Frame.iblParams.y) * _342.xyz;
        float2 _1874 = fast::clamp(float2(_1491, _1487), float2(0.0), float2(1.0));
        float4 _1878 = brdfLutTexture.sample(brdfLutSampler, _1874);
        float _1879 = 1.0 - _1487;
        float3 _1880 = float3(_1879);
        float _1883 = 1.0 - _1491;
        float _1884 = powr(_1883, 5.0);
        float _1887 = _1878.x;
        float _1889 = _1878.y;
        float3 _1892 = (((_342.xyz + ((precise::max(_1880, _342.xyz) - _342.xyz) * _1884)) * _1887) + float3(_1889)) * 1.0;
        float _1894 = 1.0 - (_1887 + _1889);
        float3 _1895 = float3(1.0) - _342.xyz;
        float3 _1898 = (_342.xyz + (_1895 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1904 = _1892 + (((_1892 * _1894) * _1898) / (float3(1.0) - (_1898 * _1894)));
        float4 _1908 = brdfLutTexture.sample(brdfLutSampler, _1874);
        float _1913 = _1908.x;
        float _1915 = _1908.y;
        float3 _1918 = (((_1391 + ((precise::max(_1880, _1391) - _1391) * _1884)) * _1913) + float3(_1915)) * _1393;
        float _1920 = 1.0 - (_1913 + _1915);
        float3 _1924 = (_1391 + ((float3(1.0) - _1391) * float3(0.0476190485060214996337890625))) * _1393;
        float3 _1930 = _1918 + (((_1918 * _1920) * _1924) / (float3(1.0) - (_1924 * _1920)));
        float3 _1992;
        if (_1426)
        {
            float _1937 = 1.0 - (_1470 * _1879);
            _1992 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_347, fast::normalize(mix(cross(cross(_1469, _347), _1469), _430, float3(((_1937 * _1937) * _1937) * _1937))))) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1487 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1992 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_347, _430)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1487 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _1993 = _1904 * _1992;
        float3 _1994 = mix(_1872, _1992, _1930);
        float3 _2010;
        float3 _2011;
        if (_1395)
        {
            float3 _1998 = float3(_1767);
            _2010 = mix(_1994, (_1872 * (1.0 - precise::max(_1766.x, precise::max(_1766.y, _1766.z)))) + (_1766 * _1992), _1998);
            _2011 = mix(_1993, _1992 * _1765, _1998);
        }
        else
        {
            _2010 = _1994;
            _2011 = _1993;
        }
        bool _2012 = _1486 != 0.0;
        float3 _2102;
        float3 _2103;
        if (_2012)
        {
            float3 _2017 = ((_430 * 2.0) * _1490) - _347;
            float3 _2079;
            if (_1426)
            {
                float _2024 = 1.0 - (_1470 * _1879);
                _2079 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_2017, fast::normalize(mix(cross(cross(_1469, _2017), _1469), _430, float3(((_2024 * _2024) * _2024) * _2024))))) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1487 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _2079 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_2017, _430)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1487 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _2080 = _1904 * _2079;
            float3 _2081 = mix(_1872, _2079, _1930);
            float3 _2097;
            float3 _2098;
            if (_1395)
            {
                float3 _2085 = float3(_1767);
                _2097 = mix(_2081, (_1872 * (1.0 - precise::max(_1766.x, precise::max(_1766.y, _1766.z)))) + (_1766 * _2079), _2085);
                _2098 = mix(_2080, _2079 * _1765, _2085);
            }
            else
            {
                _2097 = _2081;
                _2098 = _2080;
            }
            float3 _2099 = float3(_1486);
            _2102 = mix(_2011, _2098, _2099);
            _2103 = mix(_2010, _2097, _2099);
        }
        else
        {
            _2102 = _2011;
            _2103 = _2010;
        }
        float3 _2130;
        if (_1303)
        {
            _2130 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_347, _1356)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1357 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _2130 = float3(0.0);
        }
        float _2178;
        float3 _2179;
        if (_1276)
        {
            float2 _2140 = float2(_1491, _1300);
            _2178 = 1.0 - (precise::max(precise::max(_1301.x, _1301.y), _1301.z) * sheenELutTexture.sample(brdfLutSampler, _2140, level(0.0)).x);
            _2179 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_347, _430)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1300 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1301) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_2140, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _2178 = 1.0;
            _2179 = float3(0.0);
        }
        float3 _2180 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _452.z, 0.0, 1.0), 0.0, 1.0));
        float3 _2184 = _1780 * (_1303 ? _1355 : 0.0);
        float3 _2191 = mix(_2179 + (mix(_2103, _2102, _2180) * _2178), _2130, _2184) * (1.0 + (Material.pbrParams.w * (_1258 - 1.0)));
        float3 _3023;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _2200 = ((_430 * 2.0) * _1490) - _347;
            bool _2204 = (Frame.featureFlags.x & 4u) != 0u;
            uint2 _2248;
            if (_2204)
            {
                uint2 _2222 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                _2248 = clusterCells._m0[_2222.x + (Frame.clusterDim.x * (_2222.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
            }
            else
            {
                _2248 = uint2(0u, min(Lights.lightInfo.x, 64u));
            }
            float3 _2250;
            _2250 = float3(0.0);
            float3 _2251;
            for (uint _2253 = 0u; _2253 < _2248.y; _2250 = _2251, _2253++)
            {
                uint _2260 = _2248.x + _2253;
                float4 _2290;
                float4 _2291;
                float4 _2292;
                float4 _2293;
                if (_2204)
                {
                    uint _2266 = 4u * clusterIndices._m0[_2260];
                    _2290 = clusterLights._m0[_2266];
                    _2291 = clusterLights._m0[_2266 + 1u];
                    _2292 = clusterLights._m0[_2266 + 2u];
                    _2293 = clusterLights._m0[_2266 + 3u];
                }
                else
                {
                    uint _2278 = 4u * _2260;
                    _2290 = Lights.lights[_2278];
                    _2291 = Lights.lights[_2278 + 1u];
                    _2292 = Lights.lights[_2278 + 2u];
                    _2293 = Lights.lights[_2278 + 3u];
                }
                uint _2295 = uint(_2293.y);
                bool _2296 = _2295 != 0u;
                float3 _2304;
                if (_2296)
                {
                    _2304 = _2292.xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _2304 = -_2290.xyz;
                }
                float3 _2305 = fast::normalize(_2304);
                float3 _2307 = fast::normalize(_2305 + _347);
                float _2309 = fast::clamp(dot(_430, _2305), 0.0, 1.0);
                float _2310 = dot(_430, _2307);
                float _2311 = fast::clamp(_2310, 0.0, 1.0);
                float _2331;
                if (_2296)
                {
                    float _2315 = length(_2304);
                    float _2330;
                    do
                    {
                        if (_2290.w <= 0.0)
                        {
                            _2330 = 1.0 / powr(_2315, 2.0);
                            break;
                        }
                        _2330 = precise::max(precise::min(1.0 - powr(_2315 / _2290.w, 4.0), 1.0), 0.0) / powr(_2315, 2.0);
                        break;
                    } while(false);
                    _2331 = _2330;
                }
                else
                {
                    _2331 = 1.0;
                }
                float _2355;
                if (_2295 == 2u)
                {
                    float _2354;
                    do
                    {
                        float _2343 = dot(fast::normalize(_2290.xyz), fast::normalize(-_2304));
                        if (_2343 > _2293.x)
                        {
                            if (_2343 < _2292.w)
                            {
                                float _2352 = (_2343 - _2293.x) / (_2292.w - _2293.x);
                                _2354 = _2352 * _2352;
                                break;
                            }
                            _2354 = 1.0;
                            break;
                        }
                        _2354 = 0.0;
                        break;
                    } while(false);
                    _2355 = _2354;
                }
                else
                {
                    _2355 = 1.0;
                }
                float3 _2360 = _2291.xyz * ((_2331 * _2355) * _2291.w);
                float3 _2361 = _2360 * _2309;
                float3 _2363 = _2361 * (_342.xyz * float3(0.3183098733425140380859375));
                float3 _2366 = _1391 * _1393;
                float3 _2368 = _1392 - _2366;
                float _2371 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_347, _2307), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _2378 = Lights.lightInfo.y != 0u;
                float3 _2453;
                if (_2378)
                {
                    float3 _2452;
                    if (_1426)
                    {
                        float _2384 = precise::max(_1489, 0.00202500005252659320831298828125);
                        float _2386 = mix(_2384, 1.0, _1470 * _1470);
                        float _2387 = precise::min(_2384, 1.0);
                        float _2408 = _2386 * _2387;
                        float3 _2412 = float3(_2387 * dot(_1468, _2307), _2386 * dot(_1469, _2307), _2408 * fast::clamp(_2310, 0.001000000047497451305389404296875, 1.0));
                        float _2414 = _2408 / dot(_2412, _2412);
                        _2452 = _2361 * float3(fast::clamp(0.5 / ((_2309 * length(float3(_2386 * dot(_1468, _347), _2387 * dot(_1469, _347), _1490))) + (_1490 * length(float3(_2386 * dot(_1468, _2305), _2387 * dot(_1469, _2305), _2309)))), 0.0, 1.0) * (((_2408 * _2414) * _2414) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _2424;
                        float _2421 = precise::max(_1489, 0.00202500005252659320831298828125);
                        float _2441;
                        do
                        {
                            _2424 = _2421 * _2421;
                            float _2426 = 1.0 - _2424;
                            float _2436 = (_2309 * sqrt(((_1491 * _1491) * _2426) + _2424)) + (_1491 * sqrt(((_2309 * _2309) * _2426) + _2424));
                            if (_2436 > 0.0)
                            {
                                _2441 = 0.5 / _2436;
                                break;
                            }
                            _2441 = 0.0;
                            break;
                        } while(false);
                        float _2445 = ((_2311 * _2311) * (_2424 - 1.0)) + 1.0;
                        _2452 = _2361 * float3(_2441 * (_2424 / ((3.1415927410125732421875 * _2445) * _2445)));
                    }
                    _2453 = _2452;
                }
                else
                {
                    _2453 = float3(0.0);
                }
                float3 _2454 = (_342.xyz + (_1895 * _2371)) * _2453;
                float3 _2455 = mix(_2363, _2453, _2366 + (_2368 * _2371));
                float3 _2471;
                float3 _2472;
                if (_1395)
                {
                    float3 _2459 = float3(_1767);
                    _2471 = mix(_2455, (_2363 * (1.0 - precise::max(_1766.x, precise::max(_1766.y, _1766.z)))) + (_1766 * _2453), _2459);
                    _2472 = mix(_2454, _2453 * _1765, _2459);
                }
                else
                {
                    _2471 = _2455;
                    _2472 = _2454;
                }
                float3 _2588;
                float3 _2589;
                if (_2012)
                {
                    float3 _2476 = fast::normalize(_2305 + _2200);
                    float _2477 = dot(_430, _2200);
                    float _2478 = fast::clamp(_2477, 0.0, 1.0);
                    float _2479 = dot(_430, _2476);
                    float _2480 = fast::clamp(_2479, 0.0, 1.0);
                    float _2486 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_2200, _2476), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _2565;
                    if (_2378)
                    {
                        float3 _2564;
                        if (_1426)
                        {
                            float _2496 = precise::max(_1489, 0.00202500005252659320831298828125);
                            float _2498 = mix(_2496, 1.0, _1470 * _1470);
                            float _2499 = precise::min(_2496, 1.0);
                            float _2520 = _2498 * _2499;
                            float3 _2524 = float3(_2499 * dot(_1468, _2476), _2498 * dot(_1469, _2476), _2520 * fast::clamp(_2479, 0.001000000047497451305389404296875, 1.0));
                            float _2526 = _2520 / dot(_2524, _2524);
                            _2564 = _2361 * float3(fast::clamp(0.5 / ((_2309 * length(float3(_2498 * dot(_1468, _2200), _2499 * dot(_1469, _2200), _2477))) + (_2477 * length(float3(_2498 * dot(_1468, _2305), _2499 * dot(_1469, _2305), _2309)))), 0.0, 1.0) * (((_2520 * _2526) * _2526) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _2536;
                            float _2533 = precise::max(_1489, 0.00202500005252659320831298828125);
                            float _2553;
                            do
                            {
                                _2536 = _2533 * _2533;
                                float _2538 = 1.0 - _2536;
                                float _2548 = (_2309 * sqrt(((_2478 * _2478) * _2538) + _2536)) + (_2478 * sqrt(((_2309 * _2309) * _2538) + _2536));
                                if (_2548 > 0.0)
                                {
                                    _2553 = 0.5 / _2548;
                                    break;
                                }
                                _2553 = 0.0;
                                break;
                            } while(false);
                            float _2557 = ((_2480 * _2480) * (_2536 - 1.0)) + 1.0;
                            _2564 = _2361 * float3(_2553 * (_2536 / ((3.1415927410125732421875 * _2557) * _2557)));
                        }
                        _2565 = _2564;
                    }
                    else
                    {
                        _2565 = float3(0.0);
                    }
                    float3 _2566 = (_342.xyz + (_1895 * _2486)) * _2565;
                    float3 _2567 = mix(_2363, _2565, _2366 + (_2368 * _2486));
                    float3 _2583;
                    float3 _2584;
                    if (_1395)
                    {
                        float3 _2571 = float3(_1767);
                        _2583 = mix(_2567, (_2363 * (1.0 - precise::max(_1766.x, precise::max(_1766.y, _1766.z)))) + (_1766 * _2565), _2571);
                        _2584 = mix(_2566, _2565 * _1765, _2571);
                    }
                    else
                    {
                        _2583 = _2567;
                        _2584 = _2566;
                    }
                    float3 _2585 = float3(_1486);
                    _2588 = mix(_2472, _2584, _2585);
                    _2589 = mix(_2471, _2583, _2585);
                }
                else
                {
                    _2588 = _2472;
                    _2589 = _2471;
                }
                float3 _2631;
                if (_1303)
                {
                    float _2602;
                    float _2593 = fast::clamp(dot(_1356, _2305), 0.0, 1.0);
                    float _2595 = fast::clamp(dot(_1356, _347), 0.0, 1.0);
                    float _2597 = fast::clamp(dot(_1356, _2307), 0.0, 1.0);
                    float _2599 = precise::max(_1357 * _1357, 0.00202500005252659320831298828125);
                    float _2619;
                    do
                    {
                        _2602 = _2599 * _2599;
                        float _2604 = 1.0 - _2602;
                        float _2614 = (_2593 * sqrt(((_2595 * _2595) * _2604) + _2602)) + (_2595 * sqrt(((_2593 * _2593) * _2604) + _2602));
                        if (_2614 > 0.0)
                        {
                            _2619 = 0.5 / _2614;
                            break;
                        }
                        _2619 = 0.0;
                        break;
                    } while(false);
                    float _2623 = ((_2597 * _2597) * (_2602 - 1.0)) + 1.0;
                    _2631 = _2360 * (float3(_2619 * (_2602 / ((3.1415927410125732421875 * _2623) * _2623))) * _2593);
                }
                else
                {
                    _2631 = float3(0.0);
                }
                float _2770;
                float3 _2771;
                if (_1276)
                {
                    float _2634 = precise::max(_1300, 9.9999999747524270787835121154785e-07);
                    float _2635 = _2634 * _2634;
                    float _2689;
                    do
                    {
                        if (abs(_1491) < 0.5)
                        {
                            float _2650 = 1.0 - _2635;
                            float _2651 = _2650 * _2650;
                            _2689 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2651) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2651) * powr(_1491, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2651))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2651) * _1491)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2651));
                            break;
                        }
                        float _2665 = 1.0 - _2635;
                        float _2666 = _2665 * _2665;
                        float _2667 = mix(21.5473003387451171875, 25.3244991302490234375, _2666);
                        float _2668 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2666);
                        float _2669 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2666);
                        float _2670 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2666);
                        float _2671 = mix(-4.320539951324462890625, -4.859670162200927734375, _2666);
                        _2689 = exp((2.0 * (((_2667 / (1.0 + (_2668 * powr(0.5, _2669)))) + (_2670 * 0.5)) + _2671)) - (((_2667 / (1.0 + (_2668 * powr(_1883, _2669)))) + (_2670 * _1883)) + _2671));
                        break;
                    } while(false);
                    float _2737;
                    do
                    {
                        if (abs(_2309) < 0.5)
                        {
                            float _2697 = 1.0 - _2635;
                            float _2698 = _2697 * _2697;
                            _2737 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2698) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2698) * powr(_2309, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2698))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2698) * _2309)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2698));
                            break;
                        }
                        float _2712 = 1.0 - _2635;
                        float _2713 = _2712 * _2712;
                        float _2714 = mix(21.5473003387451171875, 25.3244991302490234375, _2713);
                        float _2715 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2713);
                        float _2716 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2713);
                        float _2717 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2713);
                        float _2718 = mix(-4.320539951324462890625, -4.859670162200927734375, _2713);
                        float _2727 = 1.0 - _2309;
                        _2737 = exp((2.0 * (((_2714 / (1.0 + (_2715 * powr(0.5, _2716)))) + (_2717 * 0.5)) + _2718)) - (((_2714 / (1.0 + (_2715 * powr(_2727, _2716)))) + (_2717 * _2727)) + _2718));
                        break;
                    } while(false);
                    float _2752 = precise::max(precise::max(_1301.x, _1301.y), _1301.z);
                    _2770 = precise::min(1.0 - (_2752 * sheenELutTexture.sample(brdfLutSampler, float2(_1491, _1300), level(0.0)).x), 1.0 - (_2752 * sheenELutTexture.sample(brdfLutSampler, float2(_2309, _1300), level(0.0)).x));
                    _2771 = _2360 * (((_1301 * (((2.0 + (1.0 / _2635)) * powr(1.0 - (_2311 * _2311), 0.5 / _2635)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _2689) + _2737) * ((4.0 * _1491) * _2309)), 0.0, 1.0)) * _2309);
                }
                else
                {
                    _2770 = 1.0;
                    _2771 = float3(0.0);
                }
                uint _2779 = uint(precise::max(_2293.z, 0.0));
                uint _2782 = uint(precise::max(_2293.w, 1.0));
                bool _2783 = _2293.z >= 0.0;
                uint _2850;
                bool _2851;
                if (_2295 == 0u)
                {
                    float _2792 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2794;
                    bool _2797;
                    _2794 = _2779;
                    _2797 = false;
                    bool _2798;
                    uint _2795;
                    for (uint _2799 = 0u; _2799 < _2782; _2794 = _2795, _2797 = _2798, _2799++)
                    {
                        bool _2804 = !_2797;
                        bool _2811;
                        if (_2804)
                        {
                            _2811 = _2792 <= Shadows.shadowRects[_2779 + _2799].w;
                        }
                        else
                        {
                            _2811 = false;
                        }
                        if (_2811)
                        {
                            _2795 = _2779 + _2799;
                        }
                        else
                        {
                            _2795 = _2794;
                        }
                        _2798 = _2804 ? _2811 : true;
                    }
                    _2850 = _2794;
                    _2851 = _2783 ? _2797 : false;
                }
                else
                {
                    uint _2849;
                    if (_2295 == 1u)
                    {
                        float3 _2820 = in.in_var_WORLD_POSITION - _2292.xyz;
                        float3 _2821 = abs(_2820);
                        float _2831 = _2821.x;
                        float _2832 = _2821.y;
                        bool _2838;
                        if (_2831 >= _2832)
                        {
                            _2838 = _2831 >= _2821.z;
                        }
                        else
                        {
                            _2838 = false;
                        }
                        uint _2845;
                        if (_2838)
                        {
                            _2845 = (_2820.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _2845 = (_2832 >= _2821.z) ? ((_2820.y >= 0.0) ? 2u : 3u) : ((_2820.z >= 0.0) ? 4u : 5u);
                        }
                        _2849 = _2779 + min(_2845, (_2782 - 1u));
                    }
                    else
                    {
                        _2849 = _2779;
                    }
                    _2850 = _2849;
                    _2851 = _2783;
                }
                float _3020;
                if (_2851)
                {
                    bool _2859 = Shadows.shadowParams[_2850].y > 0.5;
                    float _2869;
                    if (_2859)
                    {
                        _2869 = Shadows.shadowParams[_2850].x * precise::max(length(in.in_var_WORLD_POSITION - _2292.xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _2869 = Shadows.shadowParams[_2850].x;
                    }
                    float4 _2881 = Shadows.shadowMatrices[_2850] * float4(in.in_var_WORLD_POSITION + (_380 * (Lights.shadowInfo.x * _2869)), 1.0);
                    float _2883 = _2881.w;
                    float3 _2887 = _2881.xyz / float3(precise::max(abs(_2883), 9.9999996826552253889678874634872e-21));
                    bool _2893;
                    if (_2883 > 0.0)
                    {
                        _2893 = _2887.z >= 0.0;
                    }
                    else
                    {
                        _2893 = false;
                    }
                    bool _2898;
                    if (_2893)
                    {
                        _2898 = _2887.z <= 1.0;
                    }
                    else
                    {
                        _2898 = false;
                    }
                    bool _2904;
                    if (_2898)
                    {
                        _2904 = abs(_2887.x) <= 1.0;
                    }
                    else
                    {
                        _2904 = false;
                    }
                    bool _2910;
                    if (_2904)
                    {
                        _2910 = abs(_2887.y) <= 1.0;
                    }
                    else
                    {
                        _2910 = false;
                    }
                    float _2912 = fast::clamp(_2887.z, 0.0, 1.0);
                    float _2930;
                    do
                    {
                        if (_2859)
                        {
                            float _2919 = Shadows.shadowParams[_2850].z - Shadows.shadowParams[_2850].w;
                            _2930 = ((Shadows.shadowParams[_2850].z * Shadows.shadowParams[_2850].w) / _2919) / (_2912 + (Shadows.shadowParams[_2850].w / _2919));
                            break;
                        }
                        _2930 = Shadows.shadowParams[_2850].z + (_2912 * (Shadows.shadowParams[_2850].w - Shadows.shadowParams[_2850].z));
                        break;
                    } while(false);
                    float _2934 = _2930 - (Lights.shadowInfo.y * _2869);
                    int2 _2948 = int2(Shadows.shadowRects[_2850].xy);
                    int2 _2952 = (_2948 + int2(Shadows.shadowRects[_2850].zz)) - int2(1);
                    int2 _2955 = clamp(int2(floor(Shadows.shadowRects[_2850].xy + (float2(fast::clamp((_2887.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2887.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2850].z))), _2948, _2952);
                    int _2959 = int(Lights.lightInfo.z != 0u);
                    int _2960 = -_2959;
                    float _2962;
                    float _2965;
                    _2962 = 0.0;
                    _2965 = 0.0;
                    float _2963;
                    float _2966;
                    for (int _2967 = _2960; _2967 <= _2959; _2962 = _2963, _2965 = _2966, _2967++)
                    {
                        _2963 = _2962;
                        _2966 = _2965;
                        float _2973;
                        float _2975;
                        for (int _2976 = _2960; _2976 <= _2959; _2963 = _2973, _2966 = _2975, _2976++)
                        {
                            float4 _2993 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_2955 + int2(_2976, _2967), _2948, _2952)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _2994 = _2993.x;
                            float _3012;
                            do
                            {
                                if (_2859)
                                {
                                    float _3001 = Shadows.shadowParams[_2850].z - Shadows.shadowParams[_2850].w;
                                    _3012 = ((Shadows.shadowParams[_2850].z * Shadows.shadowParams[_2850].w) / _3001) / (_2994 + (Shadows.shadowParams[_2850].w / _3001));
                                    break;
                                }
                                _3012 = Shadows.shadowParams[_2850].z + (_2994 * (Shadows.shadowParams[_2850].w - Shadows.shadowParams[_2850].z));
                                break;
                            } while(false);
                            _2975 = _2966 + float(_3012 >= _2934);
                            _2973 = _2963 + 1.0;
                        }
                    }
                    float _3019;
                    if (_2910)
                    {
                        _3019 = _2965 / _2962;
                    }
                    else
                    {
                        _3019 = 1.0;
                    }
                    _3020 = _3019;
                }
                else
                {
                    _3020 = 1.0;
                }
                _2251 = _2250 + (mix(_2771 + (mix(_2589, _2588, _2180) * _2770), _2631, _2184) * _3020);
            }
            _3023 = _2191 + _2250;
        }
        else
        {
            _3023 = _2191;
        }
        float2 _3030 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _3045 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _3030) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _3030) + Material.uvTransform[9u].z));
        float3 _3053 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _3045.xyz;
        float3 _3062;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _3062 = _3053 + _342.xyz;
        }
        else
        {
            _3062 = (_3053 * (float3(1.0) - _2184)) + _3023;
        }
        float4 _3073;
        if (Material.materialFlags.x == 1u)
        {
            if (_342.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _3072;
            _3072.w = 1.0;
            _3073 = _3072;
        }
        else
        {
            _3073 = _342;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _3160 = float4(_3062, _3073.w);
            break;
        }
        float3 _3090 = _3062 * Frame.iblParams.x;
        float3 _3149;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _3133;
            do
            {
                float _3101 = precise::min(_3090.x, precise::min(_3090.y, _3090.z));
                float _3109;
                if (_3101 < 0.07999999821186065673828125)
                {
                    _3109 = _3101 - ((6.25 * _3101) * _3101);
                }
                else
                {
                    _3109 = 0.039999999105930328369140625;
                }
                float3 _3111 = _3090 - float3(_3109);
                float _3116 = precise::max(_3111.x, precise::max(_3111.y, _3111.z));
                if (_3116 < 0.7599999904632568359375)
                {
                    _3133 = _3111;
                    break;
                }
                float _3122 = 1.0 - (0.0576000027358531951904296875 / (_3116 + (-0.519999980926513671875)));
                _3133 = mix(_3111 * (_3122 / _3116), float3(1.0) * _3122, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_3116 - _3122)) + 1.0))));
                break;
            } while(false);
            _3149 = _3133;
        }
        else
        {
            float3 _3148;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _3137 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _3090;
                _3148 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_3137 * (_3137 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_3137 * ((_3137 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _3148 = _3090;
            }
            _3149 = _3148;
        }
        float3 _3154;
        if (Frame.frameFlags.x != 0u)
        {
            _3154 = powr(_3149, float3(0.454545438289642333984375));
        }
        else
        {
            _3154 = _3149;
        }
        _3160 = float4(_3154, _3073.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _3160;
    return out;
}

