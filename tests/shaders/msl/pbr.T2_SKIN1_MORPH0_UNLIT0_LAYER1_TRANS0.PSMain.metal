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

constant float4 _270 = {};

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
    float4 _2408;
    do
    {
        float2 _293 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _308 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _293) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _293) + Material.uvTransform[1u].z));
        float4 _310 = (Material.baseColorFactor * _308) * in.in_var_COLOR0;
        float4 _317;
        if (Material.materialFlags.x == 0u)
        {
            float4 _316 = _310;
            _316.w = 1.0;
            _317 = _316;
        }
        else
        {
            _317 = _310;
        }
        float3 _321 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _322 = fast::normalize(_321);
        float3 _323 = fast::normalize(in.in_var_TANGENT);
        float3 _324 = fast::normalize(in.in_var_BINORMAL);
        float3 _325 = fast::normalize(in.in_var_NORMAL);
        float3 _326 = dfdx(in.in_var_WORLD_POSITION);
        float3 _327 = dfdy(in.in_var_WORLD_POSITION);
        float3 _328 = cross(_326, _327);
        float3 _346;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _345;
            if (dot(_328, _328) > 1.0000000031710768509710513471353e-30)
            {
                float3 _337 = fast::normalize(_328);
                float3 _344;
                if (dot(_337, _321) < 0.0)
                {
                    _344 = -_337;
                }
                else
                {
                    _344 = _337;
                }
                _345 = _344;
            }
            else
            {
                _345 = _325;
            }
            _346 = _345;
        }
        else
        {
            _346 = _325;
        }
        float3 _353;
        float3 _354;
        float3 _355;
        if (!gl_FrontFacing)
        {
            _353 = -_324;
            _354 = -_323;
            _355 = -_346;
        }
        else
        {
            _353 = _324;
            _354 = _323;
            _355 = _346;
        }
        float2 _362 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _377 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _362) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _362) + Material.uvTransform[5u].z));
        bool _386;
        if (Material.materialFlags.z != 0u)
        {
            _386 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _386 = false;
        }
        float3 _405;
        if (_386)
        {
            float3 _395 = fast::normalize(((_377.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _405 = fast::normalize(((_354 * _395.x) + (_353 * _395.y)) + (_355 * _395.z));
        }
        else
        {
            _405 = _355;
        }
        float2 _412 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _427 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _412) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _412) + Material.uvTransform[3u].z));
        float2 _444 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].x == 1u));
        float4 _459 = clearcoatTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[0u].xy, _444) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _444) + MaterialExt.uvTransformExt[1u].z));
        float2 _466 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].y == 1u));
        float4 _481 = clearcoatRoughnessTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[2u].xy, _466) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _466) + MaterialExt.uvTransformExt[3u].z));
        float2 _488 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].z == 1u));
        float4 _503 = clearcoatNormalTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[4u].xy, _488) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _488) + MaterialExt.uvTransformExt[5u].z));
        float2 _510 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].w == 1u));
        float4 _525 = sheenColorTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[6u].xy, _510) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _510) + MaterialExt.uvTransformExt[7u].z));
        float2 _532 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].x == 1u));
        float4 _547 = sheenRoughnessTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[8u].xy, _532) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _532) + MaterialExt.uvTransformExt[9u].z));
        float2 _554 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].y == 1u));
        float4 _569 = specularTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[10u].xy, _554) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _554) + MaterialExt.uvTransformExt[11u].z));
        float2 _576 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].z == 1u));
        float4 _591 = specularColorTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[12u].xy, _576) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _576) + MaterialExt.uvTransformExt[13u].z));
        float2 _598 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].w == 1u));
        float4 _613 = iridescenceTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[14u].xy, _598) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _598) + MaterialExt.uvTransformExt[15u].z));
        float2 _620 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].x == 1u));
        float4 _635 = iridescenceThicknessTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[16u].xy, _620) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _620) + MaterialExt.uvTransformExt[17u].z));
        float2 _642 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].y == 1u));
        float4 _657 = anisotropyTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[18u].xy, _642) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _642) + MaterialExt.uvTransformExt[19u].z));
        float2 _664 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].z == 1u));
        float4 _679 = retroreflectionTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[28u].xy, _664) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _664) + MaterialExt.uvTransformExt[29u].z));
        float2 _686 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _701 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _686) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _686) + Material.uvTransform[7u].z));
        float _718;
        float3 _719;
        if (Material.materialFlags2.x != 0u)
        {
            _718 = Material.extParams0.y;
            _719 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _718 = 1.5;
            _719 = float3(0.039999999105930328369140625);
        }
        bool _721 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _745;
        float3 _746;
        if (_721)
        {
            float3 _737;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _737 = MaterialExt.sheen.xyz * _525.xyz;
            }
            else
            {
                _737 = MaterialExt.sheen.xyz;
            }
            float _744;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _744 = MaterialExt.sheen.w * _547.w;
            }
            else
            {
                _744 = MaterialExt.sheen.w;
            }
            _745 = _744;
            _746 = _737;
        }
        else
        {
            _745 = 0.0;
            _746 = float3(0.0);
        }
        bool _748 = (MaterialExt.extFlags.x & 1u) != 0u;
        float3 _805;
        float _806;
        float3 _807;
        float _808;
        if (_748)
        {
            float _769;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _769 = MaterialExt.clearcoat.x * _459.x;
            }
            else
            {
                _769 = MaterialExt.clearcoat.x;
            }
            float _776;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _776 = MaterialExt.clearcoat.y * _481.y;
            }
            else
            {
                _776 = MaterialExt.clearcoat.y;
            }
            float3 _803;
            do
            {
                bool _784;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _784 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _784 = false;
                }
                if (_784)
                {
                    float3 _794 = fast::normalize(((_503.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _803 = ((_354 * _794.x) + (_353 * _794.y)) + (_355 * _794.z);
                    break;
                }
                _803 = _355;
                break;
            } while(false);
            _805 = float3(powr((_718 - 1.0) / (_718 + 1.0), 2.0));
            _806 = _769;
            _807 = _803;
            _808 = fast::clamp(_776, 0.0, 1.0);
        }
        else
        {
            _805 = float3(0.0);
            _806 = 0.0;
            _807 = _355;
            _808 = 0.0;
        }
        float3 _840;
        float3 _841;
        float _842;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _821;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _820 = float4(1.0);
                _820.w = _569.w;
                _821 = _820;
            }
            else
            {
                _821 = float4(1.0);
            }
            float4 _827;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _827 = float4(_591.x, _591.y, _591.z, _821.w);
            }
            else
            {
                _827 = _821;
            }
            float _838 = MaterialExt.specular.w * _827.w;
            _840 = precise::min((_719 * MaterialExt.specular.xyz) * _827.xyz, float3(1.0));
            _841 = float3(_838);
            _842 = _838;
        }
        else
        {
            _840 = _719;
            _841 = float3(1.0);
            _842 = 1.0;
        }
        bool _844 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _871;
        float _872;
        float _873;
        if (_844)
        {
            float _861;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _861 = MaterialExt.iridescence.x * _613.x;
            }
            else
            {
                _861 = MaterialExt.iridescence.x;
            }
            float _870;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _870 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _635.y);
            }
            else
            {
                _870 = MaterialExt.iridescence.w;
            }
            _871 = _861;
            _872 = MaterialExt.iridescence.y;
            _873 = _870;
        }
        else
        {
            _871 = 0.0;
            _872 = 1.2999999523162841796875;
            _873 = 0.0;
        }
        bool _875 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _917;
        float3 _918;
        float _919;
        if (_875)
        {
            float2 _888;
            float _889;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _888 = (_657.xy * 2.0) - float2(1.0);
                _889 = _657.z;
            }
            else
            {
                _888 = float2(1.0, 0.0);
                _889 = 1.0;
            }
            float _892 = cos(MaterialExt.anisotropy.y);
            float _893 = sin(MaterialExt.anisotropy.y);
            float3 _903 = fast::normalize(float3((_892 * _888.x) - (_893 * _888.y), (_893 * _888.x) + (_892 * _888.y), 0.0));
            float3 _911 = ((_354 * _903.x) + (_353 * _903.y)) + (_405 * _903.z);
            _917 = _911;
            _918 = cross(_355, _911);
            _919 = fast::clamp(MaterialExt.anisotropy.x * _889, 0.0, 1.0);
        }
        else
        {
            _917 = _354;
            _918 = _353;
            _919 = 0.0;
        }
        float _935;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _934;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _934 = MaterialExt.retroreflection.x * _679.x;
            }
            else
            {
                _934 = MaterialExt.retroreflection.x;
            }
            _935 = _934;
        }
        else
        {
            _935 = 0.0;
        }
        float _936 = fast::clamp(fast::clamp(Material.pbrParams.y * _427.y, 0.0, 1.0), 0.0, 1.0);
        float _938 = _936 * _936;
        float _939 = dot(_405, _322);
        float _940 = fast::clamp(_939, 0.0, 1.0);
        float3 _1214;
        float3 _1215;
        float _1216;
        if (_844)
        {
            float _946;
            float _952;
            bool _953;
            float3 _1081;
            do
            {
                _946 = mix(1.0, _872, smoothstep(0.0, 0.02999999932944774627685546875, _873));
                _952 = 1.0 - ((1.0 / (_946 * _946)) * (1.0 - (_940 * _940)));
                _953 = _952 < 0.0;
                if (_953)
                {
                    _1081 = float3(1.0);
                    break;
                }
                float _956 = sqrt(_952);
                float _959 = (_946 - 1.0) / (_946 + 1.0);
                float _960 = _959 * _959;
                float _962 = fast::clamp(1.0 - _940, 0.0, 1.0);
                float _963 = _962 * _962;
                float _968 = _960 + ((1.0 - _960) * ((_962 * _963) * _963));
                float _969 = 1.0 - _968;
                bool _970 = _946 < 1.0;
                float _972 = 0.0;
                float _973 = 3.1415927410125732421875;
                float3 _976 = sqrt(fast::clamp(_840, float3(0.0), float3(0.99989998340606689453125)));
                float3 _979 = (float3(1.0) + _976) / (float3(1.0) - _976);
                float3 _980 = float3(_946);
                float3 _983 = (_979 - _980) / (_979 + _980);
                float3 _984 = _983 * _983;
                float _986 = fast::clamp(1.0 - _956, 0.0, 1.0);
                float _987 = _986 * _986;
                float3 _992 = _984 + ((float3(1.0) - _984) * ((_986 * _987) * _987));
                float3 _996 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_979.x < _946));
                float3 _1002;
                if (_979.y < _946)
                {
                    float3 _1001 = _996;
                    _1001.y = 3.1415927410125732421875;
                    _1002 = _1001;
                }
                else
                {
                    _1002 = _996;
                }
                float3 _1008;
                if (_979.z < _946)
                {
                    float3 _1007 = _1002;
                    _1007.z = 3.1415927410125732421875;
                    _1008 = _1007;
                }
                else
                {
                    _1008 = _1002;
                }
                float _1011 = ((2.0 * _946) * _873) * _956;
                float3 _1013 = float3(_970 ? 0.0 : 3.1415927410125732421875) + _1008;
                float3 _1015 = fast::clamp(_992 * _968, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1016 = sqrt(_1015);
                float3 _1020 = (_992 * (_969 * _969)) / (float3(1.0) - _1015);
                float3 _1025 = (_1020 - float3(_969)) * _1016;
                float3 _1026 = _1013 * 1.0;
                float _1032 = _1011 * _1011;
                float3 _1036 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1011 * 6.2831850833333646733080968260765e-09)) + _1026)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1032 * (-3.9478415652677374052086090028268e-17)));
                _1036.x = _1036.x + ((1.6440829142538859741762280464172e-08 * cos((_1011 * 0.014073706232011318206787109375) + _1026.x)) * exp(_1032 * (-1.7876617164347408106550574302673e-07)));
                float3 _1054 = _1013 * 2.0;
                float3 _1063 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1011 * 1.2566370166666729346616193652153e-08)) + _1054)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1032 * (-1.5791366261070949620834436011307e-16)));
                _1063.x = _1063.x + ((1.6440829142538859741762280464172e-08 * cos((_1011 * 0.02814741246402263641357421875) + _1054.x)) * exp(_1032 * (-7.1506468657389632426202297210693e-07)));
                _1081 = precise::max(((float3(_968) + _1020) + (_1025 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1036 * float3(9358914.0))) * 2.0))) + ((_1025 * _1016) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1063 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1211;
            do
            {
                if (_953)
                {
                    _1211 = float3(1.0);
                    break;
                }
                float _1086 = sqrt(_952);
                float _1089 = (_946 - 1.0) / (_946 + 1.0);
                float _1090 = _1089 * _1089;
                float _1092 = fast::clamp(1.0 - _940, 0.0, 1.0);
                float _1093 = _1092 * _1092;
                float _1098 = _1090 + ((1.0 - _1090) * ((_1092 * _1093) * _1093));
                float _1099 = 1.0 - _1098;
                bool _1100 = _946 < 1.0;
                float _1102 = 0.0;
                float _1103 = 3.1415927410125732421875;
                float3 _1106 = sqrt(fast::clamp(_317.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1109 = (float3(1.0) + _1106) / (float3(1.0) - _1106);
                float3 _1110 = float3(_946);
                float3 _1113 = (_1109 - _1110) / (_1109 + _1110);
                float3 _1114 = _1113 * _1113;
                float _1116 = fast::clamp(1.0 - _1086, 0.0, 1.0);
                float _1117 = _1116 * _1116;
                float3 _1122 = _1114 + ((float3(1.0) - _1114) * ((_1116 * _1117) * _1117));
                float3 _1126 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1109.x < _946));
                float3 _1132;
                if (_1109.y < _946)
                {
                    float3 _1131 = _1126;
                    _1131.y = 3.1415927410125732421875;
                    _1132 = _1131;
                }
                else
                {
                    _1132 = _1126;
                }
                float3 _1138;
                if (_1109.z < _946)
                {
                    float3 _1137 = _1132;
                    _1137.z = 3.1415927410125732421875;
                    _1138 = _1137;
                }
                else
                {
                    _1138 = _1132;
                }
                float _1141 = ((2.0 * _946) * _873) * _1086;
                float3 _1143 = float3(_1100 ? 0.0 : 3.1415927410125732421875) + _1138;
                float3 _1145 = fast::clamp(_1122 * _1098, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1146 = sqrt(_1145);
                float3 _1150 = (_1122 * (_1099 * _1099)) / (float3(1.0) - _1145);
                float3 _1155 = (_1150 - float3(_1099)) * _1146;
                float3 _1156 = _1143 * 1.0;
                float _1162 = _1141 * _1141;
                float3 _1166 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1141 * 6.2831850833333646733080968260765e-09)) + _1156)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1162 * (-3.9478415652677374052086090028268e-17)));
                _1166.x = _1166.x + ((1.6440829142538859741762280464172e-08 * cos((_1141 * 0.014073706232011318206787109375) + _1156.x)) * exp(_1162 * (-1.7876617164347408106550574302673e-07)));
                float3 _1184 = _1143 * 2.0;
                float3 _1193 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1141 * 1.2566370166666729346616193652153e-08)) + _1184)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1162 * (-1.5791366261070949620834436011307e-16)));
                _1193.x = _1193.x + ((1.6440829142538859741762280464172e-08 * cos((_1141 * 0.02814741246402263641357421875) + _1184.x)) * exp(_1162 * (-7.1506468657389632426202297210693e-07)));
                _1211 = precise::max(((float3(_1098) + _1150) + (_1155 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1166 * float3(9358914.0))) * 2.0))) + ((_1155 * _1146) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1193 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1214 = _1211;
            _1215 = _1081;
            _1216 = (_873 == 0.0) ? 0.0 : _871;
        }
        else
        {
            _1214 = float3(0.0);
            _1215 = float3(0.0);
            _1216 = _871;
        }
        float3 _1227;
        if (_748)
        {
            _1227 = _805 + ((float3(1.0) - _805) * powr(fast::clamp(1.0 - fast::clamp(dot(_807, _322), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1227 = float3(0.0);
        }
        float3x3 _1239 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _1242 = irradianceEnvTexture.sample(envSampler, (_405 * _1239));
        float3 _1247 = (_1242.xyz * Frame.iblParams.y) * _317.xyz;
        float2 _1249 = fast::clamp(float2(_940, _936), float2(0.0), float2(1.0));
        float4 _1253 = brdfLutTexture.sample(brdfLutSampler, _1249);
        float _1254 = 1.0 - _936;
        float3 _1255 = float3(_1254);
        float _1258 = 1.0 - _940;
        float _1259 = powr(_1258, 5.0);
        float _1262 = _1253.x;
        float _1264 = _1253.y;
        float3 _1267 = (((_317.xyz + ((precise::max(_1255, _317.xyz) - _317.xyz) * _1259)) * _1262) + float3(_1264)) * 1.0;
        float _1269 = 1.0 - (_1262 + _1264);
        float3 _1270 = float3(1.0) - _317.xyz;
        float3 _1273 = (_317.xyz + (_1270 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1279 = _1267 + (((_1267 * _1269) * _1273) / (float3(1.0) - (_1273 * _1269)));
        float4 _1283 = brdfLutTexture.sample(brdfLutSampler, _1249);
        float _1288 = _1283.x;
        float _1290 = _1283.y;
        float3 _1293 = (((_840 + ((precise::max(_1255, _840) - _840) * _1259)) * _1288) + float3(_1290)) * _842;
        float _1295 = 1.0 - (_1288 + _1290);
        float3 _1299 = (_840 + ((float3(1.0) - _840) * float3(0.0476190485060214996337890625))) * _842;
        float3 _1305 = _1293 + (((_1293 * _1295) * _1299) / (float3(1.0) - (_1299 * _1295)));
        float3 _1349;
        if (_875)
        {
            float _1312 = 1.0 - (_919 * _1254);
            _1349 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_322, fast::normalize(mix(cross(cross(_918, _322), _918), _405, float3(((_1312 * _1312) * _1312) * _1312))))) * _1239), level(_936 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1349 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_322, _405)) * _1239), level(_936 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _1350 = _1279 * _1349;
        float3 _1351 = mix(_1247, _1349, _1305);
        float3 _1367;
        float3 _1368;
        if (_844)
        {
            float3 _1355 = float3(_1216);
            _1367 = mix(_1351, (_1247 * (1.0 - precise::max(_1215.x, precise::max(_1215.y, _1215.z)))) + (_1215 * _1349), _1355);
            _1368 = mix(_1350, _1349 * _1214, _1355);
        }
        else
        {
            _1367 = _1351;
            _1368 = _1350;
        }
        bool _1369 = _935 != 0.0;
        float3 _1441;
        float3 _1442;
        if (_1369)
        {
            float3 _1374 = ((_405 * 2.0) * _939) - _322;
            float3 _1418;
            if (_875)
            {
                float _1381 = 1.0 - (_919 * _1254);
                _1418 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1374, fast::normalize(mix(cross(cross(_918, _1374), _918), _405, float3(((_1381 * _1381) * _1381) * _1381))))) * _1239), level(_936 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _1418 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1374, _405)) * _1239), level(_936 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _1419 = _1279 * _1418;
            float3 _1420 = mix(_1247, _1418, _1305);
            float3 _1436;
            float3 _1437;
            if (_844)
            {
                float3 _1424 = float3(_1216);
                _1436 = mix(_1420, (_1247 * (1.0 - precise::max(_1215.x, precise::max(_1215.y, _1215.z)))) + (_1215 * _1418), _1424);
                _1437 = mix(_1419, _1418 * _1214, _1424);
            }
            else
            {
                _1436 = _1420;
                _1437 = _1419;
            }
            float3 _1438 = float3(_935);
            _1441 = mix(_1368, _1437, _1438);
            _1442 = mix(_1367, _1436, _1438);
        }
        else
        {
            _1441 = _1368;
            _1442 = _1367;
        }
        float3 _1460;
        if (_748)
        {
            _1460 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_322, _807)) * _1239), level(_808 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1460 = float3(0.0);
        }
        float _1499;
        float3 _1500;
        if (_721)
        {
            float2 _1470 = float2(_940, _745);
            _1499 = 1.0 - (precise::max(precise::max(_746.x, _746.y), _746.z) * sheenELutTexture.sample(brdfLutSampler, _1470, level(0.0)).x);
            _1500 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_322, _405)) * _1239), level(_745 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _746) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_1470, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _1499 = 1.0;
            _1500 = float3(0.0);
        }
        float3 _1501 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _427.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1505 = _1227 * (_748 ? _806 : 0.0);
        float3 _1512 = mix(_1500 + (mix(_1442, _1441, _1501) * _1499), _1460, _1505) * (1.0 + (Material.pbrParams.w * (_701.x - 1.0)));
        float3 _2271;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _1520 = ((_405 * 2.0) * _939) - _322;
            uint _1521 = min(Lights.lightInfo.x, 64u);
            float3 _1523;
            _1523 = float3(0.0);
            float3 _1524;
            for (uint _1526 = 0u; _1526 < _1521; _1523 = _1524, _1526++)
            {
                uint _1531 = 4u * _1526;
                uint _1534 = _1531 + 2u;
                uint _1537 = _1531 + 3u;
                float3 _1549;
                if (uint(Lights.lights[_1537].y) != 0u)
                {
                    _1549 = Lights.lights[_1534].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1549 = -Lights.lights[_1531].xyz;
                }
                float3 _1550 = fast::normalize(_1549);
                float3 _1552 = fast::normalize(_1550 + _322);
                float _1554 = fast::clamp(dot(_405, _1550), 0.0, 1.0);
                float _1555 = dot(_405, _1552);
                float _1556 = fast::clamp(_1555, 0.0, 1.0);
                uint _1557 = _1531 + 1u;
                uint _1563 = uint(Lights.lights[_1537].y);
                float _1584;
                if (_1563 != 0u)
                {
                    float _1568 = length(_1549);
                    float _1583;
                    do
                    {
                        if (Lights.lights[_1531].w <= 0.0)
                        {
                            _1583 = 1.0 / powr(_1568, 2.0);
                            break;
                        }
                        _1583 = precise::max(precise::min(1.0 - powr(_1568 / Lights.lights[_1531].w, 4.0), 1.0), 0.0) / powr(_1568, 2.0);
                        break;
                    } while(false);
                    _1584 = _1583;
                }
                else
                {
                    _1584 = 1.0;
                }
                float _1608;
                if (_1563 == 2u)
                {
                    float _1607;
                    do
                    {
                        float _1596 = dot(fast::normalize(Lights.lights[_1531].xyz), fast::normalize(-_1549));
                        if (_1596 > Lights.lights[_1537].x)
                        {
                            if (_1596 < Lights.lights[_1534].w)
                            {
                                float _1605 = (_1596 - Lights.lights[_1537].x) / (Lights.lights[_1534].w - Lights.lights[_1537].x);
                                _1607 = _1605 * _1605;
                                break;
                            }
                            _1607 = 1.0;
                            break;
                        }
                        _1607 = 0.0;
                        break;
                    } while(false);
                    _1608 = _1607;
                }
                else
                {
                    _1608 = 1.0;
                }
                float3 _1613 = Lights.lights[_1557].xyz * ((_1584 * _1608) * Lights.lights[_1557].w);
                float3 _1614 = _1613 * _1554;
                float3 _1616 = _1614 * (_317.xyz * float3(0.3183098733425140380859375));
                float3 _1619 = _840 * _842;
                float3 _1621 = _841 - _1619;
                float _1624 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_322, _1552), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _1631 = Lights.lightInfo.y != 0u;
                float3 _1704;
                if (_1631)
                {
                    float3 _1703;
                    if (_875)
                    {
                        float _1638 = mix(_938, 1.0, _919 * _919);
                        float _1639 = fast::clamp(_938, 0.001000000047497451305389404296875, 1.0);
                        float _1660 = _1638 * _1639;
                        float3 _1664 = float3(_1639 * dot(_917, _1552), _1638 * dot(_918, _1552), _1660 * fast::clamp(_1555, 0.001000000047497451305389404296875, 1.0));
                        float _1666 = _1660 / dot(_1664, _1664);
                        _1703 = _1614 * float3(fast::clamp(0.5 / ((_1554 * length(float3(_1638 * dot(_917, _322), _1639 * dot(_918, _322), _939))) + (_939 * length(float3(_1638 * dot(_917, _1550), _1639 * dot(_918, _1550), _1554)))), 0.0, 1.0) * (((_1660 * _1666) * _1666) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _1675;
                        float _1692;
                        do
                        {
                            _1675 = _938 * _938;
                            float _1677 = 1.0 - _1675;
                            float _1687 = (_1554 * sqrt(((_940 * _940) * _1677) + _1675)) + (_940 * sqrt(((_1554 * _1554) * _1677) + _1675));
                            if (_1687 > 0.0)
                            {
                                _1692 = 0.5 / _1687;
                                break;
                            }
                            _1692 = 0.0;
                            break;
                        } while(false);
                        float _1696 = ((_1556 * _1556) * (_1675 - 1.0)) + 1.0;
                        _1703 = _1614 * float3(_1692 * (_1675 / ((3.1415927410125732421875 * _1696) * _1696)));
                    }
                    _1704 = _1703;
                }
                else
                {
                    _1704 = float3(0.0);
                }
                float3 _1705 = (_317.xyz + (_1270 * _1624)) * _1704;
                float3 _1706 = mix(_1616, _1704, _1619 + (_1621 * _1624));
                float3 _1722;
                float3 _1723;
                if (_844)
                {
                    float3 _1710 = float3(_1216);
                    _1722 = mix(_1706, (_1616 * (1.0 - precise::max(_1215.x, precise::max(_1215.y, _1215.z)))) + (_1215 * _1704), _1710);
                    _1723 = mix(_1705, _1704 * _1214, _1710);
                }
                else
                {
                    _1722 = _1706;
                    _1723 = _1705;
                }
                float3 _1837;
                float3 _1838;
                if (_1369)
                {
                    float3 _1727 = fast::normalize(_1550 + _1520);
                    float _1728 = dot(_405, _1520);
                    float _1729 = fast::clamp(_1728, 0.0, 1.0);
                    float _1730 = dot(_405, _1727);
                    float _1731 = fast::clamp(_1730, 0.0, 1.0);
                    float _1737 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_1520, _1727), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _1814;
                    if (_1631)
                    {
                        float3 _1813;
                        if (_875)
                        {
                            float _1748 = mix(_938, 1.0, _919 * _919);
                            float _1749 = fast::clamp(_938, 0.001000000047497451305389404296875, 1.0);
                            float _1770 = _1748 * _1749;
                            float3 _1774 = float3(_1749 * dot(_917, _1727), _1748 * dot(_918, _1727), _1770 * fast::clamp(_1730, 0.001000000047497451305389404296875, 1.0));
                            float _1776 = _1770 / dot(_1774, _1774);
                            _1813 = _1614 * float3(fast::clamp(0.5 / ((_1554 * length(float3(_1748 * dot(_917, _1520), _1749 * dot(_918, _1520), _1728))) + (_1728 * length(float3(_1748 * dot(_917, _1550), _1749 * dot(_918, _1550), _1554)))), 0.0, 1.0) * (((_1770 * _1776) * _1776) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _1785;
                            float _1802;
                            do
                            {
                                _1785 = _938 * _938;
                                float _1787 = 1.0 - _1785;
                                float _1797 = (_1554 * sqrt(((_1729 * _1729) * _1787) + _1785)) + (_1729 * sqrt(((_1554 * _1554) * _1787) + _1785));
                                if (_1797 > 0.0)
                                {
                                    _1802 = 0.5 / _1797;
                                    break;
                                }
                                _1802 = 0.0;
                                break;
                            } while(false);
                            float _1806 = ((_1731 * _1731) * (_1785 - 1.0)) + 1.0;
                            _1813 = _1614 * float3(_1802 * (_1785 / ((3.1415927410125732421875 * _1806) * _1806)));
                        }
                        _1814 = _1813;
                    }
                    else
                    {
                        _1814 = float3(0.0);
                    }
                    float3 _1815 = (_317.xyz + (_1270 * _1737)) * _1814;
                    float3 _1816 = mix(_1616, _1814, _1619 + (_1621 * _1737));
                    float3 _1832;
                    float3 _1833;
                    if (_844)
                    {
                        float3 _1820 = float3(_1216);
                        _1832 = mix(_1816, (_1616 * (1.0 - precise::max(_1215.x, precise::max(_1215.y, _1215.z)))) + (_1215 * _1814), _1820);
                        _1833 = mix(_1815, _1814 * _1214, _1820);
                    }
                    else
                    {
                        _1832 = _1816;
                        _1833 = _1815;
                    }
                    float3 _1834 = float3(_935);
                    _1837 = mix(_1723, _1833, _1834);
                    _1838 = mix(_1722, _1832, _1834);
                }
                else
                {
                    _1837 = _1723;
                    _1838 = _1722;
                }
                float3 _1879;
                if (_748)
                {
                    float _1850;
                    float _1842 = fast::clamp(dot(_807, _1550), 0.0, 1.0);
                    float _1844 = fast::clamp(dot(_807, _322), 0.0, 1.0);
                    float _1846 = fast::clamp(dot(_807, _1552), 0.0, 1.0);
                    float _1847 = _808 * _808;
                    float _1867;
                    do
                    {
                        _1850 = _1847 * _1847;
                        float _1852 = 1.0 - _1850;
                        float _1862 = (_1842 * sqrt(((_1844 * _1844) * _1852) + _1850)) + (_1844 * sqrt(((_1842 * _1842) * _1852) + _1850));
                        if (_1862 > 0.0)
                        {
                            _1867 = 0.5 / _1862;
                            break;
                        }
                        _1867 = 0.0;
                        break;
                    } while(false);
                    float _1871 = ((_1846 * _1846) * (_1850 - 1.0)) + 1.0;
                    _1879 = _1613 * (float3(_1867 * (_1850 / ((3.1415927410125732421875 * _1871) * _1871))) * _1842);
                }
                else
                {
                    _1879 = float3(0.0);
                }
                float _2018;
                float3 _2019;
                if (_721)
                {
                    float _1882 = precise::max(_745, 9.9999999747524270787835121154785e-07);
                    float _1883 = _1882 * _1882;
                    float _1937;
                    do
                    {
                        if (abs(_940) < 0.5)
                        {
                            float _1898 = 1.0 - _1883;
                            float _1899 = _1898 * _1898;
                            _1937 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _1899) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _1899) * powr(_940, mix(0.1982299983501434326171875, 0.1680099964141845703125, _1899))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _1899) * _940)) + mix(-4.320539951324462890625, -4.859670162200927734375, _1899));
                            break;
                        }
                        float _1913 = 1.0 - _1883;
                        float _1914 = _1913 * _1913;
                        float _1915 = mix(21.5473003387451171875, 25.3244991302490234375, _1914);
                        float _1916 = mix(3.8298699855804443359375, 3.3243501186370849609375, _1914);
                        float _1917 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _1914);
                        float _1918 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _1914);
                        float _1919 = mix(-4.320539951324462890625, -4.859670162200927734375, _1914);
                        _1937 = exp((2.0 * (((_1915 / (1.0 + (_1916 * powr(0.5, _1917)))) + (_1918 * 0.5)) + _1919)) - (((_1915 / (1.0 + (_1916 * powr(_1258, _1917)))) + (_1918 * _1258)) + _1919));
                        break;
                    } while(false);
                    float _1985;
                    do
                    {
                        if (abs(_1554) < 0.5)
                        {
                            float _1945 = 1.0 - _1883;
                            float _1946 = _1945 * _1945;
                            _1985 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _1946) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _1946) * powr(_1554, mix(0.1982299983501434326171875, 0.1680099964141845703125, _1946))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _1946) * _1554)) + mix(-4.320539951324462890625, -4.859670162200927734375, _1946));
                            break;
                        }
                        float _1960 = 1.0 - _1883;
                        float _1961 = _1960 * _1960;
                        float _1962 = mix(21.5473003387451171875, 25.3244991302490234375, _1961);
                        float _1963 = mix(3.8298699855804443359375, 3.3243501186370849609375, _1961);
                        float _1964 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _1961);
                        float _1965 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _1961);
                        float _1966 = mix(-4.320539951324462890625, -4.859670162200927734375, _1961);
                        float _1975 = 1.0 - _1554;
                        _1985 = exp((2.0 * (((_1962 / (1.0 + (_1963 * powr(0.5, _1964)))) + (_1965 * 0.5)) + _1966)) - (((_1962 / (1.0 + (_1963 * powr(_1975, _1964)))) + (_1965 * _1975)) + _1966));
                        break;
                    } while(false);
                    float _2000 = precise::max(precise::max(_746.x, _746.y), _746.z);
                    _2018 = precise::min(1.0 - (_2000 * sheenELutTexture.sample(brdfLutSampler, float2(_940, _745), level(0.0)).x), 1.0 - (_2000 * sheenELutTexture.sample(brdfLutSampler, float2(_1554, _745), level(0.0)).x));
                    _2019 = _1613 * (((_746 * (((2.0 + (1.0 / _1883)) * powr(1.0 - (_1556 * _1556), 0.5 / _1883)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _1937) + _1985) * ((4.0 * _940) * _1554)), 0.0, 1.0)) * _1554);
                }
                else
                {
                    _2018 = 1.0;
                    _2019 = float3(0.0);
                }
                uint _2027 = uint(precise::max(Lights.lights[_1537].z, 0.0));
                uint _2030 = uint(precise::max(Lights.lights[_1537].w, 1.0));
                bool _2031 = Lights.lights[_1537].z >= 0.0;
                uint _2098;
                bool _2099;
                if (_1563 == 0u)
                {
                    float _2040 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2042;
                    bool _2045;
                    _2042 = _2027;
                    _2045 = false;
                    bool _2046;
                    uint _2043;
                    for (uint _2047 = 0u; _2047 < _2030; _2042 = _2043, _2045 = _2046, _2047++)
                    {
                        bool _2052 = !_2045;
                        bool _2059;
                        if (_2052)
                        {
                            _2059 = _2040 <= Shadows.shadowRects[_2027 + _2047].w;
                        }
                        else
                        {
                            _2059 = false;
                        }
                        if (_2059)
                        {
                            _2043 = _2027 + _2047;
                        }
                        else
                        {
                            _2043 = _2042;
                        }
                        _2046 = _2052 ? _2059 : true;
                    }
                    _2098 = _2042;
                    _2099 = _2031 ? _2045 : false;
                }
                else
                {
                    uint _2097;
                    if (_1563 == 1u)
                    {
                        float3 _2068 = in.in_var_WORLD_POSITION - Lights.lights[_1534].xyz;
                        float3 _2069 = abs(_2068);
                        float _2079 = _2069.x;
                        float _2080 = _2069.y;
                        bool _2086;
                        if (_2079 >= _2080)
                        {
                            _2086 = _2079 >= _2069.z;
                        }
                        else
                        {
                            _2086 = false;
                        }
                        uint _2093;
                        if (_2086)
                        {
                            _2093 = (_2068.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _2093 = (_2080 >= _2069.z) ? ((_2068.y >= 0.0) ? 2u : 3u) : ((_2068.z >= 0.0) ? 4u : 5u);
                        }
                        _2097 = _2027 + min(_2093, (_2030 - 1u));
                    }
                    else
                    {
                        _2097 = _2027;
                    }
                    _2098 = _2097;
                    _2099 = _2031;
                }
                float _2268;
                if (_2099)
                {
                    bool _2107 = Shadows.shadowParams[_2098].y > 0.5;
                    float _2117;
                    if (_2107)
                    {
                        _2117 = Shadows.shadowParams[_2098].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1534].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _2117 = Shadows.shadowParams[_2098].x;
                    }
                    float4 _2129 = Shadows.shadowMatrices[_2098] * float4(in.in_var_WORLD_POSITION + (_355 * (Lights.shadowInfo.x * _2117)), 1.0);
                    float _2131 = _2129.w;
                    float3 _2135 = _2129.xyz / float3(precise::max(abs(_2131), 9.9999996826552253889678874634872e-21));
                    bool _2141;
                    if (_2131 > 0.0)
                    {
                        _2141 = _2135.z >= 0.0;
                    }
                    else
                    {
                        _2141 = false;
                    }
                    bool _2146;
                    if (_2141)
                    {
                        _2146 = _2135.z <= 1.0;
                    }
                    else
                    {
                        _2146 = false;
                    }
                    bool _2152;
                    if (_2146)
                    {
                        _2152 = abs(_2135.x) <= 1.0;
                    }
                    else
                    {
                        _2152 = false;
                    }
                    bool _2158;
                    if (_2152)
                    {
                        _2158 = abs(_2135.y) <= 1.0;
                    }
                    else
                    {
                        _2158 = false;
                    }
                    float _2160 = fast::clamp(_2135.z, 0.0, 1.0);
                    float _2178;
                    do
                    {
                        if (_2107)
                        {
                            float _2167 = Shadows.shadowParams[_2098].z - Shadows.shadowParams[_2098].w;
                            _2178 = ((Shadows.shadowParams[_2098].z * Shadows.shadowParams[_2098].w) / _2167) / (_2160 + (Shadows.shadowParams[_2098].w / _2167));
                            break;
                        }
                        _2178 = Shadows.shadowParams[_2098].z + (_2160 * (Shadows.shadowParams[_2098].w - Shadows.shadowParams[_2098].z));
                        break;
                    } while(false);
                    float _2182 = _2178 - (Lights.shadowInfo.y * _2117);
                    int2 _2196 = int2(Shadows.shadowRects[_2098].xy);
                    int2 _2200 = (_2196 + int2(Shadows.shadowRects[_2098].zz)) - int2(1);
                    int2 _2203 = clamp(int2(floor(Shadows.shadowRects[_2098].xy + (float2(fast::clamp((_2135.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2135.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2098].z))), _2196, _2200);
                    int _2207 = int(Lights.lightInfo.z != 0u);
                    int _2208 = -_2207;
                    float _2210;
                    float _2213;
                    _2210 = 0.0;
                    _2213 = 0.0;
                    float _2211;
                    float _2214;
                    for (int _2215 = _2208; _2215 <= _2207; _2210 = _2211, _2213 = _2214, _2215++)
                    {
                        _2211 = _2210;
                        _2214 = _2213;
                        float _2221;
                        float _2223;
                        for (int _2224 = _2208; _2224 <= _2207; _2211 = _2221, _2214 = _2223, _2224++)
                        {
                            float4 _2241 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_2203 + int2(_2224, _2215), _2196, _2200)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _2242 = _2241.x;
                            float _2260;
                            do
                            {
                                if (_2107)
                                {
                                    float _2249 = Shadows.shadowParams[_2098].z - Shadows.shadowParams[_2098].w;
                                    _2260 = ((Shadows.shadowParams[_2098].z * Shadows.shadowParams[_2098].w) / _2249) / (_2242 + (Shadows.shadowParams[_2098].w / _2249));
                                    break;
                                }
                                _2260 = Shadows.shadowParams[_2098].z + (_2242 * (Shadows.shadowParams[_2098].w - Shadows.shadowParams[_2098].z));
                                break;
                            } while(false);
                            _2223 = _2214 + float(_2260 >= _2182);
                            _2221 = _2211 + 1.0;
                        }
                    }
                    float _2267;
                    if (_2158)
                    {
                        _2267 = _2213 / _2210;
                    }
                    else
                    {
                        _2267 = 1.0;
                    }
                    _2268 = _2267;
                }
                else
                {
                    _2268 = 1.0;
                }
                _1524 = _1523 + (mix(_2019 + (mix(_1838, _1837, _1501) * _2018), _1879, _1505) * _2268);
            }
            _2271 = _1512 + _1523;
        }
        else
        {
            _2271 = _1512;
        }
        float2 _2278 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2293 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2278) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2278) + Material.uvTransform[9u].z));
        float3 _2301 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2293.xyz;
        float3 _2310;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2310 = _2301 + _317.xyz;
        }
        else
        {
            _2310 = (_2301 * (float3(1.0) - _1505)) + _2271;
        }
        float4 _2321;
        if (Material.materialFlags.x == 1u)
        {
            if (_317.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2320;
            _2320.w = 1.0;
            _2321 = _2320;
        }
        else
        {
            _2321 = _317;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _2408 = float4(_2310, _2321.w);
            break;
        }
        float3 _2338 = _2310 * Frame.iblParams.x;
        float3 _2397;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2381;
            do
            {
                float _2349 = precise::min(_2338.x, precise::min(_2338.y, _2338.z));
                float _2357;
                if (_2349 < 0.07999999821186065673828125)
                {
                    _2357 = _2349 - ((6.25 * _2349) * _2349);
                }
                else
                {
                    _2357 = 0.039999999105930328369140625;
                }
                float3 _2359 = _2338 - float3(_2357);
                float _2364 = precise::max(_2359.x, precise::max(_2359.y, _2359.z));
                if (_2364 < 0.7599999904632568359375)
                {
                    _2381 = _2359;
                    break;
                }
                float _2370 = 1.0 - (0.0576000027358531951904296875 / (_2364 + (-0.519999980926513671875)));
                _2381 = mix(_2359 * (_2370 / _2364), float3(1.0) * _2370, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2364 - _2370)) + 1.0))));
                break;
            } while(false);
            _2397 = _2381;
        }
        else
        {
            float3 _2396;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2385 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2338;
                _2396 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2385 * (_2385 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2385 * ((_2385 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _2396 = _2338;
            }
            _2397 = _2396;
        }
        float3 _2402;
        if (Frame.frameFlags.x != 0u)
        {
            _2402 = powr(_2397, float3(0.454545438289642333984375));
        }
        else
        {
            _2402 = _2397;
        }
        _2408 = float4(_2402, _2321.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _2408;
    return out;
}

