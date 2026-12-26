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

constant float4 _324 = {};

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
    float4 _4828;
    do
    {
        float2 _350 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _365 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _350) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _350) + Material.uvTransform[1u].z));
        float4 _367 = (Material.baseColorFactor * _365) * in.in_var_COLOR0;
        float4 _374;
        if (Material.materialFlags.x == 0u)
        {
            float4 _373 = _367;
            _373.w = 1.0;
            _374 = _373;
        }
        else
        {
            _374 = _367;
        }
        float3 _378 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _379 = fast::normalize(_378);
        float3 _380 = fast::normalize(in.in_var_TANGENT);
        float3 _381 = fast::normalize(in.in_var_BINORMAL);
        float3 _382 = fast::normalize(in.in_var_NORMAL);
        float3 _383 = dfdx(in.in_var_WORLD_POSITION);
        float3 _384 = dfdy(in.in_var_WORLD_POSITION);
        float3 _385 = cross(_383, _384);
        float3 _403;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _402;
            if (dot(_385, _385) > 1.0000000031710768509710513471353e-30)
            {
                float3 _394 = fast::normalize(_385);
                float3 _401;
                if (dot(_394, _378) < 0.0)
                {
                    _401 = -_394;
                }
                else
                {
                    _401 = _394;
                }
                _402 = _401;
            }
            else
            {
                _402 = _382;
            }
            _403 = _402;
        }
        else
        {
            _403 = _382;
        }
        float3 _410;
        float3 _411;
        float3 _412;
        if (!gl_FrontFacing)
        {
            _410 = -_381;
            _411 = -_380;
            _412 = -_403;
        }
        else
        {
            _410 = _381;
            _411 = _380;
            _412 = _403;
        }
        float2 _419 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _434 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _419) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _419) + Material.uvTransform[5u].z));
        bool _443;
        if (Material.materialFlags.z != 0u)
        {
            _443 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _443 = false;
        }
        float3 _462;
        if (_443)
        {
            float3 _452 = fast::normalize(((_434.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _462 = fast::normalize(((_411 * _452.x) + (_410 * _452.y)) + (_412 * _452.z));
        }
        else
        {
            _462 = _412;
        }
        float2 _469 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _484 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _469) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _469) + Material.uvTransform[3u].z));
        float2 _500 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _513 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _500) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _500) + MaterialExt.uvTransformExt[1u].z);
        bool _516 = MaterialExt.extFlags.z == 0u;
        float4 _581;
        if (_516)
        {
            _581 = clearcoatTexture.sample(clearcoatSampler, _513);
        }
        else
        {
            uint _520 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _528;
            if (_520 == 0u)
            {
                _528 = clearcoatTexture.sample(clearcoatSampler, _513);
            }
            else
            {
                _528 = float4(0.0);
            }
            float4 _536;
            if (_520 == 1u)
            {
                _536 = clearcoatTexture.sample(sheenSampler, _513);
            }
            else
            {
                _536 = _528;
            }
            float4 _544;
            if (_520 == 2u)
            {
                _544 = clearcoatTexture.sample(specularSampler, _513);
            }
            else
            {
                _544 = _536;
            }
            float4 _552;
            if (_520 == 3u)
            {
                _552 = clearcoatTexture.sample(iridescenceSampler, _513);
            }
            else
            {
                _552 = _544;
            }
            float4 _560;
            if (_520 == 4u)
            {
                _560 = clearcoatTexture.sample(anisotropySampler, _513);
            }
            else
            {
                _560 = _552;
            }
            float4 _568;
            if (_520 == 5u)
            {
                _568 = clearcoatTexture.sample(transmissionSampler, _513);
            }
            else
            {
                _568 = _560;
            }
            float4 _576;
            if (_520 == 6u)
            {
                _576 = clearcoatTexture.sample(diffuseTransmissionSampler, _513);
            }
            else
            {
                _576 = _568;
            }
            _581 = _576;
        }
        float2 _587 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _600 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _587) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _587) + MaterialExt.uvTransformExt[3u].z);
        float4 _665;
        if (_516)
        {
            _665 = clearcoatRoughnessTexture.sample(clearcoatSampler, _600);
        }
        else
        {
            uint _604 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _612;
            if (_604 == 0u)
            {
                _612 = clearcoatRoughnessTexture.sample(clearcoatSampler, _600);
            }
            else
            {
                _612 = float4(0.0);
            }
            float4 _620;
            if (_604 == 1u)
            {
                _620 = clearcoatRoughnessTexture.sample(sheenSampler, _600);
            }
            else
            {
                _620 = _612;
            }
            float4 _628;
            if (_604 == 2u)
            {
                _628 = clearcoatRoughnessTexture.sample(specularSampler, _600);
            }
            else
            {
                _628 = _620;
            }
            float4 _636;
            if (_604 == 3u)
            {
                _636 = clearcoatRoughnessTexture.sample(iridescenceSampler, _600);
            }
            else
            {
                _636 = _628;
            }
            float4 _644;
            if (_604 == 4u)
            {
                _644 = clearcoatRoughnessTexture.sample(anisotropySampler, _600);
            }
            else
            {
                _644 = _636;
            }
            float4 _652;
            if (_604 == 5u)
            {
                _652 = clearcoatRoughnessTexture.sample(transmissionSampler, _600);
            }
            else
            {
                _652 = _644;
            }
            float4 _660;
            if (_604 == 6u)
            {
                _660 = clearcoatRoughnessTexture.sample(diffuseTransmissionSampler, _600);
            }
            else
            {
                _660 = _652;
            }
            _665 = _660;
        }
        float2 _671 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _684 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _671) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _671) + MaterialExt.uvTransformExt[5u].z);
        float4 _749;
        if (_516)
        {
            _749 = clearcoatNormalTexture.sample(clearcoatSampler, _684);
        }
        else
        {
            uint _688 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _696;
            if (_688 == 0u)
            {
                _696 = clearcoatNormalTexture.sample(clearcoatSampler, _684);
            }
            else
            {
                _696 = float4(0.0);
            }
            float4 _704;
            if (_688 == 1u)
            {
                _704 = clearcoatNormalTexture.sample(sheenSampler, _684);
            }
            else
            {
                _704 = _696;
            }
            float4 _712;
            if (_688 == 2u)
            {
                _712 = clearcoatNormalTexture.sample(specularSampler, _684);
            }
            else
            {
                _712 = _704;
            }
            float4 _720;
            if (_688 == 3u)
            {
                _720 = clearcoatNormalTexture.sample(iridescenceSampler, _684);
            }
            else
            {
                _720 = _712;
            }
            float4 _728;
            if (_688 == 4u)
            {
                _728 = clearcoatNormalTexture.sample(anisotropySampler, _684);
            }
            else
            {
                _728 = _720;
            }
            float4 _736;
            if (_688 == 5u)
            {
                _736 = clearcoatNormalTexture.sample(transmissionSampler, _684);
            }
            else
            {
                _736 = _728;
            }
            float4 _744;
            if (_688 == 6u)
            {
                _744 = clearcoatNormalTexture.sample(diffuseTransmissionSampler, _684);
            }
            else
            {
                _744 = _736;
            }
            _749 = _744;
        }
        float2 _755 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _768 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _755) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _755) + MaterialExt.uvTransformExt[7u].z);
        float4 _833;
        if (_516)
        {
            _833 = sheenColorTexture.sample(sheenSampler, _768);
        }
        else
        {
            uint _772 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _780;
            if (_772 == 0u)
            {
                _780 = sheenColorTexture.sample(clearcoatSampler, _768);
            }
            else
            {
                _780 = float4(0.0);
            }
            float4 _788;
            if (_772 == 1u)
            {
                _788 = sheenColorTexture.sample(sheenSampler, _768);
            }
            else
            {
                _788 = _780;
            }
            float4 _796;
            if (_772 == 2u)
            {
                _796 = sheenColorTexture.sample(specularSampler, _768);
            }
            else
            {
                _796 = _788;
            }
            float4 _804;
            if (_772 == 3u)
            {
                _804 = sheenColorTexture.sample(iridescenceSampler, _768);
            }
            else
            {
                _804 = _796;
            }
            float4 _812;
            if (_772 == 4u)
            {
                _812 = sheenColorTexture.sample(anisotropySampler, _768);
            }
            else
            {
                _812 = _804;
            }
            float4 _820;
            if (_772 == 5u)
            {
                _820 = sheenColorTexture.sample(transmissionSampler, _768);
            }
            else
            {
                _820 = _812;
            }
            float4 _828;
            if (_772 == 6u)
            {
                _828 = sheenColorTexture.sample(diffuseTransmissionSampler, _768);
            }
            else
            {
                _828 = _820;
            }
            _833 = _828;
        }
        float2 _839 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _852 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _839) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _839) + MaterialExt.uvTransformExt[9u].z);
        float4 _917;
        if (_516)
        {
            _917 = sheenRoughnessTexture.sample(sheenSampler, _852);
        }
        else
        {
            uint _856 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _864;
            if (_856 == 0u)
            {
                _864 = sheenRoughnessTexture.sample(clearcoatSampler, _852);
            }
            else
            {
                _864 = float4(0.0);
            }
            float4 _872;
            if (_856 == 1u)
            {
                _872 = sheenRoughnessTexture.sample(sheenSampler, _852);
            }
            else
            {
                _872 = _864;
            }
            float4 _880;
            if (_856 == 2u)
            {
                _880 = sheenRoughnessTexture.sample(specularSampler, _852);
            }
            else
            {
                _880 = _872;
            }
            float4 _888;
            if (_856 == 3u)
            {
                _888 = sheenRoughnessTexture.sample(iridescenceSampler, _852);
            }
            else
            {
                _888 = _880;
            }
            float4 _896;
            if (_856 == 4u)
            {
                _896 = sheenRoughnessTexture.sample(anisotropySampler, _852);
            }
            else
            {
                _896 = _888;
            }
            float4 _904;
            if (_856 == 5u)
            {
                _904 = sheenRoughnessTexture.sample(transmissionSampler, _852);
            }
            else
            {
                _904 = _896;
            }
            float4 _912;
            if (_856 == 6u)
            {
                _912 = sheenRoughnessTexture.sample(diffuseTransmissionSampler, _852);
            }
            else
            {
                _912 = _904;
            }
            _917 = _912;
        }
        float2 _923 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _936 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _923) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _923) + MaterialExt.uvTransformExt[11u].z);
        float4 _1001;
        if (_516)
        {
            _1001 = specularTexture.sample(specularSampler, _936);
        }
        else
        {
            uint _940 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _948;
            if (_940 == 0u)
            {
                _948 = specularTexture.sample(clearcoatSampler, _936);
            }
            else
            {
                _948 = float4(0.0);
            }
            float4 _956;
            if (_940 == 1u)
            {
                _956 = specularTexture.sample(sheenSampler, _936);
            }
            else
            {
                _956 = _948;
            }
            float4 _964;
            if (_940 == 2u)
            {
                _964 = specularTexture.sample(specularSampler, _936);
            }
            else
            {
                _964 = _956;
            }
            float4 _972;
            if (_940 == 3u)
            {
                _972 = specularTexture.sample(iridescenceSampler, _936);
            }
            else
            {
                _972 = _964;
            }
            float4 _980;
            if (_940 == 4u)
            {
                _980 = specularTexture.sample(anisotropySampler, _936);
            }
            else
            {
                _980 = _972;
            }
            float4 _988;
            if (_940 == 5u)
            {
                _988 = specularTexture.sample(transmissionSampler, _936);
            }
            else
            {
                _988 = _980;
            }
            float4 _996;
            if (_940 == 6u)
            {
                _996 = specularTexture.sample(diffuseTransmissionSampler, _936);
            }
            else
            {
                _996 = _988;
            }
            _1001 = _996;
        }
        float2 _1007 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _1020 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _1007) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _1007) + MaterialExt.uvTransformExt[13u].z);
        float4 _1085;
        if (_516)
        {
            _1085 = specularColorTexture.sample(specularSampler, _1020);
        }
        else
        {
            uint _1024 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _1032;
            if (_1024 == 0u)
            {
                _1032 = specularColorTexture.sample(clearcoatSampler, _1020);
            }
            else
            {
                _1032 = float4(0.0);
            }
            float4 _1040;
            if (_1024 == 1u)
            {
                _1040 = specularColorTexture.sample(sheenSampler, _1020);
            }
            else
            {
                _1040 = _1032;
            }
            float4 _1048;
            if (_1024 == 2u)
            {
                _1048 = specularColorTexture.sample(specularSampler, _1020);
            }
            else
            {
                _1048 = _1040;
            }
            float4 _1056;
            if (_1024 == 3u)
            {
                _1056 = specularColorTexture.sample(iridescenceSampler, _1020);
            }
            else
            {
                _1056 = _1048;
            }
            float4 _1064;
            if (_1024 == 4u)
            {
                _1064 = specularColorTexture.sample(anisotropySampler, _1020);
            }
            else
            {
                _1064 = _1056;
            }
            float4 _1072;
            if (_1024 == 5u)
            {
                _1072 = specularColorTexture.sample(transmissionSampler, _1020);
            }
            else
            {
                _1072 = _1064;
            }
            float4 _1080;
            if (_1024 == 6u)
            {
                _1080 = specularColorTexture.sample(diffuseTransmissionSampler, _1020);
            }
            else
            {
                _1080 = _1072;
            }
            _1085 = _1080;
        }
        float2 _1091 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _1104 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _1091) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _1091) + MaterialExt.uvTransformExt[15u].z);
        float4 _1169;
        if (_516)
        {
            _1169 = iridescenceTexture.sample(iridescenceSampler, _1104);
        }
        else
        {
            uint _1108 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _1116;
            if (_1108 == 0u)
            {
                _1116 = iridescenceTexture.sample(clearcoatSampler, _1104);
            }
            else
            {
                _1116 = float4(0.0);
            }
            float4 _1124;
            if (_1108 == 1u)
            {
                _1124 = iridescenceTexture.sample(sheenSampler, _1104);
            }
            else
            {
                _1124 = _1116;
            }
            float4 _1132;
            if (_1108 == 2u)
            {
                _1132 = iridescenceTexture.sample(specularSampler, _1104);
            }
            else
            {
                _1132 = _1124;
            }
            float4 _1140;
            if (_1108 == 3u)
            {
                _1140 = iridescenceTexture.sample(iridescenceSampler, _1104);
            }
            else
            {
                _1140 = _1132;
            }
            float4 _1148;
            if (_1108 == 4u)
            {
                _1148 = iridescenceTexture.sample(anisotropySampler, _1104);
            }
            else
            {
                _1148 = _1140;
            }
            float4 _1156;
            if (_1108 == 5u)
            {
                _1156 = iridescenceTexture.sample(transmissionSampler, _1104);
            }
            else
            {
                _1156 = _1148;
            }
            float4 _1164;
            if (_1108 == 6u)
            {
                _1164 = iridescenceTexture.sample(diffuseTransmissionSampler, _1104);
            }
            else
            {
                _1164 = _1156;
            }
            _1169 = _1164;
        }
        float2 _1175 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1188 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _1175) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _1175) + MaterialExt.uvTransformExt[17u].z);
        float4 _1253;
        if (_516)
        {
            _1253 = iridescenceThicknessTexture.sample(iridescenceSampler, _1188);
        }
        else
        {
            uint _1192 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1200;
            if (_1192 == 0u)
            {
                _1200 = iridescenceThicknessTexture.sample(clearcoatSampler, _1188);
            }
            else
            {
                _1200 = float4(0.0);
            }
            float4 _1208;
            if (_1192 == 1u)
            {
                _1208 = iridescenceThicknessTexture.sample(sheenSampler, _1188);
            }
            else
            {
                _1208 = _1200;
            }
            float4 _1216;
            if (_1192 == 2u)
            {
                _1216 = iridescenceThicknessTexture.sample(specularSampler, _1188);
            }
            else
            {
                _1216 = _1208;
            }
            float4 _1224;
            if (_1192 == 3u)
            {
                _1224 = iridescenceThicknessTexture.sample(iridescenceSampler, _1188);
            }
            else
            {
                _1224 = _1216;
            }
            float4 _1232;
            if (_1192 == 4u)
            {
                _1232 = iridescenceThicknessTexture.sample(anisotropySampler, _1188);
            }
            else
            {
                _1232 = _1224;
            }
            float4 _1240;
            if (_1192 == 5u)
            {
                _1240 = iridescenceThicknessTexture.sample(transmissionSampler, _1188);
            }
            else
            {
                _1240 = _1232;
            }
            float4 _1248;
            if (_1192 == 6u)
            {
                _1248 = iridescenceThicknessTexture.sample(diffuseTransmissionSampler, _1188);
            }
            else
            {
                _1248 = _1240;
            }
            _1253 = _1248;
        }
        float2 _1259 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1272 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1259) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1259) + MaterialExt.uvTransformExt[19u].z);
        float4 _1337;
        if (_516)
        {
            _1337 = anisotropyTexture.sample(anisotropySampler, _1272);
        }
        else
        {
            uint _1276 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1284;
            if (_1276 == 0u)
            {
                _1284 = anisotropyTexture.sample(clearcoatSampler, _1272);
            }
            else
            {
                _1284 = float4(0.0);
            }
            float4 _1292;
            if (_1276 == 1u)
            {
                _1292 = anisotropyTexture.sample(sheenSampler, _1272);
            }
            else
            {
                _1292 = _1284;
            }
            float4 _1300;
            if (_1276 == 2u)
            {
                _1300 = anisotropyTexture.sample(specularSampler, _1272);
            }
            else
            {
                _1300 = _1292;
            }
            float4 _1308;
            if (_1276 == 3u)
            {
                _1308 = anisotropyTexture.sample(iridescenceSampler, _1272);
            }
            else
            {
                _1308 = _1300;
            }
            float4 _1316;
            if (_1276 == 4u)
            {
                _1316 = anisotropyTexture.sample(anisotropySampler, _1272);
            }
            else
            {
                _1316 = _1308;
            }
            float4 _1324;
            if (_1276 == 5u)
            {
                _1324 = anisotropyTexture.sample(transmissionSampler, _1272);
            }
            else
            {
                _1324 = _1316;
            }
            float4 _1332;
            if (_1276 == 6u)
            {
                _1332 = anisotropyTexture.sample(diffuseTransmissionSampler, _1272);
            }
            else
            {
                _1332 = _1324;
            }
            _1337 = _1332;
        }
        float2 _1343 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1356 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1343) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1343) + MaterialExt.uvTransformExt[29u].z);
        float4 _1421;
        if (_516)
        {
            _1421 = retroreflectionTexture.sample(anisotropySampler, _1356);
        }
        else
        {
            uint _1360 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1368;
            if (_1360 == 0u)
            {
                _1368 = retroreflectionTexture.sample(clearcoatSampler, _1356);
            }
            else
            {
                _1368 = float4(0.0);
            }
            float4 _1376;
            if (_1360 == 1u)
            {
                _1376 = retroreflectionTexture.sample(sheenSampler, _1356);
            }
            else
            {
                _1376 = _1368;
            }
            float4 _1384;
            if (_1360 == 2u)
            {
                _1384 = retroreflectionTexture.sample(specularSampler, _1356);
            }
            else
            {
                _1384 = _1376;
            }
            float4 _1392;
            if (_1360 == 3u)
            {
                _1392 = retroreflectionTexture.sample(iridescenceSampler, _1356);
            }
            else
            {
                _1392 = _1384;
            }
            float4 _1400;
            if (_1360 == 4u)
            {
                _1400 = retroreflectionTexture.sample(anisotropySampler, _1356);
            }
            else
            {
                _1400 = _1392;
            }
            float4 _1408;
            if (_1360 == 5u)
            {
                _1408 = retroreflectionTexture.sample(transmissionSampler, _1356);
            }
            else
            {
                _1408 = _1400;
            }
            float4 _1416;
            if (_1360 == 6u)
            {
                _1416 = retroreflectionTexture.sample(diffuseTransmissionSampler, _1356);
            }
            else
            {
                _1416 = _1408;
            }
            _1421 = _1416;
        }
        float2 _1427 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _1440 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _1427) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _1427) + MaterialExt.uvTransformExt[21u].z);
        float4 _1505;
        if (_516)
        {
            _1505 = transmissionTexture.sample(transmissionSampler, _1440);
        }
        else
        {
            uint _1444 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _1452;
            if (_1444 == 0u)
            {
                _1452 = transmissionTexture.sample(clearcoatSampler, _1440);
            }
            else
            {
                _1452 = float4(0.0);
            }
            float4 _1460;
            if (_1444 == 1u)
            {
                _1460 = transmissionTexture.sample(sheenSampler, _1440);
            }
            else
            {
                _1460 = _1452;
            }
            float4 _1468;
            if (_1444 == 2u)
            {
                _1468 = transmissionTexture.sample(specularSampler, _1440);
            }
            else
            {
                _1468 = _1460;
            }
            float4 _1476;
            if (_1444 == 3u)
            {
                _1476 = transmissionTexture.sample(iridescenceSampler, _1440);
            }
            else
            {
                _1476 = _1468;
            }
            float4 _1484;
            if (_1444 == 4u)
            {
                _1484 = transmissionTexture.sample(anisotropySampler, _1440);
            }
            else
            {
                _1484 = _1476;
            }
            float4 _1492;
            if (_1444 == 5u)
            {
                _1492 = transmissionTexture.sample(transmissionSampler, _1440);
            }
            else
            {
                _1492 = _1484;
            }
            float4 _1500;
            if (_1444 == 6u)
            {
                _1500 = transmissionTexture.sample(diffuseTransmissionSampler, _1440);
            }
            else
            {
                _1500 = _1492;
            }
            _1505 = _1500;
        }
        float2 _1511 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _1524 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _1511) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _1511) + MaterialExt.uvTransformExt[23u].z);
        float4 _1589;
        if (_516)
        {
            _1589 = thicknessTexture.sample(transmissionSampler, _1524);
        }
        else
        {
            uint _1528 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _1536;
            if (_1528 == 0u)
            {
                _1536 = thicknessTexture.sample(clearcoatSampler, _1524);
            }
            else
            {
                _1536 = float4(0.0);
            }
            float4 _1544;
            if (_1528 == 1u)
            {
                _1544 = thicknessTexture.sample(sheenSampler, _1524);
            }
            else
            {
                _1544 = _1536;
            }
            float4 _1552;
            if (_1528 == 2u)
            {
                _1552 = thicknessTexture.sample(specularSampler, _1524);
            }
            else
            {
                _1552 = _1544;
            }
            float4 _1560;
            if (_1528 == 3u)
            {
                _1560 = thicknessTexture.sample(iridescenceSampler, _1524);
            }
            else
            {
                _1560 = _1552;
            }
            float4 _1568;
            if (_1528 == 4u)
            {
                _1568 = thicknessTexture.sample(anisotropySampler, _1524);
            }
            else
            {
                _1568 = _1560;
            }
            float4 _1576;
            if (_1528 == 5u)
            {
                _1576 = thicknessTexture.sample(transmissionSampler, _1524);
            }
            else
            {
                _1576 = _1568;
            }
            float4 _1584;
            if (_1528 == 6u)
            {
                _1584 = thicknessTexture.sample(diffuseTransmissionSampler, _1524);
            }
            else
            {
                _1584 = _1576;
            }
            _1589 = _1584;
        }
        float2 _1595 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _1608 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _1595) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _1595) + MaterialExt.uvTransformExt[25u].z);
        float4 _1673;
        if (_516)
        {
            _1673 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1608);
        }
        else
        {
            uint _1612 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _1620;
            if (_1612 == 0u)
            {
                _1620 = diffuseTransmissionTexture.sample(clearcoatSampler, _1608);
            }
            else
            {
                _1620 = float4(0.0);
            }
            float4 _1628;
            if (_1612 == 1u)
            {
                _1628 = diffuseTransmissionTexture.sample(sheenSampler, _1608);
            }
            else
            {
                _1628 = _1620;
            }
            float4 _1636;
            if (_1612 == 2u)
            {
                _1636 = diffuseTransmissionTexture.sample(specularSampler, _1608);
            }
            else
            {
                _1636 = _1628;
            }
            float4 _1644;
            if (_1612 == 3u)
            {
                _1644 = diffuseTransmissionTexture.sample(iridescenceSampler, _1608);
            }
            else
            {
                _1644 = _1636;
            }
            float4 _1652;
            if (_1612 == 4u)
            {
                _1652 = diffuseTransmissionTexture.sample(anisotropySampler, _1608);
            }
            else
            {
                _1652 = _1644;
            }
            float4 _1660;
            if (_1612 == 5u)
            {
                _1660 = diffuseTransmissionTexture.sample(transmissionSampler, _1608);
            }
            else
            {
                _1660 = _1652;
            }
            float4 _1668;
            if (_1612 == 6u)
            {
                _1668 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _1608);
            }
            else
            {
                _1668 = _1660;
            }
            _1673 = _1668;
        }
        float2 _1679 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _1692 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _1679) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _1679) + MaterialExt.uvTransformExt[27u].z);
        float4 _1757;
        if (_516)
        {
            _1757 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1692);
        }
        else
        {
            uint _1696 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _1704;
            if (_1696 == 0u)
            {
                _1704 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _1692);
            }
            else
            {
                _1704 = float4(0.0);
            }
            float4 _1712;
            if (_1696 == 1u)
            {
                _1712 = diffuseTransmissionColorTexture.sample(sheenSampler, _1692);
            }
            else
            {
                _1712 = _1704;
            }
            float4 _1720;
            if (_1696 == 2u)
            {
                _1720 = diffuseTransmissionColorTexture.sample(specularSampler, _1692);
            }
            else
            {
                _1720 = _1712;
            }
            float4 _1728;
            if (_1696 == 3u)
            {
                _1728 = diffuseTransmissionColorTexture.sample(iridescenceSampler, _1692);
            }
            else
            {
                _1728 = _1720;
            }
            float4 _1736;
            if (_1696 == 4u)
            {
                _1736 = diffuseTransmissionColorTexture.sample(anisotropySampler, _1692);
            }
            else
            {
                _1736 = _1728;
            }
            float4 _1744;
            if (_1696 == 5u)
            {
                _1744 = diffuseTransmissionColorTexture.sample(transmissionSampler, _1692);
            }
            else
            {
                _1744 = _1736;
            }
            float4 _1752;
            if (_1696 == 6u)
            {
                _1752 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _1692);
            }
            else
            {
                _1752 = _1744;
            }
            _1757 = _1752;
        }
        float2 _1764 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1779 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1764) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1764) + Material.uvTransform[7u].z));
        float _1796;
        float3 _1797;
        if (Material.materialFlags2.x != 0u)
        {
            _1796 = Material.extParams0.y;
            _1797 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1796 = 1.5;
            _1797 = float3(0.039999999105930328369140625);
        }
        bool _1799 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1823;
        float3 _1824;
        if (_1799)
        {
            float3 _1815;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1815 = MaterialExt.sheen.xyz * _833.xyz;
            }
            else
            {
                _1815 = MaterialExt.sheen.xyz;
            }
            float _1822;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1822 = MaterialExt.sheen.w * _917.w;
            }
            else
            {
                _1822 = MaterialExt.sheen.w;
            }
            _1823 = _1822;
            _1824 = _1815;
        }
        else
        {
            _1823 = 0.0;
            _1824 = float3(0.0);
        }
        bool _1826 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1878;
        float3 _1879;
        float _1880;
        if (_1826)
        {
            float _1842;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1842 = MaterialExt.clearcoat.x * _581.x;
            }
            else
            {
                _1842 = MaterialExt.clearcoat.x;
            }
            float _1849;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1849 = MaterialExt.clearcoat.y * _665.y;
            }
            else
            {
                _1849 = MaterialExt.clearcoat.y;
            }
            float3 _1876;
            do
            {
                bool _1857;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1857 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1857 = false;
                }
                if (_1857)
                {
                    float3 _1867 = fast::normalize(((_749.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1876 = ((_411 * _1867.x) + (_410 * _1867.y)) + (_412 * _1867.z);
                    break;
                }
                _1876 = _412;
                break;
            } while(false);
            _1878 = _1842;
            _1879 = _1876;
            _1880 = fast::clamp(_1849, 0.0, 1.0);
        }
        else
        {
            _1878 = 0.0;
            _1879 = _412;
            _1880 = 0.0;
        }
        bool3 _1881 = bool3(_1826);
        float3 _1914;
        float3 _1915;
        float _1916;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1895;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1894 = float4(1.0);
                _1894.w = _1001.w;
                _1895 = _1894;
            }
            else
            {
                _1895 = float4(1.0);
            }
            float4 _1901;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1901 = float4(_1085.x, _1085.y, _1085.z, _1895.w);
            }
            else
            {
                _1901 = _1895;
            }
            float _1912 = MaterialExt.specular.w * _1901.w;
            _1914 = precise::min((_1797 * MaterialExt.specular.xyz) * _1901.xyz, float3(1.0));
            _1915 = float3(_1912);
            _1916 = _1912;
        }
        else
        {
            _1914 = _1797;
            _1915 = float3(1.0);
            _1916 = 1.0;
        }
        bool _1918 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _1940;
        float _1941;
        if (_1918)
        {
            float _1931;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _1931 = MaterialExt.transmission.x * _1505.x;
            }
            else
            {
                _1931 = MaterialExt.transmission.x;
            }
            float _1939;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _1939 = MaterialExt.transmission.y;
            }
            else
            {
                _1939 = 0.0;
            }
            _1940 = _1931;
            _1941 = _1939;
        }
        else
        {
            _1940 = 0.0;
            _1941 = 0.0;
        }
        bool _1943 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _1962;
        float3 _1963;
        float _1964;
        if (_1943)
        {
            float _1961;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _1961 = MaterialExt.transmission.z * _1589.y;
            }
            else
            {
                _1961 = MaterialExt.transmission.z;
            }
            _1962 = _1961;
            _1963 = MaterialExt.attenuation.xyz;
            _1964 = MaterialExt.transmission.w;
        }
        else
        {
            _1962 = 0.0;
            _1963 = float3(0.0);
            _1964 = 0.0;
        }
        bool _1966 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _2021;
        float3 _2022;
        float _2023;
        if (_1966)
        {
            float _1982;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _1982 = MaterialExt.diffuseTransmission.w * _1673.w;
            }
            else
            {
                _1982 = MaterialExt.diffuseTransmission.w;
            }
            float3 _1989;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _1989 = MaterialExt.diffuseTransmission.xyz * _1757.xyz;
            }
            else
            {
                _1989 = MaterialExt.diffuseTransmission.xyz;
            }
            float _2020;
            if (_1943)
            {
                _2020 = (_1962 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _2020 = 1.0;
            }
            _2021 = _1982;
            _2022 = _1989;
            _2023 = _2020;
        }
        else
        {
            _2021 = 0.0;
            _2022 = float3(0.0);
            _2023 = 1.0;
        }
        bool _2025 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _2052;
        float _2053;
        float _2054;
        if (_2025)
        {
            float _2042;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _2042 = MaterialExt.iridescence.x * _1169.x;
            }
            else
            {
                _2042 = MaterialExt.iridescence.x;
            }
            float _2051;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _2051 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1253.y);
            }
            else
            {
                _2051 = MaterialExt.iridescence.w;
            }
            _2052 = _2042;
            _2053 = MaterialExt.iridescence.y;
            _2054 = _2051;
        }
        else
        {
            _2052 = 0.0;
            _2053 = 1.2999999523162841796875;
            _2054 = 0.0;
        }
        bool _2056 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _2098;
        float3 _2099;
        float _2100;
        if (_2056)
        {
            float2 _2069;
            float _2070;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _2069 = (_1337.xy * 2.0) - float2(1.0);
                _2070 = _1337.z;
            }
            else
            {
                _2069 = float2(1.0, 0.0);
                _2070 = 1.0;
            }
            float _2073 = cos(MaterialExt.anisotropy.y);
            float _2074 = sin(MaterialExt.anisotropy.y);
            float3 _2084 = fast::normalize(float3((_2073 * _2069.x) - (_2074 * _2069.y), (_2074 * _2069.x) + (_2073 * _2069.y), 0.0));
            float3 _2092 = ((_411 * _2084.x) + (_410 * _2084.y)) + (_462 * _2084.z);
            _2098 = _2092;
            _2099 = cross(_412, _2092);
            _2100 = fast::clamp(MaterialExt.anisotropy.x * _2070, 0.0, 1.0);
        }
        else
        {
            _2098 = _411;
            _2099 = _410;
            _2100 = 0.0;
        }
        float _2116;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _2115;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _2115 = MaterialExt.retroreflection.x * _1421.x;
            }
            else
            {
                _2115 = MaterialExt.retroreflection.x;
            }
            _2116 = _2115;
        }
        else
        {
            _2116 = 0.0;
        }
        float _2117 = fast::clamp(fast::clamp(Material.pbrParams.y * _484.y, 0.0, 1.0), 0.0, 1.0);
        float _2119 = _2117 * _2117;
        float _2120 = dot(_462, _379);
        float _2121 = fast::clamp(_2120, 0.0, 1.0);
        float3 _2395;
        float3 _2396;
        float _2397;
        if (_2025)
        {
            float _2127;
            float _2133;
            bool _2134;
            float3 _2262;
            do
            {
                _2127 = mix(1.0, _2053, smoothstep(0.0, 0.02999999932944774627685546875, _2054));
                _2133 = 1.0 - ((1.0 / (_2127 * _2127)) * (1.0 - (_2121 * _2121)));
                _2134 = _2133 < 0.0;
                if (_2134)
                {
                    _2262 = float3(1.0);
                    break;
                }
                float _2137 = sqrt(_2133);
                float _2140 = (_2127 - 1.0) / (_2127 + 1.0);
                float _2141 = _2140 * _2140;
                float _2143 = fast::clamp(1.0 - _2121, 0.0, 1.0);
                float _2144 = _2143 * _2143;
                float _2149 = _2141 + ((1.0 - _2141) * ((_2143 * _2144) * _2144));
                float _2150 = 1.0 - _2149;
                bool _2151 = _2127 < 1.0;
                float _2153 = 0.0;
                float _2154 = 3.1415927410125732421875;
                float3 _2157 = sqrt(fast::clamp(_1914, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2160 = (float3(1.0) + _2157) / (float3(1.0) - _2157);
                float3 _2161 = float3(_2127);
                float3 _2164 = (_2160 - _2161) / (_2160 + _2161);
                float3 _2165 = _2164 * _2164;
                float _2167 = fast::clamp(1.0 - _2137, 0.0, 1.0);
                float _2168 = _2167 * _2167;
                float3 _2173 = _2165 + ((float3(1.0) - _2165) * ((_2167 * _2168) * _2168));
                float3 _2177 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2160.x < _2127));
                float3 _2183;
                if (_2160.y < _2127)
                {
                    float3 _2182 = _2177;
                    _2182.y = 3.1415927410125732421875;
                    _2183 = _2182;
                }
                else
                {
                    _2183 = _2177;
                }
                float3 _2189;
                if (_2160.z < _2127)
                {
                    float3 _2188 = _2183;
                    _2188.z = 3.1415927410125732421875;
                    _2189 = _2188;
                }
                else
                {
                    _2189 = _2183;
                }
                float _2192 = ((2.0 * _2127) * _2054) * _2137;
                float3 _2194 = float3(_2151 ? 0.0 : 3.1415927410125732421875) + _2189;
                float3 _2196 = fast::clamp(_2173 * _2149, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2197 = sqrt(_2196);
                float3 _2201 = (_2173 * (_2150 * _2150)) / (float3(1.0) - _2196);
                float3 _2206 = (_2201 - float3(_2150)) * _2197;
                float3 _2207 = _2194 * 1.0;
                float _2213 = _2192 * _2192;
                float3 _2217 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2192 * 6.2831850833333646733080968260765e-09)) + _2207)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2213 * (-3.9478415652677374052086090028268e-17)));
                _2217.x = _2217.x + ((1.6440829142538859741762280464172e-08 * cos((_2192 * 0.014073706232011318206787109375) + _2207.x)) * exp(_2213 * (-1.7876617164347408106550574302673e-07)));
                float3 _2235 = _2194 * 2.0;
                float3 _2244 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2192 * 1.2566370166666729346616193652153e-08)) + _2235)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2213 * (-1.5791366261070949620834436011307e-16)));
                _2244.x = _2244.x + ((1.6440829142538859741762280464172e-08 * cos((_2192 * 0.02814741246402263641357421875) + _2235.x)) * exp(_2213 * (-7.1506468657389632426202297210693e-07)));
                _2262 = precise::max(((float3(_2149) + _2201) + (_2206 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2217 * float3(9358914.0))) * 2.0))) + ((_2206 * _2197) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2244 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _2392;
            do
            {
                if (_2134)
                {
                    _2392 = float3(1.0);
                    break;
                }
                float _2267 = sqrt(_2133);
                float _2270 = (_2127 - 1.0) / (_2127 + 1.0);
                float _2271 = _2270 * _2270;
                float _2273 = fast::clamp(1.0 - _2121, 0.0, 1.0);
                float _2274 = _2273 * _2273;
                float _2279 = _2271 + ((1.0 - _2271) * ((_2273 * _2274) * _2274));
                float _2280 = 1.0 - _2279;
                bool _2281 = _2127 < 1.0;
                float _2283 = 0.0;
                float _2284 = 3.1415927410125732421875;
                float3 _2287 = sqrt(fast::clamp(_374.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _2290 = (float3(1.0) + _2287) / (float3(1.0) - _2287);
                float3 _2291 = float3(_2127);
                float3 _2294 = (_2290 - _2291) / (_2290 + _2291);
                float3 _2295 = _2294 * _2294;
                float _2297 = fast::clamp(1.0 - _2267, 0.0, 1.0);
                float _2298 = _2297 * _2297;
                float3 _2303 = _2295 + ((float3(1.0) - _2295) * ((_2297 * _2298) * _2298));
                float3 _2307 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_2290.x < _2127));
                float3 _2313;
                if (_2290.y < _2127)
                {
                    float3 _2312 = _2307;
                    _2312.y = 3.1415927410125732421875;
                    _2313 = _2312;
                }
                else
                {
                    _2313 = _2307;
                }
                float3 _2319;
                if (_2290.z < _2127)
                {
                    float3 _2318 = _2313;
                    _2318.z = 3.1415927410125732421875;
                    _2319 = _2318;
                }
                else
                {
                    _2319 = _2313;
                }
                float _2322 = ((2.0 * _2127) * _2054) * _2267;
                float3 _2324 = float3(_2281 ? 0.0 : 3.1415927410125732421875) + _2319;
                float3 _2326 = fast::clamp(_2303 * _2279, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _2327 = sqrt(_2326);
                float3 _2331 = (_2303 * (_2280 * _2280)) / (float3(1.0) - _2326);
                float3 _2336 = (_2331 - float3(_2280)) * _2327;
                float3 _2337 = _2324 * 1.0;
                float _2343 = _2322 * _2322;
                float3 _2347 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2322 * 6.2831850833333646733080968260765e-09)) + _2337)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2343 * (-3.9478415652677374052086090028268e-17)));
                _2347.x = _2347.x + ((1.6440829142538859741762280464172e-08 * cos((_2322 * 0.014073706232011318206787109375) + _2337.x)) * exp(_2343 * (-1.7876617164347408106550574302673e-07)));
                float3 _2365 = _2324 * 2.0;
                float3 _2374 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_2322 * 1.2566370166666729346616193652153e-08)) + _2365)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_2343 * (-1.5791366261070949620834436011307e-16)));
                _2374.x = _2374.x + ((1.6440829142538859741762280464172e-08 * cos((_2322 * 0.02814741246402263641357421875) + _2365.x)) * exp(_2343 * (-7.1506468657389632426202297210693e-07)));
                _2392 = precise::max(((float3(_2279) + _2331) + (_2336 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2347 * float3(9358914.0))) * 2.0))) + ((_2336 * _2327) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_2374 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _2395 = _2392;
            _2396 = _2262;
            _2397 = (_2054 == 0.0) ? 0.0 : _2052;
        }
        else
        {
            _2395 = float3(0.0);
            _2396 = float3(0.0);
            _2397 = _2052;
        }
        float3 _2410;
        if (_1826)
        {
            float3 _2402 = float3(0.959999978542327880859375);
            float3 _2403 = float3(1.0);
            _2410 = select(float3(0.0), float3(0.039999999105930328369140625), _1881) + (select(float3(1.0), float3(0.959999978542327880859375), _1881) * powr(fast::clamp(1.0 - fast::clamp(dot(_1879, _379), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _2410 = float3(0.0);
        }
        bool _2415 = (Frame.featureFlags.x & 1u) != 0u;
        float3 _2500;
        if (_2415)
        {
            float3 _2443 = _462 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float _2450 = _2443.y;
            float _2456 = _2443.z;
            float _2462 = _2443.x;
            _2500 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _2450)) + (Frame.shIrradiance[2].xyz * _2456)) + (Frame.shIrradiance[3].xyz * _2462)) + (Frame.shIrradiance[4].xyz * (_2462 * _2450))) + (Frame.shIrradiance[5].xyz * (_2450 * _2456))) + (Frame.shIrradiance[6].xyz * (((3.0 * _2456) * _2456) - 1.0))) + (Frame.shIrradiance[7].xyz * (_2462 * _2456))) + (Frame.shIrradiance[8].xyz * ((_2462 * _2462) - (_2450 * _2450))), float3(0.0));
        }
        else
        {
            _2500 = irradianceEnvTexture.sample(envSampler, (_462 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
        }
        float3 _2504 = (_2500 * Frame.iblParams.y) * _374.xyz;
        float3 _2614;
        if (_1966)
        {
            float3 _2507 = -_462;
            float3 _2592;
            if (_2415)
            {
                float3 _2535 = _2507 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
                float _2542 = _2535.y;
                float _2548 = _2535.z;
                float _2554 = _2535.x;
                _2592 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _2542)) + (Frame.shIrradiance[2].xyz * _2548)) + (Frame.shIrradiance[3].xyz * _2554)) + (Frame.shIrradiance[4].xyz * (_2554 * _2542))) + (Frame.shIrradiance[5].xyz * (_2542 * _2548))) + (Frame.shIrradiance[6].xyz * (((3.0 * _2548) * _2548) - 1.0))) + (Frame.shIrradiance[7].xyz * (_2554 * _2548))) + (Frame.shIrradiance[8].xyz * ((_2554 * _2554) - (_2542 * _2542))), float3(0.0));
            }
            else
            {
                _2592 = irradianceEnvTexture.sample(envSampler, (_2507 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
            }
            float3 _2594 = (_2592 * Frame.iblParams.y) * _2022;
            float3 _2611;
            if (_1943)
            {
                float3 _2610;
                do
                {
                    if (_1964 == 0.0)
                    {
                        _2610 = _2594;
                        break;
                    }
                    if (_2023 == 0.0)
                    {
                        _2610 = _2594;
                        break;
                    }
                    _2610 = powr(_1963, float3(precise::min(_2023 / _1964, 3.0000000054977557577780399428115e+38))) * _2594;
                    break;
                } while(false);
                _2611 = _2610;
            }
            else
            {
                _2611 = _2594;
            }
            _2614 = mix(_2504, _2611, float3(_2021));
        }
        else
        {
            _2614 = _2504;
        }
        float3 _3086;
        if (_1918)
        {
            float3 _3054;
            float _3055;
            if (_1941 != 0.0)
            {
                float _2745 = ((_1796 - 1.0) * 0.02500000037252902984619140625) * _1941;
                float _2746 = _1796 - _2745;
                float _2747 = _1796 + _2745;
                float3 _2748 = -_379;
                float3 _2749 = fast::normalize(_462);
                float3 _2751 = refract(_2748, _2749, 1.0 / _2746);
                float3 _2752 = -_2749;
                float _2753 = dot(_2751, _2751);
                bool _2758;
                if (_2753 > 0.0)
                {
                    _2758 = _2753 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2758 = false;
                }
                float3 _2762;
                if (_2758)
                {
                    _2762 = fast::normalize(_2751);
                }
                else
                {
                    _2762 = _2752;
                }
                float _2805;
                float _2806;
                bool _2813;
                float3 _2778 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2788 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2762 * _1962) * _2778), 1.0);
                float2 _2792 = _2788.xy / float2(_2788.w);
                float2 _2799 = float2((_2792.x * 0.5) + 0.5, 0.5 - (_2792.y * 0.5));
                float3 _2866;
                do
                {
                    _2805 = float(Frame.frameFlags.z & 65535u);
                    _2806 = log2(_2805);
                    float _2811 = _2806 * (_2117 * fast::clamp((_2746 * 2.0) - 2.0, 0.0, 1.0));
                    _2813 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_2813)
                    {
                        _2866 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2799, level(_2811)).xyz;
                        break;
                    }
                    float _2822 = exp2(_2811) - 1.0;
                    if (_2822 < 0.5)
                    {
                        _2866 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2799, level(0.0)).xyz;
                        break;
                    }
                    float _2832 = (0.5 * _2822) / _2805;
                    float _2835 = -_2832;
                    _2866 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2799 + float2(_2835)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2799 + float2(_2832, _2835)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2799 + float2(_2835, _2832)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2799 + float2(_2832)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2869 = refract(_2748, _2749, 1.0 / _1796);
                float _2870 = dot(_2869, _2869);
                bool _2875;
                if (_2870 > 0.0)
                {
                    _2875 = _2870 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2875 = false;
                }
                float3 _2879;
                if (_2875)
                {
                    _2879 = fast::normalize(_2869);
                }
                else
                {
                    _2879 = _2752;
                }
                float4 _2887 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_2879 * _1962) * _2778), 1.0);
                float2 _2891 = _2887.xy / float2(_2887.w);
                float2 _2898 = float2((_2891.x * 0.5) + 0.5, 0.5 - (_2891.y * 0.5));
                float3 _2958;
                do
                {
                    float _2905 = _2806 * (_2117 * fast::clamp((_1796 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2813)
                    {
                        _2958 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2898, level(_2905)).xyz;
                        break;
                    }
                    float _2914 = exp2(_2905) - 1.0;
                    if (_2914 < 0.5)
                    {
                        _2958 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2898, level(0.0)).xyz;
                        break;
                    }
                    float _2924 = (0.5 * _2914) / _2805;
                    float _2927 = -_2924;
                    _2958 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2898 + float2(_2927)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2898 + float2(_2924, _2927)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2898 + float2(_2927, _2924)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2898 + float2(_2924)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _2961 = refract(_2748, _2749, 1.0 / _2747);
                float _2962 = dot(_2961, _2961);
                bool _2967;
                if (_2962 > 0.0)
                {
                    _2967 = _2962 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2967 = false;
                }
                float3 _2971;
                if (_2967)
                {
                    _2971 = fast::normalize(_2961);
                }
                else
                {
                    _2971 = _2752;
                }
                float3 _2973 = (_2971 * _1962) * _2778;
                float4 _2980 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2973, 1.0);
                float2 _2984 = _2980.xy / float2(_2980.w);
                float2 _2991 = float2((_2984.x * 0.5) + 0.5, 0.5 - (_2984.y * 0.5));
                float3 _3051;
                do
                {
                    float _2998 = _2806 * (_2117 * fast::clamp((_2747 * 2.0) - 2.0, 0.0, 1.0));
                    if (_2813)
                    {
                        _3051 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2991, level(_2998)).xyz;
                        break;
                    }
                    float _3007 = exp2(_2998) - 1.0;
                    if (_3007 < 0.5)
                    {
                        _3051 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2991, level(0.0)).xyz;
                        break;
                    }
                    float _3017 = (0.5 * _3007) / _2805;
                    float _3020 = -_3017;
                    _3051 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2991 + float2(_3020)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2991 + float2(_3017, _3020)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2991 + float2(_3020, _3017)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2991 + float2(_3017)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _3054 = float3(_2866.x, _2958.y, _3051.z);
                _3055 = length(_2973);
            }
            else
            {
                float3 _2624 = fast::normalize(_462);
                float3 _2626 = refract(-_379, _2624, 1.0 / _1796);
                float _2628 = dot(_2626, _2626);
                bool _2633;
                if (_2628 > 0.0)
                {
                    _2633 = _2628 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _2633 = false;
                }
                float3 _2637;
                if (_2633)
                {
                    _2637 = fast::normalize(_2626);
                }
                else
                {
                    _2637 = -_2624;
                }
                float3 _2655 = (_2637 * _1962) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _2664 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _2655, 1.0);
                float2 _2668 = _2664.xy / float2(_2664.w);
                float2 _2675 = float2((_2668.x * 0.5) + 0.5, 0.5 - (_2668.y * 0.5));
                float3 _2742;
                do
                {
                    float _2681 = float(Frame.frameFlags.z & 65535u);
                    float _2687 = log2(_2681) * (_2117 * fast::clamp((_1796 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _2742 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2675, level(_2687)).xyz;
                        break;
                    }
                    float _2698 = exp2(_2687) - 1.0;
                    if (_2698 < 0.5)
                    {
                        _2742 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _2675, level(0.0)).xyz;
                        break;
                    }
                    float _2708 = (0.5 * _2698) / _2681;
                    float _2711 = -_2708;
                    _2742 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2675 + float2(_2711)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2675 + float2(_2708, _2711)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2675 + float2(_2711, _2708)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_2675 + float2(_2708)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _3054 = _2742;
                _3055 = length(_2655);
            }
            float3 _3069;
            do
            {
                if (_1964 == 0.0)
                {
                    _3069 = _3054;
                    break;
                }
                if (_3055 == 0.0)
                {
                    _3069 = _3054;
                    break;
                }
                _3069 = powr(_1963, float3(precise::min(_3055 / _1964, 3.0000000054977557577780399428115e+38))) * _3054;
                break;
            } while(false);
            float4 _3075 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(_2121, _2117), float2(0.0), float2(1.0)), level(0.0));
            _3086 = mix(_2614, ((float3(1.0) - ((_1914 * _3075.x) + (float3(1.0) * _3075.y))) * _3069) * _374.xyz, float3(_1940));
        }
        else
        {
            _3086 = _2614;
        }
        float2 _3088 = fast::clamp(float2(_2121, _2117), float2(0.0), float2(1.0));
        float4 _3092 = brdfLutTexture.sample(brdfLutSampler, _3088);
        float _3093 = 1.0 - _2117;
        float3 _3094 = float3(_3093);
        float _3097 = 1.0 - _2121;
        float _3098 = powr(_3097, 5.0);
        float _3101 = _3092.x;
        float _3103 = _3092.y;
        float3 _3106 = (((_374.xyz + ((precise::max(_3094, _374.xyz) - _374.xyz) * _3098)) * _3101) + float3(_3103)) * 1.0;
        float _3108 = 1.0 - (_3101 + _3103);
        float3 _3109 = float3(1.0) - _374.xyz;
        float3 _3112 = (_374.xyz + (_3109 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _3118 = _3106 + (((_3106 * _3108) * _3112) / (float3(1.0) - (_3112 * _3108)));
        float4 _3122 = brdfLutTexture.sample(brdfLutSampler, _3088);
        float _3127 = _3122.x;
        float _3129 = _3122.y;
        float3 _3132 = (((_1914 + ((precise::max(_3094, _1914) - _1914) * _3098)) * _3127) + float3(_3129)) * _1916;
        float _3134 = 1.0 - (_3127 + _3129);
        float3 _3135 = float3(1.0) - _1914;
        float3 _3138 = (_1914 + (_3135 * float3(0.0476190485060214996337890625))) * _1916;
        float3 _3144 = _3132 + (((_3132 * _3134) * _3138) / (float3(1.0) - (_3138 * _3134)));
        float3 _3206;
        if (_2056)
        {
            float _3175 = 1.0 - (_2100 * _3093);
            _3206 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_379, fast::normalize(mix(cross(cross(_2099, _379), _2099), _462, float3(((_3175 * _3175) * _3175) * _3175))))) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_2117 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3206 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_379, _462)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_2117 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _3207 = _3118 * _3206;
        float3 _3208 = mix(_3086, _3206, _3144);
        float3 _3224;
        float3 _3225;
        if (_2025)
        {
            float3 _3212 = float3(_2397);
            _3224 = mix(_3208, (_3086 * (1.0 - precise::max(_2396.x, precise::max(_2396.y, _2396.z)))) + (_2396 * _3206), _3212);
            _3225 = mix(_3207, _3206 * _2395, _3212);
        }
        else
        {
            _3224 = _3208;
            _3225 = _3207;
        }
        bool _3226 = _2116 != 0.0;
        float3 _3316;
        float3 _3317;
        if (_3226)
        {
            float3 _3231 = ((_462 * 2.0) * _2120) - _379;
            float3 _3293;
            if (_2056)
            {
                float _3262 = 1.0 - (_2100 * _3093);
                _3293 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3231, fast::normalize(mix(cross(cross(_2099, _3231), _2099), _462, float3(((_3262 * _3262) * _3262) * _3262))))) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_2117 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _3293 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_3231, _462)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_2117 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _3294 = _3118 * _3293;
            float3 _3295 = mix(_3086, _3293, _3144);
            float3 _3311;
            float3 _3312;
            if (_2025)
            {
                float3 _3299 = float3(_2397);
                _3311 = mix(_3295, (_3086 * (1.0 - precise::max(_2396.x, precise::max(_2396.y, _2396.z)))) + (_2396 * _3293), _3299);
                _3312 = mix(_3294, _3293 * _2395, _3299);
            }
            else
            {
                _3311 = _3295;
                _3312 = _3294;
            }
            float3 _3313 = float3(_2116);
            _3316 = mix(_3225, _3312, _3313);
            _3317 = mix(_3224, _3311, _3313);
        }
        else
        {
            _3316 = _3225;
            _3317 = _3224;
        }
        float3 _3344;
        if (_1826)
        {
            _3344 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_379, _1879)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1880 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _3344 = float3(0.0);
        }
        float _3392;
        float3 _3393;
        if (_1799)
        {
            float2 _3354 = float2(_2121, _1823);
            _3392 = 1.0 - (precise::max(precise::max(_1824.x, _1824.y), _1824.z) * sheenELutTexture.sample(brdfLutSampler, _3354, level(0.0)).x);
            _3393 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_379, _462)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_1823 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1824) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_3354, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _3392 = 1.0;
            _3393 = float3(0.0);
        }
        float3 _3394 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _484.z, 0.0, 1.0), 0.0, 1.0));
        float3 _3398 = _2410 * (_1826 ? _1878 : 0.0);
        float3 _3405 = mix(_3393 + (mix(_3317, _3316, _3394) * _3392), _3344, _3398) * (1.0 + (Material.pbrParams.w * (_1779.x - 1.0)));
        float3 _4691;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _3414 = ((_462 * 2.0) * _2120) - _379;
            bool _3418 = (Frame.featureFlags.x & 4u) != 0u;
            uint2 _3462;
            if (_3418)
            {
                uint2 _3436 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                _3462 = clusterCells._m0[_3436.x + (Frame.clusterDim.x * (_3436.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
            }
            else
            {
                _3462 = uint2(0u, min(Lights.lightInfo.x, 64u));
            }
            float3 _3464;
            _3464 = float3(0.0);
            float3 _3465;
            for (uint _3467 = 0u; _3467 < _3462.y; _3464 = _3465, _3467++)
            {
                uint _3474 = _3462.x + _3467;
                float4 _3504;
                float4 _3505;
                float4 _3506;
                float4 _3507;
                if (_3418)
                {
                    uint _3492 = 4u * clusterIndices._m0[_3474];
                    _3504 = clusterLights._m0[_3492];
                    _3505 = clusterLights._m0[_3492 + 1u];
                    _3506 = clusterLights._m0[_3492 + 2u];
                    _3507 = clusterLights._m0[_3492 + 3u];
                }
                else
                {
                    uint _3478 = 4u * _3474;
                    _3504 = Lights.lights[_3478];
                    _3505 = Lights.lights[_3478 + 1u];
                    _3506 = Lights.lights[_3478 + 2u];
                    _3507 = Lights.lights[_3478 + 3u];
                }
                uint _3509 = uint(_3507.y);
                bool _3510 = _3509 != 0u;
                float3 _3518;
                if (_3510)
                {
                    _3518 = _3506.xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _3518 = -_3504.xyz;
                }
                float3 _3519 = fast::normalize(_3518);
                float3 _3521 = fast::normalize(_3519 + _379);
                float _3523 = fast::clamp(dot(_462, _3519), 0.0, 1.0);
                float _3524 = dot(_462, _3521);
                float _3525 = fast::clamp(_3524, 0.0, 1.0);
                float _3545;
                if (_3510)
                {
                    float _3529 = length(_3518);
                    float _3544;
                    do
                    {
                        if (_3504.w <= 0.0)
                        {
                            _3544 = 1.0 / powr(_3529, 2.0);
                            break;
                        }
                        _3544 = precise::max(precise::min(1.0 - powr(_3529 / _3504.w, 4.0), 1.0), 0.0) / powr(_3529, 2.0);
                        break;
                    } while(false);
                    _3545 = _3544;
                }
                else
                {
                    _3545 = 1.0;
                }
                bool _3546 = _3509 == 2u;
                float _3569;
                if (_3546)
                {
                    float _3568;
                    do
                    {
                        float _3557 = dot(fast::normalize(_3504.xyz), fast::normalize(-_3518));
                        if (_3557 > _3507.x)
                        {
                            if (_3557 < _3506.w)
                            {
                                float _3566 = (_3557 - _3507.x) / (_3506.w - _3507.x);
                                _3568 = _3566 * _3566;
                                break;
                            }
                            _3568 = 1.0;
                            break;
                        }
                        _3568 = 0.0;
                        break;
                    } while(false);
                    _3569 = _3568;
                }
                else
                {
                    _3569 = 1.0;
                }
                float3 _3574 = _3505.xyz * ((_3545 * _3569) * _3505.w);
                uint _3578 = uint(precise::max(_3507.z, 0.0));
                uint _3581 = uint(precise::max(_3507.w, 1.0));
                bool _3582 = _3507.z >= 0.0;
                bool _3583 = _3509 == 0u;
                uint _3649;
                bool _3650;
                if (_3583)
                {
                    float _3624 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _3626;
                    bool _3629;
                    _3626 = _3578;
                    _3629 = false;
                    bool _3630;
                    uint _3627;
                    for (uint _3631 = 0u; _3631 < _3581; _3626 = _3627, _3629 = _3630, _3631++)
                    {
                        bool _3636 = !_3629;
                        bool _3643;
                        if (_3636)
                        {
                            _3643 = _3624 <= Shadows.shadowRects[_3578 + _3631].w;
                        }
                        else
                        {
                            _3643 = false;
                        }
                        if (_3643)
                        {
                            _3627 = _3578 + _3631;
                        }
                        else
                        {
                            _3627 = _3626;
                        }
                        _3630 = _3636 ? _3643 : true;
                    }
                    _3649 = _3626;
                    _3650 = _3582 ? _3629 : false;
                }
                else
                {
                    uint _3619;
                    if (_3509 == 1u)
                    {
                        float3 _3590 = in.in_var_WORLD_POSITION - _3506.xyz;
                        float3 _3591 = abs(_3590);
                        float _3601 = _3591.x;
                        float _3602 = _3591.y;
                        bool _3608;
                        if (_3601 >= _3602)
                        {
                            _3608 = _3601 >= _3591.z;
                        }
                        else
                        {
                            _3608 = false;
                        }
                        uint _3615;
                        if (_3608)
                        {
                            _3615 = (_3590.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _3615 = (_3602 >= _3591.z) ? ((_3590.y >= 0.0) ? 2u : 3u) : ((_3590.z >= 0.0) ? 4u : 5u);
                        }
                        _3619 = _3578 + min(_3615, (_3581 - 1u));
                    }
                    else
                    {
                        _3619 = _3578;
                    }
                    _3649 = _3619;
                    _3650 = _3582;
                }
                float _3819;
                if (_3650)
                {
                    bool _3658 = Shadows.shadowParams[_3649].y > 0.5;
                    float _3668;
                    if (_3658)
                    {
                        _3668 = Shadows.shadowParams[_3649].x * precise::max(length(in.in_var_WORLD_POSITION - _3506.xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _3668 = Shadows.shadowParams[_3649].x;
                    }
                    float4 _3680 = Shadows.shadowMatrices[_3649] * float4(in.in_var_WORLD_POSITION + (_412 * (Lights.shadowInfo.x * _3668)), 1.0);
                    float _3682 = _3680.w;
                    float3 _3686 = _3680.xyz / float3(precise::max(abs(_3682), 9.9999996826552253889678874634872e-21));
                    bool _3692;
                    if (_3682 > 0.0)
                    {
                        _3692 = _3686.z >= 0.0;
                    }
                    else
                    {
                        _3692 = false;
                    }
                    bool _3697;
                    if (_3692)
                    {
                        _3697 = _3686.z <= 1.0;
                    }
                    else
                    {
                        _3697 = false;
                    }
                    bool _3703;
                    if (_3697)
                    {
                        _3703 = abs(_3686.x) <= 1.0;
                    }
                    else
                    {
                        _3703 = false;
                    }
                    bool _3709;
                    if (_3703)
                    {
                        _3709 = abs(_3686.y) <= 1.0;
                    }
                    else
                    {
                        _3709 = false;
                    }
                    float _3711 = fast::clamp(_3686.z, 0.0, 1.0);
                    float _3729;
                    do
                    {
                        if (_3658)
                        {
                            float _3718 = Shadows.shadowParams[_3649].z - Shadows.shadowParams[_3649].w;
                            _3729 = ((Shadows.shadowParams[_3649].z * Shadows.shadowParams[_3649].w) / _3718) / (_3711 + (Shadows.shadowParams[_3649].w / _3718));
                            break;
                        }
                        _3729 = Shadows.shadowParams[_3649].z + (_3711 * (Shadows.shadowParams[_3649].w - Shadows.shadowParams[_3649].z));
                        break;
                    } while(false);
                    float _3733 = _3729 - (Lights.shadowInfo.y * _3668);
                    int2 _3747 = int2(Shadows.shadowRects[_3649].xy);
                    int2 _3751 = (_3747 + int2(Shadows.shadowRects[_3649].zz)) - int2(1);
                    int2 _3754 = clamp(int2(floor(Shadows.shadowRects[_3649].xy + (float2(fast::clamp((_3686.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3686.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3649].z))), _3747, _3751);
                    int _3758 = int(Lights.lightInfo.z != 0u);
                    int _3759 = -_3758;
                    float _3761;
                    float _3764;
                    _3761 = 0.0;
                    _3764 = 0.0;
                    float _3762;
                    float _3765;
                    for (int _3766 = _3759; _3766 <= _3758; _3761 = _3762, _3764 = _3765, _3766++)
                    {
                        _3762 = _3761;
                        _3765 = _3764;
                        float _3772;
                        float _3774;
                        for (int _3775 = _3759; _3775 <= _3758; _3762 = _3772, _3765 = _3774, _3775++)
                        {
                            float4 _3792 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_3754 + int2(_3775, _3766), _3747, _3751)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _3793 = _3792.x;
                            float _3811;
                            do
                            {
                                if (_3658)
                                {
                                    float _3800 = Shadows.shadowParams[_3649].z - Shadows.shadowParams[_3649].w;
                                    _3811 = ((Shadows.shadowParams[_3649].z * Shadows.shadowParams[_3649].w) / _3800) / (_3793 + (Shadows.shadowParams[_3649].w / _3800));
                                    break;
                                }
                                _3811 = Shadows.shadowParams[_3649].z + (_3793 * (Shadows.shadowParams[_3649].w - Shadows.shadowParams[_3649].z));
                                break;
                            } while(false);
                            _3774 = _3765 + float(_3811 >= _3733);
                            _3772 = _3762 + 1.0;
                        }
                    }
                    float _3818;
                    if (_3709)
                    {
                        _3818 = _3764 / _3761;
                    }
                    else
                    {
                        _3818 = 1.0;
                    }
                    _3819 = _3818;
                }
                else
                {
                    _3819 = 1.0;
                }
                float _4067;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _3830;
                    if (dot(_412, _3519) < 0.0)
                    {
                        _3830 = -_412;
                    }
                    else
                    {
                        _3830 = _412;
                    }
                    uint _3896;
                    bool _3897;
                    if (_3583)
                    {
                        float _3871 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _3873;
                        bool _3876;
                        _3873 = _3578;
                        _3876 = false;
                        bool _3877;
                        uint _3874;
                        for (uint _3878 = 0u; _3878 < _3581; _3873 = _3874, _3876 = _3877, _3878++)
                        {
                            bool _3883 = !_3876;
                            bool _3890;
                            if (_3883)
                            {
                                _3890 = _3871 <= Shadows.shadowRects[_3578 + _3878].w;
                            }
                            else
                            {
                                _3890 = false;
                            }
                            if (_3890)
                            {
                                _3874 = _3578 + _3878;
                            }
                            else
                            {
                                _3874 = _3873;
                            }
                            _3877 = _3883 ? _3890 : true;
                        }
                        _3896 = _3873;
                        _3897 = _3582 ? _3876 : false;
                    }
                    else
                    {
                        uint _3866;
                        if (_3509 == 1u)
                        {
                            float3 _3837 = in.in_var_WORLD_POSITION - _3506.xyz;
                            float3 _3838 = abs(_3837);
                            float _3848 = _3838.x;
                            float _3849 = _3838.y;
                            bool _3855;
                            if (_3848 >= _3849)
                            {
                                _3855 = _3848 >= _3838.z;
                            }
                            else
                            {
                                _3855 = false;
                            }
                            uint _3862;
                            if (_3855)
                            {
                                _3862 = (_3837.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _3862 = (_3849 >= _3838.z) ? ((_3837.y >= 0.0) ? 2u : 3u) : ((_3837.z >= 0.0) ? 4u : 5u);
                            }
                            _3866 = _3578 + min(_3862, (_3581 - 1u));
                        }
                        else
                        {
                            _3866 = _3578;
                        }
                        _3896 = _3866;
                        _3897 = _3582;
                    }
                    float _4066;
                    if (_3897)
                    {
                        bool _3905 = Shadows.shadowParams[_3896].y > 0.5;
                        float _3915;
                        if (_3905)
                        {
                            _3915 = Shadows.shadowParams[_3896].x * precise::max(length(in.in_var_WORLD_POSITION - _3506.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _3915 = Shadows.shadowParams[_3896].x;
                        }
                        float4 _3927 = Shadows.shadowMatrices[_3896] * float4(in.in_var_WORLD_POSITION + (_3830 * (Lights.shadowInfo.x * _3915)), 1.0);
                        float _3929 = _3927.w;
                        float3 _3933 = _3927.xyz / float3(precise::max(abs(_3929), 9.9999996826552253889678874634872e-21));
                        bool _3939;
                        if (_3929 > 0.0)
                        {
                            _3939 = _3933.z >= 0.0;
                        }
                        else
                        {
                            _3939 = false;
                        }
                        bool _3944;
                        if (_3939)
                        {
                            _3944 = _3933.z <= 1.0;
                        }
                        else
                        {
                            _3944 = false;
                        }
                        bool _3950;
                        if (_3944)
                        {
                            _3950 = abs(_3933.x) <= 1.0;
                        }
                        else
                        {
                            _3950 = false;
                        }
                        bool _3956;
                        if (_3950)
                        {
                            _3956 = abs(_3933.y) <= 1.0;
                        }
                        else
                        {
                            _3956 = false;
                        }
                        float _3958 = fast::clamp(_3933.z, 0.0, 1.0);
                        float _3976;
                        do
                        {
                            if (_3905)
                            {
                                float _3965 = Shadows.shadowParams[_3896].z - Shadows.shadowParams[_3896].w;
                                _3976 = ((Shadows.shadowParams[_3896].z * Shadows.shadowParams[_3896].w) / _3965) / (_3958 + (Shadows.shadowParams[_3896].w / _3965));
                                break;
                            }
                            _3976 = Shadows.shadowParams[_3896].z + (_3958 * (Shadows.shadowParams[_3896].w - Shadows.shadowParams[_3896].z));
                            break;
                        } while(false);
                        float _3980 = _3976 - (Lights.shadowInfo.y * _3915);
                        int2 _3994 = int2(Shadows.shadowRects[_3896].xy);
                        int2 _3998 = (_3994 + int2(Shadows.shadowRects[_3896].zz)) - int2(1);
                        int2 _4001 = clamp(int2(floor(Shadows.shadowRects[_3896].xy + (float2(fast::clamp((_3933.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3933.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3896].z))), _3994, _3998);
                        int _4005 = int(Lights.lightInfo.z != 0u);
                        int _4006 = -_4005;
                        float _4008;
                        float _4011;
                        _4008 = 0.0;
                        _4011 = 0.0;
                        float _4009;
                        float _4012;
                        for (int _4013 = _4006; _4013 <= _4005; _4008 = _4009, _4011 = _4012, _4013++)
                        {
                            _4009 = _4008;
                            _4012 = _4011;
                            float _4019;
                            float _4021;
                            for (int _4022 = _4006; _4022 <= _4005; _4009 = _4019, _4012 = _4021, _4022++)
                            {
                                float4 _4039 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_4001 + int2(_4022, _4013), _3994, _3998)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _4040 = _4039.x;
                                float _4058;
                                do
                                {
                                    if (_3905)
                                    {
                                        float _4047 = Shadows.shadowParams[_3896].z - Shadows.shadowParams[_3896].w;
                                        _4058 = ((Shadows.shadowParams[_3896].z * Shadows.shadowParams[_3896].w) / _4047) / (_4040 + (Shadows.shadowParams[_3896].w / _4047));
                                        break;
                                    }
                                    _4058 = Shadows.shadowParams[_3896].z + (_4040 * (Shadows.shadowParams[_3896].w - Shadows.shadowParams[_3896].z));
                                    break;
                                } while(false);
                                _4021 = _4012 + float(_4058 >= _3980);
                                _4019 = _4009 + 1.0;
                            }
                        }
                        float _4065;
                        if (_3956)
                        {
                            _4065 = _4011 / _4008;
                        }
                        else
                        {
                            _4065 = 1.0;
                        }
                        _4066 = _4065;
                    }
                    else
                    {
                        _4066 = 1.0;
                    }
                    _4067 = _4066;
                }
                else
                {
                    _4067 = _3819;
                }
                float3 _4068 = _3574 * _4067;
                float3 _4069 = _3574 * _3819;
                float3 _4072 = (_4069 * _3523) * (_374.xyz * float3(0.3183098733425140380859375));
                float3 _4100;
                if (_1966)
                {
                    float3 _4080 = (_4068 * fast::clamp(dot(-_462, _3519), 0.0, 1.0)) * (_2022 * float3(0.3183098733425140380859375));
                    float3 _4097;
                    if (_1943)
                    {
                        float3 _4096;
                        do
                        {
                            if (_1964 == 0.0)
                            {
                                _4096 = _4080;
                                break;
                            }
                            if (_2023 == 0.0)
                            {
                                _4096 = _4080;
                                break;
                            }
                            _4096 = powr(_1963, float3(precise::min(_2023 / _1964, 3.0000000054977557577780399428115e+38))) * _4080;
                            break;
                        } while(false);
                        _4097 = _4096;
                    }
                    else
                    {
                        _4097 = _4080;
                    }
                    _4100 = mix(_4072, _4097, float3(_2021));
                }
                else
                {
                    _4100 = _4072;
                }
                float3 _4267;
                float3 _4268;
                float3 _4269;
                if (_1918)
                {
                    float3 _4106 = fast::normalize(_462);
                    float3 _4108 = refract(-_379, _4106, 1.0 / _1796);
                    float _4110 = dot(_4108, _4108);
                    bool _4115;
                    if (_4110 > 0.0)
                    {
                        _4115 = _4110 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _4115 = false;
                    }
                    float3 _4119;
                    if (_4115)
                    {
                        _4119 = fast::normalize(_4108);
                    }
                    else
                    {
                        _4119 = -_4106;
                    }
                    float3 _4137 = (_4119 * _1962) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _4138 = _3518 - _4137;
                    float3 _4139 = fast::normalize(_4138);
                    float _4144 = precise::max(_2119 * fast::clamp((_1796 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _4145 = fast::normalize(_379);
                    float3 _4146 = fast::normalize(_4139);
                    float3 _4152 = fast::normalize(_4146 + ((_4106 * 2.0) * dot(-_4146, _4106)));
                    float3 _4154 = fast::normalize(_4152 + _4145);
                    float _4156 = fast::clamp(dot(_4106, _4154), 0.0, 1.0);
                    float _4157 = _4144 * _4144;
                    float _4161 = ((_4156 * _4156) * (_4157 - 1.0)) + 1.0;
                    float _4173 = fast::clamp(dot(_4106, _4152), 0.0, 1.0);
                    float _4175 = fast::clamp(dot(_4106, _4145), 0.0, 1.0);
                    float _4194;
                    do
                    {
                        float _4179 = 1.0 - _4157;
                        float _4189 = (_4173 * sqrt(((_4175 * _4175) * _4179) + _4157)) + (_4175 * sqrt(((_4173 * _4173) * _4179) + _4157));
                        if (_4189 > 0.0)
                        {
                            _4194 = 0.5 / _4189;
                            break;
                        }
                        _4194 = 0.0;
                        break;
                    } while(false);
                    float3 _4199 = _4068 * ((((float3(1.0) - (_1914 + (_3135 * powr(fast::clamp(1.0 - fast::clamp(dot(_4145, _4154), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _374.xyz) * (_4157 / ((3.1415927410125732421875 * _4161) * _4161))) * _4194);
                    float3 _4217;
                    if (_1943)
                    {
                        float _4202 = length(_4137);
                        float3 _4216;
                        do
                        {
                            if (_1964 == 0.0)
                            {
                                _4216 = _4199;
                                break;
                            }
                            if (_4202 == 0.0)
                            {
                                _4216 = _4199;
                                break;
                            }
                            _4216 = powr(_1963, float3(precise::min(_4202 / _1964, 3.0000000054977557577780399428115e+38))) * _4199;
                            break;
                        } while(false);
                        _4217 = _4216;
                    }
                    else
                    {
                        _4217 = _4199;
                    }
                    float _4239;
                    if (_3510)
                    {
                        float _4223 = length(_4138);
                        float _4238;
                        do
                        {
                            if (_3504.w <= 0.0)
                            {
                                _4238 = 1.0 / powr(_4223, 2.0);
                                break;
                            }
                            _4238 = precise::max(precise::min(1.0 - powr(_4223 / _3504.w, 4.0), 1.0), 0.0) / powr(_4223, 2.0);
                            break;
                        } while(false);
                        _4239 = _4238;
                    }
                    else
                    {
                        _4239 = 1.0;
                    }
                    float _4262;
                    if (_3546)
                    {
                        float _4261;
                        do
                        {
                            float _4250 = dot(fast::normalize(_3504.xyz), fast::normalize(-_4138));
                            if (_4250 > _3507.x)
                            {
                                if (_4250 < _3506.w)
                                {
                                    float _4259 = (_4250 - _3507.x) / (_3506.w - _3507.x);
                                    _4261 = _4259 * _4259;
                                    break;
                                }
                                _4261 = 1.0;
                                break;
                            }
                            _4261 = 0.0;
                            break;
                        } while(false);
                        _4262 = _4261;
                    }
                    else
                    {
                        _4262 = 1.0;
                    }
                    _4267 = mix(_4100, _4217, float3(_1940));
                    _4268 = (_3505.xyz * ((_4239 * _4262) * _3505.w)) * _3819;
                    _4269 = _4139;
                }
                else
                {
                    _4267 = _4100;
                    _4268 = _4069;
                    _4269 = _3519;
                }
                float3 _4272 = _1914 * _1916;
                float3 _4274 = _1915 - _4272;
                float _4277 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_379, _3521), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _4284 = Lights.lightInfo.y != 0u;
                float3 _4363;
                if (_4284)
                {
                    float3 _4362;
                    if (_2056)
                    {
                        float _4323 = precise::max(_2119, 0.00202500005252659320831298828125);
                        float _4325 = mix(_4323, 1.0, _2100 * _2100);
                        float _4326 = precise::min(_4323, 1.0);
                        float _4328 = fast::clamp(dot(_462, _4269), 0.0, 1.0);
                        float _4349 = _4325 * _4326;
                        float3 _4353 = float3(_4326 * dot(_2098, _3521), _4325 * dot(_2099, _3521), _4349 * fast::clamp(_3524, 0.001000000047497451305389404296875, 1.0));
                        float _4355 = _4349 / dot(_4353, _4353);
                        _4362 = (_4268 * _3523) * float3(fast::clamp(0.5 / ((_4328 * length(float3(_4325 * dot(_2098, _379), _4326 * dot(_2099, _379), _2120))) + (_2120 * length(float3(_4325 * dot(_2098, _4269), _4326 * dot(_2099, _4269), _4328)))), 0.0, 1.0) * (((_4349 * _4355) * _4355) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _4294;
                        float _4291 = precise::max(_2119, 0.00202500005252659320831298828125);
                        float _4311;
                        do
                        {
                            _4294 = _4291 * _4291;
                            float _4296 = 1.0 - _4294;
                            float _4306 = (_3523 * sqrt(((_2121 * _2121) * _4296) + _4294)) + (_2121 * sqrt(((_3523 * _3523) * _4296) + _4294));
                            if (_4306 > 0.0)
                            {
                                _4311 = 0.5 / _4306;
                                break;
                            }
                            _4311 = 0.0;
                            break;
                        } while(false);
                        float _4315 = ((_3525 * _3525) * (_4294 - 1.0)) + 1.0;
                        _4362 = (_4268 * _3523) * float3(_4311 * (_4294 / ((3.1415927410125732421875 * _4315) * _4315)));
                    }
                    _4363 = _4362;
                }
                else
                {
                    _4363 = float3(0.0);
                }
                float3 _4364 = (_374.xyz + (_3109 * _4277)) * _4363;
                float3 _4365 = mix(_4267, _4363, _4272 + (_4274 * _4277));
                float3 _4381;
                float3 _4382;
                if (_2025)
                {
                    float3 _4369 = float3(_2397);
                    _4381 = mix(_4365, (_4267 * (1.0 - precise::max(_2396.x, precise::max(_2396.y, _2396.z)))) + (_2396 * _4363), _4369);
                    _4382 = mix(_4364, _4363 * _2395, _4369);
                }
                else
                {
                    _4381 = _4365;
                    _4382 = _4364;
                }
                float3 _4502;
                float3 _4503;
                if (_3226)
                {
                    float3 _4386 = fast::normalize(_3519 + _3414);
                    float _4387 = dot(_462, _3414);
                    float _4388 = fast::clamp(_4387, 0.0, 1.0);
                    float _4389 = dot(_462, _4386);
                    float _4390 = fast::clamp(_4389, 0.0, 1.0);
                    float _4396 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_3414, _4386), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _4479;
                    if (_4284)
                    {
                        float3 _4478;
                        if (_2056)
                        {
                            float _4439 = precise::max(_2119, 0.00202500005252659320831298828125);
                            float _4441 = mix(_4439, 1.0, _2100 * _2100);
                            float _4442 = precise::min(_4439, 1.0);
                            float _4444 = fast::clamp(dot(_462, _4269), 0.0, 1.0);
                            float _4465 = _4441 * _4442;
                            float3 _4469 = float3(_4442 * dot(_2098, _4386), _4441 * dot(_2099, _4386), _4465 * fast::clamp(_4389, 0.001000000047497451305389404296875, 1.0));
                            float _4471 = _4465 / dot(_4469, _4469);
                            _4478 = (_4268 * _3523) * float3(fast::clamp(0.5 / ((_4444 * length(float3(_4441 * dot(_2098, _3414), _4442 * dot(_2099, _3414), _4387))) + (_4387 * length(float3(_4441 * dot(_2098, _4269), _4442 * dot(_2099, _4269), _4444)))), 0.0, 1.0) * (((_4465 * _4471) * _4471) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _4410;
                            float _4407 = precise::max(_2119, 0.00202500005252659320831298828125);
                            float _4427;
                            do
                            {
                                _4410 = _4407 * _4407;
                                float _4412 = 1.0 - _4410;
                                float _4422 = (_3523 * sqrt(((_4388 * _4388) * _4412) + _4410)) + (_4388 * sqrt(((_3523 * _3523) * _4412) + _4410));
                                if (_4422 > 0.0)
                                {
                                    _4427 = 0.5 / _4422;
                                    break;
                                }
                                _4427 = 0.0;
                                break;
                            } while(false);
                            float _4431 = ((_4390 * _4390) * (_4410 - 1.0)) + 1.0;
                            _4478 = (_4268 * _3523) * float3(_4427 * (_4410 / ((3.1415927410125732421875 * _4431) * _4431)));
                        }
                        _4479 = _4478;
                    }
                    else
                    {
                        _4479 = float3(0.0);
                    }
                    float3 _4480 = (_374.xyz + (_3109 * _4396)) * _4479;
                    float3 _4481 = mix(_4267, _4479, _4272 + (_4274 * _4396));
                    float3 _4497;
                    float3 _4498;
                    if (_2025)
                    {
                        float3 _4485 = float3(_2397);
                        _4497 = mix(_4481, (_4267 * (1.0 - precise::max(_2396.x, precise::max(_2396.y, _2396.z)))) + (_2396 * _4479), _4485);
                        _4498 = mix(_4480, _4479 * _2395, _4485);
                    }
                    else
                    {
                        _4497 = _4481;
                        _4498 = _4480;
                    }
                    float3 _4499 = float3(_2116);
                    _4502 = mix(_4382, _4498, _4499);
                    _4503 = mix(_4381, _4497, _4499);
                }
                else
                {
                    _4502 = _4382;
                    _4503 = _4381;
                }
                float3 _4545;
                if (_1826)
                {
                    float _4516;
                    float _4507 = fast::clamp(dot(_1879, _4269), 0.0, 1.0);
                    float _4509 = fast::clamp(dot(_1879, _379), 0.0, 1.0);
                    float _4511 = fast::clamp(dot(_1879, _3521), 0.0, 1.0);
                    float _4513 = precise::max(_1880 * _1880, 0.00202500005252659320831298828125);
                    float _4533;
                    do
                    {
                        _4516 = _4513 * _4513;
                        float _4518 = 1.0 - _4516;
                        float _4528 = (_4507 * sqrt(((_4509 * _4509) * _4518) + _4516)) + (_4509 * sqrt(((_4507 * _4507) * _4518) + _4516));
                        if (_4528 > 0.0)
                        {
                            _4533 = 0.5 / _4528;
                            break;
                        }
                        _4533 = 0.0;
                        break;
                    } while(false);
                    float _4537 = ((_4511 * _4511) * (_4516 - 1.0)) + 1.0;
                    _4545 = _4268 * (float3(_4533 * (_4516 / ((3.1415927410125732421875 * _4537) * _4537))) * _4507);
                }
                else
                {
                    _4545 = float3(0.0);
                }
                float _4684;
                float3 _4685;
                if (_1799)
                {
                    float _4548 = precise::max(_1823, 9.9999999747524270787835121154785e-07);
                    float _4549 = _4548 * _4548;
                    float _4603;
                    do
                    {
                        if (abs(_2121) < 0.5)
                        {
                            float _4564 = 1.0 - _4549;
                            float _4565 = _4564 * _4564;
                            _4603 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4565) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4565) * powr(_2121, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4565))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4565) * _2121)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4565));
                            break;
                        }
                        float _4579 = 1.0 - _4549;
                        float _4580 = _4579 * _4579;
                        float _4581 = mix(21.5473003387451171875, 25.3244991302490234375, _4580);
                        float _4582 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4580);
                        float _4583 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4580);
                        float _4584 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4580);
                        float _4585 = mix(-4.320539951324462890625, -4.859670162200927734375, _4580);
                        _4603 = exp((2.0 * (((_4581 / (1.0 + (_4582 * powr(0.5, _4583)))) + (_4584 * 0.5)) + _4585)) - (((_4581 / (1.0 + (_4582 * powr(_3097, _4583)))) + (_4584 * _3097)) + _4585));
                        break;
                    } while(false);
                    float _4651;
                    do
                    {
                        if (abs(_3523) < 0.5)
                        {
                            float _4611 = 1.0 - _4549;
                            float _4612 = _4611 * _4611;
                            _4651 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _4612) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _4612) * powr(_3523, mix(0.1982299983501434326171875, 0.1680099964141845703125, _4612))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _4612) * _3523)) + mix(-4.320539951324462890625, -4.859670162200927734375, _4612));
                            break;
                        }
                        float _4626 = 1.0 - _4549;
                        float _4627 = _4626 * _4626;
                        float _4628 = mix(21.5473003387451171875, 25.3244991302490234375, _4627);
                        float _4629 = mix(3.8298699855804443359375, 3.3243501186370849609375, _4627);
                        float _4630 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _4627);
                        float _4631 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _4627);
                        float _4632 = mix(-4.320539951324462890625, -4.859670162200927734375, _4627);
                        float _4641 = 1.0 - _3523;
                        _4651 = exp((2.0 * (((_4628 / (1.0 + (_4629 * powr(0.5, _4630)))) + (_4631 * 0.5)) + _4632)) - (((_4628 / (1.0 + (_4629 * powr(_4641, _4630)))) + (_4631 * _4641)) + _4632));
                        break;
                    } while(false);
                    float _4666 = precise::max(precise::max(_1824.x, _1824.y), _1824.z);
                    _4684 = precise::min(1.0 - (_4666 * sheenELutTexture.sample(brdfLutSampler, float2(_2121, _1823), level(0.0)).x), 1.0 - (_4666 * sheenELutTexture.sample(brdfLutSampler, float2(_3523, _1823), level(0.0)).x));
                    _4685 = _4268 * (((_1824 * (((2.0 + (1.0 / _4549)) * powr(1.0 - (_3525 * _3525), 0.5 / _4549)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _4603) + _4651) * ((4.0 * _2121) * _3523)), 0.0, 1.0)) * _3523);
                }
                else
                {
                    _4684 = 1.0;
                    _4685 = float3(0.0);
                }
                _3465 = _3464 + mix(_4685 + (mix(_4503, _4502, _3394) * _4684), _4545, _3398);
            }
            _4691 = _3405 + _3464;
        }
        else
        {
            _4691 = _3405;
        }
        float2 _4698 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _4713 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _4698) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _4698) + Material.uvTransform[9u].z));
        float3 _4721 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _4713.xyz;
        float3 _4730;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _4730 = _4721 + _374.xyz;
        }
        else
        {
            _4730 = (_4721 * (float3(1.0) - _3398)) + _4691;
        }
        float4 _4741;
        if (Material.materialFlags.x == 1u)
        {
            if (_374.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _4740;
            _4740.w = 1.0;
            _4741 = _4740;
        }
        else
        {
            _4741 = _374;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _4828 = float4(_4730, _4741.w);
            break;
        }
        float3 _4758 = _4730 * Frame.iblParams.x;
        float3 _4817;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _4816;
            do
            {
                float _4784 = precise::min(_4758.x, precise::min(_4758.y, _4758.z));
                float _4792;
                if (_4784 < 0.07999999821186065673828125)
                {
                    _4792 = _4784 - ((6.25 * _4784) * _4784);
                }
                else
                {
                    _4792 = 0.039999999105930328369140625;
                }
                float3 _4794 = _4758 - float3(_4792);
                float _4799 = precise::max(_4794.x, precise::max(_4794.y, _4794.z));
                if (_4799 < 0.7599999904632568359375)
                {
                    _4816 = _4794;
                    break;
                }
                float _4805 = 1.0 - (0.0576000027358531951904296875 / (_4799 + (-0.519999980926513671875)));
                _4816 = mix(_4794 * (_4805 / _4799), float3(1.0) * _4805, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_4799 - _4805)) + 1.0))));
                break;
            } while(false);
            _4817 = _4816;
        }
        else
        {
            float3 _4777;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _4766 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _4758;
                _4777 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_4766 * (_4766 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_4766 * ((_4766 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _4777 = _4758;
            }
            _4817 = _4777;
        }
        float3 _4822;
        if (Frame.frameFlags.x != 0u)
        {
            _4822 = powr(_4817, float3(0.454545438289642333984375));
        }
        else
        {
            _4822 = _4817;
        }
        _4828 = float4(_4822, _4741.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _4828;
    return out;
}

