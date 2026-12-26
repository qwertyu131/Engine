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

constant float4 _193 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], const device type_StructuredBuffer_v4float& clusterLights [[buffer(3)]], const device type_StructuredBuffer_v2uint& clusterCells [[buffer(4)]], const device type_StructuredBuffer_uint& clusterIndices [[buffer(5)]], constant type_Material& Material [[buffer(6)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texture2d<float> shadowAtlas [[texture(3)]], texture2d<float> ssaoTexture [[texture(4)]], texture2d<float> baseColorTexture [[texture(5)]], texture2d<float> metallicRoughnessTexture [[texture(6)]], texture2d<float> normalTexture [[texture(7)]], texture2d<float> occlusionTexture [[texture(8)]], texture2d<float> emissiveTexture [[texture(9)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler baseColorSampler [[sampler(3)]], sampler metallicRoughnessSampler [[sampler(4)]], sampler normalSampler [[sampler(5)]], sampler occlusionSampler [[sampler(6)]], sampler emissiveSampler [[sampler(7)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _1861;
    do
    {
        float2 _216 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _231 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _216) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _216) + Material.uvTransform[1u].z));
        float4 _233 = (Material.baseColorFactor * _231) * in.in_var_COLOR0;
        float4 _240;
        if (Material.materialFlags.x == 0u)
        {
            float4 _239 = _233;
            _239.w = 1.0;
            _240 = _239;
        }
        else
        {
            _240 = _233;
        }
        float3 _244 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _245 = fast::normalize(_244);
        float3 _246 = fast::normalize(in.in_var_TANGENT);
        float3 _247 = fast::normalize(in.in_var_BINORMAL);
        float3 _248 = fast::normalize(in.in_var_NORMAL);
        float3 _249 = dfdx(in.in_var_WORLD_POSITION);
        float3 _250 = dfdy(in.in_var_WORLD_POSITION);
        float3 _251 = cross(_249, _250);
        float3 _269;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _268;
            if (dot(_251, _251) > 1.0000000031710768509710513471353e-30)
            {
                float3 _260 = fast::normalize(_251);
                float3 _267;
                if (dot(_260, _244) < 0.0)
                {
                    _267 = -_260;
                }
                else
                {
                    _267 = _260;
                }
                _268 = _267;
            }
            else
            {
                _268 = _248;
            }
            _269 = _268;
        }
        else
        {
            _269 = _248;
        }
        float3 _276;
        float3 _277;
        float3 _278;
        if (!gl_FrontFacing)
        {
            _276 = -_247;
            _277 = -_246;
            _278 = -_269;
        }
        else
        {
            _276 = _247;
            _277 = _246;
            _278 = _269;
        }
        float2 _285 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _300 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _285) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _285) + Material.uvTransform[5u].z));
        bool _309;
        if (Material.materialFlags.z != 0u)
        {
            _309 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _309 = false;
        }
        float3 _328;
        if (_309)
        {
            float3 _318 = fast::normalize(((_300.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _328 = fast::normalize(((_277 * _318.x) + (_276 * _318.y)) + (_278 * _318.z));
        }
        else
        {
            _328 = _278;
        }
        float2 _335 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _350 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _335) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _335) + Material.uvTransform[3u].z));
        float _355 = fast::clamp(Material.pbrParams.x * _350.z, 0.0, 1.0);
        float _360 = fast::clamp(Material.pbrParams.y * _350.y, 0.0, 1.0);
        float2 _367 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _382 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _367) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _367) + Material.uvTransform[7u].z));
        float _383 = _382.x;
        bool _391;
        if ((Frame.featureFlags.x & 2u) != 0u)
        {
            _391 = Material.materialFlags.x != 2u;
        }
        else
        {
            _391 = false;
        }
        float _405;
        if (_391)
        {
            _405 = precise::min(_383, ssaoTexture.sample(shadowSampler, (gl_FragCoord.xy * Frame.aoScale.xy), level(0.0)).x);
        }
        else
        {
            _405 = _383;
        }
        float3 _1725;
        if (Material.materialFlags2.x != 0u)
        {
            float3 _418 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
            float3 _506;
            if ((Frame.featureFlags.x & 1u) != 0u)
            {
                float3 _434 = _328 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
                float _441 = _434.y;
                float _447 = _434.z;
                float _453 = _434.x;
                _506 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _441)) + (Frame.shIrradiance[2].xyz * _447)) + (Frame.shIrradiance[3].xyz * _453)) + (Frame.shIrradiance[4].xyz * (_453 * _441))) + (Frame.shIrradiance[5].xyz * (_441 * _447))) + (Frame.shIrradiance[6].xyz * (((3.0 * _447) * _447) - 1.0))) + (Frame.shIrradiance[7].xyz * (_453 * _447))) + (Frame.shIrradiance[8].xyz * ((_453 * _453) - (_441 * _441))), float3(0.0));
            }
            else
            {
                _506 = irradianceEnvTexture.sample(envSampler, (_328 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
            }
            float3 _534 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_245, _328)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_360 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _536 = fast::clamp(dot(_328, _245), 0.0, 1.0);
            float2 _538 = fast::clamp(float2(_536, _360), float2(0.0), float2(1.0));
            float4 _542 = brdfLutTexture.sample(brdfLutSampler, _538);
            float3 _544 = float3(1.0 - _360);
            float _548 = powr(1.0 - _536, 5.0);
            float _551 = _542.x;
            float _553 = _542.y;
            float3 _556 = (((_240.xyz + ((precise::max(_544, _240.xyz) - _240.xyz) * _548)) * _551) + float3(_553)) * 1.0;
            float _558 = 1.0 - (_551 + _553);
            float3 _559 = float3(1.0) - _240.xyz;
            float3 _562 = (_240.xyz + (_559 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _573 = brdfLutTexture.sample(brdfLutSampler, _538);
            float _578 = _573.x;
            float _580 = _573.y;
            float3 _583 = (((_418 + ((precise::max(_544, _418) - _418) * _548)) * _578) + float3(_580)) * 1.0;
            float _585 = 1.0 - (_578 + _580);
            float3 _589 = (_418 + ((float3(1.0) - _418) * float3(0.0476190485060214996337890625))) * 1.0;
            float3 _597 = float3(_355);
            float3 _604 = mix(mix((_506 * Frame.iblParams.y) * _240.xyz, _534, _583 + (((_583 * _585) * _589) / (float3(1.0) - (_589 * _585)))), (_556 + (((_556 * _558) * _562) / (float3(1.0) - (_562 * _558)))) * _534, _597) * (1.0 + (Material.pbrParams.w * (_405 - 1.0)));
            float _605 = _360 * _360;
            float3 _1074;
            if (Lights.lightInfo.x != 0u)
            {
                bool _615 = (Frame.featureFlags.x & 4u) != 0u;
                uint2 _659;
                if (_615)
                {
                    uint2 _633 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                    _659 = clusterCells._m0[_633.x + (Frame.clusterDim.x * (_633.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
                }
                else
                {
                    _659 = uint2(0u, min(Lights.lightInfo.x, 64u));
                }
                float3 _661;
                _661 = float3(0.0);
                float3 _662;
                for (uint _664 = 0u; _664 < _659.y; _661 = _662, _664++)
                {
                    uint _671 = _659.x + _664;
                    float4 _701;
                    float4 _702;
                    float4 _703;
                    float4 _704;
                    if (_615)
                    {
                        uint _677 = 4u * clusterIndices._m0[_671];
                        _701 = clusterLights._m0[_677];
                        _702 = clusterLights._m0[_677 + 1u];
                        _703 = clusterLights._m0[_677 + 2u];
                        _704 = clusterLights._m0[_677 + 3u];
                    }
                    else
                    {
                        uint _689 = 4u * _671;
                        _701 = Lights.lights[_689];
                        _702 = Lights.lights[_689 + 1u];
                        _703 = Lights.lights[_689 + 2u];
                        _704 = Lights.lights[_689 + 3u];
                    }
                    uint _706 = uint(_704.y);
                    bool _707 = _706 != 0u;
                    float3 _715;
                    if (_707)
                    {
                        _715 = _703.xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _715 = -_701.xyz;
                    }
                    float3 _716 = fast::normalize(_715);
                    float3 _718 = fast::normalize(_716 + _245);
                    float _720 = fast::clamp(dot(_328, _716), 0.0, 1.0);
                    float _722 = fast::clamp(dot(_328, _718), 0.0, 1.0);
                    float3 _725 = _418 * 1.0;
                    float _730 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_245, _718), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float _754;
                    if (_707)
                    {
                        float _738 = length(_715);
                        float _753;
                        do
                        {
                            if (_701.w <= 0.0)
                            {
                                _753 = 1.0 / powr(_738, 2.0);
                                break;
                            }
                            _753 = precise::max(precise::min(1.0 - powr(_738 / _701.w, 4.0), 1.0), 0.0) / powr(_738, 2.0);
                            break;
                        } while(false);
                        _754 = _753;
                    }
                    else
                    {
                        _754 = 1.0;
                    }
                    float _778;
                    if (_706 == 2u)
                    {
                        float _777;
                        do
                        {
                            float _766 = dot(fast::normalize(_701.xyz), fast::normalize(-_715));
                            if (_766 > _704.x)
                            {
                                if (_766 < _703.w)
                                {
                                    float _775 = (_766 - _704.x) / (_703.w - _704.x);
                                    _777 = _775 * _775;
                                    break;
                                }
                                _777 = 1.0;
                                break;
                            }
                            _777 = 0.0;
                            break;
                        } while(false);
                        _778 = _777;
                    }
                    else
                    {
                        _778 = 1.0;
                    }
                    float3 _784 = (_702.xyz * ((_754 * _778) * _702.w)) * _720;
                    float3 _823;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _795;
                        float _792 = precise::max(_605, 0.00202500005252659320831298828125);
                        float _812;
                        do
                        {
                            _795 = _792 * _792;
                            float _797 = 1.0 - _795;
                            float _807 = (_720 * sqrt(((_536 * _536) * _797) + _795)) + (_536 * sqrt(((_720 * _720) * _797) + _795));
                            if (_807 > 0.0)
                            {
                                _812 = 0.5 / _807;
                                break;
                            }
                            _812 = 0.0;
                            break;
                        } while(false);
                        float _816 = ((_722 * _722) * (_795 - 1.0)) + 1.0;
                        _823 = _784 * float3(_812 * (_795 / ((3.1415927410125732421875 * _816) * _816)));
                    }
                    else
                    {
                        _823 = float3(0.0);
                    }
                    uint _830 = uint(precise::max(_704.z, 0.0));
                    uint _833 = uint(precise::max(_704.w, 1.0));
                    bool _834 = _704.z >= 0.0;
                    uint _901;
                    bool _902;
                    if (_706 == 0u)
                    {
                        float _843 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _845;
                        bool _848;
                        _845 = _830;
                        _848 = false;
                        bool _849;
                        uint _846;
                        for (uint _850 = 0u; _850 < _833; _845 = _846, _848 = _849, _850++)
                        {
                            bool _855 = !_848;
                            bool _862;
                            if (_855)
                            {
                                _862 = _843 <= Shadows.shadowRects[_830 + _850].w;
                            }
                            else
                            {
                                _862 = false;
                            }
                            if (_862)
                            {
                                _846 = _830 + _850;
                            }
                            else
                            {
                                _846 = _845;
                            }
                            _849 = _855 ? _862 : true;
                        }
                        _901 = _845;
                        _902 = _834 ? _848 : false;
                    }
                    else
                    {
                        uint _900;
                        if (_706 == 1u)
                        {
                            float3 _871 = in.in_var_WORLD_POSITION - _703.xyz;
                            float3 _872 = abs(_871);
                            float _882 = _872.x;
                            float _883 = _872.y;
                            bool _889;
                            if (_882 >= _883)
                            {
                                _889 = _882 >= _872.z;
                            }
                            else
                            {
                                _889 = false;
                            }
                            uint _896;
                            if (_889)
                            {
                                _896 = (_871.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _896 = (_883 >= _872.z) ? ((_871.y >= 0.0) ? 2u : 3u) : ((_871.z >= 0.0) ? 4u : 5u);
                            }
                            _900 = _830 + min(_896, (_833 - 1u));
                        }
                        else
                        {
                            _900 = _830;
                        }
                        _901 = _900;
                        _902 = _834;
                    }
                    float _1071;
                    if (_902)
                    {
                        bool _910 = Shadows.shadowParams[_901].y > 0.5;
                        float _920;
                        if (_910)
                        {
                            _920 = Shadows.shadowParams[_901].x * precise::max(length(in.in_var_WORLD_POSITION - _703.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _920 = Shadows.shadowParams[_901].x;
                        }
                        float4 _932 = Shadows.shadowMatrices[_901] * float4(in.in_var_WORLD_POSITION + (_278 * (Lights.shadowInfo.x * _920)), 1.0);
                        float _934 = _932.w;
                        float3 _938 = _932.xyz / float3(precise::max(abs(_934), 9.9999996826552253889678874634872e-21));
                        bool _944;
                        if (_934 > 0.0)
                        {
                            _944 = _938.z >= 0.0;
                        }
                        else
                        {
                            _944 = false;
                        }
                        bool _949;
                        if (_944)
                        {
                            _949 = _938.z <= 1.0;
                        }
                        else
                        {
                            _949 = false;
                        }
                        bool _955;
                        if (_949)
                        {
                            _955 = abs(_938.x) <= 1.0;
                        }
                        else
                        {
                            _955 = false;
                        }
                        bool _961;
                        if (_955)
                        {
                            _961 = abs(_938.y) <= 1.0;
                        }
                        else
                        {
                            _961 = false;
                        }
                        float _963 = fast::clamp(_938.z, 0.0, 1.0);
                        float _981;
                        do
                        {
                            if (_910)
                            {
                                float _970 = Shadows.shadowParams[_901].z - Shadows.shadowParams[_901].w;
                                _981 = ((Shadows.shadowParams[_901].z * Shadows.shadowParams[_901].w) / _970) / (_963 + (Shadows.shadowParams[_901].w / _970));
                                break;
                            }
                            _981 = Shadows.shadowParams[_901].z + (_963 * (Shadows.shadowParams[_901].w - Shadows.shadowParams[_901].z));
                            break;
                        } while(false);
                        float _985 = _981 - (Lights.shadowInfo.y * _920);
                        int2 _999 = int2(Shadows.shadowRects[_901].xy);
                        int2 _1003 = (_999 + int2(Shadows.shadowRects[_901].zz)) - int2(1);
                        int2 _1006 = clamp(int2(floor(Shadows.shadowRects[_901].xy + (float2(fast::clamp((_938.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_938.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_901].z))), _999, _1003);
                        int _1010 = int(Lights.lightInfo.z != 0u);
                        int _1011 = -_1010;
                        float _1013;
                        float _1016;
                        _1013 = 0.0;
                        _1016 = 0.0;
                        float _1014;
                        float _1017;
                        for (int _1018 = _1011; _1018 <= _1010; _1013 = _1014, _1016 = _1017, _1018++)
                        {
                            _1014 = _1013;
                            _1017 = _1016;
                            float _1024;
                            float _1026;
                            for (int _1027 = _1011; _1027 <= _1010; _1014 = _1024, _1017 = _1026, _1027++)
                            {
                                float4 _1044 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1006 + int2(_1027, _1018), _999, _1003)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1045 = _1044.x;
                                float _1063;
                                do
                                {
                                    if (_910)
                                    {
                                        float _1052 = Shadows.shadowParams[_901].z - Shadows.shadowParams[_901].w;
                                        _1063 = ((Shadows.shadowParams[_901].z * Shadows.shadowParams[_901].w) / _1052) / (_1045 + (Shadows.shadowParams[_901].w / _1052));
                                        break;
                                    }
                                    _1063 = Shadows.shadowParams[_901].z + (_1045 * (Shadows.shadowParams[_901].w - Shadows.shadowParams[_901].z));
                                    break;
                                } while(false);
                                _1026 = _1017 + float(_1063 >= _985);
                                _1024 = _1014 + 1.0;
                            }
                        }
                        float _1070;
                        if (_961)
                        {
                            _1070 = _1016 / _1013;
                        }
                        else
                        {
                            _1070 = 1.0;
                        }
                        _1071 = _1070;
                    }
                    else
                    {
                        _1071 = 1.0;
                    }
                    _662 = _661 + (mix(mix(_784 * (_240.xyz * float3(0.3183098733425140380859375)), _823, _725 + ((float3(1.0) - _725) * _730)), (_240.xyz + (_559 * _730)) * _823, _597) * _1071);
                }
                _1074 = _604 + _661;
            }
            else
            {
                _1074 = _604;
            }
            _1725 = _1074;
        }
        else
        {
            float3 _1162;
            if ((Frame.featureFlags.x & 1u) != 0u)
            {
                float3 _1090 = _328 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
                float _1097 = _1090.y;
                float _1103 = _1090.z;
                float _1109 = _1090.x;
                _1162 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _1097)) + (Frame.shIrradiance[2].xyz * _1103)) + (Frame.shIrradiance[3].xyz * _1109)) + (Frame.shIrradiance[4].xyz * (_1109 * _1097))) + (Frame.shIrradiance[5].xyz * (_1097 * _1103))) + (Frame.shIrradiance[6].xyz * (((3.0 * _1103) * _1103) - 1.0))) + (Frame.shIrradiance[7].xyz * (_1109 * _1103))) + (Frame.shIrradiance[8].xyz * ((_1109 * _1109) - (_1097 * _1097))), float3(0.0));
            }
            else
            {
                _1162 = irradianceEnvTexture.sample(envSampler, (_328 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
            }
            float3 _1190 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_245, _328)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_360 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _1192 = fast::clamp(dot(_328, _245), 0.0, 1.0);
            float2 _1194 = fast::clamp(float2(_1192, _360), float2(0.0), float2(1.0));
            float4 _1198 = brdfLutTexture.sample(brdfLutSampler, _1194);
            float3 _1200 = float3(1.0 - _360);
            float _1204 = powr(1.0 - _1192, 5.0);
            float _1207 = _1198.x;
            float _1209 = _1198.y;
            float3 _1212 = (((_240.xyz + ((precise::max(_1200, _240.xyz) - _240.xyz) * _1204)) * _1207) + float3(_1209)) * 1.0;
            float _1214 = 1.0 - (_1207 + _1209);
            float3 _1215 = float3(1.0) - _240.xyz;
            float3 _1218 = (_240.xyz + (_1215 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _1229 = brdfLutTexture.sample(brdfLutSampler, _1194);
            float _1234 = _1229.x;
            float _1236 = _1229.y;
            float3 _1239 = (((float3(0.039999999105930328369140625) + ((precise::max(_1200, float3(0.039999999105930328369140625)) - float3(0.039999999105930328369140625)) * _1204)) * _1234) + float3(_1236)) * 1.0;
            float _1241 = 1.0 - (_1234 + _1236);
            float3 _1249 = float3(_355);
            float3 _1256 = mix(mix((_1162 * Frame.iblParams.y) * _240.xyz, _1190, _1239 + (((_1239 * _1241) * float3(0.085714280605316162109375)) / (float3(1.0) - (float3(0.085714280605316162109375) * _1241)))), (_1212 + (((_1212 * _1214) * _1218) / (float3(1.0) - (_1218 * _1214)))) * _1190, _1249) * (1.0 + (Material.pbrParams.w * (_405 - 1.0)));
            float _1257 = _360 * _360;
            float3 _1724;
            if (Lights.lightInfo.x != 0u)
            {
                bool _1267 = (Frame.featureFlags.x & 4u) != 0u;
                uint2 _1311;
                if (_1267)
                {
                    uint2 _1285 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                    _1311 = clusterCells._m0[_1285.x + (Frame.clusterDim.x * (_1285.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
                }
                else
                {
                    _1311 = uint2(0u, min(Lights.lightInfo.x, 64u));
                }
                float3 _1313;
                _1313 = float3(0.0);
                float3 _1314;
                for (uint _1316 = 0u; _1316 < _1311.y; _1313 = _1314, _1316++)
                {
                    uint _1323 = _1311.x + _1316;
                    float4 _1353;
                    float4 _1354;
                    float4 _1355;
                    float4 _1356;
                    if (_1267)
                    {
                        uint _1329 = 4u * clusterIndices._m0[_1323];
                        _1353 = clusterLights._m0[_1329];
                        _1354 = clusterLights._m0[_1329 + 1u];
                        _1355 = clusterLights._m0[_1329 + 2u];
                        _1356 = clusterLights._m0[_1329 + 3u];
                    }
                    else
                    {
                        uint _1341 = 4u * _1323;
                        _1353 = Lights.lights[_1341];
                        _1354 = Lights.lights[_1341 + 1u];
                        _1355 = Lights.lights[_1341 + 2u];
                        _1356 = Lights.lights[_1341 + 3u];
                    }
                    uint _1358 = uint(_1356.y);
                    bool _1359 = _1358 != 0u;
                    float3 _1367;
                    if (_1359)
                    {
                        _1367 = _1355.xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _1367 = -_1353.xyz;
                    }
                    float3 _1368 = fast::normalize(_1367);
                    float3 _1370 = fast::normalize(_1368 + _245);
                    float _1372 = fast::clamp(dot(_328, _1368), 0.0, 1.0);
                    float _1374 = fast::clamp(dot(_328, _1370), 0.0, 1.0);
                    float _1380 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_245, _1370), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float _1404;
                    if (_1359)
                    {
                        float _1388 = length(_1367);
                        float _1403;
                        do
                        {
                            if (_1353.w <= 0.0)
                            {
                                _1403 = 1.0 / powr(_1388, 2.0);
                                break;
                            }
                            _1403 = precise::max(precise::min(1.0 - powr(_1388 / _1353.w, 4.0), 1.0), 0.0) / powr(_1388, 2.0);
                            break;
                        } while(false);
                        _1404 = _1403;
                    }
                    else
                    {
                        _1404 = 1.0;
                    }
                    float _1428;
                    if (_1358 == 2u)
                    {
                        float _1427;
                        do
                        {
                            float _1416 = dot(fast::normalize(_1353.xyz), fast::normalize(-_1367));
                            if (_1416 > _1356.x)
                            {
                                if (_1416 < _1355.w)
                                {
                                    float _1425 = (_1416 - _1356.x) / (_1355.w - _1356.x);
                                    _1427 = _1425 * _1425;
                                    break;
                                }
                                _1427 = 1.0;
                                break;
                            }
                            _1427 = 0.0;
                            break;
                        } while(false);
                        _1428 = _1427;
                    }
                    else
                    {
                        _1428 = 1.0;
                    }
                    float3 _1434 = (_1354.xyz * ((_1404 * _1428) * _1354.w)) * _1372;
                    float3 _1473;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _1445;
                        float _1442 = precise::max(_1257, 0.00202500005252659320831298828125);
                        float _1462;
                        do
                        {
                            _1445 = _1442 * _1442;
                            float _1447 = 1.0 - _1445;
                            float _1457 = (_1372 * sqrt(((_1192 * _1192) * _1447) + _1445)) + (_1192 * sqrt(((_1372 * _1372) * _1447) + _1445));
                            if (_1457 > 0.0)
                            {
                                _1462 = 0.5 / _1457;
                                break;
                            }
                            _1462 = 0.0;
                            break;
                        } while(false);
                        float _1466 = ((_1374 * _1374) * (_1445 - 1.0)) + 1.0;
                        _1473 = _1434 * float3(_1462 * (_1445 / ((3.1415927410125732421875 * _1466) * _1466)));
                    }
                    else
                    {
                        _1473 = float3(0.0);
                    }
                    uint _1480 = uint(precise::max(_1356.z, 0.0));
                    uint _1483 = uint(precise::max(_1356.w, 1.0));
                    bool _1484 = _1356.z >= 0.0;
                    uint _1551;
                    bool _1552;
                    if (_1358 == 0u)
                    {
                        float _1493 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1495;
                        bool _1498;
                        _1495 = _1480;
                        _1498 = false;
                        bool _1499;
                        uint _1496;
                        for (uint _1500 = 0u; _1500 < _1483; _1495 = _1496, _1498 = _1499, _1500++)
                        {
                            bool _1505 = !_1498;
                            bool _1512;
                            if (_1505)
                            {
                                _1512 = _1493 <= Shadows.shadowRects[_1480 + _1500].w;
                            }
                            else
                            {
                                _1512 = false;
                            }
                            if (_1512)
                            {
                                _1496 = _1480 + _1500;
                            }
                            else
                            {
                                _1496 = _1495;
                            }
                            _1499 = _1505 ? _1512 : true;
                        }
                        _1551 = _1495;
                        _1552 = _1484 ? _1498 : false;
                    }
                    else
                    {
                        uint _1550;
                        if (_1358 == 1u)
                        {
                            float3 _1521 = in.in_var_WORLD_POSITION - _1355.xyz;
                            float3 _1522 = abs(_1521);
                            float _1532 = _1522.x;
                            float _1533 = _1522.y;
                            bool _1539;
                            if (_1532 >= _1533)
                            {
                                _1539 = _1532 >= _1522.z;
                            }
                            else
                            {
                                _1539 = false;
                            }
                            uint _1546;
                            if (_1539)
                            {
                                _1546 = (_1521.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1546 = (_1533 >= _1522.z) ? ((_1521.y >= 0.0) ? 2u : 3u) : ((_1521.z >= 0.0) ? 4u : 5u);
                            }
                            _1550 = _1480 + min(_1546, (_1483 - 1u));
                        }
                        else
                        {
                            _1550 = _1480;
                        }
                        _1551 = _1550;
                        _1552 = _1484;
                    }
                    float _1721;
                    if (_1552)
                    {
                        bool _1560 = Shadows.shadowParams[_1551].y > 0.5;
                        float _1570;
                        if (_1560)
                        {
                            _1570 = Shadows.shadowParams[_1551].x * precise::max(length(in.in_var_WORLD_POSITION - _1355.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1570 = Shadows.shadowParams[_1551].x;
                        }
                        float4 _1582 = Shadows.shadowMatrices[_1551] * float4(in.in_var_WORLD_POSITION + (_278 * (Lights.shadowInfo.x * _1570)), 1.0);
                        float _1584 = _1582.w;
                        float3 _1588 = _1582.xyz / float3(precise::max(abs(_1584), 9.9999996826552253889678874634872e-21));
                        bool _1594;
                        if (_1584 > 0.0)
                        {
                            _1594 = _1588.z >= 0.0;
                        }
                        else
                        {
                            _1594 = false;
                        }
                        bool _1599;
                        if (_1594)
                        {
                            _1599 = _1588.z <= 1.0;
                        }
                        else
                        {
                            _1599 = false;
                        }
                        bool _1605;
                        if (_1599)
                        {
                            _1605 = abs(_1588.x) <= 1.0;
                        }
                        else
                        {
                            _1605 = false;
                        }
                        bool _1611;
                        if (_1605)
                        {
                            _1611 = abs(_1588.y) <= 1.0;
                        }
                        else
                        {
                            _1611 = false;
                        }
                        float _1613 = fast::clamp(_1588.z, 0.0, 1.0);
                        float _1631;
                        do
                        {
                            if (_1560)
                            {
                                float _1620 = Shadows.shadowParams[_1551].z - Shadows.shadowParams[_1551].w;
                                _1631 = ((Shadows.shadowParams[_1551].z * Shadows.shadowParams[_1551].w) / _1620) / (_1613 + (Shadows.shadowParams[_1551].w / _1620));
                                break;
                            }
                            _1631 = Shadows.shadowParams[_1551].z + (_1613 * (Shadows.shadowParams[_1551].w - Shadows.shadowParams[_1551].z));
                            break;
                        } while(false);
                        float _1635 = _1631 - (Lights.shadowInfo.y * _1570);
                        int2 _1649 = int2(Shadows.shadowRects[_1551].xy);
                        int2 _1653 = (_1649 + int2(Shadows.shadowRects[_1551].zz)) - int2(1);
                        int2 _1656 = clamp(int2(floor(Shadows.shadowRects[_1551].xy + (float2(fast::clamp((_1588.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1588.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1551].z))), _1649, _1653);
                        int _1660 = int(Lights.lightInfo.z != 0u);
                        int _1661 = -_1660;
                        float _1663;
                        float _1666;
                        _1663 = 0.0;
                        _1666 = 0.0;
                        float _1664;
                        float _1667;
                        for (int _1668 = _1661; _1668 <= _1660; _1663 = _1664, _1666 = _1667, _1668++)
                        {
                            _1664 = _1663;
                            _1667 = _1666;
                            float _1674;
                            float _1676;
                            for (int _1677 = _1661; _1677 <= _1660; _1664 = _1674, _1667 = _1676, _1677++)
                            {
                                float4 _1694 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1656 + int2(_1677, _1668), _1649, _1653)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1695 = _1694.x;
                                float _1713;
                                do
                                {
                                    if (_1560)
                                    {
                                        float _1702 = Shadows.shadowParams[_1551].z - Shadows.shadowParams[_1551].w;
                                        _1713 = ((Shadows.shadowParams[_1551].z * Shadows.shadowParams[_1551].w) / _1702) / (_1695 + (Shadows.shadowParams[_1551].w / _1702));
                                        break;
                                    }
                                    _1713 = Shadows.shadowParams[_1551].z + (_1695 * (Shadows.shadowParams[_1551].w - Shadows.shadowParams[_1551].z));
                                    break;
                                } while(false);
                                _1676 = _1667 + float(_1713 >= _1635);
                                _1674 = _1664 + 1.0;
                            }
                        }
                        float _1720;
                        if (_1611)
                        {
                            _1720 = _1666 / _1663;
                        }
                        else
                        {
                            _1720 = 1.0;
                        }
                        _1721 = _1720;
                    }
                    else
                    {
                        _1721 = 1.0;
                    }
                    _1314 = _1313 + (mix(mix(_1434 * (_240.xyz * float3(0.3183098733425140380859375)), _1473, float3(0.039999999105930328369140625) + (float3(0.959999978542327880859375) * _1380)), (_240.xyz + (_1215 * _1380)) * _1473, _1249) * _1721);
                }
                _1724 = _1256 + _1313;
            }
            else
            {
                _1724 = _1256;
            }
            _1725 = _1724;
        }
        float2 _1732 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1747 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1732) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1732) + Material.uvTransform[9u].z));
        float3 _1755 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1747.xyz;
        float3 _1763;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1763 = _1755 + _240.xyz;
        }
        else
        {
            _1763 = _1755 + _1725;
        }
        float4 _1774;
        if (Material.materialFlags.x == 1u)
        {
            if (_240.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1773;
            _1773.w = 1.0;
            _1774 = _1773;
        }
        else
        {
            _1774 = _240;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1861 = float4(_1763, _1774.w);
            break;
        }
        float3 _1791 = _1763 * Frame.iblParams.x;
        float3 _1850;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1834;
            do
            {
                float _1802 = precise::min(_1791.x, precise::min(_1791.y, _1791.z));
                float _1810;
                if (_1802 < 0.07999999821186065673828125)
                {
                    _1810 = _1802 - ((6.25 * _1802) * _1802);
                }
                else
                {
                    _1810 = 0.039999999105930328369140625;
                }
                float3 _1812 = _1791 - float3(_1810);
                float _1817 = precise::max(_1812.x, precise::max(_1812.y, _1812.z));
                if (_1817 < 0.7599999904632568359375)
                {
                    _1834 = _1812;
                    break;
                }
                float _1823 = 1.0 - (0.0576000027358531951904296875 / (_1817 + (-0.519999980926513671875)));
                _1834 = mix(_1812 * (_1823 / _1817), float3(1.0) * _1823, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1817 - _1823)) + 1.0))));
                break;
            } while(false);
            _1850 = _1834;
        }
        else
        {
            float3 _1849;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1838 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1791;
                _1849 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1838 * (_1838 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1838 * ((_1838 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1849 = _1791;
            }
            _1850 = _1849;
        }
        float3 _1855;
        if (Frame.frameFlags.x != 0u)
        {
            _1855 = powr(_1850, float3(0.454545438289642333984375));
        }
        else
        {
            _1855 = _1850;
        }
        _1861 = float4(_1855, _1774.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1861;
    return out;
}

