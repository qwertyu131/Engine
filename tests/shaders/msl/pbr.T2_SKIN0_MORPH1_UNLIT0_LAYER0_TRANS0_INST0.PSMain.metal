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

constant float4 _192 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], const device type_StructuredBuffer_v4float& clusterLights [[buffer(3)]], const device type_StructuredBuffer_v2uint& clusterCells [[buffer(4)]], const device type_StructuredBuffer_uint& clusterIndices [[buffer(5)]], constant type_Material& Material [[buffer(6)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texture2d<float> shadowAtlas [[texture(3)]], texture2d<float> baseColorTexture [[texture(4)]], texture2d<float> metallicRoughnessTexture [[texture(5)]], texture2d<float> normalTexture [[texture(6)]], texture2d<float> occlusionTexture [[texture(7)]], texture2d<float> emissiveTexture [[texture(8)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler baseColorSampler [[sampler(3)]], sampler metallicRoughnessSampler [[sampler(4)]], sampler normalSampler [[sampler(5)]], sampler occlusionSampler [[sampler(6)]], sampler emissiveSampler [[sampler(7)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _1842;
    do
    {
        float2 _215 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _230 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _215) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _215) + Material.uvTransform[1u].z));
        float4 _232 = (Material.baseColorFactor * _230) * in.in_var_COLOR0;
        float4 _239;
        if (Material.materialFlags.x == 0u)
        {
            float4 _238 = _232;
            _238.w = 1.0;
            _239 = _238;
        }
        else
        {
            _239 = _232;
        }
        float3 _243 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _244 = fast::normalize(_243);
        float3 _245 = fast::normalize(in.in_var_TANGENT);
        float3 _246 = fast::normalize(in.in_var_BINORMAL);
        float3 _247 = fast::normalize(in.in_var_NORMAL);
        float3 _248 = dfdx(in.in_var_WORLD_POSITION);
        float3 _249 = dfdy(in.in_var_WORLD_POSITION);
        float3 _250 = cross(_248, _249);
        float3 _268;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _267;
            if (dot(_250, _250) > 1.0000000031710768509710513471353e-30)
            {
                float3 _259 = fast::normalize(_250);
                float3 _266;
                if (dot(_259, _243) < 0.0)
                {
                    _266 = -_259;
                }
                else
                {
                    _266 = _259;
                }
                _267 = _266;
            }
            else
            {
                _267 = _247;
            }
            _268 = _267;
        }
        else
        {
            _268 = _247;
        }
        float3 _275;
        float3 _276;
        float3 _277;
        if (!gl_FrontFacing)
        {
            _275 = -_246;
            _276 = -_245;
            _277 = -_268;
        }
        else
        {
            _275 = _246;
            _276 = _245;
            _277 = _268;
        }
        float2 _284 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _299 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _284) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _284) + Material.uvTransform[5u].z));
        bool _308;
        if (Material.materialFlags.z != 0u)
        {
            _308 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _308 = false;
        }
        float3 _327;
        if (_308)
        {
            float3 _317 = fast::normalize(((_299.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _327 = fast::normalize(((_276 * _317.x) + (_275 * _317.y)) + (_277 * _317.z));
        }
        else
        {
            _327 = _277;
        }
        float2 _334 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _349 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _334) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _334) + Material.uvTransform[3u].z));
        float _354 = fast::clamp(Material.pbrParams.x * _349.z, 0.0, 1.0);
        float _359 = fast::clamp(Material.pbrParams.y * _349.y, 0.0, 1.0);
        float2 _366 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _381 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _366) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _366) + Material.uvTransform[7u].z));
        float _382 = _381.x;
        float3 _1706;
        if (Material.materialFlags2.x != 0u)
        {
            float3 _395 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
            float3 _485;
            if ((Frame.featureFlags.x & 1u) != 0u)
            {
                float3 _413 = _327 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
                float _420 = _413.y;
                float _426 = _413.z;
                float _432 = _413.x;
                _485 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _420)) + (Frame.shIrradiance[2].xyz * _426)) + (Frame.shIrradiance[3].xyz * _432)) + (Frame.shIrradiance[4].xyz * (_432 * _420))) + (Frame.shIrradiance[5].xyz * (_420 * _426))) + (Frame.shIrradiance[6].xyz * (((3.0 * _426) * _426) - 1.0))) + (Frame.shIrradiance[7].xyz * (_432 * _426))) + (Frame.shIrradiance[8].xyz * ((_432 * _432) - (_420 * _420))), float3(0.0));
            }
            else
            {
                _485 = irradianceEnvTexture.sample(envSampler, (_327 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
            }
            float3 _513 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_244, _327)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_359 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _515 = fast::clamp(dot(_327, _244), 0.0, 1.0);
            float2 _517 = fast::clamp(float2(_515, _359), float2(0.0), float2(1.0));
            float4 _521 = brdfLutTexture.sample(brdfLutSampler, _517);
            float3 _523 = float3(1.0 - _359);
            float _527 = powr(1.0 - _515, 5.0);
            float _530 = _521.x;
            float _532 = _521.y;
            float3 _535 = (((_239.xyz + ((precise::max(_523, _239.xyz) - _239.xyz) * _527)) * _530) + float3(_532)) * 1.0;
            float _537 = 1.0 - (_530 + _532);
            float3 _538 = float3(1.0) - _239.xyz;
            float3 _541 = (_239.xyz + (_538 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _552 = brdfLutTexture.sample(brdfLutSampler, _517);
            float _557 = _552.x;
            float _559 = _552.y;
            float3 _562 = (((_395 + ((precise::max(_523, _395) - _395) * _527)) * _557) + float3(_559)) * 1.0;
            float _564 = 1.0 - (_557 + _559);
            float3 _568 = (_395 + ((float3(1.0) - _395) * float3(0.0476190485060214996337890625))) * 1.0;
            float3 _576 = float3(_354);
            float3 _583 = mix(mix((_485 * Frame.iblParams.y) * _239.xyz, _513, _562 + (((_562 * _564) * _568) / (float3(1.0) - (_568 * _564)))), (_535 + (((_535 * _537) * _541) / (float3(1.0) - (_541 * _537)))) * _513, _576) * (1.0 + (Material.pbrParams.w * (_382 - 1.0)));
            float _584 = _359 * _359;
            float3 _1053;
            if (Lights.lightInfo.x != 0u)
            {
                bool _594 = (Frame.featureFlags.x & 4u) != 0u;
                uint2 _638;
                if (_594)
                {
                    uint2 _612 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                    _638 = clusterCells._m0[_612.x + (Frame.clusterDim.x * (_612.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
                }
                else
                {
                    _638 = uint2(0u, min(Lights.lightInfo.x, 64u));
                }
                float3 _640;
                _640 = float3(0.0);
                float3 _641;
                for (uint _643 = 0u; _643 < _638.y; _640 = _641, _643++)
                {
                    uint _650 = _638.x + _643;
                    float4 _680;
                    float4 _681;
                    float4 _682;
                    float4 _683;
                    if (_594)
                    {
                        uint _656 = 4u * clusterIndices._m0[_650];
                        _680 = clusterLights._m0[_656];
                        _681 = clusterLights._m0[_656 + 1u];
                        _682 = clusterLights._m0[_656 + 2u];
                        _683 = clusterLights._m0[_656 + 3u];
                    }
                    else
                    {
                        uint _668 = 4u * _650;
                        _680 = Lights.lights[_668];
                        _681 = Lights.lights[_668 + 1u];
                        _682 = Lights.lights[_668 + 2u];
                        _683 = Lights.lights[_668 + 3u];
                    }
                    uint _685 = uint(_683.y);
                    bool _686 = _685 != 0u;
                    float3 _694;
                    if (_686)
                    {
                        _694 = _682.xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _694 = -_680.xyz;
                    }
                    float3 _695 = fast::normalize(_694);
                    float3 _697 = fast::normalize(_695 + _244);
                    float _699 = fast::clamp(dot(_327, _695), 0.0, 1.0);
                    float _701 = fast::clamp(dot(_327, _697), 0.0, 1.0);
                    float3 _704 = _395 * 1.0;
                    float _709 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_244, _697), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float _733;
                    if (_686)
                    {
                        float _717 = length(_694);
                        float _732;
                        do
                        {
                            if (_680.w <= 0.0)
                            {
                                _732 = 1.0 / powr(_717, 2.0);
                                break;
                            }
                            _732 = precise::max(precise::min(1.0 - powr(_717 / _680.w, 4.0), 1.0), 0.0) / powr(_717, 2.0);
                            break;
                        } while(false);
                        _733 = _732;
                    }
                    else
                    {
                        _733 = 1.0;
                    }
                    float _757;
                    if (_685 == 2u)
                    {
                        float _756;
                        do
                        {
                            float _745 = dot(fast::normalize(_680.xyz), fast::normalize(-_694));
                            if (_745 > _683.x)
                            {
                                if (_745 < _682.w)
                                {
                                    float _754 = (_745 - _683.x) / (_682.w - _683.x);
                                    _756 = _754 * _754;
                                    break;
                                }
                                _756 = 1.0;
                                break;
                            }
                            _756 = 0.0;
                            break;
                        } while(false);
                        _757 = _756;
                    }
                    else
                    {
                        _757 = 1.0;
                    }
                    float3 _763 = (_681.xyz * ((_733 * _757) * _681.w)) * _699;
                    float3 _802;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _774;
                        float _771 = precise::max(_584, 0.00202500005252659320831298828125);
                        float _791;
                        do
                        {
                            _774 = _771 * _771;
                            float _776 = 1.0 - _774;
                            float _786 = (_699 * sqrt(((_515 * _515) * _776) + _774)) + (_515 * sqrt(((_699 * _699) * _776) + _774));
                            if (_786 > 0.0)
                            {
                                _791 = 0.5 / _786;
                                break;
                            }
                            _791 = 0.0;
                            break;
                        } while(false);
                        float _795 = ((_701 * _701) * (_774 - 1.0)) + 1.0;
                        _802 = _763 * float3(_791 * (_774 / ((3.1415927410125732421875 * _795) * _795)));
                    }
                    else
                    {
                        _802 = float3(0.0);
                    }
                    uint _809 = uint(precise::max(_683.z, 0.0));
                    uint _812 = uint(precise::max(_683.w, 1.0));
                    bool _813 = _683.z >= 0.0;
                    uint _880;
                    bool _881;
                    if (_685 == 0u)
                    {
                        float _822 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _824;
                        bool _827;
                        _824 = _809;
                        _827 = false;
                        bool _828;
                        uint _825;
                        for (uint _829 = 0u; _829 < _812; _824 = _825, _827 = _828, _829++)
                        {
                            bool _834 = !_827;
                            bool _841;
                            if (_834)
                            {
                                _841 = _822 <= Shadows.shadowRects[_809 + _829].w;
                            }
                            else
                            {
                                _841 = false;
                            }
                            if (_841)
                            {
                                _825 = _809 + _829;
                            }
                            else
                            {
                                _825 = _824;
                            }
                            _828 = _834 ? _841 : true;
                        }
                        _880 = _824;
                        _881 = _813 ? _827 : false;
                    }
                    else
                    {
                        uint _879;
                        if (_685 == 1u)
                        {
                            float3 _850 = in.in_var_WORLD_POSITION - _682.xyz;
                            float3 _851 = abs(_850);
                            float _861 = _851.x;
                            float _862 = _851.y;
                            bool _868;
                            if (_861 >= _862)
                            {
                                _868 = _861 >= _851.z;
                            }
                            else
                            {
                                _868 = false;
                            }
                            uint _875;
                            if (_868)
                            {
                                _875 = (_850.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _875 = (_862 >= _851.z) ? ((_850.y >= 0.0) ? 2u : 3u) : ((_850.z >= 0.0) ? 4u : 5u);
                            }
                            _879 = _809 + min(_875, (_812 - 1u));
                        }
                        else
                        {
                            _879 = _809;
                        }
                        _880 = _879;
                        _881 = _813;
                    }
                    float _1050;
                    if (_881)
                    {
                        bool _889 = Shadows.shadowParams[_880].y > 0.5;
                        float _899;
                        if (_889)
                        {
                            _899 = Shadows.shadowParams[_880].x * precise::max(length(in.in_var_WORLD_POSITION - _682.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _899 = Shadows.shadowParams[_880].x;
                        }
                        float4 _911 = Shadows.shadowMatrices[_880] * float4(in.in_var_WORLD_POSITION + (_277 * (Lights.shadowInfo.x * _899)), 1.0);
                        float _913 = _911.w;
                        float3 _917 = _911.xyz / float3(precise::max(abs(_913), 9.9999996826552253889678874634872e-21));
                        bool _923;
                        if (_913 > 0.0)
                        {
                            _923 = _917.z >= 0.0;
                        }
                        else
                        {
                            _923 = false;
                        }
                        bool _928;
                        if (_923)
                        {
                            _928 = _917.z <= 1.0;
                        }
                        else
                        {
                            _928 = false;
                        }
                        bool _934;
                        if (_928)
                        {
                            _934 = abs(_917.x) <= 1.0;
                        }
                        else
                        {
                            _934 = false;
                        }
                        bool _940;
                        if (_934)
                        {
                            _940 = abs(_917.y) <= 1.0;
                        }
                        else
                        {
                            _940 = false;
                        }
                        float _942 = fast::clamp(_917.z, 0.0, 1.0);
                        float _960;
                        do
                        {
                            if (_889)
                            {
                                float _949 = Shadows.shadowParams[_880].z - Shadows.shadowParams[_880].w;
                                _960 = ((Shadows.shadowParams[_880].z * Shadows.shadowParams[_880].w) / _949) / (_942 + (Shadows.shadowParams[_880].w / _949));
                                break;
                            }
                            _960 = Shadows.shadowParams[_880].z + (_942 * (Shadows.shadowParams[_880].w - Shadows.shadowParams[_880].z));
                            break;
                        } while(false);
                        float _964 = _960 - (Lights.shadowInfo.y * _899);
                        int2 _978 = int2(Shadows.shadowRects[_880].xy);
                        int2 _982 = (_978 + int2(Shadows.shadowRects[_880].zz)) - int2(1);
                        int2 _985 = clamp(int2(floor(Shadows.shadowRects[_880].xy + (float2(fast::clamp((_917.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_917.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_880].z))), _978, _982);
                        int _989 = int(Lights.lightInfo.z != 0u);
                        int _990 = -_989;
                        float _992;
                        float _995;
                        _992 = 0.0;
                        _995 = 0.0;
                        float _993;
                        float _996;
                        for (int _997 = _990; _997 <= _989; _992 = _993, _995 = _996, _997++)
                        {
                            _993 = _992;
                            _996 = _995;
                            float _1003;
                            float _1005;
                            for (int _1006 = _990; _1006 <= _989; _993 = _1003, _996 = _1005, _1006++)
                            {
                                float4 _1023 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_985 + int2(_1006, _997), _978, _982)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1024 = _1023.x;
                                float _1042;
                                do
                                {
                                    if (_889)
                                    {
                                        float _1031 = Shadows.shadowParams[_880].z - Shadows.shadowParams[_880].w;
                                        _1042 = ((Shadows.shadowParams[_880].z * Shadows.shadowParams[_880].w) / _1031) / (_1024 + (Shadows.shadowParams[_880].w / _1031));
                                        break;
                                    }
                                    _1042 = Shadows.shadowParams[_880].z + (_1024 * (Shadows.shadowParams[_880].w - Shadows.shadowParams[_880].z));
                                    break;
                                } while(false);
                                _1005 = _996 + float(_1042 >= _964);
                                _1003 = _993 + 1.0;
                            }
                        }
                        float _1049;
                        if (_940)
                        {
                            _1049 = _995 / _992;
                        }
                        else
                        {
                            _1049 = 1.0;
                        }
                        _1050 = _1049;
                    }
                    else
                    {
                        _1050 = 1.0;
                    }
                    _641 = _640 + (mix(mix(_763 * (_239.xyz * float3(0.3183098733425140380859375)), _802, _704 + ((float3(1.0) - _704) * _709)), (_239.xyz + (_538 * _709)) * _802, _576) * _1050);
                }
                _1053 = _583 + _640;
            }
            else
            {
                _1053 = _583;
            }
            _1706 = _1053;
        }
        else
        {
            float3 _1143;
            if ((Frame.featureFlags.x & 1u) != 0u)
            {
                float3 _1071 = _327 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
                float _1078 = _1071.y;
                float _1084 = _1071.z;
                float _1090 = _1071.x;
                _1143 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _1078)) + (Frame.shIrradiance[2].xyz * _1084)) + (Frame.shIrradiance[3].xyz * _1090)) + (Frame.shIrradiance[4].xyz * (_1090 * _1078))) + (Frame.shIrradiance[5].xyz * (_1078 * _1084))) + (Frame.shIrradiance[6].xyz * (((3.0 * _1084) * _1084) - 1.0))) + (Frame.shIrradiance[7].xyz * (_1090 * _1084))) + (Frame.shIrradiance[8].xyz * ((_1090 * _1090) - (_1078 * _1078))), float3(0.0));
            }
            else
            {
                _1143 = irradianceEnvTexture.sample(envSampler, (_327 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
            }
            float3 _1171 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_244, _327)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_359 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _1173 = fast::clamp(dot(_327, _244), 0.0, 1.0);
            float2 _1175 = fast::clamp(float2(_1173, _359), float2(0.0), float2(1.0));
            float4 _1179 = brdfLutTexture.sample(brdfLutSampler, _1175);
            float3 _1181 = float3(1.0 - _359);
            float _1185 = powr(1.0 - _1173, 5.0);
            float _1188 = _1179.x;
            float _1190 = _1179.y;
            float3 _1193 = (((_239.xyz + ((precise::max(_1181, _239.xyz) - _239.xyz) * _1185)) * _1188) + float3(_1190)) * 1.0;
            float _1195 = 1.0 - (_1188 + _1190);
            float3 _1196 = float3(1.0) - _239.xyz;
            float3 _1199 = (_239.xyz + (_1196 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _1210 = brdfLutTexture.sample(brdfLutSampler, _1175);
            float _1215 = _1210.x;
            float _1217 = _1210.y;
            float3 _1220 = (((float3(0.039999999105930328369140625) + ((precise::max(_1181, float3(0.039999999105930328369140625)) - float3(0.039999999105930328369140625)) * _1185)) * _1215) + float3(_1217)) * 1.0;
            float _1222 = 1.0 - (_1215 + _1217);
            float3 _1230 = float3(_354);
            float3 _1237 = mix(mix((_1143 * Frame.iblParams.y) * _239.xyz, _1171, _1220 + (((_1220 * _1222) * float3(0.085714280605316162109375)) / (float3(1.0) - (float3(0.085714280605316162109375) * _1222)))), (_1193 + (((_1193 * _1195) * _1199) / (float3(1.0) - (_1199 * _1195)))) * _1171, _1230) * (1.0 + (Material.pbrParams.w * (_382 - 1.0)));
            float _1238 = _359 * _359;
            float3 _1705;
            if (Lights.lightInfo.x != 0u)
            {
                bool _1248 = (Frame.featureFlags.x & 4u) != 0u;
                uint2 _1292;
                if (_1248)
                {
                    uint2 _1266 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                    _1292 = clusterCells._m0[_1266.x + (Frame.clusterDim.x * (_1266.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
                }
                else
                {
                    _1292 = uint2(0u, min(Lights.lightInfo.x, 64u));
                }
                float3 _1294;
                _1294 = float3(0.0);
                float3 _1295;
                for (uint _1297 = 0u; _1297 < _1292.y; _1294 = _1295, _1297++)
                {
                    uint _1304 = _1292.x + _1297;
                    float4 _1334;
                    float4 _1335;
                    float4 _1336;
                    float4 _1337;
                    if (_1248)
                    {
                        uint _1310 = 4u * clusterIndices._m0[_1304];
                        _1334 = clusterLights._m0[_1310];
                        _1335 = clusterLights._m0[_1310 + 1u];
                        _1336 = clusterLights._m0[_1310 + 2u];
                        _1337 = clusterLights._m0[_1310 + 3u];
                    }
                    else
                    {
                        uint _1322 = 4u * _1304;
                        _1334 = Lights.lights[_1322];
                        _1335 = Lights.lights[_1322 + 1u];
                        _1336 = Lights.lights[_1322 + 2u];
                        _1337 = Lights.lights[_1322 + 3u];
                    }
                    uint _1339 = uint(_1337.y);
                    bool _1340 = _1339 != 0u;
                    float3 _1348;
                    if (_1340)
                    {
                        _1348 = _1336.xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _1348 = -_1334.xyz;
                    }
                    float3 _1349 = fast::normalize(_1348);
                    float3 _1351 = fast::normalize(_1349 + _244);
                    float _1353 = fast::clamp(dot(_327, _1349), 0.0, 1.0);
                    float _1355 = fast::clamp(dot(_327, _1351), 0.0, 1.0);
                    float _1361 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_244, _1351), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float _1385;
                    if (_1340)
                    {
                        float _1369 = length(_1348);
                        float _1384;
                        do
                        {
                            if (_1334.w <= 0.0)
                            {
                                _1384 = 1.0 / powr(_1369, 2.0);
                                break;
                            }
                            _1384 = precise::max(precise::min(1.0 - powr(_1369 / _1334.w, 4.0), 1.0), 0.0) / powr(_1369, 2.0);
                            break;
                        } while(false);
                        _1385 = _1384;
                    }
                    else
                    {
                        _1385 = 1.0;
                    }
                    float _1409;
                    if (_1339 == 2u)
                    {
                        float _1408;
                        do
                        {
                            float _1397 = dot(fast::normalize(_1334.xyz), fast::normalize(-_1348));
                            if (_1397 > _1337.x)
                            {
                                if (_1397 < _1336.w)
                                {
                                    float _1406 = (_1397 - _1337.x) / (_1336.w - _1337.x);
                                    _1408 = _1406 * _1406;
                                    break;
                                }
                                _1408 = 1.0;
                                break;
                            }
                            _1408 = 0.0;
                            break;
                        } while(false);
                        _1409 = _1408;
                    }
                    else
                    {
                        _1409 = 1.0;
                    }
                    float3 _1415 = (_1335.xyz * ((_1385 * _1409) * _1335.w)) * _1353;
                    float3 _1454;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _1426;
                        float _1423 = precise::max(_1238, 0.00202500005252659320831298828125);
                        float _1443;
                        do
                        {
                            _1426 = _1423 * _1423;
                            float _1428 = 1.0 - _1426;
                            float _1438 = (_1353 * sqrt(((_1173 * _1173) * _1428) + _1426)) + (_1173 * sqrt(((_1353 * _1353) * _1428) + _1426));
                            if (_1438 > 0.0)
                            {
                                _1443 = 0.5 / _1438;
                                break;
                            }
                            _1443 = 0.0;
                            break;
                        } while(false);
                        float _1447 = ((_1355 * _1355) * (_1426 - 1.0)) + 1.0;
                        _1454 = _1415 * float3(_1443 * (_1426 / ((3.1415927410125732421875 * _1447) * _1447)));
                    }
                    else
                    {
                        _1454 = float3(0.0);
                    }
                    uint _1461 = uint(precise::max(_1337.z, 0.0));
                    uint _1464 = uint(precise::max(_1337.w, 1.0));
                    bool _1465 = _1337.z >= 0.0;
                    uint _1532;
                    bool _1533;
                    if (_1339 == 0u)
                    {
                        float _1474 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1476;
                        bool _1479;
                        _1476 = _1461;
                        _1479 = false;
                        bool _1480;
                        uint _1477;
                        for (uint _1481 = 0u; _1481 < _1464; _1476 = _1477, _1479 = _1480, _1481++)
                        {
                            bool _1486 = !_1479;
                            bool _1493;
                            if (_1486)
                            {
                                _1493 = _1474 <= Shadows.shadowRects[_1461 + _1481].w;
                            }
                            else
                            {
                                _1493 = false;
                            }
                            if (_1493)
                            {
                                _1477 = _1461 + _1481;
                            }
                            else
                            {
                                _1477 = _1476;
                            }
                            _1480 = _1486 ? _1493 : true;
                        }
                        _1532 = _1476;
                        _1533 = _1465 ? _1479 : false;
                    }
                    else
                    {
                        uint _1531;
                        if (_1339 == 1u)
                        {
                            float3 _1502 = in.in_var_WORLD_POSITION - _1336.xyz;
                            float3 _1503 = abs(_1502);
                            float _1513 = _1503.x;
                            float _1514 = _1503.y;
                            bool _1520;
                            if (_1513 >= _1514)
                            {
                                _1520 = _1513 >= _1503.z;
                            }
                            else
                            {
                                _1520 = false;
                            }
                            uint _1527;
                            if (_1520)
                            {
                                _1527 = (_1502.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1527 = (_1514 >= _1503.z) ? ((_1502.y >= 0.0) ? 2u : 3u) : ((_1502.z >= 0.0) ? 4u : 5u);
                            }
                            _1531 = _1461 + min(_1527, (_1464 - 1u));
                        }
                        else
                        {
                            _1531 = _1461;
                        }
                        _1532 = _1531;
                        _1533 = _1465;
                    }
                    float _1702;
                    if (_1533)
                    {
                        bool _1541 = Shadows.shadowParams[_1532].y > 0.5;
                        float _1551;
                        if (_1541)
                        {
                            _1551 = Shadows.shadowParams[_1532].x * precise::max(length(in.in_var_WORLD_POSITION - _1336.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1551 = Shadows.shadowParams[_1532].x;
                        }
                        float4 _1563 = Shadows.shadowMatrices[_1532] * float4(in.in_var_WORLD_POSITION + (_277 * (Lights.shadowInfo.x * _1551)), 1.0);
                        float _1565 = _1563.w;
                        float3 _1569 = _1563.xyz / float3(precise::max(abs(_1565), 9.9999996826552253889678874634872e-21));
                        bool _1575;
                        if (_1565 > 0.0)
                        {
                            _1575 = _1569.z >= 0.0;
                        }
                        else
                        {
                            _1575 = false;
                        }
                        bool _1580;
                        if (_1575)
                        {
                            _1580 = _1569.z <= 1.0;
                        }
                        else
                        {
                            _1580 = false;
                        }
                        bool _1586;
                        if (_1580)
                        {
                            _1586 = abs(_1569.x) <= 1.0;
                        }
                        else
                        {
                            _1586 = false;
                        }
                        bool _1592;
                        if (_1586)
                        {
                            _1592 = abs(_1569.y) <= 1.0;
                        }
                        else
                        {
                            _1592 = false;
                        }
                        float _1594 = fast::clamp(_1569.z, 0.0, 1.0);
                        float _1612;
                        do
                        {
                            if (_1541)
                            {
                                float _1601 = Shadows.shadowParams[_1532].z - Shadows.shadowParams[_1532].w;
                                _1612 = ((Shadows.shadowParams[_1532].z * Shadows.shadowParams[_1532].w) / _1601) / (_1594 + (Shadows.shadowParams[_1532].w / _1601));
                                break;
                            }
                            _1612 = Shadows.shadowParams[_1532].z + (_1594 * (Shadows.shadowParams[_1532].w - Shadows.shadowParams[_1532].z));
                            break;
                        } while(false);
                        float _1616 = _1612 - (Lights.shadowInfo.y * _1551);
                        int2 _1630 = int2(Shadows.shadowRects[_1532].xy);
                        int2 _1634 = (_1630 + int2(Shadows.shadowRects[_1532].zz)) - int2(1);
                        int2 _1637 = clamp(int2(floor(Shadows.shadowRects[_1532].xy + (float2(fast::clamp((_1569.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1569.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1532].z))), _1630, _1634);
                        int _1641 = int(Lights.lightInfo.z != 0u);
                        int _1642 = -_1641;
                        float _1644;
                        float _1647;
                        _1644 = 0.0;
                        _1647 = 0.0;
                        float _1645;
                        float _1648;
                        for (int _1649 = _1642; _1649 <= _1641; _1644 = _1645, _1647 = _1648, _1649++)
                        {
                            _1645 = _1644;
                            _1648 = _1647;
                            float _1655;
                            float _1657;
                            for (int _1658 = _1642; _1658 <= _1641; _1645 = _1655, _1648 = _1657, _1658++)
                            {
                                float4 _1675 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1637 + int2(_1658, _1649), _1630, _1634)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1676 = _1675.x;
                                float _1694;
                                do
                                {
                                    if (_1541)
                                    {
                                        float _1683 = Shadows.shadowParams[_1532].z - Shadows.shadowParams[_1532].w;
                                        _1694 = ((Shadows.shadowParams[_1532].z * Shadows.shadowParams[_1532].w) / _1683) / (_1676 + (Shadows.shadowParams[_1532].w / _1683));
                                        break;
                                    }
                                    _1694 = Shadows.shadowParams[_1532].z + (_1676 * (Shadows.shadowParams[_1532].w - Shadows.shadowParams[_1532].z));
                                    break;
                                } while(false);
                                _1657 = _1648 + float(_1694 >= _1616);
                                _1655 = _1645 + 1.0;
                            }
                        }
                        float _1701;
                        if (_1592)
                        {
                            _1701 = _1647 / _1644;
                        }
                        else
                        {
                            _1701 = 1.0;
                        }
                        _1702 = _1701;
                    }
                    else
                    {
                        _1702 = 1.0;
                    }
                    _1295 = _1294 + (mix(mix(_1415 * (_239.xyz * float3(0.3183098733425140380859375)), _1454, float3(0.039999999105930328369140625) + (float3(0.959999978542327880859375) * _1361)), (_239.xyz + (_1196 * _1361)) * _1454, _1230) * _1702);
                }
                _1705 = _1237 + _1294;
            }
            else
            {
                _1705 = _1237;
            }
            _1706 = _1705;
        }
        float2 _1713 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1728 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1713) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1713) + Material.uvTransform[9u].z));
        float3 _1736 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1728.xyz;
        float3 _1744;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1744 = _1736 + _239.xyz;
        }
        else
        {
            _1744 = _1736 + _1706;
        }
        float4 _1755;
        if (Material.materialFlags.x == 1u)
        {
            if (_239.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1754;
            _1754.w = 1.0;
            _1755 = _1754;
        }
        else
        {
            _1755 = _239;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1842 = float4(_1744, _1755.w);
            break;
        }
        float3 _1772 = _1744 * Frame.iblParams.x;
        float3 _1831;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1815;
            do
            {
                float _1783 = precise::min(_1772.x, precise::min(_1772.y, _1772.z));
                float _1791;
                if (_1783 < 0.07999999821186065673828125)
                {
                    _1791 = _1783 - ((6.25 * _1783) * _1783);
                }
                else
                {
                    _1791 = 0.039999999105930328369140625;
                }
                float3 _1793 = _1772 - float3(_1791);
                float _1798 = precise::max(_1793.x, precise::max(_1793.y, _1793.z));
                if (_1798 < 0.7599999904632568359375)
                {
                    _1815 = _1793;
                    break;
                }
                float _1804 = 1.0 - (0.0576000027358531951904296875 / (_1798 + (-0.519999980926513671875)));
                _1815 = mix(_1793 * (_1804 / _1798), float3(1.0) * _1804, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1798 - _1804)) + 1.0))));
                break;
            } while(false);
            _1831 = _1815;
        }
        else
        {
            float3 _1830;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1819 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1772;
                _1830 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1819 * (_1819 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1819 * ((_1819 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1830 = _1772;
            }
            _1831 = _1830;
        }
        float3 _1836;
        if (Frame.frameFlags.x != 0u)
        {
            _1836 = powr(_1831, float3(0.454545438289642333984375));
        }
        else
        {
            _1836 = _1831;
        }
        _1842 = float4(_1836, _1755.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1842;
    return out;
}

