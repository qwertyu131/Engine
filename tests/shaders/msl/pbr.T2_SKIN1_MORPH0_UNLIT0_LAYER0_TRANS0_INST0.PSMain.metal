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

constant float4 _191 = {};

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
    float4 _1679;
    do
    {
        float2 _214 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _229 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _214) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _214) + Material.uvTransform[1u].z));
        float4 _231 = (Material.baseColorFactor * _229) * in.in_var_COLOR0;
        float4 _238;
        if (Material.materialFlags.x == 0u)
        {
            float4 _237 = _231;
            _237.w = 1.0;
            _238 = _237;
        }
        else
        {
            _238 = _231;
        }
        float3 _242 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _243 = fast::normalize(_242);
        float3 _244 = fast::normalize(in.in_var_TANGENT);
        float3 _245 = fast::normalize(in.in_var_BINORMAL);
        float3 _246 = fast::normalize(in.in_var_NORMAL);
        float3 _247 = dfdx(in.in_var_WORLD_POSITION);
        float3 _248 = dfdy(in.in_var_WORLD_POSITION);
        float3 _249 = cross(_247, _248);
        float3 _267;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _266;
            if (dot(_249, _249) > 1.0000000031710768509710513471353e-30)
            {
                float3 _258 = fast::normalize(_249);
                float3 _265;
                if (dot(_258, _242) < 0.0)
                {
                    _265 = -_258;
                }
                else
                {
                    _265 = _258;
                }
                _266 = _265;
            }
            else
            {
                _266 = _246;
            }
            _267 = _266;
        }
        else
        {
            _267 = _246;
        }
        float3 _274;
        float3 _275;
        float3 _276;
        if (!gl_FrontFacing)
        {
            _274 = -_245;
            _275 = -_244;
            _276 = -_267;
        }
        else
        {
            _274 = _245;
            _275 = _244;
            _276 = _267;
        }
        float2 _283 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _298 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _283) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _283) + Material.uvTransform[5u].z));
        bool _307;
        if (Material.materialFlags.z != 0u)
        {
            _307 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _307 = false;
        }
        float3 _326;
        if (_307)
        {
            float3 _316 = fast::normalize(((_298.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _326 = fast::normalize(((_275 * _316.x) + (_274 * _316.y)) + (_276 * _316.z));
        }
        else
        {
            _326 = _276;
        }
        float2 _333 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _348 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _333) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _333) + Material.uvTransform[3u].z));
        float _353 = fast::clamp(Material.pbrParams.x * _348.z, 0.0, 1.0);
        float _358 = fast::clamp(Material.pbrParams.y * _348.y, 0.0, 1.0);
        float2 _365 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _380 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _365) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _365) + Material.uvTransform[7u].z));
        float _381 = _380.x;
        float3 _1543;
        if (Material.materialFlags2.x != 0u)
        {
            float3 _394 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
            float3x3 _406 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float3 _429 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_243, _326)) * _406), level(_358 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _431 = fast::clamp(dot(_326, _243), 0.0, 1.0);
            float2 _433 = fast::clamp(float2(_431, _358), float2(0.0), float2(1.0));
            float4 _437 = brdfLutTexture.sample(brdfLutSampler, _433);
            float3 _439 = float3(1.0 - _358);
            float _443 = powr(1.0 - _431, 5.0);
            float _446 = _437.x;
            float _448 = _437.y;
            float3 _451 = (((_238.xyz + ((precise::max(_439, _238.xyz) - _238.xyz) * _443)) * _446) + float3(_448)) * 1.0;
            float _453 = 1.0 - (_446 + _448);
            float3 _454 = float3(1.0) - _238.xyz;
            float3 _457 = (_238.xyz + (_454 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _468 = brdfLutTexture.sample(brdfLutSampler, _433);
            float _473 = _468.x;
            float _475 = _468.y;
            float3 _478 = (((_394 + ((precise::max(_439, _394) - _394) * _443)) * _473) + float3(_475)) * 1.0;
            float _480 = 1.0 - (_473 + _475);
            float3 _484 = (_394 + ((float3(1.0) - _394) * float3(0.0476190485060214996337890625))) * 1.0;
            float3 _492 = float3(_353);
            float3 _499 = mix(mix((irradianceEnvTexture.sample(envSampler, (_326 * _406)).xyz * Frame.iblParams.y) * _238.xyz, _429, _478 + (((_478 * _480) * _484) / (float3(1.0) - (_484 * _480)))), (_451 + (((_451 * _453) * _457) / (float3(1.0) - (_457 * _453)))) * _429, _492) * (1.0 + (Material.pbrParams.w * (_381 - 1.0)));
            float _500 = _358 * _358;
            float3 _971;
            if (Lights.lightInfo.x != 0u)
            {
                bool _512 = (Frame.featureFlags.x & 4u) != 0u;
                uint2 _556;
                if (_512)
                {
                    uint2 _530 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                    _556 = clusterCells._m0[_530.x + (Frame.clusterDim.x * (_530.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
                }
                else
                {
                    _556 = uint2(0u, min(Lights.lightInfo.x, 64u));
                }
                float3 _558;
                _558 = float3(0.0);
                float3 _559;
                for (uint _561 = 0u; _561 < _556.y; _558 = _559, _561++)
                {
                    uint _568 = _556.x + _561;
                    float4 _598;
                    float4 _599;
                    float4 _600;
                    float4 _601;
                    if (_512)
                    {
                        uint _574 = 4u * clusterIndices._m0[_568];
                        _598 = clusterLights._m0[_574];
                        _599 = clusterLights._m0[_574 + 1u];
                        _600 = clusterLights._m0[_574 + 2u];
                        _601 = clusterLights._m0[_574 + 3u];
                    }
                    else
                    {
                        uint _586 = 4u * _568;
                        _598 = Lights.lights[_586];
                        _599 = Lights.lights[_586 + 1u];
                        _600 = Lights.lights[_586 + 2u];
                        _601 = Lights.lights[_586 + 3u];
                    }
                    uint _603 = uint(_601.y);
                    bool _604 = _603 != 0u;
                    float3 _612;
                    if (_604)
                    {
                        _612 = _600.xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _612 = -_598.xyz;
                    }
                    float3 _613 = fast::normalize(_612);
                    float3 _615 = fast::normalize(_613 + _243);
                    float _617 = fast::clamp(dot(_326, _613), 0.0, 1.0);
                    float _619 = fast::clamp(dot(_326, _615), 0.0, 1.0);
                    float3 _622 = _394 * 1.0;
                    float _627 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_243, _615), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float _651;
                    if (_604)
                    {
                        float _635 = length(_612);
                        float _650;
                        do
                        {
                            if (_598.w <= 0.0)
                            {
                                _650 = 1.0 / powr(_635, 2.0);
                                break;
                            }
                            _650 = precise::max(precise::min(1.0 - powr(_635 / _598.w, 4.0), 1.0), 0.0) / powr(_635, 2.0);
                            break;
                        } while(false);
                        _651 = _650;
                    }
                    else
                    {
                        _651 = 1.0;
                    }
                    float _675;
                    if (_603 == 2u)
                    {
                        float _674;
                        do
                        {
                            float _663 = dot(fast::normalize(_598.xyz), fast::normalize(-_612));
                            if (_663 > _601.x)
                            {
                                if (_663 < _600.w)
                                {
                                    float _672 = (_663 - _601.x) / (_600.w - _601.x);
                                    _674 = _672 * _672;
                                    break;
                                }
                                _674 = 1.0;
                                break;
                            }
                            _674 = 0.0;
                            break;
                        } while(false);
                        _675 = _674;
                    }
                    else
                    {
                        _675 = 1.0;
                    }
                    float3 _681 = (_599.xyz * ((_651 * _675) * _599.w)) * _617;
                    float3 _720;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _692;
                        float _689 = precise::max(_500, 0.00202500005252659320831298828125);
                        float _709;
                        do
                        {
                            _692 = _689 * _689;
                            float _694 = 1.0 - _692;
                            float _704 = (_617 * sqrt(((_431 * _431) * _694) + _692)) + (_431 * sqrt(((_617 * _617) * _694) + _692));
                            if (_704 > 0.0)
                            {
                                _709 = 0.5 / _704;
                                break;
                            }
                            _709 = 0.0;
                            break;
                        } while(false);
                        float _713 = ((_619 * _619) * (_692 - 1.0)) + 1.0;
                        _720 = _681 * float3(_709 * (_692 / ((3.1415927410125732421875 * _713) * _713)));
                    }
                    else
                    {
                        _720 = float3(0.0);
                    }
                    uint _727 = uint(precise::max(_601.z, 0.0));
                    uint _730 = uint(precise::max(_601.w, 1.0));
                    bool _731 = _601.z >= 0.0;
                    uint _798;
                    bool _799;
                    if (_603 == 0u)
                    {
                        float _740 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _742;
                        bool _745;
                        _742 = _727;
                        _745 = false;
                        bool _746;
                        uint _743;
                        for (uint _747 = 0u; _747 < _730; _742 = _743, _745 = _746, _747++)
                        {
                            bool _752 = !_745;
                            bool _759;
                            if (_752)
                            {
                                _759 = _740 <= Shadows.shadowRects[_727 + _747].w;
                            }
                            else
                            {
                                _759 = false;
                            }
                            if (_759)
                            {
                                _743 = _727 + _747;
                            }
                            else
                            {
                                _743 = _742;
                            }
                            _746 = _752 ? _759 : true;
                        }
                        _798 = _742;
                        _799 = _731 ? _745 : false;
                    }
                    else
                    {
                        uint _797;
                        if (_603 == 1u)
                        {
                            float3 _768 = in.in_var_WORLD_POSITION - _600.xyz;
                            float3 _769 = abs(_768);
                            float _779 = _769.x;
                            float _780 = _769.y;
                            bool _786;
                            if (_779 >= _780)
                            {
                                _786 = _779 >= _769.z;
                            }
                            else
                            {
                                _786 = false;
                            }
                            uint _793;
                            if (_786)
                            {
                                _793 = (_768.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _793 = (_780 >= _769.z) ? ((_768.y >= 0.0) ? 2u : 3u) : ((_768.z >= 0.0) ? 4u : 5u);
                            }
                            _797 = _727 + min(_793, (_730 - 1u));
                        }
                        else
                        {
                            _797 = _727;
                        }
                        _798 = _797;
                        _799 = _731;
                    }
                    float _968;
                    if (_799)
                    {
                        bool _807 = Shadows.shadowParams[_798].y > 0.5;
                        float _817;
                        if (_807)
                        {
                            _817 = Shadows.shadowParams[_798].x * precise::max(length(in.in_var_WORLD_POSITION - _600.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _817 = Shadows.shadowParams[_798].x;
                        }
                        float4 _829 = Shadows.shadowMatrices[_798] * float4(in.in_var_WORLD_POSITION + (_276 * (Lights.shadowInfo.x * _817)), 1.0);
                        float _831 = _829.w;
                        float3 _835 = _829.xyz / float3(precise::max(abs(_831), 9.9999996826552253889678874634872e-21));
                        bool _841;
                        if (_831 > 0.0)
                        {
                            _841 = _835.z >= 0.0;
                        }
                        else
                        {
                            _841 = false;
                        }
                        bool _846;
                        if (_841)
                        {
                            _846 = _835.z <= 1.0;
                        }
                        else
                        {
                            _846 = false;
                        }
                        bool _852;
                        if (_846)
                        {
                            _852 = abs(_835.x) <= 1.0;
                        }
                        else
                        {
                            _852 = false;
                        }
                        bool _858;
                        if (_852)
                        {
                            _858 = abs(_835.y) <= 1.0;
                        }
                        else
                        {
                            _858 = false;
                        }
                        float _860 = fast::clamp(_835.z, 0.0, 1.0);
                        float _878;
                        do
                        {
                            if (_807)
                            {
                                float _867 = Shadows.shadowParams[_798].z - Shadows.shadowParams[_798].w;
                                _878 = ((Shadows.shadowParams[_798].z * Shadows.shadowParams[_798].w) / _867) / (_860 + (Shadows.shadowParams[_798].w / _867));
                                break;
                            }
                            _878 = Shadows.shadowParams[_798].z + (_860 * (Shadows.shadowParams[_798].w - Shadows.shadowParams[_798].z));
                            break;
                        } while(false);
                        float _882 = _878 - (Lights.shadowInfo.y * _817);
                        int2 _896 = int2(Shadows.shadowRects[_798].xy);
                        int2 _900 = (_896 + int2(Shadows.shadowRects[_798].zz)) - int2(1);
                        int2 _903 = clamp(int2(floor(Shadows.shadowRects[_798].xy + (float2(fast::clamp((_835.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_835.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_798].z))), _896, _900);
                        int _907 = int(Lights.lightInfo.z != 0u);
                        int _908 = -_907;
                        float _910;
                        float _913;
                        _910 = 0.0;
                        _913 = 0.0;
                        float _911;
                        float _914;
                        for (int _915 = _908; _915 <= _907; _910 = _911, _913 = _914, _915++)
                        {
                            _911 = _910;
                            _914 = _913;
                            float _921;
                            float _923;
                            for (int _924 = _908; _924 <= _907; _911 = _921, _914 = _923, _924++)
                            {
                                float4 _941 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_903 + int2(_924, _915), _896, _900)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _942 = _941.x;
                                float _960;
                                do
                                {
                                    if (_807)
                                    {
                                        float _949 = Shadows.shadowParams[_798].z - Shadows.shadowParams[_798].w;
                                        _960 = ((Shadows.shadowParams[_798].z * Shadows.shadowParams[_798].w) / _949) / (_942 + (Shadows.shadowParams[_798].w / _949));
                                        break;
                                    }
                                    _960 = Shadows.shadowParams[_798].z + (_942 * (Shadows.shadowParams[_798].w - Shadows.shadowParams[_798].z));
                                    break;
                                } while(false);
                                _923 = _914 + float(_960 >= _882);
                                _921 = _911 + 1.0;
                            }
                        }
                        float _967;
                        if (_858)
                        {
                            _967 = _913 / _910;
                        }
                        else
                        {
                            _967 = 1.0;
                        }
                        _968 = _967;
                    }
                    else
                    {
                        _968 = 1.0;
                    }
                    _559 = _558 + (mix(mix(_681 * (_238.xyz * float3(0.3183098733425140380859375)), _720, _622 + ((float3(1.0) - _622) * _627)), (_238.xyz + (_454 * _627)) * _720, _492) * _968);
                }
                _971 = _499 + _558;
            }
            else
            {
                _971 = _499;
            }
            _1543 = _971;
        }
        else
        {
            float3x3 _983 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float3 _1006 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_243, _326)) * _983), level(_358 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _1008 = fast::clamp(dot(_326, _243), 0.0, 1.0);
            float2 _1010 = fast::clamp(float2(_1008, _358), float2(0.0), float2(1.0));
            float4 _1014 = brdfLutTexture.sample(brdfLutSampler, _1010);
            float3 _1016 = float3(1.0 - _358);
            float _1020 = powr(1.0 - _1008, 5.0);
            float _1023 = _1014.x;
            float _1025 = _1014.y;
            float3 _1028 = (((_238.xyz + ((precise::max(_1016, _238.xyz) - _238.xyz) * _1020)) * _1023) + float3(_1025)) * 1.0;
            float _1030 = 1.0 - (_1023 + _1025);
            float3 _1031 = float3(1.0) - _238.xyz;
            float3 _1034 = (_238.xyz + (_1031 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _1045 = brdfLutTexture.sample(brdfLutSampler, _1010);
            float _1050 = _1045.x;
            float _1052 = _1045.y;
            float3 _1055 = (((float3(0.039999999105930328369140625) + ((precise::max(_1016, float3(0.039999999105930328369140625)) - float3(0.039999999105930328369140625)) * _1020)) * _1050) + float3(_1052)) * 1.0;
            float _1057 = 1.0 - (_1050 + _1052);
            float3 _1065 = float3(_353);
            float3 _1072 = mix(mix((irradianceEnvTexture.sample(envSampler, (_326 * _983)).xyz * Frame.iblParams.y) * _238.xyz, _1006, _1055 + (((_1055 * _1057) * float3(0.085714280605316162109375)) / (float3(1.0) - (float3(0.085714280605316162109375) * _1057)))), (_1028 + (((_1028 * _1030) * _1034) / (float3(1.0) - (_1034 * _1030)))) * _1006, _1065) * (1.0 + (Material.pbrParams.w * (_381 - 1.0)));
            float _1073 = _358 * _358;
            float3 _1542;
            if (Lights.lightInfo.x != 0u)
            {
                bool _1085 = (Frame.featureFlags.x & 4u) != 0u;
                uint2 _1129;
                if (_1085)
                {
                    uint2 _1103 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                    _1129 = clusterCells._m0[_1103.x + (Frame.clusterDim.x * (_1103.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
                }
                else
                {
                    _1129 = uint2(0u, min(Lights.lightInfo.x, 64u));
                }
                float3 _1131;
                _1131 = float3(0.0);
                float3 _1132;
                for (uint _1134 = 0u; _1134 < _1129.y; _1131 = _1132, _1134++)
                {
                    uint _1141 = _1129.x + _1134;
                    float4 _1171;
                    float4 _1172;
                    float4 _1173;
                    float4 _1174;
                    if (_1085)
                    {
                        uint _1147 = 4u * clusterIndices._m0[_1141];
                        _1171 = clusterLights._m0[_1147];
                        _1172 = clusterLights._m0[_1147 + 1u];
                        _1173 = clusterLights._m0[_1147 + 2u];
                        _1174 = clusterLights._m0[_1147 + 3u];
                    }
                    else
                    {
                        uint _1159 = 4u * _1141;
                        _1171 = Lights.lights[_1159];
                        _1172 = Lights.lights[_1159 + 1u];
                        _1173 = Lights.lights[_1159 + 2u];
                        _1174 = Lights.lights[_1159 + 3u];
                    }
                    uint _1176 = uint(_1174.y);
                    bool _1177 = _1176 != 0u;
                    float3 _1185;
                    if (_1177)
                    {
                        _1185 = _1173.xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _1185 = -_1171.xyz;
                    }
                    float3 _1186 = fast::normalize(_1185);
                    float3 _1188 = fast::normalize(_1186 + _243);
                    float _1190 = fast::clamp(dot(_326, _1186), 0.0, 1.0);
                    float _1192 = fast::clamp(dot(_326, _1188), 0.0, 1.0);
                    float _1198 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_243, _1188), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float _1222;
                    if (_1177)
                    {
                        float _1206 = length(_1185);
                        float _1221;
                        do
                        {
                            if (_1171.w <= 0.0)
                            {
                                _1221 = 1.0 / powr(_1206, 2.0);
                                break;
                            }
                            _1221 = precise::max(precise::min(1.0 - powr(_1206 / _1171.w, 4.0), 1.0), 0.0) / powr(_1206, 2.0);
                            break;
                        } while(false);
                        _1222 = _1221;
                    }
                    else
                    {
                        _1222 = 1.0;
                    }
                    float _1246;
                    if (_1176 == 2u)
                    {
                        float _1245;
                        do
                        {
                            float _1234 = dot(fast::normalize(_1171.xyz), fast::normalize(-_1185));
                            if (_1234 > _1174.x)
                            {
                                if (_1234 < _1173.w)
                                {
                                    float _1243 = (_1234 - _1174.x) / (_1173.w - _1174.x);
                                    _1245 = _1243 * _1243;
                                    break;
                                }
                                _1245 = 1.0;
                                break;
                            }
                            _1245 = 0.0;
                            break;
                        } while(false);
                        _1246 = _1245;
                    }
                    else
                    {
                        _1246 = 1.0;
                    }
                    float3 _1252 = (_1172.xyz * ((_1222 * _1246) * _1172.w)) * _1190;
                    float3 _1291;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _1263;
                        float _1260 = precise::max(_1073, 0.00202500005252659320831298828125);
                        float _1280;
                        do
                        {
                            _1263 = _1260 * _1260;
                            float _1265 = 1.0 - _1263;
                            float _1275 = (_1190 * sqrt(((_1008 * _1008) * _1265) + _1263)) + (_1008 * sqrt(((_1190 * _1190) * _1265) + _1263));
                            if (_1275 > 0.0)
                            {
                                _1280 = 0.5 / _1275;
                                break;
                            }
                            _1280 = 0.0;
                            break;
                        } while(false);
                        float _1284 = ((_1192 * _1192) * (_1263 - 1.0)) + 1.0;
                        _1291 = _1252 * float3(_1280 * (_1263 / ((3.1415927410125732421875 * _1284) * _1284)));
                    }
                    else
                    {
                        _1291 = float3(0.0);
                    }
                    uint _1298 = uint(precise::max(_1174.z, 0.0));
                    uint _1301 = uint(precise::max(_1174.w, 1.0));
                    bool _1302 = _1174.z >= 0.0;
                    uint _1369;
                    bool _1370;
                    if (_1176 == 0u)
                    {
                        float _1311 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1313;
                        bool _1316;
                        _1313 = _1298;
                        _1316 = false;
                        bool _1317;
                        uint _1314;
                        for (uint _1318 = 0u; _1318 < _1301; _1313 = _1314, _1316 = _1317, _1318++)
                        {
                            bool _1323 = !_1316;
                            bool _1330;
                            if (_1323)
                            {
                                _1330 = _1311 <= Shadows.shadowRects[_1298 + _1318].w;
                            }
                            else
                            {
                                _1330 = false;
                            }
                            if (_1330)
                            {
                                _1314 = _1298 + _1318;
                            }
                            else
                            {
                                _1314 = _1313;
                            }
                            _1317 = _1323 ? _1330 : true;
                        }
                        _1369 = _1313;
                        _1370 = _1302 ? _1316 : false;
                    }
                    else
                    {
                        uint _1368;
                        if (_1176 == 1u)
                        {
                            float3 _1339 = in.in_var_WORLD_POSITION - _1173.xyz;
                            float3 _1340 = abs(_1339);
                            float _1350 = _1340.x;
                            float _1351 = _1340.y;
                            bool _1357;
                            if (_1350 >= _1351)
                            {
                                _1357 = _1350 >= _1340.z;
                            }
                            else
                            {
                                _1357 = false;
                            }
                            uint _1364;
                            if (_1357)
                            {
                                _1364 = (_1339.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1364 = (_1351 >= _1340.z) ? ((_1339.y >= 0.0) ? 2u : 3u) : ((_1339.z >= 0.0) ? 4u : 5u);
                            }
                            _1368 = _1298 + min(_1364, (_1301 - 1u));
                        }
                        else
                        {
                            _1368 = _1298;
                        }
                        _1369 = _1368;
                        _1370 = _1302;
                    }
                    float _1539;
                    if (_1370)
                    {
                        bool _1378 = Shadows.shadowParams[_1369].y > 0.5;
                        float _1388;
                        if (_1378)
                        {
                            _1388 = Shadows.shadowParams[_1369].x * precise::max(length(in.in_var_WORLD_POSITION - _1173.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1388 = Shadows.shadowParams[_1369].x;
                        }
                        float4 _1400 = Shadows.shadowMatrices[_1369] * float4(in.in_var_WORLD_POSITION + (_276 * (Lights.shadowInfo.x * _1388)), 1.0);
                        float _1402 = _1400.w;
                        float3 _1406 = _1400.xyz / float3(precise::max(abs(_1402), 9.9999996826552253889678874634872e-21));
                        bool _1412;
                        if (_1402 > 0.0)
                        {
                            _1412 = _1406.z >= 0.0;
                        }
                        else
                        {
                            _1412 = false;
                        }
                        bool _1417;
                        if (_1412)
                        {
                            _1417 = _1406.z <= 1.0;
                        }
                        else
                        {
                            _1417 = false;
                        }
                        bool _1423;
                        if (_1417)
                        {
                            _1423 = abs(_1406.x) <= 1.0;
                        }
                        else
                        {
                            _1423 = false;
                        }
                        bool _1429;
                        if (_1423)
                        {
                            _1429 = abs(_1406.y) <= 1.0;
                        }
                        else
                        {
                            _1429 = false;
                        }
                        float _1431 = fast::clamp(_1406.z, 0.0, 1.0);
                        float _1449;
                        do
                        {
                            if (_1378)
                            {
                                float _1438 = Shadows.shadowParams[_1369].z - Shadows.shadowParams[_1369].w;
                                _1449 = ((Shadows.shadowParams[_1369].z * Shadows.shadowParams[_1369].w) / _1438) / (_1431 + (Shadows.shadowParams[_1369].w / _1438));
                                break;
                            }
                            _1449 = Shadows.shadowParams[_1369].z + (_1431 * (Shadows.shadowParams[_1369].w - Shadows.shadowParams[_1369].z));
                            break;
                        } while(false);
                        float _1453 = _1449 - (Lights.shadowInfo.y * _1388);
                        int2 _1467 = int2(Shadows.shadowRects[_1369].xy);
                        int2 _1471 = (_1467 + int2(Shadows.shadowRects[_1369].zz)) - int2(1);
                        int2 _1474 = clamp(int2(floor(Shadows.shadowRects[_1369].xy + (float2(fast::clamp((_1406.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1406.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1369].z))), _1467, _1471);
                        int _1478 = int(Lights.lightInfo.z != 0u);
                        int _1479 = -_1478;
                        float _1481;
                        float _1484;
                        _1481 = 0.0;
                        _1484 = 0.0;
                        float _1482;
                        float _1485;
                        for (int _1486 = _1479; _1486 <= _1478; _1481 = _1482, _1484 = _1485, _1486++)
                        {
                            _1482 = _1481;
                            _1485 = _1484;
                            float _1492;
                            float _1494;
                            for (int _1495 = _1479; _1495 <= _1478; _1482 = _1492, _1485 = _1494, _1495++)
                            {
                                float4 _1512 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1474 + int2(_1495, _1486), _1467, _1471)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1513 = _1512.x;
                                float _1531;
                                do
                                {
                                    if (_1378)
                                    {
                                        float _1520 = Shadows.shadowParams[_1369].z - Shadows.shadowParams[_1369].w;
                                        _1531 = ((Shadows.shadowParams[_1369].z * Shadows.shadowParams[_1369].w) / _1520) / (_1513 + (Shadows.shadowParams[_1369].w / _1520));
                                        break;
                                    }
                                    _1531 = Shadows.shadowParams[_1369].z + (_1513 * (Shadows.shadowParams[_1369].w - Shadows.shadowParams[_1369].z));
                                    break;
                                } while(false);
                                _1494 = _1485 + float(_1531 >= _1453);
                                _1492 = _1482 + 1.0;
                            }
                        }
                        float _1538;
                        if (_1429)
                        {
                            _1538 = _1484 / _1481;
                        }
                        else
                        {
                            _1538 = 1.0;
                        }
                        _1539 = _1538;
                    }
                    else
                    {
                        _1539 = 1.0;
                    }
                    _1132 = _1131 + (mix(mix(_1252 * (_238.xyz * float3(0.3183098733425140380859375)), _1291, float3(0.039999999105930328369140625) + (float3(0.959999978542327880859375) * _1198)), (_238.xyz + (_1031 * _1198)) * _1291, _1065) * _1539);
                }
                _1542 = _1072 + _1131;
            }
            else
            {
                _1542 = _1072;
            }
            _1543 = _1542;
        }
        float2 _1550 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1565 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1550) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1550) + Material.uvTransform[9u].z));
        float3 _1573 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1565.xyz;
        float3 _1581;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1581 = _1573 + _238.xyz;
        }
        else
        {
            _1581 = _1573 + _1543;
        }
        float4 _1592;
        if (Material.materialFlags.x == 1u)
        {
            if (_238.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1591;
            _1591.w = 1.0;
            _1592 = _1591;
        }
        else
        {
            _1592 = _238;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1679 = float4(_1581, _1592.w);
            break;
        }
        float3 _1609 = _1581 * Frame.iblParams.x;
        float3 _1668;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1652;
            do
            {
                float _1620 = precise::min(_1609.x, precise::min(_1609.y, _1609.z));
                float _1628;
                if (_1620 < 0.07999999821186065673828125)
                {
                    _1628 = _1620 - ((6.25 * _1620) * _1620);
                }
                else
                {
                    _1628 = 0.039999999105930328369140625;
                }
                float3 _1630 = _1609 - float3(_1628);
                float _1635 = precise::max(_1630.x, precise::max(_1630.y, _1630.z));
                if (_1635 < 0.7599999904632568359375)
                {
                    _1652 = _1630;
                    break;
                }
                float _1641 = 1.0 - (0.0576000027358531951904296875 / (_1635 + (-0.519999980926513671875)));
                _1652 = mix(_1630 * (_1641 / _1635), float3(1.0) * _1641, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1635 - _1641)) + 1.0))));
                break;
            } while(false);
            _1668 = _1652;
        }
        else
        {
            float3 _1667;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1656 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1609;
                _1667 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1656 * (_1656 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1656 * ((_1656 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1667 = _1609;
            }
            _1668 = _1667;
        }
        float3 _1673;
        if (Frame.frameFlags.x != 0u)
        {
            _1673 = powr(_1668, float3(0.454545438289642333984375));
        }
        else
        {
            _1673 = _1668;
        }
        _1679 = float4(_1673, _1592.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1679;
    return out;
}

