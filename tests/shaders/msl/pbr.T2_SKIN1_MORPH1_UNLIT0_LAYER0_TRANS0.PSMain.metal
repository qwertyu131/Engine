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

constant float4 _173 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texture2d<float> shadowAtlas [[texture(3)]], texture2d<float> baseColorTexture [[texture(4)]], texture2d<float> metallicRoughnessTexture [[texture(5)]], texture2d<float> normalTexture [[texture(6)]], texture2d<float> occlusionTexture [[texture(7)]], texture2d<float> emissiveTexture [[texture(8)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler baseColorSampler [[sampler(3)]], sampler metallicRoughnessSampler [[sampler(4)]], sampler normalSampler [[sampler(5)]], sampler occlusionSampler [[sampler(6)]], sampler emissiveSampler [[sampler(7)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _1520;
    do
    {
        float2 _195 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _210 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _195) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _195) + Material.uvTransform[1u].z));
        float4 _212 = (Material.baseColorFactor * _210) * in.in_var_COLOR0;
        float4 _219;
        if (Material.materialFlags.x == 0u)
        {
            float4 _218 = _212;
            _218.w = 1.0;
            _219 = _218;
        }
        else
        {
            _219 = _212;
        }
        float3 _223 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _224 = fast::normalize(_223);
        float3 _225 = fast::normalize(in.in_var_TANGENT);
        float3 _226 = fast::normalize(in.in_var_BINORMAL);
        float3 _227 = fast::normalize(in.in_var_NORMAL);
        float3 _228 = dfdx(in.in_var_WORLD_POSITION);
        float3 _229 = dfdy(in.in_var_WORLD_POSITION);
        float3 _230 = cross(_228, _229);
        float3 _248;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _247;
            if (dot(_230, _230) > 1.0000000031710768509710513471353e-30)
            {
                float3 _239 = fast::normalize(_230);
                float3 _246;
                if (dot(_239, _223) < 0.0)
                {
                    _246 = -_239;
                }
                else
                {
                    _246 = _239;
                }
                _247 = _246;
            }
            else
            {
                _247 = _227;
            }
            _248 = _247;
        }
        else
        {
            _248 = _227;
        }
        float3 _255;
        float3 _256;
        float3 _257;
        if (!gl_FrontFacing)
        {
            _255 = -_226;
            _256 = -_225;
            _257 = -_248;
        }
        else
        {
            _255 = _226;
            _256 = _225;
            _257 = _248;
        }
        float2 _264 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _279 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _264) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _264) + Material.uvTransform[5u].z));
        bool _288;
        if (Material.materialFlags.z != 0u)
        {
            _288 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _288 = false;
        }
        float3 _307;
        if (_288)
        {
            float3 _297 = fast::normalize(((_279.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _307 = fast::normalize(((_256 * _297.x) + (_255 * _297.y)) + (_257 * _297.z));
        }
        else
        {
            _307 = _257;
        }
        float2 _314 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _329 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _314) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _314) + Material.uvTransform[3u].z));
        float _334 = fast::clamp(Material.pbrParams.x * _329.z, 0.0, 1.0);
        float _339 = fast::clamp(Material.pbrParams.y * _329.y, 0.0, 1.0);
        float2 _346 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _361 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _346) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _346) + Material.uvTransform[7u].z));
        float _362 = _361.x;
        float3 _1384;
        if (Material.materialFlags2.x != 0u)
        {
            float3 _375 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
            float3x3 _387 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float3 _410 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_224, _307)) * _387), level(_339 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _412 = fast::clamp(dot(_307, _224), 0.0, 1.0);
            float2 _414 = fast::clamp(float2(_412, _339), float2(0.0), float2(1.0));
            float4 _418 = brdfLutTexture.sample(brdfLutSampler, _414);
            float3 _420 = float3(1.0 - _339);
            float _424 = powr(1.0 - _412, 5.0);
            float _427 = _418.x;
            float _429 = _418.y;
            float3 _432 = (((_219.xyz + ((precise::max(_420, _219.xyz) - _219.xyz) * _424)) * _427) + float3(_429)) * 1.0;
            float _434 = 1.0 - (_427 + _429);
            float3 _435 = float3(1.0) - _219.xyz;
            float3 _438 = (_219.xyz + (_435 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _449 = brdfLutTexture.sample(brdfLutSampler, _414);
            float _454 = _449.x;
            float _456 = _449.y;
            float3 _459 = (((_375 + ((precise::max(_420, _375) - _375) * _424)) * _454) + float3(_456)) * 1.0;
            float _461 = 1.0 - (_454 + _456);
            float3 _465 = (_375 + ((float3(1.0) - _375) * float3(0.0476190485060214996337890625))) * 1.0;
            float3 _473 = float3(_334);
            float3 _480 = mix(mix((irradianceEnvTexture.sample(envSampler, (_307 * _387)).xyz * Frame.iblParams.y) * _219.xyz, _410, _459 + (((_459 * _461) * _465) / (float3(1.0) - (_465 * _461)))), (_432 + (((_432 * _434) * _438) / (float3(1.0) - (_438 * _434)))) * _410, _473) * (1.0 + (Material.pbrParams.w * (_362 - 1.0)));
            float _481 = _339 * _339;
            float3 _882;
            if (Lights.lightInfo.x != 0u)
            {
                uint _487 = min(Lights.lightInfo.x, 64u);
                float3 _489;
                _489 = float3(0.0);
                float3 _490;
                for (uint _492 = 0u; _492 < _487; _489 = _490, _492++)
                {
                    uint _497 = 4u * _492;
                    uint _500 = _497 + 2u;
                    uint _503 = _497 + 3u;
                    float3 _515;
                    if (uint(Lights.lights[_503].y) != 0u)
                    {
                        _515 = Lights.lights[_500].xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _515 = -Lights.lights[_497].xyz;
                    }
                    float3 _516 = fast::normalize(_515);
                    float3 _518 = fast::normalize(_516 + _224);
                    float _520 = fast::clamp(dot(_307, _516), 0.0, 1.0);
                    float _522 = fast::clamp(dot(_307, _518), 0.0, 1.0);
                    float3 _525 = _375 * 1.0;
                    float _530 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_224, _518), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    uint _535 = _497 + 1u;
                    uint _541 = uint(Lights.lights[_503].y);
                    float _562;
                    if (_541 != 0u)
                    {
                        float _546 = length(_515);
                        float _561;
                        do
                        {
                            if (Lights.lights[_497].w <= 0.0)
                            {
                                _561 = 1.0 / powr(_546, 2.0);
                                break;
                            }
                            _561 = precise::max(precise::min(1.0 - powr(_546 / Lights.lights[_497].w, 4.0), 1.0), 0.0) / powr(_546, 2.0);
                            break;
                        } while(false);
                        _562 = _561;
                    }
                    else
                    {
                        _562 = 1.0;
                    }
                    float _586;
                    if (_541 == 2u)
                    {
                        float _585;
                        do
                        {
                            float _574 = dot(fast::normalize(Lights.lights[_497].xyz), fast::normalize(-_515));
                            if (_574 > Lights.lights[_503].x)
                            {
                                if (_574 < Lights.lights[_500].w)
                                {
                                    float _583 = (_574 - Lights.lights[_503].x) / (Lights.lights[_500].w - Lights.lights[_503].x);
                                    _585 = _583 * _583;
                                    break;
                                }
                                _585 = 1.0;
                                break;
                            }
                            _585 = 0.0;
                            break;
                        } while(false);
                        _586 = _585;
                    }
                    else
                    {
                        _586 = 1.0;
                    }
                    float3 _592 = (Lights.lights[_535].xyz * ((_562 * _586) * Lights.lights[_535].w)) * _520;
                    float3 _631;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _603;
                        float _600 = precise::max(_481, 0.00202500005252659320831298828125);
                        float _620;
                        do
                        {
                            _603 = _600 * _600;
                            float _605 = 1.0 - _603;
                            float _615 = (_520 * sqrt(((_412 * _412) * _605) + _603)) + (_412 * sqrt(((_520 * _520) * _605) + _603));
                            if (_615 > 0.0)
                            {
                                _620 = 0.5 / _615;
                                break;
                            }
                            _620 = 0.0;
                            break;
                        } while(false);
                        float _624 = ((_522 * _522) * (_603 - 1.0)) + 1.0;
                        _631 = _592 * float3(_620 * (_603 / ((3.1415927410125732421875 * _624) * _624)));
                    }
                    else
                    {
                        _631 = float3(0.0);
                    }
                    uint _638 = uint(precise::max(Lights.lights[_503].z, 0.0));
                    uint _641 = uint(precise::max(Lights.lights[_503].w, 1.0));
                    bool _642 = Lights.lights[_503].z >= 0.0;
                    uint _709;
                    bool _710;
                    if (_541 == 0u)
                    {
                        float _651 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _653;
                        bool _656;
                        _653 = _638;
                        _656 = false;
                        bool _657;
                        uint _654;
                        for (uint _658 = 0u; _658 < _641; _653 = _654, _656 = _657, _658++)
                        {
                            bool _663 = !_656;
                            bool _670;
                            if (_663)
                            {
                                _670 = _651 <= Shadows.shadowRects[_638 + _658].w;
                            }
                            else
                            {
                                _670 = false;
                            }
                            if (_670)
                            {
                                _654 = _638 + _658;
                            }
                            else
                            {
                                _654 = _653;
                            }
                            _657 = _663 ? _670 : true;
                        }
                        _709 = _653;
                        _710 = _642 ? _656 : false;
                    }
                    else
                    {
                        uint _708;
                        if (_541 == 1u)
                        {
                            float3 _679 = in.in_var_WORLD_POSITION - Lights.lights[_500].xyz;
                            float3 _680 = abs(_679);
                            float _690 = _680.x;
                            float _691 = _680.y;
                            bool _697;
                            if (_690 >= _691)
                            {
                                _697 = _690 >= _680.z;
                            }
                            else
                            {
                                _697 = false;
                            }
                            uint _704;
                            if (_697)
                            {
                                _704 = (_679.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _704 = (_691 >= _680.z) ? ((_679.y >= 0.0) ? 2u : 3u) : ((_679.z >= 0.0) ? 4u : 5u);
                            }
                            _708 = _638 + min(_704, (_641 - 1u));
                        }
                        else
                        {
                            _708 = _638;
                        }
                        _709 = _708;
                        _710 = _642;
                    }
                    float _879;
                    if (_710)
                    {
                        bool _718 = Shadows.shadowParams[_709].y > 0.5;
                        float _728;
                        if (_718)
                        {
                            _728 = Shadows.shadowParams[_709].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_500].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _728 = Shadows.shadowParams[_709].x;
                        }
                        float4 _740 = Shadows.shadowMatrices[_709] * float4(in.in_var_WORLD_POSITION + (_257 * (Lights.shadowInfo.x * _728)), 1.0);
                        float _742 = _740.w;
                        float3 _746 = _740.xyz / float3(precise::max(abs(_742), 9.9999996826552253889678874634872e-21));
                        bool _752;
                        if (_742 > 0.0)
                        {
                            _752 = _746.z >= 0.0;
                        }
                        else
                        {
                            _752 = false;
                        }
                        bool _757;
                        if (_752)
                        {
                            _757 = _746.z <= 1.0;
                        }
                        else
                        {
                            _757 = false;
                        }
                        bool _763;
                        if (_757)
                        {
                            _763 = abs(_746.x) <= 1.0;
                        }
                        else
                        {
                            _763 = false;
                        }
                        bool _769;
                        if (_763)
                        {
                            _769 = abs(_746.y) <= 1.0;
                        }
                        else
                        {
                            _769 = false;
                        }
                        float _771 = fast::clamp(_746.z, 0.0, 1.0);
                        float _789;
                        do
                        {
                            if (_718)
                            {
                                float _778 = Shadows.shadowParams[_709].z - Shadows.shadowParams[_709].w;
                                _789 = ((Shadows.shadowParams[_709].z * Shadows.shadowParams[_709].w) / _778) / (_771 + (Shadows.shadowParams[_709].w / _778));
                                break;
                            }
                            _789 = Shadows.shadowParams[_709].z + (_771 * (Shadows.shadowParams[_709].w - Shadows.shadowParams[_709].z));
                            break;
                        } while(false);
                        float _793 = _789 - (Lights.shadowInfo.y * _728);
                        int2 _807 = int2(Shadows.shadowRects[_709].xy);
                        int2 _811 = (_807 + int2(Shadows.shadowRects[_709].zz)) - int2(1);
                        int2 _814 = clamp(int2(floor(Shadows.shadowRects[_709].xy + (float2(fast::clamp((_746.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_746.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_709].z))), _807, _811);
                        int _818 = int(Lights.lightInfo.z != 0u);
                        int _819 = -_818;
                        float _821;
                        float _824;
                        _821 = 0.0;
                        _824 = 0.0;
                        float _822;
                        float _825;
                        for (int _826 = _819; _826 <= _818; _821 = _822, _824 = _825, _826++)
                        {
                            _822 = _821;
                            _825 = _824;
                            float _832;
                            float _834;
                            for (int _835 = _819; _835 <= _818; _822 = _832, _825 = _834, _835++)
                            {
                                float4 _852 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_814 + int2(_835, _826), _807, _811)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _853 = _852.x;
                                float _871;
                                do
                                {
                                    if (_718)
                                    {
                                        float _860 = Shadows.shadowParams[_709].z - Shadows.shadowParams[_709].w;
                                        _871 = ((Shadows.shadowParams[_709].z * Shadows.shadowParams[_709].w) / _860) / (_853 + (Shadows.shadowParams[_709].w / _860));
                                        break;
                                    }
                                    _871 = Shadows.shadowParams[_709].z + (_853 * (Shadows.shadowParams[_709].w - Shadows.shadowParams[_709].z));
                                    break;
                                } while(false);
                                _834 = _825 + float(_871 >= _793);
                                _832 = _822 + 1.0;
                            }
                        }
                        float _878;
                        if (_769)
                        {
                            _878 = _824 / _821;
                        }
                        else
                        {
                            _878 = 1.0;
                        }
                        _879 = _878;
                    }
                    else
                    {
                        _879 = 1.0;
                    }
                    _490 = _489 + (mix(mix(_592 * (_219.xyz * float3(0.3183098733425140380859375)), _631, _525 + ((float3(1.0) - _525) * _530)), (_219.xyz + (_435 * _530)) * _631, _473) * _879);
                }
                _882 = _480 + _489;
            }
            else
            {
                _882 = _480;
            }
            _1384 = _882;
        }
        else
        {
            float3x3 _894 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float3 _917 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_224, _307)) * _894), level(_339 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _919 = fast::clamp(dot(_307, _224), 0.0, 1.0);
            float2 _921 = fast::clamp(float2(_919, _339), float2(0.0), float2(1.0));
            float4 _925 = brdfLutTexture.sample(brdfLutSampler, _921);
            float3 _927 = float3(1.0 - _339);
            float _931 = powr(1.0 - _919, 5.0);
            float _934 = _925.x;
            float _936 = _925.y;
            float3 _939 = (((_219.xyz + ((precise::max(_927, _219.xyz) - _219.xyz) * _931)) * _934) + float3(_936)) * 1.0;
            float _941 = 1.0 - (_934 + _936);
            float3 _942 = float3(1.0) - _219.xyz;
            float3 _945 = (_219.xyz + (_942 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _956 = brdfLutTexture.sample(brdfLutSampler, _921);
            float _961 = _956.x;
            float _963 = _956.y;
            float3 _966 = (((float3(0.039999999105930328369140625) + ((precise::max(_927, float3(0.039999999105930328369140625)) - float3(0.039999999105930328369140625)) * _931)) * _961) + float3(_963)) * 1.0;
            float _968 = 1.0 - (_961 + _963);
            float3 _976 = float3(_334);
            float3 _983 = mix(mix((irradianceEnvTexture.sample(envSampler, (_307 * _894)).xyz * Frame.iblParams.y) * _219.xyz, _917, _966 + (((_966 * _968) * float3(0.085714280605316162109375)) / (float3(1.0) - (float3(0.085714280605316162109375) * _968)))), (_939 + (((_939 * _941) * _945) / (float3(1.0) - (_945 * _941)))) * _917, _976) * (1.0 + (Material.pbrParams.w * (_362 - 1.0)));
            float _984 = _339 * _339;
            float3 _1383;
            if (Lights.lightInfo.x != 0u)
            {
                uint _990 = min(Lights.lightInfo.x, 64u);
                float3 _992;
                _992 = float3(0.0);
                float3 _993;
                for (uint _995 = 0u; _995 < _990; _992 = _993, _995++)
                {
                    uint _1000 = 4u * _995;
                    uint _1003 = _1000 + 2u;
                    uint _1006 = _1000 + 3u;
                    float3 _1018;
                    if (uint(Lights.lights[_1006].y) != 0u)
                    {
                        _1018 = Lights.lights[_1003].xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _1018 = -Lights.lights[_1000].xyz;
                    }
                    float3 _1019 = fast::normalize(_1018);
                    float3 _1021 = fast::normalize(_1019 + _224);
                    float _1023 = fast::clamp(dot(_307, _1019), 0.0, 1.0);
                    float _1025 = fast::clamp(dot(_307, _1021), 0.0, 1.0);
                    float _1031 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_224, _1021), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    uint _1036 = _1000 + 1u;
                    uint _1042 = uint(Lights.lights[_1006].y);
                    float _1063;
                    if (_1042 != 0u)
                    {
                        float _1047 = length(_1018);
                        float _1062;
                        do
                        {
                            if (Lights.lights[_1000].w <= 0.0)
                            {
                                _1062 = 1.0 / powr(_1047, 2.0);
                                break;
                            }
                            _1062 = precise::max(precise::min(1.0 - powr(_1047 / Lights.lights[_1000].w, 4.0), 1.0), 0.0) / powr(_1047, 2.0);
                            break;
                        } while(false);
                        _1063 = _1062;
                    }
                    else
                    {
                        _1063 = 1.0;
                    }
                    float _1087;
                    if (_1042 == 2u)
                    {
                        float _1086;
                        do
                        {
                            float _1075 = dot(fast::normalize(Lights.lights[_1000].xyz), fast::normalize(-_1018));
                            if (_1075 > Lights.lights[_1006].x)
                            {
                                if (_1075 < Lights.lights[_1003].w)
                                {
                                    float _1084 = (_1075 - Lights.lights[_1006].x) / (Lights.lights[_1003].w - Lights.lights[_1006].x);
                                    _1086 = _1084 * _1084;
                                    break;
                                }
                                _1086 = 1.0;
                                break;
                            }
                            _1086 = 0.0;
                            break;
                        } while(false);
                        _1087 = _1086;
                    }
                    else
                    {
                        _1087 = 1.0;
                    }
                    float3 _1093 = (Lights.lights[_1036].xyz * ((_1063 * _1087) * Lights.lights[_1036].w)) * _1023;
                    float3 _1132;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _1104;
                        float _1101 = precise::max(_984, 0.00202500005252659320831298828125);
                        float _1121;
                        do
                        {
                            _1104 = _1101 * _1101;
                            float _1106 = 1.0 - _1104;
                            float _1116 = (_1023 * sqrt(((_919 * _919) * _1106) + _1104)) + (_919 * sqrt(((_1023 * _1023) * _1106) + _1104));
                            if (_1116 > 0.0)
                            {
                                _1121 = 0.5 / _1116;
                                break;
                            }
                            _1121 = 0.0;
                            break;
                        } while(false);
                        float _1125 = ((_1025 * _1025) * (_1104 - 1.0)) + 1.0;
                        _1132 = _1093 * float3(_1121 * (_1104 / ((3.1415927410125732421875 * _1125) * _1125)));
                    }
                    else
                    {
                        _1132 = float3(0.0);
                    }
                    uint _1139 = uint(precise::max(Lights.lights[_1006].z, 0.0));
                    uint _1142 = uint(precise::max(Lights.lights[_1006].w, 1.0));
                    bool _1143 = Lights.lights[_1006].z >= 0.0;
                    uint _1210;
                    bool _1211;
                    if (_1042 == 0u)
                    {
                        float _1152 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1154;
                        bool _1157;
                        _1154 = _1139;
                        _1157 = false;
                        bool _1158;
                        uint _1155;
                        for (uint _1159 = 0u; _1159 < _1142; _1154 = _1155, _1157 = _1158, _1159++)
                        {
                            bool _1164 = !_1157;
                            bool _1171;
                            if (_1164)
                            {
                                _1171 = _1152 <= Shadows.shadowRects[_1139 + _1159].w;
                            }
                            else
                            {
                                _1171 = false;
                            }
                            if (_1171)
                            {
                                _1155 = _1139 + _1159;
                            }
                            else
                            {
                                _1155 = _1154;
                            }
                            _1158 = _1164 ? _1171 : true;
                        }
                        _1210 = _1154;
                        _1211 = _1143 ? _1157 : false;
                    }
                    else
                    {
                        uint _1209;
                        if (_1042 == 1u)
                        {
                            float3 _1180 = in.in_var_WORLD_POSITION - Lights.lights[_1003].xyz;
                            float3 _1181 = abs(_1180);
                            float _1191 = _1181.x;
                            float _1192 = _1181.y;
                            bool _1198;
                            if (_1191 >= _1192)
                            {
                                _1198 = _1191 >= _1181.z;
                            }
                            else
                            {
                                _1198 = false;
                            }
                            uint _1205;
                            if (_1198)
                            {
                                _1205 = (_1180.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1205 = (_1192 >= _1181.z) ? ((_1180.y >= 0.0) ? 2u : 3u) : ((_1180.z >= 0.0) ? 4u : 5u);
                            }
                            _1209 = _1139 + min(_1205, (_1142 - 1u));
                        }
                        else
                        {
                            _1209 = _1139;
                        }
                        _1210 = _1209;
                        _1211 = _1143;
                    }
                    float _1380;
                    if (_1211)
                    {
                        bool _1219 = Shadows.shadowParams[_1210].y > 0.5;
                        float _1229;
                        if (_1219)
                        {
                            _1229 = Shadows.shadowParams[_1210].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1003].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1229 = Shadows.shadowParams[_1210].x;
                        }
                        float4 _1241 = Shadows.shadowMatrices[_1210] * float4(in.in_var_WORLD_POSITION + (_257 * (Lights.shadowInfo.x * _1229)), 1.0);
                        float _1243 = _1241.w;
                        float3 _1247 = _1241.xyz / float3(precise::max(abs(_1243), 9.9999996826552253889678874634872e-21));
                        bool _1253;
                        if (_1243 > 0.0)
                        {
                            _1253 = _1247.z >= 0.0;
                        }
                        else
                        {
                            _1253 = false;
                        }
                        bool _1258;
                        if (_1253)
                        {
                            _1258 = _1247.z <= 1.0;
                        }
                        else
                        {
                            _1258 = false;
                        }
                        bool _1264;
                        if (_1258)
                        {
                            _1264 = abs(_1247.x) <= 1.0;
                        }
                        else
                        {
                            _1264 = false;
                        }
                        bool _1270;
                        if (_1264)
                        {
                            _1270 = abs(_1247.y) <= 1.0;
                        }
                        else
                        {
                            _1270 = false;
                        }
                        float _1272 = fast::clamp(_1247.z, 0.0, 1.0);
                        float _1290;
                        do
                        {
                            if (_1219)
                            {
                                float _1279 = Shadows.shadowParams[_1210].z - Shadows.shadowParams[_1210].w;
                                _1290 = ((Shadows.shadowParams[_1210].z * Shadows.shadowParams[_1210].w) / _1279) / (_1272 + (Shadows.shadowParams[_1210].w / _1279));
                                break;
                            }
                            _1290 = Shadows.shadowParams[_1210].z + (_1272 * (Shadows.shadowParams[_1210].w - Shadows.shadowParams[_1210].z));
                            break;
                        } while(false);
                        float _1294 = _1290 - (Lights.shadowInfo.y * _1229);
                        int2 _1308 = int2(Shadows.shadowRects[_1210].xy);
                        int2 _1312 = (_1308 + int2(Shadows.shadowRects[_1210].zz)) - int2(1);
                        int2 _1315 = clamp(int2(floor(Shadows.shadowRects[_1210].xy + (float2(fast::clamp((_1247.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1247.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1210].z))), _1308, _1312);
                        int _1319 = int(Lights.lightInfo.z != 0u);
                        int _1320 = -_1319;
                        float _1322;
                        float _1325;
                        _1322 = 0.0;
                        _1325 = 0.0;
                        float _1323;
                        float _1326;
                        for (int _1327 = _1320; _1327 <= _1319; _1322 = _1323, _1325 = _1326, _1327++)
                        {
                            _1323 = _1322;
                            _1326 = _1325;
                            float _1333;
                            float _1335;
                            for (int _1336 = _1320; _1336 <= _1319; _1323 = _1333, _1326 = _1335, _1336++)
                            {
                                float4 _1353 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1315 + int2(_1336, _1327), _1308, _1312)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1354 = _1353.x;
                                float _1372;
                                do
                                {
                                    if (_1219)
                                    {
                                        float _1361 = Shadows.shadowParams[_1210].z - Shadows.shadowParams[_1210].w;
                                        _1372 = ((Shadows.shadowParams[_1210].z * Shadows.shadowParams[_1210].w) / _1361) / (_1354 + (Shadows.shadowParams[_1210].w / _1361));
                                        break;
                                    }
                                    _1372 = Shadows.shadowParams[_1210].z + (_1354 * (Shadows.shadowParams[_1210].w - Shadows.shadowParams[_1210].z));
                                    break;
                                } while(false);
                                _1335 = _1326 + float(_1372 >= _1294);
                                _1333 = _1323 + 1.0;
                            }
                        }
                        float _1379;
                        if (_1270)
                        {
                            _1379 = _1325 / _1322;
                        }
                        else
                        {
                            _1379 = 1.0;
                        }
                        _1380 = _1379;
                    }
                    else
                    {
                        _1380 = 1.0;
                    }
                    _993 = _992 + (mix(mix(_1093 * (_219.xyz * float3(0.3183098733425140380859375)), _1132, float3(0.039999999105930328369140625) + (float3(0.959999978542327880859375) * _1031)), (_219.xyz + (_942 * _1031)) * _1132, _976) * _1380);
                }
                _1383 = _983 + _992;
            }
            else
            {
                _1383 = _983;
            }
            _1384 = _1383;
        }
        float2 _1391 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1406 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1391) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1391) + Material.uvTransform[9u].z));
        float3 _1414 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1406.xyz;
        float3 _1422;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1422 = _1414 + _219.xyz;
        }
        else
        {
            _1422 = _1414 + _1384;
        }
        float4 _1433;
        if (Material.materialFlags.x == 1u)
        {
            if (_219.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1432;
            _1432.w = 1.0;
            _1433 = _1432;
        }
        else
        {
            _1433 = _219;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1520 = float4(_1422, _1433.w);
            break;
        }
        float3 _1450 = _1422 * Frame.iblParams.x;
        float3 _1509;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1493;
            do
            {
                float _1461 = precise::min(_1450.x, precise::min(_1450.y, _1450.z));
                float _1469;
                if (_1461 < 0.07999999821186065673828125)
                {
                    _1469 = _1461 - ((6.25 * _1461) * _1461);
                }
                else
                {
                    _1469 = 0.039999999105930328369140625;
                }
                float3 _1471 = _1450 - float3(_1469);
                float _1476 = precise::max(_1471.x, precise::max(_1471.y, _1471.z));
                if (_1476 < 0.7599999904632568359375)
                {
                    _1493 = _1471;
                    break;
                }
                float _1482 = 1.0 - (0.0576000027358531951904296875 / (_1476 + (-0.519999980926513671875)));
                _1493 = mix(_1471 * (_1482 / _1476), float3(1.0) * _1482, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1476 - _1482)) + 1.0))));
                break;
            } while(false);
            _1509 = _1493;
        }
        else
        {
            float3 _1508;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1497 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1450;
                _1508 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1497 * (_1497 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1497 * ((_1497 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1508 = _1450;
            }
            _1509 = _1508;
        }
        float3 _1514;
        if (Frame.frameFlags.x != 0u)
        {
            _1514 = powr(_1509, float3(0.454545438289642333984375));
        }
        else
        {
            _1514 = _1509;
        }
        _1520 = float4(_1514, _1433.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1520;
    return out;
}

