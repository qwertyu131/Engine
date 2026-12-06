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

constant float4 _209 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], constant type_MaterialExt& MaterialExt [[buffer(4)]], constant type_Object& Object [[buffer(5)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texture2d<float> shadowAtlas [[texture(3)]], texture2d<float> transmissionFramebufferTexture [[texture(4)]], texture2d<float> baseColorTexture [[texture(5)]], texture2d<float> metallicRoughnessTexture [[texture(6)]], texture2d<float> normalTexture [[texture(7)]], texture2d<float> occlusionTexture [[texture(8)]], texture2d<float> emissiveTexture [[texture(9)]], texture2d<float> transmissionTexture [[texture(10)]], texture2d<float> thicknessTexture [[texture(11)]], texture2d<float> diffuseTransmissionTexture [[texture(12)]], texture2d<float> diffuseTransmissionColorTexture [[texture(13)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler transmissionSampler [[sampler(9)]], sampler diffuseTransmissionSampler [[sampler(10)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _1953;
    do
    {
        float2 _231 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _246 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _231) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _231) + Material.uvTransform[1u].z));
        float4 _248 = (Material.baseColorFactor * _246) * in.in_var_COLOR0;
        float4 _255;
        if (Material.materialFlags.x == 0u)
        {
            float4 _254 = _248;
            _254.w = 1.0;
            _255 = _254;
        }
        else
        {
            _255 = _248;
        }
        float3 _259 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _260 = fast::normalize(_259);
        float3 _261 = fast::normalize(in.in_var_TANGENT);
        float3 _262 = fast::normalize(in.in_var_BINORMAL);
        float3 _263 = fast::normalize(in.in_var_NORMAL);
        float3 _264 = dfdx(in.in_var_WORLD_POSITION);
        float3 _265 = dfdy(in.in_var_WORLD_POSITION);
        float3 _266 = cross(_264, _265);
        float3 _284;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _283;
            if (dot(_266, _266) > 1.0000000031710768509710513471353e-30)
            {
                float3 _275 = fast::normalize(_266);
                float3 _282;
                if (dot(_275, _259) < 0.0)
                {
                    _282 = -_275;
                }
                else
                {
                    _282 = _275;
                }
                _283 = _282;
            }
            else
            {
                _283 = _263;
            }
            _284 = _283;
        }
        else
        {
            _284 = _263;
        }
        float3 _291;
        float3 _292;
        float3 _293;
        if (!gl_FrontFacing)
        {
            _291 = -_262;
            _292 = -_261;
            _293 = -_284;
        }
        else
        {
            _291 = _262;
            _292 = _261;
            _293 = _284;
        }
        float2 _300 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _315 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _300) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _300) + Material.uvTransform[5u].z));
        bool _324;
        if (Material.materialFlags.z != 0u)
        {
            _324 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _324 = false;
        }
        float3 _343;
        if (_324)
        {
            float3 _333 = fast::normalize(((_315.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _343 = fast::normalize(((_292 * _333.x) + (_291 * _333.y)) + (_293 * _333.z));
        }
        else
        {
            _343 = _293;
        }
        float2 _350 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _365 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _350) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _350) + Material.uvTransform[3u].z));
        float2 _382 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].z == 1u));
        float4 _397 = transmissionTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[20u].xy, _382) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _382) + MaterialExt.uvTransformExt[21u].z));
        float2 _404 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].w == 1u));
        float4 _419 = thicknessTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[22u].xy, _404) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _404) + MaterialExt.uvTransformExt[23u].z));
        float2 _426 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].x == 1u));
        float4 _441 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, float2(dot(MaterialExt.uvTransformExt[24u].xy, _426) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _426) + MaterialExt.uvTransformExt[25u].z));
        float2 _448 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].y == 1u));
        float4 _463 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, float2(dot(MaterialExt.uvTransformExt[26u].xy, _448) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _448) + MaterialExt.uvTransformExt[27u].z));
        float2 _470 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _485 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _470) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _470) + Material.uvTransform[7u].z));
        float _502;
        float3 _503;
        if (Material.materialFlags2.x != 0u)
        {
            _502 = Material.extParams0.y;
            _503 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _502 = 1.5;
            _503 = float3(0.039999999105930328369140625);
        }
        bool _505 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _527;
        float _528;
        if (_505)
        {
            float _518;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _518 = MaterialExt.transmission.x * _397.x;
            }
            else
            {
                _518 = MaterialExt.transmission.x;
            }
            float _526;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _526 = MaterialExt.transmission.y;
            }
            else
            {
                _526 = 0.0;
            }
            _527 = _518;
            _528 = _526;
        }
        else
        {
            _527 = 0.0;
            _528 = 0.0;
        }
        bool _530 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _549;
        float3 _550;
        float _551;
        if (_530)
        {
            float _548;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _548 = MaterialExt.transmission.z * _419.y;
            }
            else
            {
                _548 = MaterialExt.transmission.z;
            }
            _549 = _548;
            _550 = MaterialExt.attenuation.xyz;
            _551 = MaterialExt.transmission.w;
        }
        else
        {
            _549 = 0.0;
            _550 = float3(0.0);
            _551 = 0.0;
        }
        bool _553 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _608;
        float _609;
        float3 _610;
        if (_553)
        {
            float _569;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _569 = MaterialExt.diffuseTransmission.w * _441.w;
            }
            else
            {
                _569 = MaterialExt.diffuseTransmission.w;
            }
            float3 _576;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _576 = MaterialExt.diffuseTransmission.xyz * _463.xyz;
            }
            else
            {
                _576 = MaterialExt.diffuseTransmission.xyz;
            }
            float _607;
            if (_530)
            {
                _607 = (_549 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _607 = 1.0;
            }
            _608 = _569;
            _609 = _607;
            _610 = _576;
        }
        else
        {
            _608 = 0.0;
            _609 = 1.0;
            _610 = float3(0.0);
        }
        float _611 = fast::clamp(fast::clamp(Material.pbrParams.y * _365.y, 0.0, 1.0), 0.0, 1.0);
        float _613 = _611 * _611;
        float3x3 _624 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _627 = irradianceEnvTexture.sample(envSampler, (_343 * _624));
        float3 _632 = (_627.xyz * Frame.iblParams.y) * _255.xyz;
        float3 _663;
        if (_553)
        {
            float4 _640 = irradianceEnvTexture.sample(envSampler, ((-_343) * _624));
            float3 _643 = (_640.xyz * Frame.iblParams.y) * _610;
            float3 _660;
            if (_530)
            {
                float3 _659;
                do
                {
                    if (_551 == 0.0)
                    {
                        _659 = _643;
                        break;
                    }
                    if (_609 == 0.0)
                    {
                        _659 = _643;
                        break;
                    }
                    _659 = powr(_550, float3(precise::min(_609 / _551, 3.0000000054977557577780399428115e+38))) * _643;
                    break;
                } while(false);
                _660 = _659;
            }
            else
            {
                _660 = _643;
            }
            _663 = mix(_632, _660, float3(_608));
        }
        else
        {
            _663 = _632;
        }
        float3 _1137;
        if (_505)
        {
            float3 _1103;
            float _1104;
            if (_528 != 0.0)
            {
                float _674 = ((_502 - 1.0) * 0.02500000037252902984619140625) * _528;
                float _675 = _502 - _674;
                float _676 = _502 + _674;
                float3 _677 = -_260;
                float3 _678 = fast::normalize(_343);
                float3 _680 = refract(_677, _678, 1.0 / _675);
                float3 _681 = -_678;
                float _682 = dot(_680, _680);
                bool _687;
                if (_682 > 0.0)
                {
                    _687 = _682 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _687 = false;
                }
                float3 _691;
                if (_687)
                {
                    _691 = fast::normalize(_680);
                }
                else
                {
                    _691 = _681;
                }
                float _734;
                float _735;
                bool _742;
                float3 _707 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _717 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_691 * _549) * _707), 1.0);
                float2 _721 = _717.xy / float2(_717.w);
                float2 _728 = float2((_721.x * 0.5) + 0.5, 0.5 - (_721.y * 0.5));
                float3 _795;
                do
                {
                    _734 = float(Frame.frameFlags.z & 65535u);
                    _735 = log2(_734);
                    float _740 = _735 * (_611 * fast::clamp((_675 * 2.0) - 2.0, 0.0, 1.0));
                    _742 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_742)
                    {
                        _795 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _728, level(_740)).xyz;
                        break;
                    }
                    float _751 = exp2(_740) - 1.0;
                    if (_751 < 0.5)
                    {
                        _795 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _728, level(0.0)).xyz;
                        break;
                    }
                    float _761 = (0.5 * _751) / _734;
                    float _764 = -_761;
                    _795 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_728 + float2(_764)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_728 + float2(_761, _764)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_728 + float2(_764, _761)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_728 + float2(_761)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _798 = refract(_677, _678, 1.0 / _502);
                float _799 = dot(_798, _798);
                bool _804;
                if (_799 > 0.0)
                {
                    _804 = _799 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _804 = false;
                }
                float3 _808;
                if (_804)
                {
                    _808 = fast::normalize(_798);
                }
                else
                {
                    _808 = _681;
                }
                float4 _816 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_808 * _549) * _707), 1.0);
                float2 _820 = _816.xy / float2(_816.w);
                float2 _827 = float2((_820.x * 0.5) + 0.5, 0.5 - (_820.y * 0.5));
                float3 _887;
                do
                {
                    float _834 = _735 * (_611 * fast::clamp((_502 * 2.0) - 2.0, 0.0, 1.0));
                    if (_742)
                    {
                        _887 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _827, level(_834)).xyz;
                        break;
                    }
                    float _843 = exp2(_834) - 1.0;
                    if (_843 < 0.5)
                    {
                        _887 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _827, level(0.0)).xyz;
                        break;
                    }
                    float _853 = (0.5 * _843) / _734;
                    float _856 = -_853;
                    _887 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_827 + float2(_856)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_827 + float2(_853, _856)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_827 + float2(_856, _853)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_827 + float2(_853)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _890 = refract(_677, _678, 1.0 / _676);
                float _891 = dot(_890, _890);
                bool _896;
                if (_891 > 0.0)
                {
                    _896 = _891 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _896 = false;
                }
                float3 _900;
                if (_896)
                {
                    _900 = fast::normalize(_890);
                }
                else
                {
                    _900 = _681;
                }
                float3 _902 = (_900 * _549) * _707;
                float4 _909 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _902, 1.0);
                float2 _913 = _909.xy / float2(_909.w);
                float2 _920 = float2((_913.x * 0.5) + 0.5, 0.5 - (_913.y * 0.5));
                float3 _980;
                do
                {
                    float _927 = _735 * (_611 * fast::clamp((_676 * 2.0) - 2.0, 0.0, 1.0));
                    if (_742)
                    {
                        _980 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _920, level(_927)).xyz;
                        break;
                    }
                    float _936 = exp2(_927) - 1.0;
                    if (_936 < 0.5)
                    {
                        _980 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _920, level(0.0)).xyz;
                        break;
                    }
                    float _946 = (0.5 * _936) / _734;
                    float _949 = -_946;
                    _980 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_920 + float2(_949)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_920 + float2(_946, _949)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_920 + float2(_949, _946)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_920 + float2(_946)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1103 = float3(_795.x, _887.y, _980.z);
                _1104 = length(_902);
            }
            else
            {
                float3 _984 = fast::normalize(_343);
                float3 _986 = refract(-_260, _984, 1.0 / _502);
                float _988 = dot(_986, _986);
                bool _993;
                if (_988 > 0.0)
                {
                    _993 = _988 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _993 = false;
                }
                float3 _997;
                if (_993)
                {
                    _997 = fast::normalize(_986);
                }
                else
                {
                    _997 = -_984;
                }
                float3 _1015 = (_997 * _549) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1024 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1015, 1.0);
                float2 _1028 = _1024.xy / float2(_1024.w);
                float2 _1035 = float2((_1028.x * 0.5) + 0.5, 0.5 - (_1028.y * 0.5));
                float3 _1102;
                do
                {
                    float _1041 = float(Frame.frameFlags.z & 65535u);
                    float _1047 = log2(_1041) * (_611 * fast::clamp((_502 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _1102 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1035, level(_1047)).xyz;
                        break;
                    }
                    float _1058 = exp2(_1047) - 1.0;
                    if (_1058 < 0.5)
                    {
                        _1102 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1035, level(0.0)).xyz;
                        break;
                    }
                    float _1068 = (0.5 * _1058) / _1041;
                    float _1071 = -_1068;
                    _1102 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1035 + float2(_1071)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1035 + float2(_1068, _1071)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1035 + float2(_1071, _1068)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1035 + float2(_1068)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1103 = _1102;
                _1104 = length(_1015);
            }
            float3 _1118;
            do
            {
                if (_551 == 0.0)
                {
                    _1118 = _1103;
                    break;
                }
                if (_1104 == 0.0)
                {
                    _1118 = _1103;
                    break;
                }
                _1118 = powr(_550, float3(precise::min(_1104 / _551, 3.0000000054977557577780399428115e+38))) * _1103;
                break;
            } while(false);
            float4 _1126 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(fast::clamp(dot(_343, _260), 0.0, 1.0), _611), float2(0.0), float2(1.0)), level(0.0));
            _1137 = mix(_663, ((float3(1.0) - ((_503 * _1126.x) + (float3(1.0) * _1126.y))) * _1118) * _255.xyz, float3(_527));
        }
        else
        {
            _1137 = _663;
        }
        float _1139 = fast::clamp(dot(_343, _260), 0.0, 1.0);
        float2 _1141 = fast::clamp(float2(_1139, _611), float2(0.0), float2(1.0));
        float4 _1145 = brdfLutTexture.sample(brdfLutSampler, _1141);
        float3 _1147 = float3(1.0 - _611);
        float _1151 = powr(1.0 - _1139, 5.0);
        float _1154 = _1145.x;
        float _1156 = _1145.y;
        float3 _1159 = (((_255.xyz + ((precise::max(_1147, _255.xyz) - _255.xyz) * _1151)) * _1154) + float3(_1156)) * 1.0;
        float _1161 = 1.0 - (_1154 + _1156);
        float3 _1162 = float3(1.0) - _255.xyz;
        float3 _1165 = (_255.xyz + (_1162 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _1175 = brdfLutTexture.sample(brdfLutSampler, _1141);
        float _1180 = _1175.x;
        float _1182 = _1175.y;
        float3 _1185 = (((_503 + ((precise::max(_1147, _503) - _503) * _1151)) * _1180) + float3(_1182)) * 1.0;
        float _1187 = 1.0 - (_1180 + _1182);
        float3 _1188 = float3(1.0) - _503;
        float3 _1191 = (_503 + (_1188 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1202 = -_260;
        float3 _1212 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(_1202, _343)) * _624), level(_611 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float3 _1215 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _365.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1223 = (mix(mix(_1137, _1212, _1185 + (((_1185 * _1187) * _1191) / (float3(1.0) - (_1191 * _1187)))), (_1159 + (((_1159 * _1161) * _1165) / (float3(1.0) - (_1165 * _1161)))) * _1212, _1215) * 1.0) * (1.0 + (Material.pbrParams.w * (_485.x - 1.0)));
        float3 _1818;
        if (Lights.lightInfo.x != 0u)
        {
            uint _1229 = min(Lights.lightInfo.x, 64u);
            float3 _1231;
            _1231 = float3(0.0);
            float3 _1232;
            for (uint _1234 = 0u; _1234 < _1229; _1231 = _1232, _1234++)
            {
                uint _1239 = 4u * _1234;
                uint _1242 = _1239 + 2u;
                uint _1245 = _1239 + 3u;
                float3 _1257;
                if (uint(Lights.lights[_1245].y) != 0u)
                {
                    _1257 = Lights.lights[_1242].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1257 = -Lights.lights[_1239].xyz;
                }
                float3 _1258 = fast::normalize(_1257);
                float _1260 = fast::clamp(dot(_343, _1258), 0.0, 1.0);
                uint _1261 = _1239 + 1u;
                uint _1267 = uint(Lights.lights[_1245].y);
                bool _1268 = _1267 != 0u;
                float _1288;
                if (_1268)
                {
                    float _1272 = length(_1257);
                    float _1287;
                    do
                    {
                        if (Lights.lights[_1239].w <= 0.0)
                        {
                            _1287 = 1.0 / powr(_1272, 2.0);
                            break;
                        }
                        _1287 = precise::max(precise::min(1.0 - powr(_1272 / Lights.lights[_1239].w, 4.0), 1.0), 0.0) / powr(_1272, 2.0);
                        break;
                    } while(false);
                    _1288 = _1287;
                }
                else
                {
                    _1288 = 1.0;
                }
                bool _1289 = _1267 == 2u;
                float _1312;
                if (_1289)
                {
                    float _1311;
                    do
                    {
                        float _1300 = dot(fast::normalize(Lights.lights[_1239].xyz), fast::normalize(-_1257));
                        if (_1300 > Lights.lights[_1245].x)
                        {
                            if (_1300 < Lights.lights[_1242].w)
                            {
                                float _1309 = (_1300 - Lights.lights[_1245].x) / (Lights.lights[_1242].w - Lights.lights[_1245].x);
                                _1311 = _1309 * _1309;
                                break;
                            }
                            _1311 = 1.0;
                            break;
                        }
                        _1311 = 0.0;
                        break;
                    } while(false);
                    _1312 = _1311;
                }
                else
                {
                    _1312 = 1.0;
                }
                float3 _1317 = Lights.lights[_1261].xyz * ((_1288 * _1312) * Lights.lights[_1261].w);
                float3 _1320 = (_1317 * _1260) * (_255.xyz * float3(0.3183098733425140380859375));
                float3 _1348;
                if (_553)
                {
                    float3 _1328 = (_1317 * fast::clamp(dot(-_343, _1258), 0.0, 1.0)) * (_610 * float3(0.3183098733425140380859375));
                    float3 _1345;
                    if (_530)
                    {
                        float3 _1344;
                        do
                        {
                            if (_551 == 0.0)
                            {
                                _1344 = _1328;
                                break;
                            }
                            if (_609 == 0.0)
                            {
                                _1344 = _1328;
                                break;
                            }
                            _1344 = powr(_550, float3(precise::min(_609 / _551, 3.0000000054977557577780399428115e+38))) * _1328;
                            break;
                        } while(false);
                        _1345 = _1344;
                    }
                    else
                    {
                        _1345 = _1328;
                    }
                    _1348 = mix(_1320, _1345, float3(_608));
                }
                else
                {
                    _1348 = _1320;
                }
                float3 _1512;
                float3 _1513;
                if (_505)
                {
                    float3 _1353 = fast::normalize(_343);
                    float3 _1355 = refract(_1202, _1353, 1.0 / _502);
                    float _1357 = dot(_1355, _1355);
                    bool _1362;
                    if (_1357 > 0.0)
                    {
                        _1362 = _1357 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _1362 = false;
                    }
                    float3 _1366;
                    if (_1362)
                    {
                        _1366 = fast::normalize(_1355);
                    }
                    else
                    {
                        _1366 = -_1353;
                    }
                    float3 _1384 = (_1366 * _549) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _1385 = _1257 - _1384;
                    float _1390 = _613 * fast::clamp((_502 * 2.0) - 2.0, 0.0, 1.0);
                    float3 _1391 = fast::normalize(_260);
                    float3 _1392 = fast::normalize(fast::normalize(_1385));
                    float3 _1398 = fast::normalize(_1392 + ((_1353 * 2.0) * dot(-_1392, _1353)));
                    float3 _1400 = fast::normalize(_1398 + _1391);
                    float _1402 = fast::clamp(dot(_1353, _1400), 0.0, 1.0);
                    float _1403 = _1390 * _1390;
                    float _1407 = ((_1402 * _1402) * (_1403 - 1.0)) + 1.0;
                    float _1419 = fast::clamp(dot(_1353, _1398), 0.0, 1.0);
                    float _1421 = fast::clamp(dot(_1353, _1391), 0.0, 1.0);
                    float _1440;
                    do
                    {
                        float _1425 = 1.0 - _1403;
                        float _1435 = (_1419 * sqrt(((_1421 * _1421) * _1425) + _1403)) + (_1421 * sqrt(((_1419 * _1419) * _1425) + _1403));
                        if (_1435 > 0.0)
                        {
                            _1440 = 0.5 / _1435;
                            break;
                        }
                        _1440 = 0.0;
                        break;
                    } while(false);
                    float3 _1445 = _1317 * ((((float3(1.0) - (_503 + (_1188 * powr(fast::clamp(1.0 - fast::clamp(dot(_1391, _1400), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _255.xyz) * (_1403 / ((3.1415927410125732421875 * _1407) * _1407))) * _1440);
                    float3 _1463;
                    if (_530)
                    {
                        float _1448 = length(_1384);
                        float3 _1462;
                        do
                        {
                            if (_551 == 0.0)
                            {
                                _1462 = _1445;
                                break;
                            }
                            if (_1448 == 0.0)
                            {
                                _1462 = _1445;
                                break;
                            }
                            _1462 = powr(_550, float3(precise::min(_1448 / _551, 3.0000000054977557577780399428115e+38))) * _1445;
                            break;
                        } while(false);
                        _1463 = _1462;
                    }
                    else
                    {
                        _1463 = _1445;
                    }
                    float _1485;
                    if (_1268)
                    {
                        float _1469 = length(_1385);
                        float _1484;
                        do
                        {
                            if (Lights.lights[_1239].w <= 0.0)
                            {
                                _1484 = 1.0 / powr(_1469, 2.0);
                                break;
                            }
                            _1484 = precise::max(precise::min(1.0 - powr(_1469 / Lights.lights[_1239].w, 4.0), 1.0), 0.0) / powr(_1469, 2.0);
                            break;
                        } while(false);
                        _1485 = _1484;
                    }
                    else
                    {
                        _1485 = 1.0;
                    }
                    float _1508;
                    if (_1289)
                    {
                        float _1507;
                        do
                        {
                            float _1496 = dot(fast::normalize(Lights.lights[_1239].xyz), fast::normalize(-_1385));
                            if (_1496 > Lights.lights[_1245].x)
                            {
                                if (_1496 < Lights.lights[_1242].w)
                                {
                                    float _1505 = (_1496 - Lights.lights[_1245].x) / (Lights.lights[_1242].w - Lights.lights[_1245].x);
                                    _1507 = _1505 * _1505;
                                    break;
                                }
                                _1507 = 1.0;
                                break;
                            }
                            _1507 = 0.0;
                            break;
                        } while(false);
                        _1508 = _1507;
                    }
                    else
                    {
                        _1508 = 1.0;
                    }
                    _1512 = mix(_1348, _1463, float3(_527));
                    _1513 = Lights.lights[_1261].xyz * ((_1485 * _1508) * Lights.lights[_1261].w);
                }
                else
                {
                    _1512 = _1348;
                    _1513 = _1317;
                }
                float3 _1515 = fast::normalize(_1258 + _260);
                float _1517 = fast::clamp(dot(_343, _1515), 0.0, 1.0);
                float3 _1520 = _503 * 1.0;
                float _1525 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_260, _1515), 0.0, 1.0)), 0.0, 1.0), 5.0);
                float3 _1566;
                if (Lights.lightInfo.y != 0u)
                {
                    float _1538;
                    float _1555;
                    do
                    {
                        _1538 = _613 * _613;
                        float _1540 = 1.0 - _1538;
                        float _1550 = (_1260 * sqrt(((_1139 * _1139) * _1540) + _1538)) + (_1139 * sqrt(((_1260 * _1260) * _1540) + _1538));
                        if (_1550 > 0.0)
                        {
                            _1555 = 0.5 / _1550;
                            break;
                        }
                        _1555 = 0.0;
                        break;
                    } while(false);
                    float _1559 = ((_1517 * _1517) * (_1538 - 1.0)) + 1.0;
                    _1566 = (_1513 * _1260) * float3(_1555 * (_1538 / ((3.1415927410125732421875 * _1559) * _1559)));
                }
                else
                {
                    _1566 = float3(0.0);
                }
                uint _1574 = uint(precise::max(Lights.lights[_1245].z, 0.0));
                uint _1577 = uint(precise::max(Lights.lights[_1245].w, 1.0));
                bool _1578 = Lights.lights[_1245].z >= 0.0;
                uint _1645;
                bool _1646;
                if (_1267 == 0u)
                {
                    float _1587 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _1589;
                    bool _1592;
                    _1589 = _1574;
                    _1592 = false;
                    bool _1593;
                    uint _1590;
                    for (uint _1594 = 0u; _1594 < _1577; _1589 = _1590, _1592 = _1593, _1594++)
                    {
                        bool _1599 = !_1592;
                        bool _1606;
                        if (_1599)
                        {
                            _1606 = _1587 <= Shadows.shadowRects[_1574 + _1594].w;
                        }
                        else
                        {
                            _1606 = false;
                        }
                        if (_1606)
                        {
                            _1590 = _1574 + _1594;
                        }
                        else
                        {
                            _1590 = _1589;
                        }
                        _1593 = _1599 ? _1606 : true;
                    }
                    _1645 = _1589;
                    _1646 = _1578 ? _1592 : false;
                }
                else
                {
                    uint _1644;
                    if (_1267 == 1u)
                    {
                        float3 _1615 = in.in_var_WORLD_POSITION - Lights.lights[_1242].xyz;
                        float3 _1616 = abs(_1615);
                        float _1626 = _1616.x;
                        float _1627 = _1616.y;
                        bool _1633;
                        if (_1626 >= _1627)
                        {
                            _1633 = _1626 >= _1616.z;
                        }
                        else
                        {
                            _1633 = false;
                        }
                        uint _1640;
                        if (_1633)
                        {
                            _1640 = (_1615.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _1640 = (_1627 >= _1616.z) ? ((_1615.y >= 0.0) ? 2u : 3u) : ((_1615.z >= 0.0) ? 4u : 5u);
                        }
                        _1644 = _1574 + min(_1640, (_1577 - 1u));
                    }
                    else
                    {
                        _1644 = _1574;
                    }
                    _1645 = _1644;
                    _1646 = _1578;
                }
                float _1815;
                if (_1646)
                {
                    bool _1654 = Shadows.shadowParams[_1645].y > 0.5;
                    float _1664;
                    if (_1654)
                    {
                        _1664 = Shadows.shadowParams[_1645].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1242].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _1664 = Shadows.shadowParams[_1645].x;
                    }
                    float4 _1676 = Shadows.shadowMatrices[_1645] * float4(in.in_var_WORLD_POSITION + (_293 * (Lights.shadowInfo.x * _1664)), 1.0);
                    float _1678 = _1676.w;
                    float3 _1682 = _1676.xyz / float3(precise::max(abs(_1678), 9.9999996826552253889678874634872e-21));
                    bool _1688;
                    if (_1678 > 0.0)
                    {
                        _1688 = _1682.z >= 0.0;
                    }
                    else
                    {
                        _1688 = false;
                    }
                    bool _1693;
                    if (_1688)
                    {
                        _1693 = _1682.z <= 1.0;
                    }
                    else
                    {
                        _1693 = false;
                    }
                    bool _1699;
                    if (_1693)
                    {
                        _1699 = abs(_1682.x) <= 1.0;
                    }
                    else
                    {
                        _1699 = false;
                    }
                    bool _1705;
                    if (_1699)
                    {
                        _1705 = abs(_1682.y) <= 1.0;
                    }
                    else
                    {
                        _1705 = false;
                    }
                    float _1707 = fast::clamp(_1682.z, 0.0, 1.0);
                    float _1725;
                    do
                    {
                        if (_1654)
                        {
                            float _1714 = Shadows.shadowParams[_1645].z - Shadows.shadowParams[_1645].w;
                            _1725 = ((Shadows.shadowParams[_1645].z * Shadows.shadowParams[_1645].w) / _1714) / (_1707 + (Shadows.shadowParams[_1645].w / _1714));
                            break;
                        }
                        _1725 = Shadows.shadowParams[_1645].z + (_1707 * (Shadows.shadowParams[_1645].w - Shadows.shadowParams[_1645].z));
                        break;
                    } while(false);
                    float _1729 = _1725 - (Lights.shadowInfo.y * _1664);
                    int2 _1743 = int2(Shadows.shadowRects[_1645].xy);
                    int2 _1747 = (_1743 + int2(Shadows.shadowRects[_1645].zz)) - int2(1);
                    int2 _1750 = clamp(int2(floor(Shadows.shadowRects[_1645].xy + (float2(fast::clamp((_1682.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1682.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1645].z))), _1743, _1747);
                    int _1754 = int(Lights.lightInfo.z != 0u);
                    int _1755 = -_1754;
                    float _1757;
                    float _1760;
                    _1757 = 0.0;
                    _1760 = 0.0;
                    float _1758;
                    float _1761;
                    for (int _1762 = _1755; _1762 <= _1754; _1757 = _1758, _1760 = _1761, _1762++)
                    {
                        _1758 = _1757;
                        _1761 = _1760;
                        float _1768;
                        float _1770;
                        for (int _1771 = _1755; _1771 <= _1754; _1758 = _1768, _1761 = _1770, _1771++)
                        {
                            float4 _1788 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1750 + int2(_1771, _1762), _1743, _1747)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _1789 = _1788.x;
                            float _1807;
                            do
                            {
                                if (_1654)
                                {
                                    float _1796 = Shadows.shadowParams[_1645].z - Shadows.shadowParams[_1645].w;
                                    _1807 = ((Shadows.shadowParams[_1645].z * Shadows.shadowParams[_1645].w) / _1796) / (_1789 + (Shadows.shadowParams[_1645].w / _1796));
                                    break;
                                }
                                _1807 = Shadows.shadowParams[_1645].z + (_1789 * (Shadows.shadowParams[_1645].w - Shadows.shadowParams[_1645].z));
                                break;
                            } while(false);
                            _1770 = _1761 + float(_1807 >= _1729);
                            _1768 = _1758 + 1.0;
                        }
                    }
                    float _1814;
                    if (_1705)
                    {
                        _1814 = _1760 / _1757;
                    }
                    else
                    {
                        _1814 = 1.0;
                    }
                    _1815 = _1814;
                }
                else
                {
                    _1815 = 1.0;
                }
                _1232 = _1231 + ((mix(mix(_1512, _1566, _1520 + ((float3(1.0) - _1520) * _1525)), (_255.xyz + (_1162 * _1525)) * _1566, _1215) * 1.0) * _1815);
            }
            _1818 = _1223 + _1231;
        }
        else
        {
            _1818 = _1223;
        }
        float2 _1825 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1840 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1825) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1825) + Material.uvTransform[9u].z));
        float3 _1848 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1840.xyz;
        float3 _1855;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1855 = _1848 + _255.xyz;
        }
        else
        {
            _1855 = _1848 + _1818;
        }
        float4 _1866;
        if (Material.materialFlags.x == 1u)
        {
            if (_255.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1865;
            _1865.w = 1.0;
            _1866 = _1865;
        }
        else
        {
            _1866 = _255;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1953 = float4(_1855, _1866.w);
            break;
        }
        float3 _1883 = _1855 * Frame.iblParams.x;
        float3 _1942;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1926;
            do
            {
                float _1894 = precise::min(_1883.x, precise::min(_1883.y, _1883.z));
                float _1902;
                if (_1894 < 0.07999999821186065673828125)
                {
                    _1902 = _1894 - ((6.25 * _1894) * _1894);
                }
                else
                {
                    _1902 = 0.039999999105930328369140625;
                }
                float3 _1904 = _1883 - float3(_1902);
                float _1909 = precise::max(_1904.x, precise::max(_1904.y, _1904.z));
                if (_1909 < 0.7599999904632568359375)
                {
                    _1926 = _1904;
                    break;
                }
                float _1915 = 1.0 - (0.0576000027358531951904296875 / (_1909 + (-0.519999980926513671875)));
                _1926 = mix(_1904 * (_1915 / _1909), float3(1.0) * _1915, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1909 - _1915)) + 1.0))));
                break;
            } while(false);
            _1942 = _1926;
        }
        else
        {
            float3 _1941;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1930 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1883;
                _1941 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1930 * (_1930 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1930 * ((_1930 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1941 = _1883;
            }
            _1942 = _1941;
        }
        float3 _1947;
        if (Frame.frameFlags.x != 0u)
        {
            _1947 = powr(_1942, float3(0.454545438289642333984375));
        }
        else
        {
            _1947 = _1942;
        }
        _1953 = float4(_1947, _1866.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1953;
    return out;
}

