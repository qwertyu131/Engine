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
    float4 uvTransformExt[28];
    uint4 texCoordSetsExt[4];
};

constant float4 _208 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], constant type_MaterialExt& MaterialExt [[buffer(4)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> baseColorTexture [[texture(7)]], texture2d<float> metallicRoughnessTexture [[texture(8)]], texture2d<float> normalTexture [[texture(9)]], texture2d<float> occlusionTexture [[texture(10)]], texture2d<float> emissiveTexture [[texture(11)]], texture2d<float> clearcoatTexture [[texture(12)]], texture2d<float> clearcoatRoughnessTexture [[texture(13)]], texture2d<float> clearcoatNormalTexture [[texture(14)]], texture2d<float> sheenColorTexture [[texture(15)]], texture2d<float> sheenRoughnessTexture [[texture(16)]], texture2d<float> specularTexture [[texture(17)]], texture2d<float> specularColorTexture [[texture(18)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler baseColorSampler [[sampler(3)]], sampler metallicRoughnessSampler [[sampler(4)]], sampler normalSampler [[sampler(5)]], sampler occlusionSampler [[sampler(6)]], sampler emissiveSampler [[sampler(7)]], sampler clearcoatSampler [[sampler(8)]], sampler sheenSampler [[sampler(9)]], sampler specularSampler [[sampler(10)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float2 _228 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
    float4 _243 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _228) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _228) + Material.uvTransform[1u].z));
    float4 _245 = (Material.baseColorFactor * _243) * in.in_var_COLOR0;
    float4 _252;
    if (Material.materialFlags.x == 0u)
    {
        float4 _251 = _245;
        _251.w = 1.0;
        _252 = _251;
    }
    else
    {
        _252 = _245;
    }
    float3 _256 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
    float3 _257 = fast::normalize(_256);
    float3 _258 = fast::normalize(in.in_var_TANGENT);
    float3 _259 = fast::normalize(in.in_var_BINORMAL);
    float3 _260 = fast::normalize(in.in_var_NORMAL);
    float3 _261 = dfdx(in.in_var_WORLD_POSITION);
    float3 _262 = dfdy(in.in_var_WORLD_POSITION);
    float3 _263 = cross(_261, _262);
    float3 _281;
    if ((in.in_var_DRAWFLAGS & 4u) != 0u)
    {
        float3 _280;
        if (dot(_263, _263) > 1.0000000031710768509710513471353e-30)
        {
            float3 _272 = fast::normalize(_263);
            float3 _279;
            if (dot(_272, _256) < 0.0)
            {
                _279 = -_272;
            }
            else
            {
                _279 = _272;
            }
            _280 = _279;
        }
        else
        {
            _280 = _260;
        }
        _281 = _280;
    }
    else
    {
        _281 = _260;
    }
    float3 _288;
    float3 _289;
    float3 _290;
    if (!gl_FrontFacing)
    {
        _288 = -_259;
        _289 = -_258;
        _290 = -_281;
    }
    else
    {
        _288 = _259;
        _289 = _258;
        _290 = _281;
    }
    float2 _297 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
    float4 _312 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _297) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _297) + Material.uvTransform[5u].z));
    bool _321;
    if (Material.materialFlags.z != 0u)
    {
        _321 = (in.in_var_DRAWFLAGS & 2u) == 0u;
    }
    else
    {
        _321 = false;
    }
    float3 _340;
    if (_321)
    {
        float3 _330 = fast::normalize(((_312.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
        _340 = fast::normalize(((_289 * _330.x) + (_288 * _330.y)) + (_290 * _330.z));
    }
    else
    {
        _340 = _290;
    }
    float2 _347 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
    float4 _362 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _347) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _347) + Material.uvTransform[3u].z));
    float2 _379 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].x == 1u));
    float4 _394 = clearcoatTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[0u].xy, _379) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _379) + MaterialExt.uvTransformExt[1u].z));
    float2 _401 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].y == 1u));
    float4 _416 = clearcoatRoughnessTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[2u].xy, _401) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _401) + MaterialExt.uvTransformExt[3u].z));
    float2 _423 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].z == 1u));
    float4 _438 = clearcoatNormalTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[4u].xy, _423) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _423) + MaterialExt.uvTransformExt[5u].z));
    float2 _445 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].w == 1u));
    float4 _460 = sheenColorTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[6u].xy, _445) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _445) + MaterialExt.uvTransformExt[7u].z));
    float2 _467 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].x == 1u));
    float4 _482 = sheenRoughnessTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[8u].xy, _467) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _467) + MaterialExt.uvTransformExt[9u].z));
    float2 _489 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].y == 1u));
    float4 _504 = specularTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[10u].xy, _489) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _489) + MaterialExt.uvTransformExt[11u].z));
    float2 _511 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].z == 1u));
    float4 _526 = specularColorTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[12u].xy, _511) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _511) + MaterialExt.uvTransformExt[13u].z));
    float2 _533 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
    float4 _548 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _533) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _533) + Material.uvTransform[7u].z));
    float _565;
    float3 _566;
    if (Material.materialFlags2.x != 0u)
    {
        _565 = Material.extParams0.y;
        _566 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
    }
    else
    {
        _565 = 1.5;
        _566 = float3(0.039999999105930328369140625);
    }
    bool _568 = (MaterialExt.extFlags.x & 2u) != 0u;
    float _592;
    float3 _593;
    if (_568)
    {
        float3 _584;
        if ((MaterialExt.extFlags.y & 8u) != 0u)
        {
            _584 = MaterialExt.sheen.xyz * _460.xyz;
        }
        else
        {
            _584 = MaterialExt.sheen.xyz;
        }
        float _591;
        if ((MaterialExt.extFlags.y & 16u) != 0u)
        {
            _591 = MaterialExt.sheen.w * _482.w;
        }
        else
        {
            _591 = MaterialExt.sheen.w;
        }
        _592 = _591;
        _593 = _584;
    }
    else
    {
        _592 = 0.0;
        _593 = float3(0.0);
    }
    bool _595 = (MaterialExt.extFlags.x & 1u) != 0u;
    float3 _652;
    float _653;
    float3 _654;
    float _655;
    if (_595)
    {
        float _616;
        if ((MaterialExt.extFlags.y & 1u) != 0u)
        {
            _616 = MaterialExt.clearcoat.x * _394.x;
        }
        else
        {
            _616 = MaterialExt.clearcoat.x;
        }
        float _623;
        if ((MaterialExt.extFlags.y & 2u) != 0u)
        {
            _623 = MaterialExt.clearcoat.y * _416.y;
        }
        else
        {
            _623 = MaterialExt.clearcoat.y;
        }
        float3 _650;
        do
        {
            bool _631;
            if ((MaterialExt.extFlags.y & 4u) != 0u)
            {
                _631 = (in.in_var_DRAWFLAGS & 2u) == 0u;
            }
            else
            {
                _631 = false;
            }
            if (_631)
            {
                float3 _641 = fast::normalize(((_438.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                _650 = ((_289 * _641.x) + (_288 * _641.y)) + (_290 * _641.z);
                break;
            }
            _650 = _290;
            break;
        } while(false);
        _652 = float3(powr((_565 - 1.0) / (_565 + 1.0), 2.0));
        _653 = _616;
        _654 = _650;
        _655 = fast::clamp(_623, 0.0, 1.0);
    }
    else
    {
        _652 = float3(0.0);
        _653 = 0.0;
        _654 = _290;
        _655 = 0.0;
    }
    float3 _687;
    float _688;
    float3 _689;
    if ((MaterialExt.extFlags.x & 4u) != 0u)
    {
        float4 _668;
        if ((MaterialExt.extFlags.y & 32u) != 0u)
        {
            float4 _667 = float4(1.0);
            _667.w = _504.w;
            _668 = _667;
        }
        else
        {
            _668 = float4(1.0);
        }
        float4 _674;
        if ((MaterialExt.extFlags.y & 64u) != 0u)
        {
            _674 = float4(_526.x, _526.y, _526.z, _668.w);
        }
        else
        {
            _674 = _668;
        }
        float _685 = MaterialExt.specular.w * _674.w;
        _687 = float3(_685);
        _688 = _685;
        _689 = precise::min((_566 * MaterialExt.specular.xyz) * _674.xyz, float3(1.0));
    }
    else
    {
        _687 = float3(1.0);
        _688 = 1.0;
        _689 = _566;
    }
    float _690 = fast::clamp(fast::clamp(Material.pbrParams.y * _362.y, 0.0, 1.0), 0.0, 1.0);
    float _692 = _690 * _690;
    float _694 = fast::clamp(dot(_340, _257), 0.0, 1.0);
    float3 _705;
    if (_595)
    {
        _705 = _652 + ((float3(1.0) - _652) * powr(fast::clamp(1.0 - fast::clamp(dot(_654, _257), 0.0, 1.0), 0.0, 1.0), 5.0));
    }
    else
    {
        _705 = float3(0.0);
    }
    float3x3 _717 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
    float4 _720 = irradianceEnvTexture.sample(envSampler, (_340 * _717));
    float _728 = Frame.iblParams.z - 1.0;
    float3 _730 = -_257;
    float3 _735 = fast::normalize(reflect(_730, _340)) * _717;
    float3 _740 = (specularEnvTexture.sample(envSampler, _735, level(_690 * _728)).xyz * Frame.iblParams.y).xyz;
    float2 _742 = fast::clamp(float2(_694, _690), float2(0.0), float2(1.0));
    float4 _746 = brdfLutTexture.sample(brdfLutSampler, _742);
    float3 _748 = float3(1.0 - _690);
    float _751 = 1.0 - _694;
    float _752 = powr(_751, 5.0);
    float _755 = _746.x;
    float _757 = _746.y;
    float3 _760 = (((_252.xyz + ((precise::max(_748, _252.xyz) - _252.xyz) * _752)) * _755) + float3(_757)) * 1.0;
    float _762 = 1.0 - (_755 + _757);
    float3 _763 = float3(1.0) - _252.xyz;
    float3 _766 = (_252.xyz + (_763 * float3(0.0476190485060214996337890625))) * 1.0;
    float4 _777 = brdfLutTexture.sample(brdfLutSampler, _742);
    float _782 = _777.x;
    float _784 = _777.y;
    float3 _787 = (((_689 + ((precise::max(_748, _689) - _689) * _752)) * _782) + float3(_784)) * _688;
    float _789 = 1.0 - (_782 + _784);
    float3 _793 = (_689 + ((float3(1.0) - _689) * float3(0.0476190485060214996337890625))) * _688;
    float3 _814;
    if (_595)
    {
        _814 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(_730, _654)) * _717), level(_655 * _728)).xyz * Frame.iblParams.y).xyz;
    }
    else
    {
        _814 = float3(0.0);
    }
    float _846;
    float3 _847;
    if (_568)
    {
        float2 _818 = float2(_694, _592);
        _846 = 1.0 - (precise::max(precise::max(_593.x, _593.y), _593.z) * sheenELutTexture.sample(brdfLutSampler, _818, level(0.0)).x);
        _847 = ((charlieEnvTexture.sample(envSampler, _735, level(_592 * _728)).xyz * Frame.iblParams.y).xyz * _593) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_818, float2(0.0), float2(1.0)), level(0.0)).z;
    }
    else
    {
        _846 = 1.0;
        _847 = float3(0.0);
    }
    float3 _848 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _362.z, 0.0, 1.0), 0.0, 1.0));
    float3 _852 = _705 * (_595 ? _653 : 0.0);
    float3 _859 = mix(_847 + (mix(mix((_720.xyz * Frame.iblParams.y) * _252.xyz, _740, _787 + (((_787 * _789) * _793) / (float3(1.0) - (_793 * _789)))), (_760 + (((_760 * _762) * _766) / (float3(1.0) - (_766 * _762)))) * _740, _848) * _846), _814, _852) * (1.0 + (Material.pbrParams.w * (_548.x - 1.0)));
    float3 _1443;
    if (Lights.lightInfo.x != 0u)
    {
        uint _865 = min(Lights.lightInfo.x, 64u);
        float3 _867;
        _867 = float3(0.0);
        float3 _868;
        for (uint _870 = 0u; _870 < _865; _867 = _868, _870++)
        {
            uint _875 = 4u * _870;
            uint _878 = _875 + 2u;
            uint _881 = _875 + 3u;
            float3 _893;
            if (uint(Lights.lights[_881].y) != 0u)
            {
                _893 = Lights.lights[_878].xyz - in.in_var_WORLD_POSITION;
            }
            else
            {
                _893 = -Lights.lights[_875].xyz;
            }
            float3 _894 = fast::normalize(_893);
            float3 _896 = fast::normalize(_894 + _257);
            float _898 = fast::clamp(dot(_340, _894), 0.0, 1.0);
            float _900 = fast::clamp(dot(_340, _896), 0.0, 1.0);
            float3 _903 = _689 * _688;
            float _908 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_257, _896), 0.0, 1.0)), 0.0, 1.0), 5.0);
            uint _913 = _875 + 1u;
            uint _919 = uint(Lights.lights[_881].y);
            float _940;
            if (_919 != 0u)
            {
                float _924 = length(_893);
                float _939;
                do
                {
                    if (Lights.lights[_875].w <= 0.0)
                    {
                        _939 = 1.0 / powr(_924, 2.0);
                        break;
                    }
                    _939 = precise::max(precise::min(1.0 - powr(_924 / Lights.lights[_875].w, 4.0), 1.0), 0.0) / powr(_924, 2.0);
                    break;
                } while(false);
                _940 = _939;
            }
            else
            {
                _940 = 1.0;
            }
            float _964;
            if (_919 == 2u)
            {
                float _963;
                do
                {
                    float _952 = dot(fast::normalize(Lights.lights[_875].xyz), fast::normalize(-_893));
                    if (_952 > Lights.lights[_881].x)
                    {
                        if (_952 < Lights.lights[_878].w)
                        {
                            float _961 = (_952 - Lights.lights[_881].x) / (Lights.lights[_878].w - Lights.lights[_881].x);
                            _963 = _961 * _961;
                            break;
                        }
                        _963 = 1.0;
                        break;
                    }
                    _963 = 0.0;
                    break;
                } while(false);
                _964 = _963;
            }
            else
            {
                _964 = 1.0;
            }
            float3 _969 = Lights.lights[_913].xyz * ((_940 * _964) * Lights.lights[_913].w);
            float3 _970 = _969 * _898;
            float3 _1008;
            if (Lights.lightInfo.y != 0u)
            {
                float _980;
                float _997;
                do
                {
                    _980 = _692 * _692;
                    float _982 = 1.0 - _980;
                    float _992 = (_898 * sqrt(((_694 * _694) * _982) + _980)) + (_694 * sqrt(((_898 * _898) * _982) + _980));
                    if (_992 > 0.0)
                    {
                        _997 = 0.5 / _992;
                        break;
                    }
                    _997 = 0.0;
                    break;
                } while(false);
                float _1001 = ((_900 * _900) * (_980 - 1.0)) + 1.0;
                _1008 = _970 * float3(_997 * (_980 / ((3.1415927410125732421875 * _1001) * _1001)));
            }
            else
            {
                _1008 = float3(0.0);
            }
            float3 _1051;
            if (_595)
            {
                float _1022;
                float _1014 = fast::clamp(dot(_654, _894), 0.0, 1.0);
                float _1016 = fast::clamp(dot(_654, _257), 0.0, 1.0);
                float _1018 = fast::clamp(dot(_654, _896), 0.0, 1.0);
                float _1019 = _655 * _655;
                float _1039;
                do
                {
                    _1022 = _1019 * _1019;
                    float _1024 = 1.0 - _1022;
                    float _1034 = (_1014 * sqrt(((_1016 * _1016) * _1024) + _1022)) + (_1016 * sqrt(((_1014 * _1014) * _1024) + _1022));
                    if (_1034 > 0.0)
                    {
                        _1039 = 0.5 / _1034;
                        break;
                    }
                    _1039 = 0.0;
                    break;
                } while(false);
                float _1043 = ((_1018 * _1018) * (_1022 - 1.0)) + 1.0;
                _1051 = _969 * (float3(_1039 * (_1022 / ((3.1415927410125732421875 * _1043) * _1043))) * _1014);
            }
            else
            {
                _1051 = float3(0.0);
            }
            float _1190;
            float3 _1191;
            if (_568)
            {
                float _1054 = precise::max(_592, 9.9999999747524270787835121154785e-07);
                float _1055 = _1054 * _1054;
                float _1109;
                do
                {
                    if (abs(_694) < 0.5)
                    {
                        float _1070 = 1.0 - _1055;
                        float _1071 = _1070 * _1070;
                        _1109 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _1071) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _1071) * powr(_694, mix(0.1982299983501434326171875, 0.1680099964141845703125, _1071))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _1071) * _694)) + mix(-4.320539951324462890625, -4.859670162200927734375, _1071));
                        break;
                    }
                    float _1085 = 1.0 - _1055;
                    float _1086 = _1085 * _1085;
                    float _1087 = mix(21.5473003387451171875, 25.3244991302490234375, _1086);
                    float _1088 = mix(3.8298699855804443359375, 3.3243501186370849609375, _1086);
                    float _1089 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _1086);
                    float _1090 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _1086);
                    float _1091 = mix(-4.320539951324462890625, -4.859670162200927734375, _1086);
                    _1109 = exp((2.0 * (((_1087 / (1.0 + (_1088 * powr(0.5, _1089)))) + (_1090 * 0.5)) + _1091)) - (((_1087 / (1.0 + (_1088 * powr(_751, _1089)))) + (_1090 * _751)) + _1091));
                    break;
                } while(false);
                float _1157;
                do
                {
                    if (abs(_898) < 0.5)
                    {
                        float _1117 = 1.0 - _1055;
                        float _1118 = _1117 * _1117;
                        _1157 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _1118) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _1118) * powr(_898, mix(0.1982299983501434326171875, 0.1680099964141845703125, _1118))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _1118) * _898)) + mix(-4.320539951324462890625, -4.859670162200927734375, _1118));
                        break;
                    }
                    float _1132 = 1.0 - _1055;
                    float _1133 = _1132 * _1132;
                    float _1134 = mix(21.5473003387451171875, 25.3244991302490234375, _1133);
                    float _1135 = mix(3.8298699855804443359375, 3.3243501186370849609375, _1133);
                    float _1136 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _1133);
                    float _1137 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _1133);
                    float _1138 = mix(-4.320539951324462890625, -4.859670162200927734375, _1133);
                    float _1147 = 1.0 - _898;
                    _1157 = exp((2.0 * (((_1134 / (1.0 + (_1135 * powr(0.5, _1136)))) + (_1137 * 0.5)) + _1138)) - (((_1134 / (1.0 + (_1135 * powr(_1147, _1136)))) + (_1137 * _1147)) + _1138));
                    break;
                } while(false);
                float _1172 = precise::max(precise::max(_593.x, _593.y), _593.z);
                _1190 = precise::min(1.0 - (_1172 * sheenELutTexture.sample(brdfLutSampler, float2(_694, _592), level(0.0)).x), 1.0 - (_1172 * sheenELutTexture.sample(brdfLutSampler, float2(_898, _592), level(0.0)).x));
                _1191 = _969 * (((_593 * (((2.0 + (1.0 / _1055)) * powr(1.0 - (_900 * _900), 0.5 / _1055)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _1109) + _1157) * ((4.0 * _694) * _898)), 0.0, 1.0)) * _898);
            }
            else
            {
                _1190 = 1.0;
                _1191 = float3(0.0);
            }
            uint _1199 = uint(precise::max(Lights.lights[_881].z, 0.0));
            uint _1202 = uint(precise::max(Lights.lights[_881].w, 1.0));
            bool _1203 = Lights.lights[_881].z >= 0.0;
            uint _1270;
            bool _1271;
            if (_919 == 0u)
            {
                float _1212 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                uint _1214;
                bool _1217;
                _1214 = _1199;
                _1217 = false;
                bool _1218;
                uint _1215;
                for (uint _1219 = 0u; _1219 < _1202; _1214 = _1215, _1217 = _1218, _1219++)
                {
                    bool _1224 = !_1217;
                    bool _1231;
                    if (_1224)
                    {
                        _1231 = _1212 <= Shadows.shadowRects[_1199 + _1219].w;
                    }
                    else
                    {
                        _1231 = false;
                    }
                    if (_1231)
                    {
                        _1215 = _1199 + _1219;
                    }
                    else
                    {
                        _1215 = _1214;
                    }
                    _1218 = _1224 ? _1231 : true;
                }
                _1270 = _1214;
                _1271 = _1203 ? _1217 : false;
            }
            else
            {
                uint _1269;
                if (_919 == 1u)
                {
                    float3 _1240 = in.in_var_WORLD_POSITION - Lights.lights[_878].xyz;
                    float3 _1241 = abs(_1240);
                    float _1251 = _1241.x;
                    float _1252 = _1241.y;
                    bool _1258;
                    if (_1251 >= _1252)
                    {
                        _1258 = _1251 >= _1241.z;
                    }
                    else
                    {
                        _1258 = false;
                    }
                    uint _1265;
                    if (_1258)
                    {
                        _1265 = (_1240.x >= 0.0) ? 0u : 1u;
                    }
                    else
                    {
                        _1265 = (_1252 >= _1241.z) ? ((_1240.y >= 0.0) ? 2u : 3u) : ((_1240.z >= 0.0) ? 4u : 5u);
                    }
                    _1269 = _1199 + min(_1265, (_1202 - 1u));
                }
                else
                {
                    _1269 = _1199;
                }
                _1270 = _1269;
                _1271 = _1203;
            }
            float _1440;
            if (_1271)
            {
                bool _1279 = Shadows.shadowParams[_1270].y > 0.5;
                float _1289;
                if (_1279)
                {
                    _1289 = Shadows.shadowParams[_1270].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_878].xyz), 9.9999997473787516355514526367188e-05);
                }
                else
                {
                    _1289 = Shadows.shadowParams[_1270].x;
                }
                float4 _1301 = Shadows.shadowMatrices[_1270] * float4(in.in_var_WORLD_POSITION + (_290 * (Lights.shadowInfo.x * _1289)), 1.0);
                float _1303 = _1301.w;
                float3 _1307 = _1301.xyz / float3(precise::max(abs(_1303), 9.9999996826552253889678874634872e-21));
                bool _1313;
                if (_1303 > 0.0)
                {
                    _1313 = _1307.z >= 0.0;
                }
                else
                {
                    _1313 = false;
                }
                bool _1318;
                if (_1313)
                {
                    _1318 = _1307.z <= 1.0;
                }
                else
                {
                    _1318 = false;
                }
                bool _1324;
                if (_1318)
                {
                    _1324 = abs(_1307.x) <= 1.0;
                }
                else
                {
                    _1324 = false;
                }
                bool _1330;
                if (_1324)
                {
                    _1330 = abs(_1307.y) <= 1.0;
                }
                else
                {
                    _1330 = false;
                }
                float _1332 = fast::clamp(_1307.z, 0.0, 1.0);
                float _1350;
                do
                {
                    if (_1279)
                    {
                        float _1339 = Shadows.shadowParams[_1270].z - Shadows.shadowParams[_1270].w;
                        _1350 = ((Shadows.shadowParams[_1270].z * Shadows.shadowParams[_1270].w) / _1339) / (_1332 + (Shadows.shadowParams[_1270].w / _1339));
                        break;
                    }
                    _1350 = Shadows.shadowParams[_1270].z + (_1332 * (Shadows.shadowParams[_1270].w - Shadows.shadowParams[_1270].z));
                    break;
                } while(false);
                float _1354 = _1350 - (Lights.shadowInfo.y * _1289);
                int2 _1368 = int2(Shadows.shadowRects[_1270].xy);
                int2 _1372 = (_1368 + int2(Shadows.shadowRects[_1270].zz)) - int2(1);
                int2 _1375 = clamp(int2(floor(Shadows.shadowRects[_1270].xy + (float2(fast::clamp((_1307.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1307.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1270].z))), _1368, _1372);
                int _1379 = int(Lights.lightInfo.z != 0u);
                int _1380 = -_1379;
                float _1382;
                float _1385;
                _1382 = 0.0;
                _1385 = 0.0;
                float _1383;
                float _1386;
                for (int _1387 = _1380; _1387 <= _1379; _1382 = _1383, _1385 = _1386, _1387++)
                {
                    _1383 = _1382;
                    _1386 = _1385;
                    float _1393;
                    float _1395;
                    for (int _1396 = _1380; _1396 <= _1379; _1383 = _1393, _1386 = _1395, _1396++)
                    {
                        float4 _1413 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1375 + int2(_1396, _1387), _1368, _1372)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                        float _1414 = _1413.x;
                        float _1432;
                        do
                        {
                            if (_1279)
                            {
                                float _1421 = Shadows.shadowParams[_1270].z - Shadows.shadowParams[_1270].w;
                                _1432 = ((Shadows.shadowParams[_1270].z * Shadows.shadowParams[_1270].w) / _1421) / (_1414 + (Shadows.shadowParams[_1270].w / _1421));
                                break;
                            }
                            _1432 = Shadows.shadowParams[_1270].z + (_1414 * (Shadows.shadowParams[_1270].w - Shadows.shadowParams[_1270].z));
                            break;
                        } while(false);
                        _1395 = _1386 + float(_1432 >= _1354);
                        _1393 = _1383 + 1.0;
                    }
                }
                float _1439;
                if (_1330)
                {
                    _1439 = _1385 / _1382;
                }
                else
                {
                    _1439 = 1.0;
                }
                _1440 = _1439;
            }
            else
            {
                _1440 = 1.0;
            }
            _868 = _867 + (mix(_1191 + (mix(mix(_970 * (_252.xyz * float3(0.3183098733425140380859375)), _1008, _903 + ((_687 - _903) * _908)), (_252.xyz + (_763 * _908)) * _1008, _848) * _1190), _1051, _852) * _1440);
        }
        _1443 = _859 + _867;
    }
    else
    {
        _1443 = _859;
    }
    float2 _1450 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
    float4 _1465 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1450) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1450) + Material.uvTransform[9u].z));
    float3 _1473 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1465.xyz;
    float3 _1482;
    if ((in.in_var_DRAWFLAGS & 1u) != 0u)
    {
        _1482 = _1473 + _252.xyz;
    }
    else
    {
        _1482 = (_1473 * (float3(1.0) - _852)) + _1443;
    }
    float4 _1493;
    if (Material.materialFlags.x == 1u)
    {
        if (_252.w < Material.alphaParams.x)
        {
            discard_fragment();
        }
        float4 _1492;
        _1492.w = 1.0;
        _1493 = _1492;
    }
    else
    {
        _1493 = _252;
    }
    float3 _1500 = _1482 * Frame.iblParams.x;
    float3 _1559;
    if (Frame.frameFlags.y == 0u)
    {
        float3 _1543;
        do
        {
            float _1511 = precise::min(_1500.x, precise::min(_1500.y, _1500.z));
            float _1519;
            if (_1511 < 0.07999999821186065673828125)
            {
                _1519 = _1511 - ((6.25 * _1511) * _1511);
            }
            else
            {
                _1519 = 0.039999999105930328369140625;
            }
            float3 _1521 = _1500 - float3(_1519);
            float _1526 = precise::max(_1521.x, precise::max(_1521.y, _1521.z));
            if (_1526 < 0.7599999904632568359375)
            {
                _1543 = _1521;
                break;
            }
            float _1532 = 1.0 - (0.0576000027358531951904296875 / (_1526 + (-0.519999980926513671875)));
            _1543 = mix(_1521 * (_1532 / _1526), float3(1.0) * _1532, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1526 - _1532)) + 1.0))));
            break;
        } while(false);
        _1559 = _1543;
    }
    else
    {
        float3 _1558;
        if (Frame.frameFlags.y == 1u)
        {
            float3 _1547 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1500;
            _1558 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1547 * (_1547 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1547 * ((_1547 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
        }
        else
        {
            _1558 = _1500;
        }
        _1559 = _1558;
    }
    float3 _1564;
    if (Frame.frameFlags.x != 0u)
    {
        _1564 = powr(_1559, float3(0.454545438289642333984375));
    }
    else
    {
        _1564 = _1559;
    }
    out.out_var_SV_Target0 = float4(_1564, _1493.w);
    return out;
}

