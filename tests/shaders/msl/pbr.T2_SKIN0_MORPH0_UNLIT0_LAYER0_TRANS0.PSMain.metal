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
    float2 _192 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
    float4 _207 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _192) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _192) + Material.uvTransform[1u].z));
    float4 _209 = (Material.baseColorFactor * _207) * in.in_var_COLOR0;
    float4 _216;
    if (Material.materialFlags.x == 0u)
    {
        float4 _215 = _209;
        _215.w = 1.0;
        _216 = _215;
    }
    else
    {
        _216 = _209;
    }
    float3 _220 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
    float3 _221 = fast::normalize(_220);
    float3 _222 = fast::normalize(in.in_var_TANGENT);
    float3 _223 = fast::normalize(in.in_var_BINORMAL);
    float3 _224 = fast::normalize(in.in_var_NORMAL);
    float3 _225 = dfdx(in.in_var_WORLD_POSITION);
    float3 _226 = dfdy(in.in_var_WORLD_POSITION);
    float3 _227 = cross(_225, _226);
    float3 _245;
    if ((in.in_var_DRAWFLAGS & 4u) != 0u)
    {
        float3 _244;
        if (dot(_227, _227) > 1.0000000031710768509710513471353e-30)
        {
            float3 _236 = fast::normalize(_227);
            float3 _243;
            if (dot(_236, _220) < 0.0)
            {
                _243 = -_236;
            }
            else
            {
                _243 = _236;
            }
            _244 = _243;
        }
        else
        {
            _244 = _224;
        }
        _245 = _244;
    }
    else
    {
        _245 = _224;
    }
    float3 _252;
    float3 _253;
    float3 _254;
    if (!gl_FrontFacing)
    {
        _252 = -_223;
        _253 = -_222;
        _254 = -_245;
    }
    else
    {
        _252 = _223;
        _253 = _222;
        _254 = _245;
    }
    float2 _261 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
    float4 _276 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _261) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _261) + Material.uvTransform[5u].z));
    bool _285;
    if (Material.materialFlags.z != 0u)
    {
        _285 = (in.in_var_DRAWFLAGS & 2u) == 0u;
    }
    else
    {
        _285 = false;
    }
    float3 _304;
    if (_285)
    {
        float3 _294 = fast::normalize(((_276.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
        _304 = fast::normalize(((_253 * _294.x) + (_252 * _294.y)) + (_254 * _294.z));
    }
    else
    {
        _304 = _254;
    }
    float2 _311 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
    float4 _326 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _311) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _311) + Material.uvTransform[3u].z));
    float _331 = fast::clamp(Material.pbrParams.x * _326.z, 0.0, 1.0);
    float _336 = fast::clamp(Material.pbrParams.y * _326.y, 0.0, 1.0);
    float2 _343 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
    float4 _358 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _343) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _343) + Material.uvTransform[7u].z));
    float _359 = _358.x;
    float3 _1379;
    if (Material.materialFlags2.x != 0u)
    {
        float3 _372 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        float3x3 _384 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float3 _407 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_221, _304)) * _384), level(_336 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float _409 = fast::clamp(dot(_304, _221), 0.0, 1.0);
        float2 _411 = fast::clamp(float2(_409, _336), float2(0.0), float2(1.0));
        float4 _415 = brdfLutTexture.sample(brdfLutSampler, _411);
        float3 _417 = float3(1.0 - _336);
        float _421 = powr(1.0 - _409, 5.0);
        float _424 = _415.x;
        float _426 = _415.y;
        float3 _429 = (((_216.xyz + ((precise::max(_417, _216.xyz) - _216.xyz) * _421)) * _424) + float3(_426)) * 1.0;
        float _431 = 1.0 - (_424 + _426);
        float3 _432 = float3(1.0) - _216.xyz;
        float3 _435 = (_216.xyz + (_432 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _446 = brdfLutTexture.sample(brdfLutSampler, _411);
        float _451 = _446.x;
        float _453 = _446.y;
        float3 _456 = (((_372 + ((precise::max(_417, _372) - _372) * _421)) * _451) + float3(_453)) * 1.0;
        float _458 = 1.0 - (_451 + _453);
        float3 _462 = (_372 + ((float3(1.0) - _372) * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _470 = float3(_331);
        float3 _477 = mix(mix((irradianceEnvTexture.sample(envSampler, (_304 * _384)).xyz * Frame.iblParams.y) * _216.xyz, _407, _456 + (((_456 * _458) * _462) / (float3(1.0) - (_462 * _458)))), (_429 + (((_429 * _431) * _435) / (float3(1.0) - (_435 * _431)))) * _407, _470) * (1.0 + (Material.pbrParams.w * (_359 - 1.0)));
        float _478 = _336 * _336;
        float3 _878;
        if (Lights.lightInfo.x != 0u)
        {
            uint _484 = min(Lights.lightInfo.x, 64u);
            float3 _486;
            _486 = float3(0.0);
            float3 _487;
            for (uint _489 = 0u; _489 < _484; _486 = _487, _489++)
            {
                uint _494 = 4u * _489;
                uint _497 = _494 + 2u;
                uint _500 = _494 + 3u;
                float3 _512;
                if (uint(Lights.lights[_500].y) != 0u)
                {
                    _512 = Lights.lights[_497].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _512 = -Lights.lights[_494].xyz;
                }
                float3 _513 = fast::normalize(_512);
                float3 _515 = fast::normalize(_513 + _221);
                float _517 = fast::clamp(dot(_304, _513), 0.0, 1.0);
                float _519 = fast::clamp(dot(_304, _515), 0.0, 1.0);
                float3 _522 = _372 * 1.0;
                float _527 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_221, _515), 0.0, 1.0)), 0.0, 1.0), 5.0);
                uint _532 = _494 + 1u;
                uint _538 = uint(Lights.lights[_500].y);
                float _559;
                if (_538 != 0u)
                {
                    float _543 = length(_512);
                    float _558;
                    do
                    {
                        if (Lights.lights[_494].w <= 0.0)
                        {
                            _558 = 1.0 / powr(_543, 2.0);
                            break;
                        }
                        _558 = precise::max(precise::min(1.0 - powr(_543 / Lights.lights[_494].w, 4.0), 1.0), 0.0) / powr(_543, 2.0);
                        break;
                    } while(false);
                    _559 = _558;
                }
                else
                {
                    _559 = 1.0;
                }
                float _583;
                if (_538 == 2u)
                {
                    float _582;
                    do
                    {
                        float _571 = dot(fast::normalize(Lights.lights[_494].xyz), fast::normalize(-_512));
                        if (_571 > Lights.lights[_500].x)
                        {
                            if (_571 < Lights.lights[_497].w)
                            {
                                float _580 = (_571 - Lights.lights[_500].x) / (Lights.lights[_497].w - Lights.lights[_500].x);
                                _582 = _580 * _580;
                                break;
                            }
                            _582 = 1.0;
                            break;
                        }
                        _582 = 0.0;
                        break;
                    } while(false);
                    _583 = _582;
                }
                else
                {
                    _583 = 1.0;
                }
                float3 _589 = (Lights.lights[_532].xyz * ((_559 * _583) * Lights.lights[_532].w)) * _517;
                float3 _627;
                if (Lights.lightInfo.y != 0u)
                {
                    float _599;
                    float _616;
                    do
                    {
                        _599 = _478 * _478;
                        float _601 = 1.0 - _599;
                        float _611 = (_517 * sqrt(((_409 * _409) * _601) + _599)) + (_409 * sqrt(((_517 * _517) * _601) + _599));
                        if (_611 > 0.0)
                        {
                            _616 = 0.5 / _611;
                            break;
                        }
                        _616 = 0.0;
                        break;
                    } while(false);
                    float _620 = ((_519 * _519) * (_599 - 1.0)) + 1.0;
                    _627 = _589 * float3(_616 * (_599 / ((3.1415927410125732421875 * _620) * _620)));
                }
                else
                {
                    _627 = float3(0.0);
                }
                uint _634 = uint(precise::max(Lights.lights[_500].z, 0.0));
                uint _637 = uint(precise::max(Lights.lights[_500].w, 1.0));
                bool _638 = Lights.lights[_500].z >= 0.0;
                uint _705;
                bool _706;
                if (_538 == 0u)
                {
                    float _647 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _649;
                    bool _652;
                    _649 = _634;
                    _652 = false;
                    bool _653;
                    uint _650;
                    for (uint _654 = 0u; _654 < _637; _649 = _650, _652 = _653, _654++)
                    {
                        bool _659 = !_652;
                        bool _666;
                        if (_659)
                        {
                            _666 = _647 <= Shadows.shadowRects[_634 + _654].w;
                        }
                        else
                        {
                            _666 = false;
                        }
                        if (_666)
                        {
                            _650 = _634 + _654;
                        }
                        else
                        {
                            _650 = _649;
                        }
                        _653 = _659 ? _666 : true;
                    }
                    _705 = _649;
                    _706 = _638 ? _652 : false;
                }
                else
                {
                    uint _704;
                    if (_538 == 1u)
                    {
                        float3 _675 = in.in_var_WORLD_POSITION - Lights.lights[_497].xyz;
                        float3 _676 = abs(_675);
                        float _686 = _676.x;
                        float _687 = _676.y;
                        bool _693;
                        if (_686 >= _687)
                        {
                            _693 = _686 >= _676.z;
                        }
                        else
                        {
                            _693 = false;
                        }
                        uint _700;
                        if (_693)
                        {
                            _700 = (_675.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _700 = (_687 >= _676.z) ? ((_675.y >= 0.0) ? 2u : 3u) : ((_675.z >= 0.0) ? 4u : 5u);
                        }
                        _704 = _634 + min(_700, (_637 - 1u));
                    }
                    else
                    {
                        _704 = _634;
                    }
                    _705 = _704;
                    _706 = _638;
                }
                float _875;
                if (_706)
                {
                    bool _714 = Shadows.shadowParams[_705].y > 0.5;
                    float _724;
                    if (_714)
                    {
                        _724 = Shadows.shadowParams[_705].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_497].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _724 = Shadows.shadowParams[_705].x;
                    }
                    float4 _736 = Shadows.shadowMatrices[_705] * float4(in.in_var_WORLD_POSITION + (_254 * (Lights.shadowInfo.x * _724)), 1.0);
                    float _738 = _736.w;
                    float3 _742 = _736.xyz / float3(precise::max(abs(_738), 9.9999996826552253889678874634872e-21));
                    bool _748;
                    if (_738 > 0.0)
                    {
                        _748 = _742.z >= 0.0;
                    }
                    else
                    {
                        _748 = false;
                    }
                    bool _753;
                    if (_748)
                    {
                        _753 = _742.z <= 1.0;
                    }
                    else
                    {
                        _753 = false;
                    }
                    bool _759;
                    if (_753)
                    {
                        _759 = abs(_742.x) <= 1.0;
                    }
                    else
                    {
                        _759 = false;
                    }
                    bool _765;
                    if (_759)
                    {
                        _765 = abs(_742.y) <= 1.0;
                    }
                    else
                    {
                        _765 = false;
                    }
                    float _767 = fast::clamp(_742.z, 0.0, 1.0);
                    float _785;
                    do
                    {
                        if (_714)
                        {
                            float _774 = Shadows.shadowParams[_705].z - Shadows.shadowParams[_705].w;
                            _785 = ((Shadows.shadowParams[_705].z * Shadows.shadowParams[_705].w) / _774) / (_767 + (Shadows.shadowParams[_705].w / _774));
                            break;
                        }
                        _785 = Shadows.shadowParams[_705].z + (_767 * (Shadows.shadowParams[_705].w - Shadows.shadowParams[_705].z));
                        break;
                    } while(false);
                    float _789 = _785 - (Lights.shadowInfo.y * _724);
                    int2 _803 = int2(Shadows.shadowRects[_705].xy);
                    int2 _807 = (_803 + int2(Shadows.shadowRects[_705].zz)) - int2(1);
                    int2 _810 = clamp(int2(floor(Shadows.shadowRects[_705].xy + (float2(fast::clamp((_742.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_742.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_705].z))), _803, _807);
                    int _814 = int(Lights.lightInfo.z != 0u);
                    int _815 = -_814;
                    float _817;
                    float _820;
                    _817 = 0.0;
                    _820 = 0.0;
                    float _818;
                    float _821;
                    for (int _822 = _815; _822 <= _814; _817 = _818, _820 = _821, _822++)
                    {
                        _818 = _817;
                        _821 = _820;
                        float _828;
                        float _830;
                        for (int _831 = _815; _831 <= _814; _818 = _828, _821 = _830, _831++)
                        {
                            float4 _848 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_810 + int2(_831, _822), _803, _807)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _849 = _848.x;
                            float _867;
                            do
                            {
                                if (_714)
                                {
                                    float _856 = Shadows.shadowParams[_705].z - Shadows.shadowParams[_705].w;
                                    _867 = ((Shadows.shadowParams[_705].z * Shadows.shadowParams[_705].w) / _856) / (_849 + (Shadows.shadowParams[_705].w / _856));
                                    break;
                                }
                                _867 = Shadows.shadowParams[_705].z + (_849 * (Shadows.shadowParams[_705].w - Shadows.shadowParams[_705].z));
                                break;
                            } while(false);
                            _830 = _821 + float(_867 >= _789);
                            _828 = _818 + 1.0;
                        }
                    }
                    float _874;
                    if (_765)
                    {
                        _874 = _820 / _817;
                    }
                    else
                    {
                        _874 = 1.0;
                    }
                    _875 = _874;
                }
                else
                {
                    _875 = 1.0;
                }
                _487 = _486 + (mix(mix(_589 * (_216.xyz * float3(0.3183098733425140380859375)), _627, _522 + ((float3(1.0) - _522) * _527)), (_216.xyz + (_432 * _527)) * _627, _470) * _875);
            }
            _878 = _477 + _486;
        }
        else
        {
            _878 = _477;
        }
        _1379 = _878;
    }
    else
    {
        float3x3 _890 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float3 _913 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_221, _304)) * _890), level(_336 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float _915 = fast::clamp(dot(_304, _221), 0.0, 1.0);
        float2 _917 = fast::clamp(float2(_915, _336), float2(0.0), float2(1.0));
        float4 _921 = brdfLutTexture.sample(brdfLutSampler, _917);
        float3 _923 = float3(1.0 - _336);
        float _927 = powr(1.0 - _915, 5.0);
        float _930 = _921.x;
        float _932 = _921.y;
        float3 _935 = (((_216.xyz + ((precise::max(_923, _216.xyz) - _216.xyz) * _927)) * _930) + float3(_932)) * 1.0;
        float _937 = 1.0 - (_930 + _932);
        float3 _938 = float3(1.0) - _216.xyz;
        float3 _941 = (_216.xyz + (_938 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _952 = brdfLutTexture.sample(brdfLutSampler, _917);
        float _957 = _952.x;
        float _959 = _952.y;
        float3 _962 = (((float3(0.039999999105930328369140625) + ((precise::max(_923, float3(0.039999999105930328369140625)) - float3(0.039999999105930328369140625)) * _927)) * _957) + float3(_959)) * 1.0;
        float _964 = 1.0 - (_957 + _959);
        float3 _972 = float3(_331);
        float3 _979 = mix(mix((irradianceEnvTexture.sample(envSampler, (_304 * _890)).xyz * Frame.iblParams.y) * _216.xyz, _913, _962 + (((_962 * _964) * float3(0.085714280605316162109375)) / (float3(1.0) - (float3(0.085714280605316162109375) * _964)))), (_935 + (((_935 * _937) * _941) / (float3(1.0) - (_941 * _937)))) * _913, _972) * (1.0 + (Material.pbrParams.w * (_359 - 1.0)));
        float _980 = _336 * _336;
        float3 _1378;
        if (Lights.lightInfo.x != 0u)
        {
            uint _986 = min(Lights.lightInfo.x, 64u);
            float3 _988;
            _988 = float3(0.0);
            float3 _989;
            for (uint _991 = 0u; _991 < _986; _988 = _989, _991++)
            {
                uint _996 = 4u * _991;
                uint _999 = _996 + 2u;
                uint _1002 = _996 + 3u;
                float3 _1014;
                if (uint(Lights.lights[_1002].y) != 0u)
                {
                    _1014 = Lights.lights[_999].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1014 = -Lights.lights[_996].xyz;
                }
                float3 _1015 = fast::normalize(_1014);
                float3 _1017 = fast::normalize(_1015 + _221);
                float _1019 = fast::clamp(dot(_304, _1015), 0.0, 1.0);
                float _1021 = fast::clamp(dot(_304, _1017), 0.0, 1.0);
                float _1027 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_221, _1017), 0.0, 1.0)), 0.0, 1.0), 5.0);
                uint _1032 = _996 + 1u;
                uint _1038 = uint(Lights.lights[_1002].y);
                float _1059;
                if (_1038 != 0u)
                {
                    float _1043 = length(_1014);
                    float _1058;
                    do
                    {
                        if (Lights.lights[_996].w <= 0.0)
                        {
                            _1058 = 1.0 / powr(_1043, 2.0);
                            break;
                        }
                        _1058 = precise::max(precise::min(1.0 - powr(_1043 / Lights.lights[_996].w, 4.0), 1.0), 0.0) / powr(_1043, 2.0);
                        break;
                    } while(false);
                    _1059 = _1058;
                }
                else
                {
                    _1059 = 1.0;
                }
                float _1083;
                if (_1038 == 2u)
                {
                    float _1082;
                    do
                    {
                        float _1071 = dot(fast::normalize(Lights.lights[_996].xyz), fast::normalize(-_1014));
                        if (_1071 > Lights.lights[_1002].x)
                        {
                            if (_1071 < Lights.lights[_999].w)
                            {
                                float _1080 = (_1071 - Lights.lights[_1002].x) / (Lights.lights[_999].w - Lights.lights[_1002].x);
                                _1082 = _1080 * _1080;
                                break;
                            }
                            _1082 = 1.0;
                            break;
                        }
                        _1082 = 0.0;
                        break;
                    } while(false);
                    _1083 = _1082;
                }
                else
                {
                    _1083 = 1.0;
                }
                float3 _1089 = (Lights.lights[_1032].xyz * ((_1059 * _1083) * Lights.lights[_1032].w)) * _1019;
                float3 _1127;
                if (Lights.lightInfo.y != 0u)
                {
                    float _1099;
                    float _1116;
                    do
                    {
                        _1099 = _980 * _980;
                        float _1101 = 1.0 - _1099;
                        float _1111 = (_1019 * sqrt(((_915 * _915) * _1101) + _1099)) + (_915 * sqrt(((_1019 * _1019) * _1101) + _1099));
                        if (_1111 > 0.0)
                        {
                            _1116 = 0.5 / _1111;
                            break;
                        }
                        _1116 = 0.0;
                        break;
                    } while(false);
                    float _1120 = ((_1021 * _1021) * (_1099 - 1.0)) + 1.0;
                    _1127 = _1089 * float3(_1116 * (_1099 / ((3.1415927410125732421875 * _1120) * _1120)));
                }
                else
                {
                    _1127 = float3(0.0);
                }
                uint _1134 = uint(precise::max(Lights.lights[_1002].z, 0.0));
                uint _1137 = uint(precise::max(Lights.lights[_1002].w, 1.0));
                bool _1138 = Lights.lights[_1002].z >= 0.0;
                uint _1205;
                bool _1206;
                if (_1038 == 0u)
                {
                    float _1147 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _1149;
                    bool _1152;
                    _1149 = _1134;
                    _1152 = false;
                    bool _1153;
                    uint _1150;
                    for (uint _1154 = 0u; _1154 < _1137; _1149 = _1150, _1152 = _1153, _1154++)
                    {
                        bool _1159 = !_1152;
                        bool _1166;
                        if (_1159)
                        {
                            _1166 = _1147 <= Shadows.shadowRects[_1134 + _1154].w;
                        }
                        else
                        {
                            _1166 = false;
                        }
                        if (_1166)
                        {
                            _1150 = _1134 + _1154;
                        }
                        else
                        {
                            _1150 = _1149;
                        }
                        _1153 = _1159 ? _1166 : true;
                    }
                    _1205 = _1149;
                    _1206 = _1138 ? _1152 : false;
                }
                else
                {
                    uint _1204;
                    if (_1038 == 1u)
                    {
                        float3 _1175 = in.in_var_WORLD_POSITION - Lights.lights[_999].xyz;
                        float3 _1176 = abs(_1175);
                        float _1186 = _1176.x;
                        float _1187 = _1176.y;
                        bool _1193;
                        if (_1186 >= _1187)
                        {
                            _1193 = _1186 >= _1176.z;
                        }
                        else
                        {
                            _1193 = false;
                        }
                        uint _1200;
                        if (_1193)
                        {
                            _1200 = (_1175.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _1200 = (_1187 >= _1176.z) ? ((_1175.y >= 0.0) ? 2u : 3u) : ((_1175.z >= 0.0) ? 4u : 5u);
                        }
                        _1204 = _1134 + min(_1200, (_1137 - 1u));
                    }
                    else
                    {
                        _1204 = _1134;
                    }
                    _1205 = _1204;
                    _1206 = _1138;
                }
                float _1375;
                if (_1206)
                {
                    bool _1214 = Shadows.shadowParams[_1205].y > 0.5;
                    float _1224;
                    if (_1214)
                    {
                        _1224 = Shadows.shadowParams[_1205].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_999].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _1224 = Shadows.shadowParams[_1205].x;
                    }
                    float4 _1236 = Shadows.shadowMatrices[_1205] * float4(in.in_var_WORLD_POSITION + (_254 * (Lights.shadowInfo.x * _1224)), 1.0);
                    float _1238 = _1236.w;
                    float3 _1242 = _1236.xyz / float3(precise::max(abs(_1238), 9.9999996826552253889678874634872e-21));
                    bool _1248;
                    if (_1238 > 0.0)
                    {
                        _1248 = _1242.z >= 0.0;
                    }
                    else
                    {
                        _1248 = false;
                    }
                    bool _1253;
                    if (_1248)
                    {
                        _1253 = _1242.z <= 1.0;
                    }
                    else
                    {
                        _1253 = false;
                    }
                    bool _1259;
                    if (_1253)
                    {
                        _1259 = abs(_1242.x) <= 1.0;
                    }
                    else
                    {
                        _1259 = false;
                    }
                    bool _1265;
                    if (_1259)
                    {
                        _1265 = abs(_1242.y) <= 1.0;
                    }
                    else
                    {
                        _1265 = false;
                    }
                    float _1267 = fast::clamp(_1242.z, 0.0, 1.0);
                    float _1285;
                    do
                    {
                        if (_1214)
                        {
                            float _1274 = Shadows.shadowParams[_1205].z - Shadows.shadowParams[_1205].w;
                            _1285 = ((Shadows.shadowParams[_1205].z * Shadows.shadowParams[_1205].w) / _1274) / (_1267 + (Shadows.shadowParams[_1205].w / _1274));
                            break;
                        }
                        _1285 = Shadows.shadowParams[_1205].z + (_1267 * (Shadows.shadowParams[_1205].w - Shadows.shadowParams[_1205].z));
                        break;
                    } while(false);
                    float _1289 = _1285 - (Lights.shadowInfo.y * _1224);
                    int2 _1303 = int2(Shadows.shadowRects[_1205].xy);
                    int2 _1307 = (_1303 + int2(Shadows.shadowRects[_1205].zz)) - int2(1);
                    int2 _1310 = clamp(int2(floor(Shadows.shadowRects[_1205].xy + (float2(fast::clamp((_1242.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1242.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1205].z))), _1303, _1307);
                    int _1314 = int(Lights.lightInfo.z != 0u);
                    int _1315 = -_1314;
                    float _1317;
                    float _1320;
                    _1317 = 0.0;
                    _1320 = 0.0;
                    float _1318;
                    float _1321;
                    for (int _1322 = _1315; _1322 <= _1314; _1317 = _1318, _1320 = _1321, _1322++)
                    {
                        _1318 = _1317;
                        _1321 = _1320;
                        float _1328;
                        float _1330;
                        for (int _1331 = _1315; _1331 <= _1314; _1318 = _1328, _1321 = _1330, _1331++)
                        {
                            float4 _1348 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1310 + int2(_1331, _1322), _1303, _1307)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _1349 = _1348.x;
                            float _1367;
                            do
                            {
                                if (_1214)
                                {
                                    float _1356 = Shadows.shadowParams[_1205].z - Shadows.shadowParams[_1205].w;
                                    _1367 = ((Shadows.shadowParams[_1205].z * Shadows.shadowParams[_1205].w) / _1356) / (_1349 + (Shadows.shadowParams[_1205].w / _1356));
                                    break;
                                }
                                _1367 = Shadows.shadowParams[_1205].z + (_1349 * (Shadows.shadowParams[_1205].w - Shadows.shadowParams[_1205].z));
                                break;
                            } while(false);
                            _1330 = _1321 + float(_1367 >= _1289);
                            _1328 = _1318 + 1.0;
                        }
                    }
                    float _1374;
                    if (_1265)
                    {
                        _1374 = _1320 / _1317;
                    }
                    else
                    {
                        _1374 = 1.0;
                    }
                    _1375 = _1374;
                }
                else
                {
                    _1375 = 1.0;
                }
                _989 = _988 + (mix(mix(_1089 * (_216.xyz * float3(0.3183098733425140380859375)), _1127, float3(0.039999999105930328369140625) + (float3(0.959999978542327880859375) * _1027)), (_216.xyz + (_938 * _1027)) * _1127, _972) * _1375);
            }
            _1378 = _979 + _988;
        }
        else
        {
            _1378 = _979;
        }
        _1379 = _1378;
    }
    float2 _1386 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
    float4 _1401 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1386) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1386) + Material.uvTransform[9u].z));
    float3 _1409 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1401.xyz;
    float3 _1417;
    if ((in.in_var_DRAWFLAGS & 1u) != 0u)
    {
        _1417 = _1409 + _216.xyz;
    }
    else
    {
        _1417 = _1409 + _1379;
    }
    float4 _1428;
    if (Material.materialFlags.x == 1u)
    {
        if (_216.w < Material.alphaParams.x)
        {
            discard_fragment();
        }
        float4 _1427;
        _1427.w = 1.0;
        _1428 = _1427;
    }
    else
    {
        _1428 = _216;
    }
    float3 _1435 = _1417 * Frame.iblParams.x;
    float3 _1494;
    if (Frame.frameFlags.y == 0u)
    {
        float3 _1478;
        do
        {
            float _1446 = precise::min(_1435.x, precise::min(_1435.y, _1435.z));
            float _1454;
            if (_1446 < 0.07999999821186065673828125)
            {
                _1454 = _1446 - ((6.25 * _1446) * _1446);
            }
            else
            {
                _1454 = 0.039999999105930328369140625;
            }
            float3 _1456 = _1435 - float3(_1454);
            float _1461 = precise::max(_1456.x, precise::max(_1456.y, _1456.z));
            if (_1461 < 0.7599999904632568359375)
            {
                _1478 = _1456;
                break;
            }
            float _1467 = 1.0 - (0.0576000027358531951904296875 / (_1461 + (-0.519999980926513671875)));
            _1478 = mix(_1456 * (_1467 / _1461), float3(1.0) * _1467, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1461 - _1467)) + 1.0))));
            break;
        } while(false);
        _1494 = _1478;
    }
    else
    {
        float3 _1493;
        if (Frame.frameFlags.y == 1u)
        {
            float3 _1482 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1435;
            _1493 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1482 * (_1482 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1482 * ((_1482 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
        }
        else
        {
            _1493 = _1435;
        }
        _1494 = _1493;
    }
    float3 _1499;
    if (Frame.frameFlags.x != 0u)
    {
        _1499 = powr(_1494, float3(0.454545438289642333984375));
    }
    else
    {
        _1499 = _1494;
    }
    out.out_var_SV_Target0 = float4(_1499, _1428.w);
    return out;
}

