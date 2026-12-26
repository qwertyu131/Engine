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

constant float4 _174 = {};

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
    float4 _1521;
    do
    {
        float2 _196 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _211 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _196) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _196) + Material.uvTransform[1u].z));
        float4 _213 = (Material.baseColorFactor * _211) * in.in_var_COLOR0;
        float4 _220;
        if (Material.materialFlags.x == 0u)
        {
            float4 _219 = _213;
            _219.w = 1.0;
            _220 = _219;
        }
        else
        {
            _220 = _213;
        }
        float3 _224 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _225 = fast::normalize(_224);
        float3 _226 = fast::normalize(in.in_var_TANGENT);
        float3 _227 = fast::normalize(in.in_var_BINORMAL);
        float3 _228 = fast::normalize(in.in_var_NORMAL);
        float3 _229 = dfdx(in.in_var_WORLD_POSITION);
        float3 _230 = dfdy(in.in_var_WORLD_POSITION);
        float3 _231 = cross(_229, _230);
        float3 _249;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _248;
            if (dot(_231, _231) > 1.0000000031710768509710513471353e-30)
            {
                float3 _240 = fast::normalize(_231);
                float3 _247;
                if (dot(_240, _224) < 0.0)
                {
                    _247 = -_240;
                }
                else
                {
                    _247 = _240;
                }
                _248 = _247;
            }
            else
            {
                _248 = _228;
            }
            _249 = _248;
        }
        else
        {
            _249 = _228;
        }
        float3 _256;
        float3 _257;
        float3 _258;
        if (!gl_FrontFacing)
        {
            _256 = -_227;
            _257 = -_226;
            _258 = -_249;
        }
        else
        {
            _256 = _227;
            _257 = _226;
            _258 = _249;
        }
        float2 _265 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _280 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _265) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _265) + Material.uvTransform[5u].z));
        bool _289;
        if (Material.materialFlags.z != 0u)
        {
            _289 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _289 = false;
        }
        float3 _308;
        if (_289)
        {
            float3 _298 = fast::normalize(((_280.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _308 = fast::normalize(((_257 * _298.x) + (_256 * _298.y)) + (_258 * _298.z));
        }
        else
        {
            _308 = _258;
        }
        float2 _315 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _330 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _315) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _315) + Material.uvTransform[3u].z));
        float _335 = fast::clamp(Material.pbrParams.x * _330.z, 0.0, 1.0);
        float _340 = fast::clamp(Material.pbrParams.y * _330.y, 0.0, 1.0);
        float2 _347 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _362 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _347) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _347) + Material.uvTransform[7u].z));
        float _363 = _362.x;
        float3 _1385;
        if (Material.materialFlags2.x != 0u)
        {
            float3 _376 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
            float3x3 _388 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float3 _411 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_225, _308)) * _388), level(_340 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _413 = fast::clamp(dot(_308, _225), 0.0, 1.0);
            float2 _415 = fast::clamp(float2(_413, _340), float2(0.0), float2(1.0));
            float4 _419 = brdfLutTexture.sample(brdfLutSampler, _415);
            float3 _421 = float3(1.0 - _340);
            float _425 = powr(1.0 - _413, 5.0);
            float _428 = _419.x;
            float _430 = _419.y;
            float3 _433 = (((_220.xyz + ((precise::max(_421, _220.xyz) - _220.xyz) * _425)) * _428) + float3(_430)) * 1.0;
            float _435 = 1.0 - (_428 + _430);
            float3 _436 = float3(1.0) - _220.xyz;
            float3 _439 = (_220.xyz + (_436 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _450 = brdfLutTexture.sample(brdfLutSampler, _415);
            float _455 = _450.x;
            float _457 = _450.y;
            float3 _460 = (((_376 + ((precise::max(_421, _376) - _376) * _425)) * _455) + float3(_457)) * 1.0;
            float _462 = 1.0 - (_455 + _457);
            float3 _466 = (_376 + ((float3(1.0) - _376) * float3(0.0476190485060214996337890625))) * 1.0;
            float3 _474 = float3(_335);
            float3 _481 = mix(mix((irradianceEnvTexture.sample(envSampler, (_308 * _388)).xyz * Frame.iblParams.y) * _220.xyz, _411, _460 + (((_460 * _462) * _466) / (float3(1.0) - (_466 * _462)))), (_433 + (((_433 * _435) * _439) / (float3(1.0) - (_439 * _435)))) * _411, _474) * (1.0 + (Material.pbrParams.w * (_363 - 1.0)));
            float _482 = _340 * _340;
            float3 _883;
            if (Lights.lightInfo.x != 0u)
            {
                uint _488 = min(Lights.lightInfo.x, 64u);
                float3 _490;
                _490 = float3(0.0);
                float3 _491;
                for (uint _493 = 0u; _493 < _488; _490 = _491, _493++)
                {
                    uint _498 = 4u * _493;
                    uint _501 = _498 + 2u;
                    uint _504 = _498 + 3u;
                    float3 _516;
                    if (uint(Lights.lights[_504].y) != 0u)
                    {
                        _516 = Lights.lights[_501].xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _516 = -Lights.lights[_498].xyz;
                    }
                    float3 _517 = fast::normalize(_516);
                    float3 _519 = fast::normalize(_517 + _225);
                    float _521 = fast::clamp(dot(_308, _517), 0.0, 1.0);
                    float _523 = fast::clamp(dot(_308, _519), 0.0, 1.0);
                    float3 _526 = _376 * 1.0;
                    float _531 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_225, _519), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    uint _536 = _498 + 1u;
                    uint _542 = uint(Lights.lights[_504].y);
                    float _563;
                    if (_542 != 0u)
                    {
                        float _547 = length(_516);
                        float _562;
                        do
                        {
                            if (Lights.lights[_498].w <= 0.0)
                            {
                                _562 = 1.0 / powr(_547, 2.0);
                                break;
                            }
                            _562 = precise::max(precise::min(1.0 - powr(_547 / Lights.lights[_498].w, 4.0), 1.0), 0.0) / powr(_547, 2.0);
                            break;
                        } while(false);
                        _563 = _562;
                    }
                    else
                    {
                        _563 = 1.0;
                    }
                    float _587;
                    if (_542 == 2u)
                    {
                        float _586;
                        do
                        {
                            float _575 = dot(fast::normalize(Lights.lights[_498].xyz), fast::normalize(-_516));
                            if (_575 > Lights.lights[_504].x)
                            {
                                if (_575 < Lights.lights[_501].w)
                                {
                                    float _584 = (_575 - Lights.lights[_504].x) / (Lights.lights[_501].w - Lights.lights[_504].x);
                                    _586 = _584 * _584;
                                    break;
                                }
                                _586 = 1.0;
                                break;
                            }
                            _586 = 0.0;
                            break;
                        } while(false);
                        _587 = _586;
                    }
                    else
                    {
                        _587 = 1.0;
                    }
                    float3 _593 = (Lights.lights[_536].xyz * ((_563 * _587) * Lights.lights[_536].w)) * _521;
                    float3 _632;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _604;
                        float _601 = precise::max(_482, 0.00202500005252659320831298828125);
                        float _621;
                        do
                        {
                            _604 = _601 * _601;
                            float _606 = 1.0 - _604;
                            float _616 = (_521 * sqrt(((_413 * _413) * _606) + _604)) + (_413 * sqrt(((_521 * _521) * _606) + _604));
                            if (_616 > 0.0)
                            {
                                _621 = 0.5 / _616;
                                break;
                            }
                            _621 = 0.0;
                            break;
                        } while(false);
                        float _625 = ((_523 * _523) * (_604 - 1.0)) + 1.0;
                        _632 = _593 * float3(_621 * (_604 / ((3.1415927410125732421875 * _625) * _625)));
                    }
                    else
                    {
                        _632 = float3(0.0);
                    }
                    uint _639 = uint(precise::max(Lights.lights[_504].z, 0.0));
                    uint _642 = uint(precise::max(Lights.lights[_504].w, 1.0));
                    bool _643 = Lights.lights[_504].z >= 0.0;
                    uint _710;
                    bool _711;
                    if (_542 == 0u)
                    {
                        float _652 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _654;
                        bool _657;
                        _654 = _639;
                        _657 = false;
                        bool _658;
                        uint _655;
                        for (uint _659 = 0u; _659 < _642; _654 = _655, _657 = _658, _659++)
                        {
                            bool _664 = !_657;
                            bool _671;
                            if (_664)
                            {
                                _671 = _652 <= Shadows.shadowRects[_639 + _659].w;
                            }
                            else
                            {
                                _671 = false;
                            }
                            if (_671)
                            {
                                _655 = _639 + _659;
                            }
                            else
                            {
                                _655 = _654;
                            }
                            _658 = _664 ? _671 : true;
                        }
                        _710 = _654;
                        _711 = _643 ? _657 : false;
                    }
                    else
                    {
                        uint _709;
                        if (_542 == 1u)
                        {
                            float3 _680 = in.in_var_WORLD_POSITION - Lights.lights[_501].xyz;
                            float3 _681 = abs(_680);
                            float _691 = _681.x;
                            float _692 = _681.y;
                            bool _698;
                            if (_691 >= _692)
                            {
                                _698 = _691 >= _681.z;
                            }
                            else
                            {
                                _698 = false;
                            }
                            uint _705;
                            if (_698)
                            {
                                _705 = (_680.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _705 = (_692 >= _681.z) ? ((_680.y >= 0.0) ? 2u : 3u) : ((_680.z >= 0.0) ? 4u : 5u);
                            }
                            _709 = _639 + min(_705, (_642 - 1u));
                        }
                        else
                        {
                            _709 = _639;
                        }
                        _710 = _709;
                        _711 = _643;
                    }
                    float _880;
                    if (_711)
                    {
                        bool _719 = Shadows.shadowParams[_710].y > 0.5;
                        float _729;
                        if (_719)
                        {
                            _729 = Shadows.shadowParams[_710].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_501].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _729 = Shadows.shadowParams[_710].x;
                        }
                        float4 _741 = Shadows.shadowMatrices[_710] * float4(in.in_var_WORLD_POSITION + (_258 * (Lights.shadowInfo.x * _729)), 1.0);
                        float _743 = _741.w;
                        float3 _747 = _741.xyz / float3(precise::max(abs(_743), 9.9999996826552253889678874634872e-21));
                        bool _753;
                        if (_743 > 0.0)
                        {
                            _753 = _747.z >= 0.0;
                        }
                        else
                        {
                            _753 = false;
                        }
                        bool _758;
                        if (_753)
                        {
                            _758 = _747.z <= 1.0;
                        }
                        else
                        {
                            _758 = false;
                        }
                        bool _764;
                        if (_758)
                        {
                            _764 = abs(_747.x) <= 1.0;
                        }
                        else
                        {
                            _764 = false;
                        }
                        bool _770;
                        if (_764)
                        {
                            _770 = abs(_747.y) <= 1.0;
                        }
                        else
                        {
                            _770 = false;
                        }
                        float _772 = fast::clamp(_747.z, 0.0, 1.0);
                        float _790;
                        do
                        {
                            if (_719)
                            {
                                float _779 = Shadows.shadowParams[_710].z - Shadows.shadowParams[_710].w;
                                _790 = ((Shadows.shadowParams[_710].z * Shadows.shadowParams[_710].w) / _779) / (_772 + (Shadows.shadowParams[_710].w / _779));
                                break;
                            }
                            _790 = Shadows.shadowParams[_710].z + (_772 * (Shadows.shadowParams[_710].w - Shadows.shadowParams[_710].z));
                            break;
                        } while(false);
                        float _794 = _790 - (Lights.shadowInfo.y * _729);
                        int2 _808 = int2(Shadows.shadowRects[_710].xy);
                        int2 _812 = (_808 + int2(Shadows.shadowRects[_710].zz)) - int2(1);
                        int2 _815 = clamp(int2(floor(Shadows.shadowRects[_710].xy + (float2(fast::clamp((_747.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_747.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_710].z))), _808, _812);
                        int _819 = int(Lights.lightInfo.z != 0u);
                        int _820 = -_819;
                        float _822;
                        float _825;
                        _822 = 0.0;
                        _825 = 0.0;
                        float _823;
                        float _826;
                        for (int _827 = _820; _827 <= _819; _822 = _823, _825 = _826, _827++)
                        {
                            _823 = _822;
                            _826 = _825;
                            float _833;
                            float _835;
                            for (int _836 = _820; _836 <= _819; _823 = _833, _826 = _835, _836++)
                            {
                                float4 _853 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_815 + int2(_836, _827), _808, _812)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _854 = _853.x;
                                float _872;
                                do
                                {
                                    if (_719)
                                    {
                                        float _861 = Shadows.shadowParams[_710].z - Shadows.shadowParams[_710].w;
                                        _872 = ((Shadows.shadowParams[_710].z * Shadows.shadowParams[_710].w) / _861) / (_854 + (Shadows.shadowParams[_710].w / _861));
                                        break;
                                    }
                                    _872 = Shadows.shadowParams[_710].z + (_854 * (Shadows.shadowParams[_710].w - Shadows.shadowParams[_710].z));
                                    break;
                                } while(false);
                                _835 = _826 + float(_872 >= _794);
                                _833 = _823 + 1.0;
                            }
                        }
                        float _879;
                        if (_770)
                        {
                            _879 = _825 / _822;
                        }
                        else
                        {
                            _879 = 1.0;
                        }
                        _880 = _879;
                    }
                    else
                    {
                        _880 = 1.0;
                    }
                    _491 = _490 + (mix(mix(_593 * (_220.xyz * float3(0.3183098733425140380859375)), _632, _526 + ((float3(1.0) - _526) * _531)), (_220.xyz + (_436 * _531)) * _632, _474) * _880);
                }
                _883 = _481 + _490;
            }
            else
            {
                _883 = _481;
            }
            _1385 = _883;
        }
        else
        {
            float3x3 _895 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float3 _918 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_225, _308)) * _895), level(_340 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            float _920 = fast::clamp(dot(_308, _225), 0.0, 1.0);
            float2 _922 = fast::clamp(float2(_920, _340), float2(0.0), float2(1.0));
            float4 _926 = brdfLutTexture.sample(brdfLutSampler, _922);
            float3 _928 = float3(1.0 - _340);
            float _932 = powr(1.0 - _920, 5.0);
            float _935 = _926.x;
            float _937 = _926.y;
            float3 _940 = (((_220.xyz + ((precise::max(_928, _220.xyz) - _220.xyz) * _932)) * _935) + float3(_937)) * 1.0;
            float _942 = 1.0 - (_935 + _937);
            float3 _943 = float3(1.0) - _220.xyz;
            float3 _946 = (_220.xyz + (_943 * float3(0.0476190485060214996337890625))) * 1.0;
            float4 _957 = brdfLutTexture.sample(brdfLutSampler, _922);
            float _962 = _957.x;
            float _964 = _957.y;
            float3 _967 = (((float3(0.039999999105930328369140625) + ((precise::max(_928, float3(0.039999999105930328369140625)) - float3(0.039999999105930328369140625)) * _932)) * _962) + float3(_964)) * 1.0;
            float _969 = 1.0 - (_962 + _964);
            float3 _977 = float3(_335);
            float3 _984 = mix(mix((irradianceEnvTexture.sample(envSampler, (_308 * _895)).xyz * Frame.iblParams.y) * _220.xyz, _918, _967 + (((_967 * _969) * float3(0.085714280605316162109375)) / (float3(1.0) - (float3(0.085714280605316162109375) * _969)))), (_940 + (((_940 * _942) * _946) / (float3(1.0) - (_946 * _942)))) * _918, _977) * (1.0 + (Material.pbrParams.w * (_363 - 1.0)));
            float _985 = _340 * _340;
            float3 _1384;
            if (Lights.lightInfo.x != 0u)
            {
                uint _991 = min(Lights.lightInfo.x, 64u);
                float3 _993;
                _993 = float3(0.0);
                float3 _994;
                for (uint _996 = 0u; _996 < _991; _993 = _994, _996++)
                {
                    uint _1001 = 4u * _996;
                    uint _1004 = _1001 + 2u;
                    uint _1007 = _1001 + 3u;
                    float3 _1019;
                    if (uint(Lights.lights[_1007].y) != 0u)
                    {
                        _1019 = Lights.lights[_1004].xyz - in.in_var_WORLD_POSITION;
                    }
                    else
                    {
                        _1019 = -Lights.lights[_1001].xyz;
                    }
                    float3 _1020 = fast::normalize(_1019);
                    float3 _1022 = fast::normalize(_1020 + _225);
                    float _1024 = fast::clamp(dot(_308, _1020), 0.0, 1.0);
                    float _1026 = fast::clamp(dot(_308, _1022), 0.0, 1.0);
                    float _1032 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_225, _1022), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    uint _1037 = _1001 + 1u;
                    uint _1043 = uint(Lights.lights[_1007].y);
                    float _1064;
                    if (_1043 != 0u)
                    {
                        float _1048 = length(_1019);
                        float _1063;
                        do
                        {
                            if (Lights.lights[_1001].w <= 0.0)
                            {
                                _1063 = 1.0 / powr(_1048, 2.0);
                                break;
                            }
                            _1063 = precise::max(precise::min(1.0 - powr(_1048 / Lights.lights[_1001].w, 4.0), 1.0), 0.0) / powr(_1048, 2.0);
                            break;
                        } while(false);
                        _1064 = _1063;
                    }
                    else
                    {
                        _1064 = 1.0;
                    }
                    float _1088;
                    if (_1043 == 2u)
                    {
                        float _1087;
                        do
                        {
                            float _1076 = dot(fast::normalize(Lights.lights[_1001].xyz), fast::normalize(-_1019));
                            if (_1076 > Lights.lights[_1007].x)
                            {
                                if (_1076 < Lights.lights[_1004].w)
                                {
                                    float _1085 = (_1076 - Lights.lights[_1007].x) / (Lights.lights[_1004].w - Lights.lights[_1007].x);
                                    _1087 = _1085 * _1085;
                                    break;
                                }
                                _1087 = 1.0;
                                break;
                            }
                            _1087 = 0.0;
                            break;
                        } while(false);
                        _1088 = _1087;
                    }
                    else
                    {
                        _1088 = 1.0;
                    }
                    float3 _1094 = (Lights.lights[_1037].xyz * ((_1064 * _1088) * Lights.lights[_1037].w)) * _1024;
                    float3 _1133;
                    if (Lights.lightInfo.y != 0u)
                    {
                        float _1105;
                        float _1102 = precise::max(_985, 0.00202500005252659320831298828125);
                        float _1122;
                        do
                        {
                            _1105 = _1102 * _1102;
                            float _1107 = 1.0 - _1105;
                            float _1117 = (_1024 * sqrt(((_920 * _920) * _1107) + _1105)) + (_920 * sqrt(((_1024 * _1024) * _1107) + _1105));
                            if (_1117 > 0.0)
                            {
                                _1122 = 0.5 / _1117;
                                break;
                            }
                            _1122 = 0.0;
                            break;
                        } while(false);
                        float _1126 = ((_1026 * _1026) * (_1105 - 1.0)) + 1.0;
                        _1133 = _1094 * float3(_1122 * (_1105 / ((3.1415927410125732421875 * _1126) * _1126)));
                    }
                    else
                    {
                        _1133 = float3(0.0);
                    }
                    uint _1140 = uint(precise::max(Lights.lights[_1007].z, 0.0));
                    uint _1143 = uint(precise::max(Lights.lights[_1007].w, 1.0));
                    bool _1144 = Lights.lights[_1007].z >= 0.0;
                    uint _1211;
                    bool _1212;
                    if (_1043 == 0u)
                    {
                        float _1153 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1155;
                        bool _1158;
                        _1155 = _1140;
                        _1158 = false;
                        bool _1159;
                        uint _1156;
                        for (uint _1160 = 0u; _1160 < _1143; _1155 = _1156, _1158 = _1159, _1160++)
                        {
                            bool _1165 = !_1158;
                            bool _1172;
                            if (_1165)
                            {
                                _1172 = _1153 <= Shadows.shadowRects[_1140 + _1160].w;
                            }
                            else
                            {
                                _1172 = false;
                            }
                            if (_1172)
                            {
                                _1156 = _1140 + _1160;
                            }
                            else
                            {
                                _1156 = _1155;
                            }
                            _1159 = _1165 ? _1172 : true;
                        }
                        _1211 = _1155;
                        _1212 = _1144 ? _1158 : false;
                    }
                    else
                    {
                        uint _1210;
                        if (_1043 == 1u)
                        {
                            float3 _1181 = in.in_var_WORLD_POSITION - Lights.lights[_1004].xyz;
                            float3 _1182 = abs(_1181);
                            float _1192 = _1182.x;
                            float _1193 = _1182.y;
                            bool _1199;
                            if (_1192 >= _1193)
                            {
                                _1199 = _1192 >= _1182.z;
                            }
                            else
                            {
                                _1199 = false;
                            }
                            uint _1206;
                            if (_1199)
                            {
                                _1206 = (_1181.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1206 = (_1193 >= _1182.z) ? ((_1181.y >= 0.0) ? 2u : 3u) : ((_1181.z >= 0.0) ? 4u : 5u);
                            }
                            _1210 = _1140 + min(_1206, (_1143 - 1u));
                        }
                        else
                        {
                            _1210 = _1140;
                        }
                        _1211 = _1210;
                        _1212 = _1144;
                    }
                    float _1381;
                    if (_1212)
                    {
                        bool _1220 = Shadows.shadowParams[_1211].y > 0.5;
                        float _1230;
                        if (_1220)
                        {
                            _1230 = Shadows.shadowParams[_1211].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1004].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1230 = Shadows.shadowParams[_1211].x;
                        }
                        float4 _1242 = Shadows.shadowMatrices[_1211] * float4(in.in_var_WORLD_POSITION + (_258 * (Lights.shadowInfo.x * _1230)), 1.0);
                        float _1244 = _1242.w;
                        float3 _1248 = _1242.xyz / float3(precise::max(abs(_1244), 9.9999996826552253889678874634872e-21));
                        bool _1254;
                        if (_1244 > 0.0)
                        {
                            _1254 = _1248.z >= 0.0;
                        }
                        else
                        {
                            _1254 = false;
                        }
                        bool _1259;
                        if (_1254)
                        {
                            _1259 = _1248.z <= 1.0;
                        }
                        else
                        {
                            _1259 = false;
                        }
                        bool _1265;
                        if (_1259)
                        {
                            _1265 = abs(_1248.x) <= 1.0;
                        }
                        else
                        {
                            _1265 = false;
                        }
                        bool _1271;
                        if (_1265)
                        {
                            _1271 = abs(_1248.y) <= 1.0;
                        }
                        else
                        {
                            _1271 = false;
                        }
                        float _1273 = fast::clamp(_1248.z, 0.0, 1.0);
                        float _1291;
                        do
                        {
                            if (_1220)
                            {
                                float _1280 = Shadows.shadowParams[_1211].z - Shadows.shadowParams[_1211].w;
                                _1291 = ((Shadows.shadowParams[_1211].z * Shadows.shadowParams[_1211].w) / _1280) / (_1273 + (Shadows.shadowParams[_1211].w / _1280));
                                break;
                            }
                            _1291 = Shadows.shadowParams[_1211].z + (_1273 * (Shadows.shadowParams[_1211].w - Shadows.shadowParams[_1211].z));
                            break;
                        } while(false);
                        float _1295 = _1291 - (Lights.shadowInfo.y * _1230);
                        int2 _1309 = int2(Shadows.shadowRects[_1211].xy);
                        int2 _1313 = (_1309 + int2(Shadows.shadowRects[_1211].zz)) - int2(1);
                        int2 _1316 = clamp(int2(floor(Shadows.shadowRects[_1211].xy + (float2(fast::clamp((_1248.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1248.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1211].z))), _1309, _1313);
                        int _1320 = int(Lights.lightInfo.z != 0u);
                        int _1321 = -_1320;
                        float _1323;
                        float _1326;
                        _1323 = 0.0;
                        _1326 = 0.0;
                        float _1324;
                        float _1327;
                        for (int _1328 = _1321; _1328 <= _1320; _1323 = _1324, _1326 = _1327, _1328++)
                        {
                            _1324 = _1323;
                            _1327 = _1326;
                            float _1334;
                            float _1336;
                            for (int _1337 = _1321; _1337 <= _1320; _1324 = _1334, _1327 = _1336, _1337++)
                            {
                                float4 _1354 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1316 + int2(_1337, _1328), _1309, _1313)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1355 = _1354.x;
                                float _1373;
                                do
                                {
                                    if (_1220)
                                    {
                                        float _1362 = Shadows.shadowParams[_1211].z - Shadows.shadowParams[_1211].w;
                                        _1373 = ((Shadows.shadowParams[_1211].z * Shadows.shadowParams[_1211].w) / _1362) / (_1355 + (Shadows.shadowParams[_1211].w / _1362));
                                        break;
                                    }
                                    _1373 = Shadows.shadowParams[_1211].z + (_1355 * (Shadows.shadowParams[_1211].w - Shadows.shadowParams[_1211].z));
                                    break;
                                } while(false);
                                _1336 = _1327 + float(_1373 >= _1295);
                                _1334 = _1324 + 1.0;
                            }
                        }
                        float _1380;
                        if (_1271)
                        {
                            _1380 = _1326 / _1323;
                        }
                        else
                        {
                            _1380 = 1.0;
                        }
                        _1381 = _1380;
                    }
                    else
                    {
                        _1381 = 1.0;
                    }
                    _994 = _993 + (mix(mix(_1094 * (_220.xyz * float3(0.3183098733425140380859375)), _1133, float3(0.039999999105930328369140625) + (float3(0.959999978542327880859375) * _1032)), (_220.xyz + (_943 * _1032)) * _1133, _977) * _1381);
                }
                _1384 = _984 + _993;
            }
            else
            {
                _1384 = _984;
            }
            _1385 = _1384;
        }
        float2 _1392 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1407 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1392) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1392) + Material.uvTransform[9u].z));
        float3 _1415 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1407.xyz;
        float3 _1423;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1423 = _1415 + _220.xyz;
        }
        else
        {
            _1423 = _1415 + _1385;
        }
        float4 _1434;
        if (Material.materialFlags.x == 1u)
        {
            if (_220.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1433;
            _1433.w = 1.0;
            _1434 = _1433;
        }
        else
        {
            _1434 = _220;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1521 = float4(_1423, _1434.w);
            break;
        }
        float3 _1451 = _1423 * Frame.iblParams.x;
        float3 _1510;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1494;
            do
            {
                float _1462 = precise::min(_1451.x, precise::min(_1451.y, _1451.z));
                float _1470;
                if (_1462 < 0.07999999821186065673828125)
                {
                    _1470 = _1462 - ((6.25 * _1462) * _1462);
                }
                else
                {
                    _1470 = 0.039999999105930328369140625;
                }
                float3 _1472 = _1451 - float3(_1470);
                float _1477 = precise::max(_1472.x, precise::max(_1472.y, _1472.z));
                if (_1477 < 0.7599999904632568359375)
                {
                    _1494 = _1472;
                    break;
                }
                float _1483 = 1.0 - (0.0576000027358531951904296875 / (_1477 + (-0.519999980926513671875)));
                _1494 = mix(_1472 * (_1483 / _1477), float3(1.0) * _1483, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1477 - _1483)) + 1.0))));
                break;
            } while(false);
            _1510 = _1494;
        }
        else
        {
            float3 _1509;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1498 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1451;
                _1509 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1498 * (_1498 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1498 * ((_1498 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1509 = _1451;
            }
            _1510 = _1509;
        }
        float3 _1515;
        if (Frame.frameFlags.x != 0u)
        {
            _1515 = powr(_1510, float3(0.454545438289642333984375));
        }
        else
        {
            _1515 = _1510;
        }
        _1521 = float4(_1515, _1434.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1521;
    return out;
}

