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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], constant type_MaterialExt& MaterialExt [[buffer(4)]], constant type_Object& Object [[buffer(5)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> transmissionFramebufferTexture [[texture(7)]], texture2d<float> baseColorTexture [[texture(8)]], texture2d<float> metallicRoughnessTexture [[texture(9)]], texture2d<float> normalTexture [[texture(10)]], texture2d<float> occlusionTexture [[texture(11)]], texture2d<float> emissiveTexture [[texture(12)]], texture2d<float> clearcoatTexture [[texture(13)]], texture2d<float> clearcoatRoughnessTexture [[texture(14)]], texture2d<float> clearcoatNormalTexture [[texture(15)]], texture2d<float> sheenColorTexture [[texture(16)]], texture2d<float> sheenRoughnessTexture [[texture(17)]], texture2d<float> specularTexture [[texture(18)]], texture2d<float> specularColorTexture [[texture(19)]], texture2d<float> iridescenceTexture [[texture(20)]], texture2d<float> iridescenceThicknessTexture [[texture(21)]], texture2d<float> anisotropyTexture [[texture(22)]], texture2d<float> transmissionTexture [[texture(23)]], texture2d<float> thicknessTexture [[texture(24)]], texture2d<float> retroreflectionTexture [[texture(25)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler clearcoatSampler [[sampler(9)]], sampler sheenSampler [[sampler(10)]], sampler specularSampler [[sampler(11)]], sampler iridescenceSampler [[sampler(12)]], sampler anisotropySampler [[sampler(13)]], sampler transmissionSampler [[sampler(14)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _3167;
    do
    {
        float2 _313 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _328 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _313) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _313) + Material.uvTransform[1u].z));
        float4 _330 = (Material.baseColorFactor * _328) * in.in_var_COLOR0;
        float4 _337;
        if (Material.materialFlags.x == 0u)
        {
            float4 _336 = _330;
            _336.w = 1.0;
            _337 = _336;
        }
        else
        {
            _337 = _330;
        }
        float3 _341 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _342 = fast::normalize(_341);
        float3 _343 = fast::normalize(in.in_var_TANGENT);
        float3 _344 = fast::normalize(in.in_var_BINORMAL);
        float3 _345 = fast::normalize(in.in_var_NORMAL);
        float3 _346 = dfdx(in.in_var_WORLD_POSITION);
        float3 _347 = dfdy(in.in_var_WORLD_POSITION);
        float3 _348 = cross(_346, _347);
        float3 _366;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _365;
            if (dot(_348, _348) > 1.0000000031710768509710513471353e-30)
            {
                float3 _357 = fast::normalize(_348);
                float3 _364;
                if (dot(_357, _341) < 0.0)
                {
                    _364 = -_357;
                }
                else
                {
                    _364 = _357;
                }
                _365 = _364;
            }
            else
            {
                _365 = _345;
            }
            _366 = _365;
        }
        else
        {
            _366 = _345;
        }
        float3 _373;
        float3 _374;
        float3 _375;
        if (!gl_FrontFacing)
        {
            _373 = -_344;
            _374 = -_343;
            _375 = -_366;
        }
        else
        {
            _373 = _344;
            _374 = _343;
            _375 = _366;
        }
        float2 _382 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _397 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _382) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _382) + Material.uvTransform[5u].z));
        bool _406;
        if (Material.materialFlags.z != 0u)
        {
            _406 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _406 = false;
        }
        float3 _425;
        if (_406)
        {
            float3 _415 = fast::normalize(((_397.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _425 = fast::normalize(((_374 * _415.x) + (_373 * _415.y)) + (_375 * _415.z));
        }
        else
        {
            _425 = _375;
        }
        float2 _432 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _447 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _432) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _432) + Material.uvTransform[3u].z));
        float2 _464 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].x == 1u));
        float4 _479 = clearcoatTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[0u].xy, _464) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _464) + MaterialExt.uvTransformExt[1u].z));
        float2 _486 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].y == 1u));
        float4 _501 = clearcoatRoughnessTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[2u].xy, _486) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _486) + MaterialExt.uvTransformExt[3u].z));
        float2 _508 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].z == 1u));
        float4 _523 = clearcoatNormalTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[4u].xy, _508) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _508) + MaterialExt.uvTransformExt[5u].z));
        float2 _530 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].w == 1u));
        float4 _545 = sheenColorTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[6u].xy, _530) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _530) + MaterialExt.uvTransformExt[7u].z));
        float2 _552 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].x == 1u));
        float4 _567 = sheenRoughnessTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[8u].xy, _552) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _552) + MaterialExt.uvTransformExt[9u].z));
        float2 _574 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].y == 1u));
        float4 _589 = specularTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[10u].xy, _574) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _574) + MaterialExt.uvTransformExt[11u].z));
        float2 _596 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].z == 1u));
        float4 _611 = specularColorTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[12u].xy, _596) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _596) + MaterialExt.uvTransformExt[13u].z));
        float2 _618 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].w == 1u));
        float4 _633 = iridescenceTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[14u].xy, _618) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _618) + MaterialExt.uvTransformExt[15u].z));
        float2 _640 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].x == 1u));
        float4 _655 = iridescenceThicknessTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[16u].xy, _640) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _640) + MaterialExt.uvTransformExt[17u].z));
        float2 _662 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].y == 1u));
        float4 _677 = anisotropyTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[18u].xy, _662) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _662) + MaterialExt.uvTransformExt[19u].z));
        float2 _684 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].z == 1u));
        float4 _699 = retroreflectionTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[28u].xy, _684) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _684) + MaterialExt.uvTransformExt[29u].z));
        float2 _706 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].z == 1u));
        float4 _721 = transmissionTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[20u].xy, _706) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _706) + MaterialExt.uvTransformExt[21u].z));
        float2 _728 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].w == 1u));
        float4 _743 = thicknessTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[22u].xy, _728) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _728) + MaterialExt.uvTransformExt[23u].z));
        float2 _750 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _765 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _750) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _750) + Material.uvTransform[7u].z));
        float _782;
        float3 _783;
        if (Material.materialFlags2.x != 0u)
        {
            _782 = Material.extParams0.y;
            _783 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _782 = 1.5;
            _783 = float3(0.039999999105930328369140625);
        }
        bool _785 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _809;
        float3 _810;
        if (_785)
        {
            float3 _801;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _801 = MaterialExt.sheen.xyz * _545.xyz;
            }
            else
            {
                _801 = MaterialExt.sheen.xyz;
            }
            float _808;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _808 = MaterialExt.sheen.w * _567.w;
            }
            else
            {
                _808 = MaterialExt.sheen.w;
            }
            _809 = _808;
            _810 = _801;
        }
        else
        {
            _809 = 0.0;
            _810 = float3(0.0);
        }
        bool _812 = (MaterialExt.extFlags.x & 1u) != 0u;
        float3 _869;
        float _870;
        float3 _871;
        float _872;
        if (_812)
        {
            float _833;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _833 = MaterialExt.clearcoat.x * _479.x;
            }
            else
            {
                _833 = MaterialExt.clearcoat.x;
            }
            float _840;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _840 = MaterialExt.clearcoat.y * _501.y;
            }
            else
            {
                _840 = MaterialExt.clearcoat.y;
            }
            float3 _867;
            do
            {
                bool _848;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _848 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _848 = false;
                }
                if (_848)
                {
                    float3 _858 = fast::normalize(((_523.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _867 = ((_374 * _858.x) + (_373 * _858.y)) + (_375 * _858.z);
                    break;
                }
                _867 = _375;
                break;
            } while(false);
            _869 = float3(powr((_782 - 1.0) / (_782 + 1.0), 2.0));
            _870 = _833;
            _871 = _867;
            _872 = fast::clamp(_840, 0.0, 1.0);
        }
        else
        {
            _869 = float3(0.0);
            _870 = 0.0;
            _871 = _375;
            _872 = 0.0;
        }
        float3 _904;
        float3 _905;
        float _906;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _885;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _884 = float4(1.0);
                _884.w = _589.w;
                _885 = _884;
            }
            else
            {
                _885 = float4(1.0);
            }
            float4 _891;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _891 = float4(_611.x, _611.y, _611.z, _885.w);
            }
            else
            {
                _891 = _885;
            }
            float _902 = MaterialExt.specular.w * _891.w;
            _904 = precise::min((_783 * MaterialExt.specular.xyz) * _891.xyz, float3(1.0));
            _905 = float3(_902);
            _906 = _902;
        }
        else
        {
            _904 = _783;
            _905 = float3(1.0);
            _906 = 1.0;
        }
        bool _908 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _930;
        float _931;
        if (_908)
        {
            float _921;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _921 = MaterialExt.transmission.x * _721.x;
            }
            else
            {
                _921 = MaterialExt.transmission.x;
            }
            float _929;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _929 = MaterialExt.transmission.y;
            }
            else
            {
                _929 = 0.0;
            }
            _930 = _921;
            _931 = _929;
        }
        else
        {
            _930 = 0.0;
            _931 = 0.0;
        }
        bool _933 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _952;
        float3 _953;
        float _954;
        if (_933)
        {
            float _951;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _951 = MaterialExt.transmission.z * _743.y;
            }
            else
            {
                _951 = MaterialExt.transmission.z;
            }
            _952 = _951;
            _953 = MaterialExt.attenuation.xyz;
            _954 = MaterialExt.transmission.w;
        }
        else
        {
            _952 = 0.0;
            _953 = float3(0.0);
            _954 = 0.0;
        }
        bool _956 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _983;
        float _984;
        float _985;
        if (_956)
        {
            float _973;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _973 = MaterialExt.iridescence.x * _633.x;
            }
            else
            {
                _973 = MaterialExt.iridescence.x;
            }
            float _982;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _982 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _655.y);
            }
            else
            {
                _982 = MaterialExt.iridescence.w;
            }
            _983 = _973;
            _984 = MaterialExt.iridescence.y;
            _985 = _982;
        }
        else
        {
            _983 = 0.0;
            _984 = 1.2999999523162841796875;
            _985 = 0.0;
        }
        bool _987 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _1029;
        float3 _1030;
        float _1031;
        if (_987)
        {
            float2 _1000;
            float _1001;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _1000 = (_677.xy * 2.0) - float2(1.0);
                _1001 = _677.z;
            }
            else
            {
                _1000 = float2(1.0, 0.0);
                _1001 = 1.0;
            }
            float _1004 = cos(MaterialExt.anisotropy.y);
            float _1005 = sin(MaterialExt.anisotropy.y);
            float3 _1015 = fast::normalize(float3((_1004 * _1000.x) - (_1005 * _1000.y), (_1005 * _1000.x) + (_1004 * _1000.y), 0.0));
            float3 _1023 = ((_374 * _1015.x) + (_373 * _1015.y)) + (_425 * _1015.z);
            _1029 = _1023;
            _1030 = cross(_375, _1023);
            _1031 = fast::clamp(MaterialExt.anisotropy.x * _1001, 0.0, 1.0);
        }
        else
        {
            _1029 = _374;
            _1030 = _373;
            _1031 = 0.0;
        }
        float _1047;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _1046;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _1046 = MaterialExt.retroreflection.x * _699.x;
            }
            else
            {
                _1046 = MaterialExt.retroreflection.x;
            }
            _1047 = _1046;
        }
        else
        {
            _1047 = 0.0;
        }
        float _1048 = fast::clamp(fast::clamp(Material.pbrParams.y * _447.y, 0.0, 1.0), 0.0, 1.0);
        float _1050 = _1048 * _1048;
        float _1051 = dot(_425, _342);
        float _1052 = fast::clamp(_1051, 0.0, 1.0);
        float3 _1326;
        float3 _1327;
        float _1328;
        if (_956)
        {
            float _1058;
            float _1064;
            bool _1065;
            float3 _1193;
            do
            {
                _1058 = mix(1.0, _984, smoothstep(0.0, 0.02999999932944774627685546875, _985));
                _1064 = 1.0 - ((1.0 / (_1058 * _1058)) * (1.0 - (_1052 * _1052)));
                _1065 = _1064 < 0.0;
                if (_1065)
                {
                    _1193 = float3(1.0);
                    break;
                }
                float _1068 = sqrt(_1064);
                float _1071 = (_1058 - 1.0) / (_1058 + 1.0);
                float _1072 = _1071 * _1071;
                float _1074 = fast::clamp(1.0 - _1052, 0.0, 1.0);
                float _1075 = _1074 * _1074;
                float _1080 = _1072 + ((1.0 - _1072) * ((_1074 * _1075) * _1075));
                float _1081 = 1.0 - _1080;
                bool _1082 = _1058 < 1.0;
                float _1084 = 0.0;
                float _1085 = 3.1415927410125732421875;
                float3 _1088 = sqrt(fast::clamp(_904, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1091 = (float3(1.0) + _1088) / (float3(1.0) - _1088);
                float3 _1092 = float3(_1058);
                float3 _1095 = (_1091 - _1092) / (_1091 + _1092);
                float3 _1096 = _1095 * _1095;
                float _1098 = fast::clamp(1.0 - _1068, 0.0, 1.0);
                float _1099 = _1098 * _1098;
                float3 _1104 = _1096 + ((float3(1.0) - _1096) * ((_1098 * _1099) * _1099));
                float3 _1108 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1091.x < _1058));
                float3 _1114;
                if (_1091.y < _1058)
                {
                    float3 _1113 = _1108;
                    _1113.y = 3.1415927410125732421875;
                    _1114 = _1113;
                }
                else
                {
                    _1114 = _1108;
                }
                float3 _1120;
                if (_1091.z < _1058)
                {
                    float3 _1119 = _1114;
                    _1119.z = 3.1415927410125732421875;
                    _1120 = _1119;
                }
                else
                {
                    _1120 = _1114;
                }
                float _1123 = ((2.0 * _1058) * _985) * _1068;
                float3 _1125 = float3(_1082 ? 0.0 : 3.1415927410125732421875) + _1120;
                float3 _1127 = fast::clamp(_1104 * _1080, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1128 = sqrt(_1127);
                float3 _1132 = (_1104 * (_1081 * _1081)) / (float3(1.0) - _1127);
                float3 _1137 = (_1132 - float3(_1081)) * _1128;
                float3 _1138 = _1125 * 1.0;
                float _1144 = _1123 * _1123;
                float3 _1148 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1123 * 6.2831850833333646733080968260765e-09)) + _1138)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1144 * (-3.9478415652677374052086090028268e-17)));
                _1148.x = _1148.x + ((1.6440829142538859741762280464172e-08 * cos((_1123 * 0.014073706232011318206787109375) + _1138.x)) * exp(_1144 * (-1.7876617164347408106550574302673e-07)));
                float3 _1166 = _1125 * 2.0;
                float3 _1175 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1123 * 1.2566370166666729346616193652153e-08)) + _1166)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1144 * (-1.5791366261070949620834436011307e-16)));
                _1175.x = _1175.x + ((1.6440829142538859741762280464172e-08 * cos((_1123 * 0.02814741246402263641357421875) + _1166.x)) * exp(_1144 * (-7.1506468657389632426202297210693e-07)));
                _1193 = precise::max(((float3(_1080) + _1132) + (_1137 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1148 * float3(9358914.0))) * 2.0))) + ((_1137 * _1128) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1175 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1323;
            do
            {
                if (_1065)
                {
                    _1323 = float3(1.0);
                    break;
                }
                float _1198 = sqrt(_1064);
                float _1201 = (_1058 - 1.0) / (_1058 + 1.0);
                float _1202 = _1201 * _1201;
                float _1204 = fast::clamp(1.0 - _1052, 0.0, 1.0);
                float _1205 = _1204 * _1204;
                float _1210 = _1202 + ((1.0 - _1202) * ((_1204 * _1205) * _1205));
                float _1211 = 1.0 - _1210;
                bool _1212 = _1058 < 1.0;
                float _1214 = 0.0;
                float _1215 = 3.1415927410125732421875;
                float3 _1218 = sqrt(fast::clamp(_337.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1221 = (float3(1.0) + _1218) / (float3(1.0) - _1218);
                float3 _1222 = float3(_1058);
                float3 _1225 = (_1221 - _1222) / (_1221 + _1222);
                float3 _1226 = _1225 * _1225;
                float _1228 = fast::clamp(1.0 - _1198, 0.0, 1.0);
                float _1229 = _1228 * _1228;
                float3 _1234 = _1226 + ((float3(1.0) - _1226) * ((_1228 * _1229) * _1229));
                float3 _1238 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1221.x < _1058));
                float3 _1244;
                if (_1221.y < _1058)
                {
                    float3 _1243 = _1238;
                    _1243.y = 3.1415927410125732421875;
                    _1244 = _1243;
                }
                else
                {
                    _1244 = _1238;
                }
                float3 _1250;
                if (_1221.z < _1058)
                {
                    float3 _1249 = _1244;
                    _1249.z = 3.1415927410125732421875;
                    _1250 = _1249;
                }
                else
                {
                    _1250 = _1244;
                }
                float _1253 = ((2.0 * _1058) * _985) * _1198;
                float3 _1255 = float3(_1212 ? 0.0 : 3.1415927410125732421875) + _1250;
                float3 _1257 = fast::clamp(_1234 * _1210, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1258 = sqrt(_1257);
                float3 _1262 = (_1234 * (_1211 * _1211)) / (float3(1.0) - _1257);
                float3 _1267 = (_1262 - float3(_1211)) * _1258;
                float3 _1268 = _1255 * 1.0;
                float _1274 = _1253 * _1253;
                float3 _1278 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1253 * 6.2831850833333646733080968260765e-09)) + _1268)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1274 * (-3.9478415652677374052086090028268e-17)));
                _1278.x = _1278.x + ((1.6440829142538859741762280464172e-08 * cos((_1253 * 0.014073706232011318206787109375) + _1268.x)) * exp(_1274 * (-1.7876617164347408106550574302673e-07)));
                float3 _1296 = _1255 * 2.0;
                float3 _1305 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1253 * 1.2566370166666729346616193652153e-08)) + _1296)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1274 * (-1.5791366261070949620834436011307e-16)));
                _1305.x = _1305.x + ((1.6440829142538859741762280464172e-08 * cos((_1253 * 0.02814741246402263641357421875) + _1296.x)) * exp(_1274 * (-7.1506468657389632426202297210693e-07)));
                _1323 = precise::max(((float3(_1210) + _1262) + (_1267 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1278 * float3(9358914.0))) * 2.0))) + ((_1267 * _1258) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1305 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1326 = _1323;
            _1327 = _1193;
            _1328 = (_985 == 0.0) ? 0.0 : _983;
        }
        else
        {
            _1326 = float3(0.0);
            _1327 = float3(0.0);
            _1328 = _983;
        }
        float3 _1339;
        if (_812)
        {
            _1339 = _869 + ((float3(1.0) - _869) * powr(fast::clamp(1.0 - fast::clamp(dot(_871, _342), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1339 = float3(0.0);
        }
        float3x3 _1351 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _1354 = irradianceEnvTexture.sample(envSampler, (_425 * _1351));
        float3 _1359 = (_1354.xyz * Frame.iblParams.y) * _337.xyz;
        float3 _1831;
        if (_908)
        {
            float3 _1799;
            float _1800;
            if (_931 != 0.0)
            {
                float _1370 = ((_782 - 1.0) * 0.02500000037252902984619140625) * _931;
                float _1371 = _782 - _1370;
                float _1372 = _782 + _1370;
                float3 _1373 = -_342;
                float3 _1374 = fast::normalize(_425);
                float3 _1376 = refract(_1373, _1374, 1.0 / _1371);
                float3 _1377 = -_1374;
                float _1378 = dot(_1376, _1376);
                bool _1383;
                if (_1378 > 0.0)
                {
                    _1383 = _1378 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1383 = false;
                }
                float3 _1387;
                if (_1383)
                {
                    _1387 = fast::normalize(_1376);
                }
                else
                {
                    _1387 = _1377;
                }
                float _1430;
                float _1431;
                bool _1438;
                float3 _1403 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1413 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1387 * _952) * _1403), 1.0);
                float2 _1417 = _1413.xy / float2(_1413.w);
                float2 _1424 = float2((_1417.x * 0.5) + 0.5, 0.5 - (_1417.y * 0.5));
                float3 _1491;
                do
                {
                    _1430 = float(Frame.frameFlags.z & 65535u);
                    _1431 = log2(_1430);
                    float _1436 = _1431 * (_1048 * fast::clamp((_1371 * 2.0) - 2.0, 0.0, 1.0));
                    _1438 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_1438)
                    {
                        _1491 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1424, level(_1436)).xyz;
                        break;
                    }
                    float _1447 = exp2(_1436) - 1.0;
                    if (_1447 < 0.5)
                    {
                        _1491 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1424, level(0.0)).xyz;
                        break;
                    }
                    float _1457 = (0.5 * _1447) / _1430;
                    float _1460 = -_1457;
                    _1491 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1424 + float2(_1460)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1424 + float2(_1457, _1460)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1424 + float2(_1460, _1457)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1424 + float2(_1457)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1494 = refract(_1373, _1374, 1.0 / _782);
                float _1495 = dot(_1494, _1494);
                bool _1500;
                if (_1495 > 0.0)
                {
                    _1500 = _1495 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1500 = false;
                }
                float3 _1504;
                if (_1500)
                {
                    _1504 = fast::normalize(_1494);
                }
                else
                {
                    _1504 = _1377;
                }
                float4 _1512 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1504 * _952) * _1403), 1.0);
                float2 _1516 = _1512.xy / float2(_1512.w);
                float2 _1523 = float2((_1516.x * 0.5) + 0.5, 0.5 - (_1516.y * 0.5));
                float3 _1583;
                do
                {
                    float _1530 = _1431 * (_1048 * fast::clamp((_782 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1438)
                    {
                        _1583 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1523, level(_1530)).xyz;
                        break;
                    }
                    float _1539 = exp2(_1530) - 1.0;
                    if (_1539 < 0.5)
                    {
                        _1583 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1523, level(0.0)).xyz;
                        break;
                    }
                    float _1549 = (0.5 * _1539) / _1430;
                    float _1552 = -_1549;
                    _1583 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1523 + float2(_1552)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1523 + float2(_1549, _1552)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1523 + float2(_1552, _1549)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1523 + float2(_1549)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1586 = refract(_1373, _1374, 1.0 / _1372);
                float _1587 = dot(_1586, _1586);
                bool _1592;
                if (_1587 > 0.0)
                {
                    _1592 = _1587 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1592 = false;
                }
                float3 _1596;
                if (_1592)
                {
                    _1596 = fast::normalize(_1586);
                }
                else
                {
                    _1596 = _1377;
                }
                float3 _1598 = (_1596 * _952) * _1403;
                float4 _1605 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1598, 1.0);
                float2 _1609 = _1605.xy / float2(_1605.w);
                float2 _1616 = float2((_1609.x * 0.5) + 0.5, 0.5 - (_1609.y * 0.5));
                float3 _1676;
                do
                {
                    float _1623 = _1431 * (_1048 * fast::clamp((_1372 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1438)
                    {
                        _1676 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1616, level(_1623)).xyz;
                        break;
                    }
                    float _1632 = exp2(_1623) - 1.0;
                    if (_1632 < 0.5)
                    {
                        _1676 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1616, level(0.0)).xyz;
                        break;
                    }
                    float _1642 = (0.5 * _1632) / _1430;
                    float _1645 = -_1642;
                    _1676 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1616 + float2(_1645)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1616 + float2(_1642, _1645)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1616 + float2(_1645, _1642)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1616 + float2(_1642)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1799 = float3(_1491.x, _1583.y, _1676.z);
                _1800 = length(_1598);
            }
            else
            {
                float3 _1680 = fast::normalize(_425);
                float3 _1682 = refract(-_342, _1680, 1.0 / _782);
                float _1684 = dot(_1682, _1682);
                bool _1689;
                if (_1684 > 0.0)
                {
                    _1689 = _1684 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1689 = false;
                }
                float3 _1693;
                if (_1689)
                {
                    _1693 = fast::normalize(_1682);
                }
                else
                {
                    _1693 = -_1680;
                }
                float3 _1711 = (_1693 * _952) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1720 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1711, 1.0);
                float2 _1724 = _1720.xy / float2(_1720.w);
                float2 _1731 = float2((_1724.x * 0.5) + 0.5, 0.5 - (_1724.y * 0.5));
                float3 _1798;
                do
                {
                    float _1737 = float(Frame.frameFlags.z & 65535u);
                    float _1743 = log2(_1737) * (_1048 * fast::clamp((_782 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _1798 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1731, level(_1743)).xyz;
                        break;
                    }
                    float _1754 = exp2(_1743) - 1.0;
                    if (_1754 < 0.5)
                    {
                        _1798 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1731, level(0.0)).xyz;
                        break;
                    }
                    float _1764 = (0.5 * _1754) / _1737;
                    float _1767 = -_1764;
                    _1798 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1731 + float2(_1767)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1731 + float2(_1764, _1767)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1731 + float2(_1767, _1764)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1731 + float2(_1764)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1799 = _1798;
                _1800 = length(_1711);
            }
            float3 _1814;
            do
            {
                if (_954 == 0.0)
                {
                    _1814 = _1799;
                    break;
                }
                if (_1800 == 0.0)
                {
                    _1814 = _1799;
                    break;
                }
                _1814 = powr(_953, float3(precise::min(_1800 / _954, 3.0000000054977557577780399428115e+38))) * _1799;
                break;
            } while(false);
            float4 _1820 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(_1052, _1048), float2(0.0), float2(1.0)), level(0.0));
            _1831 = mix(_1359, ((float3(1.0) - ((_904 * _1820.x) + (float3(1.0) * _1820.y))) * _1814) * _337.xyz, float3(_930));
        }
        else
        {
            _1831 = _1359;
        }
        float2 _1833 = fast::clamp(float2(_1052, _1048), float2(0.0), float2(1.0));
        float4 _1837 = brdfLutTexture.sample(brdfLutSampler, _1833);
        float _1838 = 1.0 - _1048;
        float3 _1839 = float3(_1838);
        float _1842 = 1.0 - _1052;
        float _1843 = powr(_1842, 5.0);
        float _1846 = _1837.x;
        float _1848 = _1837.y;
        float3 _1851 = (((_337.xyz + ((precise::max(_1839, _337.xyz) - _337.xyz) * _1843)) * _1846) + float3(_1848)) * 1.0;
        float _1853 = 1.0 - (_1846 + _1848);
        float3 _1854 = float3(1.0) - _337.xyz;
        float3 _1857 = (_337.xyz + (_1854 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1863 = _1851 + (((_1851 * _1853) * _1857) / (float3(1.0) - (_1857 * _1853)));
        float4 _1867 = brdfLutTexture.sample(brdfLutSampler, _1833);
        float _1872 = _1867.x;
        float _1874 = _1867.y;
        float3 _1877 = (((_904 + ((precise::max(_1839, _904) - _904) * _1843)) * _1872) + float3(_1874)) * _906;
        float _1879 = 1.0 - (_1872 + _1874);
        float3 _1880 = float3(1.0) - _904;
        float3 _1883 = (_904 + (_1880 * float3(0.0476190485060214996337890625))) * _906;
        float3 _1889 = _1877 + (((_1877 * _1879) * _1883) / (float3(1.0) - (_1883 * _1879)));
        float3 _1933;
        if (_987)
        {
            float _1896 = 1.0 - (_1031 * _1838);
            _1933 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_342, fast::normalize(mix(cross(cross(_1030, _342), _1030), _425, float3(((_1896 * _1896) * _1896) * _1896))))) * _1351), level(_1048 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1933 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_342, _425)) * _1351), level(_1048 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _1934 = _1863 * _1933;
        float3 _1935 = mix(_1831, _1933, _1889);
        float3 _1951;
        float3 _1952;
        if (_956)
        {
            float3 _1939 = float3(_1328);
            _1951 = mix(_1935, (_1831 * (1.0 - precise::max(_1327.x, precise::max(_1327.y, _1327.z)))) + (_1327 * _1933), _1939);
            _1952 = mix(_1934, _1933 * _1326, _1939);
        }
        else
        {
            _1951 = _1935;
            _1952 = _1934;
        }
        bool _1953 = _1047 != 0.0;
        float3 _2025;
        float3 _2026;
        if (_1953)
        {
            float3 _1958 = ((_425 * 2.0) * _1051) - _342;
            float3 _2002;
            if (_987)
            {
                float _1965 = 1.0 - (_1031 * _1838);
                _2002 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1958, fast::normalize(mix(cross(cross(_1030, _1958), _1030), _425, float3(((_1965 * _1965) * _1965) * _1965))))) * _1351), level(_1048 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _2002 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1958, _425)) * _1351), level(_1048 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _2003 = _1863 * _2002;
            float3 _2004 = mix(_1831, _2002, _1889);
            float3 _2020;
            float3 _2021;
            if (_956)
            {
                float3 _2008 = float3(_1328);
                _2020 = mix(_2004, (_1831 * (1.0 - precise::max(_1327.x, precise::max(_1327.y, _1327.z)))) + (_1327 * _2002), _2008);
                _2021 = mix(_2003, _2002 * _1326, _2008);
            }
            else
            {
                _2020 = _2004;
                _2021 = _2003;
            }
            float3 _2022 = float3(_1047);
            _2025 = mix(_1952, _2021, _2022);
            _2026 = mix(_1951, _2020, _2022);
        }
        else
        {
            _2025 = _1952;
            _2026 = _1951;
        }
        float3 _2044;
        if (_812)
        {
            _2044 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_342, _871)) * _1351), level(_872 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _2044 = float3(0.0);
        }
        float _2083;
        float3 _2084;
        if (_785)
        {
            float2 _2054 = float2(_1052, _809);
            _2083 = 1.0 - (precise::max(precise::max(_810.x, _810.y), _810.z) * sheenELutTexture.sample(brdfLutSampler, _2054, level(0.0)).x);
            _2084 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_342, _425)) * _1351), level(_809 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _810) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_2054, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _2083 = 1.0;
            _2084 = float3(0.0);
        }
        float3 _2085 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _447.z, 0.0, 1.0), 0.0, 1.0));
        float3 _2089 = _1339 * (_812 ? _870 : 0.0);
        float3 _2096 = mix(_2084 + (mix(_2026, _2025, _2085) * _2083), _2044, _2089) * (1.0 + (Material.pbrParams.w * (_765.x - 1.0)));
        float3 _3030;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _2104 = ((_425 * 2.0) * _1051) - _342;
            uint _2105 = min(Lights.lightInfo.x, 64u);
            float3 _2107;
            _2107 = float3(0.0);
            float3 _2108;
            for (uint _2110 = 0u; _2110 < _2105; _2107 = _2108, _2110++)
            {
                uint _2115 = 4u * _2110;
                uint _2118 = _2115 + 2u;
                uint _2121 = _2115 + 3u;
                float3 _2133;
                if (uint(Lights.lights[_2121].y) != 0u)
                {
                    _2133 = Lights.lights[_2118].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _2133 = -Lights.lights[_2115].xyz;
                }
                float3 _2134 = fast::normalize(_2133);
                float3 _2136 = fast::normalize(_2134 + _342);
                float _2138 = fast::clamp(dot(_425, _2134), 0.0, 1.0);
                float _2139 = dot(_425, _2136);
                float _2140 = fast::clamp(_2139, 0.0, 1.0);
                uint _2141 = _2115 + 1u;
                uint _2147 = uint(Lights.lights[_2121].y);
                bool _2148 = _2147 != 0u;
                float _2168;
                if (_2148)
                {
                    float _2152 = length(_2133);
                    float _2167;
                    do
                    {
                        if (Lights.lights[_2115].w <= 0.0)
                        {
                            _2167 = 1.0 / powr(_2152, 2.0);
                            break;
                        }
                        _2167 = precise::max(precise::min(1.0 - powr(_2152 / Lights.lights[_2115].w, 4.0), 1.0), 0.0) / powr(_2152, 2.0);
                        break;
                    } while(false);
                    _2168 = _2167;
                }
                else
                {
                    _2168 = 1.0;
                }
                bool _2169 = _2147 == 2u;
                float _2192;
                if (_2169)
                {
                    float _2191;
                    do
                    {
                        float _2180 = dot(fast::normalize(Lights.lights[_2115].xyz), fast::normalize(-_2133));
                        if (_2180 > Lights.lights[_2121].x)
                        {
                            if (_2180 < Lights.lights[_2118].w)
                            {
                                float _2189 = (_2180 - Lights.lights[_2121].x) / (Lights.lights[_2118].w - Lights.lights[_2121].x);
                                _2191 = _2189 * _2189;
                                break;
                            }
                            _2191 = 1.0;
                            break;
                        }
                        _2191 = 0.0;
                        break;
                    } while(false);
                    _2192 = _2191;
                }
                else
                {
                    _2192 = 1.0;
                }
                float3 _2197 = Lights.lights[_2141].xyz * ((_2168 * _2192) * Lights.lights[_2141].w);
                float3 _2200 = (_2197 * _2138) * (_337.xyz * float3(0.3183098733425140380859375));
                float3 _2365;
                float3 _2366;
                float3 _2367;
                if (_908)
                {
                    float3 _2206 = fast::normalize(_425);
                    float3 _2208 = refract(-_342, _2206, 1.0 / _782);
                    float _2210 = dot(_2208, _2208);
                    bool _2215;
                    if (_2210 > 0.0)
                    {
                        _2215 = _2210 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _2215 = false;
                    }
                    float3 _2219;
                    if (_2215)
                    {
                        _2219 = fast::normalize(_2208);
                    }
                    else
                    {
                        _2219 = -_2206;
                    }
                    float3 _2237 = (_2219 * _952) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _2238 = _2133 - _2237;
                    float3 _2239 = fast::normalize(_2238);
                    float _2243 = _1050 * fast::clamp((_782 * 2.0) - 2.0, 0.0, 1.0);
                    float3 _2244 = fast::normalize(_342);
                    float3 _2245 = fast::normalize(_2239);
                    float3 _2251 = fast::normalize(_2245 + ((_2206 * 2.0) * dot(-_2245, _2206)));
                    float3 _2253 = fast::normalize(_2251 + _2244);
                    float _2255 = fast::clamp(dot(_2206, _2253), 0.0, 1.0);
                    float _2256 = _2243 * _2243;
                    float _2260 = ((_2255 * _2255) * (_2256 - 1.0)) + 1.0;
                    float _2272 = fast::clamp(dot(_2206, _2251), 0.0, 1.0);
                    float _2274 = fast::clamp(dot(_2206, _2244), 0.0, 1.0);
                    float _2293;
                    do
                    {
                        float _2278 = 1.0 - _2256;
                        float _2288 = (_2272 * sqrt(((_2274 * _2274) * _2278) + _2256)) + (_2274 * sqrt(((_2272 * _2272) * _2278) + _2256));
                        if (_2288 > 0.0)
                        {
                            _2293 = 0.5 / _2288;
                            break;
                        }
                        _2293 = 0.0;
                        break;
                    } while(false);
                    float3 _2298 = _2197 * ((((float3(1.0) - (_904 + (_1880 * powr(fast::clamp(1.0 - fast::clamp(dot(_2244, _2253), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _337.xyz) * (_2256 / ((3.1415927410125732421875 * _2260) * _2260))) * _2293);
                    float3 _2316;
                    if (_933)
                    {
                        float _2301 = length(_2237);
                        float3 _2315;
                        do
                        {
                            if (_954 == 0.0)
                            {
                                _2315 = _2298;
                                break;
                            }
                            if (_2301 == 0.0)
                            {
                                _2315 = _2298;
                                break;
                            }
                            _2315 = powr(_953, float3(precise::min(_2301 / _954, 3.0000000054977557577780399428115e+38))) * _2298;
                            break;
                        } while(false);
                        _2316 = _2315;
                    }
                    else
                    {
                        _2316 = _2298;
                    }
                    float _2338;
                    if (_2148)
                    {
                        float _2322 = length(_2238);
                        float _2337;
                        do
                        {
                            if (Lights.lights[_2115].w <= 0.0)
                            {
                                _2337 = 1.0 / powr(_2322, 2.0);
                                break;
                            }
                            _2337 = precise::max(precise::min(1.0 - powr(_2322 / Lights.lights[_2115].w, 4.0), 1.0), 0.0) / powr(_2322, 2.0);
                            break;
                        } while(false);
                        _2338 = _2337;
                    }
                    else
                    {
                        _2338 = 1.0;
                    }
                    float _2361;
                    if (_2169)
                    {
                        float _2360;
                        do
                        {
                            float _2349 = dot(fast::normalize(Lights.lights[_2115].xyz), fast::normalize(-_2238));
                            if (_2349 > Lights.lights[_2121].x)
                            {
                                if (_2349 < Lights.lights[_2118].w)
                                {
                                    float _2358 = (_2349 - Lights.lights[_2121].x) / (Lights.lights[_2118].w - Lights.lights[_2121].x);
                                    _2360 = _2358 * _2358;
                                    break;
                                }
                                _2360 = 1.0;
                                break;
                            }
                            _2360 = 0.0;
                            break;
                        } while(false);
                        _2361 = _2360;
                    }
                    else
                    {
                        _2361 = 1.0;
                    }
                    _2365 = mix(_2200, _2316, float3(_930));
                    _2366 = Lights.lights[_2141].xyz * ((_2338 * _2361) * Lights.lights[_2141].w);
                    _2367 = _2239;
                }
                else
                {
                    _2365 = _2200;
                    _2366 = _2197;
                    _2367 = _2134;
                }
                float3 _2370 = _904 * _906;
                float3 _2372 = _905 - _2370;
                float _2375 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_342, _2136), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _2382 = Lights.lightInfo.y != 0u;
                float3 _2459;
                if (_2382)
                {
                    float3 _2458;
                    if (_987)
                    {
                        float _2390 = mix(_1050, 1.0, _1031 * _1031);
                        float _2391 = fast::clamp(_1050, 0.001000000047497451305389404296875, 1.0);
                        float _2393 = fast::clamp(dot(_425, _2367), 0.0, 1.0);
                        float _2414 = _2390 * _2391;
                        float3 _2418 = float3(_2391 * dot(_1029, _2136), _2390 * dot(_1030, _2136), _2414 * fast::clamp(_2139, 0.001000000047497451305389404296875, 1.0));
                        float _2420 = _2414 / dot(_2418, _2418);
                        _2458 = (_2366 * _2138) * float3(fast::clamp(0.5 / ((_2393 * length(float3(_2390 * dot(_1029, _342), _2391 * dot(_1030, _342), _1051))) + (_1051 * length(float3(_2390 * dot(_1029, _2367), _2391 * dot(_1030, _2367), _2393)))), 0.0, 1.0) * (((_2414 * _2420) * _2420) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _2430;
                        float _2447;
                        do
                        {
                            _2430 = _1050 * _1050;
                            float _2432 = 1.0 - _2430;
                            float _2442 = (_2138 * sqrt(((_1052 * _1052) * _2432) + _2430)) + (_1052 * sqrt(((_2138 * _2138) * _2432) + _2430));
                            if (_2442 > 0.0)
                            {
                                _2447 = 0.5 / _2442;
                                break;
                            }
                            _2447 = 0.0;
                            break;
                        } while(false);
                        float _2451 = ((_2140 * _2140) * (_2430 - 1.0)) + 1.0;
                        _2458 = (_2366 * _2138) * float3(_2447 * (_2430 / ((3.1415927410125732421875 * _2451) * _2451)));
                    }
                    _2459 = _2458;
                }
                else
                {
                    _2459 = float3(0.0);
                }
                float3 _2460 = (_337.xyz + (_1854 * _2375)) * _2459;
                float3 _2461 = mix(_2365, _2459, _2370 + (_2372 * _2375));
                float3 _2477;
                float3 _2478;
                if (_956)
                {
                    float3 _2465 = float3(_1328);
                    _2477 = mix(_2461, (_2365 * (1.0 - precise::max(_1327.x, precise::max(_1327.y, _1327.z)))) + (_1327 * _2459), _2465);
                    _2478 = mix(_2460, _2459 * _1326, _2465);
                }
                else
                {
                    _2477 = _2461;
                    _2478 = _2460;
                }
                float3 _2596;
                float3 _2597;
                if (_1953)
                {
                    float3 _2482 = fast::normalize(_2134 + _2104);
                    float _2483 = dot(_425, _2104);
                    float _2484 = fast::clamp(_2483, 0.0, 1.0);
                    float _2485 = dot(_425, _2482);
                    float _2486 = fast::clamp(_2485, 0.0, 1.0);
                    float _2492 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_2104, _2482), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _2573;
                    if (_2382)
                    {
                        float3 _2572;
                        if (_987)
                        {
                            float _2504 = mix(_1050, 1.0, _1031 * _1031);
                            float _2505 = fast::clamp(_1050, 0.001000000047497451305389404296875, 1.0);
                            float _2507 = fast::clamp(dot(_425, _2367), 0.0, 1.0);
                            float _2528 = _2504 * _2505;
                            float3 _2532 = float3(_2505 * dot(_1029, _2482), _2504 * dot(_1030, _2482), _2528 * fast::clamp(_2485, 0.001000000047497451305389404296875, 1.0));
                            float _2534 = _2528 / dot(_2532, _2532);
                            _2572 = (_2366 * _2138) * float3(fast::clamp(0.5 / ((_2507 * length(float3(_2504 * dot(_1029, _2104), _2505 * dot(_1030, _2104), _2483))) + (_2483 * length(float3(_2504 * dot(_1029, _2367), _2505 * dot(_1030, _2367), _2507)))), 0.0, 1.0) * (((_2528 * _2534) * _2534) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _2544;
                            float _2561;
                            do
                            {
                                _2544 = _1050 * _1050;
                                float _2546 = 1.0 - _2544;
                                float _2556 = (_2138 * sqrt(((_2484 * _2484) * _2546) + _2544)) + (_2484 * sqrt(((_2138 * _2138) * _2546) + _2544));
                                if (_2556 > 0.0)
                                {
                                    _2561 = 0.5 / _2556;
                                    break;
                                }
                                _2561 = 0.0;
                                break;
                            } while(false);
                            float _2565 = ((_2486 * _2486) * (_2544 - 1.0)) + 1.0;
                            _2572 = (_2366 * _2138) * float3(_2561 * (_2544 / ((3.1415927410125732421875 * _2565) * _2565)));
                        }
                        _2573 = _2572;
                    }
                    else
                    {
                        _2573 = float3(0.0);
                    }
                    float3 _2574 = (_337.xyz + (_1854 * _2492)) * _2573;
                    float3 _2575 = mix(_2365, _2573, _2370 + (_2372 * _2492));
                    float3 _2591;
                    float3 _2592;
                    if (_956)
                    {
                        float3 _2579 = float3(_1328);
                        _2591 = mix(_2575, (_2365 * (1.0 - precise::max(_1327.x, precise::max(_1327.y, _1327.z)))) + (_1327 * _2573), _2579);
                        _2592 = mix(_2574, _2573 * _1326, _2579);
                    }
                    else
                    {
                        _2591 = _2575;
                        _2592 = _2574;
                    }
                    float3 _2593 = float3(_1047);
                    _2596 = mix(_2478, _2592, _2593);
                    _2597 = mix(_2477, _2591, _2593);
                }
                else
                {
                    _2596 = _2478;
                    _2597 = _2477;
                }
                float3 _2638;
                if (_812)
                {
                    float _2609;
                    float _2601 = fast::clamp(dot(_871, _2367), 0.0, 1.0);
                    float _2603 = fast::clamp(dot(_871, _342), 0.0, 1.0);
                    float _2605 = fast::clamp(dot(_871, _2136), 0.0, 1.0);
                    float _2606 = _872 * _872;
                    float _2626;
                    do
                    {
                        _2609 = _2606 * _2606;
                        float _2611 = 1.0 - _2609;
                        float _2621 = (_2601 * sqrt(((_2603 * _2603) * _2611) + _2609)) + (_2603 * sqrt(((_2601 * _2601) * _2611) + _2609));
                        if (_2621 > 0.0)
                        {
                            _2626 = 0.5 / _2621;
                            break;
                        }
                        _2626 = 0.0;
                        break;
                    } while(false);
                    float _2630 = ((_2605 * _2605) * (_2609 - 1.0)) + 1.0;
                    _2638 = _2366 * (float3(_2626 * (_2609 / ((3.1415927410125732421875 * _2630) * _2630))) * _2601);
                }
                else
                {
                    _2638 = float3(0.0);
                }
                float _2777;
                float3 _2778;
                if (_785)
                {
                    float _2641 = precise::max(_809, 9.9999999747524270787835121154785e-07);
                    float _2642 = _2641 * _2641;
                    float _2696;
                    do
                    {
                        if (abs(_1052) < 0.5)
                        {
                            float _2657 = 1.0 - _2642;
                            float _2658 = _2657 * _2657;
                            _2696 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2658) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2658) * powr(_1052, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2658))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2658) * _1052)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2658));
                            break;
                        }
                        float _2672 = 1.0 - _2642;
                        float _2673 = _2672 * _2672;
                        float _2674 = mix(21.5473003387451171875, 25.3244991302490234375, _2673);
                        float _2675 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2673);
                        float _2676 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2673);
                        float _2677 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2673);
                        float _2678 = mix(-4.320539951324462890625, -4.859670162200927734375, _2673);
                        _2696 = exp((2.0 * (((_2674 / (1.0 + (_2675 * powr(0.5, _2676)))) + (_2677 * 0.5)) + _2678)) - (((_2674 / (1.0 + (_2675 * powr(_1842, _2676)))) + (_2677 * _1842)) + _2678));
                        break;
                    } while(false);
                    float _2744;
                    do
                    {
                        if (abs(_2138) < 0.5)
                        {
                            float _2704 = 1.0 - _2642;
                            float _2705 = _2704 * _2704;
                            _2744 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2705) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2705) * powr(_2138, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2705))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2705) * _2138)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2705));
                            break;
                        }
                        float _2719 = 1.0 - _2642;
                        float _2720 = _2719 * _2719;
                        float _2721 = mix(21.5473003387451171875, 25.3244991302490234375, _2720);
                        float _2722 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2720);
                        float _2723 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2720);
                        float _2724 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2720);
                        float _2725 = mix(-4.320539951324462890625, -4.859670162200927734375, _2720);
                        float _2734 = 1.0 - _2138;
                        _2744 = exp((2.0 * (((_2721 / (1.0 + (_2722 * powr(0.5, _2723)))) + (_2724 * 0.5)) + _2725)) - (((_2721 / (1.0 + (_2722 * powr(_2734, _2723)))) + (_2724 * _2734)) + _2725));
                        break;
                    } while(false);
                    float _2759 = precise::max(precise::max(_810.x, _810.y), _810.z);
                    _2777 = precise::min(1.0 - (_2759 * sheenELutTexture.sample(brdfLutSampler, float2(_1052, _809), level(0.0)).x), 1.0 - (_2759 * sheenELutTexture.sample(brdfLutSampler, float2(_2138, _809), level(0.0)).x));
                    _2778 = _2366 * (((_810 * (((2.0 + (1.0 / _2642)) * powr(1.0 - (_2140 * _2140), 0.5 / _2642)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _2696) + _2744) * ((4.0 * _1052) * _2138)), 0.0, 1.0)) * _2138);
                }
                else
                {
                    _2777 = 1.0;
                    _2778 = float3(0.0);
                }
                uint _2786 = uint(precise::max(Lights.lights[_2121].z, 0.0));
                uint _2789 = uint(precise::max(Lights.lights[_2121].w, 1.0));
                bool _2790 = Lights.lights[_2121].z >= 0.0;
                uint _2857;
                bool _2858;
                if (_2147 == 0u)
                {
                    float _2799 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2801;
                    bool _2804;
                    _2801 = _2786;
                    _2804 = false;
                    bool _2805;
                    uint _2802;
                    for (uint _2806 = 0u; _2806 < _2789; _2801 = _2802, _2804 = _2805, _2806++)
                    {
                        bool _2811 = !_2804;
                        bool _2818;
                        if (_2811)
                        {
                            _2818 = _2799 <= Shadows.shadowRects[_2786 + _2806].w;
                        }
                        else
                        {
                            _2818 = false;
                        }
                        if (_2818)
                        {
                            _2802 = _2786 + _2806;
                        }
                        else
                        {
                            _2802 = _2801;
                        }
                        _2805 = _2811 ? _2818 : true;
                    }
                    _2857 = _2801;
                    _2858 = _2790 ? _2804 : false;
                }
                else
                {
                    uint _2856;
                    if (_2147 == 1u)
                    {
                        float3 _2827 = in.in_var_WORLD_POSITION - Lights.lights[_2118].xyz;
                        float3 _2828 = abs(_2827);
                        float _2838 = _2828.x;
                        float _2839 = _2828.y;
                        bool _2845;
                        if (_2838 >= _2839)
                        {
                            _2845 = _2838 >= _2828.z;
                        }
                        else
                        {
                            _2845 = false;
                        }
                        uint _2852;
                        if (_2845)
                        {
                            _2852 = (_2827.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _2852 = (_2839 >= _2828.z) ? ((_2827.y >= 0.0) ? 2u : 3u) : ((_2827.z >= 0.0) ? 4u : 5u);
                        }
                        _2856 = _2786 + min(_2852, (_2789 - 1u));
                    }
                    else
                    {
                        _2856 = _2786;
                    }
                    _2857 = _2856;
                    _2858 = _2790;
                }
                float _3027;
                if (_2858)
                {
                    bool _2866 = Shadows.shadowParams[_2857].y > 0.5;
                    float _2876;
                    if (_2866)
                    {
                        _2876 = Shadows.shadowParams[_2857].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_2118].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _2876 = Shadows.shadowParams[_2857].x;
                    }
                    float4 _2888 = Shadows.shadowMatrices[_2857] * float4(in.in_var_WORLD_POSITION + (_375 * (Lights.shadowInfo.x * _2876)), 1.0);
                    float _2890 = _2888.w;
                    float3 _2894 = _2888.xyz / float3(precise::max(abs(_2890), 9.9999996826552253889678874634872e-21));
                    bool _2900;
                    if (_2890 > 0.0)
                    {
                        _2900 = _2894.z >= 0.0;
                    }
                    else
                    {
                        _2900 = false;
                    }
                    bool _2905;
                    if (_2900)
                    {
                        _2905 = _2894.z <= 1.0;
                    }
                    else
                    {
                        _2905 = false;
                    }
                    bool _2911;
                    if (_2905)
                    {
                        _2911 = abs(_2894.x) <= 1.0;
                    }
                    else
                    {
                        _2911 = false;
                    }
                    bool _2917;
                    if (_2911)
                    {
                        _2917 = abs(_2894.y) <= 1.0;
                    }
                    else
                    {
                        _2917 = false;
                    }
                    float _2919 = fast::clamp(_2894.z, 0.0, 1.0);
                    float _2937;
                    do
                    {
                        if (_2866)
                        {
                            float _2926 = Shadows.shadowParams[_2857].z - Shadows.shadowParams[_2857].w;
                            _2937 = ((Shadows.shadowParams[_2857].z * Shadows.shadowParams[_2857].w) / _2926) / (_2919 + (Shadows.shadowParams[_2857].w / _2926));
                            break;
                        }
                        _2937 = Shadows.shadowParams[_2857].z + (_2919 * (Shadows.shadowParams[_2857].w - Shadows.shadowParams[_2857].z));
                        break;
                    } while(false);
                    float _2941 = _2937 - (Lights.shadowInfo.y * _2876);
                    int2 _2955 = int2(Shadows.shadowRects[_2857].xy);
                    int2 _2959 = (_2955 + int2(Shadows.shadowRects[_2857].zz)) - int2(1);
                    int2 _2962 = clamp(int2(floor(Shadows.shadowRects[_2857].xy + (float2(fast::clamp((_2894.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2894.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2857].z))), _2955, _2959);
                    int _2966 = int(Lights.lightInfo.z != 0u);
                    int _2967 = -_2966;
                    float _2969;
                    float _2972;
                    _2969 = 0.0;
                    _2972 = 0.0;
                    float _2970;
                    float _2973;
                    for (int _2974 = _2967; _2974 <= _2966; _2969 = _2970, _2972 = _2973, _2974++)
                    {
                        _2970 = _2969;
                        _2973 = _2972;
                        float _2980;
                        float _2982;
                        for (int _2983 = _2967; _2983 <= _2966; _2970 = _2980, _2973 = _2982, _2983++)
                        {
                            float4 _3000 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_2962 + int2(_2983, _2974), _2955, _2959)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _3001 = _3000.x;
                            float _3019;
                            do
                            {
                                if (_2866)
                                {
                                    float _3008 = Shadows.shadowParams[_2857].z - Shadows.shadowParams[_2857].w;
                                    _3019 = ((Shadows.shadowParams[_2857].z * Shadows.shadowParams[_2857].w) / _3008) / (_3001 + (Shadows.shadowParams[_2857].w / _3008));
                                    break;
                                }
                                _3019 = Shadows.shadowParams[_2857].z + (_3001 * (Shadows.shadowParams[_2857].w - Shadows.shadowParams[_2857].z));
                                break;
                            } while(false);
                            _2982 = _2973 + float(_3019 >= _2941);
                            _2980 = _2970 + 1.0;
                        }
                    }
                    float _3026;
                    if (_2917)
                    {
                        _3026 = _2972 / _2969;
                    }
                    else
                    {
                        _3026 = 1.0;
                    }
                    _3027 = _3026;
                }
                else
                {
                    _3027 = 1.0;
                }
                _2108 = _2107 + (mix(_2778 + (mix(_2597, _2596, _2085) * _2777), _2638, _2089) * _3027);
            }
            _3030 = _2096 + _2107;
        }
        else
        {
            _3030 = _2096;
        }
        float2 _3037 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _3052 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _3037) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _3037) + Material.uvTransform[9u].z));
        float3 _3060 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _3052.xyz;
        float3 _3069;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _3069 = _3060 + _337.xyz;
        }
        else
        {
            _3069 = (_3060 * (float3(1.0) - _2089)) + _3030;
        }
        float4 _3080;
        if (Material.materialFlags.x == 1u)
        {
            if (_337.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _3079;
            _3079.w = 1.0;
            _3080 = _3079;
        }
        else
        {
            _3080 = _337;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _3167 = float4(_3069, _3080.w);
            break;
        }
        float3 _3097 = _3069 * Frame.iblParams.x;
        float3 _3156;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _3140;
            do
            {
                float _3108 = precise::min(_3097.x, precise::min(_3097.y, _3097.z));
                float _3116;
                if (_3108 < 0.07999999821186065673828125)
                {
                    _3116 = _3108 - ((6.25 * _3108) * _3108);
                }
                else
                {
                    _3116 = 0.039999999105930328369140625;
                }
                float3 _3118 = _3097 - float3(_3116);
                float _3123 = precise::max(_3118.x, precise::max(_3118.y, _3118.z));
                if (_3123 < 0.7599999904632568359375)
                {
                    _3140 = _3118;
                    break;
                }
                float _3129 = 1.0 - (0.0576000027358531951904296875 / (_3123 + (-0.519999980926513671875)));
                _3140 = mix(_3118 * (_3129 / _3123), float3(1.0) * _3129, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_3123 - _3129)) + 1.0))));
                break;
            } while(false);
            _3156 = _3140;
        }
        else
        {
            float3 _3155;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _3144 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _3097;
                _3155 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_3144 * (_3144 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_3144 * ((_3144 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _3155 = _3097;
            }
            _3156 = _3155;
        }
        float3 _3161;
        if (Frame.frameFlags.x != 0u)
        {
            _3161 = powr(_3156, float3(0.454545438289642333984375));
        }
        else
        {
            _3161 = _3156;
        }
        _3167 = float4(_3161, _3080.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _3167;
    return out;
}

