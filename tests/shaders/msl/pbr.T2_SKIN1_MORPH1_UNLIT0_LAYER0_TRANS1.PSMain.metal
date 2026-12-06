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

struct type_Object
{
    float4x4 world;
    float4x4 normalMatrix;
    uint4 morphInfo;
    float4 morphWeights[2];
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

constant float4 _198 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], constant type_MaterialExt& MaterialExt [[buffer(4)]], constant type_Object& Object [[buffer(5)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texture2d<float> shadowAtlas [[texture(3)]], texture2d<float> transmissionFramebufferTexture [[texture(4)]], texture2d<float> baseColorTexture [[texture(5)]], texture2d<float> metallicRoughnessTexture [[texture(6)]], texture2d<float> normalTexture [[texture(7)]], texture2d<float> occlusionTexture [[texture(8)]], texture2d<float> emissiveTexture [[texture(9)]], texture2d<float> transmissionTexture [[texture(10)]], texture2d<float> thicknessTexture [[texture(11)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler transmissionSampler [[sampler(9)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _1780;
    do
    {
        float2 _220 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _235 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _220) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _220) + Material.uvTransform[1u].z));
        float4 _237 = (Material.baseColorFactor * _235) * in.in_var_COLOR0;
        float4 _244;
        if (Material.materialFlags.x == 0u)
        {
            float4 _243 = _237;
            _243.w = 1.0;
            _244 = _243;
        }
        else
        {
            _244 = _237;
        }
        float3 _248 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _249 = fast::normalize(_248);
        float3 _250 = fast::normalize(in.in_var_TANGENT);
        float3 _251 = fast::normalize(in.in_var_BINORMAL);
        float3 _252 = fast::normalize(in.in_var_NORMAL);
        float3 _253 = dfdx(in.in_var_WORLD_POSITION);
        float3 _254 = dfdy(in.in_var_WORLD_POSITION);
        float3 _255 = cross(_253, _254);
        float3 _273;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _272;
            if (dot(_255, _255) > 1.0000000031710768509710513471353e-30)
            {
                float3 _264 = fast::normalize(_255);
                float3 _271;
                if (dot(_264, _248) < 0.0)
                {
                    _271 = -_264;
                }
                else
                {
                    _271 = _264;
                }
                _272 = _271;
            }
            else
            {
                _272 = _252;
            }
            _273 = _272;
        }
        else
        {
            _273 = _252;
        }
        float3 _280;
        float3 _281;
        float3 _282;
        if (!gl_FrontFacing)
        {
            _280 = -_251;
            _281 = -_250;
            _282 = -_273;
        }
        else
        {
            _280 = _251;
            _281 = _250;
            _282 = _273;
        }
        float2 _289 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _304 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _289) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _289) + Material.uvTransform[5u].z));
        bool _313;
        if (Material.materialFlags.z != 0u)
        {
            _313 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _313 = false;
        }
        float3 _332;
        if (_313)
        {
            float3 _322 = fast::normalize(((_304.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _332 = fast::normalize(((_281 * _322.x) + (_280 * _322.y)) + (_282 * _322.z));
        }
        else
        {
            _332 = _282;
        }
        float2 _339 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _354 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _339) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _339) + Material.uvTransform[3u].z));
        float2 _371 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].z == 1u));
        float4 _386 = transmissionTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[20u].xy, _371) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _371) + MaterialExt.uvTransformExt[21u].z));
        float2 _393 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].w == 1u));
        float4 _408 = thicknessTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[22u].xy, _393) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _393) + MaterialExt.uvTransformExt[23u].z));
        float2 _415 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _430 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _415) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _415) + Material.uvTransform[7u].z));
        float _447;
        float3 _448;
        if (Material.materialFlags2.x != 0u)
        {
            _447 = Material.extParams0.y;
            _448 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _447 = 1.5;
            _448 = float3(0.039999999105930328369140625);
        }
        bool _450 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _472;
        float _473;
        if (_450)
        {
            float _463;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _463 = MaterialExt.transmission.x * _386.x;
            }
            else
            {
                _463 = MaterialExt.transmission.x;
            }
            float _471;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _471 = MaterialExt.transmission.y;
            }
            else
            {
                _471 = 0.0;
            }
            _472 = _463;
            _473 = _471;
        }
        else
        {
            _472 = 0.0;
            _473 = 0.0;
        }
        bool _475 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _494;
        float3 _495;
        float _496;
        if (_475)
        {
            float _493;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _493 = MaterialExt.transmission.z * _408.y;
            }
            else
            {
                _493 = MaterialExt.transmission.z;
            }
            _494 = MaterialExt.transmission.w;
            _495 = MaterialExt.attenuation.xyz;
            _496 = _493;
        }
        else
        {
            _494 = 0.0;
            _495 = float3(0.0);
            _496 = 0.0;
        }
        float _497 = fast::clamp(fast::clamp(Material.pbrParams.y * _354.y, 0.0, 1.0), 0.0, 1.0);
        float _499 = _497 * _497;
        float3x3 _510 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _513 = irradianceEnvTexture.sample(envSampler, (_332 * _510));
        float3 _518 = (_513.xyz * Frame.iblParams.y) * _244.xyz;
        float3 _992;
        if (_450)
        {
            float3 _958;
            float _959;
            if (_473 != 0.0)
            {
                float _529 = ((_447 - 1.0) * 0.02500000037252902984619140625) * _473;
                float _530 = _447 - _529;
                float _531 = _447 + _529;
                float3 _532 = -_249;
                float3 _533 = fast::normalize(_332);
                float3 _535 = refract(_532, _533, 1.0 / _530);
                float3 _536 = -_533;
                float _537 = dot(_535, _535);
                bool _542;
                if (_537 > 0.0)
                {
                    _542 = _537 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _542 = false;
                }
                float3 _546;
                if (_542)
                {
                    _546 = fast::normalize(_535);
                }
                else
                {
                    _546 = _536;
                }
                float _589;
                float _590;
                bool _597;
                float3 _562 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _572 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_546 * _496) * _562), 1.0);
                float2 _576 = _572.xy / float2(_572.w);
                float2 _583 = float2((_576.x * 0.5) + 0.5, 0.5 - (_576.y * 0.5));
                float3 _650;
                do
                {
                    _589 = float(Frame.frameFlags.z & 65535u);
                    _590 = log2(_589);
                    float _595 = _590 * (_497 * fast::clamp((_530 * 2.0) - 2.0, 0.0, 1.0));
                    _597 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_597)
                    {
                        _650 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _583, level(_595)).xyz;
                        break;
                    }
                    float _606 = exp2(_595) - 1.0;
                    if (_606 < 0.5)
                    {
                        _650 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _583, level(0.0)).xyz;
                        break;
                    }
                    float _616 = (0.5 * _606) / _589;
                    float _619 = -_616;
                    _650 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_583 + float2(_619)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_583 + float2(_616, _619)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_583 + float2(_619, _616)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_583 + float2(_616)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _653 = refract(_532, _533, 1.0 / _447);
                float _654 = dot(_653, _653);
                bool _659;
                if (_654 > 0.0)
                {
                    _659 = _654 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _659 = false;
                }
                float3 _663;
                if (_659)
                {
                    _663 = fast::normalize(_653);
                }
                else
                {
                    _663 = _536;
                }
                float4 _671 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_663 * _496) * _562), 1.0);
                float2 _675 = _671.xy / float2(_671.w);
                float2 _682 = float2((_675.x * 0.5) + 0.5, 0.5 - (_675.y * 0.5));
                float3 _742;
                do
                {
                    float _689 = _590 * (_497 * fast::clamp((_447 * 2.0) - 2.0, 0.0, 1.0));
                    if (_597)
                    {
                        _742 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _682, level(_689)).xyz;
                        break;
                    }
                    float _698 = exp2(_689) - 1.0;
                    if (_698 < 0.5)
                    {
                        _742 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _682, level(0.0)).xyz;
                        break;
                    }
                    float _708 = (0.5 * _698) / _589;
                    float _711 = -_708;
                    _742 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_682 + float2(_711)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_682 + float2(_708, _711)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_682 + float2(_711, _708)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_682 + float2(_708)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _745 = refract(_532, _533, 1.0 / _531);
                float _746 = dot(_745, _745);
                bool _751;
                if (_746 > 0.0)
                {
                    _751 = _746 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _751 = false;
                }
                float3 _755;
                if (_751)
                {
                    _755 = fast::normalize(_745);
                }
                else
                {
                    _755 = _536;
                }
                float3 _757 = (_755 * _496) * _562;
                float4 _764 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _757, 1.0);
                float2 _768 = _764.xy / float2(_764.w);
                float2 _775 = float2((_768.x * 0.5) + 0.5, 0.5 - (_768.y * 0.5));
                float3 _835;
                do
                {
                    float _782 = _590 * (_497 * fast::clamp((_531 * 2.0) - 2.0, 0.0, 1.0));
                    if (_597)
                    {
                        _835 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _775, level(_782)).xyz;
                        break;
                    }
                    float _791 = exp2(_782) - 1.0;
                    if (_791 < 0.5)
                    {
                        _835 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _775, level(0.0)).xyz;
                        break;
                    }
                    float _801 = (0.5 * _791) / _589;
                    float _804 = -_801;
                    _835 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_775 + float2(_804)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_775 + float2(_801, _804)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_775 + float2(_804, _801)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_775 + float2(_801)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _958 = float3(_650.x, _742.y, _835.z);
                _959 = length(_757);
            }
            else
            {
                float3 _839 = fast::normalize(_332);
                float3 _841 = refract(-_249, _839, 1.0 / _447);
                float _843 = dot(_841, _841);
                bool _848;
                if (_843 > 0.0)
                {
                    _848 = _843 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _848 = false;
                }
                float3 _852;
                if (_848)
                {
                    _852 = fast::normalize(_841);
                }
                else
                {
                    _852 = -_839;
                }
                float3 _870 = (_852 * _496) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _879 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _870, 1.0);
                float2 _883 = _879.xy / float2(_879.w);
                float2 _890 = float2((_883.x * 0.5) + 0.5, 0.5 - (_883.y * 0.5));
                float3 _957;
                do
                {
                    float _896 = float(Frame.frameFlags.z & 65535u);
                    float _902 = log2(_896) * (_497 * fast::clamp((_447 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _957 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _890, level(_902)).xyz;
                        break;
                    }
                    float _913 = exp2(_902) - 1.0;
                    if (_913 < 0.5)
                    {
                        _957 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _890, level(0.0)).xyz;
                        break;
                    }
                    float _923 = (0.5 * _913) / _896;
                    float _926 = -_923;
                    _957 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_890 + float2(_926)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_890 + float2(_923, _926)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_890 + float2(_926, _923)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_890 + float2(_923)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _958 = _957;
                _959 = length(_870);
            }
            float3 _973;
            do
            {
                if (_494 == 0.0)
                {
                    _973 = _958;
                    break;
                }
                if (_959 == 0.0)
                {
                    _973 = _958;
                    break;
                }
                _973 = powr(_495, float3(precise::min(_959 / _494, 3.0000000054977557577780399428115e+38))) * _958;
                break;
            } while(false);
            float4 _981 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(fast::clamp(dot(_332, _249), 0.0, 1.0), _497), float2(0.0), float2(1.0)), level(0.0));
            _992 = mix(_518, ((float3(1.0) - ((_448 * _981.x) + (float3(1.0) * _981.y))) * _973) * _244.xyz, float3(_472));
        }
        else
        {
            _992 = _518;
        }
        float _994 = fast::clamp(dot(_332, _249), 0.0, 1.0);
        float2 _996 = fast::clamp(float2(_994, _497), float2(0.0), float2(1.0));
        float4 _1000 = brdfLutTexture.sample(brdfLutSampler, _996);
        float3 _1002 = float3(1.0 - _497);
        float _1006 = powr(1.0 - _994, 5.0);
        float _1009 = _1000.x;
        float _1011 = _1000.y;
        float3 _1014 = (((_244.xyz + ((precise::max(_1002, _244.xyz) - _244.xyz) * _1006)) * _1009) + float3(_1011)) * 1.0;
        float _1016 = 1.0 - (_1009 + _1011);
        float3 _1017 = float3(1.0) - _244.xyz;
        float3 _1020 = (_244.xyz + (_1017 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _1030 = brdfLutTexture.sample(brdfLutSampler, _996);
        float _1035 = _1030.x;
        float _1037 = _1030.y;
        float3 _1040 = (((_448 + ((precise::max(_1002, _448) - _448) * _1006)) * _1035) + float3(_1037)) * 1.0;
        float _1042 = 1.0 - (_1035 + _1037);
        float3 _1043 = float3(1.0) - _448;
        float3 _1046 = (_448 + (_1043 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1057 = -_249;
        float3 _1067 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(_1057, _332)) * _510), level(_497 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float3 _1070 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _354.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1078 = (mix(mix(_992, _1067, _1040 + (((_1040 * _1042) * _1046) / (float3(1.0) - (_1046 * _1042)))), (_1014 + (((_1014 * _1016) * _1020) / (float3(1.0) - (_1020 * _1016)))) * _1067, _1070) * 1.0) * (1.0 + (Material.pbrParams.w * (_430.x - 1.0)));
        float3 _1645;
        if (Lights.lightInfo.x != 0u)
        {
            uint _1084 = min(Lights.lightInfo.x, 64u);
            float3 _1086;
            _1086 = float3(0.0);
            float3 _1087;
            for (uint _1089 = 0u; _1089 < _1084; _1086 = _1087, _1089++)
            {
                uint _1094 = 4u * _1089;
                uint _1097 = _1094 + 2u;
                uint _1100 = _1094 + 3u;
                float3 _1112;
                if (uint(Lights.lights[_1100].y) != 0u)
                {
                    _1112 = Lights.lights[_1097].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1112 = -Lights.lights[_1094].xyz;
                }
                float3 _1113 = fast::normalize(_1112);
                float _1115 = fast::clamp(dot(_332, _1113), 0.0, 1.0);
                uint _1116 = _1094 + 1u;
                uint _1122 = uint(Lights.lights[_1100].y);
                bool _1123 = _1122 != 0u;
                float _1143;
                if (_1123)
                {
                    float _1127 = length(_1112);
                    float _1142;
                    do
                    {
                        if (Lights.lights[_1094].w <= 0.0)
                        {
                            _1142 = 1.0 / powr(_1127, 2.0);
                            break;
                        }
                        _1142 = precise::max(precise::min(1.0 - powr(_1127 / Lights.lights[_1094].w, 4.0), 1.0), 0.0) / powr(_1127, 2.0);
                        break;
                    } while(false);
                    _1143 = _1142;
                }
                else
                {
                    _1143 = 1.0;
                }
                bool _1144 = _1122 == 2u;
                float _1167;
                if (_1144)
                {
                    float _1166;
                    do
                    {
                        float _1155 = dot(fast::normalize(Lights.lights[_1094].xyz), fast::normalize(-_1112));
                        if (_1155 > Lights.lights[_1100].x)
                        {
                            if (_1155 < Lights.lights[_1097].w)
                            {
                                float _1164 = (_1155 - Lights.lights[_1100].x) / (Lights.lights[_1097].w - Lights.lights[_1100].x);
                                _1166 = _1164 * _1164;
                                break;
                            }
                            _1166 = 1.0;
                            break;
                        }
                        _1166 = 0.0;
                        break;
                    } while(false);
                    _1167 = _1166;
                }
                else
                {
                    _1167 = 1.0;
                }
                float3 _1172 = Lights.lights[_1116].xyz * ((_1143 * _1167) * Lights.lights[_1116].w);
                float3 _1175 = (_1172 * _1115) * (_244.xyz * float3(0.3183098733425140380859375));
                float3 _1339;
                float3 _1340;
                if (_450)
                {
                    float3 _1180 = fast::normalize(_332);
                    float3 _1182 = refract(_1057, _1180, 1.0 / _447);
                    float _1184 = dot(_1182, _1182);
                    bool _1189;
                    if (_1184 > 0.0)
                    {
                        _1189 = _1184 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _1189 = false;
                    }
                    float3 _1193;
                    if (_1189)
                    {
                        _1193 = fast::normalize(_1182);
                    }
                    else
                    {
                        _1193 = -_1180;
                    }
                    float3 _1211 = (_1193 * _496) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _1212 = _1112 - _1211;
                    float _1217 = _499 * fast::clamp((_447 * 2.0) - 2.0, 0.0, 1.0);
                    float3 _1218 = fast::normalize(_249);
                    float3 _1219 = fast::normalize(fast::normalize(_1212));
                    float3 _1225 = fast::normalize(_1219 + ((_1180 * 2.0) * dot(-_1219, _1180)));
                    float3 _1227 = fast::normalize(_1225 + _1218);
                    float _1229 = fast::clamp(dot(_1180, _1227), 0.0, 1.0);
                    float _1230 = _1217 * _1217;
                    float _1234 = ((_1229 * _1229) * (_1230 - 1.0)) + 1.0;
                    float _1246 = fast::clamp(dot(_1180, _1225), 0.0, 1.0);
                    float _1248 = fast::clamp(dot(_1180, _1218), 0.0, 1.0);
                    float _1267;
                    do
                    {
                        float _1252 = 1.0 - _1230;
                        float _1262 = (_1246 * sqrt(((_1248 * _1248) * _1252) + _1230)) + (_1248 * sqrt(((_1246 * _1246) * _1252) + _1230));
                        if (_1262 > 0.0)
                        {
                            _1267 = 0.5 / _1262;
                            break;
                        }
                        _1267 = 0.0;
                        break;
                    } while(false);
                    float3 _1272 = _1172 * ((((float3(1.0) - (_448 + (_1043 * powr(fast::clamp(1.0 - fast::clamp(dot(_1218, _1227), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _244.xyz) * (_1230 / ((3.1415927410125732421875 * _1234) * _1234))) * _1267);
                    float3 _1290;
                    if (_475)
                    {
                        float _1275 = length(_1211);
                        float3 _1289;
                        do
                        {
                            if (_494 == 0.0)
                            {
                                _1289 = _1272;
                                break;
                            }
                            if (_1275 == 0.0)
                            {
                                _1289 = _1272;
                                break;
                            }
                            _1289 = powr(_495, float3(precise::min(_1275 / _494, 3.0000000054977557577780399428115e+38))) * _1272;
                            break;
                        } while(false);
                        _1290 = _1289;
                    }
                    else
                    {
                        _1290 = _1272;
                    }
                    float _1312;
                    if (_1123)
                    {
                        float _1296 = length(_1212);
                        float _1311;
                        do
                        {
                            if (Lights.lights[_1094].w <= 0.0)
                            {
                                _1311 = 1.0 / powr(_1296, 2.0);
                                break;
                            }
                            _1311 = precise::max(precise::min(1.0 - powr(_1296 / Lights.lights[_1094].w, 4.0), 1.0), 0.0) / powr(_1296, 2.0);
                            break;
                        } while(false);
                        _1312 = _1311;
                    }
                    else
                    {
                        _1312 = 1.0;
                    }
                    float _1335;
                    if (_1144)
                    {
                        float _1334;
                        do
                        {
                            float _1323 = dot(fast::normalize(Lights.lights[_1094].xyz), fast::normalize(-_1212));
                            if (_1323 > Lights.lights[_1100].x)
                            {
                                if (_1323 < Lights.lights[_1097].w)
                                {
                                    float _1332 = (_1323 - Lights.lights[_1100].x) / (Lights.lights[_1097].w - Lights.lights[_1100].x);
                                    _1334 = _1332 * _1332;
                                    break;
                                }
                                _1334 = 1.0;
                                break;
                            }
                            _1334 = 0.0;
                            break;
                        } while(false);
                        _1335 = _1334;
                    }
                    else
                    {
                        _1335 = 1.0;
                    }
                    _1339 = mix(_1175, _1290, float3(_472));
                    _1340 = Lights.lights[_1116].xyz * ((_1312 * _1335) * Lights.lights[_1116].w);
                }
                else
                {
                    _1339 = _1175;
                    _1340 = _1172;
                }
                float3 _1342 = fast::normalize(_1113 + _249);
                float _1344 = fast::clamp(dot(_332, _1342), 0.0, 1.0);
                float3 _1347 = _448 * 1.0;
                float _1352 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_249, _1342), 0.0, 1.0)), 0.0, 1.0), 5.0);
                float3 _1393;
                if (Lights.lightInfo.y != 0u)
                {
                    float _1365;
                    float _1382;
                    do
                    {
                        _1365 = _499 * _499;
                        float _1367 = 1.0 - _1365;
                        float _1377 = (_1115 * sqrt(((_994 * _994) * _1367) + _1365)) + (_994 * sqrt(((_1115 * _1115) * _1367) + _1365));
                        if (_1377 > 0.0)
                        {
                            _1382 = 0.5 / _1377;
                            break;
                        }
                        _1382 = 0.0;
                        break;
                    } while(false);
                    float _1386 = ((_1344 * _1344) * (_1365 - 1.0)) + 1.0;
                    _1393 = (_1340 * _1115) * float3(_1382 * (_1365 / ((3.1415927410125732421875 * _1386) * _1386)));
                }
                else
                {
                    _1393 = float3(0.0);
                }
                uint _1401 = uint(precise::max(Lights.lights[_1100].z, 0.0));
                uint _1404 = uint(precise::max(Lights.lights[_1100].w, 1.0));
                bool _1405 = Lights.lights[_1100].z >= 0.0;
                uint _1472;
                bool _1473;
                if (_1122 == 0u)
                {
                    float _1414 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _1416;
                    bool _1419;
                    _1416 = _1401;
                    _1419 = false;
                    bool _1420;
                    uint _1417;
                    for (uint _1421 = 0u; _1421 < _1404; _1416 = _1417, _1419 = _1420, _1421++)
                    {
                        bool _1426 = !_1419;
                        bool _1433;
                        if (_1426)
                        {
                            _1433 = _1414 <= Shadows.shadowRects[_1401 + _1421].w;
                        }
                        else
                        {
                            _1433 = false;
                        }
                        if (_1433)
                        {
                            _1417 = _1401 + _1421;
                        }
                        else
                        {
                            _1417 = _1416;
                        }
                        _1420 = _1426 ? _1433 : true;
                    }
                    _1472 = _1416;
                    _1473 = _1405 ? _1419 : false;
                }
                else
                {
                    uint _1471;
                    if (_1122 == 1u)
                    {
                        float3 _1442 = in.in_var_WORLD_POSITION - Lights.lights[_1097].xyz;
                        float3 _1443 = abs(_1442);
                        float _1453 = _1443.x;
                        float _1454 = _1443.y;
                        bool _1460;
                        if (_1453 >= _1454)
                        {
                            _1460 = _1453 >= _1443.z;
                        }
                        else
                        {
                            _1460 = false;
                        }
                        uint _1467;
                        if (_1460)
                        {
                            _1467 = (_1442.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _1467 = (_1454 >= _1443.z) ? ((_1442.y >= 0.0) ? 2u : 3u) : ((_1442.z >= 0.0) ? 4u : 5u);
                        }
                        _1471 = _1401 + min(_1467, (_1404 - 1u));
                    }
                    else
                    {
                        _1471 = _1401;
                    }
                    _1472 = _1471;
                    _1473 = _1405;
                }
                float _1642;
                if (_1473)
                {
                    bool _1481 = Shadows.shadowParams[_1472].y > 0.5;
                    float _1491;
                    if (_1481)
                    {
                        _1491 = Shadows.shadowParams[_1472].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1097].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _1491 = Shadows.shadowParams[_1472].x;
                    }
                    float4 _1503 = Shadows.shadowMatrices[_1472] * float4(in.in_var_WORLD_POSITION + (_282 * (Lights.shadowInfo.x * _1491)), 1.0);
                    float _1505 = _1503.w;
                    float3 _1509 = _1503.xyz / float3(precise::max(abs(_1505), 9.9999996826552253889678874634872e-21));
                    bool _1515;
                    if (_1505 > 0.0)
                    {
                        _1515 = _1509.z >= 0.0;
                    }
                    else
                    {
                        _1515 = false;
                    }
                    bool _1520;
                    if (_1515)
                    {
                        _1520 = _1509.z <= 1.0;
                    }
                    else
                    {
                        _1520 = false;
                    }
                    bool _1526;
                    if (_1520)
                    {
                        _1526 = abs(_1509.x) <= 1.0;
                    }
                    else
                    {
                        _1526 = false;
                    }
                    bool _1532;
                    if (_1526)
                    {
                        _1532 = abs(_1509.y) <= 1.0;
                    }
                    else
                    {
                        _1532 = false;
                    }
                    float _1534 = fast::clamp(_1509.z, 0.0, 1.0);
                    float _1552;
                    do
                    {
                        if (_1481)
                        {
                            float _1541 = Shadows.shadowParams[_1472].z - Shadows.shadowParams[_1472].w;
                            _1552 = ((Shadows.shadowParams[_1472].z * Shadows.shadowParams[_1472].w) / _1541) / (_1534 + (Shadows.shadowParams[_1472].w / _1541));
                            break;
                        }
                        _1552 = Shadows.shadowParams[_1472].z + (_1534 * (Shadows.shadowParams[_1472].w - Shadows.shadowParams[_1472].z));
                        break;
                    } while(false);
                    float _1556 = _1552 - (Lights.shadowInfo.y * _1491);
                    int2 _1570 = int2(Shadows.shadowRects[_1472].xy);
                    int2 _1574 = (_1570 + int2(Shadows.shadowRects[_1472].zz)) - int2(1);
                    int2 _1577 = clamp(int2(floor(Shadows.shadowRects[_1472].xy + (float2(fast::clamp((_1509.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1509.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1472].z))), _1570, _1574);
                    int _1581 = int(Lights.lightInfo.z != 0u);
                    int _1582 = -_1581;
                    float _1584;
                    float _1587;
                    _1584 = 0.0;
                    _1587 = 0.0;
                    float _1585;
                    float _1588;
                    for (int _1589 = _1582; _1589 <= _1581; _1584 = _1585, _1587 = _1588, _1589++)
                    {
                        _1585 = _1584;
                        _1588 = _1587;
                        float _1595;
                        float _1597;
                        for (int _1598 = _1582; _1598 <= _1581; _1585 = _1595, _1588 = _1597, _1598++)
                        {
                            float4 _1615 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1577 + int2(_1598, _1589), _1570, _1574)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _1616 = _1615.x;
                            float _1634;
                            do
                            {
                                if (_1481)
                                {
                                    float _1623 = Shadows.shadowParams[_1472].z - Shadows.shadowParams[_1472].w;
                                    _1634 = ((Shadows.shadowParams[_1472].z * Shadows.shadowParams[_1472].w) / _1623) / (_1616 + (Shadows.shadowParams[_1472].w / _1623));
                                    break;
                                }
                                _1634 = Shadows.shadowParams[_1472].z + (_1616 * (Shadows.shadowParams[_1472].w - Shadows.shadowParams[_1472].z));
                                break;
                            } while(false);
                            _1597 = _1588 + float(_1634 >= _1556);
                            _1595 = _1585 + 1.0;
                        }
                    }
                    float _1641;
                    if (_1532)
                    {
                        _1641 = _1587 / _1584;
                    }
                    else
                    {
                        _1641 = 1.0;
                    }
                    _1642 = _1641;
                }
                else
                {
                    _1642 = 1.0;
                }
                _1087 = _1086 + ((mix(mix(_1339, _1393, _1347 + ((float3(1.0) - _1347) * _1352)), (_244.xyz + (_1017 * _1352)) * _1393, _1070) * 1.0) * _1642);
            }
            _1645 = _1078 + _1086;
        }
        else
        {
            _1645 = _1078;
        }
        float2 _1652 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1667 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1652) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1652) + Material.uvTransform[9u].z));
        float3 _1675 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1667.xyz;
        float3 _1682;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1682 = _1675 + _244.xyz;
        }
        else
        {
            _1682 = _1675 + _1645;
        }
        float4 _1693;
        if (Material.materialFlags.x == 1u)
        {
            if (_244.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1692;
            _1692.w = 1.0;
            _1693 = _1692;
        }
        else
        {
            _1693 = _244;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1780 = float4(_1682, _1693.w);
            break;
        }
        float3 _1710 = _1682 * Frame.iblParams.x;
        float3 _1769;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1753;
            do
            {
                float _1721 = precise::min(_1710.x, precise::min(_1710.y, _1710.z));
                float _1729;
                if (_1721 < 0.07999999821186065673828125)
                {
                    _1729 = _1721 - ((6.25 * _1721) * _1721);
                }
                else
                {
                    _1729 = 0.039999999105930328369140625;
                }
                float3 _1731 = _1710 - float3(_1729);
                float _1736 = precise::max(_1731.x, precise::max(_1731.y, _1731.z));
                if (_1736 < 0.7599999904632568359375)
                {
                    _1753 = _1731;
                    break;
                }
                float _1742 = 1.0 - (0.0576000027358531951904296875 / (_1736 + (-0.519999980926513671875)));
                _1753 = mix(_1731 * (_1742 / _1736), float3(1.0) * _1742, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1736 - _1742)) + 1.0))));
                break;
            } while(false);
            _1769 = _1753;
        }
        else
        {
            float3 _1768;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1757 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1710;
                _1768 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1757 * (_1757 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1757 * ((_1757 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1768 = _1710;
            }
            _1769 = _1768;
        }
        float3 _1774;
        if (Frame.frameFlags.x != 0u)
        {
            _1774 = powr(_1769, float3(0.454545438289642333984375));
        }
        else
        {
            _1774 = _1769;
        }
        _1780 = float4(_1774, _1693.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1780;
    return out;
}

