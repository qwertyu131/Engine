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

constant float4 _273 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], constant type_MaterialExt& MaterialExt [[buffer(4)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> baseColorTexture [[texture(7)]], texture2d<float> metallicRoughnessTexture [[texture(8)]], texture2d<float> normalTexture [[texture(9)]], texture2d<float> occlusionTexture [[texture(10)]], texture2d<float> emissiveTexture [[texture(11)]], texture2d<float> clearcoatTexture [[texture(12)]], texture2d<float> clearcoatRoughnessTexture [[texture(13)]], texture2d<float> clearcoatNormalTexture [[texture(14)]], texture2d<float> sheenColorTexture [[texture(15)]], texture2d<float> sheenRoughnessTexture [[texture(16)]], texture2d<float> specularTexture [[texture(17)]], texture2d<float> specularColorTexture [[texture(18)]], texture2d<float> iridescenceTexture [[texture(19)]], texture2d<float> iridescenceThicknessTexture [[texture(20)]], texture2d<float> anisotropyTexture [[texture(21)]], texture2d<float> retroreflectionTexture [[texture(22)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler baseColorSampler [[sampler(3)]], sampler metallicRoughnessSampler [[sampler(4)]], sampler normalSampler [[sampler(5)]], sampler occlusionSampler [[sampler(6)]], sampler emissiveSampler [[sampler(7)]], sampler clearcoatSampler [[sampler(8)]], sampler sheenSampler [[sampler(9)]], sampler specularSampler [[sampler(10)]], sampler iridescenceSampler [[sampler(11)]], sampler anisotropySampler [[sampler(12)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _2924;
    do
    {
        float2 _298 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _313 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _298) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _298) + Material.uvTransform[1u].z));
        float4 _315 = (Material.baseColorFactor * _313) * in.in_var_COLOR0;
        float4 _322;
        if (Material.materialFlags.x == 0u)
        {
            float4 _321 = _315;
            _321.w = 1.0;
            _322 = _321;
        }
        else
        {
            _322 = _315;
        }
        float3 _326 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _327 = fast::normalize(_326);
        float3 _328 = fast::normalize(in.in_var_TANGENT);
        float3 _329 = fast::normalize(in.in_var_BINORMAL);
        float3 _330 = fast::normalize(in.in_var_NORMAL);
        float3 _331 = dfdx(in.in_var_WORLD_POSITION);
        float3 _332 = dfdy(in.in_var_WORLD_POSITION);
        float3 _333 = cross(_331, _332);
        float3 _351;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _350;
            if (dot(_333, _333) > 1.0000000031710768509710513471353e-30)
            {
                float3 _342 = fast::normalize(_333);
                float3 _349;
                if (dot(_342, _326) < 0.0)
                {
                    _349 = -_342;
                }
                else
                {
                    _349 = _342;
                }
                _350 = _349;
            }
            else
            {
                _350 = _330;
            }
            _351 = _350;
        }
        else
        {
            _351 = _330;
        }
        float3 _358;
        float3 _359;
        float3 _360;
        if (!gl_FrontFacing)
        {
            _358 = -_329;
            _359 = -_328;
            _360 = -_351;
        }
        else
        {
            _358 = _329;
            _359 = _328;
            _360 = _351;
        }
        float2 _367 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _382 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _367) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _367) + Material.uvTransform[5u].z));
        bool _391;
        if (Material.materialFlags.z != 0u)
        {
            _391 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _391 = false;
        }
        float3 _410;
        if (_391)
        {
            float3 _400 = fast::normalize(((_382.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _410 = fast::normalize(((_359 * _400.x) + (_358 * _400.y)) + (_360 * _400.z));
        }
        else
        {
            _410 = _360;
        }
        float2 _417 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _432 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _417) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _417) + Material.uvTransform[3u].z));
        float2 _448 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _461 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _448) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _448) + MaterialExt.uvTransformExt[1u].z);
        bool _464 = MaterialExt.extFlags.z == 0u;
        float4 _513;
        if (_464)
        {
            _513 = clearcoatTexture.sample(clearcoatSampler, _461);
        }
        else
        {
            uint _472 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _480;
            if (_472 == 0u)
            {
                _480 = clearcoatTexture.sample(clearcoatSampler, _461);
            }
            else
            {
                _480 = float4(0.0);
            }
            float4 _488;
            if (_472 == 1u)
            {
                _488 = clearcoatTexture.sample(sheenSampler, _461);
            }
            else
            {
                _488 = _480;
            }
            float4 _496;
            if (_472 == 2u)
            {
                _496 = clearcoatTexture.sample(specularSampler, _461);
            }
            else
            {
                _496 = _488;
            }
            float4 _504;
            if (_472 == 3u)
            {
                _504 = clearcoatTexture.sample(iridescenceSampler, _461);
            }
            else
            {
                _504 = _496;
            }
            float4 _512;
            if (_472 == 4u)
            {
                _512 = clearcoatTexture.sample(anisotropySampler, _461);
            }
            else
            {
                _512 = _504;
            }
            _513 = _512;
        }
        float2 _519 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _532 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _519) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _519) + MaterialExt.uvTransformExt[3u].z);
        float4 _581;
        if (_464)
        {
            _581 = clearcoatRoughnessTexture.sample(clearcoatSampler, _532);
        }
        else
        {
            uint _540 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _548;
            if (_540 == 0u)
            {
                _548 = clearcoatRoughnessTexture.sample(clearcoatSampler, _532);
            }
            else
            {
                _548 = float4(0.0);
            }
            float4 _556;
            if (_540 == 1u)
            {
                _556 = clearcoatRoughnessTexture.sample(sheenSampler, _532);
            }
            else
            {
                _556 = _548;
            }
            float4 _564;
            if (_540 == 2u)
            {
                _564 = clearcoatRoughnessTexture.sample(specularSampler, _532);
            }
            else
            {
                _564 = _556;
            }
            float4 _572;
            if (_540 == 3u)
            {
                _572 = clearcoatRoughnessTexture.sample(iridescenceSampler, _532);
            }
            else
            {
                _572 = _564;
            }
            float4 _580;
            if (_540 == 4u)
            {
                _580 = clearcoatRoughnessTexture.sample(anisotropySampler, _532);
            }
            else
            {
                _580 = _572;
            }
            _581 = _580;
        }
        float2 _587 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _600 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _587) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _587) + MaterialExt.uvTransformExt[5u].z);
        float4 _649;
        if (_464)
        {
            _649 = clearcoatNormalTexture.sample(clearcoatSampler, _600);
        }
        else
        {
            uint _608 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _616;
            if (_608 == 0u)
            {
                _616 = clearcoatNormalTexture.sample(clearcoatSampler, _600);
            }
            else
            {
                _616 = float4(0.0);
            }
            float4 _624;
            if (_608 == 1u)
            {
                _624 = clearcoatNormalTexture.sample(sheenSampler, _600);
            }
            else
            {
                _624 = _616;
            }
            float4 _632;
            if (_608 == 2u)
            {
                _632 = clearcoatNormalTexture.sample(specularSampler, _600);
            }
            else
            {
                _632 = _624;
            }
            float4 _640;
            if (_608 == 3u)
            {
                _640 = clearcoatNormalTexture.sample(iridescenceSampler, _600);
            }
            else
            {
                _640 = _632;
            }
            float4 _648;
            if (_608 == 4u)
            {
                _648 = clearcoatNormalTexture.sample(anisotropySampler, _600);
            }
            else
            {
                _648 = _640;
            }
            _649 = _648;
        }
        float2 _655 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _668 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _655) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _655) + MaterialExt.uvTransformExt[7u].z);
        float4 _717;
        if (_464)
        {
            _717 = sheenColorTexture.sample(sheenSampler, _668);
        }
        else
        {
            uint _676 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _684;
            if (_676 == 0u)
            {
                _684 = sheenColorTexture.sample(clearcoatSampler, _668);
            }
            else
            {
                _684 = float4(0.0);
            }
            float4 _692;
            if (_676 == 1u)
            {
                _692 = sheenColorTexture.sample(sheenSampler, _668);
            }
            else
            {
                _692 = _684;
            }
            float4 _700;
            if (_676 == 2u)
            {
                _700 = sheenColorTexture.sample(specularSampler, _668);
            }
            else
            {
                _700 = _692;
            }
            float4 _708;
            if (_676 == 3u)
            {
                _708 = sheenColorTexture.sample(iridescenceSampler, _668);
            }
            else
            {
                _708 = _700;
            }
            float4 _716;
            if (_676 == 4u)
            {
                _716 = sheenColorTexture.sample(anisotropySampler, _668);
            }
            else
            {
                _716 = _708;
            }
            _717 = _716;
        }
        float2 _723 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _736 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _723) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _723) + MaterialExt.uvTransformExt[9u].z);
        float4 _785;
        if (_464)
        {
            _785 = sheenRoughnessTexture.sample(sheenSampler, _736);
        }
        else
        {
            uint _744 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _752;
            if (_744 == 0u)
            {
                _752 = sheenRoughnessTexture.sample(clearcoatSampler, _736);
            }
            else
            {
                _752 = float4(0.0);
            }
            float4 _760;
            if (_744 == 1u)
            {
                _760 = sheenRoughnessTexture.sample(sheenSampler, _736);
            }
            else
            {
                _760 = _752;
            }
            float4 _768;
            if (_744 == 2u)
            {
                _768 = sheenRoughnessTexture.sample(specularSampler, _736);
            }
            else
            {
                _768 = _760;
            }
            float4 _776;
            if (_744 == 3u)
            {
                _776 = sheenRoughnessTexture.sample(iridescenceSampler, _736);
            }
            else
            {
                _776 = _768;
            }
            float4 _784;
            if (_744 == 4u)
            {
                _784 = sheenRoughnessTexture.sample(anisotropySampler, _736);
            }
            else
            {
                _784 = _776;
            }
            _785 = _784;
        }
        float2 _791 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _804 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _791) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _791) + MaterialExt.uvTransformExt[11u].z);
        float4 _853;
        if (_464)
        {
            _853 = specularTexture.sample(specularSampler, _804);
        }
        else
        {
            uint _812 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _820;
            if (_812 == 0u)
            {
                _820 = specularTexture.sample(clearcoatSampler, _804);
            }
            else
            {
                _820 = float4(0.0);
            }
            float4 _828;
            if (_812 == 1u)
            {
                _828 = specularTexture.sample(sheenSampler, _804);
            }
            else
            {
                _828 = _820;
            }
            float4 _836;
            if (_812 == 2u)
            {
                _836 = specularTexture.sample(specularSampler, _804);
            }
            else
            {
                _836 = _828;
            }
            float4 _844;
            if (_812 == 3u)
            {
                _844 = specularTexture.sample(iridescenceSampler, _804);
            }
            else
            {
                _844 = _836;
            }
            float4 _852;
            if (_812 == 4u)
            {
                _852 = specularTexture.sample(anisotropySampler, _804);
            }
            else
            {
                _852 = _844;
            }
            _853 = _852;
        }
        float2 _859 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _872 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _859) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _859) + MaterialExt.uvTransformExt[13u].z);
        float4 _921;
        if (_464)
        {
            _921 = specularColorTexture.sample(specularSampler, _872);
        }
        else
        {
            uint _880 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _888;
            if (_880 == 0u)
            {
                _888 = specularColorTexture.sample(clearcoatSampler, _872);
            }
            else
            {
                _888 = float4(0.0);
            }
            float4 _896;
            if (_880 == 1u)
            {
                _896 = specularColorTexture.sample(sheenSampler, _872);
            }
            else
            {
                _896 = _888;
            }
            float4 _904;
            if (_880 == 2u)
            {
                _904 = specularColorTexture.sample(specularSampler, _872);
            }
            else
            {
                _904 = _896;
            }
            float4 _912;
            if (_880 == 3u)
            {
                _912 = specularColorTexture.sample(iridescenceSampler, _872);
            }
            else
            {
                _912 = _904;
            }
            float4 _920;
            if (_880 == 4u)
            {
                _920 = specularColorTexture.sample(anisotropySampler, _872);
            }
            else
            {
                _920 = _912;
            }
            _921 = _920;
        }
        float2 _927 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _940 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _927) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _927) + MaterialExt.uvTransformExt[15u].z);
        float4 _989;
        if (_464)
        {
            _989 = iridescenceTexture.sample(iridescenceSampler, _940);
        }
        else
        {
            uint _948 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _956;
            if (_948 == 0u)
            {
                _956 = iridescenceTexture.sample(clearcoatSampler, _940);
            }
            else
            {
                _956 = float4(0.0);
            }
            float4 _964;
            if (_948 == 1u)
            {
                _964 = iridescenceTexture.sample(sheenSampler, _940);
            }
            else
            {
                _964 = _956;
            }
            float4 _972;
            if (_948 == 2u)
            {
                _972 = iridescenceTexture.sample(specularSampler, _940);
            }
            else
            {
                _972 = _964;
            }
            float4 _980;
            if (_948 == 3u)
            {
                _980 = iridescenceTexture.sample(iridescenceSampler, _940);
            }
            else
            {
                _980 = _972;
            }
            float4 _988;
            if (_948 == 4u)
            {
                _988 = iridescenceTexture.sample(anisotropySampler, _940);
            }
            else
            {
                _988 = _980;
            }
            _989 = _988;
        }
        float2 _995 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1008 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _995) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _995) + MaterialExt.uvTransformExt[17u].z);
        float4 _1057;
        if (_464)
        {
            _1057 = iridescenceThicknessTexture.sample(iridescenceSampler, _1008);
        }
        else
        {
            uint _1016 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1024;
            if (_1016 == 0u)
            {
                _1024 = iridescenceThicknessTexture.sample(clearcoatSampler, _1008);
            }
            else
            {
                _1024 = float4(0.0);
            }
            float4 _1032;
            if (_1016 == 1u)
            {
                _1032 = iridescenceThicknessTexture.sample(sheenSampler, _1008);
            }
            else
            {
                _1032 = _1024;
            }
            float4 _1040;
            if (_1016 == 2u)
            {
                _1040 = iridescenceThicknessTexture.sample(specularSampler, _1008);
            }
            else
            {
                _1040 = _1032;
            }
            float4 _1048;
            if (_1016 == 3u)
            {
                _1048 = iridescenceThicknessTexture.sample(iridescenceSampler, _1008);
            }
            else
            {
                _1048 = _1040;
            }
            float4 _1056;
            if (_1016 == 4u)
            {
                _1056 = iridescenceThicknessTexture.sample(anisotropySampler, _1008);
            }
            else
            {
                _1056 = _1048;
            }
            _1057 = _1056;
        }
        float2 _1063 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1076 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1063) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1063) + MaterialExt.uvTransformExt[19u].z);
        float4 _1125;
        if (_464)
        {
            _1125 = anisotropyTexture.sample(anisotropySampler, _1076);
        }
        else
        {
            uint _1084 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1092;
            if (_1084 == 0u)
            {
                _1092 = anisotropyTexture.sample(clearcoatSampler, _1076);
            }
            else
            {
                _1092 = float4(0.0);
            }
            float4 _1100;
            if (_1084 == 1u)
            {
                _1100 = anisotropyTexture.sample(sheenSampler, _1076);
            }
            else
            {
                _1100 = _1092;
            }
            float4 _1108;
            if (_1084 == 2u)
            {
                _1108 = anisotropyTexture.sample(specularSampler, _1076);
            }
            else
            {
                _1108 = _1100;
            }
            float4 _1116;
            if (_1084 == 3u)
            {
                _1116 = anisotropyTexture.sample(iridescenceSampler, _1076);
            }
            else
            {
                _1116 = _1108;
            }
            float4 _1124;
            if (_1084 == 4u)
            {
                _1124 = anisotropyTexture.sample(anisotropySampler, _1076);
            }
            else
            {
                _1124 = _1116;
            }
            _1125 = _1124;
        }
        float2 _1131 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1144 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1131) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1131) + MaterialExt.uvTransformExt[29u].z);
        float4 _1193;
        if (_464)
        {
            _1193 = retroreflectionTexture.sample(anisotropySampler, _1144);
        }
        else
        {
            uint _1152 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1160;
            if (_1152 == 0u)
            {
                _1160 = retroreflectionTexture.sample(clearcoatSampler, _1144);
            }
            else
            {
                _1160 = float4(0.0);
            }
            float4 _1168;
            if (_1152 == 1u)
            {
                _1168 = retroreflectionTexture.sample(sheenSampler, _1144);
            }
            else
            {
                _1168 = _1160;
            }
            float4 _1176;
            if (_1152 == 2u)
            {
                _1176 = retroreflectionTexture.sample(specularSampler, _1144);
            }
            else
            {
                _1176 = _1168;
            }
            float4 _1184;
            if (_1152 == 3u)
            {
                _1184 = retroreflectionTexture.sample(iridescenceSampler, _1144);
            }
            else
            {
                _1184 = _1176;
            }
            float4 _1192;
            if (_1152 == 4u)
            {
                _1192 = retroreflectionTexture.sample(anisotropySampler, _1144);
            }
            else
            {
                _1192 = _1184;
            }
            _1193 = _1192;
        }
        float2 _1200 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1215 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1200) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1200) + Material.uvTransform[7u].z));
        float3 _1232;
        if (Material.materialFlags2.x != 0u)
        {
            _1232 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1232 = float3(0.039999999105930328369140625);
        }
        bool _1234 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1258;
        float3 _1259;
        if (_1234)
        {
            float3 _1250;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1250 = MaterialExt.sheen.xyz * _717.xyz;
            }
            else
            {
                _1250 = MaterialExt.sheen.xyz;
            }
            float _1257;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1257 = MaterialExt.sheen.w * _785.w;
            }
            else
            {
                _1257 = MaterialExt.sheen.w;
            }
            _1258 = _1257;
            _1259 = _1250;
        }
        else
        {
            _1258 = 0.0;
            _1259 = float3(0.0);
        }
        bool _1261 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1313;
        float3 _1314;
        float _1315;
        if (_1261)
        {
            float _1277;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1277 = MaterialExt.clearcoat.x * _513.x;
            }
            else
            {
                _1277 = MaterialExt.clearcoat.x;
            }
            float _1284;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1284 = MaterialExt.clearcoat.y * _581.y;
            }
            else
            {
                _1284 = MaterialExt.clearcoat.y;
            }
            float3 _1311;
            do
            {
                bool _1292;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1292 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1292 = false;
                }
                if (_1292)
                {
                    float3 _1302 = fast::normalize(((_649.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1311 = ((_359 * _1302.x) + (_358 * _1302.y)) + (_360 * _1302.z);
                    break;
                }
                _1311 = _360;
                break;
            } while(false);
            _1313 = _1277;
            _1314 = _1311;
            _1315 = fast::clamp(_1284, 0.0, 1.0);
        }
        else
        {
            _1313 = 0.0;
            _1314 = _360;
            _1315 = 0.0;
        }
        bool3 _1316 = bool3(_1261);
        float3 _1349;
        float3 _1350;
        float _1351;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1330;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1329 = float4(1.0);
                _1329.w = _853.w;
                _1330 = _1329;
            }
            else
            {
                _1330 = float4(1.0);
            }
            float4 _1336;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1336 = float4(_921.x, _921.y, _921.z, _1330.w);
            }
            else
            {
                _1336 = _1330;
            }
            float _1347 = MaterialExt.specular.w * _1336.w;
            _1349 = precise::min((_1232 * MaterialExt.specular.xyz) * _1336.xyz, float3(1.0));
            _1350 = float3(_1347);
            _1351 = _1347;
        }
        else
        {
            _1349 = _1232;
            _1350 = float3(1.0);
            _1351 = 1.0;
        }
        bool _1353 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _1380;
        float _1381;
        float _1382;
        if (_1353)
        {
            float _1370;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _1370 = MaterialExt.iridescence.x * _989.x;
            }
            else
            {
                _1370 = MaterialExt.iridescence.x;
            }
            float _1379;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _1379 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1057.y);
            }
            else
            {
                _1379 = MaterialExt.iridescence.w;
            }
            _1380 = _1370;
            _1381 = MaterialExt.iridescence.y;
            _1382 = _1379;
        }
        else
        {
            _1380 = 0.0;
            _1381 = 1.2999999523162841796875;
            _1382 = 0.0;
        }
        bool _1384 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _1426;
        float3 _1427;
        float _1428;
        if (_1384)
        {
            float2 _1397;
            float _1398;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _1397 = (_1125.xy * 2.0) - float2(1.0);
                _1398 = _1125.z;
            }
            else
            {
                _1397 = float2(1.0, 0.0);
                _1398 = 1.0;
            }
            float _1401 = cos(MaterialExt.anisotropy.y);
            float _1402 = sin(MaterialExt.anisotropy.y);
            float3 _1412 = fast::normalize(float3((_1401 * _1397.x) - (_1402 * _1397.y), (_1402 * _1397.x) + (_1401 * _1397.y), 0.0));
            float3 _1420 = ((_359 * _1412.x) + (_358 * _1412.y)) + (_410 * _1412.z);
            _1426 = _1420;
            _1427 = cross(_360, _1420);
            _1428 = fast::clamp(MaterialExt.anisotropy.x * _1398, 0.0, 1.0);
        }
        else
        {
            _1426 = _359;
            _1427 = _358;
            _1428 = 0.0;
        }
        float _1444;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _1443;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _1443 = MaterialExt.retroreflection.x * _1193.x;
            }
            else
            {
                _1443 = MaterialExt.retroreflection.x;
            }
            _1444 = _1443;
        }
        else
        {
            _1444 = 0.0;
        }
        float _1445 = fast::clamp(fast::clamp(Material.pbrParams.y * _432.y, 0.0, 1.0), 0.0, 1.0);
        float _1447 = _1445 * _1445;
        float _1448 = dot(_410, _327);
        float _1449 = fast::clamp(_1448, 0.0, 1.0);
        float3 _1723;
        float3 _1724;
        float _1725;
        if (_1353)
        {
            float _1455;
            float _1461;
            bool _1462;
            float3 _1590;
            do
            {
                _1455 = mix(1.0, _1381, smoothstep(0.0, 0.02999999932944774627685546875, _1382));
                _1461 = 1.0 - ((1.0 / (_1455 * _1455)) * (1.0 - (_1449 * _1449)));
                _1462 = _1461 < 0.0;
                if (_1462)
                {
                    _1590 = float3(1.0);
                    break;
                }
                float _1465 = sqrt(_1461);
                float _1468 = (_1455 - 1.0) / (_1455 + 1.0);
                float _1469 = _1468 * _1468;
                float _1471 = fast::clamp(1.0 - _1449, 0.0, 1.0);
                float _1472 = _1471 * _1471;
                float _1477 = _1469 + ((1.0 - _1469) * ((_1471 * _1472) * _1472));
                float _1478 = 1.0 - _1477;
                bool _1479 = _1455 < 1.0;
                float _1481 = 0.0;
                float _1482 = 3.1415927410125732421875;
                float3 _1485 = sqrt(fast::clamp(_1349, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1488 = (float3(1.0) + _1485) / (float3(1.0) - _1485);
                float3 _1489 = float3(_1455);
                float3 _1492 = (_1488 - _1489) / (_1488 + _1489);
                float3 _1493 = _1492 * _1492;
                float _1495 = fast::clamp(1.0 - _1465, 0.0, 1.0);
                float _1496 = _1495 * _1495;
                float3 _1501 = _1493 + ((float3(1.0) - _1493) * ((_1495 * _1496) * _1496));
                float3 _1505 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1488.x < _1455));
                float3 _1511;
                if (_1488.y < _1455)
                {
                    float3 _1510 = _1505;
                    _1510.y = 3.1415927410125732421875;
                    _1511 = _1510;
                }
                else
                {
                    _1511 = _1505;
                }
                float3 _1517;
                if (_1488.z < _1455)
                {
                    float3 _1516 = _1511;
                    _1516.z = 3.1415927410125732421875;
                    _1517 = _1516;
                }
                else
                {
                    _1517 = _1511;
                }
                float _1520 = ((2.0 * _1455) * _1382) * _1465;
                float3 _1522 = float3(_1479 ? 0.0 : 3.1415927410125732421875) + _1517;
                float3 _1524 = fast::clamp(_1501 * _1477, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1525 = sqrt(_1524);
                float3 _1529 = (_1501 * (_1478 * _1478)) / (float3(1.0) - _1524);
                float3 _1534 = (_1529 - float3(_1478)) * _1525;
                float3 _1535 = _1522 * 1.0;
                float _1541 = _1520 * _1520;
                float3 _1545 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1520 * 6.2831850833333646733080968260765e-09)) + _1535)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1541 * (-3.9478415652677374052086090028268e-17)));
                _1545.x = _1545.x + ((1.6440829142538859741762280464172e-08 * cos((_1520 * 0.014073706232011318206787109375) + _1535.x)) * exp(_1541 * (-1.7876617164347408106550574302673e-07)));
                float3 _1563 = _1522 * 2.0;
                float3 _1572 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1520 * 1.2566370166666729346616193652153e-08)) + _1563)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1541 * (-1.5791366261070949620834436011307e-16)));
                _1572.x = _1572.x + ((1.6440829142538859741762280464172e-08 * cos((_1520 * 0.02814741246402263641357421875) + _1563.x)) * exp(_1541 * (-7.1506468657389632426202297210693e-07)));
                _1590 = precise::max(((float3(_1477) + _1529) + (_1534 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1545 * float3(9358914.0))) * 2.0))) + ((_1534 * _1525) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1572 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1720;
            do
            {
                if (_1462)
                {
                    _1720 = float3(1.0);
                    break;
                }
                float _1595 = sqrt(_1461);
                float _1598 = (_1455 - 1.0) / (_1455 + 1.0);
                float _1599 = _1598 * _1598;
                float _1601 = fast::clamp(1.0 - _1449, 0.0, 1.0);
                float _1602 = _1601 * _1601;
                float _1607 = _1599 + ((1.0 - _1599) * ((_1601 * _1602) * _1602));
                float _1608 = 1.0 - _1607;
                bool _1609 = _1455 < 1.0;
                float _1611 = 0.0;
                float _1612 = 3.1415927410125732421875;
                float3 _1615 = sqrt(fast::clamp(_322.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1618 = (float3(1.0) + _1615) / (float3(1.0) - _1615);
                float3 _1619 = float3(_1455);
                float3 _1622 = (_1618 - _1619) / (_1618 + _1619);
                float3 _1623 = _1622 * _1622;
                float _1625 = fast::clamp(1.0 - _1595, 0.0, 1.0);
                float _1626 = _1625 * _1625;
                float3 _1631 = _1623 + ((float3(1.0) - _1623) * ((_1625 * _1626) * _1626));
                float3 _1635 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1618.x < _1455));
                float3 _1641;
                if (_1618.y < _1455)
                {
                    float3 _1640 = _1635;
                    _1640.y = 3.1415927410125732421875;
                    _1641 = _1640;
                }
                else
                {
                    _1641 = _1635;
                }
                float3 _1647;
                if (_1618.z < _1455)
                {
                    float3 _1646 = _1641;
                    _1646.z = 3.1415927410125732421875;
                    _1647 = _1646;
                }
                else
                {
                    _1647 = _1641;
                }
                float _1650 = ((2.0 * _1455) * _1382) * _1595;
                float3 _1652 = float3(_1609 ? 0.0 : 3.1415927410125732421875) + _1647;
                float3 _1654 = fast::clamp(_1631 * _1607, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1655 = sqrt(_1654);
                float3 _1659 = (_1631 * (_1608 * _1608)) / (float3(1.0) - _1654);
                float3 _1664 = (_1659 - float3(_1608)) * _1655;
                float3 _1665 = _1652 * 1.0;
                float _1671 = _1650 * _1650;
                float3 _1675 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1650 * 6.2831850833333646733080968260765e-09)) + _1665)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1671 * (-3.9478415652677374052086090028268e-17)));
                _1675.x = _1675.x + ((1.6440829142538859741762280464172e-08 * cos((_1650 * 0.014073706232011318206787109375) + _1665.x)) * exp(_1671 * (-1.7876617164347408106550574302673e-07)));
                float3 _1693 = _1652 * 2.0;
                float3 _1702 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1650 * 1.2566370166666729346616193652153e-08)) + _1693)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1671 * (-1.5791366261070949620834436011307e-16)));
                _1702.x = _1702.x + ((1.6440829142538859741762280464172e-08 * cos((_1650 * 0.02814741246402263641357421875) + _1693.x)) * exp(_1671 * (-7.1506468657389632426202297210693e-07)));
                _1720 = precise::max(((float3(_1607) + _1659) + (_1664 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1675 * float3(9358914.0))) * 2.0))) + ((_1664 * _1655) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1702 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1723 = _1720;
            _1724 = _1590;
            _1725 = (_1382 == 0.0) ? 0.0 : _1380;
        }
        else
        {
            _1723 = float3(0.0);
            _1724 = float3(0.0);
            _1725 = _1380;
        }
        float3 _1738;
        if (_1261)
        {
            float3 _1730 = float3(0.959999978542327880859375);
            float3 _1731 = float3(1.0);
            _1738 = select(float3(0.0), float3(0.039999999105930328369140625), _1316) + (select(float3(1.0), float3(0.959999978542327880859375), _1316) * powr(fast::clamp(1.0 - fast::clamp(dot(_1314, _327), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1738 = float3(0.0);
        }
        float3x3 _1750 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _1753 = irradianceEnvTexture.sample(envSampler, (_410 * _1750));
        float3 _1758 = (_1753.xyz * Frame.iblParams.y) * _322.xyz;
        float2 _1760 = fast::clamp(float2(_1449, _1445), float2(0.0), float2(1.0));
        float4 _1764 = brdfLutTexture.sample(brdfLutSampler, _1760);
        float _1765 = 1.0 - _1445;
        float3 _1766 = float3(_1765);
        float _1769 = 1.0 - _1449;
        float _1770 = powr(_1769, 5.0);
        float _1773 = _1764.x;
        float _1775 = _1764.y;
        float3 _1778 = (((_322.xyz + ((precise::max(_1766, _322.xyz) - _322.xyz) * _1770)) * _1773) + float3(_1775)) * 1.0;
        float _1780 = 1.0 - (_1773 + _1775);
        float3 _1781 = float3(1.0) - _322.xyz;
        float3 _1784 = (_322.xyz + (_1781 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1790 = _1778 + (((_1778 * _1780) * _1784) / (float3(1.0) - (_1784 * _1780)));
        float4 _1794 = brdfLutTexture.sample(brdfLutSampler, _1760);
        float _1799 = _1794.x;
        float _1801 = _1794.y;
        float3 _1804 = (((_1349 + ((precise::max(_1766, _1349) - _1349) * _1770)) * _1799) + float3(_1801)) * _1351;
        float _1806 = 1.0 - (_1799 + _1801);
        float3 _1810 = (_1349 + ((float3(1.0) - _1349) * float3(0.0476190485060214996337890625))) * _1351;
        float3 _1816 = _1804 + (((_1804 * _1806) * _1810) / (float3(1.0) - (_1810 * _1806)));
        float3 _1860;
        if (_1384)
        {
            float _1823 = 1.0 - (_1428 * _1765);
            _1860 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_327, fast::normalize(mix(cross(cross(_1427, _327), _1427), _410, float3(((_1823 * _1823) * _1823) * _1823))))) * _1750), level(_1445 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1860 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_327, _410)) * _1750), level(_1445 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _1861 = _1790 * _1860;
        float3 _1862 = mix(_1758, _1860, _1816);
        float3 _1878;
        float3 _1879;
        if (_1353)
        {
            float3 _1866 = float3(_1725);
            _1878 = mix(_1862, (_1758 * (1.0 - precise::max(_1724.x, precise::max(_1724.y, _1724.z)))) + (_1724 * _1860), _1866);
            _1879 = mix(_1861, _1860 * _1723, _1866);
        }
        else
        {
            _1878 = _1862;
            _1879 = _1861;
        }
        bool _1880 = _1444 != 0.0;
        float3 _1952;
        float3 _1953;
        if (_1880)
        {
            float3 _1885 = ((_410 * 2.0) * _1448) - _327;
            float3 _1929;
            if (_1384)
            {
                float _1892 = 1.0 - (_1428 * _1765);
                _1929 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1885, fast::normalize(mix(cross(cross(_1427, _1885), _1427), _410, float3(((_1892 * _1892) * _1892) * _1892))))) * _1750), level(_1445 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _1929 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1885, _410)) * _1750), level(_1445 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _1930 = _1790 * _1929;
            float3 _1931 = mix(_1758, _1929, _1816);
            float3 _1947;
            float3 _1948;
            if (_1353)
            {
                float3 _1935 = float3(_1725);
                _1947 = mix(_1931, (_1758 * (1.0 - precise::max(_1724.x, precise::max(_1724.y, _1724.z)))) + (_1724 * _1929), _1935);
                _1948 = mix(_1930, _1929 * _1723, _1935);
            }
            else
            {
                _1947 = _1931;
                _1948 = _1930;
            }
            float3 _1949 = float3(_1444);
            _1952 = mix(_1879, _1948, _1949);
            _1953 = mix(_1878, _1947, _1949);
        }
        else
        {
            _1952 = _1879;
            _1953 = _1878;
        }
        float3 _1971;
        if (_1261)
        {
            _1971 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_327, _1314)) * _1750), level(_1315 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1971 = float3(0.0);
        }
        float _2010;
        float3 _2011;
        if (_1234)
        {
            float2 _1981 = float2(_1449, _1258);
            _2010 = 1.0 - (precise::max(precise::max(_1259.x, _1259.y), _1259.z) * sheenELutTexture.sample(brdfLutSampler, _1981, level(0.0)).x);
            _2011 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_327, _410)) * _1750), level(_1258 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1259) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_1981, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _2010 = 1.0;
            _2011 = float3(0.0);
        }
        float3 _2012 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _432.z, 0.0, 1.0), 0.0, 1.0));
        float3 _2016 = _1738 * (_1261 ? _1313 : 0.0);
        float3 _2023 = mix(_2011 + (mix(_1953, _1952, _2012) * _2010), _1971, _2016) * (1.0 + (Material.pbrParams.w * (_1215.x - 1.0)));
        float3 _2787;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _2031 = ((_410 * 2.0) * _1448) - _327;
            uint _2032 = min(Lights.lightInfo.x, 64u);
            float3 _2034;
            _2034 = float3(0.0);
            float3 _2035;
            for (uint _2037 = 0u; _2037 < _2032; _2034 = _2035, _2037++)
            {
                uint _2042 = 4u * _2037;
                uint _2045 = _2042 + 2u;
                uint _2048 = _2042 + 3u;
                float3 _2060;
                if (uint(Lights.lights[_2048].y) != 0u)
                {
                    _2060 = Lights.lights[_2045].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _2060 = -Lights.lights[_2042].xyz;
                }
                float3 _2061 = fast::normalize(_2060);
                float3 _2063 = fast::normalize(_2061 + _327);
                float _2065 = fast::clamp(dot(_410, _2061), 0.0, 1.0);
                float _2066 = dot(_410, _2063);
                float _2067 = fast::clamp(_2066, 0.0, 1.0);
                uint _2068 = _2042 + 1u;
                uint _2074 = uint(Lights.lights[_2048].y);
                float _2095;
                if (_2074 != 0u)
                {
                    float _2079 = length(_2060);
                    float _2094;
                    do
                    {
                        if (Lights.lights[_2042].w <= 0.0)
                        {
                            _2094 = 1.0 / powr(_2079, 2.0);
                            break;
                        }
                        _2094 = precise::max(precise::min(1.0 - powr(_2079 / Lights.lights[_2042].w, 4.0), 1.0), 0.0) / powr(_2079, 2.0);
                        break;
                    } while(false);
                    _2095 = _2094;
                }
                else
                {
                    _2095 = 1.0;
                }
                float _2119;
                if (_2074 == 2u)
                {
                    float _2118;
                    do
                    {
                        float _2107 = dot(fast::normalize(Lights.lights[_2042].xyz), fast::normalize(-_2060));
                        if (_2107 > Lights.lights[_2048].x)
                        {
                            if (_2107 < Lights.lights[_2045].w)
                            {
                                float _2116 = (_2107 - Lights.lights[_2048].x) / (Lights.lights[_2045].w - Lights.lights[_2048].x);
                                _2118 = _2116 * _2116;
                                break;
                            }
                            _2118 = 1.0;
                            break;
                        }
                        _2118 = 0.0;
                        break;
                    } while(false);
                    _2119 = _2118;
                }
                else
                {
                    _2119 = 1.0;
                }
                float3 _2124 = Lights.lights[_2068].xyz * ((_2095 * _2119) * Lights.lights[_2068].w);
                float3 _2125 = _2124 * _2065;
                float3 _2127 = _2125 * (_322.xyz * float3(0.3183098733425140380859375));
                float3 _2130 = _1349 * _1351;
                float3 _2132 = _1350 - _2130;
                float _2135 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_327, _2063), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _2142 = Lights.lightInfo.y != 0u;
                float3 _2217;
                if (_2142)
                {
                    float3 _2216;
                    if (_1384)
                    {
                        float _2148 = precise::max(_1447, 0.00202500005252659320831298828125);
                        float _2150 = mix(_2148, 1.0, _1428 * _1428);
                        float _2151 = precise::min(_2148, 1.0);
                        float _2172 = _2150 * _2151;
                        float3 _2176 = float3(_2151 * dot(_1426, _2063), _2150 * dot(_1427, _2063), _2172 * fast::clamp(_2066, 0.001000000047497451305389404296875, 1.0));
                        float _2178 = _2172 / dot(_2176, _2176);
                        _2216 = _2125 * float3(fast::clamp(0.5 / ((_2065 * length(float3(_2150 * dot(_1426, _327), _2151 * dot(_1427, _327), _1448))) + (_1448 * length(float3(_2150 * dot(_1426, _2061), _2151 * dot(_1427, _2061), _2065)))), 0.0, 1.0) * (((_2172 * _2178) * _2178) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _2188;
                        float _2185 = precise::max(_1447, 0.00202500005252659320831298828125);
                        float _2205;
                        do
                        {
                            _2188 = _2185 * _2185;
                            float _2190 = 1.0 - _2188;
                            float _2200 = (_2065 * sqrt(((_1449 * _1449) * _2190) + _2188)) + (_1449 * sqrt(((_2065 * _2065) * _2190) + _2188));
                            if (_2200 > 0.0)
                            {
                                _2205 = 0.5 / _2200;
                                break;
                            }
                            _2205 = 0.0;
                            break;
                        } while(false);
                        float _2209 = ((_2067 * _2067) * (_2188 - 1.0)) + 1.0;
                        _2216 = _2125 * float3(_2205 * (_2188 / ((3.1415927410125732421875 * _2209) * _2209)));
                    }
                    _2217 = _2216;
                }
                else
                {
                    _2217 = float3(0.0);
                }
                float3 _2218 = (_322.xyz + (_1781 * _2135)) * _2217;
                float3 _2219 = mix(_2127, _2217, _2130 + (_2132 * _2135));
                float3 _2235;
                float3 _2236;
                if (_1353)
                {
                    float3 _2223 = float3(_1725);
                    _2235 = mix(_2219, (_2127 * (1.0 - precise::max(_1724.x, precise::max(_1724.y, _1724.z)))) + (_1724 * _2217), _2223);
                    _2236 = mix(_2218, _2217 * _1723, _2223);
                }
                else
                {
                    _2235 = _2219;
                    _2236 = _2218;
                }
                float3 _2352;
                float3 _2353;
                if (_1880)
                {
                    float3 _2240 = fast::normalize(_2061 + _2031);
                    float _2241 = dot(_410, _2031);
                    float _2242 = fast::clamp(_2241, 0.0, 1.0);
                    float _2243 = dot(_410, _2240);
                    float _2244 = fast::clamp(_2243, 0.0, 1.0);
                    float _2250 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_2031, _2240), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _2329;
                    if (_2142)
                    {
                        float3 _2328;
                        if (_1384)
                        {
                            float _2260 = precise::max(_1447, 0.00202500005252659320831298828125);
                            float _2262 = mix(_2260, 1.0, _1428 * _1428);
                            float _2263 = precise::min(_2260, 1.0);
                            float _2284 = _2262 * _2263;
                            float3 _2288 = float3(_2263 * dot(_1426, _2240), _2262 * dot(_1427, _2240), _2284 * fast::clamp(_2243, 0.001000000047497451305389404296875, 1.0));
                            float _2290 = _2284 / dot(_2288, _2288);
                            _2328 = _2125 * float3(fast::clamp(0.5 / ((_2065 * length(float3(_2262 * dot(_1426, _2031), _2263 * dot(_1427, _2031), _2241))) + (_2241 * length(float3(_2262 * dot(_1426, _2061), _2263 * dot(_1427, _2061), _2065)))), 0.0, 1.0) * (((_2284 * _2290) * _2290) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _2300;
                            float _2297 = precise::max(_1447, 0.00202500005252659320831298828125);
                            float _2317;
                            do
                            {
                                _2300 = _2297 * _2297;
                                float _2302 = 1.0 - _2300;
                                float _2312 = (_2065 * sqrt(((_2242 * _2242) * _2302) + _2300)) + (_2242 * sqrt(((_2065 * _2065) * _2302) + _2300));
                                if (_2312 > 0.0)
                                {
                                    _2317 = 0.5 / _2312;
                                    break;
                                }
                                _2317 = 0.0;
                                break;
                            } while(false);
                            float _2321 = ((_2244 * _2244) * (_2300 - 1.0)) + 1.0;
                            _2328 = _2125 * float3(_2317 * (_2300 / ((3.1415927410125732421875 * _2321) * _2321)));
                        }
                        _2329 = _2328;
                    }
                    else
                    {
                        _2329 = float3(0.0);
                    }
                    float3 _2330 = (_322.xyz + (_1781 * _2250)) * _2329;
                    float3 _2331 = mix(_2127, _2329, _2130 + (_2132 * _2250));
                    float3 _2347;
                    float3 _2348;
                    if (_1353)
                    {
                        float3 _2335 = float3(_1725);
                        _2347 = mix(_2331, (_2127 * (1.0 - precise::max(_1724.x, precise::max(_1724.y, _1724.z)))) + (_1724 * _2329), _2335);
                        _2348 = mix(_2330, _2329 * _1723, _2335);
                    }
                    else
                    {
                        _2347 = _2331;
                        _2348 = _2330;
                    }
                    float3 _2349 = float3(_1444);
                    _2352 = mix(_2236, _2348, _2349);
                    _2353 = mix(_2235, _2347, _2349);
                }
                else
                {
                    _2352 = _2236;
                    _2353 = _2235;
                }
                float3 _2395;
                if (_1261)
                {
                    float _2366;
                    float _2357 = fast::clamp(dot(_1314, _2061), 0.0, 1.0);
                    float _2359 = fast::clamp(dot(_1314, _327), 0.0, 1.0);
                    float _2361 = fast::clamp(dot(_1314, _2063), 0.0, 1.0);
                    float _2363 = precise::max(_1315 * _1315, 0.00202500005252659320831298828125);
                    float _2383;
                    do
                    {
                        _2366 = _2363 * _2363;
                        float _2368 = 1.0 - _2366;
                        float _2378 = (_2357 * sqrt(((_2359 * _2359) * _2368) + _2366)) + (_2359 * sqrt(((_2357 * _2357) * _2368) + _2366));
                        if (_2378 > 0.0)
                        {
                            _2383 = 0.5 / _2378;
                            break;
                        }
                        _2383 = 0.0;
                        break;
                    } while(false);
                    float _2387 = ((_2361 * _2361) * (_2366 - 1.0)) + 1.0;
                    _2395 = _2124 * (float3(_2383 * (_2366 / ((3.1415927410125732421875 * _2387) * _2387))) * _2357);
                }
                else
                {
                    _2395 = float3(0.0);
                }
                float _2534;
                float3 _2535;
                if (_1234)
                {
                    float _2398 = precise::max(_1258, 9.9999999747524270787835121154785e-07);
                    float _2399 = _2398 * _2398;
                    float _2453;
                    do
                    {
                        if (abs(_1449) < 0.5)
                        {
                            float _2414 = 1.0 - _2399;
                            float _2415 = _2414 * _2414;
                            _2453 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2415) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2415) * powr(_1449, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2415))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2415) * _1449)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2415));
                            break;
                        }
                        float _2429 = 1.0 - _2399;
                        float _2430 = _2429 * _2429;
                        float _2431 = mix(21.5473003387451171875, 25.3244991302490234375, _2430);
                        float _2432 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2430);
                        float _2433 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2430);
                        float _2434 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2430);
                        float _2435 = mix(-4.320539951324462890625, -4.859670162200927734375, _2430);
                        _2453 = exp((2.0 * (((_2431 / (1.0 + (_2432 * powr(0.5, _2433)))) + (_2434 * 0.5)) + _2435)) - (((_2431 / (1.0 + (_2432 * powr(_1769, _2433)))) + (_2434 * _1769)) + _2435));
                        break;
                    } while(false);
                    float _2501;
                    do
                    {
                        if (abs(_2065) < 0.5)
                        {
                            float _2461 = 1.0 - _2399;
                            float _2462 = _2461 * _2461;
                            _2501 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2462) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2462) * powr(_2065, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2462))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2462) * _2065)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2462));
                            break;
                        }
                        float _2476 = 1.0 - _2399;
                        float _2477 = _2476 * _2476;
                        float _2478 = mix(21.5473003387451171875, 25.3244991302490234375, _2477);
                        float _2479 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2477);
                        float _2480 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2477);
                        float _2481 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2477);
                        float _2482 = mix(-4.320539951324462890625, -4.859670162200927734375, _2477);
                        float _2491 = 1.0 - _2065;
                        _2501 = exp((2.0 * (((_2478 / (1.0 + (_2479 * powr(0.5, _2480)))) + (_2481 * 0.5)) + _2482)) - (((_2478 / (1.0 + (_2479 * powr(_2491, _2480)))) + (_2481 * _2491)) + _2482));
                        break;
                    } while(false);
                    float _2516 = precise::max(precise::max(_1259.x, _1259.y), _1259.z);
                    _2534 = precise::min(1.0 - (_2516 * sheenELutTexture.sample(brdfLutSampler, float2(_1449, _1258), level(0.0)).x), 1.0 - (_2516 * sheenELutTexture.sample(brdfLutSampler, float2(_2065, _1258), level(0.0)).x));
                    _2535 = _2124 * (((_1259 * (((2.0 + (1.0 / _2399)) * powr(1.0 - (_2067 * _2067), 0.5 / _2399)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _2453) + _2501) * ((4.0 * _1449) * _2065)), 0.0, 1.0)) * _2065);
                }
                else
                {
                    _2534 = 1.0;
                    _2535 = float3(0.0);
                }
                uint _2543 = uint(precise::max(Lights.lights[_2048].z, 0.0));
                uint _2546 = uint(precise::max(Lights.lights[_2048].w, 1.0));
                bool _2547 = Lights.lights[_2048].z >= 0.0;
                uint _2614;
                bool _2615;
                if (_2074 == 0u)
                {
                    float _2556 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2558;
                    bool _2561;
                    _2558 = _2543;
                    _2561 = false;
                    bool _2562;
                    uint _2559;
                    for (uint _2563 = 0u; _2563 < _2546; _2558 = _2559, _2561 = _2562, _2563++)
                    {
                        bool _2568 = !_2561;
                        bool _2575;
                        if (_2568)
                        {
                            _2575 = _2556 <= Shadows.shadowRects[_2543 + _2563].w;
                        }
                        else
                        {
                            _2575 = false;
                        }
                        if (_2575)
                        {
                            _2559 = _2543 + _2563;
                        }
                        else
                        {
                            _2559 = _2558;
                        }
                        _2562 = _2568 ? _2575 : true;
                    }
                    _2614 = _2558;
                    _2615 = _2547 ? _2561 : false;
                }
                else
                {
                    uint _2613;
                    if (_2074 == 1u)
                    {
                        float3 _2584 = in.in_var_WORLD_POSITION - Lights.lights[_2045].xyz;
                        float3 _2585 = abs(_2584);
                        float _2595 = _2585.x;
                        float _2596 = _2585.y;
                        bool _2602;
                        if (_2595 >= _2596)
                        {
                            _2602 = _2595 >= _2585.z;
                        }
                        else
                        {
                            _2602 = false;
                        }
                        uint _2609;
                        if (_2602)
                        {
                            _2609 = (_2584.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _2609 = (_2596 >= _2585.z) ? ((_2584.y >= 0.0) ? 2u : 3u) : ((_2584.z >= 0.0) ? 4u : 5u);
                        }
                        _2613 = _2543 + min(_2609, (_2546 - 1u));
                    }
                    else
                    {
                        _2613 = _2543;
                    }
                    _2614 = _2613;
                    _2615 = _2547;
                }
                float _2784;
                if (_2615)
                {
                    bool _2623 = Shadows.shadowParams[_2614].y > 0.5;
                    float _2633;
                    if (_2623)
                    {
                        _2633 = Shadows.shadowParams[_2614].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_2045].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _2633 = Shadows.shadowParams[_2614].x;
                    }
                    float4 _2645 = Shadows.shadowMatrices[_2614] * float4(in.in_var_WORLD_POSITION + (_360 * (Lights.shadowInfo.x * _2633)), 1.0);
                    float _2647 = _2645.w;
                    float3 _2651 = _2645.xyz / float3(precise::max(abs(_2647), 9.9999996826552253889678874634872e-21));
                    bool _2657;
                    if (_2647 > 0.0)
                    {
                        _2657 = _2651.z >= 0.0;
                    }
                    else
                    {
                        _2657 = false;
                    }
                    bool _2662;
                    if (_2657)
                    {
                        _2662 = _2651.z <= 1.0;
                    }
                    else
                    {
                        _2662 = false;
                    }
                    bool _2668;
                    if (_2662)
                    {
                        _2668 = abs(_2651.x) <= 1.0;
                    }
                    else
                    {
                        _2668 = false;
                    }
                    bool _2674;
                    if (_2668)
                    {
                        _2674 = abs(_2651.y) <= 1.0;
                    }
                    else
                    {
                        _2674 = false;
                    }
                    float _2676 = fast::clamp(_2651.z, 0.0, 1.0);
                    float _2694;
                    do
                    {
                        if (_2623)
                        {
                            float _2683 = Shadows.shadowParams[_2614].z - Shadows.shadowParams[_2614].w;
                            _2694 = ((Shadows.shadowParams[_2614].z * Shadows.shadowParams[_2614].w) / _2683) / (_2676 + (Shadows.shadowParams[_2614].w / _2683));
                            break;
                        }
                        _2694 = Shadows.shadowParams[_2614].z + (_2676 * (Shadows.shadowParams[_2614].w - Shadows.shadowParams[_2614].z));
                        break;
                    } while(false);
                    float _2698 = _2694 - (Lights.shadowInfo.y * _2633);
                    int2 _2712 = int2(Shadows.shadowRects[_2614].xy);
                    int2 _2716 = (_2712 + int2(Shadows.shadowRects[_2614].zz)) - int2(1);
                    int2 _2719 = clamp(int2(floor(Shadows.shadowRects[_2614].xy + (float2(fast::clamp((_2651.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2651.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2614].z))), _2712, _2716);
                    int _2723 = int(Lights.lightInfo.z != 0u);
                    int _2724 = -_2723;
                    float _2726;
                    float _2729;
                    _2726 = 0.0;
                    _2729 = 0.0;
                    float _2727;
                    float _2730;
                    for (int _2731 = _2724; _2731 <= _2723; _2726 = _2727, _2729 = _2730, _2731++)
                    {
                        _2727 = _2726;
                        _2730 = _2729;
                        float _2737;
                        float _2739;
                        for (int _2740 = _2724; _2740 <= _2723; _2727 = _2737, _2730 = _2739, _2740++)
                        {
                            float4 _2757 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_2719 + int2(_2740, _2731), _2712, _2716)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _2758 = _2757.x;
                            float _2776;
                            do
                            {
                                if (_2623)
                                {
                                    float _2765 = Shadows.shadowParams[_2614].z - Shadows.shadowParams[_2614].w;
                                    _2776 = ((Shadows.shadowParams[_2614].z * Shadows.shadowParams[_2614].w) / _2765) / (_2758 + (Shadows.shadowParams[_2614].w / _2765));
                                    break;
                                }
                                _2776 = Shadows.shadowParams[_2614].z + (_2758 * (Shadows.shadowParams[_2614].w - Shadows.shadowParams[_2614].z));
                                break;
                            } while(false);
                            _2739 = _2730 + float(_2776 >= _2698);
                            _2737 = _2727 + 1.0;
                        }
                    }
                    float _2783;
                    if (_2674)
                    {
                        _2783 = _2729 / _2726;
                    }
                    else
                    {
                        _2783 = 1.0;
                    }
                    _2784 = _2783;
                }
                else
                {
                    _2784 = 1.0;
                }
                _2035 = _2034 + (mix(_2535 + (mix(_2353, _2352, _2012) * _2534), _2395, _2016) * _2784);
            }
            _2787 = _2023 + _2034;
        }
        else
        {
            _2787 = _2023;
        }
        float2 _2794 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2809 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2794) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2794) + Material.uvTransform[9u].z));
        float3 _2817 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2809.xyz;
        float3 _2826;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2826 = _2817 + _322.xyz;
        }
        else
        {
            _2826 = (_2817 * (float3(1.0) - _2016)) + _2787;
        }
        float4 _2837;
        if (Material.materialFlags.x == 1u)
        {
            if (_322.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2836;
            _2836.w = 1.0;
            _2837 = _2836;
        }
        else
        {
            _2837 = _322;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _2924 = float4(_2826, _2837.w);
            break;
        }
        float3 _2854 = _2826 * Frame.iblParams.x;
        float3 _2913;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2897;
            do
            {
                float _2865 = precise::min(_2854.x, precise::min(_2854.y, _2854.z));
                float _2873;
                if (_2865 < 0.07999999821186065673828125)
                {
                    _2873 = _2865 - ((6.25 * _2865) * _2865);
                }
                else
                {
                    _2873 = 0.039999999105930328369140625;
                }
                float3 _2875 = _2854 - float3(_2873);
                float _2880 = precise::max(_2875.x, precise::max(_2875.y, _2875.z));
                if (_2880 < 0.7599999904632568359375)
                {
                    _2897 = _2875;
                    break;
                }
                float _2886 = 1.0 - (0.0576000027358531951904296875 / (_2880 + (-0.519999980926513671875)));
                _2897 = mix(_2875 * (_2886 / _2880), float3(1.0) * _2886, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2880 - _2886)) + 1.0))));
                break;
            } while(false);
            _2913 = _2897;
        }
        else
        {
            float3 _2912;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2901 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2854;
                _2912 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2901 * (_2901 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2901 * ((_2901 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _2912 = _2854;
            }
            _2913 = _2912;
        }
        float3 _2918;
        if (Frame.frameFlags.x != 0u)
        {
            _2918 = powr(_2913, float3(0.454545438289642333984375));
        }
        else
        {
            _2918 = _2913;
        }
        _2924 = float4(_2918, _2837.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _2924;
    return out;
}

