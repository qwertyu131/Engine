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
    float4 _1518;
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
        float3 _1382;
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
            float3 _881;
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
                    float3 _630;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _602;
                        float _619;
                        do
                        {
                            _602 = _481 * _481;
                            float _604 = 1.0 - _602;
                            float _614 = (_520 * sqrt(((_412 * _412) * _604) + _602)) + (_412 * sqrt(((_520 * _520) * _604) + _602));
                            if (_614 > 0.0)
                            {
                                _619 = 0.5 / _614;
                                break;
                            }
                            _619 = 0.0;
                            break;
                        } while(false);
                        float _623 = ((_522 * _522) * (_602 - 1.0)) + 1.0;
                        _630 = _592 * float3(_619 * (_602 / ((3.1415927410125732421875 * _623) * _623)));
                    }
                    else
                    {
                        _630 = float3(0.0);
                    }
                    uint _637 = uint(precise::max(Lights.lights[_503].z, 0.0));
                    uint _640 = uint(precise::max(Lights.lights[_503].w, 1.0));
                    bool _641 = Lights.lights[_503].z >= 0.0;
                    uint _708;
                    bool _709;
                    if (_541 == 0u)
                    {
                        float _650 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _652;
                        bool _655;
                        _652 = _637;
                        _655 = false;
                        bool _656;
                        uint _653;
                        for (uint _657 = 0u; _657 < _640; _652 = _653, _655 = _656, _657++)
                        {
                            bool _662 = !_655;
                            bool _669;
                            if (_662)
                            {
                                _669 = _650 <= Shadows.shadowRects[_637 + _657].w;
                            }
                            else
                            {
                                _669 = false;
                            }
                            if (_669)
                            {
                                _653 = _637 + _657;
                            }
                            else
                            {
                                _653 = _652;
                            }
                            _656 = _662 ? _669 : true;
                        }
                        _708 = _652;
                        _709 = _641 ? _655 : false;
                    }
                    else
                    {
                        uint _707;
                        if (_541 == 1u)
                        {
                            float3 _678 = in.in_var_WORLD_POSITION - Lights.lights[_500].xyz;
                            float3 _679 = abs(_678);
                            float _689 = _679.x;
                            float _690 = _679.y;
                            bool _696;
                            if (_689 >= _690)
                            {
                                _696 = _689 >= _679.z;
                            }
                            else
                            {
                                _696 = false;
                            }
                            uint _703;
                            if (_696)
                            {
                                _703 = (_678.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _703 = (_690 >= _679.z) ? ((_678.y >= 0.0) ? 2u : 3u) : ((_678.z >= 0.0) ? 4u : 5u);
                            }
                            _707 = _637 + min(_703, (_640 - 1u));
                        }
                        else
                        {
                            _707 = _637;
                        }
                        _708 = _707;
                        _709 = _641;
                    }
                    float _878;
                    if (_709)
                    {
                        bool _717 = Shadows.shadowParams[_708].y > 0.5;
                        float _727;
                        if (_717)
                        {
                            _727 = Shadows.shadowParams[_708].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_500].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _727 = Shadows.shadowParams[_708].x;
                        }
                        float4 _739 = Shadows.shadowMatrices[_708] * float4(in.in_var_WORLD_POSITION + (_257 * (Lights.shadowInfo.x * _727)), 1.0);
                        float _741 = _739.w;
                        float3 _745 = _739.xyz / float3(precise::max(abs(_741), 9.9999996826552253889678874634872e-21));
                        bool _751;
                        if (_741 > 0.0)
                        {
                            _751 = _745.z >= 0.0;
                        }
                        else
                        {
                            _751 = false;
                        }
                        bool _756;
                        if (_751)
                        {
                            _756 = _745.z <= 1.0;
                        }
                        else
                        {
                            _756 = false;
                        }
                        bool _762;
                        if (_756)
                        {
                            _762 = abs(_745.x) <= 1.0;
                        }
                        else
                        {
                            _762 = false;
                        }
                        bool _768;
                        if (_762)
                        {
                            _768 = abs(_745.y) <= 1.0;
                        }
                        else
                        {
                            _768 = false;
                        }
                        float _770 = fast::clamp(_745.z, 0.0, 1.0);
                        float _788;
                        do
                        {
                            if (_717)
                            {
                                float _777 = Shadows.shadowParams[_708].z - Shadows.shadowParams[_708].w;
                                _788 = ((Shadows.shadowParams[_708].z * Shadows.shadowParams[_708].w) / _777) / (_770 + (Shadows.shadowParams[_708].w / _777));
                                break;
                            }
                            _788 = Shadows.shadowParams[_708].z + (_770 * (Shadows.shadowParams[_708].w - Shadows.shadowParams[_708].z));
                            break;
                        } while(false);
                        float _792 = _788 - (Lights.shadowInfo.y * _727);
                        int2 _806 = int2(Shadows.shadowRects[_708].xy);
                        int2 _810 = (_806 + int2(Shadows.shadowRects[_708].zz)) - int2(1);
                        int2 _813 = clamp(int2(floor(Shadows.shadowRects[_708].xy + (float2(fast::clamp((_745.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_745.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_708].z))), _806, _810);
                        int _817 = int(Lights.lightInfo.z != 0u);
                        int _818 = -_817;
                        float _820;
                        float _823;
                        _820 = 0.0;
                        _823 = 0.0;
                        float _821;
                        float _824;
                        for (int _825 = _818; _825 <= _817; _820 = _821, _823 = _824, _825++)
                        {
                            _821 = _820;
                            _824 = _823;
                            float _831;
                            float _833;
                            for (int _834 = _818; _834 <= _817; _821 = _831, _824 = _833, _834++)
                            {
                                float4 _851 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_813 + int2(_834, _825), _806, _810)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _852 = _851.x;
                                float _870;
                                do
                                {
                                    if (_717)
                                    {
                                        float _859 = Shadows.shadowParams[_708].z - Shadows.shadowParams[_708].w;
                                        _870 = ((Shadows.shadowParams[_708].z * Shadows.shadowParams[_708].w) / _859) / (_852 + (Shadows.shadowParams[_708].w / _859));
                                        break;
                                    }
                                    _870 = Shadows.shadowParams[_708].z + (_852 * (Shadows.shadowParams[_708].w - Shadows.shadowParams[_708].z));
                                    break;
                                } while(false);
                                _833 = _824 + float(_870 >= _792);
                                _831 = _821 + 1.0;
                            }
                        }
                        float _877;
                        if (_768)
                        {
                            _877 = _823 / _820;
                        }
                        else
                        {
                            _877 = 1.0;
                        }
                        _878 = _877;
                    }
                    else
                    {
                        _878 = 1.0;
                    }
                    _490 = _489 + (mix(mix(_592 * (_219.xyz * float3(0.3183098733425140380859375)), _630, _525 + ((float3(1.0) - _525) * _530)), (_219.xyz + (_435 * _530)) * _630, _473) * _878);
                }
                _881 = _480 + _489;
            }
            else
            {
                _881 = _480;
            }
            _1382 = _881;
        }
        else
        {
            float3x3 _893 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float3 _916 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_224, _307)) * _893), level(_339 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _918 = fast::clamp(dot(_307, _224), 0.0, 1.0);
            float2 _920 = fast::clamp(float2(_918, _339), float2(0.0), float2(1.0));
            float4 _924 = brdfLutTexture.sample(brdfLutSampler, _920);
            float3 _926 = float3(1.0 - _339);
            float _930 = powr(1.0 - _918, 5.0);
            float _933 = _924.x;
            float _935 = _924.y;
            float3 _938 = (((_219.xyz + ((precise::max(_926, _219.xyz) - _219.xyz) * _930)) * _933) + float3(_935)) * 1.0;
            float _940 = 1.0 - (_933 + _935);
            float3 _941 = float3(1.0) - _219.xyz;
            float3 _944 = (_219.xyz + (_941 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _955 = brdfLutTexture.sample(brdfLutSampler, _920);
            float _960 = _955.x;
            float _962 = _955.y;
            float3 _965 = (((float3(0.039999999105930328369140625) + ((precise::max(_926, float3(0.039999999105930328369140625)) - float3(0.039999999105930328369140625)) * _930)) * _960) + float3(_962)) * 1.0;
            float _967 = 1.0 - (_960 + _962);
            float3 _975 = float3(_334);
            float3 _982 = mix(mix((irradianceEnvTexture.sample(envSampler, (_307 * _893)).xyz * Frame.iblParams.y) * _219.xyz, _916, _965 + (((_965 * _967) * float3(0.085714280605316162109375)) / (float3(1.0) - (float3(0.085714280605316162109375) * _967)))), (_938 + (((_938 * _940) * _944) / (float3(1.0) - (_944 * _940)))) * _916, _975) * (1.0 + (Material.pbrParams.w * (_362 - 1.0)));
            float _983 = _339 * _339;
            float3 _1381;
            if (Lights.lightInfo.x != 0u)
            {
                uint _989 = min(Lights.lightInfo.x, 64u);
                float3 _991;
                _991 = float3(0.0);
                float3 _992;
                for (uint _994 = 0u; _994 < _989; _991 = _992, _994++)
                {
                    uint _999 = 4u * _994;
                    uint _1002 = _999 + 2u;
                    uint _1005 = _999 + 3u;
                    float3 _1017;
                    if (uint(Lights.lights[_1005].y) != 0u)
                    {
                        _1017 = Lights.lights[_1002].xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _1017 = -Lights.lights[_999].xyz;
                    }
                    float3 _1018 = fast::normalize(_1017);
                    float3 _1020 = fast::normalize(_1018 + _224);
                    float _1022 = fast::clamp(dot(_307, _1018), 0.0, 1.0);
                    float _1024 = fast::clamp(dot(_307, _1020), 0.0, 1.0);
                    float _1030 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_224, _1020), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    uint _1035 = _999 + 1u;
                    uint _1041 = uint(Lights.lights[_1005].y);
                    float _1062;
                    if (_1041 != 0u)
                    {
                        float _1046 = length(_1017);
                        float _1061;
                        do
                        {
                            if (Lights.lights[_999].w <= 0.0)
                            {
                                _1061 = 1.0 / powr(_1046, 2.0);
                                break;
                            }
                            _1061 = precise::max(precise::min(1.0 - powr(_1046 / Lights.lights[_999].w, 4.0), 1.0), 0.0) / powr(_1046, 2.0);
                            break;
                        } while(false);
                        _1062 = _1061;
                    }
                    else
                    {
                        _1062 = 1.0;
                    }
                    float _1086;
                    if (_1041 == 2u)
                    {
                        float _1085;
                        do
                        {
                            float _1074 = dot(fast::normalize(Lights.lights[_999].xyz), fast::normalize(-_1017));
                            if (_1074 > Lights.lights[_1005].x)
                            {
                                if (_1074 < Lights.lights[_1002].w)
                                {
                                    float _1083 = (_1074 - Lights.lights[_1005].x) / (Lights.lights[_1002].w - Lights.lights[_1005].x);
                                    _1085 = _1083 * _1083;
                                    break;
                                }
                                _1085 = 1.0;
                                break;
                            }
                            _1085 = 0.0;
                            break;
                        } while(false);
                        _1086 = _1085;
                    }
                    else
                    {
                        _1086 = 1.0;
                    }
                    float3 _1092 = (Lights.lights[_1035].xyz * ((_1062 * _1086) * Lights.lights[_1035].w)) * _1022;
                    float3 _1130;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _1102;
                        float _1119;
                        do
                        {
                            _1102 = _983 * _983;
                            float _1104 = 1.0 - _1102;
                            float _1114 = (_1022 * sqrt(((_918 * _918) * _1104) + _1102)) + (_918 * sqrt(((_1022 * _1022) * _1104) + _1102));
                            if (_1114 > 0.0)
                            {
                                _1119 = 0.5 / _1114;
                                break;
                            }
                            _1119 = 0.0;
                            break;
                        } while(false);
                        float _1123 = ((_1024 * _1024) * (_1102 - 1.0)) + 1.0;
                        _1130 = _1092 * float3(_1119 * (_1102 / ((3.1415927410125732421875 * _1123) * _1123)));
                    }
                    else
                    {
                        _1130 = float3(0.0);
                    }
                    uint _1137 = uint(precise::max(Lights.lights[_1005].z, 0.0));
                    uint _1140 = uint(precise::max(Lights.lights[_1005].w, 1.0));
                    bool _1141 = Lights.lights[_1005].z >= 0.0;
                    uint _1208;
                    bool _1209;
                    if (_1041 == 0u)
                    {
                        float _1150 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1152;
                        bool _1155;
                        _1152 = _1137;
                        _1155 = false;
                        bool _1156;
                        uint _1153;
                        for (uint _1157 = 0u; _1157 < _1140; _1152 = _1153, _1155 = _1156, _1157++)
                        {
                            bool _1162 = !_1155;
                            bool _1169;
                            if (_1162)
                            {
                                _1169 = _1150 <= Shadows.shadowRects[_1137 + _1157].w;
                            }
                            else
                            {
                                _1169 = false;
                            }
                            if (_1169)
                            {
                                _1153 = _1137 + _1157;
                            }
                            else
                            {
                                _1153 = _1152;
                            }
                            _1156 = _1162 ? _1169 : true;
                        }
                        _1208 = _1152;
                        _1209 = _1141 ? _1155 : false;
                    }
                    else
                    {
                        uint _1207;
                        if (_1041 == 1u)
                        {
                            float3 _1178 = in.in_var_WORLD_POSITION - Lights.lights[_1002].xyz;
                            float3 _1179 = abs(_1178);
                            float _1189 = _1179.x;
                            float _1190 = _1179.y;
                            bool _1196;
                            if (_1189 >= _1190)
                            {
                                _1196 = _1189 >= _1179.z;
                            }
                            else
                            {
                                _1196 = false;
                            }
                            uint _1203;
                            if (_1196)
                            {
                                _1203 = (_1178.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1203 = (_1190 >= _1179.z) ? ((_1178.y >= 0.0) ? 2u : 3u) : ((_1178.z >= 0.0) ? 4u : 5u);
                            }
                            _1207 = _1137 + min(_1203, (_1140 - 1u));
                        }
                        else
                        {
                            _1207 = _1137;
                        }
                        _1208 = _1207;
                        _1209 = _1141;
                    }
                    float _1378;
                    if (_1209)
                    {
                        bool _1217 = Shadows.shadowParams[_1208].y > 0.5;
                        float _1227;
                        if (_1217)
                        {
                            _1227 = Shadows.shadowParams[_1208].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1002].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1227 = Shadows.shadowParams[_1208].x;
                        }
                        float4 _1239 = Shadows.shadowMatrices[_1208] * float4(in.in_var_WORLD_POSITION + (_257 * (Lights.shadowInfo.x * _1227)), 1.0);
                        float _1241 = _1239.w;
                        float3 _1245 = _1239.xyz / float3(precise::max(abs(_1241), 9.9999996826552253889678874634872e-21));
                        bool _1251;
                        if (_1241 > 0.0)
                        {
                            _1251 = _1245.z >= 0.0;
                        }
                        else
                        {
                            _1251 = false;
                        }
                        bool _1256;
                        if (_1251)
                        {
                            _1256 = _1245.z <= 1.0;
                        }
                        else
                        {
                            _1256 = false;
                        }
                        bool _1262;
                        if (_1256)
                        {
                            _1262 = abs(_1245.x) <= 1.0;
                        }
                        else
                        {
                            _1262 = false;
                        }
                        bool _1268;
                        if (_1262)
                        {
                            _1268 = abs(_1245.y) <= 1.0;
                        }
                        else
                        {
                            _1268 = false;
                        }
                        float _1270 = fast::clamp(_1245.z, 0.0, 1.0);
                        float _1288;
                        do
                        {
                            if (_1217)
                            {
                                float _1277 = Shadows.shadowParams[_1208].z - Shadows.shadowParams[_1208].w;
                                _1288 = ((Shadows.shadowParams[_1208].z * Shadows.shadowParams[_1208].w) / _1277) / (_1270 + (Shadows.shadowParams[_1208].w / _1277));
                                break;
                            }
                            _1288 = Shadows.shadowParams[_1208].z + (_1270 * (Shadows.shadowParams[_1208].w - Shadows.shadowParams[_1208].z));
                            break;
                        } while(false);
                        float _1292 = _1288 - (Lights.shadowInfo.y * _1227);
                        int2 _1306 = int2(Shadows.shadowRects[_1208].xy);
                        int2 _1310 = (_1306 + int2(Shadows.shadowRects[_1208].zz)) - int2(1);
                        int2 _1313 = clamp(int2(floor(Shadows.shadowRects[_1208].xy + (float2(fast::clamp((_1245.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1245.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1208].z))), _1306, _1310);
                        int _1317 = int(Lights.lightInfo.z != 0u);
                        int _1318 = -_1317;
                        float _1320;
                        float _1323;
                        _1320 = 0.0;
                        _1323 = 0.0;
                        float _1321;
                        float _1324;
                        for (int _1325 = _1318; _1325 <= _1317; _1320 = _1321, _1323 = _1324, _1325++)
                        {
                            _1321 = _1320;
                            _1324 = _1323;
                            float _1331;
                            float _1333;
                            for (int _1334 = _1318; _1334 <= _1317; _1321 = _1331, _1324 = _1333, _1334++)
                            {
                                float4 _1351 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1313 + int2(_1334, _1325), _1306, _1310)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1352 = _1351.x;
                                float _1370;
                                do
                                {
                                    if (_1217)
                                    {
                                        float _1359 = Shadows.shadowParams[_1208].z - Shadows.shadowParams[_1208].w;
                                        _1370 = ((Shadows.shadowParams[_1208].z * Shadows.shadowParams[_1208].w) / _1359) / (_1352 + (Shadows.shadowParams[_1208].w / _1359));
                                        break;
                                    }
                                    _1370 = Shadows.shadowParams[_1208].z + (_1352 * (Shadows.shadowParams[_1208].w - Shadows.shadowParams[_1208].z));
                                    break;
                                } while(false);
                                _1333 = _1324 + float(_1370 >= _1292);
                                _1331 = _1321 + 1.0;
                            }
                        }
                        float _1377;
                        if (_1268)
                        {
                            _1377 = _1323 / _1320;
                        }
                        else
                        {
                            _1377 = 1.0;
                        }
                        _1378 = _1377;
                    }
                    else
                    {
                        _1378 = 1.0;
                    }
                    _992 = _991 + (mix(mix(_1092 * (_219.xyz * float3(0.3183098733425140380859375)), _1130, float3(0.039999999105930328369140625) + (float3(0.959999978542327880859375) * _1030)), (_219.xyz + (_941 * _1030)) * _1130, _975) * _1378);
                }
                _1381 = _982 + _991;
            }
            else
            {
                _1381 = _982;
            }
            _1382 = _1381;
        }
        float2 _1389 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1404 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1389) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1389) + Material.uvTransform[9u].z));
        float3 _1412 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1404.xyz;
        float3 _1420;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1420 = _1412 + _219.xyz;
        }
        else
        {
            _1420 = _1412 + _1382;
        }
        float4 _1431;
        if (Material.materialFlags.x == 1u)
        {
            if (_219.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1430;
            _1430.w = 1.0;
            _1431 = _1430;
        }
        else
        {
            _1431 = _219;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1518 = float4(_1420, _1431.w);
            break;
        }
        float3 _1448 = _1420 * Frame.iblParams.x;
        float3 _1507;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1491;
            do
            {
                float _1459 = precise::min(_1448.x, precise::min(_1448.y, _1448.z));
                float _1467;
                if (_1459 < 0.07999999821186065673828125)
                {
                    _1467 = _1459 - ((6.25 * _1459) * _1459);
                }
                else
                {
                    _1467 = 0.039999999105930328369140625;
                }
                float3 _1469 = _1448 - float3(_1467);
                float _1474 = precise::max(_1469.x, precise::max(_1469.y, _1469.z));
                if (_1474 < 0.7599999904632568359375)
                {
                    _1491 = _1469;
                    break;
                }
                float _1480 = 1.0 - (0.0576000027358531951904296875 / (_1474 + (-0.519999980926513671875)));
                _1491 = mix(_1469 * (_1480 / _1474), float3(1.0) * _1480, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1474 - _1480)) + 1.0))));
                break;
            } while(false);
            _1507 = _1491;
        }
        else
        {
            float3 _1506;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1495 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1448;
                _1506 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1495 * (_1495 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1495 * ((_1495 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1506 = _1448;
            }
            _1507 = _1506;
        }
        float3 _1512;
        if (Frame.frameFlags.x != 0u)
        {
            _1512 = powr(_1507, float3(0.454545438289642333984375));
        }
        else
        {
            _1512 = _1507;
        }
        _1518 = float4(_1512, _1431.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1518;
    return out;
}

