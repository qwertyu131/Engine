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

constant float4 _271 = {};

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
    float4 _2409;
    do
    {
        float2 _294 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _309 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _294) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _294) + Material.uvTransform[1u].z));
        float4 _311 = (Material.baseColorFactor * _309) * in.in_var_COLOR0;
        float4 _318;
        if (Material.materialFlags.x == 0u)
        {
            float4 _317 = _311;
            _317.w = 1.0;
            _318 = _317;
        }
        else
        {
            _318 = _311;
        }
        float3 _322 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _323 = fast::normalize(_322);
        float3 _324 = fast::normalize(in.in_var_TANGENT);
        float3 _325 = fast::normalize(in.in_var_BINORMAL);
        float3 _326 = fast::normalize(in.in_var_NORMAL);
        float3 _327 = dfdx(in.in_var_WORLD_POSITION);
        float3 _328 = dfdy(in.in_var_WORLD_POSITION);
        float3 _329 = cross(_327, _328);
        float3 _347;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _346;
            if (dot(_329, _329) > 1.0000000031710768509710513471353e-30)
            {
                float3 _338 = fast::normalize(_329);
                float3 _345;
                if (dot(_338, _322) < 0.0)
                {
                    _345 = -_338;
                }
                else
                {
                    _345 = _338;
                }
                _346 = _345;
            }
            else
            {
                _346 = _326;
            }
            _347 = _346;
        }
        else
        {
            _347 = _326;
        }
        float3 _354;
        float3 _355;
        float3 _356;
        if (!gl_FrontFacing)
        {
            _354 = -_325;
            _355 = -_324;
            _356 = -_347;
        }
        else
        {
            _354 = _325;
            _355 = _324;
            _356 = _347;
        }
        float2 _363 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _378 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _363) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _363) + Material.uvTransform[5u].z));
        bool _387;
        if (Material.materialFlags.z != 0u)
        {
            _387 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _387 = false;
        }
        float3 _406;
        if (_387)
        {
            float3 _396 = fast::normalize(((_378.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _406 = fast::normalize(((_355 * _396.x) + (_354 * _396.y)) + (_356 * _396.z));
        }
        else
        {
            _406 = _356;
        }
        float2 _413 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _428 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _413) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _413) + Material.uvTransform[3u].z));
        float2 _445 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].x == 1u));
        float4 _460 = clearcoatTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[0u].xy, _445) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _445) + MaterialExt.uvTransformExt[1u].z));
        float2 _467 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].y == 1u));
        float4 _482 = clearcoatRoughnessTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[2u].xy, _467) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _467) + MaterialExt.uvTransformExt[3u].z));
        float2 _489 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].z == 1u));
        float4 _504 = clearcoatNormalTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[4u].xy, _489) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _489) + MaterialExt.uvTransformExt[5u].z));
        float2 _511 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].w == 1u));
        float4 _526 = sheenColorTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[6u].xy, _511) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _511) + MaterialExt.uvTransformExt[7u].z));
        float2 _533 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].x == 1u));
        float4 _548 = sheenRoughnessTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[8u].xy, _533) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _533) + MaterialExt.uvTransformExt[9u].z));
        float2 _555 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].y == 1u));
        float4 _570 = specularTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[10u].xy, _555) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _555) + MaterialExt.uvTransformExt[11u].z));
        float2 _577 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].z == 1u));
        float4 _592 = specularColorTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[12u].xy, _577) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _577) + MaterialExt.uvTransformExt[13u].z));
        float2 _599 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].w == 1u));
        float4 _614 = iridescenceTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[14u].xy, _599) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _599) + MaterialExt.uvTransformExt[15u].z));
        float2 _621 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].x == 1u));
        float4 _636 = iridescenceThicknessTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[16u].xy, _621) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _621) + MaterialExt.uvTransformExt[17u].z));
        float2 _643 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].y == 1u));
        float4 _658 = anisotropyTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[18u].xy, _643) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _643) + MaterialExt.uvTransformExt[19u].z));
        float2 _665 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].z == 1u));
        float4 _680 = retroreflectionTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[28u].xy, _665) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _665) + MaterialExt.uvTransformExt[29u].z));
        float2 _687 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _702 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _687) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _687) + Material.uvTransform[7u].z));
        float _719;
        float3 _720;
        if (Material.materialFlags2.x != 0u)
        {
            _719 = Material.extParams0.y;
            _720 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _719 = 1.5;
            _720 = float3(0.039999999105930328369140625);
        }
        bool _722 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _746;
        float3 _747;
        if (_722)
        {
            float3 _738;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _738 = MaterialExt.sheen.xyz * _526.xyz;
            }
            else
            {
                _738 = MaterialExt.sheen.xyz;
            }
            float _745;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _745 = MaterialExt.sheen.w * _548.w;
            }
            else
            {
                _745 = MaterialExt.sheen.w;
            }
            _746 = _745;
            _747 = _738;
        }
        else
        {
            _746 = 0.0;
            _747 = float3(0.0);
        }
        bool _749 = (MaterialExt.extFlags.x & 1u) != 0u;
        float3 _806;
        float _807;
        float3 _808;
        float _809;
        if (_749)
        {
            float _770;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _770 = MaterialExt.clearcoat.x * _460.x;
            }
            else
            {
                _770 = MaterialExt.clearcoat.x;
            }
            float _777;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _777 = MaterialExt.clearcoat.y * _482.y;
            }
            else
            {
                _777 = MaterialExt.clearcoat.y;
            }
            float3 _804;
            do
            {
                bool _785;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _785 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _785 = false;
                }
                if (_785)
                {
                    float3 _795 = fast::normalize(((_504.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _804 = ((_355 * _795.x) + (_354 * _795.y)) + (_356 * _795.z);
                    break;
                }
                _804 = _356;
                break;
            } while(false);
            _806 = float3(powr((_719 - 1.0) / (_719 + 1.0), 2.0));
            _807 = _770;
            _808 = _804;
            _809 = fast::clamp(_777, 0.0, 1.0);
        }
        else
        {
            _806 = float3(0.0);
            _807 = 0.0;
            _808 = _356;
            _809 = 0.0;
        }
        float3 _841;
        float3 _842;
        float _843;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _822;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _821 = float4(1.0);
                _821.w = _570.w;
                _822 = _821;
            }
            else
            {
                _822 = float4(1.0);
            }
            float4 _828;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _828 = float4(_592.x, _592.y, _592.z, _822.w);
            }
            else
            {
                _828 = _822;
            }
            float _839 = MaterialExt.specular.w * _828.w;
            _841 = precise::min((_720 * MaterialExt.specular.xyz) * _828.xyz, float3(1.0));
            _842 = float3(_839);
            _843 = _839;
        }
        else
        {
            _841 = _720;
            _842 = float3(1.0);
            _843 = 1.0;
        }
        bool _845 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _872;
        float _873;
        float _874;
        if (_845)
        {
            float _862;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _862 = MaterialExt.iridescence.x * _614.x;
            }
            else
            {
                _862 = MaterialExt.iridescence.x;
            }
            float _871;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _871 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _636.y);
            }
            else
            {
                _871 = MaterialExt.iridescence.w;
            }
            _872 = _862;
            _873 = MaterialExt.iridescence.y;
            _874 = _871;
        }
        else
        {
            _872 = 0.0;
            _873 = 1.2999999523162841796875;
            _874 = 0.0;
        }
        bool _876 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _918;
        float3 _919;
        float _920;
        if (_876)
        {
            float2 _889;
            float _890;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _889 = (_658.xy * 2.0) - float2(1.0);
                _890 = _658.z;
            }
            else
            {
                _889 = float2(1.0, 0.0);
                _890 = 1.0;
            }
            float _893 = cos(MaterialExt.anisotropy.y);
            float _894 = sin(MaterialExt.anisotropy.y);
            float3 _904 = fast::normalize(float3((_893 * _889.x) - (_894 * _889.y), (_894 * _889.x) + (_893 * _889.y), 0.0));
            float3 _912 = ((_355 * _904.x) + (_354 * _904.y)) + (_406 * _904.z);
            _918 = _912;
            _919 = cross(_356, _912);
            _920 = fast::clamp(MaterialExt.anisotropy.x * _890, 0.0, 1.0);
        }
        else
        {
            _918 = _355;
            _919 = _354;
            _920 = 0.0;
        }
        float _936;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _935;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _935 = MaterialExt.retroreflection.x * _680.x;
            }
            else
            {
                _935 = MaterialExt.retroreflection.x;
            }
            _936 = _935;
        }
        else
        {
            _936 = 0.0;
        }
        float _937 = fast::clamp(fast::clamp(Material.pbrParams.y * _428.y, 0.0, 1.0), 0.0, 1.0);
        float _939 = _937 * _937;
        float _940 = dot(_406, _323);
        float _941 = fast::clamp(_940, 0.0, 1.0);
        float3 _1215;
        float3 _1216;
        float _1217;
        if (_845)
        {
            float _947;
            float _953;
            bool _954;
            float3 _1082;
            do
            {
                _947 = mix(1.0, _873, smoothstep(0.0, 0.02999999932944774627685546875, _874));
                _953 = 1.0 - ((1.0 / (_947 * _947)) * (1.0 - (_941 * _941)));
                _954 = _953 < 0.0;
                if (_954)
                {
                    _1082 = float3(1.0);
                    break;
                }
                float _957 = sqrt(_953);
                float _960 = (_947 - 1.0) / (_947 + 1.0);
                float _961 = _960 * _960;
                float _963 = fast::clamp(1.0 - _941, 0.0, 1.0);
                float _964 = _963 * _963;
                float _969 = _961 + ((1.0 - _961) * ((_963 * _964) * _964));
                float _970 = 1.0 - _969;
                bool _971 = _947 < 1.0;
                float _973 = 0.0;
                float _974 = 3.1415927410125732421875;
                float3 _977 = sqrt(fast::clamp(_841, float3(0.0), float3(0.99989998340606689453125)));
                float3 _980 = (float3(1.0) + _977) / (float3(1.0) - _977);
                float3 _981 = float3(_947);
                float3 _984 = (_980 - _981) / (_980 + _981);
                float3 _985 = _984 * _984;
                float _987 = fast::clamp(1.0 - _957, 0.0, 1.0);
                float _988 = _987 * _987;
                float3 _993 = _985 + ((float3(1.0) - _985) * ((_987 * _988) * _988));
                float3 _997 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_980.x < _947));
                float3 _1003;
                if (_980.y < _947)
                {
                    float3 _1002 = _997;
                    _1002.y = 3.1415927410125732421875;
                    _1003 = _1002;
                }
                else
                {
                    _1003 = _997;
                }
                float3 _1009;
                if (_980.z < _947)
                {
                    float3 _1008 = _1003;
                    _1008.z = 3.1415927410125732421875;
                    _1009 = _1008;
                }
                else
                {
                    _1009 = _1003;
                }
                float _1012 = ((2.0 * _947) * _874) * _957;
                float3 _1014 = float3(_971 ? 0.0 : 3.1415927410125732421875) + _1009;
                float3 _1016 = fast::clamp(_993 * _969, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1017 = sqrt(_1016);
                float3 _1021 = (_993 * (_970 * _970)) / (float3(1.0) - _1016);
                float3 _1026 = (_1021 - float3(_970)) * _1017;
                float3 _1027 = _1014 * 1.0;
                float _1033 = _1012 * _1012;
                float3 _1037 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1012 * 6.2831850833333646733080968260765e-09)) + _1027)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1033 * (-3.9478415652677374052086090028268e-17)));
                _1037.x = _1037.x + ((1.6440829142538859741762280464172e-08 * cos((_1012 * 0.014073706232011318206787109375) + _1027.x)) * exp(_1033 * (-1.7876617164347408106550574302673e-07)));
                float3 _1055 = _1014 * 2.0;
                float3 _1064 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1012 * 1.2566370166666729346616193652153e-08)) + _1055)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1033 * (-1.5791366261070949620834436011307e-16)));
                _1064.x = _1064.x + ((1.6440829142538859741762280464172e-08 * cos((_1012 * 0.02814741246402263641357421875) + _1055.x)) * exp(_1033 * (-7.1506468657389632426202297210693e-07)));
                _1082 = precise::max(((float3(_969) + _1021) + (_1026 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1037 * float3(9358914.0))) * 2.0))) + ((_1026 * _1017) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1064 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1212;
            do
            {
                if (_954)
                {
                    _1212 = float3(1.0);
                    break;
                }
                float _1087 = sqrt(_953);
                float _1090 = (_947 - 1.0) / (_947 + 1.0);
                float _1091 = _1090 * _1090;
                float _1093 = fast::clamp(1.0 - _941, 0.0, 1.0);
                float _1094 = _1093 * _1093;
                float _1099 = _1091 + ((1.0 - _1091) * ((_1093 * _1094) * _1094));
                float _1100 = 1.0 - _1099;
                bool _1101 = _947 < 1.0;
                float _1103 = 0.0;
                float _1104 = 3.1415927410125732421875;
                float3 _1107 = sqrt(fast::clamp(_318.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1110 = (float3(1.0) + _1107) / (float3(1.0) - _1107);
                float3 _1111 = float3(_947);
                float3 _1114 = (_1110 - _1111) / (_1110 + _1111);
                float3 _1115 = _1114 * _1114;
                float _1117 = fast::clamp(1.0 - _1087, 0.0, 1.0);
                float _1118 = _1117 * _1117;
                float3 _1123 = _1115 + ((float3(1.0) - _1115) * ((_1117 * _1118) * _1118));
                float3 _1127 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1110.x < _947));
                float3 _1133;
                if (_1110.y < _947)
                {
                    float3 _1132 = _1127;
                    _1132.y = 3.1415927410125732421875;
                    _1133 = _1132;
                }
                else
                {
                    _1133 = _1127;
                }
                float3 _1139;
                if (_1110.z < _947)
                {
                    float3 _1138 = _1133;
                    _1138.z = 3.1415927410125732421875;
                    _1139 = _1138;
                }
                else
                {
                    _1139 = _1133;
                }
                float _1142 = ((2.0 * _947) * _874) * _1087;
                float3 _1144 = float3(_1101 ? 0.0 : 3.1415927410125732421875) + _1139;
                float3 _1146 = fast::clamp(_1123 * _1099, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1147 = sqrt(_1146);
                float3 _1151 = (_1123 * (_1100 * _1100)) / (float3(1.0) - _1146);
                float3 _1156 = (_1151 - float3(_1100)) * _1147;
                float3 _1157 = _1144 * 1.0;
                float _1163 = _1142 * _1142;
                float3 _1167 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1142 * 6.2831850833333646733080968260765e-09)) + _1157)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1163 * (-3.9478415652677374052086090028268e-17)));
                _1167.x = _1167.x + ((1.6440829142538859741762280464172e-08 * cos((_1142 * 0.014073706232011318206787109375) + _1157.x)) * exp(_1163 * (-1.7876617164347408106550574302673e-07)));
                float3 _1185 = _1144 * 2.0;
                float3 _1194 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1142 * 1.2566370166666729346616193652153e-08)) + _1185)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1163 * (-1.5791366261070949620834436011307e-16)));
                _1194.x = _1194.x + ((1.6440829142538859741762280464172e-08 * cos((_1142 * 0.02814741246402263641357421875) + _1185.x)) * exp(_1163 * (-7.1506468657389632426202297210693e-07)));
                _1212 = precise::max(((float3(_1099) + _1151) + (_1156 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1167 * float3(9358914.0))) * 2.0))) + ((_1156 * _1147) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1194 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1215 = _1212;
            _1216 = _1082;
            _1217 = (_874 == 0.0) ? 0.0 : _872;
        }
        else
        {
            _1215 = float3(0.0);
            _1216 = float3(0.0);
            _1217 = _872;
        }
        float3 _1228;
        if (_749)
        {
            _1228 = _806 + ((float3(1.0) - _806) * powr(fast::clamp(1.0 - fast::clamp(dot(_808, _323), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1228 = float3(0.0);
        }
        float3x3 _1240 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _1243 = irradianceEnvTexture.sample(envSampler, (_406 * _1240));
        float3 _1248 = (_1243.xyz * Frame.iblParams.y) * _318.xyz;
        float2 _1250 = fast::clamp(float2(_941, _937), float2(0.0), float2(1.0));
        float4 _1254 = brdfLutTexture.sample(brdfLutSampler, _1250);
        float _1255 = 1.0 - _937;
        float3 _1256 = float3(_1255);
        float _1259 = 1.0 - _941;
        float _1260 = powr(_1259, 5.0);
        float _1263 = _1254.x;
        float _1265 = _1254.y;
        float3 _1268 = (((_318.xyz + ((precise::max(_1256, _318.xyz) - _318.xyz) * _1260)) * _1263) + float3(_1265)) * 1.0;
        float _1270 = 1.0 - (_1263 + _1265);
        float3 _1271 = float3(1.0) - _318.xyz;
        float3 _1274 = (_318.xyz + (_1271 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1280 = _1268 + (((_1268 * _1270) * _1274) / (float3(1.0) - (_1274 * _1270)));
        float4 _1284 = brdfLutTexture.sample(brdfLutSampler, _1250);
        float _1289 = _1284.x;
        float _1291 = _1284.y;
        float3 _1294 = (((_841 + ((precise::max(_1256, _841) - _841) * _1260)) * _1289) + float3(_1291)) * _843;
        float _1296 = 1.0 - (_1289 + _1291);
        float3 _1300 = (_841 + ((float3(1.0) - _841) * float3(0.0476190485060214996337890625))) * _843;
        float3 _1306 = _1294 + (((_1294 * _1296) * _1300) / (float3(1.0) - (_1300 * _1296)));
        float3 _1350;
        if (_876)
        {
            float _1313 = 1.0 - (_920 * _1255);
            _1350 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_323, fast::normalize(mix(cross(cross(_919, _323), _919), _406, float3(((_1313 * _1313) * _1313) * _1313))))) * _1240), level(_937 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1350 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_323, _406)) * _1240), level(_937 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _1351 = _1280 * _1350;
        float3 _1352 = mix(_1248, _1350, _1306);
        float3 _1368;
        float3 _1369;
        if (_845)
        {
            float3 _1356 = float3(_1217);
            _1368 = mix(_1352, (_1248 * (1.0 - precise::max(_1216.x, precise::max(_1216.y, _1216.z)))) + (_1216 * _1350), _1356);
            _1369 = mix(_1351, _1350 * _1215, _1356);
        }
        else
        {
            _1368 = _1352;
            _1369 = _1351;
        }
        bool _1370 = _936 != 0.0;
        float3 _1442;
        float3 _1443;
        if (_1370)
        {
            float3 _1375 = ((_406 * 2.0) * _940) - _323;
            float3 _1419;
            if (_876)
            {
                float _1382 = 1.0 - (_920 * _1255);
                _1419 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1375, fast::normalize(mix(cross(cross(_919, _1375), _919), _406, float3(((_1382 * _1382) * _1382) * _1382))))) * _1240), level(_937 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _1419 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1375, _406)) * _1240), level(_937 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _1420 = _1280 * _1419;
            float3 _1421 = mix(_1248, _1419, _1306);
            float3 _1437;
            float3 _1438;
            if (_845)
            {
                float3 _1425 = float3(_1217);
                _1437 = mix(_1421, (_1248 * (1.0 - precise::max(_1216.x, precise::max(_1216.y, _1216.z)))) + (_1216 * _1419), _1425);
                _1438 = mix(_1420, _1419 * _1215, _1425);
            }
            else
            {
                _1437 = _1421;
                _1438 = _1420;
            }
            float3 _1439 = float3(_936);
            _1442 = mix(_1369, _1438, _1439);
            _1443 = mix(_1368, _1437, _1439);
        }
        else
        {
            _1442 = _1369;
            _1443 = _1368;
        }
        float3 _1461;
        if (_749)
        {
            _1461 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_323, _808)) * _1240), level(_809 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1461 = float3(0.0);
        }
        float _1500;
        float3 _1501;
        if (_722)
        {
            float2 _1471 = float2(_941, _746);
            _1500 = 1.0 - (precise::max(precise::max(_747.x, _747.y), _747.z) * sheenELutTexture.sample(brdfLutSampler, _1471, level(0.0)).x);
            _1501 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_323, _406)) * _1240), level(_746 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _747) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_1471, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _1500 = 1.0;
            _1501 = float3(0.0);
        }
        float3 _1502 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _428.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1506 = _1228 * (_749 ? _807 : 0.0);
        float3 _1513 = mix(_1501 + (mix(_1443, _1442, _1502) * _1500), _1461, _1506) * (1.0 + (Material.pbrParams.w * (_702.x - 1.0)));
        float3 _2272;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _1521 = ((_406 * 2.0) * _940) - _323;
            uint _1522 = min(Lights.lightInfo.x, 64u);
            float3 _1524;
            _1524 = float3(0.0);
            float3 _1525;
            for (uint _1527 = 0u; _1527 < _1522; _1524 = _1525, _1527++)
            {
                uint _1532 = 4u * _1527;
                uint _1535 = _1532 + 2u;
                uint _1538 = _1532 + 3u;
                float3 _1550;
                if (uint(Lights.lights[_1538].y) != 0u)
                {
                    _1550 = Lights.lights[_1535].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1550 = -Lights.lights[_1532].xyz;
                }
                float3 _1551 = fast::normalize(_1550);
                float3 _1553 = fast::normalize(_1551 + _323);
                float _1555 = fast::clamp(dot(_406, _1551), 0.0, 1.0);
                float _1556 = dot(_406, _1553);
                float _1557 = fast::clamp(_1556, 0.0, 1.0);
                uint _1558 = _1532 + 1u;
                uint _1564 = uint(Lights.lights[_1538].y);
                float _1585;
                if (_1564 != 0u)
                {
                    float _1569 = length(_1550);
                    float _1584;
                    do
                    {
                        if (Lights.lights[_1532].w <= 0.0)
                        {
                            _1584 = 1.0 / powr(_1569, 2.0);
                            break;
                        }
                        _1584 = precise::max(precise::min(1.0 - powr(_1569 / Lights.lights[_1532].w, 4.0), 1.0), 0.0) / powr(_1569, 2.0);
                        break;
                    } while(false);
                    _1585 = _1584;
                }
                else
                {
                    _1585 = 1.0;
                }
                float _1609;
                if (_1564 == 2u)
                {
                    float _1608;
                    do
                    {
                        float _1597 = dot(fast::normalize(Lights.lights[_1532].xyz), fast::normalize(-_1550));
                        if (_1597 > Lights.lights[_1538].x)
                        {
                            if (_1597 < Lights.lights[_1535].w)
                            {
                                float _1606 = (_1597 - Lights.lights[_1538].x) / (Lights.lights[_1535].w - Lights.lights[_1538].x);
                                _1608 = _1606 * _1606;
                                break;
                            }
                            _1608 = 1.0;
                            break;
                        }
                        _1608 = 0.0;
                        break;
                    } while(false);
                    _1609 = _1608;
                }
                else
                {
                    _1609 = 1.0;
                }
                float3 _1614 = Lights.lights[_1558].xyz * ((_1585 * _1609) * Lights.lights[_1558].w);
                float3 _1615 = _1614 * _1555;
                float3 _1617 = _1615 * (_318.xyz * float3(0.3183098733425140380859375));
                float3 _1620 = _841 * _843;
                float3 _1622 = _842 - _1620;
                float _1625 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_323, _1553), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _1632 = Lights.lightInfo.y != 0u;
                float3 _1705;
                if (_1632)
                {
                    float3 _1704;
                    if (_876)
                    {
                        float _1639 = mix(_939, 1.0, _920 * _920);
                        float _1640 = fast::clamp(_939, 0.001000000047497451305389404296875, 1.0);
                        float _1661 = _1639 * _1640;
                        float3 _1665 = float3(_1640 * dot(_918, _1553), _1639 * dot(_919, _1553), _1661 * fast::clamp(_1556, 0.001000000047497451305389404296875, 1.0));
                        float _1667 = _1661 / dot(_1665, _1665);
                        _1704 = _1615 * float3(fast::clamp(0.5 / ((_1555 * length(float3(_1639 * dot(_918, _323), _1640 * dot(_919, _323), _940))) + (_940 * length(float3(_1639 * dot(_918, _1551), _1640 * dot(_919, _1551), _1555)))), 0.0, 1.0) * (((_1661 * _1667) * _1667) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _1676;
                        float _1693;
                        do
                        {
                            _1676 = _939 * _939;
                            float _1678 = 1.0 - _1676;
                            float _1688 = (_1555 * sqrt(((_941 * _941) * _1678) + _1676)) + (_941 * sqrt(((_1555 * _1555) * _1678) + _1676));
                            if (_1688 > 0.0)
                            {
                                _1693 = 0.5 / _1688;
                                break;
                            }
                            _1693 = 0.0;
                            break;
                        } while(false);
                        float _1697 = ((_1557 * _1557) * (_1676 - 1.0)) + 1.0;
                        _1704 = _1615 * float3(_1693 * (_1676 / ((3.1415927410125732421875 * _1697) * _1697)));
                    }
                    _1705 = _1704;
                }
                else
                {
                    _1705 = float3(0.0);
                }
                float3 _1706 = (_318.xyz + (_1271 * _1625)) * _1705;
                float3 _1707 = mix(_1617, _1705, _1620 + (_1622 * _1625));
                float3 _1723;
                float3 _1724;
                if (_845)
                {
                    float3 _1711 = float3(_1217);
                    _1723 = mix(_1707, (_1617 * (1.0 - precise::max(_1216.x, precise::max(_1216.y, _1216.z)))) + (_1216 * _1705), _1711);
                    _1724 = mix(_1706, _1705 * _1215, _1711);
                }
                else
                {
                    _1723 = _1707;
                    _1724 = _1706;
                }
                float3 _1838;
                float3 _1839;
                if (_1370)
                {
                    float3 _1728 = fast::normalize(_1551 + _1521);
                    float _1729 = dot(_406, _1521);
                    float _1730 = fast::clamp(_1729, 0.0, 1.0);
                    float _1731 = dot(_406, _1728);
                    float _1732 = fast::clamp(_1731, 0.0, 1.0);
                    float _1738 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_1521, _1728), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _1815;
                    if (_1632)
                    {
                        float3 _1814;
                        if (_876)
                        {
                            float _1749 = mix(_939, 1.0, _920 * _920);
                            float _1750 = fast::clamp(_939, 0.001000000047497451305389404296875, 1.0);
                            float _1771 = _1749 * _1750;
                            float3 _1775 = float3(_1750 * dot(_918, _1728), _1749 * dot(_919, _1728), _1771 * fast::clamp(_1731, 0.001000000047497451305389404296875, 1.0));
                            float _1777 = _1771 / dot(_1775, _1775);
                            _1814 = _1615 * float3(fast::clamp(0.5 / ((_1555 * length(float3(_1749 * dot(_918, _1521), _1750 * dot(_919, _1521), _1729))) + (_1729 * length(float3(_1749 * dot(_918, _1551), _1750 * dot(_919, _1551), _1555)))), 0.0, 1.0) * (((_1771 * _1777) * _1777) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _1786;
                            float _1803;
                            do
                            {
                                _1786 = _939 * _939;
                                float _1788 = 1.0 - _1786;
                                float _1798 = (_1555 * sqrt(((_1730 * _1730) * _1788) + _1786)) + (_1730 * sqrt(((_1555 * _1555) * _1788) + _1786));
                                if (_1798 > 0.0)
                                {
                                    _1803 = 0.5 / _1798;
                                    break;
                                }
                                _1803 = 0.0;
                                break;
                            } while(false);
                            float _1807 = ((_1732 * _1732) * (_1786 - 1.0)) + 1.0;
                            _1814 = _1615 * float3(_1803 * (_1786 / ((3.1415927410125732421875 * _1807) * _1807)));
                        }
                        _1815 = _1814;
                    }
                    else
                    {
                        _1815 = float3(0.0);
                    }
                    float3 _1816 = (_318.xyz + (_1271 * _1738)) * _1815;
                    float3 _1817 = mix(_1617, _1815, _1620 + (_1622 * _1738));
                    float3 _1833;
                    float3 _1834;
                    if (_845)
                    {
                        float3 _1821 = float3(_1217);
                        _1833 = mix(_1817, (_1617 * (1.0 - precise::max(_1216.x, precise::max(_1216.y, _1216.z)))) + (_1216 * _1815), _1821);
                        _1834 = mix(_1816, _1815 * _1215, _1821);
                    }
                    else
                    {
                        _1833 = _1817;
                        _1834 = _1816;
                    }
                    float3 _1835 = float3(_936);
                    _1838 = mix(_1724, _1834, _1835);
                    _1839 = mix(_1723, _1833, _1835);
                }
                else
                {
                    _1838 = _1724;
                    _1839 = _1723;
                }
                float3 _1880;
                if (_749)
                {
                    float _1851;
                    float _1843 = fast::clamp(dot(_808, _1551), 0.0, 1.0);
                    float _1845 = fast::clamp(dot(_808, _323), 0.0, 1.0);
                    float _1847 = fast::clamp(dot(_808, _1553), 0.0, 1.0);
                    float _1848 = _809 * _809;
                    float _1868;
                    do
                    {
                        _1851 = _1848 * _1848;
                        float _1853 = 1.0 - _1851;
                        float _1863 = (_1843 * sqrt(((_1845 * _1845) * _1853) + _1851)) + (_1845 * sqrt(((_1843 * _1843) * _1853) + _1851));
                        if (_1863 > 0.0)
                        {
                            _1868 = 0.5 / _1863;
                            break;
                        }
                        _1868 = 0.0;
                        break;
                    } while(false);
                    float _1872 = ((_1847 * _1847) * (_1851 - 1.0)) + 1.0;
                    _1880 = _1614 * (float3(_1868 * (_1851 / ((3.1415927410125732421875 * _1872) * _1872))) * _1843);
                }
                else
                {
                    _1880 = float3(0.0);
                }
                float _2019;
                float3 _2020;
                if (_722)
                {
                    float _1883 = precise::max(_746, 9.9999999747524270787835121154785e-07);
                    float _1884 = _1883 * _1883;
                    float _1938;
                    do
                    {
                        if (abs(_941) < 0.5)
                        {
                            float _1899 = 1.0 - _1884;
                            float _1900 = _1899 * _1899;
                            _1938 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _1900) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _1900) * powr(_941, mix(0.1982299983501434326171875, 0.1680099964141845703125, _1900))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _1900) * _941)) + mix(-4.320539951324462890625, -4.859670162200927734375, _1900));
                            break;
                        }
                        float _1914 = 1.0 - _1884;
                        float _1915 = _1914 * _1914;
                        float _1916 = mix(21.5473003387451171875, 25.3244991302490234375, _1915);
                        float _1917 = mix(3.8298699855804443359375, 3.3243501186370849609375, _1915);
                        float _1918 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _1915);
                        float _1919 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _1915);
                        float _1920 = mix(-4.320539951324462890625, -4.859670162200927734375, _1915);
                        _1938 = exp((2.0 * (((_1916 / (1.0 + (_1917 * powr(0.5, _1918)))) + (_1919 * 0.5)) + _1920)) - (((_1916 / (1.0 + (_1917 * powr(_1259, _1918)))) + (_1919 * _1259)) + _1920));
                        break;
                    } while(false);
                    float _1986;
                    do
                    {
                        if (abs(_1555) < 0.5)
                        {
                            float _1946 = 1.0 - _1884;
                            float _1947 = _1946 * _1946;
                            _1986 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _1947) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _1947) * powr(_1555, mix(0.1982299983501434326171875, 0.1680099964141845703125, _1947))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _1947) * _1555)) + mix(-4.320539951324462890625, -4.859670162200927734375, _1947));
                            break;
                        }
                        float _1961 = 1.0 - _1884;
                        float _1962 = _1961 * _1961;
                        float _1963 = mix(21.5473003387451171875, 25.3244991302490234375, _1962);
                        float _1964 = mix(3.8298699855804443359375, 3.3243501186370849609375, _1962);
                        float _1965 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _1962);
                        float _1966 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _1962);
                        float _1967 = mix(-4.320539951324462890625, -4.859670162200927734375, _1962);
                        float _1976 = 1.0 - _1555;
                        _1986 = exp((2.0 * (((_1963 / (1.0 + (_1964 * powr(0.5, _1965)))) + (_1966 * 0.5)) + _1967)) - (((_1963 / (1.0 + (_1964 * powr(_1976, _1965)))) + (_1966 * _1976)) + _1967));
                        break;
                    } while(false);
                    float _2001 = precise::max(precise::max(_747.x, _747.y), _747.z);
                    _2019 = precise::min(1.0 - (_2001 * sheenELutTexture.sample(brdfLutSampler, float2(_941, _746), level(0.0)).x), 1.0 - (_2001 * sheenELutTexture.sample(brdfLutSampler, float2(_1555, _746), level(0.0)).x));
                    _2020 = _1614 * (((_747 * (((2.0 + (1.0 / _1884)) * powr(1.0 - (_1557 * _1557), 0.5 / _1884)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _1938) + _1986) * ((4.0 * _941) * _1555)), 0.0, 1.0)) * _1555);
                }
                else
                {
                    _2019 = 1.0;
                    _2020 = float3(0.0);
                }
                uint _2028 = uint(precise::max(Lights.lights[_1538].z, 0.0));
                uint _2031 = uint(precise::max(Lights.lights[_1538].w, 1.0));
                bool _2032 = Lights.lights[_1538].z >= 0.0;
                uint _2099;
                bool _2100;
                if (_1564 == 0u)
                {
                    float _2041 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2043;
                    bool _2046;
                    _2043 = _2028;
                    _2046 = false;
                    bool _2047;
                    uint _2044;
                    for (uint _2048 = 0u; _2048 < _2031; _2043 = _2044, _2046 = _2047, _2048++)
                    {
                        bool _2053 = !_2046;
                        bool _2060;
                        if (_2053)
                        {
                            _2060 = _2041 <= Shadows.shadowRects[_2028 + _2048].w;
                        }
                        else
                        {
                            _2060 = false;
                        }
                        if (_2060)
                        {
                            _2044 = _2028 + _2048;
                        }
                        else
                        {
                            _2044 = _2043;
                        }
                        _2047 = _2053 ? _2060 : true;
                    }
                    _2099 = _2043;
                    _2100 = _2032 ? _2046 : false;
                }
                else
                {
                    uint _2098;
                    if (_1564 == 1u)
                    {
                        float3 _2069 = in.in_var_WORLD_POSITION - Lights.lights[_1535].xyz;
                        float3 _2070 = abs(_2069);
                        float _2080 = _2070.x;
                        float _2081 = _2070.y;
                        bool _2087;
                        if (_2080 >= _2081)
                        {
                            _2087 = _2080 >= _2070.z;
                        }
                        else
                        {
                            _2087 = false;
                        }
                        uint _2094;
                        if (_2087)
                        {
                            _2094 = (_2069.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _2094 = (_2081 >= _2070.z) ? ((_2069.y >= 0.0) ? 2u : 3u) : ((_2069.z >= 0.0) ? 4u : 5u);
                        }
                        _2098 = _2028 + min(_2094, (_2031 - 1u));
                    }
                    else
                    {
                        _2098 = _2028;
                    }
                    _2099 = _2098;
                    _2100 = _2032;
                }
                float _2269;
                if (_2100)
                {
                    bool _2108 = Shadows.shadowParams[_2099].y > 0.5;
                    float _2118;
                    if (_2108)
                    {
                        _2118 = Shadows.shadowParams[_2099].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1535].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _2118 = Shadows.shadowParams[_2099].x;
                    }
                    float4 _2130 = Shadows.shadowMatrices[_2099] * float4(in.in_var_WORLD_POSITION + (_356 * (Lights.shadowInfo.x * _2118)), 1.0);
                    float _2132 = _2130.w;
                    float3 _2136 = _2130.xyz / float3(precise::max(abs(_2132), 9.9999996826552253889678874634872e-21));
                    bool _2142;
                    if (_2132 > 0.0)
                    {
                        _2142 = _2136.z >= 0.0;
                    }
                    else
                    {
                        _2142 = false;
                    }
                    bool _2147;
                    if (_2142)
                    {
                        _2147 = _2136.z <= 1.0;
                    }
                    else
                    {
                        _2147 = false;
                    }
                    bool _2153;
                    if (_2147)
                    {
                        _2153 = abs(_2136.x) <= 1.0;
                    }
                    else
                    {
                        _2153 = false;
                    }
                    bool _2159;
                    if (_2153)
                    {
                        _2159 = abs(_2136.y) <= 1.0;
                    }
                    else
                    {
                        _2159 = false;
                    }
                    float _2161 = fast::clamp(_2136.z, 0.0, 1.0);
                    float _2179;
                    do
                    {
                        if (_2108)
                        {
                            float _2168 = Shadows.shadowParams[_2099].z - Shadows.shadowParams[_2099].w;
                            _2179 = ((Shadows.shadowParams[_2099].z * Shadows.shadowParams[_2099].w) / _2168) / (_2161 + (Shadows.shadowParams[_2099].w / _2168));
                            break;
                        }
                        _2179 = Shadows.shadowParams[_2099].z + (_2161 * (Shadows.shadowParams[_2099].w - Shadows.shadowParams[_2099].z));
                        break;
                    } while(false);
                    float _2183 = _2179 - (Lights.shadowInfo.y * _2118);
                    int2 _2197 = int2(Shadows.shadowRects[_2099].xy);
                    int2 _2201 = (_2197 + int2(Shadows.shadowRects[_2099].zz)) - int2(1);
                    int2 _2204 = clamp(int2(floor(Shadows.shadowRects[_2099].xy + (float2(fast::clamp((_2136.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2136.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2099].z))), _2197, _2201);
                    int _2208 = int(Lights.lightInfo.z != 0u);
                    int _2209 = -_2208;
                    float _2211;
                    float _2214;
                    _2211 = 0.0;
                    _2214 = 0.0;
                    float _2212;
                    float _2215;
                    for (int _2216 = _2209; _2216 <= _2208; _2211 = _2212, _2214 = _2215, _2216++)
                    {
                        _2212 = _2211;
                        _2215 = _2214;
                        float _2222;
                        float _2224;
                        for (int _2225 = _2209; _2225 <= _2208; _2212 = _2222, _2215 = _2224, _2225++)
                        {
                            float4 _2242 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_2204 + int2(_2225, _2216), _2197, _2201)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _2243 = _2242.x;
                            float _2261;
                            do
                            {
                                if (_2108)
                                {
                                    float _2250 = Shadows.shadowParams[_2099].z - Shadows.shadowParams[_2099].w;
                                    _2261 = ((Shadows.shadowParams[_2099].z * Shadows.shadowParams[_2099].w) / _2250) / (_2243 + (Shadows.shadowParams[_2099].w / _2250));
                                    break;
                                }
                                _2261 = Shadows.shadowParams[_2099].z + (_2243 * (Shadows.shadowParams[_2099].w - Shadows.shadowParams[_2099].z));
                                break;
                            } while(false);
                            _2224 = _2215 + float(_2261 >= _2183);
                            _2222 = _2212 + 1.0;
                        }
                    }
                    float _2268;
                    if (_2159)
                    {
                        _2268 = _2214 / _2211;
                    }
                    else
                    {
                        _2268 = 1.0;
                    }
                    _2269 = _2268;
                }
                else
                {
                    _2269 = 1.0;
                }
                _1525 = _1524 + (mix(_2020 + (mix(_1839, _1838, _1502) * _2019), _1880, _1506) * _2269);
            }
            _2272 = _1513 + _1524;
        }
        else
        {
            _2272 = _1513;
        }
        float2 _2279 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2294 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2279) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2279) + Material.uvTransform[9u].z));
        float3 _2302 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2294.xyz;
        float3 _2311;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2311 = _2302 + _318.xyz;
        }
        else
        {
            _2311 = (_2302 * (float3(1.0) - _1506)) + _2272;
        }
        float4 _2322;
        if (Material.materialFlags.x == 1u)
        {
            if (_318.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2321;
            _2321.w = 1.0;
            _2322 = _2321;
        }
        else
        {
            _2322 = _318;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _2409 = float4(_2311, _2322.w);
            break;
        }
        float3 _2339 = _2311 * Frame.iblParams.x;
        float3 _2398;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2382;
            do
            {
                float _2350 = precise::min(_2339.x, precise::min(_2339.y, _2339.z));
                float _2358;
                if (_2350 < 0.07999999821186065673828125)
                {
                    _2358 = _2350 - ((6.25 * _2350) * _2350);
                }
                else
                {
                    _2358 = 0.039999999105930328369140625;
                }
                float3 _2360 = _2339 - float3(_2358);
                float _2365 = precise::max(_2360.x, precise::max(_2360.y, _2360.z));
                if (_2365 < 0.7599999904632568359375)
                {
                    _2382 = _2360;
                    break;
                }
                float _2371 = 1.0 - (0.0576000027358531951904296875 / (_2365 + (-0.519999980926513671875)));
                _2382 = mix(_2360 * (_2371 / _2365), float3(1.0) * _2371, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2365 - _2371)) + 1.0))));
                break;
            } while(false);
            _2398 = _2382;
        }
        else
        {
            float3 _2397;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2386 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2339;
                _2397 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2386 * (_2386 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2386 * ((_2386 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _2397 = _2339;
            }
            _2398 = _2397;
        }
        float3 _2403;
        if (Frame.frameFlags.x != 0u)
        {
            _2403 = powr(_2398, float3(0.454545438289642333984375));
        }
        else
        {
            _2403 = _2398;
        }
        _2409 = float4(_2403, _2322.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _2409;
    return out;
}

