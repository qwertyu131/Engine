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

constant float4 _210 = {};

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
    float4 _1954;
    do
    {
        float2 _232 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _247 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _232) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _232) + Material.uvTransform[1u].z));
        float4 _249 = (Material.baseColorFactor * _247) * in.in_var_COLOR0;
        float4 _256;
        if (Material.materialFlags.x == 0u)
        {
            float4 _255 = _249;
            _255.w = 1.0;
            _256 = _255;
        }
        else
        {
            _256 = _249;
        }
        float3 _260 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _261 = fast::normalize(_260);
        float3 _262 = fast::normalize(in.in_var_TANGENT);
        float3 _263 = fast::normalize(in.in_var_BINORMAL);
        float3 _264 = fast::normalize(in.in_var_NORMAL);
        float3 _265 = dfdx(in.in_var_WORLD_POSITION);
        float3 _266 = dfdy(in.in_var_WORLD_POSITION);
        float3 _267 = cross(_265, _266);
        float3 _285;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _284;
            if (dot(_267, _267) > 1.0000000031710768509710513471353e-30)
            {
                float3 _276 = fast::normalize(_267);
                float3 _283;
                if (dot(_276, _260) < 0.0)
                {
                    _283 = -_276;
                }
                else
                {
                    _283 = _276;
                }
                _284 = _283;
            }
            else
            {
                _284 = _264;
            }
            _285 = _284;
        }
        else
        {
            _285 = _264;
        }
        float3 _292;
        float3 _293;
        float3 _294;
        if (!gl_FrontFacing)
        {
            _292 = -_263;
            _293 = -_262;
            _294 = -_285;
        }
        else
        {
            _292 = _263;
            _293 = _262;
            _294 = _285;
        }
        float2 _301 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _316 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _301) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _301) + Material.uvTransform[5u].z));
        bool _325;
        if (Material.materialFlags.z != 0u)
        {
            _325 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _325 = false;
        }
        float3 _344;
        if (_325)
        {
            float3 _334 = fast::normalize(((_316.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _344 = fast::normalize(((_293 * _334.x) + (_292 * _334.y)) + (_294 * _334.z));
        }
        else
        {
            _344 = _294;
        }
        float2 _351 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _366 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _351) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _351) + Material.uvTransform[3u].z));
        float2 _383 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].z == 1u));
        float4 _398 = transmissionTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[20u].xy, _383) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _383) + MaterialExt.uvTransformExt[21u].z));
        float2 _405 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].w == 1u));
        float4 _420 = thicknessTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[22u].xy, _405) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _405) + MaterialExt.uvTransformExt[23u].z));
        float2 _427 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].x == 1u));
        float4 _442 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, float2(dot(MaterialExt.uvTransformExt[24u].xy, _427) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _427) + MaterialExt.uvTransformExt[25u].z));
        float2 _449 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].y == 1u));
        float4 _464 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, float2(dot(MaterialExt.uvTransformExt[26u].xy, _449) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _449) + MaterialExt.uvTransformExt[27u].z));
        float2 _471 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _486 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _471) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _471) + Material.uvTransform[7u].z));
        float _503;
        float3 _504;
        if (Material.materialFlags2.x != 0u)
        {
            _503 = Material.extParams0.y;
            _504 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _503 = 1.5;
            _504 = float3(0.039999999105930328369140625);
        }
        bool _506 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _528;
        float _529;
        if (_506)
        {
            float _519;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _519 = MaterialExt.transmission.x * _398.x;
            }
            else
            {
                _519 = MaterialExt.transmission.x;
            }
            float _527;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _527 = MaterialExt.transmission.y;
            }
            else
            {
                _527 = 0.0;
            }
            _528 = _519;
            _529 = _527;
        }
        else
        {
            _528 = 0.0;
            _529 = 0.0;
        }
        bool _531 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _550;
        float3 _551;
        float _552;
        if (_531)
        {
            float _549;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _549 = MaterialExt.transmission.z * _420.y;
            }
            else
            {
                _549 = MaterialExt.transmission.z;
            }
            _550 = _549;
            _551 = MaterialExt.attenuation.xyz;
            _552 = MaterialExt.transmission.w;
        }
        else
        {
            _550 = 0.0;
            _551 = float3(0.0);
            _552 = 0.0;
        }
        bool _554 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _609;
        float _610;
        float3 _611;
        if (_554)
        {
            float _570;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _570 = MaterialExt.diffuseTransmission.w * _442.w;
            }
            else
            {
                _570 = MaterialExt.diffuseTransmission.w;
            }
            float3 _577;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _577 = MaterialExt.diffuseTransmission.xyz * _464.xyz;
            }
            else
            {
                _577 = MaterialExt.diffuseTransmission.xyz;
            }
            float _608;
            if (_531)
            {
                _608 = (_550 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _608 = 1.0;
            }
            _609 = _570;
            _610 = _608;
            _611 = _577;
        }
        else
        {
            _609 = 0.0;
            _610 = 1.0;
            _611 = float3(0.0);
        }
        float _612 = fast::clamp(fast::clamp(Material.pbrParams.y * _366.y, 0.0, 1.0), 0.0, 1.0);
        float _614 = _612 * _612;
        float3x3 _625 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _628 = irradianceEnvTexture.sample(envSampler, (_344 * _625));
        float3 _633 = (_628.xyz * Frame.iblParams.y) * _256.xyz;
        float3 _664;
        if (_554)
        {
            float4 _641 = irradianceEnvTexture.sample(envSampler, ((-_344) * _625));
            float3 _644 = (_641.xyz * Frame.iblParams.y) * _611;
            float3 _661;
            if (_531)
            {
                float3 _660;
                do
                {
                    if (_552 == 0.0)
                    {
                        _660 = _644;
                        break;
                    }
                    if (_610 == 0.0)
                    {
                        _660 = _644;
                        break;
                    }
                    _660 = powr(_551, float3(precise::min(_610 / _552, 3.0000000054977557577780399428115e+38))) * _644;
                    break;
                } while(false);
                _661 = _660;
            }
            else
            {
                _661 = _644;
            }
            _664 = mix(_633, _661, float3(_609));
        }
        else
        {
            _664 = _633;
        }
        float3 _1138;
        if (_506)
        {
            float3 _1104;
            float _1105;
            if (_529 != 0.0)
            {
                float _675 = ((_503 - 1.0) * 0.02500000037252902984619140625) * _529;
                float _676 = _503 - _675;
                float _677 = _503 + _675;
                float3 _678 = -_261;
                float3 _679 = fast::normalize(_344);
                float3 _681 = refract(_678, _679, 1.0 / _676);
                float3 _682 = -_679;
                float _683 = dot(_681, _681);
                bool _688;
                if (_683 > 0.0)
                {
                    _688 = _683 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _688 = false;
                }
                float3 _692;
                if (_688)
                {
                    _692 = fast::normalize(_681);
                }
                else
                {
                    _692 = _682;
                }
                float _735;
                float _736;
                bool _743;
                float3 _708 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _718 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_692 * _550) * _708), 1.0);
                float2 _722 = _718.xy / float2(_718.w);
                float2 _729 = float2((_722.x * 0.5) + 0.5, 0.5 - (_722.y * 0.5));
                float3 _796;
                do
                {
                    _735 = float(Frame.frameFlags.z & 65535u);
                    _736 = log2(_735);
                    float _741 = _736 * (_612 * fast::clamp((_676 * 2.0) - 2.0, 0.0, 1.0));
                    _743 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_743)
                    {
                        _796 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _729, level(_741)).xyz;
                        break;
                    }
                    float _752 = exp2(_741) - 1.0;
                    if (_752 < 0.5)
                    {
                        _796 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _729, level(0.0)).xyz;
                        break;
                    }
                    float _762 = (0.5 * _752) / _735;
                    float _765 = -_762;
                    _796 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_729 + float2(_765)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_729 + float2(_762, _765)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_729 + float2(_765, _762)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_729 + float2(_762)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _799 = refract(_678, _679, 1.0 / _503);
                float _800 = dot(_799, _799);
                bool _805;
                if (_800 > 0.0)
                {
                    _805 = _800 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _805 = false;
                }
                float3 _809;
                if (_805)
                {
                    _809 = fast::normalize(_799);
                }
                else
                {
                    _809 = _682;
                }
                float4 _817 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_809 * _550) * _708), 1.0);
                float2 _821 = _817.xy / float2(_817.w);
                float2 _828 = float2((_821.x * 0.5) + 0.5, 0.5 - (_821.y * 0.5));
                float3 _888;
                do
                {
                    float _835 = _736 * (_612 * fast::clamp((_503 * 2.0) - 2.0, 0.0, 1.0));
                    if (_743)
                    {
                        _888 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _828, level(_835)).xyz;
                        break;
                    }
                    float _844 = exp2(_835) - 1.0;
                    if (_844 < 0.5)
                    {
                        _888 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _828, level(0.0)).xyz;
                        break;
                    }
                    float _854 = (0.5 * _844) / _735;
                    float _857 = -_854;
                    _888 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_828 + float2(_857)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_828 + float2(_854, _857)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_828 + float2(_857, _854)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_828 + float2(_854)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _891 = refract(_678, _679, 1.0 / _677);
                float _892 = dot(_891, _891);
                bool _897;
                if (_892 > 0.0)
                {
                    _897 = _892 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _897 = false;
                }
                float3 _901;
                if (_897)
                {
                    _901 = fast::normalize(_891);
                }
                else
                {
                    _901 = _682;
                }
                float3 _903 = (_901 * _550) * _708;
                float4 _910 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _903, 1.0);
                float2 _914 = _910.xy / float2(_910.w);
                float2 _921 = float2((_914.x * 0.5) + 0.5, 0.5 - (_914.y * 0.5));
                float3 _981;
                do
                {
                    float _928 = _736 * (_612 * fast::clamp((_677 * 2.0) - 2.0, 0.0, 1.0));
                    if (_743)
                    {
                        _981 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _921, level(_928)).xyz;
                        break;
                    }
                    float _937 = exp2(_928) - 1.0;
                    if (_937 < 0.5)
                    {
                        _981 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _921, level(0.0)).xyz;
                        break;
                    }
                    float _947 = (0.5 * _937) / _735;
                    float _950 = -_947;
                    _981 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_921 + float2(_950)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_921 + float2(_947, _950)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_921 + float2(_950, _947)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_921 + float2(_947)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1104 = float3(_796.x, _888.y, _981.z);
                _1105 = length(_903);
            }
            else
            {
                float3 _985 = fast::normalize(_344);
                float3 _987 = refract(-_261, _985, 1.0 / _503);
                float _989 = dot(_987, _987);
                bool _994;
                if (_989 > 0.0)
                {
                    _994 = _989 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _994 = false;
                }
                float3 _998;
                if (_994)
                {
                    _998 = fast::normalize(_987);
                }
                else
                {
                    _998 = -_985;
                }
                float3 _1016 = (_998 * _550) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1025 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1016, 1.0);
                float2 _1029 = _1025.xy / float2(_1025.w);
                float2 _1036 = float2((_1029.x * 0.5) + 0.5, 0.5 - (_1029.y * 0.5));
                float3 _1103;
                do
                {
                    float _1042 = float(Frame.frameFlags.z & 65535u);
                    float _1048 = log2(_1042) * (_612 * fast::clamp((_503 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _1103 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1036, level(_1048)).xyz;
                        break;
                    }
                    float _1059 = exp2(_1048) - 1.0;
                    if (_1059 < 0.5)
                    {
                        _1103 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1036, level(0.0)).xyz;
                        break;
                    }
                    float _1069 = (0.5 * _1059) / _1042;
                    float _1072 = -_1069;
                    _1103 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1036 + float2(_1072)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1036 + float2(_1069, _1072)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1036 + float2(_1072, _1069)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1036 + float2(_1069)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1104 = _1103;
                _1105 = length(_1016);
            }
            float3 _1119;
            do
            {
                if (_552 == 0.0)
                {
                    _1119 = _1104;
                    break;
                }
                if (_1105 == 0.0)
                {
                    _1119 = _1104;
                    break;
                }
                _1119 = powr(_551, float3(precise::min(_1105 / _552, 3.0000000054977557577780399428115e+38))) * _1104;
                break;
            } while(false);
            float4 _1127 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(fast::clamp(dot(_344, _261), 0.0, 1.0), _612), float2(0.0), float2(1.0)), level(0.0));
            _1138 = mix(_664, ((float3(1.0) - ((_504 * _1127.x) + (float3(1.0) * _1127.y))) * _1119) * _256.xyz, float3(_528));
        }
        else
        {
            _1138 = _664;
        }
        float _1140 = fast::clamp(dot(_344, _261), 0.0, 1.0);
        float2 _1142 = fast::clamp(float2(_1140, _612), float2(0.0), float2(1.0));
        float4 _1146 = brdfLutTexture.sample(brdfLutSampler, _1142);
        float3 _1148 = float3(1.0 - _612);
        float _1152 = powr(1.0 - _1140, 5.0);
        float _1155 = _1146.x;
        float _1157 = _1146.y;
        float3 _1160 = (((_256.xyz + ((precise::max(_1148, _256.xyz) - _256.xyz) * _1152)) * _1155) + float3(_1157)) * 1.0;
        float _1162 = 1.0 - (_1155 + _1157);
        float3 _1163 = float3(1.0) - _256.xyz;
        float3 _1166 = (_256.xyz + (_1163 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _1176 = brdfLutTexture.sample(brdfLutSampler, _1142);
        float _1181 = _1176.x;
        float _1183 = _1176.y;
        float3 _1186 = (((_504 + ((precise::max(_1148, _504) - _504) * _1152)) * _1181) + float3(_1183)) * 1.0;
        float _1188 = 1.0 - (_1181 + _1183);
        float3 _1189 = float3(1.0) - _504;
        float3 _1192 = (_504 + (_1189 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1203 = -_261;
        float3 _1213 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(_1203, _344)) * _625), level(_612 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float3 _1216 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _366.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1224 = (mix(mix(_1138, _1213, _1186 + (((_1186 * _1188) * _1192) / (float3(1.0) - (_1192 * _1188)))), (_1160 + (((_1160 * _1162) * _1166) / (float3(1.0) - (_1166 * _1162)))) * _1213, _1216) * 1.0) * (1.0 + (Material.pbrParams.w * (_486.x - 1.0)));
        float3 _1819;
        if (Lights.lightInfo.x != 0u)
        {
            uint _1230 = min(Lights.lightInfo.x, 64u);
            float3 _1232;
            _1232 = float3(0.0);
            float3 _1233;
            for (uint _1235 = 0u; _1235 < _1230; _1232 = _1233, _1235++)
            {
                uint _1240 = 4u * _1235;
                uint _1243 = _1240 + 2u;
                uint _1246 = _1240 + 3u;
                float3 _1258;
                if (uint(Lights.lights[_1246].y) != 0u)
                {
                    _1258 = Lights.lights[_1243].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1258 = -Lights.lights[_1240].xyz;
                }
                float3 _1259 = fast::normalize(_1258);
                float _1261 = fast::clamp(dot(_344, _1259), 0.0, 1.0);
                uint _1262 = _1240 + 1u;
                uint _1268 = uint(Lights.lights[_1246].y);
                bool _1269 = _1268 != 0u;
                float _1289;
                if (_1269)
                {
                    float _1273 = length(_1258);
                    float _1288;
                    do
                    {
                        if (Lights.lights[_1240].w <= 0.0)
                        {
                            _1288 = 1.0 / powr(_1273, 2.0);
                            break;
                        }
                        _1288 = precise::max(precise::min(1.0 - powr(_1273 / Lights.lights[_1240].w, 4.0), 1.0), 0.0) / powr(_1273, 2.0);
                        break;
                    } while(false);
                    _1289 = _1288;
                }
                else
                {
                    _1289 = 1.0;
                }
                bool _1290 = _1268 == 2u;
                float _1313;
                if (_1290)
                {
                    float _1312;
                    do
                    {
                        float _1301 = dot(fast::normalize(Lights.lights[_1240].xyz), fast::normalize(-_1258));
                        if (_1301 > Lights.lights[_1246].x)
                        {
                            if (_1301 < Lights.lights[_1243].w)
                            {
                                float _1310 = (_1301 - Lights.lights[_1246].x) / (Lights.lights[_1243].w - Lights.lights[_1246].x);
                                _1312 = _1310 * _1310;
                                break;
                            }
                            _1312 = 1.0;
                            break;
                        }
                        _1312 = 0.0;
                        break;
                    } while(false);
                    _1313 = _1312;
                }
                else
                {
                    _1313 = 1.0;
                }
                float3 _1318 = Lights.lights[_1262].xyz * ((_1289 * _1313) * Lights.lights[_1262].w);
                float3 _1321 = (_1318 * _1261) * (_256.xyz * float3(0.3183098733425140380859375));
                float3 _1349;
                if (_554)
                {
                    float3 _1329 = (_1318 * fast::clamp(dot(-_344, _1259), 0.0, 1.0)) * (_611 * float3(0.3183098733425140380859375));
                    float3 _1346;
                    if (_531)
                    {
                        float3 _1345;
                        do
                        {
                            if (_552 == 0.0)
                            {
                                _1345 = _1329;
                                break;
                            }
                            if (_610 == 0.0)
                            {
                                _1345 = _1329;
                                break;
                            }
                            _1345 = powr(_551, float3(precise::min(_610 / _552, 3.0000000054977557577780399428115e+38))) * _1329;
                            break;
                        } while(false);
                        _1346 = _1345;
                    }
                    else
                    {
                        _1346 = _1329;
                    }
                    _1349 = mix(_1321, _1346, float3(_609));
                }
                else
                {
                    _1349 = _1321;
                }
                float3 _1513;
                float3 _1514;
                if (_506)
                {
                    float3 _1354 = fast::normalize(_344);
                    float3 _1356 = refract(_1203, _1354, 1.0 / _503);
                    float _1358 = dot(_1356, _1356);
                    bool _1363;
                    if (_1358 > 0.0)
                    {
                        _1363 = _1358 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _1363 = false;
                    }
                    float3 _1367;
                    if (_1363)
                    {
                        _1367 = fast::normalize(_1356);
                    }
                    else
                    {
                        _1367 = -_1354;
                    }
                    float3 _1385 = (_1367 * _550) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _1386 = _1258 - _1385;
                    float _1391 = _614 * fast::clamp((_503 * 2.0) - 2.0, 0.0, 1.0);
                    float3 _1392 = fast::normalize(_261);
                    float3 _1393 = fast::normalize(fast::normalize(_1386));
                    float3 _1399 = fast::normalize(_1393 + ((_1354 * 2.0) * dot(-_1393, _1354)));
                    float3 _1401 = fast::normalize(_1399 + _1392);
                    float _1403 = fast::clamp(dot(_1354, _1401), 0.0, 1.0);
                    float _1404 = _1391 * _1391;
                    float _1408 = ((_1403 * _1403) * (_1404 - 1.0)) + 1.0;
                    float _1420 = fast::clamp(dot(_1354, _1399), 0.0, 1.0);
                    float _1422 = fast::clamp(dot(_1354, _1392), 0.0, 1.0);
                    float _1441;
                    do
                    {
                        float _1426 = 1.0 - _1404;
                        float _1436 = (_1420 * sqrt(((_1422 * _1422) * _1426) + _1404)) + (_1422 * sqrt(((_1420 * _1420) * _1426) + _1404));
                        if (_1436 > 0.0)
                        {
                            _1441 = 0.5 / _1436;
                            break;
                        }
                        _1441 = 0.0;
                        break;
                    } while(false);
                    float3 _1446 = _1318 * ((((float3(1.0) - (_504 + (_1189 * powr(fast::clamp(1.0 - fast::clamp(dot(_1392, _1401), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _256.xyz) * (_1404 / ((3.1415927410125732421875 * _1408) * _1408))) * _1441);
                    float3 _1464;
                    if (_531)
                    {
                        float _1449 = length(_1385);
                        float3 _1463;
                        do
                        {
                            if (_552 == 0.0)
                            {
                                _1463 = _1446;
                                break;
                            }
                            if (_1449 == 0.0)
                            {
                                _1463 = _1446;
                                break;
                            }
                            _1463 = powr(_551, float3(precise::min(_1449 / _552, 3.0000000054977557577780399428115e+38))) * _1446;
                            break;
                        } while(false);
                        _1464 = _1463;
                    }
                    else
                    {
                        _1464 = _1446;
                    }
                    float _1486;
                    if (_1269)
                    {
                        float _1470 = length(_1386);
                        float _1485;
                        do
                        {
                            if (Lights.lights[_1240].w <= 0.0)
                            {
                                _1485 = 1.0 / powr(_1470, 2.0);
                                break;
                            }
                            _1485 = precise::max(precise::min(1.0 - powr(_1470 / Lights.lights[_1240].w, 4.0), 1.0), 0.0) / powr(_1470, 2.0);
                            break;
                        } while(false);
                        _1486 = _1485;
                    }
                    else
                    {
                        _1486 = 1.0;
                    }
                    float _1509;
                    if (_1290)
                    {
                        float _1508;
                        do
                        {
                            float _1497 = dot(fast::normalize(Lights.lights[_1240].xyz), fast::normalize(-_1386));
                            if (_1497 > Lights.lights[_1246].x)
                            {
                                if (_1497 < Lights.lights[_1243].w)
                                {
                                    float _1506 = (_1497 - Lights.lights[_1246].x) / (Lights.lights[_1243].w - Lights.lights[_1246].x);
                                    _1508 = _1506 * _1506;
                                    break;
                                }
                                _1508 = 1.0;
                                break;
                            }
                            _1508 = 0.0;
                            break;
                        } while(false);
                        _1509 = _1508;
                    }
                    else
                    {
                        _1509 = 1.0;
                    }
                    _1513 = mix(_1349, _1464, float3(_528));
                    _1514 = Lights.lights[_1262].xyz * ((_1486 * _1509) * Lights.lights[_1262].w);
                }
                else
                {
                    _1513 = _1349;
                    _1514 = _1318;
                }
                float3 _1516 = fast::normalize(_1259 + _261);
                float _1518 = fast::clamp(dot(_344, _1516), 0.0, 1.0);
                float3 _1521 = _504 * 1.0;
                float _1526 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_261, _1516), 0.0, 1.0)), 0.0, 1.0), 5.0);
                float3 _1567;
                if (Lights.lightInfo.y != 0u)
                {
                    float _1539;
                    float _1556;
                    do
                    {
                        _1539 = _614 * _614;
                        float _1541 = 1.0 - _1539;
                        float _1551 = (_1261 * sqrt(((_1140 * _1140) * _1541) + _1539)) + (_1140 * sqrt(((_1261 * _1261) * _1541) + _1539));
                        if (_1551 > 0.0)
                        {
                            _1556 = 0.5 / _1551;
                            break;
                        }
                        _1556 = 0.0;
                        break;
                    } while(false);
                    float _1560 = ((_1518 * _1518) * (_1539 - 1.0)) + 1.0;
                    _1567 = (_1514 * _1261) * float3(_1556 * (_1539 / ((3.1415927410125732421875 * _1560) * _1560)));
                }
                else
                {
                    _1567 = float3(0.0);
                }
                uint _1575 = uint(precise::max(Lights.lights[_1246].z, 0.0));
                uint _1578 = uint(precise::max(Lights.lights[_1246].w, 1.0));
                bool _1579 = Lights.lights[_1246].z >= 0.0;
                uint _1646;
                bool _1647;
                if (_1268 == 0u)
                {
                    float _1588 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _1590;
                    bool _1593;
                    _1590 = _1575;
                    _1593 = false;
                    bool _1594;
                    uint _1591;
                    for (uint _1595 = 0u; _1595 < _1578; _1590 = _1591, _1593 = _1594, _1595++)
                    {
                        bool _1600 = !_1593;
                        bool _1607;
                        if (_1600)
                        {
                            _1607 = _1588 <= Shadows.shadowRects[_1575 + _1595].w;
                        }
                        else
                        {
                            _1607 = false;
                        }
                        if (_1607)
                        {
                            _1591 = _1575 + _1595;
                        }
                        else
                        {
                            _1591 = _1590;
                        }
                        _1594 = _1600 ? _1607 : true;
                    }
                    _1646 = _1590;
                    _1647 = _1579 ? _1593 : false;
                }
                else
                {
                    uint _1645;
                    if (_1268 == 1u)
                    {
                        float3 _1616 = in.in_var_WORLD_POSITION - Lights.lights[_1243].xyz;
                        float3 _1617 = abs(_1616);
                        float _1627 = _1617.x;
                        float _1628 = _1617.y;
                        bool _1634;
                        if (_1627 >= _1628)
                        {
                            _1634 = _1627 >= _1617.z;
                        }
                        else
                        {
                            _1634 = false;
                        }
                        uint _1641;
                        if (_1634)
                        {
                            _1641 = (_1616.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _1641 = (_1628 >= _1617.z) ? ((_1616.y >= 0.0) ? 2u : 3u) : ((_1616.z >= 0.0) ? 4u : 5u);
                        }
                        _1645 = _1575 + min(_1641, (_1578 - 1u));
                    }
                    else
                    {
                        _1645 = _1575;
                    }
                    _1646 = _1645;
                    _1647 = _1579;
                }
                float _1816;
                if (_1647)
                {
                    bool _1655 = Shadows.shadowParams[_1646].y > 0.5;
                    float _1665;
                    if (_1655)
                    {
                        _1665 = Shadows.shadowParams[_1646].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1243].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _1665 = Shadows.shadowParams[_1646].x;
                    }
                    float4 _1677 = Shadows.shadowMatrices[_1646] * float4(in.in_var_WORLD_POSITION + (_294 * (Lights.shadowInfo.x * _1665)), 1.0);
                    float _1679 = _1677.w;
                    float3 _1683 = _1677.xyz / float3(precise::max(abs(_1679), 9.9999996826552253889678874634872e-21));
                    bool _1689;
                    if (_1679 > 0.0)
                    {
                        _1689 = _1683.z >= 0.0;
                    }
                    else
                    {
                        _1689 = false;
                    }
                    bool _1694;
                    if (_1689)
                    {
                        _1694 = _1683.z <= 1.0;
                    }
                    else
                    {
                        _1694 = false;
                    }
                    bool _1700;
                    if (_1694)
                    {
                        _1700 = abs(_1683.x) <= 1.0;
                    }
                    else
                    {
                        _1700 = false;
                    }
                    bool _1706;
                    if (_1700)
                    {
                        _1706 = abs(_1683.y) <= 1.0;
                    }
                    else
                    {
                        _1706 = false;
                    }
                    float _1708 = fast::clamp(_1683.z, 0.0, 1.0);
                    float _1726;
                    do
                    {
                        if (_1655)
                        {
                            float _1715 = Shadows.shadowParams[_1646].z - Shadows.shadowParams[_1646].w;
                            _1726 = ((Shadows.shadowParams[_1646].z * Shadows.shadowParams[_1646].w) / _1715) / (_1708 + (Shadows.shadowParams[_1646].w / _1715));
                            break;
                        }
                        _1726 = Shadows.shadowParams[_1646].z + (_1708 * (Shadows.shadowParams[_1646].w - Shadows.shadowParams[_1646].z));
                        break;
                    } while(false);
                    float _1730 = _1726 - (Lights.shadowInfo.y * _1665);
                    int2 _1744 = int2(Shadows.shadowRects[_1646].xy);
                    int2 _1748 = (_1744 + int2(Shadows.shadowRects[_1646].zz)) - int2(1);
                    int2 _1751 = clamp(int2(floor(Shadows.shadowRects[_1646].xy + (float2(fast::clamp((_1683.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1683.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1646].z))), _1744, _1748);
                    int _1755 = int(Lights.lightInfo.z != 0u);
                    int _1756 = -_1755;
                    float _1758;
                    float _1761;
                    _1758 = 0.0;
                    _1761 = 0.0;
                    float _1759;
                    float _1762;
                    for (int _1763 = _1756; _1763 <= _1755; _1758 = _1759, _1761 = _1762, _1763++)
                    {
                        _1759 = _1758;
                        _1762 = _1761;
                        float _1769;
                        float _1771;
                        for (int _1772 = _1756; _1772 <= _1755; _1759 = _1769, _1762 = _1771, _1772++)
                        {
                            float4 _1789 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1751 + int2(_1772, _1763), _1744, _1748)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _1790 = _1789.x;
                            float _1808;
                            do
                            {
                                if (_1655)
                                {
                                    float _1797 = Shadows.shadowParams[_1646].z - Shadows.shadowParams[_1646].w;
                                    _1808 = ((Shadows.shadowParams[_1646].z * Shadows.shadowParams[_1646].w) / _1797) / (_1790 + (Shadows.shadowParams[_1646].w / _1797));
                                    break;
                                }
                                _1808 = Shadows.shadowParams[_1646].z + (_1790 * (Shadows.shadowParams[_1646].w - Shadows.shadowParams[_1646].z));
                                break;
                            } while(false);
                            _1771 = _1762 + float(_1808 >= _1730);
                            _1769 = _1759 + 1.0;
                        }
                    }
                    float _1815;
                    if (_1706)
                    {
                        _1815 = _1761 / _1758;
                    }
                    else
                    {
                        _1815 = 1.0;
                    }
                    _1816 = _1815;
                }
                else
                {
                    _1816 = 1.0;
                }
                _1233 = _1232 + ((mix(mix(_1513, _1567, _1521 + ((float3(1.0) - _1521) * _1526)), (_256.xyz + (_1163 * _1526)) * _1567, _1216) * 1.0) * _1816);
            }
            _1819 = _1224 + _1232;
        }
        else
        {
            _1819 = _1224;
        }
        float2 _1826 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _1841 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _1826) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _1826) + Material.uvTransform[9u].z));
        float3 _1849 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _1841.xyz;
        float3 _1856;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _1856 = _1849 + _256.xyz;
        }
        else
        {
            _1856 = _1849 + _1819;
        }
        float4 _1867;
        if (Material.materialFlags.x == 1u)
        {
            if (_256.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _1866;
            _1866.w = 1.0;
            _1867 = _1866;
        }
        else
        {
            _1867 = _256;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _1954 = float4(_1856, _1867.w);
            break;
        }
        float3 _1884 = _1856 * Frame.iblParams.x;
        float3 _1943;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _1927;
            do
            {
                float _1895 = precise::min(_1884.x, precise::min(_1884.y, _1884.z));
                float _1903;
                if (_1895 < 0.07999999821186065673828125)
                {
                    _1903 = _1895 - ((6.25 * _1895) * _1895);
                }
                else
                {
                    _1903 = 0.039999999105930328369140625;
                }
                float3 _1905 = _1884 - float3(_1903);
                float _1910 = precise::max(_1905.x, precise::max(_1905.y, _1905.z));
                if (_1910 < 0.7599999904632568359375)
                {
                    _1927 = _1905;
                    break;
                }
                float _1916 = 1.0 - (0.0576000027358531951904296875 / (_1910 + (-0.519999980926513671875)));
                _1927 = mix(_1905 * (_1916 / _1910), float3(1.0) * _1916, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_1910 - _1916)) + 1.0))));
                break;
            } while(false);
            _1943 = _1927;
        }
        else
        {
            float3 _1942;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _1931 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _1884;
                _1942 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_1931 * (_1931 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_1931 * ((_1931 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _1942 = _1884;
            }
            _1943 = _1942;
        }
        float3 _1948;
        if (Frame.frameFlags.x != 0u)
        {
            _1948 = powr(_1943, float3(0.454545438289642333984375));
        }
        else
        {
            _1948 = _1943;
        }
        _1954 = float4(_1948, _1867.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _1954;
    return out;
}

