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
    float2 _291 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
    float4 _306 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _291) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _291) + Material.uvTransform[1u].z));
    float4 _308 = (Material.baseColorFactor * _306) * in.in_var_COLOR0;
    float4 _315;
    if (Material.materialFlags.x == 0u)
    {
        float4 _314 = _308;
        _314.w = 1.0;
        _315 = _314;
    }
    else
    {
        _315 = _308;
    }
    float3 _319 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
    float3 _320 = fast::normalize(_319);
    float3 _321 = fast::normalize(in.in_var_TANGENT);
    float3 _322 = fast::normalize(in.in_var_BINORMAL);
    float3 _323 = fast::normalize(in.in_var_NORMAL);
    float3 _324 = dfdx(in.in_var_WORLD_POSITION);
    float3 _325 = dfdy(in.in_var_WORLD_POSITION);
    float3 _326 = cross(_324, _325);
    float3 _344;
    if ((in.in_var_DRAWFLAGS & 4u) != 0u)
    {
        float3 _343;
        if (dot(_326, _326) > 1.0000000031710768509710513471353e-30)
        {
            float3 _335 = fast::normalize(_326);
            float3 _342;
            if (dot(_335, _319) < 0.0)
            {
                _342 = -_335;
            }
            else
            {
                _342 = _335;
            }
            _343 = _342;
        }
        else
        {
            _343 = _323;
        }
        _344 = _343;
    }
    else
    {
        _344 = _323;
    }
    float3 _351;
    float3 _352;
    float3 _353;
    if (!gl_FrontFacing)
    {
        _351 = -_322;
        _352 = -_321;
        _353 = -_344;
    }
    else
    {
        _351 = _322;
        _352 = _321;
        _353 = _344;
    }
    float2 _360 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
    float4 _375 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _360) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _360) + Material.uvTransform[5u].z));
    bool _384;
    if (Material.materialFlags.z != 0u)
    {
        _384 = (in.in_var_DRAWFLAGS & 2u) == 0u;
    }
    else
    {
        _384 = false;
    }
    float3 _403;
    if (_384)
    {
        float3 _393 = fast::normalize(((_375.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
        _403 = fast::normalize(((_352 * _393.x) + (_351 * _393.y)) + (_353 * _393.z));
    }
    else
    {
        _403 = _353;
    }
    float2 _410 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
    float4 _425 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _410) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _410) + Material.uvTransform[3u].z));
    float2 _442 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].x == 1u));
    float4 _457 = clearcoatTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[0u].xy, _442) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _442) + MaterialExt.uvTransformExt[1u].z));
    float2 _464 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].y == 1u));
    float4 _479 = clearcoatRoughnessTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[2u].xy, _464) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _464) + MaterialExt.uvTransformExt[3u].z));
    float2 _486 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].z == 1u));
    float4 _501 = clearcoatNormalTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[4u].xy, _486) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _486) + MaterialExt.uvTransformExt[5u].z));
    float2 _508 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].w == 1u));
    float4 _523 = sheenColorTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[6u].xy, _508) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _508) + MaterialExt.uvTransformExt[7u].z));
    float2 _530 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].x == 1u));
    float4 _545 = sheenRoughnessTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[8u].xy, _530) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _530) + MaterialExt.uvTransformExt[9u].z));
    float2 _552 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].y == 1u));
    float4 _567 = specularTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[10u].xy, _552) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _552) + MaterialExt.uvTransformExt[11u].z));
    float2 _574 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].z == 1u));
    float4 _589 = specularColorTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[12u].xy, _574) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _574) + MaterialExt.uvTransformExt[13u].z));
    float2 _596 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].w == 1u));
    float4 _611 = iridescenceTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[14u].xy, _596) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _596) + MaterialExt.uvTransformExt[15u].z));
    float2 _618 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].x == 1u));
    float4 _633 = iridescenceThicknessTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[16u].xy, _618) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _618) + MaterialExt.uvTransformExt[17u].z));
    float2 _640 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].y == 1u));
    float4 _655 = anisotropyTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[18u].xy, _640) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _640) + MaterialExt.uvTransformExt[19u].z));
    float2 _662 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].z == 1u));
    float4 _677 = retroreflectionTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[28u].xy, _662) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _662) + MaterialExt.uvTransformExt[29u].z));
    float2 _684 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
    float4 _699 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _684) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _684) + Material.uvTransform[7u].z));
    float _716;
    float3 _717;
    if (Material.materialFlags2.x != 0u)
    {
        _716 = Material.extParams0.y;
        _717 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
    }
    else
    {
        _716 = 1.5;
        _717 = float3(0.039999999105930328369140625);
    }
    bool _719 = (MaterialExt.extFlags.x & 2u) != 0u;
    float _743;
    float3 _744;
    if (_719)
    {
        float3 _735;
        if ((MaterialExt.extFlags.y & 8u) != 0u)
        {
            _735 = MaterialExt.sheen.xyz * _523.xyz;
        }
        else
        {
            _735 = MaterialExt.sheen.xyz;
        }
        float _742;
        if ((MaterialExt.extFlags.y & 16u) != 0u)
        {
            _742 = MaterialExt.sheen.w * _545.w;
        }
        else
        {
            _742 = MaterialExt.sheen.w;
        }
        _743 = _742;
        _744 = _735;
    }
    else
    {
        _743 = 0.0;
        _744 = float3(0.0);
    }
    bool _746 = (MaterialExt.extFlags.x & 1u) != 0u;
    float3 _803;
    float _804;
    float3 _805;
    float _806;
    if (_746)
    {
        float _767;
        if ((MaterialExt.extFlags.y & 1u) != 0u)
        {
            _767 = MaterialExt.clearcoat.x * _457.x;
        }
        else
        {
            _767 = MaterialExt.clearcoat.x;
        }
        float _774;
        if ((MaterialExt.extFlags.y & 2u) != 0u)
        {
            _774 = MaterialExt.clearcoat.y * _479.y;
        }
        else
        {
            _774 = MaterialExt.clearcoat.y;
        }
        float3 _801;
        do
        {
            bool _782;
            if ((MaterialExt.extFlags.y & 4u) != 0u)
            {
                _782 = (in.in_var_DRAWFLAGS & 2u) == 0u;
            }
            else
            {
                _782 = false;
            }
            if (_782)
            {
                float3 _792 = fast::normalize(((_501.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                _801 = ((_352 * _792.x) + (_351 * _792.y)) + (_353 * _792.z);
                break;
            }
            _801 = _353;
            break;
        } while(false);
        _803 = float3(powr((_716 - 1.0) / (_716 + 1.0), 2.0));
        _804 = _767;
        _805 = _801;
        _806 = fast::clamp(_774, 0.0, 1.0);
    }
    else
    {
        _803 = float3(0.0);
        _804 = 0.0;
        _805 = _353;
        _806 = 0.0;
    }
    float3 _838;
    float3 _839;
    float _840;
    if ((MaterialExt.extFlags.x & 4u) != 0u)
    {
        float4 _819;
        if ((MaterialExt.extFlags.y & 32u) != 0u)
        {
            float4 _818 = float4(1.0);
            _818.w = _567.w;
            _819 = _818;
        }
        else
        {
            _819 = float4(1.0);
        }
        float4 _825;
        if ((MaterialExt.extFlags.y & 64u) != 0u)
        {
            _825 = float4(_589.x, _589.y, _589.z, _819.w);
        }
        else
        {
            _825 = _819;
        }
        float _836 = MaterialExt.specular.w * _825.w;
        _838 = precise::min((_717 * MaterialExt.specular.xyz) * _825.xyz, float3(1.0));
        _839 = float3(_836);
        _840 = _836;
    }
    else
    {
        _838 = _717;
        _839 = float3(1.0);
        _840 = 1.0;
    }
    bool _842 = (MaterialExt.extFlags.x & 8u) != 0u;
    float _869;
    float _870;
    float _871;
    if (_842)
    {
        float _859;
        if ((MaterialExt.extFlags.y & 128u) != 0u)
        {
            _859 = MaterialExt.iridescence.x * _611.x;
        }
        else
        {
            _859 = MaterialExt.iridescence.x;
        }
        float _868;
        if ((MaterialExt.extFlags.y & 256u) != 0u)
        {
            _868 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _633.y);
        }
        else
        {
            _868 = MaterialExt.iridescence.w;
        }
        _869 = _859;
        _870 = MaterialExt.iridescence.y;
        _871 = _868;
    }
    else
    {
        _869 = 0.0;
        _870 = 1.2999999523162841796875;
        _871 = 0.0;
    }
    bool _873 = (MaterialExt.extFlags.x & 16u) != 0u;
    float3 _915;
    float3 _916;
    float _917;
    if (_873)
    {
        float2 _886;
        float _887;
        if ((MaterialExt.extFlags.y & 512u) != 0u)
        {
            _886 = (_655.xy * 2.0) - float2(1.0);
            _887 = _655.z;
        }
        else
        {
            _886 = float2(1.0, 0.0);
            _887 = 1.0;
        }
        float _890 = cos(MaterialExt.anisotropy.y);
        float _891 = sin(MaterialExt.anisotropy.y);
        float3 _901 = fast::normalize(float3((_890 * _886.x) - (_891 * _886.y), (_891 * _886.x) + (_890 * _886.y), 0.0));
        float3 _909 = ((_352 * _901.x) + (_351 * _901.y)) + (_403 * _901.z);
        _915 = _909;
        _916 = cross(_353, _909);
        _917 = fast::clamp(MaterialExt.anisotropy.x * _887, 0.0, 1.0);
    }
    else
    {
        _915 = _352;
        _916 = _351;
        _917 = 0.0;
    }
    float _933;
    if ((MaterialExt.extFlags.x & 32u) != 0u)
    {
        float _932;
        if ((MaterialExt.extFlags.y & 16384u) != 0u)
        {
            _932 = MaterialExt.retroreflection.x * _677.x;
        }
        else
        {
            _932 = MaterialExt.retroreflection.x;
        }
        _933 = _932;
    }
    else
    {
        _933 = 0.0;
    }
    float _934 = fast::clamp(fast::clamp(Material.pbrParams.y * _425.y, 0.0, 1.0), 0.0, 1.0);
    float _936 = _934 * _934;
    float _937 = dot(_403, _320);
    float _938 = fast::clamp(_937, 0.0, 1.0);
    float3 _1212;
    float3 _1213;
    float _1214;
    if (_842)
    {
        float _944;
        float _950;
        bool _951;
        float3 _1079;
        do
        {
            _944 = mix(1.0, _870, smoothstep(0.0, 0.02999999932944774627685546875, _871));
            _950 = 1.0 - ((1.0 / (_944 * _944)) * (1.0 - (_938 * _938)));
            _951 = _950 < 0.0;
            if (_951)
            {
                _1079 = float3(1.0);
                break;
            }
            float _954 = sqrt(_950);
            float _957 = (_944 - 1.0) / (_944 + 1.0);
            float _958 = _957 * _957;
            float _960 = fast::clamp(1.0 - _938, 0.0, 1.0);
            float _961 = _960 * _960;
            float _966 = _958 + ((1.0 - _958) * ((_960 * _961) * _961));
            float _967 = 1.0 - _966;
            bool _968 = _944 < 1.0;
            float _970 = 0.0;
            float _971 = 3.1415927410125732421875;
            float3 _974 = sqrt(fast::clamp(_838, float3(0.0), float3(0.99989998340606689453125)));
            float3 _977 = (float3(1.0) + _974) / (float3(1.0) - _974);
            float3 _978 = float3(_944);
            float3 _981 = (_977 - _978) / (_977 + _978);
            float3 _982 = _981 * _981;
            float _984 = fast::clamp(1.0 - _954, 0.0, 1.0);
            float _985 = _984 * _984;
            float3 _990 = _982 + ((float3(1.0) - _982) * ((_984 * _985) * _985));
            float3 _994 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_977.x < _944));
            float3 _1000;
            if (_977.y < _944)
            {
                float3 _999 = _994;
                _999.y = 3.1415927410125732421875;
                _1000 = _999;
            }
            else
            {
                _1000 = _994;
            }
            float3 _1006;
            if (_977.z < _944)
            {
                float3 _1005 = _1000;
                _1005.z = 3.1415927410125732421875;
                _1006 = _1005;
            }
            else
            {
                _1006 = _1000;
            }
            float _1009 = ((2.0 * _944) * _871) * _954;
            float3 _1011 = float3(_968 ? 0.0 : 3.1415927410125732421875) + _1006;
            float3 _1013 = fast::clamp(_990 * _966, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
            float3 _1014 = sqrt(_1013);
            float3 _1018 = (_990 * (_967 * _967)) / (float3(1.0) - _1013);
            float3 _1023 = (_1018 - float3(_967)) * _1014;
            float3 _1024 = _1011 * 1.0;
            float _1030 = _1009 * _1009;
            float3 _1034 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1009 * 6.2831850833333646733080968260765e-09)) + _1024)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1030 * (-3.9478415652677374052086090028268e-17)));
            _1034.x = _1034.x + ((1.6440829142538859741762280464172e-08 * cos((_1009 * 0.014073706232011318206787109375) + _1024.x)) * exp(_1030 * (-1.7876617164347408106550574302673e-07)));
            float3 _1052 = _1011 * 2.0;
            float3 _1061 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1009 * 1.2566370166666729346616193652153e-08)) + _1052)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1030 * (-1.5791366261070949620834436011307e-16)));
            _1061.x = _1061.x + ((1.6440829142538859741762280464172e-08 * cos((_1009 * 0.02814741246402263641357421875) + _1052.x)) * exp(_1030 * (-7.1506468657389632426202297210693e-07)));
            _1079 = precise::max(((float3(_966) + _1018) + (_1023 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1034 * float3(9358914.0))) * 2.0))) + ((_1023 * _1014) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1061 * float3(9358914.0))) * 2.0)), float3(0.0));
            break;
        } while(false);
        float3 _1209;
        do
        {
            if (_951)
            {
                _1209 = float3(1.0);
                break;
            }
            float _1084 = sqrt(_950);
            float _1087 = (_944 - 1.0) / (_944 + 1.0);
            float _1088 = _1087 * _1087;
            float _1090 = fast::clamp(1.0 - _938, 0.0, 1.0);
            float _1091 = _1090 * _1090;
            float _1096 = _1088 + ((1.0 - _1088) * ((_1090 * _1091) * _1091));
            float _1097 = 1.0 - _1096;
            bool _1098 = _944 < 1.0;
            float _1100 = 0.0;
            float _1101 = 3.1415927410125732421875;
            float3 _1104 = sqrt(fast::clamp(_315.xyz, float3(0.0), float3(0.99989998340606689453125)));
            float3 _1107 = (float3(1.0) + _1104) / (float3(1.0) - _1104);
            float3 _1108 = float3(_944);
            float3 _1111 = (_1107 - _1108) / (_1107 + _1108);
            float3 _1112 = _1111 * _1111;
            float _1114 = fast::clamp(1.0 - _1084, 0.0, 1.0);
            float _1115 = _1114 * _1114;
            float3 _1120 = _1112 + ((float3(1.0) - _1112) * ((_1114 * _1115) * _1115));
            float3 _1124 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1107.x < _944));
            float3 _1130;
            if (_1107.y < _944)
            {
                float3 _1129 = _1124;
                _1129.y = 3.1415927410125732421875;
                _1130 = _1129;
            }
            else
            {
                _1130 = _1124;
            }
            float3 _1136;
            if (_1107.z < _944)
            {
                float3 _1135 = _1130;
                _1135.z = 3.1415927410125732421875;
                _1136 = _1135;
            }
            else
            {
                _1136 = _1130;
            }
            float _1139 = ((2.0 * _944) * _871) * _1084;
            float3 _1141 = float3(_1098 ? 0.0 : 3.1415927410125732421875) + _1136;
            float3 _1143 = fast::clamp(_1120 * _1096, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
            float3 _1144 = sqrt(_1143);
            float3 _1148 = (_1120 * (_1097 * _1097)) / (float3(1.0) - _1143);
            float3 _1153 = (_1148 - float3(_1097)) * _1144;
            float3 _1154 = _1141 * 1.0;
            float _1160 = _1139 * _1139;
            float3 _1164 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1139 * 6.2831850833333646733080968260765e-09)) + _1154)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1160 * (-3.9478415652677374052086090028268e-17)));
            _1164.x = _1164.x + ((1.6440829142538859741762280464172e-08 * cos((_1139 * 0.014073706232011318206787109375) + _1154.x)) * exp(_1160 * (-1.7876617164347408106550574302673e-07)));
            float3 _1182 = _1141 * 2.0;
            float3 _1191 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1139 * 1.2566370166666729346616193652153e-08)) + _1182)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1160 * (-1.5791366261070949620834436011307e-16)));
            _1191.x = _1191.x + ((1.6440829142538859741762280464172e-08 * cos((_1139 * 0.02814741246402263641357421875) + _1182.x)) * exp(_1160 * (-7.1506468657389632426202297210693e-07)));
            _1209 = precise::max(((float3(_1096) + _1148) + (_1153 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1164 * float3(9358914.0))) * 2.0))) + ((_1153 * _1144) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1191 * float3(9358914.0))) * 2.0)), float3(0.0));
            break;
        } while(false);
        _1212 = _1209;
        _1213 = _1079;
        _1214 = (_871 == 0.0) ? 0.0 : _869;
    }
    else
    {
        _1212 = float3(0.0);
        _1213 = float3(0.0);
        _1214 = _869;
    }
    float3 _1225;
    if (_746)
    {
        _1225 = _803 + ((float3(1.0) - _803) * powr(fast::clamp(1.0 - fast::clamp(dot(_805, _320), 0.0, 1.0), 0.0, 1.0), 5.0));
    }
    else
    {
        _1225 = float3(0.0);
    }
    float3x3 _1237 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
    float4 _1240 = irradianceEnvTexture.sample(envSampler, (_403 * _1237));
    float3 _1245 = (_1240.xyz * Frame.iblParams.y) * _315.xyz;
    float2 _1247 = fast::clamp(float2(_938, _934), float2(0.0), float2(1.0));
    float4 _1251 = brdfLutTexture.sample(brdfLutSampler, _1247);
    float _1252 = 1.0 - _934;
    float3 _1253 = float3(_1252);
    float _1256 = 1.0 - _938;
    float _1257 = powr(_1256, 5.0);
    float _1260 = _1251.x;
    float _1262 = _1251.y;
    float3 _1265 = (((_315.xyz + ((precise::max(_1253, _315.xyz) - _315.xyz) * _1257)) * _1260) + float3(_1262)) * 1.0;
    float _1267 = 1.0 - (_1260 + _1262);
    float3 _1268 = float3(1.0) - _315.xyz;
    float3 _1271 = (_315.xyz + (_1268 * float3(0.0476190485060214996337890625))) * 1.0;
    float3 _1277 = _1265 + (((_1265 * _1267) * _1271) / (float3(1.0) - (_1271 * _1267)));
    float4 _1281 = brdfLutTexture.sample(brdfLutSampler, _1247);
    float _1286 = _1281.x;
    float _1288 = _1281.y;
    float3 _1291 = (((_838 + ((precise::max(_1253, _838) - _838) * _1257)) * _1286) + float3(_1288)) * _840;
    float _1293 = 1.0 - (_1286 + _1288);
    float3 _1297 = (_838 + ((float3(1.0) - _838) * float3(0.0476190485060214996337890625))) * _840;
    float3 _1303 = _1291 + (((_1291 * _1293) * _1297) / (float3(1.0) - (_1297 * _1293)));
    float3 _1347;
    if (_873)
    {
        float _1310 = 1.0 - (_917 * _1252);
        _1347 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_320, fast::normalize(mix(cross(cross(_916, _320), _916), _403, float3(((_1310 * _1310) * _1310) * _1310))))) * _1237), level(_934 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
    }
    else
    {
        _1347 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_320, _403)) * _1237), level(_934 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
    }
    float3 _1348 = _1277 * _1347;
    float3 _1349 = mix(_1245, _1347, _1303);
    float3 _1365;
    float3 _1366;
    if (_842)
    {
        float3 _1353 = float3(_1214);
        _1365 = mix(_1349, (_1245 * (1.0 - precise::max(_1213.x, precise::max(_1213.y, _1213.z)))) + (_1213 * _1347), _1353);
        _1366 = mix(_1348, _1347 * _1212, _1353);
    }
    else
    {
        _1365 = _1349;
        _1366 = _1348;
    }
    bool _1367 = _933 != 0.0;
    float3 _1439;
    float3 _1440;
    if (_1367)
    {
        float3 _1372 = ((_403 * 2.0) * _937) - _320;
        float3 _1416;
        if (_873)
        {
            float _1379 = 1.0 - (_917 * _1252);
            _1416 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1372, fast::normalize(mix(cross(cross(_916, _1372), _916), _403, float3(((_1379 * _1379) * _1379) * _1379))))) * _1237), level(_934 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1416 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1372, _403)) * _1237), level(_934 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _1417 = _1277 * _1416;
        float3 _1418 = mix(_1245, _1416, _1303);
        float3 _1434;
        float3 _1435;
        if (_842)
        {
            float3 _1422 = float3(_1214);
            _1434 = mix(_1418, (_1245 * (1.0 - precise::max(_1213.x, precise::max(_1213.y, _1213.z)))) + (_1213 * _1416), _1422);
            _1435 = mix(_1417, _1416 * _1212, _1422);
        }
        else
        {
            _1434 = _1418;
            _1435 = _1417;
        }
        float3 _1436 = float3(_933);
        _1439 = mix(_1366, _1435, _1436);
        _1440 = mix(_1365, _1434, _1436);
    }
    else
    {
        _1439 = _1366;
        _1440 = _1365;
    }
    float3 _1458;
    if (_746)
    {
        _1458 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_320, _805)) * _1237), level(_806 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
    }
    else
    {
        _1458 = float3(0.0);
    }
    float _1497;
    float3 _1498;
    if (_719)
    {
        float2 _1468 = float2(_938, _743);
        _1497 = 1.0 - (precise::max(precise::max(_744.x, _744.y), _744.z) * sheenELutTexture.sample(brdfLutSampler, _1468, level(0.0)).x);
        _1498 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_320, _403)) * _1237), level(_743 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _744) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_1468, float2(0.0), float2(1.0)), level(0.0)).z;
    }
    else
    {
        _1497 = 1.0;
        _1498 = float3(0.0);
    }
    float3 _1499 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _425.z, 0.0, 1.0), 0.0, 1.0));
    float3 _1503 = _1225 * (_746 ? _804 : 0.0);
    float3 _1510 = mix(_1498 + (mix(_1440, _1439, _1499) * _1497), _1458, _1503) * (1.0 + (Material.pbrParams.w * (_699.x - 1.0)));
    float3 _2269;
    if (Lights.lightInfo.x != 0u)
    {
        float3 _1518 = ((_403 * 2.0) * _937) - _320;
        uint _1519 = min(Lights.lightInfo.x, 64u);
        float3 _1521;
        _1521 = float3(0.0);
        float3 _1522;
        for (uint _1524 = 0u; _1524 < _1519; _1521 = _1522, _1524++)
        {
            uint _1529 = 4u * _1524;
            uint _1532 = _1529 + 2u;
            uint _1535 = _1529 + 3u;
            float3 _1547;
            if (uint(Lights.lights[_1535].y) != 0u)
            {
                _1547 = Lights.lights[_1532].xyz - in.in_var_WORLD_POSITION;
            }
            else
            {
                _1547 = -Lights.lights[_1529].xyz;
            }
            float3 _1548 = fast::normalize(_1547);
            float3 _1550 = fast::normalize(_1548 + _320);
            float _1552 = fast::clamp(dot(_403, _1548), 0.0, 1.0);
            float _1553 = dot(_403, _1550);
            float _1554 = fast::clamp(_1553, 0.0, 1.0);
            uint _1555 = _1529 + 1u;
            uint _1561 = uint(Lights.lights[_1535].y);
            float _1582;
            if (_1561 != 0u)
            {
                float _1566 = length(_1547);
                float _1581;
                do
                {
                    if (Lights.lights[_1529].w <= 0.0)
                    {
                        _1581 = 1.0 / powr(_1566, 2.0);
                        break;
                    }
                    _1581 = precise::max(precise::min(1.0 - powr(_1566 / Lights.lights[_1529].w, 4.0), 1.0), 0.0) / powr(_1566, 2.0);
                    break;
                } while(false);
                _1582 = _1581;
            }
            else
            {
                _1582 = 1.0;
            }
            float _1606;
            if (_1561 == 2u)
            {
                float _1605;
                do
                {
                    float _1594 = dot(fast::normalize(Lights.lights[_1529].xyz), fast::normalize(-_1547));
                    if (_1594 > Lights.lights[_1535].x)
                    {
                        if (_1594 < Lights.lights[_1532].w)
                        {
                            float _1603 = (_1594 - Lights.lights[_1535].x) / (Lights.lights[_1532].w - Lights.lights[_1535].x);
                            _1605 = _1603 * _1603;
                            break;
                        }
                        _1605 = 1.0;
                        break;
                    }
                    _1605 = 0.0;
                    break;
                } while(false);
                _1606 = _1605;
            }
            else
            {
                _1606 = 1.0;
            }
            float3 _1611 = Lights.lights[_1555].xyz * ((_1582 * _1606) * Lights.lights[_1555].w);
            float3 _1612 = _1611 * _1552;
            float3 _1614 = _1612 * (_315.xyz * float3(0.3183098733425140380859375));
            float3 _1617 = _838 * _840;
            float3 _1619 = _839 - _1617;
            float _1622 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_320, _1550), 0.0, 1.0)), 0.0, 1.0), 5.0);
            bool _1629 = Lights.lightInfo.y != 0u;
            float3 _1702;
            if (_1629)
            {
                float3 _1701;
                if (_873)
                {
                    float _1636 = mix(_936, 1.0, _917 * _917);
                    float _1637 = fast::clamp(_936, 0.001000000047497451305389404296875, 1.0);
                    float _1658 = _1636 * _1637;
                    float3 _1662 = float3(_1637 * dot(_915, _1550), _1636 * dot(_916, _1550), _1658 * fast::clamp(_1553, 0.001000000047497451305389404296875, 1.0));
                    float _1664 = _1658 / dot(_1662, _1662);
                    _1701 = _1612 * float3(fast::clamp(0.5 / ((_1552 * length(float3(_1636 * dot(_915, _320), _1637 * dot(_916, _320), _937))) + (_937 * length(float3(_1636 * dot(_915, _1548), _1637 * dot(_916, _1548), _1552)))), 0.0, 1.0) * (((_1658 * _1664) * _1664) * 0.3183098733425140380859375));
                }
                else
                {
                    float _1673;
                    float _1690;
                    do
                    {
                        _1673 = _936 * _936;
                        float _1675 = 1.0 - _1673;
                        float _1685 = (_1552 * sqrt(((_938 * _938) * _1675) + _1673)) + (_938 * sqrt(((_1552 * _1552) * _1675) + _1673));
                        if (_1685 > 0.0)
                        {
                            _1690 = 0.5 / _1685;
                            break;
                        }
                        _1690 = 0.0;
                        break;
                    } while(false);
                    float _1694 = ((_1554 * _1554) * (_1673 - 1.0)) + 1.0;
                    _1701 = _1612 * float3(_1690 * (_1673 / ((3.1415927410125732421875 * _1694) * _1694)));
                }
                _1702 = _1701;
            }
            else
            {
                _1702 = float3(0.0);
            }
            float3 _1703 = (_315.xyz + (_1268 * _1622)) * _1702;
            float3 _1704 = mix(_1614, _1702, _1617 + (_1619 * _1622));
            float3 _1720;
            float3 _1721;
            if (_842)
            {
                float3 _1708 = float3(_1214);
                _1720 = mix(_1704, (_1614 * (1.0 - precise::max(_1213.x, precise::max(_1213.y, _1213.z)))) + (_1213 * _1702), _1708);
                _1721 = mix(_1703, _1702 * _1212, _1708);
            }
            else
            {
                _1720 = _1704;
                _1721 = _1703;
            }
            float3 _1835;
            float3 _1836;
            if (_1367)
            {
                float3 _1725 = fast::normalize(_1548 + _1518);
                float _1726 = dot(_403, _1518);
                float _1727 = fast::clamp(_1726, 0.0, 1.0);
                float _1728 = dot(_403, _1725);
                float _1729 = fast::clamp(_1728, 0.0, 1.0);
                float _1735 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_1518, _1725), 0.0, 1.0)), 0.0, 1.0), 5.0);
                float3 _1812;
                if (_1629)
                {
                    float3 _1811;
                    if (_873)
                    {
                        float _1746 = mix(_936, 1.0, _917 * _917);
                        float _1747 = fast::clamp(_936, 0.001000000047497451305389404296875, 1.0);
                        float _1768 = _1746 * _1747;
                        float3 _1772 = float3(_1747 * dot(_915, _1725), _1746 * dot(_916, _1725), _1768 * fast::clamp(_1728, 0.001000000047497451305389404296875, 1.0));
                        float _1774 = _1768 / dot(_1772, _1772);
                        _1811 = _1612 * float3(fast::clamp(0.5 / ((_1552 * length(float3(_1746 * dot(_915, _1518), _1747 * dot(_916, _1518), _1726))) + (_1726 * length(float3(_1746 * dot(_915, _1548), _1747 * dot(_916, _1548), _1552)))), 0.0, 1.0) * (((_1768 * _1774) * _1774) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _1783;
                        float _1800;
                        do
                        {
                            _1783 = _936 * _936;
                            float _1785 = 1.0 - _1783;
                            float _1795 = (_1552 * sqrt(((_1727 * _1727) * _1785) + _1783)) + (_1727 * sqrt(((_1552 * _1552) * _1785) + _1783));
                            if (_1795 > 0.0)
                            {
                                _1800 = 0.5 / _1795;
                                break;
                            }
                            _1800 = 0.0;
                            break;
                        } while(false);
                        float _1804 = ((_1729 * _1729) * (_1783 - 1.0)) + 1.0;
                        _1811 = _1612 * float3(_1800 * (_1783 / ((3.1415927410125732421875 * _1804) * _1804)));
                    }
                    _1812 = _1811;
                }
                else
                {
                    _1812 = float3(0.0);
                }
                float3 _1813 = (_315.xyz + (_1268 * _1735)) * _1812;
                float3 _1814 = mix(_1614, _1812, _1617 + (_1619 * _1735));
                float3 _1830;
                float3 _1831;
                if (_842)
                {
                    float3 _1818 = float3(_1214);
                    _1830 = mix(_1814, (_1614 * (1.0 - precise::max(_1213.x, precise::max(_1213.y, _1213.z)))) + (_1213 * _1812), _1818);
                    _1831 = mix(_1813, _1812 * _1212, _1818);
                }
                else
                {
                    _1830 = _1814;
                    _1831 = _1813;
                }
                float3 _1832 = float3(_933);
                _1835 = mix(_1721, _1831, _1832);
                _1836 = mix(_1720, _1830, _1832);
            }
            else
            {
                _1835 = _1721;
                _1836 = _1720;
            }
            float3 _1877;
            if (_746)
            {
                float _1848;
                float _1840 = fast::clamp(dot(_805, _1548), 0.0, 1.0);
                float _1842 = fast::clamp(dot(_805, _320), 0.0, 1.0);
                float _1844 = fast::clamp(dot(_805, _1550), 0.0, 1.0);
                float _1845 = _806 * _806;
                float _1865;
                do
                {
                    _1848 = _1845 * _1845;
                    float _1850 = 1.0 - _1848;
                    float _1860 = (_1840 * sqrt(((_1842 * _1842) * _1850) + _1848)) + (_1842 * sqrt(((_1840 * _1840) * _1850) + _1848));
                    if (_1860 > 0.0)
                    {
                        _1865 = 0.5 / _1860;
                        break;
                    }
                    _1865 = 0.0;
                    break;
                } while(false);
                float _1869 = ((_1844 * _1844) * (_1848 - 1.0)) + 1.0;
                _1877 = _1611 * (float3(_1865 * (_1848 / ((3.1415927410125732421875 * _1869) * _1869))) * _1840);
            }
            else
            {
                _1877 = float3(0.0);
            }
            float _2016;
            float3 _2017;
            if (_719)
            {
                float _1880 = precise::max(_743, 9.9999999747524270787835121154785e-07);
                float _1881 = _1880 * _1880;
                float _1935;
                do
                {
                    if (abs(_938) < 0.5)
                    {
                        float _1896 = 1.0 - _1881;
                        float _1897 = _1896 * _1896;
                        _1935 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _1897) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _1897) * powr(_938, mix(0.1982299983501434326171875, 0.1680099964141845703125, _1897))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _1897) * _938)) + mix(-4.320539951324462890625, -4.859670162200927734375, _1897));
                        break;
                    }
                    float _1911 = 1.0 - _1881;
                    float _1912 = _1911 * _1911;
                    float _1913 = mix(21.5473003387451171875, 25.3244991302490234375, _1912);
                    float _1914 = mix(3.8298699855804443359375, 3.3243501186370849609375, _1912);
                    float _1915 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _1912);
                    float _1916 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _1912);
                    float _1917 = mix(-4.320539951324462890625, -4.859670162200927734375, _1912);
                    _1935 = exp((2.0 * (((_1913 / (1.0 + (_1914 * powr(0.5, _1915)))) + (_1916 * 0.5)) + _1917)) - (((_1913 / (1.0 + (_1914 * powr(_1256, _1915)))) + (_1916 * _1256)) + _1917));
                    break;
                } while(false);
                float _1983;
                do
                {
                    if (abs(_1552) < 0.5)
                    {
                        float _1943 = 1.0 - _1881;
                        float _1944 = _1943 * _1943;
                        _1983 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _1944) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _1944) * powr(_1552, mix(0.1982299983501434326171875, 0.1680099964141845703125, _1944))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _1944) * _1552)) + mix(-4.320539951324462890625, -4.859670162200927734375, _1944));
                        break;
                    }
                    float _1958 = 1.0 - _1881;
                    float _1959 = _1958 * _1958;
                    float _1960 = mix(21.5473003387451171875, 25.3244991302490234375, _1959);
                    float _1961 = mix(3.8298699855804443359375, 3.3243501186370849609375, _1959);
                    float _1962 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _1959);
                    float _1963 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _1959);
                    float _1964 = mix(-4.320539951324462890625, -4.859670162200927734375, _1959);
                    float _1973 = 1.0 - _1552;
                    _1983 = exp((2.0 * (((_1960 / (1.0 + (_1961 * powr(0.5, _1962)))) + (_1963 * 0.5)) + _1964)) - (((_1960 / (1.0 + (_1961 * powr(_1973, _1962)))) + (_1963 * _1973)) + _1964));
                    break;
                } while(false);
                float _1998 = precise::max(precise::max(_744.x, _744.y), _744.z);
                _2016 = precise::min(1.0 - (_1998 * sheenELutTexture.sample(brdfLutSampler, float2(_938, _743), level(0.0)).x), 1.0 - (_1998 * sheenELutTexture.sample(brdfLutSampler, float2(_1552, _743), level(0.0)).x));
                _2017 = _1611 * (((_744 * (((2.0 + (1.0 / _1881)) * powr(1.0 - (_1554 * _1554), 0.5 / _1881)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _1935) + _1983) * ((4.0 * _938) * _1552)), 0.0, 1.0)) * _1552);
            }
            else
            {
                _2016 = 1.0;
                _2017 = float3(0.0);
            }
            uint _2025 = uint(precise::max(Lights.lights[_1535].z, 0.0));
            uint _2028 = uint(precise::max(Lights.lights[_1535].w, 1.0));
            bool _2029 = Lights.lights[_1535].z >= 0.0;
            uint _2096;
            bool _2097;
            if (_1561 == 0u)
            {
                float _2038 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                uint _2040;
                bool _2043;
                _2040 = _2025;
                _2043 = false;
                bool _2044;
                uint _2041;
                for (uint _2045 = 0u; _2045 < _2028; _2040 = _2041, _2043 = _2044, _2045++)
                {
                    bool _2050 = !_2043;
                    bool _2057;
                    if (_2050)
                    {
                        _2057 = _2038 <= Shadows.shadowRects[_2025 + _2045].w;
                    }
                    else
                    {
                        _2057 = false;
                    }
                    if (_2057)
                    {
                        _2041 = _2025 + _2045;
                    }
                    else
                    {
                        _2041 = _2040;
                    }
                    _2044 = _2050 ? _2057 : true;
                }
                _2096 = _2040;
                _2097 = _2029 ? _2043 : false;
            }
            else
            {
                uint _2095;
                if (_1561 == 1u)
                {
                    float3 _2066 = in.in_var_WORLD_POSITION - Lights.lights[_1532].xyz;
                    float3 _2067 = abs(_2066);
                    float _2077 = _2067.x;
                    float _2078 = _2067.y;
                    bool _2084;
                    if (_2077 >= _2078)
                    {
                        _2084 = _2077 >= _2067.z;
                    }
                    else
                    {
                        _2084 = false;
                    }
                    uint _2091;
                    if (_2084)
                    {
                        _2091 = (_2066.x >= 0.0) ? 0u : 1u;
                    }
                    else
                    {
                        _2091 = (_2078 >= _2067.z) ? ((_2066.y >= 0.0) ? 2u : 3u) : ((_2066.z >= 0.0) ? 4u : 5u);
                    }
                    _2095 = _2025 + min(_2091, (_2028 - 1u));
                }
                else
                {
                    _2095 = _2025;
                }
                _2096 = _2095;
                _2097 = _2029;
            }
            float _2266;
            if (_2097)
            {
                bool _2105 = Shadows.shadowParams[_2096].y > 0.5;
                float _2115;
                if (_2105)
                {
                    _2115 = Shadows.shadowParams[_2096].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1532].xyz), 9.9999997473787516355514526367188e-05);
                }
                else
                {
                    _2115 = Shadows.shadowParams[_2096].x;
                }
                float4 _2127 = Shadows.shadowMatrices[_2096] * float4(in.in_var_WORLD_POSITION + (_353 * (Lights.shadowInfo.x * _2115)), 1.0);
                float _2129 = _2127.w;
                float3 _2133 = _2127.xyz / float3(precise::max(abs(_2129), 9.9999996826552253889678874634872e-21));
                bool _2139;
                if (_2129 > 0.0)
                {
                    _2139 = _2133.z >= 0.0;
                }
                else
                {
                    _2139 = false;
                }
                bool _2144;
                if (_2139)
                {
                    _2144 = _2133.z <= 1.0;
                }
                else
                {
                    _2144 = false;
                }
                bool _2150;
                if (_2144)
                {
                    _2150 = abs(_2133.x) <= 1.0;
                }
                else
                {
                    _2150 = false;
                }
                bool _2156;
                if (_2150)
                {
                    _2156 = abs(_2133.y) <= 1.0;
                }
                else
                {
                    _2156 = false;
                }
                float _2158 = fast::clamp(_2133.z, 0.0, 1.0);
                float _2176;
                do
                {
                    if (_2105)
                    {
                        float _2165 = Shadows.shadowParams[_2096].z - Shadows.shadowParams[_2096].w;
                        _2176 = ((Shadows.shadowParams[_2096].z * Shadows.shadowParams[_2096].w) / _2165) / (_2158 + (Shadows.shadowParams[_2096].w / _2165));
                        break;
                    }
                    _2176 = Shadows.shadowParams[_2096].z + (_2158 * (Shadows.shadowParams[_2096].w - Shadows.shadowParams[_2096].z));
                    break;
                } while(false);
                float _2180 = _2176 - (Lights.shadowInfo.y * _2115);
                int2 _2194 = int2(Shadows.shadowRects[_2096].xy);
                int2 _2198 = (_2194 + int2(Shadows.shadowRects[_2096].zz)) - int2(1);
                int2 _2201 = clamp(int2(floor(Shadows.shadowRects[_2096].xy + (float2(fast::clamp((_2133.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2133.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2096].z))), _2194, _2198);
                int _2205 = int(Lights.lightInfo.z != 0u);
                int _2206 = -_2205;
                float _2208;
                float _2211;
                _2208 = 0.0;
                _2211 = 0.0;
                float _2209;
                float _2212;
                for (int _2213 = _2206; _2213 <= _2205; _2208 = _2209, _2211 = _2212, _2213++)
                {
                    _2209 = _2208;
                    _2212 = _2211;
                    float _2219;
                    float _2221;
                    for (int _2222 = _2206; _2222 <= _2205; _2209 = _2219, _2212 = _2221, _2222++)
                    {
                        float4 _2239 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_2201 + int2(_2222, _2213), _2194, _2198)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                        float _2240 = _2239.x;
                        float _2258;
                        do
                        {
                            if (_2105)
                            {
                                float _2247 = Shadows.shadowParams[_2096].z - Shadows.shadowParams[_2096].w;
                                _2258 = ((Shadows.shadowParams[_2096].z * Shadows.shadowParams[_2096].w) / _2247) / (_2240 + (Shadows.shadowParams[_2096].w / _2247));
                                break;
                            }
                            _2258 = Shadows.shadowParams[_2096].z + (_2240 * (Shadows.shadowParams[_2096].w - Shadows.shadowParams[_2096].z));
                            break;
                        } while(false);
                        _2221 = _2212 + float(_2258 >= _2180);
                        _2219 = _2209 + 1.0;
                    }
                }
                float _2265;
                if (_2156)
                {
                    _2265 = _2211 / _2208;
                }
                else
                {
                    _2265 = 1.0;
                }
                _2266 = _2265;
            }
            else
            {
                _2266 = 1.0;
            }
            _1522 = _1521 + (mix(_2017 + (mix(_1836, _1835, _1499) * _2016), _1877, _1503) * _2266);
        }
        _2269 = _1510 + _1521;
    }
    else
    {
        _2269 = _1510;
    }
    float2 _2276 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
    float4 _2291 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2276) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2276) + Material.uvTransform[9u].z));
    float3 _2299 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2291.xyz;
    float3 _2308;
    if ((in.in_var_DRAWFLAGS & 1u) != 0u)
    {
        _2308 = _2299 + _315.xyz;
    }
    else
    {
        _2308 = (_2299 * (float3(1.0) - _1503)) + _2269;
    }
    float4 _2319;
    if (Material.materialFlags.x == 1u)
    {
        if (_315.w < Material.alphaParams.x)
        {
            discard_fragment();
        }
        float4 _2318;
        _2318.w = 1.0;
        _2319 = _2318;
    }
    else
    {
        _2319 = _315;
    }
    float3 _2326 = _2308 * Frame.iblParams.x;
    float3 _2385;
    if (Frame.frameFlags.y == 0u)
    {
        float3 _2369;
        do
        {
            float _2337 = precise::min(_2326.x, precise::min(_2326.y, _2326.z));
            float _2345;
            if (_2337 < 0.07999999821186065673828125)
            {
                _2345 = _2337 - ((6.25 * _2337) * _2337);
            }
            else
            {
                _2345 = 0.039999999105930328369140625;
            }
            float3 _2347 = _2326 - float3(_2345);
            float _2352 = precise::max(_2347.x, precise::max(_2347.y, _2347.z));
            if (_2352 < 0.7599999904632568359375)
            {
                _2369 = _2347;
                break;
            }
            float _2358 = 1.0 - (0.0576000027358531951904296875 / (_2352 + (-0.519999980926513671875)));
            _2369 = mix(_2347 * (_2358 / _2352), float3(1.0) * _2358, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2352 - _2358)) + 1.0))));
            break;
        } while(false);
        _2385 = _2369;
    }
    else
    {
        float3 _2384;
        if (Frame.frameFlags.y == 1u)
        {
            float3 _2373 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2326;
            _2384 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2373 * (_2373 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2373 * ((_2373 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
        }
        else
        {
            _2384 = _2326;
        }
        _2385 = _2384;
    }
    float3 _2390;
    if (Frame.frameFlags.x != 0u)
    {
        _2390 = powr(_2385, float3(0.454545438289642333984375));
    }
    else
    {
        _2390 = _2385;
    }
    out.out_var_SV_Target0 = float4(_2390, _2319.w);
    return out;
}

