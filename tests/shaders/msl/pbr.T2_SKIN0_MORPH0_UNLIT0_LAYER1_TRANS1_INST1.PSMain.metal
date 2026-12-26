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

constant float4 _325 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], const device type_StructuredBuffer_v4float& clusterLights [[buffer(3)]], const device type_StructuredBuffer_v2uint& clusterCells [[buffer(4)]], const device type_StructuredBuffer_uint& clusterIndices [[buffer(5)]], constant type_Material& Material [[buffer(6)]], constant type_MaterialExt& MaterialExt [[buffer(7)]], constant type_Object& Object [[buffer(8)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> transmissionFramebufferTexture [[texture(7)]], texture2d<float> shadowAtlasOpaque [[texture(8)]], texture2d<float> ssaoTexture [[texture(9)]], texture2d<float> baseColorTexture [[texture(10)]], texture2d<float> metallicRoughnessTexture [[texture(11)]], texture2d<float> normalTexture [[texture(12)]], texture2d<float> occlusionTexture [[texture(13)]], texture2d<float> emissiveTexture [[texture(14)]], texture2d<float> clearcoatTexture [[texture(15)]], texture2d<float> clearcoatRoughnessTexture [[texture(16)]], texture2d<float> clearcoatNormalTexture [[texture(17)]], texture2d<float> sheenColorTexture [[texture(18)]], texture2d<float> sheenRoughnessTexture [[texture(19)]], texture2d<float> specularTexture [[texture(20)]], texture2d<float> specularColorTexture [[texture(21)]], texture2d<float> iridescenceTexture [[texture(22)]], texture2d<float> iridescenceThicknessTexture [[texture(23)]], texture2d<float> anisotropyTexture [[texture(24)]], texture2d<float> transmissionTexture [[texture(25)]], texture2d<float> thicknessTexture [[texture(26)]], texture2d<float> diffuseTransmissionTexture [[texture(27)]], texture2d<float> diffuseTransmissionColorTexture [[texture(28)]], texture2d<float> retroreflectionTexture [[texture(29)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler clearcoatSampler [[sampler(9)]], sampler sheenSampler [[sampler(10)]], sampler specularSampler [[sampler(11)]], sampler iridescenceSampler [[sampler(12)]], sampler anisotropySampler [[sampler(13)]], sampler transmissionSampler [[sampler(14)]], sampler diffuseTransmissionSampler [[sampler(15)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _4849;
    do
    {
        float2 _351 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _366 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _351) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _351) + Material.uvTransform[1u].z));
        float4 _368 = (Material.baseColorFactor * _366) * in.in_var_COLOR0;
        float4 _375;
        if (Material.materialFlags.x == 0u)
        {
            float4 _374 = _368;
            _374.w = 1.0;
            _375 = _374;
        }
        else
        {
            _375 = _368;
        }
        float3 _379 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _380 = fast::normalize(_379);
        float3 _381 = fast::normalize(in.in_var_TANGENT);
        float3 _382 = fast::normalize(in.in_var_BINORMAL);
        float3 _383 = fast::normalize(in.in_var_NORMAL);
        float3 _384 = dfdx(in.in_var_WORLD_POSITION);
        float3 _385 = dfdy(in.in_var_WORLD_POSITION);
        float3 _386 = cross(_384, _385);
        float3 _404;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _403;
            if (dot(_386, _386) > 1.0000000031710768509710513471353e-30)
            {
                float3 _395 = fast::normalize(_386);
                float3 _402;
                if (dot(_395, _379) < 0.0)
                {
                    _402 = -_395;
                }
                else
                {
                    _402 = _395;
                }
                _403 = _402;
            }
            else
            {
                _403 = _383;
            }
            _404 = _403;
        }
        else
        {
            _404 = _383;
        }
        float3 _411;
        float3 _412;
        float3 _413;
        if (!gl_FrontFacing)
        {
            _411 = -_382;
            _412 = -_381;
            _413 = -_404;
        }
        else
        {
            _411 = _382;
            _412 = _381;
            _413 = _404;
        }
        float2 _420 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _435 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _420) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _420) + Material.uvTransform[5u].z));
        bool _444;
        if (Material.materialFlags.z != 0u)
        {
            _444 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _444 = false;
        }
        float3 _463;
        if (_444)
        {
            float3 _453 = fast::normalize(((_435.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _463 = fast::normalize(((_412 * _453.x) + (_411 * _453.y)) + (_413 * _453.z));
        }
        else
        {
            _463 = _413;
        }
        float2 _470 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _485 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _470) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _470) + Material.uvTransform[3u].z));
        float2 _501 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _514 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _501) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _501) + MaterialExt.uvTransformExt[1u].z);
        bool _517 = MaterialExt.extFlags.z == 0u;
        float4 _582;
        if (_517)
        {
            _582 = clearcoatTexture.sample(clearcoatSampler, _514);
        }
        else
        {
            uint _521 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _529;
            if (_521 == 0u)
            {
                _529 = clearcoatTexture.sample(clearcoatSampler, _514);
            }
            else
            {
                _529 = float4(0.0);
            }
            float4 _537;
            if (_521 == 1u)
            {
                _537 = clearcoatTexture.sample(sheenSampler, _514);
            }
            else
            {
                _537 = _529;
            }
            float4 _545;
            if (_521 == 2u)
            {
                _545 = clearcoatTexture.sample(specularSampler, _514);
            }
            else
            {
                _545 = _537;
            }
            float4 _553;
            if (_521 == 3u)
            {
                _553 = clearcoatTexture.sample(iridescenceSampler, _514);
            }
            else
            {
                _553 = _545;
            }
            float4 _561;
            if (_521 == 4u)
            {
                _561 = clearcoatTexture.sample(anisotropySampler, _514);
            }
            else
            {
                _561 = _553;
            }
            float4 _569;
            if (_521 == 5u)
            {
                _569 = clearcoatTexture.sample(transmissionSampler, _514);
            }
            else
            {
                _569 = _561;
            }
            float4 _577;
            if (_521 == 6u)
            {
                _577 = clearcoatTexture.sample(diffuseTransmissionSampler, _514);
            }
            else
            {
                _577 = _569;
            }
            _582 = _577;
        }
        float2 _588 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _601 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _588) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _588) + MaterialExt.uvTransformExt[3u].z);
        float4 _666;
        if (_517)
        {
            _666 = clearcoatRoughnessTexture.sample(clearcoatSampler, _601);
        }
        else
        {
            uint _605 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _613;
            if (_605 == 0u)
            {
                _613 = clearcoatRoughnessTexture.sample(clearcoatSampler, _601);
            }
            else
            {
                _613 = float4(0.0);
            }
            float4 _621;
            if (_605 == 1u)
            {
                _621 = clearcoatRoughnessTexture.sample(sheenSampler, _601);
            }
            else
            {
                _621 = _613;
            }
            float4 _629;
            if (_605 == 2u)
            {
                _629 = clearcoatRoughnessTexture.sample(specularSampler, _601);
            }
            else
            {
                _629 = _621;
            }
            float4 _637;
            if (_605 == 3u)
            {
                _637 = clearcoatRoughnessTexture.sample(iridescenceSampler, _601);
            }
            else
            {
                _637 = _629;
            }
            float4 _645;
            if (_605 == 4u)
            {
                _645 = clearcoatRoughnessTexture.sample(anisotropySampler, _601);
            }
            else
            {
                _645 = _637;
            }
            float4 _653;
            if (_605 == 5u)
            {
                _653 = clearcoatRoughnessTexture.sample(transmissionSampler, _601);
            }
            else
            {
                _653 = _645;
            }
            float4 _661;
            if (_605 == 6u)
            {
                _661 = clearcoatRoughnessTexture.sample(diffuseTransmissionSampler, _601);
            }
            else
            {
                _661 = _653;
            }
            _666 = _661;
        }
        float2 _672 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _685 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _672) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _672) + MaterialExt.uvTransformExt[5u].z);
        float4 _750;
        if (_517)
        {
            _750 = clearcoatNormalTexture.sample(clearcoatSampler, _685);
        }
        else
        {
            uint _689 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _697;
            if (_689 == 0u)
            {
                _697 = clearcoatNormalTexture.sample(clearcoatSampler, _685);
            }
            else
            {
                _697 = float4(0.0);
            }
            float4 _705;
            if (_689 == 1u)
            {
                _705 = clearcoatNormalTexture.sample(sheenSampler, _685);
            }
            else
            {
                _705 = _697;
            }
            float4 _713;
            if (_689 == 2u)
            {
                _713 = clearcoatNormalTexture.sample(specularSampler, _685);
            }
            else
            {
                _713 = _705;
            }
            float4 _721;
            if (_689 == 3u)
            {
                _721 = clearcoatNormalTexture.sample(iridescenceSampler, _685);
            }
            else
            {
                _721 = _713;
            }
            float4 _729;
            if (_689 == 4u)
            {
                _729 = clearcoatNormalTexture.sample(anisotropySampler, _685);
            }
            else
            {
                _729 = _721;
            }
            float4 _737;
            if (_689 == 5u)
            {
                _737 = clearcoatNormalTexture.sample(transmissionSampler, _685);
            }
            else
            {
                _737 = _729;
            }
            float4 _745;
            if (_689 == 6u)
            {
                _745 = clearcoatNormalTexture.sample(diffuseTransmissionSampler, _685);
            }
            else
            {
                _745 = _737;
            }
            _750 = _745;
        }
        float2 _756 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _769 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _756) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _756) + MaterialExt.uvTransformExt[7u].z);
        float4 _834;
        if (_517)
        {
            _834 = sheenColorTexture.sample(sheenSampler, _769);
        }
        else
        {
            uint _773 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _781;
            if (_773 == 0u)
            {
                _781 = sheenColorTexture.sample(clearcoatSampler, _769);
            }
            else
            {
                _781 = float4(0.0);
            }
            float4 _789;
            if (_773 == 1u)
            {
                _789 = sheenColorTexture.sample(sheenSampler, _769);
            }
            else
            {
                _789 = _781;
            }
            float4 _797;
            if (_773 == 2u)
            {
                _797 = sheenColorTexture.sample(specularSampler, _769);
            }
            else
            {
                _797 = _789;
            }
            float4 _805;
            if (_773 == 3u)
            {
                _805 = sheenColorTexture.sample(iridescenceSampler, _769);
            }
            else
            {
                _805 = _797;
            }
            float4 _813;
            if (_773 == 4u)
            {
                _813 = sheenColorTexture.sample(anisotropySampler, _769);
            }
            else
            {
                _813 = _805;
            }
            float4 _821;
            if (_773 == 5u)
            {
                _821 = sheenColorTexture.sample(transmissionSampler, _769);
            }
            else
            {
                _821 = _813;
            }
            float4 _829;
            if (_773 == 6u)
            {
                _829 = sheenColorTexture.sample(diffuseTransmissionSampler, _769);
            }
            else
            {
                _829 = _821;
            }
            _834 = _829;
        }
        float2 _840 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _853 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _840) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _840) + MaterialExt.uvTransformExt[9u].z);
        float4 _918;
        if (_517)
        {
            _918 = sheenRoughnessTexture.sample(sheenSampler, _853);
        }
        else
        {
            uint _857 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _865;
            if (_857 == 0u)
            {
                _865 = sheenRoughnessTexture.sample(clearcoatSampler, _853);
            }
            else
            {
                _865 = float4(0.0);
            }
            float4 _873;
            if (_857 == 1u)
            {
                _873 = sheenRoughnessTexture.sample(sheenSampler, _853);
            }
            else
            {
                _873 = _865;
            }
            float4 _881;
            if (_857 == 2u)
            {
                _881 = sheenRoughnessTexture.sample(specularSampler, _853);
            }
            else
            {
                _881 = _873;
            }
            float4 _889;
            if (_857 == 3u)
            {
                _889 = sheenRoughnessTexture.sample(iridescenceSampler, _853);
            }
            else
            {
                _889 = _881;
            }
            float4 _897;
            if (_857 == 4u)
            {
                _897 = sheenRoughnessTexture.sample(anisotropySampler, _853);
            }
            else
            {
                _897 = _889;
            }
            float4 _905;
            if (_857 == 5u)
            {
                _905 = sheenRoughnessTexture.sample(transmissionSampler, _853);
            }
            else
            {
                _905 = _897;
            }
            float4 _913;
            if (_857 == 6u)
            {
                _913 = sheenRoughnessTexture.sample(diffuseTransmissionSampler, _853);
            }
            else
            {
                _913 = _905;
            }
            _918 = _913;
        }
        float2 _924 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _937 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _924) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _924) + MaterialExt.uvTransformExt[11u].z);
        float4 _1002;
        if (_517)
        {
            _1002 = specularTexture.sample(specularSampler, _937);
        }
        else
        {
            uint _941 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _949;
            if (_941 == 0u)
            {
                _949 = specularTexture.sample(clearcoatSampler, _937);
            }
            else
            {
                _949 = float4(0.0);
            }
            float4 _957;
            if (_941 == 1u)
            {
                _957 = specularTexture.sample(sheenSampler, _937);
            }
            else
            {
                _957 = _949;
            }
            float4 _965;
            if (_941 == 2u)
            {
                _965 = specularTexture.sample(specularSampler, _937);
            }
            else
            {
                _965 = _957;
            }
            float4 _973;
            if (_941 == 3u)
            {
                _973 = specularTexture.sample(iridescenceSampler, _937);
            }
            else
            {
                _973 = _965;
            }
            float4 _981;
            if (_941 == 4u)
            {
                _981 = specularTexture.sample(anisotropySampler, _937);
            }
            else
            {
                _981 = _973;
            }
            float4 _989;
            if (_941 == 5u)
            {
                _989 = specularTexture.sample(transmissionSampler, _937);
            }
            else
            {
                _989 = _981;
            }
            float4 _997;
            if (_941 == 6u)
            {
                _997 = specularTexture.sample(diffuseTransmissionSampler, _937);
            }
            else
            {
                _997 = _989;
            }
            _1002 = _997;
        }
        float2 _1008 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _1021 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _1008) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _1008) + MaterialExt.uvTransformExt[13u].z);
        float4 _1086;
        if (_517)
        {
            _1086 = specularColorTexture.sample(specularSampler, _1021);
        }
        else
        {
            uint _1025 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _1033;
            if (_1025 == 0u)
            {
                _1033 = specularColorTexture.sample(clearcoatSampler, _1021);
            }
            else
            {
                _1033 = float4(0.0);
            }
            float4 _1041;
            if (_1025 == 1u)
            {
                _1041 = specularColorTexture.sample(sheenSampler, _1021);
            }
            else
            {
                _1041 = _1033;
            }
            float4 _1049;
            if (_1025 == 2u)
            {
                _1049 = specularColorTexture.sample(specularSampler, _1021);
            }
            else
            {
                _1049 = _1041;
            }
            float4 _1057;
            if (_1025 == 3u)
            {
                _1057 = specularColorTexture.sample(iridescenceSampler, _1021);
            }
            else
            {
                _1057 = _1049;
            }
            float4 _1065;
            if (_1025 == 4u)
            {
                _1065 = specularColorTexture.sample(anisotropySampler, _1021);
            }
            else
            {
                _1065 = _1057;
            }
            float4 _1073;
            if (_1025 == 5u)
            {
                _1073 = specularColorTexture.sample(transmissionSampler, _1021);
            }
            else
            {
                _1073 = _1065;
            }
            float4 _1081;
            if (_1025 == 6u)
            {
                _1081 = specularColorTexture.sample(diffuseTransmissionSampler, _1021);
            }
            else
            {
                _1081 = _1073;
            }
            _1086 = _1081;
        }
        float2 _1092 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _1105 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _1092) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _1092) + MaterialExt.uvTransformExt[15u].z);
        float4 _1170;
        if (_517)
        {
            _1170 = iridescenceTexture.sample(iridescenceSampler, _1105);
        }
        else
        {
            uint _1109 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _1117;
            if (_1109 == 0u)
            {
                _1117 = iridescenceTexture.sample(clearcoatSampler, _1105);
            }
            else
            {
                _1117 = float4(0.0);
            }
            float4 _1125;
            if (_1109 == 1u)
            {
                _1125 = iridescenceTexture.sample(sheenSampler, _1105);
            }
            else
            {
                _1125 = _1117;
            }
            float4 _1133;
            if (_1109 == 2u)
            {
                _1133 = iridescenceTexture.sample(specularSampler, _1105);
            }
            else
            {
                _1133 = _1125;
            }
            float4 _1141;
            if (_1109 == 3u)
            {
                _1141 = iridescenceTexture.sample(iridescenceSampler, _1105);
            }
            else
            {
                _1141 = _1133;
            }
            float4 _1149;
            if (_1109 == 4u)
            {
                _1149 = iridescenceTexture.sample(anisotropySampler, _1105);
            }
            else
            {
                _1149 = _1141;
            }
            float4 _1157;
            if (_1109 == 5u)
            {
                _1157 = iridescenceTexture.sample(transmissionSampler, _1105);
            }
            else
            {
                _1157 = _1149;
            }
            float4 _1165;
            if (_1109 == 6u)
            {
                _1165 = iridescenceTexture.sample(diffuseTransmissionSampler, _1105);
            }
            else
            {
                _1165 = _1157;
            }
            _1170 = _1165;
        }
        float2 _1176 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1189 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _1176) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _1176) + MaterialExt.uvTransformExt[17u].z);
        float4 _1254;
        if (_517)
        {
            _1254 = iridescenceThicknessTexture.sample(iridescenceSampler, _1189);
        }
        else
        {
            uint _1193 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1201;
            if (_1193 == 0u)
            {
                _1201 = iridescenceThicknessTexture.sample(clearcoatSampler, _1189);
            }
            else
            {
                _1201 = float4(0.0);
            }
            float4 _1209;
            if (_1193 == 1u)
            {
                _1209 = iridescenceThicknessTexture.sample(sheenSampler, _1189);
            }
            else
            {
                _1209 = _1201;
            }
            float4 _1217;
            if (_1193 == 2u)
            {
                _1217 = iridescenceThicknessTexture.sample(specularSampler, _1189);
            }
            else
            {
                _1217 = _1209;
            }
            float4 _1225;
            if (_1193 == 3u)
            {
                _1225 = iridescenceThicknessTexture.sample(iridescenceSampler, _1189);
            }
            else
            {
                _1225 = _1217;
            }
            float4 _1233;
            if (_1193 == 4u)
            {
                _1233 = iridescenceThicknessTexture.sample(anisotropySampler, _1189);
            }
            else
            {
                _1233 = _1225;
            }
            float4 _1241;
            if (_1193 == 5u)
            {
                _1241 = iridescenceThicknessTexture.sample(transmissionSampler, _1189);
            }
            else
            {
                _1241 = _1233;
            }
            float4 _1249;
            if (_1193 == 6u)
            {
                _1249 = iridescenceThicknessTexture.sample(diffuseTransmissionSampler, _1189);
            }
            else
            {
                _1249 = _1241;
            }
            _1254 = _1249;
        }
        float2 _1260 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1273 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1260) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1260) + MaterialExt.uvTransformExt[19u].z);
        float4 _1338;
        if (_517)
        {
            _1338 = anisotropyTexture.sample(anisotropySampler, _1273);
        }
        else
        {
            uint _1277 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1285;
            if (_1277 == 0u)
            {
                _1285 = anisotropyTexture.sample(clearcoatSampler, _1273);
            }
            else
            {
                _1285 = float4(0.0);
            }
            float4 _1293;
            if (_1277 == 1u)
            {
                _1293 = anisotropyTexture.sample(sheenSampler, _1273);
            }
            else
            {
                _1293 = _1285;
            }
            float4 _1301;
            if (_1277 == 2u)
            {
                _1301 = anisotropyTexture.sample(specularSampler, _1273);
            }
            else
            {
                _1301 = _1293;
            }
            float4 _1309;
            if (_1277 == 3u)
            {
                _1309 = anisotropyTexture.sample(iridescenceSampler, _1273);
            }
            else
            {
                _1309 = _1301;
            }
            float4 _1317;
            if (_1277 == 4u)
            {
                _1317 = anisotropyTexture.sample(anisotropySampler, _1273);
            }
            else
            {
                _1317 = _1309;
            }
            float4 _1325;
            if (_1277 == 5u)
            {
                _1325 = anisotropyTexture.sample(transmissionSampler, _1273);
            }
            else
            {
                _1325 = _1317;
            }
            float4 _1333;
            if (_1277 == 6u)
            {
                _1333 = anisotropyTexture.sample(diffuseTransmissionSampler, _1273);
            }
            else
            {
                _1333 = _1325;
            }
            _1338 = _1333;
        }
        float2 _1344 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1357 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1344) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1344) + MaterialExt.uvTransformExt[29u].z);
        float4 _1422;
        if (_517)
        {
            _1422 = retroreflectionTexture.sample(anisotropySampler, _1357);
        }
        else
        {
            uint _1361 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1369;
            if (_1361 == 0u)
            {
                _1369 = retroreflectionTexture.sample(clearcoatSampler, _1357);
            }
            else
            {
                _1369 = float4(0.0);
            }
            float4 _1377;
            if (_1361 == 1u)
            {
                _1377 = retroreflectionTexture.sample(sheenSampler, _1357);
            }
            else
            {
                _1377 = _1369;
            }
            float4 _1385;
            if (_1361 == 2u)
            {
                _1385 = retroreflectionTexture.sample(specularSampler, _1357);
            }
            else
            {
                _1385 = _1377;
            }
            float4 _1393;
            if (_1361 == 3u)
            {
                _1393 = retroreflectionTexture.sample(iridescenceSampler, _1357);
            }
            else
            {
                _1393 = _1385;
            }
            float4 _1401;
            if (_1361 == 4u)
            {
                _1401 = retroreflectionTexture.sample(anisotropySampler, _1357);
            }
            else
            {
                _1401 = _1393;
            }
            float4 _1409;
            if (_1361 == 5u)
            {
                _1409 = retroreflectionTexture.sample(transmissionSampler, _1357);
            }
            else
            {
                _1409 = _1401;
            }
            float4 _1417;
            if (_1361 == 6u)
            {
                _1417 = retroreflectionTexture.sample(diffuseTransmissionSampler, _1357);
            }
            else
            {
                _1417 = _1409;
            }
            _1422 = _1417;
        }
        float2 _1428 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _1441 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _1428) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _1428) + MaterialExt.uvTransformExt[21u].z);
        float4 _1506;
        if (_517)
        {
            _1506 = transmissionTexture.sample(transmissionSampler, _1441);
        }
        else
        {
            uint _1445 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _1453;
            if (_1445 == 0u)
            {
                _1453 = transmissionTexture.sample(clearcoatSampler, _1441);
            }
            else
            {
                _1453 = float4(0.0);
            }
            float4 _1461;
            if (_1445 == 1u)
            {
                _1461 = transmissionTexture.sample(sheenSampler, _1441);
            }
            else
            {
                _1461 = _1453;
            }
            float4 _1469;
            if (_1445 == 2u)
            {
                _1469 = transmissionTexture.sample(specularSampler, _1441);
            }
            else
            {
                _1469 = _1461;
            }
            float4 _1477;
            if (_1445 == 3u)
            {
                _1477 = transmissionTexture.sample(iridescenceSampler, _1441);
            }
            else
            {
                _1477 = _1469;
            }
            float4 _1485;
            if (_1445 == 4u)
            {
                _1485 = transmissionTexture.sample(anisotropySampler, _1441);
            }
            else
            {
                _1485 = _1477;
            }
            float4 _1493;
            if (_1445 == 5u)
            {
                _1493 = transmissionTexture.sample(transmissionSampler, _1441);
            }
            else
            {
                _1493 = _1485;
            }
            float4 _1501;
            if (_1445 == 6u)
            {
                _1501 = transmissionTexture.sample(diffuseTransmissionSampler, _1441);
            }
            else
            {
                _1501 = _1493;
            }
            _1506 = _1501;
        }
        float2 _1512 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _1525 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _1512) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _1512) + MaterialExt.uvTransformExt[23u].z);
        float4 _1590;
        if (_517)
        {
            _1590 = thicknessTexture.sample(transmissionSampler, _1525);
        }
        else
        {
            uint _1529 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _1537;
            if (_1529 == 0u)
            {
                _1537 = thicknessTexture.sample(clearcoatSampler, _1525);
            }
            else
            {
                _1537 = float4(0.0);
            }
            float4 _1545;
            if (_1529 == 1u)
            {
                _1545 = thicknessTexture.sample(sheenSampler, _1525);
            }
            else
            {
                _1545 = _1537;
            }
            float4 _1553;
            if (_1529 == 2u)
            {
                _1553 = thicknessTexture.sample(specularSampler, _1525);
            }
            else
            {
                _1553 = _1545;
            }
            float4 _1561;
            if (_1529 == 3u)
            {
                _1561 = thicknessTexture.sample(iridescenceSampler, _1525);
            }
            else
            {
                _1561 = _1553;
            }
            float4 _1569;
            if (_1529 == 4u)
            {
                _1569 = thicknessTexture.sample(anisotropySampler, _1525);
            }
            else
            {
                _1569 = _1561;
            }
            float4 _1577;
            if (_1529 == 5u)
            {
                _1577 = thicknessTexture.sample(transmissionSampler, _1525);
            }
            else
            {
                _1577 = _1569;
            }
            float4 _1585;
            if (_1529 == 6u)
            {
                _1585 = thicknessTexture.sample(diffuseTransmissionSampler, _1525);
            }
            else
            {
                _1585 = _1577;
            }
            _1590 = _1585;
        }
        float2 _1596 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _1609 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _1596) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _1596) + MaterialExt.uvTransformExt[25u].z);
        float4 _1674;
        if (_517)
        {
            _1674 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1609);
        }
        else
        {
            uint _1613 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _1621;
            if (_1613 == 0u)
            {
                _1621 = diffuseTransmissionTexture.sample(clearcoatSampler, _1609);
            }
            else
            {
                _1621 = float4(0.0);
            }
            float4 _1629;
            if (_1613 == 1u)
            {
                _1629 = diffuseTransmissionTexture.sample(sheenSampler, _1609);
            }
            else
            {
                _1629 = _1621;
            }
            float4 _1637;
            if (_1613 == 2u)
            {
                _1637 = diffuseTransmissionTexture.sample(specularSampler, _1609);
            }
            else
            {
                _1637 = _1629;
            }
            float4 _1645;
            if (_1613 == 3u)
            {
                _1645 = diffuseTransmissionTexture.sample(iridescenceSampler, _1609);
            }
            else
            {
                _1645 = _1637;
            }
            float4 _1653;
            if (_1613 == 4u)
            {
                _1653 = diffuseTransmissionTexture.sample(anisotropySampler, _1609);
            }
            else
            {
                _1653 = _1645;
            }
            float4 _1661;
            if (_1613 == 5u)
            {
                _1661 = diffuseTransmissionTexture.sample(transmissionSampler, _1609);
            }
            else
            {
                _1661 = _1653;
            }
            float4 _1669;
            if (_1613 == 6u)
            {
                _1669 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1609);
            }
            else
            {
                _1669 = _1661;
            }
            _1674 = _1669;
        }
        float2 _1680 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _1693 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _1680) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _1680) + MaterialExt.uvTransformExt[27u].z);
        float4 _1758;
        if (_517)
        {
            _1758 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1693);
        }
        else
        {
            uint _1697 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _1705;
            if (_1697 == 0u)
            {
                _1705 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _1693);
            }
            else
            {
                _1705 = float4(0.0);
            }
            float4 _1713;
            if (_1697 == 1u)
            {
                _1713 = diffuseTransmissionColorTexture.sample(sheenSampler, _1693);
            }
            else
            {
                _1713 = _1705;
            }
            float4 _1721;
            if (_1697 == 2u)
            {
                _1721 = diffuseTransmissionColorTexture.sample(specularSampler, _1693);
            }
            else
            {
                _1721 = _1713;
            }
            float4 _1729;
            if (_1697 == 3u)
            {
                _1729 = diffuseTransmissionColorTexture.sample(iridescenceSampler, _1693);
            }
            else
            {
                _1729 = _1721;
            }
            float4 _1737;
            if (_1697 == 4u)
            {
                _1737 = diffuseTransmissionColorTexture.sample(anisotropySampler, _1693);
            }
            else
            {
                _1737 = _1729;
            }
            float4 _1745;
            if (_1697 == 5u)
            {
                _1745 = diffuseTransmissionColorTexture.sample(transmissionSampler, _1693);
            }
            else
            {
                _1745 = _1737;
            }
            float4 _1753;
            if (_1697 == 6u)
            {
                _1753 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1693);
            }
            else
            {
                _1753 = _1745;
            }
            _1758 = _1753;
        }
        float2 _1765 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1780 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1765) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1765) + Material.uvTransform[7u].z));
        float _1781 = _1780.x;
        bool _1789;
        if ((Frame.featureFlags.x & 2u) != 0u)
        {
            _1789 = Material.materialFlags.x != 2u;
        }
        else
        {
            _1789 = false;
        }
        float _1803;
        if (_1789)
        {
            _1803 = precise::min(_1781, ssaoTexture.sample(shadowSampler, (gl_FragCoord.xy * Frame.aoScale.xy), level(0.0)).x);
        }
        else
        {
            _1803 = _1781;
        }
        float _1819;
        float3 _1820;
        if (Material.materialFlags2.x != 0u)
        {
            _1819 = Material.extParams0.y;
            _1820 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1819 = 1.5;
            _1820 = float3(0.039999999105930328369140625);
        }
        bool _1822 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1846;
        float3 _1847;
        if (_1822)
        {
            float3 _1838;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1838 = MaterialExt.sheen.xyz * _834.xyz;
            }
            else
            {
                _1838 = MaterialExt.sheen.xyz;
            }
            float _1845;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1845 = MaterialExt.sheen.w * _918.w;
            }
            else
            {
                _1845 = MaterialExt.sheen.w;
            }
            _1846 = _1845;
            _1847 = _1838;
        }
        else
        {
            _1846 = 0.0;
            _1847 = float3(0.0);
        }
        bool _1849 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1901;
        float3 _1902;
        float _1903;
        if (_1849)
        {
            float _1865;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1865 = MaterialExt.clearcoat.x * _582.x;
            }
            else
            {
                _1865 = MaterialExt.clearcoat.x;
            }
            float _1872;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1872 = MaterialExt.clearcoat.y * _666.y;
            }
            else
            {
                _1872 = MaterialExt.clearcoat.y;
            }
            float3 _1899;
            do
            {
                bool _1880;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1880 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1880 = false;
                }
                if (_1880)
                {
                    float3 _1890 = fast::normalize(((_750.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1899 = ((_412 * _1890.x) + (_411 * _1890.y)) + (_413 * _1890.z);
                    break;
                }
                _1899 = _413;
                break;
            } while(false);
            _1901 = _1865;
            _1902 = _1899;
            _1903 = fast::clamp(_1872, 0.0, 1.0);
        }
        else
        {
            _1901 = 0.0;
            _1902 = _413;
            _1903 = 0.0;
        }
        bool3 _1904 = bool3(_1849);
        float3 _1937;
        float3 _1938;
        float _1939;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1918;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1917 = float4(1.0);
                _1917.w = _1002.w;
                _1918 = _1917;
            }
            else
            {
                _1918 = float4(1.0);
            }
            float4 _1924;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1924 = float4(_1086.x, _1086.y, _1086.z, _1918.w);
            }
            else
            {
                _1924 = _1918;
            }
            float _1935 = MaterialExt.specular.w * _1924.w;
            _1937 = precise::min((_1820 * MaterialExt.specular.xyz) * _1924.xyz, float3(1.0));
            _1938 = float3(_1935);
            _1939 = _1935;
        }
        else
        {
            _1937 = _1820;
            _1938 = float3(1.0);
            _1939 = 1.0;
        }
        bool _1941 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _1963;
        float _1964;
        if (_1941)
        {
            float _1954;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _1954 = MaterialExt.transmission.x * _1506.x;
            }
            else
            {
                _1954 = MaterialExt.transmission.x;
            }
            float _1962;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _1962 = MaterialExt.transmission.y;
            }
            else
            {
                _1962 = 0.0;
            }
            _1963 = _1954;
            _1964 = _1962;
        }
        else
        {
            _1963 = 0.0;
            _1964 = 0.0;
        }
        bool _1966 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _1985;
        float3 _1986;
        float _1987;
        if (_1966)
        {
            float _1984;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _1984 = MaterialExt.transmission.z * _1590.y;
            }
            else
            {
                _1984 = MaterialExt.transmission.z;
            }
            _1985 = _1984;
            _1986 = MaterialExt.attenuation.xyz;
            _1987 = MaterialExt.transmission.w;
        }
        else
        {
            _1985 = 0.0;
            _1986 = float3(0.0);
            _1987 = 0.0;
        }
        bool _1989 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _2044;
        float3 _2045;
        float _2046;
        if (_1989)
        {
            float _2005;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _2005 = MaterialExt.diffuseTransmission.w * _1674.w;
            }
            else
            {
                _2005 = MaterialExt.diffuseTransmission.w;
            }
            float3 _2012;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _2012 = MaterialExt.diffuseTransmission.xyz * _1758.xyz;
            }
            else
            {
                _2012 = MaterialExt.diffuseTransmission.xyz;
            }
            float _2043;
            if (_1966)
            {
                _2043 = (_1985 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _2043 = 1.0;
            }
            _2044 = _2005;
            _2045 = _2012;
            _2046 = _2043;
        }
        else
        {
            _2044 = 0.0;
            _2045 = float3(0.0);
            _2046 = 1.0;
        }
        bool _2048 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _2075;
        float _2076;
        float _2077;
        if (_2048)
        {
            float _2065;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _2065 = MaterialExt.iridescence.x * _1170.x;
            }
            else
            {
                _2065 = MaterialExt.iridescence.x;
            }
            float _2074;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _2074 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1254.y);
            }
            else
            {
                _2074 = MaterialExt.iridescence.w;
            }
            _2075 = _2065;
            _2076 = MaterialExt.iridescence.y;
            _2077 = _2074;
        }
        else
        {
            _2075 = 0.0;
            _2076 = 1.2999999523162841796875;
            _2077 = 0.0;
        }
        bool _2079 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _2121;
        float3 _2122;
        float _2123;
        if (_2079)
        {
            float2 _2092;
            float _2093;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _2092 = (_1338.xy * 2.0) - float2(1.0);
                _2093 = _1338.z;
            }
            else
            {
                _2092 = float2(1.0, 0.0);
                _2093 = 1.0;
            }
            float _2096 = cos(MaterialExt.anisotropy.y);
            float _2097 = sin(MaterialExt.anisotropy.y);
            float3 _2107 = fast::normalize(float3((_2096 * _2092.x) - (_2097 * _2092.y), (_2097 * _2092.x) + (_2096 * _2092.y), 0.0));
            float3 _2115 = ((_412 * _2107.x) + (_411 * _2107.y)) + (_463 * _2107.z);
            _2121 = _2115;
            _2122 = cross(_413, _2115);
            _2123 = fast::clamp(MaterialExt.anisotropy.x * _2093, 0.0, 1.0);
        }
        else
        {
            _2121 = _412;
            _2122 = _411;
            _2123 = 0.0;
        }
        float _2139;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _2138;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _2138 = MaterialExt.retroreflection.x * _1422.x;
            }
            else
            {
                _2138 = MaterialExt.retroreflection.x;
            }
            _2139 = _2138;
        }
        else
        {
            _2139 = 0.0;
        }
        float _2140 = fast::clamp(fast::clamp(Material.pbrParams.y * _485.y, 0.0, 1.0), 0.0, 1.0);
        float _2142 = _2140 * _2140;
        float _2143 = dot(_463, _380);
        float _2144 = fast::clamp(_2143, 0.0, 1.0);
        float3 _2418;
        float3 _2419;
        float _2420;
        if (_2048)
        {
            float _2150;
            float _2156;
            bool _2157;
            float3 _2285;
            do
            {
                _2150 = mix(1.0, _2076, smoothstep(0.0, 0.02999999932944774627685546875, _2077));
                _2156 = 1.0 - ((1.0 / (_2150 * _2150)) * (1.0 - (_2144 * _2144)));
                _2157 = _2156 < 0.0;
                if (_2157)
                {
                    _2285 = float3(1.0);
                    break;
                }
                float _2160 = sqrt(_2156);
                float _2163 = (_2150 - 1.0) / (_2150 + 1.0);
                float _2164 = _2163 * _2163;
                float _2166 = fast::clamp(1.0 - _2144, 0.0, 1.0);
                float _2167 = _2166 * _2166;
                float _2172 = _2164 + ((1.0 - _2164) * ((_2166 * _2167) * _2167));
                float _2173 = 1.0 - _2172;
                bool _2174 = _2150 < 1.0;
                float _2176 = 0.0;
                float _2177 = 3.1415927410125732421875;
                float3 _2180 = sqrt(fast::clamp(_1937, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2183 = (float3(1.0) + _2180) / (float3(1.0) - _2180);
                float3 _2184 = float3(_2150);
                float3 _2187 = (_2183 - _2184) / (_2183 + _2184);
                float3 _2188 = _2187 * _2187;
                float _2190 = fast::clamp(1.0 - _2160, 0.0, 1.0);
                float _2191 = _2190 * _2190;
                float3 _2196 = _2188 + ((float3(1.0) - _2188) * ((_2190 * _2191) * _2191));
                float3 _2200 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2183.x < _2150));
                float3 _2206;
                if (_2183.y < _2150)
                {
                    float3 _2205 = _2200;
                    _2205.y = 3.1415927410125732421875;
                    _2206 = _2205;
                }
                else
                {
                    _2206 = _2200;
                }
                float3 _2212;
                if (_2183.z < _2150)
                {
                    float3 _2211 = _2206;
                    _2211.z = 3.1415927410125732421875;
                    _2212 = _2211;
                }
                else
                {
                    _2212 = _2206;
                }
                float _2215 = ((2.0 * _2150) * _2077) * _2160;
                float3 _2217 = float3(_2174 ? 0.0 : 3.1415927410125732421875) + _2212;
                float3 _2219 = fast::clamp(_2196 * _2172, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2220 = sqrt(_2219);
                float3 _2224 = (_2196 * (_2173 * _2173)) / (float3(1.0) - _2219);
                float3 _2229 = (_2224 - float3(_2173)) * _2220;
                float3 _2230 = _2217 * 1.0;
                float _2236 = _2215 * _2215;
                float3 _2240 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2215 * 6.2831850833333646733080968260765e-09)) + _2230)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2236 * (-3.9478415652677374052086090028268e-17)));
                _2240.x = _2240.x + ((1.6440829142538859741762280464172e-08 * cos((_2215 * 0.014073706232011318206787109375) + _2230.x)) * exp(_2236 * (-1.7876617164347408106550574302673e-07)));
                float3 _2258 = _2217 * 2.0;
                float3 _2267 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2215 * 1.2566370166666729346616193652153e-08)) + _2258)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2236 * (-1.5791366261070949620834436011307e-16)));
                _2267.x = _2267.x + ((1.6440829142538859741762280464172e-08 * cos((_2215 * 0.02814741246402263641357421875) + _2258.x)) * exp(_2236 * (-7.1506468657389632426202297210693e-07)));
                _2285 = precise::max(((float3(_2172) + _2224) + (_2229 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2240 * float3(9358914.0))) * 2.0))) + ((_2229 * _2220) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2267 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _2415;
            do
            {
                if (_2157)
                {
                    _2415 = float3(1.0);
                    break;
                }
                float _2290 = sqrt(_2156);
                float _2293 = (_2150 - 1.0) / (_2150 + 1.0);
                float _2294 = _2293 * _2293;
                float _2296 = fast::clamp(1.0 - _2144, 0.0, 1.0);
                float _2297 = _2296 * _2296;
                float _2302 = _2294 + ((1.0 - _2294) * ((_2296 * _2297) * _2297));
                float _2303 = 1.0 - _2302;
                bool _2304 = _2150 < 1.0;
                float _2306 = 0.0;
                float _2307 = 3.1415927410125732421875;
                float3 _2310 = sqrt(fast::clamp(_375.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2313 = (float3(1.0) + _2310) / (float3(1.0) - _2310);
                float3 _2314 = float3(_2150);
                float3 _2317 = (_2313 - _2314) / (_2313 + _2314);
                float3 _2318 = _2317 * _2317;
                float _2320 = fast::clamp(1.0 - _2290, 0.0, 1.0);
                float _2321 = _2320 * _2320;
                float3 _2326 = _2318 + ((float3(1.0) - _2318) * ((_2320 * _2321) * _2321));
                float3 _2330 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2313.x < _2150));
                float3 _2336;
                if (_2313.y < _2150)
                {
                    float3 _2335 = _2330;
                    _2335.y = 3.1415927410125732421875;
                    _2336 = _2335;
                }
                else
                {
                    _2336 = _2330;
                }
                float3 _2342;
                if (_2313.z < _2150)
                {
                    float3 _2341 = _2336;
                    _2341.z = 3.1415927410125732421875;
                    _2342 = _2341;
                }
                else
                {
                    _2342 = _2336;
                }
                float _2345 = ((2.0 * _2150) * _2077) * _2290;
                float3 _2347 = float3(_2304 ? 0.0 : 3.1415927410125732421875) + _2342;
                float3 _2349 = fast::clamp(_2326 * _2302, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2350 = sqrt(_2349);
                float3 _2354 = (_2326 * (_2303 * _2303)) / (float3(1.0) - _2349);
                float3 _2359 = (_2354 - float3(_2303)) * _2350;
                float3 _2360 = _2347 * 1.0;
                float _2366 = _2345 * _2345;
                float3 _2370 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2345 * 6.2831850833333646733080968260765e-09)) + _2360)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2366 * (-3.9478415652677374052086090028268e-17)));
                _2370.x = _2370.x + ((1.6440829142538859741762280464172e-08 * cos((_2345 * 0.014073706232011318206787109375) + _2360.x)) * exp(_2366 * (-1.7876617164347408106550574302673e-07)));
                float3 _2388 = _2347 * 2.0;
                float3 _2397 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2345 * 1.2566370166666729346616193652153e-08)) + _2388)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2366 * (-1.5791366261070949620834436011307e-16)));
                _2397.x = _2397.x + ((1.6440829142538859741762280464172e-08 * cos((_2345 * 0.02814741246402263641357421875) + _2388.x)) * exp(_2366 * (-7.1506468657389632426202297210693e-07)));
                _2415 = precise::max(((float3(_2302) + _2354) + (_2359 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2370 * float3(9358914.0))) * 2.0))) + ((_2359 * _2350) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2397 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _2418 = _2415;
            _2419 = _2285;
            _2420 = (_2077 == 0.0) ? 0.0 : _2075;
        }
        else
        {
            _2418 = float3(0.0);
            _2419 = float3(0.0);
            _2420 = _2075;
        }
        float3 _2433;
        if (_1849)
        {
            float3 _2425 = float3(0.959999978542327880859375);
            float3 _2426 = float3(1.0);
            _2433 = select(float3(0.0), float3(0.039999999105930328369140625), _1904) + (select(float3(1.0), float3(0.959999978542327880859375), _1904) * powr(fast::clamp(1.0 - fast::clamp(dot(_1902, _380), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _2433 = float3(0.0);
        }
        bool _2436 = (Frame.featureFlags.x & 1u) != 0u;
        float3 _2521;
        if (_2436)
        {
            float3 _2464 = _463 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float _2471 = _2464.y;
            float _2477 = _2464.z;
            float _2483 = _2464.x;
            _2521 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _2471)) + (Frame.shIrradiance[2].xyz * _2477)) + (Frame.shIrradiance[3].xyz * _2483)) + (Frame.shIrradiance[4].xyz * (_2483 * _2471))) + (Frame.shIrradiance[5].xyz * (_2471 * _2477))) + (Frame.shIrradiance[6].xyz * (((3.0 * _2477) * _2477) - 1.0))) + (Frame.shIrradiance[7].xyz * (_2483 * _2477))) + (Frame.shIrradiance[8].xyz * ((_2483 * _2483) - (_2471 * _2471))), float3(0.0));
        }
        else
        {
            _2521 = irradianceEnvTexture.sample(envSampler, (_463 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
        }
        float3 _2525 = (_2521 * Frame.iblParams.y) * _375.xyz;
        float3 _2635;
        if (_1989)
        {
            float3 _2528 = -_463;
            float3 _2613;
            if (_2436)
            {
                float3 _2556 = _2528 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
                float _2563 = _2556.y;
                float _2569 = _2556.z;
                float _2575 = _2556.x;
                _2613 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _2563)) + (Frame.shIrradiance[2].xyz * _2569)) + (Frame.shIrradiance[3].xyz * _2575)) + (Frame.shIrradiance[4].xyz * (_2575 * _2563))) + (Frame.shIrradiance[5].xyz * (_2563 * _2569))) + (Frame.shIrradiance[6].xyz * (((3.0 * _2569) * _2569) - 1.0))) + (Frame.shIrradiance[7].xyz * (_2575 * _2569))) + (Frame.shIrradiance[8].xyz * ((_2575 * _2575) - (_2563 * _2563))), float3(0.0));
            }
            else
            {
                _2613 = irradianceEnvTexture.sample(envSampler, (_2528 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
            }
            float3 _2615 = (_2613 * Frame.iblParams.y) * _2045;
            float3 _2632;
            if (_1966)
            {
                float3 _2631;
                do
                {
                    if (_1987 == 0.0)
                    {
                        _2631 = _2615;
                        break;
                    }
                    if (_2046 == 0.0)
                    {
                        _2631 = _2615;
                        break;
                    }
                    _2631 = powr(_1986, float3(precise::min(_2046 / _1987, 3.0000000054977557577780399428115e+38))) * _2615;
                    break;
                } while(false);
                _2632 = _2631;
            }
            else
            {
                _2632 = _2615;
            }
            _2635 = mix(_2525, _2632, float3(_2044));
        }
        else
        {
            _2635 = _2525;
        }
        float3 _3107;
        if (_1941)
        {
            float3 _3075;
            float _3076;
            if (_1964 != 0.0)
            {
                float _2766 = ((_1819 - 1.0) * 0.02500000037252902984619140625) * _1964;
                float _2767 = _1819 - _2766;
                float _2768 = _1819 + _2766;
                float3 _2769 = -_380;
                float3 _2770 = fast::normalize(_463);
                float3 _2772 = refract(_2769, _2770, 1.0 / _2767);
                float3 _2773 = -_2770;
                float _2774 = dot(_2772, _2772);
                bool _2779;
                if (_2774 > 0.0)
                {
                    _2779 = _2774 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2779 = false;
                }
                float3 _2783;
                if (_2779)
                {
                    _2783 = fast::normalize(_2772);
                }
                else
                {
                    _2783 = _2773;
                }
                float _2826;
                float _2827;
                bool _2834;
                float3 _2799 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2809 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2783 * _1985) * _2799), 1.0);
                float2 _2813 = _2809.xy / float2(_2809.w);
                float2 _2820 = float2((_2813.x * 0.5) + 0.5, 0.5 - (_2813.y * 0.5));
                float3 _2887;
                do
                {
                    _2826 = float(Frame.frameFlags.z & 65535u);
                    _2827 = log2(_2826);
                    float _2832 = _2827 * (_2140 * fast::clamp((_2767 * 2.0) - 2.0, 0.0, 1.0));
                    _2834 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_2834)
                    {
                        _2887 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2820, level(_2832)).xyz;
                        break;
                    }
                    float _2843 = exp2(_2832) - 1.0;
                    if (_2843 < 0.5)
                    {
                        _2887 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2820, level(0.0)).xyz;
                        break;
                    }
                    float _2853 = (0.5 * _2843) / _2826;
                    float _2856 = -_2853;
                    _2887 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2820 + float2(_2856)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2820 + float2(_2853, _2856)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2820 + float2(_2856, _2853)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2820 + float2(_2853)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2890 = refract(_2769, _2770, 1.0 / _1819);
                float _2891 = dot(_2890, _2890);
                bool _2896;
                if (_2891 > 0.0)
                {
                    _2896 = _2891 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2896 = false;
                }
                float3 _2900;
                if (_2896)
                {
                    _2900 = fast::normalize(_2890);
                }
                else
                {
                    _2900 = _2773;
                }
                float4 _2908 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2900 * _1985) * _2799), 1.0);
                float2 _2912 = _2908.xy / float2(_2908.w);
                float2 _2919 = float2((_2912.x * 0.5) + 0.5, 0.5 - (_2912.y * 0.5));
                float3 _2979;
                do
                {
                    float _2926 = _2827 * (_2140 * fast::clamp((_1819 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2834)
                    {
                        _2979 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2919, level(_2926)).xyz;
                        break;
                    }
                    float _2935 = exp2(_2926) - 1.0;
                    if (_2935 < 0.5)
                    {
                        _2979 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2919, level(0.0)).xyz;
                        break;
                    }
                    float _2945 = (0.5 * _2935) / _2826;
                    float _2948 = -_2945;
                    _2979 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2919 + float2(_2948)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2919 + float2(_2945, _2948)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2919 + float2(_2948, _2945)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2919 + float2(_2945)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2982 = refract(_2769, _2770, 1.0 / _2768);
                float _2983 = dot(_2982, _2982);
                bool _2988;
                if (_2983 > 0.0)
                {
                    _2988 = _2983 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2988 = false;
                }
                float3 _2992;
                if (_2988)
                {
                    _2992 = fast::normalize(_2982);
                }
                else
                {
                    _2992 = _2773;
                }
                float3 _2994 = (_2992 * _1985) * _2799;
                float4 _3001 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2994, 1.0);
                float2 _3005 = _3001.xy / float2(_3001.w);
                float2 _3012 = float2((_3005.x * 0.5) + 0.5, 0.5 - (_3005.y * 0.5));
                float3 _3072;
                do
                {
                    float _3019 = _2827 * (_2140 * fast::clamp((_2768 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2834)
                    {
                        _3072 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _3012, level(_3019)).xyz;
                        break;
                    }
                    float _3028 = exp2(_3019) - 1.0;
                    if (_3028 < 0.5)
                    {
                        _3072 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _3012, level(0.0)).xyz;
                        break;
                    }
                    float _3038 = (0.5 * _3028) / _2826;
                    float _3041 = -_3038;
                    _3072 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_3012 + float2(_3041)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_3012 + float2(_3038, _3041)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_3012 + float2(_3041, _3038)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_3012 + float2(_3038)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _3075 = float3(_2887.x, _2979.y, _3072.z);
                _3076 = length(_2994);
            }
            else
            {
                float3 _2645 = fast::normalize(_463);
                float3 _2647 = refract(-_380, _2645, 1.0 / _1819);
                float _2649 = dot(_2647, _2647);
                bool _2654;
                if (_2649 > 0.0)
                {
                    _2654 = _2649 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2654 = false;
                }
                float3 _2658;
                if (_2654)
                {
                    _2658 = fast::normalize(_2647);
                }
                else
                {
                    _2658 = -_2645;
                }
                float3 _2676 = (_2658 * _1985) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2685 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2676, 1.0);
                float2 _2689 = _2685.xy / float2(_2685.w);
                float2 _2696 = float2((_2689.x * 0.5) + 0.5, 0.5 - (_2689.y * 0.5));
                float3 _2763;
                do
                {
                    float _2702 = float(Frame.frameFlags.z & 65535u);
                    float _2708 = log2(_2702) * (_2140 * fast::clamp((_1819 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _2763 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2696, level(_2708)).xyz;
                        break;
                    }
                    float _2719 = exp2(_2708) - 1.0;
                    if (_2719 < 0.5)
                    {
                        _2763 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2696, level(0.0)).xyz;
                        break;
                    }
                    float _2729 = (0.5 * _2719) / _2702;
                    float _2732 = -_2729;
                    _2763 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2696 + float2(_2732)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2696 + float2(_2729, _2732)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2696 + float2(_2732, _2729)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2696 + float2(_2729)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _3075 = _2763;
                _3076 = length(_2676);
            }
            float3 _3090;
            do
            {
                if (_1987 == 0.0)
                {
                    _3090 = _3075;
                    break;
                }
                if (_3076 == 0.0)
                {
                    _3090 = _3075;
                    break;
                }
                _3090 = powr(_1986, float3(precise::min(_3076 / _1987, 3.0000000054977557577780399428115e+38))) * _3075;
                break;
            } while(false);
            float4 _3096 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(_2144, _2140), float2(0.0), float2(1.0)), level(0.0));
            _3107 = mix(_2635, ((float3(1.0) - ((_1937 * _3096.x) + (float3(1.0) * _3096.y))) * _3090) * _375.xyz, float3(_1963));
        }
        else
        {
            _3107 = _2635;
        }
        float2 _3109 = fast::clamp(float2(_2144, _2140), float2(0.0), float2(1.0));
        float4 _3113 = brdfLutTexture.sample(brdfLutSampler, _3109);
        float _3114 = 1.0 - _2140;
        float3 _3115 = float3(_3114);
        float _3118 = 1.0 - _2144;
        float _3119 = powr(_3118, 5.0);
        float _3122 = _3113.x;
        float _3124 = _3113.y;
        float3 _3127 = (((_375.xyz + ((precise::max(_3115, _375.xyz) - _375.xyz) * _3119)) * _3122) + float3(_3124)) * 1.0;
        float _3129 = 1.0 - (_3122 + _3124);
        float3 _3130 = float3(1.0) - _375.xyz;
        float3 _3133 = (_375.xyz + (_3130 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _3139 = _3127 + (((_3127 * _3129) * _3133) / (float3(1.0) - (_3133 * _3129)));
        float4 _3143 = brdfLutTexture.sample(brdfLutSampler, _3109);
        float _3148 = _3143.x;
        float _3150 = _3143.y;
        float3 _3153 = (((_1937 + ((precise::max(_3115, _1937) - _1937) * _3119)) * _3148) + float3(_3150)) * _1939;
        float _3155 = 1.0 - (_3148 + _3150);
        float3 _3156 = float3(1.0) - _1937;
        float3 _3159 = (_1937 + (_3156 * float3(0.0476190485060214996337890625))) * _1939;
        float3 _3165 = _3153 + (((_3153 * _3155) * _3159) / (float3(1.0) - (_3159 * _3155)));
        float3 _3227;
        if (_2079)
        {
            float _3196 = 1.0 - (_2123 * _3114);
            _3227 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_380, fast::normalize(mix(cross(cross(_2122, _380), _2122), _463, float3(((_3196 * _3196) * _3196) * _3196))))) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_2140 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3227 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_380, _463)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_2140 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _3228 = _3139 * _3227;
        float3 _3229 = mix(_3107, _3227, _3165);
        float3 _3245;
        float3 _3246;
        if (_2048)
        {
            float3 _3233 = float3(_2420);
            _3245 = mix(_3229, (_3107 * (1.0 - precise::max(_2419.x, precise::max(_2419.y, _2419.z)))) + (_2419 * _3227), _3233);
            _3246 = mix(_3228, _3227 * _2418, _3233);
        }
        else
        {
            _3245 = _3229;
            _3246 = _3228;
        }
        bool _3247 = _2139 != 0.0;
        float3 _3337;
        float3 _3338;
        if (_3247)
        {
            float3 _3252 = ((_463 * 2.0) * _2143) - _380;
            float3 _3314;
            if (_2079)
            {
                float _3283 = 1.0 - (_2123 * _3114);
                _3314 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3252, fast::normalize(mix(cross(cross(_2122, _3252), _2122), _463, float3(((_3283 * _3283) * _3283) * _3283))))) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_2140 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _3314 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3252, _463)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_2140 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _3315 = _3139 * _3314;
            float3 _3316 = mix(_3107, _3314, _3165);
            float3 _3332;
            float3 _3333;
            if (_2048)
            {
                float3 _3320 = float3(_2420);
                _3332 = mix(_3316, (_3107 * (1.0 - precise::max(_2419.x, precise::max(_2419.y, _2419.z)))) + (_2419 * _3314), _3320);
                _3333 = mix(_3315, _3314 * _2418, _3320);
            }
            else
            {
                _3332 = _3316;
                _3333 = _3315;
            }
            float3 _3334 = float3(_2139);
            _3337 = mix(_3246, _3333, _3334);
            _3338 = mix(_3245, _3332, _3334);
        }
        else
        {
            _3337 = _3246;
            _3338 = _3245;
        }
        float3 _3365;
        if (_1849)
        {
            _3365 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_380, _1902)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1903 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3365 = float3(0.0);
        }
        float _3413;
        float3 _3414;
        if (_1822)
        {
            float2 _3375 = float2(_2144, _1846);
            _3413 = 1.0 - (precise::max(precise::max(_1847.x, _1847.y), _1847.z) * sheenELutTexture.sample(brdfLutSampler, _3375, level(0.0)).x);
            _3414 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_380, _463)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1846 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1847) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_3375, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _3413 = 1.0;
            _3414 = float3(0.0);
        }
        float3 _3415 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _485.z, 0.0, 1.0), 0.0, 1.0));
        float3 _3419 = _2433 * (_1849 ? _1901 : 0.0);
        float3 _3426 = mix(_3414 + (mix(_3338, _3337, _3415) * _3413), _3365, _3419) * (1.0 + (Material.pbrParams.w * (_1803 - 1.0)));
        float3 _4712;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _3435 = ((_463 * 2.0) * _2143) - _380;
            bool _3439 = (Frame.featureFlags.x & 4u) != 0u;
            uint2 _3483;
            if (_3439)
            {
                uint2 _3457 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                _3483 = clusterCells._m0[_3457.x + (Frame.clusterDim.x * (_3457.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
            }
            else
            {
                _3483 = uint2(0u, min(Lights.lightInfo.x, 64u));
            }
            float3 _3485;
            _3485 = float3(0.0);
            float3 _3486;
            for (uint _3488 = 0u; _3488 < _3483.y; _3485 = _3486, _3488++)
            {
                uint _3495 = _3483.x + _3488;
                float4 _3525;
                float4 _3526;
                float4 _3527;
                float4 _3528;
                if (_3439)
                {
                    uint _3513 = 4u * clusterIndices._m0[_3495];
                    _3525 = clusterLights._m0[_3513];
                    _3526 = clusterLights._m0[_3513 + 1u];
                    _3527 = clusterLights._m0[_3513 + 2u];
                    _3528 = clusterLights._m0[_3513 + 3u];
                }
                else
                {
                    uint _3499 = 4u * _3495;
                    _3525 = Lights.lights[_3499];
                    _3526 = Lights.lights[_3499 + 1u];
                    _3527 = Lights.lights[_3499 + 2u];
                    _3528 = Lights.lights[_3499 + 3u];
                }
                uint _3530 = uint(_3528.y);
                bool _3531 = _3530 != 0u;
                float3 _3539;
                if (_3531)
                {
                    _3539 = _3527.xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _3539 = -_3525.xyz;
                }
                float3 _3540 = fast::normalize(_3539);
                float3 _3542 = fast::normalize(_3540 + _380);
                float _3544 = fast::clamp(dot(_463, _3540), 0.0, 1.0);
                float _3545 = dot(_463, _3542);
                float _3546 = fast::clamp(_3545, 0.0, 1.0);
                float _3566;
                if (_3531)
                {
                    float _3550 = length(_3539);
                    float _3565;
                    do
                    {
                        if (_3525.w <= 0.0)
                        {
                            _3565 = 1.0 / powr(_3550, 2.0);
                            break;
                        }
                        _3565 = precise::max(precise::min(1.0 - powr(_3550 / _3525.w, 4.0), 1.0), 0.0) / powr(_3550, 2.0);
                        break;
                    } while(false);
                    _3566 = _3565;
                }
                else
                {
                    _3566 = 1.0;
                }
                bool _3567 = _3530 == 2u;
                float _3590;
                if (_3567)
                {
                    float _3589;
                    do
                    {
                        float _3578 = dot(fast::normalize(_3525.xyz), fast::normalize(-_3539));
                        if (_3578 > _3528.x)
                        {
                            if (_3578 < _3527.w)
                            {
                                float _3587 = (_3578 - _3528.x) / (_3527.w - _3528.x);
                                _3589 = _3587 * _3587;
                                break;
                            }
                            _3589 = 1.0;
                            break;
                        }
                        _3589 = 0.0;
                        break;
                    } while(false);
                    _3590 = _3589;
                }
                else
                {
                    _3590 = 1.0;
                }
                float3 _3595 = _3526.xyz * ((_3566 * _3590) * _3526.w);
                uint _3599 = uint(precise::max(_3528.z, 0.0));
                uint _3602 = uint(precise::max(_3528.w, 1.0));
                bool _3603 = _3528.z >= 0.0;
                bool _3604 = _3530 == 0u;
                uint _3670;
                bool _3671;
                if (_3604)
                {
                    float _3645 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _3647;
                    bool _3650;
                    _3647 = _3599;
                    _3650 = false;
                    bool _3651;
                    uint _3648;
                    for (uint _3652 = 0u; _3652 < _3602; _3647 = _3648, _3650 = _3651, _3652++)
                    {
                        bool _3657 = !_3650;
                        bool _3664;
                        if (_3657)
                        {
                            _3664 = _3645 <= Shadows.shadowRects[_3599 + _3652].w;
                        }
                        else
                        {
                            _3664 = false;
                        }
                        if (_3664)
                        {
                            _3648 = _3599 + _3652;
                        }
                        else
                        {
                            _3648 = _3647;
                        }
                        _3651 = _3657 ? _3664 : true;
                    }
                    _3670 = _3647;
                    _3671 = _3603 ? _3650 : false;
                }
                else
                {
                    uint _3640;
                    if (_3530 == 1u)
                    {
                        float3 _3611 = in.in_var_WORLD_POSITION - _3527.xyz;
                        float3 _3612 = abs(_3611);
                        float _3622 = _3612.x;
                        float _3623 = _3612.y;
                        bool _3629;
                        if (_3622 >= _3623)
                        {
                            _3629 = _3622 >= _3612.z;
                        }
                        else
                        {
                            _3629 = false;
                        }
                        uint _3636;
                        if (_3629)
                        {
                            _3636 = (_3611.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _3636 = (_3623 >= _3612.z) ? ((_3611.y >= 0.0) ? 2u : 3u) : ((_3611.z >= 0.0) ? 4u : 5u);
                        }
                        _3640 = _3599 + min(_3636, (_3602 - 1u));
                    }
                    else
                    {
                        _3640 = _3599;
                    }
                    _3670 = _3640;
                    _3671 = _3603;
                }
                float _3840;
                if (_3671)
                {
                    bool _3679 = Shadows.shadowParams[_3670].y > 0.5;
                    float _3689;
                    if (_3679)
                    {
                        _3689 = Shadows.shadowParams[_3670].x * precise::max(length(in.in_var_WORLD_POSITION - _3527.xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _3689 = Shadows.shadowParams[_3670].x;
                    }
                    float4 _3701 = Shadows.shadowMatrices[_3670] * float4(in.in_var_WORLD_POSITION + (_413 * (Lights.shadowInfo.x * _3689)), 1.0);
                    float _3703 = _3701.w;
                    float3 _3707 = _3701.xyz / float3(precise::max(abs(_3703), 9.9999996826552253889678874634872e-21));
                    bool _3713;
                    if (_3703 > 0.0)
                    {
                        _3713 = _3707.z >= 0.0;
                    }
                    else
                    {
                        _3713 = false;
                    }
                    bool _3718;
                    if (_3713)
                    {
                        _3718 = _3707.z <= 1.0;
                    }
                    else
                    {
                        _3718 = false;
                    }
                    bool _3724;
                    if (_3718)
                    {
                        _3724 = abs(_3707.x) <= 1.0;
                    }
                    else
                    {
                        _3724 = false;
                    }
                    bool _3730;
                    if (_3724)
                    {
                        _3730 = abs(_3707.y) <= 1.0;
                    }
                    else
                    {
                        _3730 = false;
                    }
                    float _3732 = fast::clamp(_3707.z, 0.0, 1.0);
                    float _3750;
                    do
                    {
                        if (_3679)
                        {
                            float _3739 = Shadows.shadowParams[_3670].z - Shadows.shadowParams[_3670].w;
                            _3750 = ((Shadows.shadowParams[_3670].z * Shadows.shadowParams[_3670].w) / _3739) / (_3732 + (Shadows.shadowParams[_3670].w / _3739));
                            break;
                        }
                        _3750 = Shadows.shadowParams[_3670].z + (_3732 * (Shadows.shadowParams[_3670].w - Shadows.shadowParams[_3670].z));
                        break;
                    } while(false);
                    float _3754 = _3750 - (Lights.shadowInfo.y * _3689);
                    int2 _3768 = int2(Shadows.shadowRects[_3670].xy);
                    int2 _3772 = (_3768 + int2(Shadows.shadowRects[_3670].zz)) - int2(1);
                    int2 _3775 = clamp(int2(floor(Shadows.shadowRects[_3670].xy + (float2(fast::clamp((_3707.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3707.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3670].z))), _3768, _3772);
                    int _3779 = int(Lights.lightInfo.z != 0u);
                    int _3780 = -_3779;
                    float _3782;
                    float _3785;
                    _3782 = 0.0;
                    _3785 = 0.0;
                    float _3783;
                    float _3786;
                    for (int _3787 = _3780; _3787 <= _3779; _3782 = _3783, _3785 = _3786, _3787++)
                    {
                        _3783 = _3782;
                        _3786 = _3785;
                        float _3793;
                        float _3795;
                        for (int _3796 = _3780; _3796 <= _3779; _3783 = _3793, _3786 = _3795, _3796++)
                        {
                            float4 _3813 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_3775 + int2(_3796, _3787), _3768, _3772)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _3814 = _3813.x;
                            float _3832;
                            do
                            {
                                if (_3679)
                                {
                                    float _3821 = Shadows.shadowParams[_3670].z - Shadows.shadowParams[_3670].w;
                                    _3832 = ((Shadows.shadowParams[_3670].z * Shadows.shadowParams[_3670].w) / _3821) / (_3814 + (Shadows.shadowParams[_3670].w / _3821));
                                    break;
                                }
                                _3832 = Shadows.shadowParams[_3670].z + (_3814 * (Shadows.shadowParams[_3670].w - Shadows.shadowParams[_3670].z));
                                break;
                            } while(false);
                            _3795 = _3786 + float(_3832 >= _3754);
                            _3793 = _3783 + 1.0;
                        }
                    }
                    float _3839;
                    if (_3730)
                    {
                        _3839 = _3785 / _3782;
                    }
                    else
                    {
                        _3839 = 1.0;
                    }
                    _3840 = _3839;
                }
                else
                {
                    _3840 = 1.0;
                }
                float _4088;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _3851;
                    if (dot(_413, _3540) < 0.0)
                    {
                        _3851 = -_413;
                    }
                    else
                    {
                        _3851 = _413;
                    }
                    uint _3917;
                    bool _3918;
                    if (_3604)
                    {
                        float _3892 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _3894;
                        bool _3897;
                        _3894 = _3599;
                        _3897 = false;
                        bool _3898;
                        uint _3895;
                        for (uint _3899 = 0u; _3899 < _3602; _3894 = _3895, _3897 = _3898, _3899++)
                        {
                            bool _3904 = !_3897;
                            bool _3911;
                            if (_3904)
                            {
                                _3911 = _3892 <= Shadows.shadowRects[_3599 + _3899].w;
                            }
                            else
                            {
                                _3911 = false;
                            }
                            if (_3911)
                            {
                                _3895 = _3599 + _3899;
                            }
                            else
                            {
                                _3895 = _3894;
                            }
                            _3898 = _3904 ? _3911 : true;
                        }
                        _3917 = _3894;
                        _3918 = _3603 ? _3897 : false;
                    }
                    else
                    {
                        uint _3887;
                        if (_3530 == 1u)
                        {
                            float3 _3858 = in.in_var_WORLD_POSITION - _3527.xyz;
                            float3 _3859 = abs(_3858);
                            float _3869 = _3859.x;
                            float _3870 = _3859.y;
                            bool _3876;
                            if (_3869 >= _3870)
                            {
                                _3876 = _3869 >= _3859.z;
                            }
                            else
                            {
                                _3876 = false;
                            }
                            uint _3883;
                            if (_3876)
                            {
                                _3883 = (_3858.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _3883 = (_3870 >= _3859.z) ? ((_3858.y >= 0.0) ? 2u : 3u) : ((_3858.z >= 0.0) ? 4u : 5u);
                            }
                            _3887 = _3599 + min(_3883, (_3602 - 1u));
                        }
                        else
                        {
                            _3887 = _3599;
                        }
                        _3917 = _3887;
                        _3918 = _3603;
                    }
                    float _4087;
                    if (_3918)
                    {
                        bool _3926 = Shadows.shadowParams[_3917].y > 0.5;
                        float _3936;
                        if (_3926)
                        {
                            _3936 = Shadows.shadowParams[_3917].x * precise::max(length(in.in_var_WORLD_POSITION - _3527.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _3936 = Shadows.shadowParams[_3917].x;
                        }
                        float4 _3948 = Shadows.shadowMatrices[_3917] * float4(in.in_var_WORLD_POSITION + (_3851 * (Lights.shadowInfo.x * _3936)), 1.0);
                        float _3950 = _3948.w;
                        float3 _3954 = _3948.xyz / float3(precise::max(abs(_3950), 9.9999996826552253889678874634872e-21));
                        bool _3960;
                        if (_3950 > 0.0)
                        {
                            _3960 = _3954.z >= 0.0;
                        }
                        else
                        {
                            _3960 = false;
                        }
                        bool _3965;
                        if (_3960)
                        {
                            _3965 = _3954.z <= 1.0;
                        }
                        else
                        {
                            _3965 = false;
                        }
                        bool _3971;
                        if (_3965)
                        {
                            _3971 = abs(_3954.x) <= 1.0;
                        }
                        else
                        {
                            _3971 = false;
                        }
                        bool _3977;
                        if (_3971)
                        {
                            _3977 = abs(_3954.y) <= 1.0;
                        }
                        else
                        {
                            _3977 = false;
                        }
                        float _3979 = fast::clamp(_3954.z, 0.0, 1.0);
                        float _3997;
                        do
                        {
                            if (_3926)
                            {
                                float _3986 = Shadows.shadowParams[_3917].z - Shadows.shadowParams[_3917].w;
                                _3997 = ((Shadows.shadowParams[_3917].z * Shadows.shadowParams[_3917].w) / _3986) / (_3979 + (Shadows.shadowParams[_3917].w / _3986));
                                break;
                            }
                            _3997 = Shadows.shadowParams[_3917].z + (_3979 * (Shadows.shadowParams[_3917].w - Shadows.shadowParams[_3917].z));
                            break;
                        } while(false);
                        float _4001 = _3997 - (Lights.shadowInfo.y * _3936);
                        int2 _4015 = int2(Shadows.shadowRects[_3917].xy);
                        int2 _4019 = (_4015 + int2(Shadows.shadowRects[_3917].zz)) - int2(1);
                        int2 _4022 = clamp(int2(floor(Shadows.shadowRects[_3917].xy + (float2(fast::clamp((_3954.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3954.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3917].z))), _4015, _4019);
                        int _4026 = int(Lights.lightInfo.z != 0u);
                        int _4027 = -_4026;
                        float _4029;
                        float _4032;
                        _4029 = 0.0;
                        _4032 = 0.0;
                        float _4030;
                        float _4033;
                        for (int _4034 = _4027; _4034 <= _4026; _4029 = _4030, _4032 = _4033, _4034++)
                        {
                            _4030 = _4029;
                            _4033 = _4032;
                            float _4040;
                            float _4042;
                            for (int _4043 = _4027; _4043 <= _4026; _4030 = _4040, _4033 = _4042, _4043++)
                            {
                                float4 _4060 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_4022 + int2(_4043, _4034), _4015, _4019)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _4061 = _4060.x;
                                float _4079;
                                do
                                {
                                    if (_3926)
                                    {
                                        float _4068 = Shadows.shadowParams[_3917].z - Shadows.shadowParams[_3917].w;
                                        _4079 = ((Shadows.shadowParams[_3917].z * Shadows.shadowParams[_3917].w) / _4068) / (_4061 + (Shadows.shadowParams[_3917].w / _4068));
                                        break;
                                    }
                                    _4079 = Shadows.shadowParams[_3917].z + (_4061 * (Shadows.shadowParams[_3917].w - Shadows.shadowParams[_3917].z));
                                    break;
                                } while(false);
                                _4042 = _4033 + float(_4079 >= _4001);
                                _4040 = _4030 + 1.0;
                            }
                        }
                        float _4086;
                        if (_3977)
                        {
                            _4086 = _4032 / _4029;
                        }
                        else
                        {
                            _4086 = 1.0;
                        }
                        _4087 = _4086;
                    }
                    else
                    {
                        _4087 = 1.0;
                    }
                    _4088 = _4087;
                }
                else
                {
                    _4088 = _3840;
                }
                float3 _4089 = _3595 * _4088;
                float3 _4090 = _3595 * _3840;
                float3 _4093 = (_4090 * _3544) * (_375.xyz * float3(0.3183098733425140380859375));
                float3 _4121;
                if (_1989)
                {
                    float3 _4101 = (_4089 * fast::clamp(dot(-_463, _3540), 0.0, 1.0)) * (_2045 * float3(0.3183098733425140380859375));
                    float3 _4118;
                    if (_1966)
                    {
                        float3 _4117;
                        do
                        {
                            if (_1987 == 0.0)
                            {
                                _4117 = _4101;
                                break;
                            }
                            if (_2046 == 0.0)
                            {
                                _4117 = _4101;
                                break;
                            }
                            _4117 = powr(_1986, float3(precise::min(_2046 / _1987, 3.0000000054977557577780399428115e+38))) * _4101;
                            break;
                        } while(false);
                        _4118 = _4117;
                    }
                    else
                    {
                        _4118 = _4101;
                    }
                    _4121 = mix(_4093, _4118, float3(_2044));
                }
                else
                {
                    _4121 = _4093;
                }
                float3 _4288;
                float3 _4289;
                float3 _4290;
                if (_1941)
                {
                    float3 _4127 = fast::normalize(_463);
                    float3 _4129 = refract(-_380, _4127, 1.0 / _1819);
                    float _4131 = dot(_4129, _4129);
                    bool _4136;
                    if (_4131 > 0.0)
                    {
                        _4136 = _4131 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _4136 = false;
                    }
                    float3 _4140;
                    if (_4136)
                    {
                        _4140 = fast::normalize(_4129);
                    }
                    else
                    {
                        _4140 = -_4127;
                    }
                    float3 _4158 = (_4140 * _1985) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _4159 = _3539 - _4158;
                    float3 _4160 = fast::normalize(_4159);
                    float _4165 = precise::max(_2142 * fast::clamp((_1819 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _4166 = fast::normalize(_380);
                    float3 _4167 = fast::normalize(_4160);
                    float3 _4173 = fast::normalize(_4167 + ((_4127 * 2.0) * dot(-_4167, _4127)));
                    float3 _4175 = fast::normalize(_4173 + _4166);
                    float _4177 = fast::clamp(dot(_4127, _4175), 0.0, 1.0);
                    float _4178 = _4165 * _4165;
                    float _4182 = ((_4177 * _4177) * (_4178 - 1.0)) + 1.0;
                    float _4194 = fast::clamp(dot(_4127, _4173), 0.0, 1.0);
                    float _4196 = fast::clamp(dot(_4127, _4166), 0.0, 1.0);
                    float _4215;
                    do
                    {
                        float _4200 = 1.0 - _4178;
                        float _4210 = (_4194 * sqrt(((_4196 * _4196) * _4200) + _4178)) + (_4196 * sqrt(((_4194 * _4194) * _4200) + _4178));
                        if (_4210 > 0.0)
                        {
                            _4215 = 0.5 / _4210;
                            break;
                        }
                        _4215 = 0.0;
                        break;
                    } while(false);
                    float3 _4220 = _4089 * ((((float3(1.0) - (_1937 + (_3156 * powr(fast::clamp(1.0 - fast::clamp(dot(_4166, _4175), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _375.xyz) * (_4178 / ((3.1415927410125732421875 * _4182) * _4182))) * _4215);
                    float3 _4238;
                    if (_1966)
                    {
                        float _4223 = length(_4158);
                        float3 _4237;
                        do
                        {
                            if (_1987 == 0.0)
                            {
                                _4237 = _4220;
                                break;
                            }
                            if (_4223 == 0.0)
                            {
                                _4237 = _4220;
                                break;
                            }
                            _4237 = powr(_1986, float3(precise::min(_4223 / _1987, 3.0000000054977557577780399428115e+38))) * _4220;
                            break;
                        } while(false);
                        _4238 = _4237;
                    }
                    else
                    {
                        _4238 = _4220;
                    }
                    float _4260;
                    if (_3531)
                    {
                        float _4244 = length(_4159);
                        float _4259;
                        do
                        {
                            if (_3525.w <= 0.0)
                            {
                                _4259 = 1.0 / powr(_4244, 2.0);
                                break;
                            }
                            _4259 = precise::max(precise::min(1.0 - powr(_4244 / _3525.w, 4.0), 1.0), 0.0) / powr(_4244, 2.0);
                            break;
                        } while(false);
                        _4260 = _4259;
                    }
                    else
                    {
                        _4260 = 1.0;
                    }
                    float _4283;
                    if (_3567)
                    {
                        float _4282;
                        do
                        {
                            float _4271 = dot(fast::normalize(_3525.xyz), fast::normalize(-_4159));
                            if (_4271 > _3528.x)
                            {
                                if (_4271 < _3527.w)
                                {
                                    float _4280 = (_4271 - _3528.x) / (_3527.w - _3528.x);
                                    _4282 = _4280 * _4280;
                                    break;
                                }
                                _4282 = 1.0;
                                break;
                            }
                            _4282 = 0.0;
                            break;
                        } while(false);
                        _4283 = _4282;
                    }
                    else
                    {
                        _4283 = 1.0;
                    }
                    _4288 = mix(_4121, _4238, float3(_1963));
                    _4289 = (_3526.xyz * ((_4260 * _4283) * _3526.w)) * _3840;
                    _4290 = _4160;
                }
                else
                {
                    _4288 = _4121;
                    _4289 = _4090;
                    _4290 = _3540;
                }
                float3 _4293 = _1937 * _1939;
                float3 _4295 = _1938 - _4293;
                float _4298 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_380, _3542), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _4305 = Lights.lightInfo.y != 0u;
                float3 _4384;
                if (_4305)
                {
                    float3 _4383;
                    if (_2079)
                    {
                        float _4344 = precise::max(_2142, 0.00202500005252659320831298828125);
                        float _4346 = mix(_4344, 1.0, _2123 * _2123);
                        float _4347 = precise::min(_4344, 1.0);
                        float _4349 = fast::clamp(dot(_463, _4290), 0.0, 1.0);
                        float _4370 = _4346 * _4347;
                        float3 _4374 = float3(_4347 * dot(_2121, _3542), _4346 * dot(_2122, _3542), _4370 * fast::clamp(_3545, 0.001000000047497451305389404296875, 1.0));
                        float _4376 = _4370 / dot(_4374, _4374);
                        _4383 = (_4289 * _3544) * float3(fast::clamp(0.5 / ((_4349 * length(float3(_4346 * dot(_2121, _380), _4347 * dot(_2122, _380), _2143))) + (_2143 * length(float3(_4346 * dot(_2121, _4290), _4347 * dot(_2122, _4290), _4349)))), 0.0, 1.0) * (((_4370 * _4376) * _4376) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _4315;
                        float _4312 = precise::max(_2142, 0.00202500005252659320831298828125);
                        float _4332;
                        do
                        {
                            _4315 = _4312 * _4312;
                            float _4317 = 1.0 - _4315;
                            float _4327 = (_3544 * sqrt(((_2144 * _2144) * _4317) + _4315)) + (_2144 * sqrt(((_3544 * _3544) * _4317) + _4315));
                            if (_4327 > 0.0)
                            {
                                _4332 = 0.5 / _4327;
                                break;
                            }
                            _4332 = 0.0;
                            break;
                        } while(false);
                        float _4336 = ((_3546 * _3546) * (_4315 - 1.0)) + 1.0;
                        _4383 = (_4289 * _3544) * float3(_4332 * (_4315 / ((3.1415927410125732421875 * _4336) * _4336)));
                    }
                    _4384 = _4383;
                }
                else
                {
                    _4384 = float3(0.0);
                }
                float3 _4385 = (_375.xyz + (_3130 * _4298)) * _4384;
                float3 _4386 = mix(_4288, _4384, _4293 + (_4295 * _4298));
                float3 _4402;
                float3 _4403;
                if (_2048)
                {
                    float3 _4390 = float3(_2420);
                    _4402 = mix(_4386, (_4288 * (1.0 - precise::max(_2419.x, precise::max(_2419.y, _2419.z)))) + (_2419 * _4384), _4390);
                    _4403 = mix(_4385, _4384 * _2418, _4390);
                }
                else
                {
                    _4402 = _4386;
                    _4403 = _4385;
                }
                float3 _4523;
                float3 _4524;
                if (_3247)
                {
                    float3 _4407 = fast::normalize(_3540 + _3435);
                    float _4408 = dot(_463, _3435);
                    float _4409 = fast::clamp(_4408, 0.0, 1.0);
                    float _4410 = dot(_463, _4407);
                    float _4411 = fast::clamp(_4410, 0.0, 1.0);
                    float _4417 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_3435, _4407), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _4500;
                    if (_4305)
                    {
                        float3 _4499;
                        if (_2079)
                        {
                            float _4460 = precise::max(_2142, 0.00202500005252659320831298828125);
                            float _4462 = mix(_4460, 1.0, _2123 * _2123);
                            float _4463 = precise::min(_4460, 1.0);
                            float _4465 = fast::clamp(dot(_463, _4290), 0.0, 1.0);
                            float _4486 = _4462 * _4463;
                            float3 _4490 = float3(_4463 * dot(_2121, _4407), _4462 * dot(_2122, _4407), _4486 * fast::clamp(_4410, 0.001000000047497451305389404296875, 1.0));
                            float _4492 = _4486 / dot(_4490, _4490);
                            _4499 = (_4289 * _3544) * float3(fast::clamp(0.5 / ((_4465 * length(float3(_4462 * dot(_2121, _3435), _4463 * dot(_2122, _3435), _4408))) + (_4408 * length(float3(_4462 * dot(_2121, _4290), _4463 * dot(_2122, _4290), _4465)))), 0.0, 1.0) * (((_4486 * _4492) * _4492) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _4431;
                            float _4428 = precise::max(_2142, 0.00202500005252659320831298828125);
                            float _4448;
                            do
                            {
                                _4431 = _4428 * _4428;
                                float _4433 = 1.0 - _4431;
                                float _4443 = (_3544 * sqrt(((_4409 * _4409) * _4433) + _4431)) + (_4409 * sqrt(((_3544 * _3544) * _4433) + _4431));
                                if (_4443 > 0.0)
                                {
                                    _4448 = 0.5 / _4443;
                                    break;
                                }
                                _4448 = 0.0;
                                break;
                            } while(false);
                            float _4452 = ((_4411 * _4411) * (_4431 - 1.0)) + 1.0;
                            _4499 = (_4289 * _3544) * float3(_4448 * (_4431 / ((3.1415927410125732421875 * _4452) * _4452)));
                        }
                        _4500 = _4499;
                    }
                    else
                    {
                        _4500 = float3(0.0);
                    }
                    float3 _4501 = (_375.xyz + (_3130 * _4417)) * _4500;
                    float3 _4502 = mix(_4288, _4500, _4293 + (_4295 * _4417));
                    float3 _4518;
                    float3 _4519;
                    if (_2048)
                    {
                        float3 _4506 = float3(_2420);
                        _4518 = mix(_4502, (_4288 * (1.0 - precise::max(_2419.x, precise::max(_2419.y, _2419.z)))) + (_2419 * _4500), _4506);
                        _4519 = mix(_4501, _4500 * _2418, _4506);
                    }
                    else
                    {
                        _4518 = _4502;
                        _4519 = _4501;
                    }
                    float3 _4520 = float3(_2139);
                    _4523 = mix(_4403, _4519, _4520);
                    _4524 = mix(_4402, _4518, _4520);
                }
                else
                {
                    _4523 = _4403;
                    _4524 = _4402;
                }
                float3 _4566;
                if (_1849)
                {
                    float _4537;
                    float _4528 = fast::clamp(dot(_1902, _4290), 0.0, 1.0);
                    float _4530 = fast::clamp(dot(_1902, _380), 0.0, 1.0);
                    float _4532 = fast::clamp(dot(_1902, _3542), 0.0, 1.0);
                    float _4534 = precise::max(_1903 * _1903, 0.00202500005252659320831298828125);
                    float _4554;
                    do
                    {
                        _4537 = _4534 * _4534;
                        float _4539 = 1.0 - _4537;
                        float _4549 = (_4528 * sqrt(((_4530 * _4530) * _4539) + _4537)) + (_4530 * sqrt(((_4528 * _4528) * _4539) + _4537));
                        if (_4549 > 0.0)
                        {
                            _4554 = 0.5 / _4549;
                            break;
                        }
                        _4554 = 0.0;
                        break;
                    } while(false);
                    float _4558 = ((_4532 * _4532) * (_4537 - 1.0)) + 1.0;
                    _4566 = _4289 * (float3(_4554 * (_4537 / ((3.1415927410125732421875 * _4558) * _4558))) * _4528);
                }
                else
                {
                    _4566 = float3(0.0);
                }
                float _4705;
                float3 _4706;
                if (_1822)
                {
                    float _4569 = precise::max(_1846, 9.9999999747524270787835121154785e-07);
                    float _4570 = _4569 * _4569;
                    float _4624;
                    do
                    {
                        if (abs(_2144) < 0.5)
                        {
                            float _4585 = 1.0 - _4570;
                            float _4586 = _4585 * _4585;
                            _4624 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4586) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4586) * powr(_2144, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4586))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4586) * _2144)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4586));
                            break;
                        }
                        float _4600 = 1.0 - _4570;
                        float _4601 = _4600 * _4600;
                        float _4602 = mix(21.5473003387451171875, 25.3244991302490234375, _4601);
                        float _4603 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4601);
                        float _4604 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4601);
                        float _4605 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4601);
                        float _4606 = mix(-4.320539951324462890625, -4.859670162200927734375, _4601);
                        _4624 = exp((2.0 * (((_4602 / (1.0 + (_4603 * powr(0.5, _4604)))) + (_4605 * 0.5)) + _4606)) - (((_4602 / (1.0 + (_4603 * powr(_3118, _4604)))) + (_4605 * _3118)) + _4606));
                        break;
                    } while(false);
                    float _4672;
                    do
                    {
                        if (abs(_3544) < 0.5)
                        {
                            float _4632 = 1.0 - _4570;
                            float _4633 = _4632 * _4632;
                            _4672 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4633) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4633) * powr(_3544, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4633))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4633) * _3544)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4633));
                            break;
                        }
                        float _4647 = 1.0 - _4570;
                        float _4648 = _4647 * _4647;
                        float _4649 = mix(21.5473003387451171875, 25.3244991302490234375, _4648);
                        float _4650 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4648);
                        float _4651 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4648);
                        float _4652 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4648);
                        float _4653 = mix(-4.320539951324462890625, -4.859670162200927734375, _4648);
                        float _4662 = 1.0 - _3544;
                        _4672 = exp((2.0 * (((_4649 / (1.0 + (_4650 * powr(0.5, _4651)))) + (_4652 * 0.5)) + _4653)) - (((_4649 / (1.0 + (_4650 * powr(_4662, _4651)))) + (_4652 * _4662)) + _4653));
                        break;
                    } while(false);
                    float _4687 = precise::max(precise::max(_1847.x, _1847.y), _1847.z);
                    _4705 = precise::min(1.0 - (_4687 * sheenELutTexture.sample(brdfLutSampler, float2(_2144, _1846), level(0.0)).x), 1.0 - (_4687 * sheenELutTexture.sample(brdfLutSampler, float2(_3544, _1846), level(0.0)).x));
                    _4706 = _4289 * (((_1847 * (((2.0 + (1.0 / _4570)) * powr(1.0 - (_3546 * _3546), 0.5 / _4570)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _4624) + _4672) * ((4.0 * _2144) * _3544)), 0.0, 1.0)) * _3544);
                }
                else
                {
                    _4705 = 1.0;
                    _4706 = float3(0.0);
                }
                _3486 = _3485 + mix(_4706 + (mix(_4524, _4523, _3415) * _4705), _4566, _3419);
            }
            _4712 = _3426 + _3485;
        }
        else
        {
            _4712 = _3426;
        }
        float2 _4719 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _4734 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _4719) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _4719) + Material.uvTransform[9u].z));
        float3 _4742 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _4734.xyz;
        float3 _4751;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _4751 = _4742 + _375.xyz;
        }
        else
        {
            _4751 = (_4742 * (float3(1.0) - _3419)) + _4712;
        }
        float4 _4762;
        if (Material.materialFlags.x == 1u)
        {
            if (_375.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _4761;
            _4761.w = 1.0;
            _4762 = _4761;
        }
        else
        {
            _4762 = _375;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _4849 = float4(_4751, _4762.w);
            break;
        }
        float3 _4779 = _4751 * Frame.iblParams.x;
        float3 _4838;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _4837;
            do
            {
                float _4805 = precise::min(_4779.x, precise::min(_4779.y, _4779.z));
                float _4813;
                if (_4805 < 0.07999999821186065673828125)
                {
                    _4813 = _4805 - ((6.25 * _4805) * _4805);
                }
                else
                {
                    _4813 = 0.039999999105930328369140625;
                }
                float3 _4815 = _4779 - float3(_4813);
                float _4820 = precise::max(_4815.x, precise::max(_4815.y, _4815.z));
                if (_4820 < 0.7599999904632568359375)
                {
                    _4837 = _4815;
                    break;
                }
                float _4826 = 1.0 - (0.0576000027358531951904296875 / (_4820 + (-0.519999980926513671875)));
                _4837 = mix(_4815 * (_4826 / _4820), float3(1.0) * _4826, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_4820 - _4826)) + 1.0))));
                break;
            } while(false);
            _4838 = _4837;
        }
        else
        {
            float3 _4798;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _4787 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _4779;
                _4798 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_4787 * (_4787 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_4787 * ((_4787 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _4798 = _4779;
            }
            _4838 = _4798;
        }
        float3 _4843;
        if (Frame.frameFlags.x != 0u)
        {
            _4843 = powr(_4838, float3(0.454545438289642333984375));
        }
        else
        {
            _4843 = _4838;
        }
        _4849 = float4(_4843, _4762.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _4849;
    return out;
}

