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

constant float4 _172 = {};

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
    float4 _1517;
    do
    {
        float2 _194 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _209 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _194) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _194) + Material.uvTransform[1u].z));
        float4 _211 = (Material.baseColorFactor * _209) * in.in_var_COLOR0;
        float4 _218;
        if (Material.materialFlags.x == 0u)
        {
            float4 _217 = _211;
            _217.w = 1.0;
            _218 = _217;
        }
        else
        {
            _218 = _211;
        }
        float3 _222 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _223 = fast::normalize(_222);
        float3 _224 = fast::normalize(in.in_var_TANGENT);
        float3 _225 = fast::normalize(in.in_var_BINORMAL);
        float3 _226 = fast::normalize(in.in_var_NORMAL);
        float3 _227 = dfdx(in.in_var_WORLD_POSITION);
        float3 _228 = dfdy(in.in_var_WORLD_POSITION);
        float3 _229 = cross(_227, _228);
        float3 _247;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _246;
            if (dot(_229, _229) > 1.0000000031710768509710513471353e-30)
            {
                float3 _238 = fast::normalize(_229);
                float3 _245;
                if (dot(_238, _222) < 0.0)
                {
                    _245 = -_238;
                }
                else
                {
                    _245 = _238;
                }
                _246 = _245;
            }
            else
            {
                _246 = _226;
            }
            _247 = _246;
        }
        else
        {
            _247 = _226;
        }
        float3 _254;
        float3 _255;
        float3 _256;
        if (!gl_FrontFacing)
        {
            _254 = -_225;
            _255 = -_224;
            _256 = -_247;
        }
        else
        {
            _254 = _225;
            _255 = _224;
            _256 = _247;
        }
        float2 _263 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _278 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _263) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _263) + Material.uvTransform[5u].z));
        bool _287;
        if (Material.materialFlags.z != 0u)
        {
            _287 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _287 = false;
        }
        float3 _306;
        if (_287)
        {
            float3 _296 = fast::normalize(((_278.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _306 = fast::normalize(((_255 * _296.x) + (_254 * _296.y)) + (_256 * _296.z));
        }
        else
        {
            _306 = _256;
        }
        float2 _313 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _328 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _313) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _313) + Material.uvTransform[3u].z));
        float _333 = fast::clamp(Material.pbrParams.x * _328.z, 0.0, 1.0);
        float _338 = fast::clamp(Material.pbrParams.y * _328.y, 0.0, 1.0);
        float2 _345 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _360 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _345) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _345) + Material.uvTransform[7u].z));
        float _361 = _360.x;
        float3 _1381;
        if (Material.materialFlags2.x != 0u)
        {
            float3 _374 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
            float3x3 _386 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float3 _409 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_223, _306)) * _386), level(_338 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _411 = fast::clamp(dot(_306, _223), 0.0, 1.0);
            float2 _413 = fast::clamp(float2(_411, _338), float2(0.0), float2(1.0));
            float4 _417 = brdfLutTexture.sample(brdfLutSampler, _413);
            float3 _419 = float3(1.0 - _338);
            float _423 = powr(1.0 - _411, 5.0);
            float _426 = _417.x;
            float _428 = _417.y;
            float3 _431 = (((_218.xyz + ((precise::max(_419, _218.xyz) - _218.xyz) * _423)) * _426) + float3(_428)) * 1.0;
            float _433 = 1.0 - (_426 + _428);
            float3 _434 = float3(1.0) - _218.xyz;
            float3 _437 = (_218.xyz + (_434 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _448 = brdfLutTexture.sample(brdfLutSampler, _413);
            float _453 = _448.x;
            float _455 = _448.y;
            float3 _458 = (((_374 + ((precise::max(_419, _374) - _374) * _423)) * _453) + float3(_455)) * 1.0;
            float _460 = 1.0 - (_453 + _455);
            float3 _464 = (_374 + ((float3(1.0) - _374) * float3(0.0476190485060214996337890625))) * 1.0;
            float3 _472 = float3(_333);
            float3 _479 = mix(mix((irradianceEnvTexture.sample(envSampler, (_306 * _386)).xyz * Frame.iblParams.y) * _218.xyz, _409, _458 + (((_458 * _460) * _464) / (float3(1.0) - (_464 * _460)))), (_431 + (((_431 * _433) * _437) / (float3(1.0) - (_437 * _433)))) * _409, _472) * (1.0 + (Material.pbrParams.w * (_361 - 1.0)));
            float _480 = _338 * _338;
            float3 _880;
            if (Lights.lightInfo.x != 0u)
            {
                uint _486 = min(Lights.lightInfo.x, 64u);
                float3 _488;
                _488 = float3(0.0);
                float3 _489;
                for (uint _491 = 0u; _491 < _486; _488 = _489, _491++)
                {
                    uint _496 = 4u * _491;
                    uint _499 = _496 + 2u;
                    uint _502 = _496 + 3u;
                    float3 _514;
                    if (uint(Lights.lights[_502].y) != 0u)
                    {
                        _514 = Lights.lights[_499].xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _514 = -Lights.lights[_496].xyz;
                    }
                    float3 _515 = fast::normalize(_514);
                    float3 _517 = fast::normalize(_515 + _223);
                    float _519 = fast::clamp(dot(_306, _515), 0.0, 1.0);
                    float _521 = fast::clamp(dot(_306, _517), 0.0, 1.0);
                    float3 _524 = _374 * 1.0;
                    float _529 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_223, _517), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    uint _534 = _496 + 1u;
                    uint _540 = uint(Lights.lights[_502].y);
                    float _561;
                    if (_540 != 0u)
                    {
                        float _545 = length(_514);
                        float _560;
                        do
                        {
                            if (Lights.lights[_496].w <= 0.0)
                            {
                                _560 = 1.0 / powr(_545, 2.0);
                                break;
                            }
                            _560 = precise::max(precise::min(1.0 - powr(_545 / Lights.lights[_496].w, 4.0), 1.0), 0.0) / powr(_545, 2.0);
                            break;
                        } while(false);
                        _561 = _560;
                    }
                    else
                    {
                        _561 = 1.0;
                    }
                    float _585;
                    if (_540 == 2u)
                    {
                        float _584;
                        do
                        {
                            float _573 = dot(fast::normalize(Lights.lights[_496].xyz), fast::normalize(-_514));
                            if (_573 > Lights.lights[_502].x)
                            {
                                if (_573 < Lights.lights[_499].w)
                                {
                                    float _582 = (_573 - Lights.lights[_502].x) / (Lights.lights[_499].w - Lights.lights[_502].x);
                                    _584 = _582 * _582;
                                    break;
                                }
                                _584 = 1.0;
                                break;
                            }
                            _584 = 0.0;
                            break;
                        } while(false);
                        _585 = _584;
                    }
                    else
                    {
                        _585 = 1.0;
                    }
                    float3 _591 = (Lights.lights[_534].xyz * ((_561 * _585) * Lights.lights[_534].w)) * _519;
                    float3 _629;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _601;
                        float _618;
                        do
                        {
                            _601 = _480 * _480;
                            float _603 = 1.0 - _601;
                            float _613 = (_519 * sqrt(((_411 * _411) * _603) + _601)) + (_411 * sqrt(((_519 * _519) * _603) + _601));
                            if (_613 > 0.0)
                            {
                                _618 = 0.5 / _613;
                                break;
                            }
                            _618 = 0.0;
                            break;
                        } while(false);
                        float _622 = ((_521 * _521) * (_601 - 1.0)) + 1.0;
                        _629 = _591 * float3(_618 * (_601 / ((3.1415927410125732421875 * _622) * _622)));
                    }
                    else
                    {
                        _629 = float3(0.0);
                    }
                    uint _636 = uint(precise::max(Lights.lights[_502].z, 0.0));
                    uint _639 = uint(precise::max(Lights.lights[_502].w, 1.0));
                    bool _640 = Lights.lights[_502].z >= 0.0;
                    uint _707;
                    bool _708;
                    if (_540 == 0u)
                    {
                        float _649 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _651;
                        bool _654;
                        _651 = _636;
                        _654 = false;
                        bool _655;
                        uint _652;
                        for (uint _656 = 0u; _656 < _639; _651 = _652, _654 = _655, _656++)
                        {
                            bool _661 = !_654;
                            bool _668;
                            if (_661)
                            {
                                _668 = _649 <= Shadows.shadowRects[_636 + _656].w;
                            }
                            else
                            {
                                _668 = false;
                            }
                            if (_668)
                            {
                                _652 = _636 + _656;
                            }
                            else
                            {
                                _652 = _651;
                            }
                            _655 = _661 ? _668 : true;
                        }
                        _707 = _651;
                        _708 = _640 ? _654 : false;
                    }
                    else
                    {
                        uint _706;
                        if (_540 == 1u)
                        {
                            float3 _677 = in.in_var_WORLD_POSITION - Lights.lights[_499].xyz;
                            float3 _678 = abs(_677);
                            float _688 = _678.x;
                            float _689 = _678.y;
                            bool _695;
                            if (_688 >= _689)
                            {
                                _695 = _688 >= _678.z;
                            }
                            else
                            {
                                _695 = false;
                            }
                            uint _702;
                            if (_695)
                            {
                                _702 = (_677.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _702 = (_689 >= _678.z) ? ((_677.y >= 0.0) ? 2u : 3u) : ((_677.z >= 0.0) ? 4u : 5u);
                            }
                            _706 = _636 + min(_702, (_639 - 1u));
                        }
                        else
                        {
                            _706 = _636;
                        }
                        _707 = _706;
                        _708 = _640;
                    }
                    float _877;
                    if (_708)
                    {
                        bool _716 = Shadows.shadowParams[_707].y > 0.5;
                        float _726;
                        if (_716)
                        {
                            _726 = Shadows.shadowParams[_707].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_499].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _726 = Shadows.shadowParams[_707].x;
                        }
                        float4 _738 = Shadows.shadowMatrices[_707] * float4(in.in_var_WORLD_POSITION + (_256 * (Lights.shadowInfo.x * _726)), 1.0);
                        float _740 = _738.w;
                        float3 _744 = _738.xyz / float3(precise::max(abs(_740), 9.9999996826552253889678874634872e-21));
                        bool _750;
                        if (_740 > 0.0)
                        {
                            _750 = _744.z >= 0.0;
                        }
                        else
                        {
                            _750 = false;
                        }
                        bool _755;
                        if (_750)
                        {
                            _755 = _744.z <= 1.0;
                        }
                        else
                        {
                            _755 = false;
                        }
                        bool _761;
                        if (_755)
                        {
                            _761 = abs(_744.x) <= 1.0;
                        }
                        else
                        {
                            _761 = false;
                        }
                        bool _767;
                        if (_761)
                        {
                            _767 = abs(_744.y) <= 1.0;
                        }
                        else
                        {
                            _767 = false;
                        }
                        float _769 = fast::clamp(_744.z, 0.0, 1.0);
                        float _787;
                        do
                        {
                            if (_716)
                            {
                                float _776 = Shadows.shadowParams[_707].z - Shadows.shadowParams[_707].w;
                                _787 = ((Shadows.shadowParams[_707].z * Shadows.shadowParams[_707].w) / _776) / (_769 + (Shadows.shadowParams[_707].w / _776));
                                break;
                            }
                            _787 = Shadows.shadowParams[_707].z + (_769 * (Shadows.shadowParams[_707].w - Shadows.shadowParams[_707].z));
                            break;
                        } while(false);
                        float _791 = _787 - (Lights.shadowInfo.y * _726);
                        int2 _805 = int2(Shadows.shadowRects[_707].xy);
                        int2 _809 = (_805 + int2(Shadows.shadowRects[_707].zz)) - int2(1);
                        int2 _812 = clamp(int2(floor(Shadows.shadowRects[_707].xy + (float2(fast::clamp((_744.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_744.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_707].z))), _805, _809);
                        int _816 = int(Lights.lightInfo.z != 0u);
                        int _817 = -_816;
                        float _819;
                        float _822;
                        _819 = 0.0;
                        _822 = 0.0;
                        float _820;
                        float _823;
                        for (int _824 = _817; _824 <= _816; _819 = _820, _822 = _823, _824++)
                        {
                            _820 = _819;
                            _823 = _822;
                            float _830;
                            float _832;
                            for (int _833 = _817; _833 <= _816; _820 = _830, _823 = _832, _833++)
                            {
                                float4 _850 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_812 + int2(_833, _824), _805, _809)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _851 = _850.x;
                                float _869;
                                do
                                {
                                    if (_716)
                                    {
                                        float _858 = Shadows.shadowParams[_707].z - Shadows.shadowParams[_707].w;
                                        _869 = ((Shadows.shadowParams[_707].z * Shadows.shadowParams[_707].w) / _858) / (_851 + (Shadows.shadowParams[_707].w / _858));
                                        break;
                                    }
                                    _869 = Shadows.shadowParams[_707].z + (_851 * (Shadows.shadowParams[_707].w - Shadows.shadowParams[_707].z));
                                    break;
                                } while(false);
                                _832 = _823 + float(_869 >= _791);
                                _830 = _820 + 1.0;
                            }
                        }
                        float _876;
                        if (_767)
                        {
                            _876 = _822 / _819;
                        }
                        else
                        {
                            _876 = 1.0;
                        }
                        _877 = _876;
                    }
                    else
                    {
                        _877 = 1.0;
                    }
                    _489 = _488 + (mix(mix(_591 * (_218.xyz * float3(0.3183098733425140380859375)), _629, _524 + ((float3(1.0) - _524) * _529)), (_218.xyz + (_434 * _529)) * _629, _472) * _877);
                }
                _880 = _479 + _488;
            }
            else
            {
                _880 = _479;
            }
            _1381 = _880;
        }
        else
        {
            float3x3 _892 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float3 _915 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_223, _306)) * _892), level(_338 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _917 = fast::clamp(dot(_306, _223), 0.0, 1.0);
            float2 _919 = fast::clamp(float2(_917, _338), float2(0.0), float2(1.0));
            float4 _923 = brdfLutTexture.sample(brdfLutSampler, _919);
            float3 _925 = float3(1.0 - _338);
            float _929 = powr(1.0 - _917, 5.0);
            float _932 = _923.x;
            float _934 = _923.y;
            float3 _937 = (((_218.xyz + ((precise::max(_925, _218.xyz) - _218.xyz) * _929)) * _932) + float3(_934)) * 1.0;
            float _939 = 1.0 - (_932 + _934);
            float3 _940 = float3(1.0) - _218.xyz;
            float3 _943 = (_218.xyz + (_940 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _954 = brdfLutTexture.sample(brdfLutSampler, _919);
            float _959 = _954.x;
            float _961 = _954.y;
            float3 _964 = (((float3(0.039999999105930328369140625) + ((precise::max(_925, float3(0.039999999105930328369140625)) - float3(0.039999999105930328369140625)) * _929)) * _959) + float3(_961)) * 1.0;
            float _966 = 1.0 - (_959 + _961);
            float3 _974 = float3(_333);
            float3 _981 = mix(mix((irradianceEnvTexture.sample(envSampler, (_306 * _892)).xyz * Frame.iblParams.y) * _218.xyz, _915, _964 + (((_964 * _966) * float3(0.085714280605316162109375)) / (float3(1.0) - (float3(0.085714280605316162109375) * _966)))), (_937 + (((_937 * _939) * _943) / (float3(1.0) - (_943 * _939)))) * _915, _974) * (1.0 + (Material.pbrParams.w * (_361 - 1.0)));
            float _982 = _338 * _338;
            float3 _1380;
            if (Lights.lightInfo.x != 0u)
            {
                uint _988 = min(Lights.lightInfo.x, 64u);
                float3 _990;
                _990 = float3(0.0);
                float3 _991;
                for (uint _993 = 0u; _993 < _988; _990 = _991, _993++)
                {
                    uint _998 = 4u * _993;
                    uint _1001 = _998 + 2u;
                    uint _1004 = _998 + 3u;
                    float3 _1016;
                    if (uint(Lights.lights[_1004].y) != 0u)
                    {
                        _1016 = Lights.lights[_1001].xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _1016 = -Lights.lights[_998].xyz;
                    }
                    float3 _1017 = fast::normalize(_1016);
                    float3 _1019 = fast::normalize(_1017 + _223);
                    float _1021 = fast::clamp(dot(_306, _1017), 0.0, 1.0);
                    float _1023 = fast::clamp(dot(_306, _1019), 0.0, 1.0);
                    float _1029 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_223, _1019), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    uint _1034 = _998 + 1u;
                    uint _1040 = uint(Lights.lights[_1004].y);
                    float _1061;
                    if (_1040 != 0u)
                    {
                        float _1045 = length(_1016);
                        float _1060;
                        do
                        {
                            if (Lights.lights[_998].w <= 0.0)
                            {
                                _1060 = 1.0 / powr(_1045, 2.0);
                                break;
                            }
                            _1060 = precise::max(precise::min(1.0 - powr(_1045 / Lights.lights[_998].w, 4.0), 1.0), 0.0) / powr(_1045, 2.0);
                            break;
                        } while(false);
                        _1061 = _1060;
                    }
                    else
                    {
                        _1061 = 1.0;
                    }
                    float _1085;
                    if (_1040 == 2u)
                    {
                        float _1084;
                        do
                        {
                            float _1073 = dot(fast::normalize(Lights.lights[_998].xyz), fast::normalize(-_1016));
                            if (_1073 > Lights.lights[_1004].x)
                            {
                                if (_1073 < Lights.lights[_1001].w)
                                {
                                    float _1082 = (_1073 - Lights.lights[_1004].x) / (Lights.lights[_1001].w - Lights.lights[_1004].x);
                                    _1084 = _1082 * _1082;
                                    break;
                                }
                                _1084 = 1.0;
                                break;
                            }
                            _1084 = 0.0;
                            break;
                        } while(false);
                        _1085 = _1084;
                    }
                    else
                    {
                        _1085 = 1.0;
                    }
                    float3 _1091 = (Lights.lights[_1034].xyz * ((_1061 * _1085) * Lights.lights[_1034].w)) * _1021;
                    float3 _1129;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _1101;
                        float _1118;
                        do
                        {
                            _1101 = _982 * _982;
                            float _1103 = 1.0 - _1101;
                            float _1113 = (_1021 * sqrt(((_917 * _917) * _1103) + _1101)) + (_917 * sqrt(((_1021 * _1021) * _1103) + _1101));
                            if (_1113 > 0.0)
                            {
                                _1118 = 0.5 / _1113;
                                break;
                            }
                            _1118 = 0.0;
                            break;
                        } while(false);
                        float _1122 = ((_1023 * _1023) * (_1101 - 1.0)) + 1.0;
                        _1129 = _1091 * float3(_1118 * (_1101 / ((3.1415927410125732421875 * _1122) * _1122)));
                    }
                    else
                    {
                        _1129 = float3(0.0);
                    }
                    uint _1136 = uint(precise::max(Lights.lights[_1004].z, 0.0));
                    uint _1139 = uint(precise::max(Lights.lights[_1004].w, 1.0));
                    bool _1140 = Lights.lights[_1004].z >= 0.0;
                    uint _1207;
                    bool _1208;
                    if (_1040 == 0u)
                    {
                        float _1149 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1151;
                        bool _1154;
                        _1151 = _1136;
                        _1154 = false;
                        bool _1155;
                        uint _1152;
                        for (uint _1156 = 0u; _1156 < _1139; _1151 = _1152, _1154 = _1155, _1156++)
                        {
                            bool _1161 = !_1154;
                            bool _1168;
                            if (_1161)
                            {
                                _1168 = _1149 <= Shadows.shadowRects[_1136 + _1156].w;
                            }
                            else
                            {
                                _1168 = false;
                            }
                            if (_1168)
                            {
                                _1152 = _1136 + _1156;
                            }
                            else
                            {
                                _1152 = _1151;
                            }
                            _1155 = _1161 ? _1168 : true;
                        }
                        _1207 = _1151;
                        _1208 = _1140 ? _1154 : false;
                    }
                    else
                    {
                        uint _1206;
                        if (_1040 == 1u)
                        {
                            float3 _1177 = in.in_var_WORLD_POSITION - Lights.lights[_1001].xyz;
                            float3 _1178 = abs(_1177);
                            float _1188 = _1178.x;
                            float _1189 = _1178.y;
                            bool _1195;
                            if (_1188 >= _1189)
                            {
                                _1195 = _1188 >= _1178.z;
                            }
                            else
                            {
                                _1195 = false;
                            }
                            uint _1202;
                            if (_1195)
                            {
                                _1202 = (_1177.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1202 = (_1189 >= _1178.z) ? ((_1177.y >= 0.0) ? 2u : 3u) : ((_1177.z >= 0.0) ? 4u : 5u);
                            }
                            _1206 = _1136 + min(_1202, (_1139 - 1u));
                        }
                        else
                        {
                            _1206 = _1136;
                        }
                        _1207 = _1206;
                        _1208 = _1140;
                    }
                    float _1377;
                    if (_1208)
                    {
                        bool _1216 = Shadows.shadowParams[_1207].y > 0.5;
                        float _1226;
                        if (_1216)
                        {
                            _1226 = Shadows.shadowParams[_1207].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1001].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1226 = Shadows.shadowParams[_1207].x;
                        }
                        float4 _1238 = Shadows.shadowMatrices[_1207] * float4(in.in_var_WORLD_POSITION + (_256 * (Lights.shadowInfo.x * _1226)), 1.0);
                        float _1240 = _1238.w;
                        float3 _1244 = _1238.xyz / float3(precise::max(abs(_1240), 9.9999996826552253889678874634872e-21));
                        bool _1250;
                        if (_1240 > 0.0)
                        {
                            _1250 = _1244.z >= 0.0;
                        }
                        else
                        {
                            _1250 = false;
                        }
                        bool _1255;
                        if (_1250)
                        {
                            _1255 = _1244.z <= 1.0;
                        }
                        else
                        {
                            _1255 = false;
                        }
                        bool _1261;
                        if (_1255)
                        {
                            _1261 = abs(_1244.x) <= 1.0;
                        }
                        else
                        {
                            _1261 = false;
                        }
                        bool _1267;
                        if (_1261)
                        {
                            _1267 = abs(_1244.y) <= 1.0;
                        }
                        else
                        {
                            _1267 = false;
                        }
                        float _1269 = fast::clamp(_1244.z, 0.0, 1.0);
                        float _1287;
                        do
                        {
                            if (_1216)
                            {
                                float _1276 = Shadows.shadowParams[_1207].z - Shadows.shadowParams[_1207].w;
                                _1287 = ((Shadows.shadowParams[_1207].z * Shadows.shadowParams[_1207].w) / _1276) / (_1269 + (Shadows.shadowParams[_1207].w / _1276));
                                break;
                            }
                            _1287 = Shadows.shadowParams[_1207].z + (_1269 * (Shadows.shadowParams[_1207].w - Shadows.shadowParams[_1207].z));
                            break;
                        } while(false);
                        float _1291 = _1287 - (Lights.shadowInfo.y * _1226);
                        int2 _1305 = int2(Shadows.shadowRects[_1207].xy);
                        int2 _1309 = (_1305 + int2(Shadows.shadowRects[_1207].zz)) - int2(1);
                        int2 _1312 = clamp(int2(floor(Shadows.shadowRects[_1207].xy + (float2(fast::clamp((_1244.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1244.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1207].z))), _1305, _1309);
                        int _1316 = int(Lights.lightInfo.z != 0u);
                        int _1317 = -_1316;
                        float _1319;
                        float _1322;
                        _1319 = 0.0;
                        _1322 = 0.0;
                        float _1320;
                        float _1323;
                        for (int _1324 = _1317; _1324 <= _1316; _1319 = _1320, _1322 = _1323, _1324++)
                        {
                            _1320 = _1319;
                            _1323 = _1322;
                            float _1330;
                            float _1332;
                            for (int _1333 = _1317; _1333 <= _1316; _1320 = _1330, _1323 = _1332, _1333++)
                            {
                                float4 _1350 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1312 + int2(_1333, _1324), _1305, _1309)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1351 = _1350.x;
                                float _1369;
                                do
                                {
                                    if (_1216)
                                    {
                                        float _1358 = Shadows.shadowParams[_1207].z - Shadows.shadowParams[_1207].w;
                                        _1369 = ((Shadows.shadowParams[_1207].z * Shadows.shadowParams[_1207].w) / _1358) / (_1351 + (Shadows.shadowParams[_1207].w / _1358));
                                        break;
                                    }
                                    _1369 = Shadows.shadowParams[_1207].z + (_1351 * (Shadows.shadowParams[_1207].w - Shadows.shadowParams[_1207].z));
                                    break;
                                } while(false);
                                _1332 = _1323 + float(_1369 >= _1291);
                                _1330 = _1320 + 1.0;
                            }
                        }
                        float _1376;
                        if (_1267)
                        {
                            _1376 = _1322 / _1319;
                        }
                        else
                        {
                            _1376 = 1.0;
                        }
                        _1377 = _1376;
                    }
                    else
                    {
                        _1377 = 1.0;
                    }
                    _991 = _990 + (mix(mix(_1091 * (_218.xyz * float3(0.3183098733425140380859375)), _1129, float3(0.039999999105930328369140625) + (float3(0.959999978542327880859375) * _1029)), (_218.xyz + (_940 * _1029)) * _1129, _974) * _1377);
                }
                _1380 = _981 + _990;
            }
            else
            {
                _1380 = _981;
            }
            _1381 = _1380;
        }
        float2 _1388 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1403 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1388) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1388) + Material.uvTransform[9u].z));
        float3 _1411 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1403.xyz;
        float3 _1419;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1419 = _1411 + _218.xyz;
        }
        else
        {
            _1419 = _1411 + _1381;
        }
        float4 _1430;
        if (Material.materialFlags.x == 1u)
        {
            if (_218.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1429;
            _1429.w = 1.0;
            _1430 = _1429;
        }
        else
        {
            _1430 = _218;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1517 = float4(_1419, _1430.w);
            break;
        }
        float3 _1447 = _1419 * Frame.iblParams.x;
        float3 _1506;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1490;
            do
            {
                float _1458 = precise::min(_1447.x, precise::min(_1447.y, _1447.z));
                float _1466;
                if (_1458 < 0.07999999821186065673828125)
                {
                    _1466 = _1458 - ((6.25 * _1458) * _1458);
                }
                else
                {
                    _1466 = 0.039999999105930328369140625;
                }
                float3 _1468 = _1447 - float3(_1466);
                float _1473 = precise::max(_1468.x, precise::max(_1468.y, _1468.z));
                if (_1473 < 0.7599999904632568359375)
                {
                    _1490 = _1468;
                    break;
                }
                float _1479 = 1.0 - (0.0576000027358531951904296875 / (_1473 + (-0.519999980926513671875)));
                _1490 = mix(_1468 * (_1479 / _1473), float3(1.0) * _1479, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1473 - _1479)) + 1.0))));
                break;
            } while(false);
            _1506 = _1490;
        }
        else
        {
            float3 _1505;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1494 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1447;
                _1505 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1494 * (_1494 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1494 * ((_1494 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1505 = _1447;
            }
            _1506 = _1505;
        }
        float3 _1511;
        if (Frame.frameFlags.x != 0u)
        {
            _1511 = powr(_1506, float3(0.454545438289642333984375));
        }
        else
        {
            _1511 = _1506;
        }
        _1517 = float4(_1511, _1430.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1517;
    return out;
}

