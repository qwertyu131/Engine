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
};

constant float4 _170 = {};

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
    float2 _190 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
    float4 _205 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _190) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _190) + Material.uvTransform[1u].z));
    float4 _207 = (Material.baseColorFactor * _205) * in.in_var_COLOR0;
    float4 _214;
    if (Material.materialFlags.x == 0u)
    {
        float4 _213 = _207;
        _213.w = 1.0;
        _214 = _213;
    }
    else
    {
        _214 = _207;
    }
    float3 _218 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
    float3 _219 = fast::normalize(_218);
    float3 _220 = fast::normalize(in.in_var_TANGENT);
    float3 _221 = fast::normalize(in.in_var_BINORMAL);
    float3 _222 = fast::normalize(in.in_var_NORMAL);
    float3 _223 = dfdx(in.in_var_WORLD_POSITION);
    float3 _224 = dfdy(in.in_var_WORLD_POSITION);
    float3 _225 = cross(_223, _224);
    float3 _243;
    if ((in.in_var_DRAWFLAGS & 4u) != 0u)
    {
        float3 _242;
        if (dot(_225, _225) > 1.0000000031710768509710513471353e-30)
        {
            float3 _234 = fast::normalize(_225);
            float3 _241;
            if (dot(_234, _218) < 0.0)
            {
                _241 = -_234;
            }
            else
            {
                _241 = _234;
            }
            _242 = _241;
        }
        else
        {
            _242 = _222;
        }
        _243 = _242;
    }
    else
    {
        _243 = _222;
    }
    float3 _250;
    float3 _251;
    float3 _252;
    if (!gl_FrontFacing)
    {
        _250 = -_221;
        _251 = -_220;
        _252 = -_243;
    }
    else
    {
        _250 = _221;
        _251 = _220;
        _252 = _243;
    }
    float2 _259 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
    float4 _274 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _259) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _259) + Material.uvTransform[5u].z));
    bool _283;
    if (Material.materialFlags.z != 0u)
    {
        _283 = (in.in_var_DRAWFLAGS & 2u) == 0u;
    }
    else
    {
        _283 = false;
    }
    float3 _302;
    if (_283)
    {
        float3 _292 = fast::normalize(((_274.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
        _302 = fast::normalize(((_251 * _292.x) + (_250 * _292.y)) + (_252 * _292.z));
    }
    else
    {
        _302 = _252;
    }
    float2 _309 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
    float4 _324 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _309) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _309) + Material.uvTransform[3u].z));
    float _334 = fast::clamp(Material.pbrParams.y * _324.y, 0.0, 1.0);
    float3x3 _345 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
    float3 _369 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_219, _302)) * _345), level(_334 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
    float _371 = fast::clamp(dot(_302, _219), 0.0, 1.0);
    float2 _373 = fast::clamp(float2(_371, _334), float2(0.0), float2(1.0));
    float4 _377 = brdfLutTexture.sample(brdfLutSampler, _373);
    float3 _379 = float3(1.0 - _334);
    float _383 = powr(1.0 - _371, 5.0);
    float _386 = _377.x;
    float _388 = _377.y;
    float3 _391 = (((_214.xyz + ((precise::max(_379, _214.xyz) - _214.xyz) * _383)) * _386) + float3(_388)) * 1.0;
    float _393 = 1.0 - (_386 + _388);
    float3 _394 = float3(1.0) - _214.xyz;
    float3 _397 = (_214.xyz + (_394 * float3(0.0476190485060214996337890625))) * 1.0;
    float4 _408 = brdfLutTexture.sample(brdfLutSampler, _373);
    float _413 = _408.x;
    float _415 = _408.y;
    float3 _418 = (((float3(0.039999999105930328369140625) + ((precise::max(_379, float3(0.039999999105930328369140625)) - float3(0.039999999105930328369140625)) * _383)) * _413) + float3(_415)) * 1.0;
    float _420 = 1.0 - (_413 + _415);
    float3 _428 = float3(fast::clamp(Material.pbrParams.x * _324.z, 0.0, 1.0));
    float2 _436 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
    float4 _451 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _436) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _436) + Material.uvTransform[7u].z));
    float3 _458 = mix(mix((irradianceEnvTexture.sample(envSampler, (_302 * _345)).xyz * Frame.iblParams.y) * _214.xyz, _369, _418 + (((_418 * _420) * float3(0.085714280605316162109375)) / (float3(1.0) - (float3(0.085714280605316162109375) * _420)))), (_391 + (((_391 * _393) * _397) / (float3(1.0) - (_397 * _393)))) * _369, _428) * (1.0 + (Material.pbrParams.w * (_451.x - 1.0)));
    float _459 = _334 * _334;
    float3 _857;
    if (Lights.lightInfo.x != 0u)
    {
        uint _465 = min(Lights.lightInfo.x, 64u);
        float3 _467;
        _467 = float3(0.0);
        float3 _468;
        for (uint _470 = 0u; _470 < _465; _467 = _468, _470++)
        {
            uint _475 = 4u * _470;
            uint _478 = _475 + 2u;
            uint _481 = _475 + 3u;
            float3 _493;
            if (uint(Lights.lights[_481].y) != 0u)
            {
                _493 = Lights.lights[_478].xyz - in.in_var_WORLD_POSITION;
            }
            else
            {
                _493 = -Lights.lights[_475].xyz;
            }
            float3 _494 = fast::normalize(_493);
            float3 _496 = fast::normalize(_494 + _219);
            float _498 = fast::clamp(dot(_302, _494), 0.0, 1.0);
            float _500 = fast::clamp(dot(_302, _496), 0.0, 1.0);
            float _506 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_219, _496), 0.0, 1.0)), 0.0, 1.0), 5.0);
            uint _511 = _475 + 1u;
            uint _517 = uint(Lights.lights[_481].y);
            float _538;
            if (_517 != 0u)
            {
                float _522 = length(_493);
                float _537;
                do
                {
                    if (Lights.lights[_475].w <= 0.0)
                    {
                        _537 = 1.0 / powr(_522, 2.0);
                        break;
                    }
                    _537 = precise::max(precise::min(1.0 - powr(_522 / Lights.lights[_475].w, 4.0), 1.0), 0.0) / powr(_522, 2.0);
                    break;
                } while(false);
                _538 = _537;
            }
            else
            {
                _538 = 1.0;
            }
            float _562;
            if (_517 == 2u)
            {
                float _561;
                do
                {
                    float _550 = dot(fast::normalize(Lights.lights[_475].xyz), fast::normalize(-_493));
                    if (_550 > Lights.lights[_481].x)
                    {
                        if (_550 < Lights.lights[_478].w)
                        {
                            float _559 = (_550 - Lights.lights[_481].x) / (Lights.lights[_478].w - Lights.lights[_481].x);
                            _561 = _559 * _559;
                            break;
                        }
                        _561 = 1.0;
                        break;
                    }
                    _561 = 0.0;
                    break;
                } while(false);
                _562 = _561;
            }
            else
            {
                _562 = 1.0;
            }
            float3 _568 = (Lights.lights[_511].xyz * ((_538 * _562) * Lights.lights[_511].w)) * _498;
            float3 _606;
            if (Lights.lightInfo.y != 0u)
            {
                float _578;
                float _595;
                do
                {
                    _578 = _459 * _459;
                    float _580 = 1.0 - _578;
                    float _590 = (_498 * sqrt(((_371 * _371) * _580) + _578)) + (_371 * sqrt(((_498 * _498) * _580) + _578));
                    if (_590 > 0.0)
                    {
                        _595 = 0.5 / _590;
                        break;
                    }
                    _595 = 0.0;
                    break;
                } while(false);
                float _599 = ((_500 * _500) * (_578 - 1.0)) + 1.0;
                _606 = _568 * float3(_595 * (_578 / ((3.1415927410125732421875 * _599) * _599)));
            }
            else
            {
                _606 = float3(0.0);
            }
            uint _613 = uint(precise::max(Lights.lights[_481].z, 0.0));
            uint _616 = uint(precise::max(Lights.lights[_481].w, 1.0));
            bool _617 = Lights.lights[_481].z >= 0.0;
            uint _684;
            bool _685;
            if (_517 == 0u)
            {
                float _626 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                uint _628;
                bool _631;
                _628 = _613;
                _631 = false;
                bool _632;
                uint _629;
                for (uint _633 = 0u; _633 < _616; _628 = _629, _631 = _632, _633++)
                {
                    bool _638 = !_631;
                    bool _645;
                    if (_638)
                    {
                        _645 = _626 <= Shadows.shadowRects[_613 + _633].w;
                    }
                    else
                    {
                        _645 = false;
                    }
                    if (_645)
                    {
                        _629 = _613 + _633;
                    }
                    else
                    {
                        _629 = _628;
                    }
                    _632 = _638 ? _645 : true;
                }
                _684 = _628;
                _685 = _617 ? _631 : false;
            }
            else
            {
                uint _683;
                if (_517 == 1u)
                {
                    float3 _654 = in.in_var_WORLD_POSITION - Lights.lights[_478].xyz;
                    float3 _655 = abs(_654);
                    float _665 = _655.x;
                    float _666 = _655.y;
                    bool _672;
                    if (_665 >= _666)
                    {
                        _672 = _665 >= _655.z;
                    }
                    else
                    {
                        _672 = false;
                    }
                    uint _679;
                    if (_672)
                    {
                        _679 = (_654.x >= 0.0) ? 0u : 1u;
                    }
                    else
                    {
                        _679 = (_666 >= _655.z) ? ((_654.y >= 0.0) ? 2u : 3u) : ((_654.z >= 0.0) ? 4u : 5u);
                    }
                    _683 = _613 + min(_679, (_616 - 1u));
                }
                else
                {
                    _683 = _613;
                }
                _684 = _683;
                _685 = _617;
            }
            float _854;
            if (_685)
            {
                bool _693 = Shadows.shadowParams[_684].y > 0.5;
                float _703;
                if (_693)
                {
                    _703 = Shadows.shadowParams[_684].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_478].xyz), 9.9999997473787516355514526367188e-05);
                }
                else
                {
                    _703 = Shadows.shadowParams[_684].x;
                }
                float4 _715 = Shadows.shadowMatrices[_684] * float4(in.in_var_WORLD_POSITION + (_252 * (Lights.shadowInfo.x * _703)), 1.0);
                float _717 = _715.w;
                float3 _721 = _715.xyz / float3(precise::max(abs(_717), 9.9999996826552253889678874634872e-21));
                bool _727;
                if (_717 > 0.0)
                {
                    _727 = _721.z >= 0.0;
                }
                else
                {
                    _727 = false;
                }
                bool _732;
                if (_727)
                {
                    _732 = _721.z <= 1.0;
                }
                else
                {
                    _732 = false;
                }
                bool _738;
                if (_732)
                {
                    _738 = abs(_721.x) <= 1.0;
                }
                else
                {
                    _738 = false;
                }
                bool _744;
                if (_738)
                {
                    _744 = abs(_721.y) <= 1.0;
                }
                else
                {
                    _744 = false;
                }
                float _746 = fast::clamp(_721.z, 0.0, 1.0);
                float _764;
                do
                {
                    if (_693)
                    {
                        float _753 = Shadows.shadowParams[_684].z - Shadows.shadowParams[_684].w;
                        _764 = ((Shadows.shadowParams[_684].z * Shadows.shadowParams[_684].w) / _753) / (_746 + (Shadows.shadowParams[_684].w / _753));
                        break;
                    }
                    _764 = Shadows.shadowParams[_684].z + (_746 * (Shadows.shadowParams[_684].w - Shadows.shadowParams[_684].z));
                    break;
                } while(false);
                float _768 = _764 - (Lights.shadowInfo.y * _703);
                int2 _782 = int2(Shadows.shadowRects[_684].xy);
                int2 _786 = (_782 + int2(Shadows.shadowRects[_684].zz)) - int2(1);
                int2 _789 = clamp(int2(floor(Shadows.shadowRects[_684].xy + (float2(fast::clamp((_721.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_721.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_684].z))), _782, _786);
                int _793 = int(Lights.lightInfo.z != 0u);
                int _794 = -_793;
                float _796;
                float _799;
                _796 = 0.0;
                _799 = 0.0;
                float _797;
                float _800;
                for (int _801 = _794; _801 <= _793; _796 = _797, _799 = _800, _801++)
                {
                    _797 = _796;
                    _800 = _799;
                    float _807;
                    float _809;
                    for (int _810 = _794; _810 <= _793; _797 = _807, _800 = _809, _810++)
                    {
                        float4 _827 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_789 + int2(_810, _801), _782, _786)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                        float _828 = _827.x;
                        float _846;
                        do
                        {
                            if (_693)
                            {
                                float _835 = Shadows.shadowParams[_684].z - Shadows.shadowParams[_684].w;
                                _846 = ((Shadows.shadowParams[_684].z * Shadows.shadowParams[_684].w) / _835) / (_828 + (Shadows.shadowParams[_684].w / _835));
                                break;
                            }
                            _846 = Shadows.shadowParams[_684].z + (_828 * (Shadows.shadowParams[_684].w - Shadows.shadowParams[_684].z));
                            break;
                        } while(false);
                        _809 = _800 + float(_846 >= _768);
                        _807 = _797 + 1.0;
                    }
                }
                float _853;
                if (_744)
                {
                    _853 = _799 / _796;
                }
                else
                {
                    _853 = 1.0;
                }
                _854 = _853;
            }
            else
            {
                _854 = 1.0;
            }
            _468 = _467 + (mix(mix(_568 * (_214.xyz * float3(0.3183098733425140380859375)), _606, float3(0.039999999105930328369140625) + (float3(0.959999978542327880859375) * _506)), (_214.xyz + (_394 * _506)) * _606, _428) * _854);
        }
        _857 = _458 + _467;
    }
    else
    {
        _857 = _458;
    }
    float2 _864 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
    float4 _879 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _864) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _864) + Material.uvTransform[9u].z));
    float3 _884 = Material.emissiveFactor.xyz * _879.xyz;
    float3 _891;
    if ((in.in_var_DRAWFLAGS & 1u) != 0u)
    {
        _891 = _884 + _214.xyz;
    }
    else
    {
        _891 = _884 + _857;
    }
    float4 _902;
    if (Material.materialFlags.x == 1u)
    {
        if (_214.w < Material.alphaParams.x)
        {
            discard_fragment();
        }
        float4 _901;
        _901.w = 1.0;
        _902 = _901;
    }
    else
    {
        _902 = _214;
    }
    float3 _909 = _891 * Frame.iblParams.x;
    float3 _968;
    if (Frame.frameFlags.y == 0u)
    {
        float3 _952;
        do
        {
            float _920 = precise::min(_909.x, precise::min(_909.y, _909.z));
            float _928;
            if (_920 < 0.07999999821186065673828125)
            {
                _928 = _920 - ((6.25 * _920) * _920);
            }
            else
            {
                _928 = 0.039999999105930328369140625;
            }
            float3 _930 = _909 - float3(_928);
            float _935 = precise::max(_930.x, precise::max(_930.y, _930.z));
            if (_935 < 0.7599999904632568359375)
            {
                _952 = _930;
                break;
            }
            float _941 = 1.0 - (0.0576000027358531951904296875 / (_935 + (-0.519999980926513671875)));
            _952 = mix(_930 * (_941 / _935), float3(1.0) * _941, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_935 - _941)) + 1.0))));
            break;
        } while(false);
        _968 = _952;
    }
    else
    {
        float3 _967;
        if (Frame.frameFlags.y == 1u)
        {
            float3 _956 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _909;
            _967 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_956 * (_956 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_956 * ((_956 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
        }
        else
        {
            _967 = _909;
        }
        _968 = _967;
    }
    float3 _973;
    if (Frame.frameFlags.x != 0u)
    {
        _973 = powr(_968, float3(0.454545438289642333984375));
    }
    else
    {
        _973 = _968;
    }
    out.out_var_SV_Target0 = float4(_973, _902.w);
    return out;
}

