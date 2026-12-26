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

constant float4 _217 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], constant type_MaterialExt& MaterialExt [[buffer(4)]], constant type_Object& Object [[buffer(5)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texture2d<float> shadowAtlas [[texture(3)]], texture2d<float> transmissionFramebufferTexture [[texture(4)]], texture2d<float> shadowAtlasOpaque [[texture(5)]], texture2d<float> baseColorTexture [[texture(6)]], texture2d<float> metallicRoughnessTexture [[texture(7)]], texture2d<float> normalTexture [[texture(8)]], texture2d<float> occlusionTexture [[texture(9)]], texture2d<float> emissiveTexture [[texture(10)]], texture2d<float> transmissionTexture [[texture(11)]], texture2d<float> thicknessTexture [[texture(12)]], texture2d<float> diffuseTransmissionTexture [[texture(13)]], texture2d<float> diffuseTransmissionColorTexture [[texture(14)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler clearcoatSampler [[sampler(9)]], sampler sheenSampler [[sampler(10)]], sampler transmissionSampler [[sampler(11)]], sampler diffuseTransmissionSampler [[sampler(12)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _2368;
    do
    {
        float2 _239 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _254 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _239) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _239) + Material.uvTransform[1u].z));
        float4 _256 = (Material.baseColorFactor * _254) * in.in_var_COLOR0;
        float4 _263;
        if (Material.materialFlags.x == 0u)
        {
            float4 _262 = _256;
            _262.w = 1.0;
            _263 = _262;
        }
        else
        {
            _263 = _256;
        }
        float3 _267 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _268 = fast::normalize(_267);
        float3 _269 = fast::normalize(in.in_var_TANGENT);
        float3 _270 = fast::normalize(in.in_var_BINORMAL);
        float3 _271 = fast::normalize(in.in_var_NORMAL);
        float3 _272 = dfdx(in.in_var_WORLD_POSITION);
        float3 _273 = dfdy(in.in_var_WORLD_POSITION);
        float3 _274 = cross(_272, _273);
        float3 _292;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _291;
            if (dot(_274, _274) > 1.0000000031710768509710513471353e-30)
            {
                float3 _283 = fast::normalize(_274);
                float3 _290;
                if (dot(_283, _267) < 0.0)
                {
                    _290 = -_283;
                }
                else
                {
                    _290 = _283;
                }
                _291 = _290;
            }
            else
            {
                _291 = _271;
            }
            _292 = _291;
        }
        else
        {
            _292 = _271;
        }
        float3 _299;
        float3 _300;
        float3 _301;
        if (!gl_FrontFacing)
        {
            _299 = -_270;
            _300 = -_269;
            _301 = -_292;
        }
        else
        {
            _299 = _270;
            _300 = _269;
            _301 = _292;
        }
        float2 _308 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _323 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _308) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _308) + Material.uvTransform[5u].z));
        bool _332;
        if (Material.materialFlags.z != 0u)
        {
            _332 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _332 = false;
        }
        float3 _351;
        if (_332)
        {
            float3 _341 = fast::normalize(((_323.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _351 = fast::normalize(((_300 * _341.x) + (_299 * _341.y)) + (_301 * _341.z));
        }
        else
        {
            _351 = _301;
        }
        float2 _358 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _373 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _358) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _358) + Material.uvTransform[3u].z));
        float2 _389 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _402 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _389) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _389) + MaterialExt.uvTransformExt[21u].z);
        bool _405 = MaterialExt.extFlags.z == 0u;
        float4 _446;
        if (_405)
        {
            _446 = transmissionTexture.sample(transmissionSampler, _402);
        }
        else
        {
            uint _409 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _417;
            if (_409 == 0u)
            {
                _417 = transmissionTexture.sample(clearcoatSampler, _402);
            }
            else
            {
                _417 = float4(0.0);
            }
            float4 _425;
            if (_409 == 1u)
            {
                _425 = transmissionTexture.sample(sheenSampler, _402);
            }
            else
            {
                _425 = _417;
            }
            float4 _433;
            if (_409 == 5u)
            {
                _433 = transmissionTexture.sample(transmissionSampler, _402);
            }
            else
            {
                _433 = _425;
            }
            float4 _441;
            if (_409 == 6u)
            {
                _441 = transmissionTexture.sample(diffuseTransmissionSampler, _402);
            }
            else
            {
                _441 = _433;
            }
            _446 = _441;
        }
        float2 _452 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _465 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _452) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _452) + MaterialExt.uvTransformExt[23u].z);
        float4 _506;
        if (_405)
        {
            _506 = thicknessTexture.sample(transmissionSampler, _465);
        }
        else
        {
            uint _469 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _477;
            if (_469 == 0u)
            {
                _477 = thicknessTexture.sample(clearcoatSampler, _465);
            }
            else
            {
                _477 = float4(0.0);
            }
            float4 _485;
            if (_469 == 1u)
            {
                _485 = thicknessTexture.sample(sheenSampler, _465);
            }
            else
            {
                _485 = _477;
            }
            float4 _493;
            if (_469 == 5u)
            {
                _493 = thicknessTexture.sample(transmissionSampler, _465);
            }
            else
            {
                _493 = _485;
            }
            float4 _501;
            if (_469 == 6u)
            {
                _501 = thicknessTexture.sample(diffuseTransmissionSampler, _465);
            }
            else
            {
                _501 = _493;
            }
            _506 = _501;
        }
        float2 _512 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _525 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _512) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _512) + MaterialExt.uvTransformExt[25u].z);
        float4 _566;
        if (_405)
        {
            _566 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _525);
        }
        else
        {
            uint _529 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _537;
            if (_529 == 0u)
            {
                _537 = diffuseTransmissionTexture.sample(clearcoatSampler, _525);
            }
            else
            {
                _537 = float4(0.0);
            }
            float4 _545;
            if (_529 == 1u)
            {
                _545 = diffuseTransmissionTexture.sample(sheenSampler, _525);
            }
            else
            {
                _545 = _537;
            }
            float4 _553;
            if (_529 == 5u)
            {
                _553 = diffuseTransmissionTexture.sample(transmissionSampler, _525);
            }
            else
            {
                _553 = _545;
            }
            float4 _561;
            if (_529 == 6u)
            {
                _561 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _525);
            }
            else
            {
                _561 = _553;
            }
            _566 = _561;
        }
        float2 _572 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _585 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _572) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _572) + MaterialExt.uvTransformExt[27u].z);
        float4 _626;
        if (_405)
        {
            _626 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _585);
        }
        else
        {
            uint _589 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _597;
            if (_589 == 0u)
            {
                _597 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _585);
            }
            else
            {
                _597 = float4(0.0);
            }
            float4 _605;
            if (_589 == 1u)
            {
                _605 = diffuseTransmissionColorTexture.sample(sheenSampler, _585);
            }
            else
            {
                _605 = _597;
            }
            float4 _613;
            if (_589 == 5u)
            {
                _613 = diffuseTransmissionColorTexture.sample(transmissionSampler, _585);
            }
            else
            {
                _613 = _605;
            }
            float4 _621;
            if (_589 == 6u)
            {
                _621 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _585);
            }
            else
            {
                _621 = _613;
            }
            _626 = _621;
        }
        float2 _633 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _648 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _633) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _633) + Material.uvTransform[7u].z));
        float _665;
        float3 _666;
        if (Material.materialFlags2.x != 0u)
        {
            _665 = Material.extParams0.y;
            _666 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _665 = 1.5;
            _666 = float3(0.039999999105930328369140625);
        }
        bool _668 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _690;
        float _691;
        if (_668)
        {
            float _681;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _681 = MaterialExt.transmission.x * _446.x;
            }
            else
            {
                _681 = MaterialExt.transmission.x;
            }
            float _689;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _689 = MaterialExt.transmission.y;
            }
            else
            {
                _689 = 0.0;
            }
            _690 = _681;
            _691 = _689;
        }
        else
        {
            _690 = 0.0;
            _691 = 0.0;
        }
        bool _693 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _712;
        float3 _713;
        float _714;
        if (_693)
        {
            float _711;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _711 = MaterialExt.transmission.z * _506.y;
            }
            else
            {
                _711 = MaterialExt.transmission.z;
            }
            _712 = _711;
            _713 = MaterialExt.attenuation.xyz;
            _714 = MaterialExt.transmission.w;
        }
        else
        {
            _712 = 0.0;
            _713 = float3(0.0);
            _714 = 0.0;
        }
        bool _716 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _771;
        float _772;
        float3 _773;
        if (_716)
        {
            float _732;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _732 = MaterialExt.diffuseTransmission.w * _566.w;
            }
            else
            {
                _732 = MaterialExt.diffuseTransmission.w;
            }
            float3 _739;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _739 = MaterialExt.diffuseTransmission.xyz * _626.xyz;
            }
            else
            {
                _739 = MaterialExt.diffuseTransmission.xyz;
            }
            float _770;
            if (_693)
            {
                _770 = (_712 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _770 = 1.0;
            }
            _771 = _732;
            _772 = _770;
            _773 = _739;
        }
        else
        {
            _771 = 0.0;
            _772 = 1.0;
            _773 = float3(0.0);
        }
        float _774 = fast::clamp(fast::clamp(Material.pbrParams.y * _373.y, 0.0, 1.0), 0.0, 1.0);
        float _776 = _774 * _774;
        float3x3 _787 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _790 = irradianceEnvTexture.sample(envSampler, (_351 * _787));
        float3 _795 = (_790.xyz * Frame.iblParams.y) * _263.xyz;
        float3 _826;
        if (_716)
        {
            float4 _803 = irradianceEnvTexture.sample(envSampler, ((-_351) * _787));
            float3 _806 = (_803.xyz * Frame.iblParams.y) * _773;
            float3 _823;
            if (_693)
            {
                float3 _822;
                do
                {
                    if (_714 == 0.0)
                    {
                        _822 = _806;
                        break;
                    }
                    if (_772 == 0.0)
                    {
                        _822 = _806;
                        break;
                    }
                    _822 = powr(_713, float3(precise::min(_772 / _714, 3.0000000054977557577780399428115e+38))) * _806;
                    break;
                } while(false);
                _823 = _822;
            }
            else
            {
                _823 = _806;
            }
            _826 = mix(_795, _823, float3(_771));
        }
        else
        {
            _826 = _795;
        }
        float3 _1300;
        if (_668)
        {
            float3 _1266;
            float _1267;
            if (_691 != 0.0)
            {
                float _957 = ((_665 - 1.0) * 0.02500000037252902984619140625) * _691;
                float _958 = _665 - _957;
                float _959 = _665 + _957;
                float3 _960 = -_268;
                float3 _961 = fast::normalize(_351);
                float3 _963 = refract(_960, _961, 1.0 / _958);
                float3 _964 = -_961;
                float _965 = dot(_963, _963);
                bool _970;
                if (_965 > 0.0)
                {
                    _970 = _965 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _970 = false;
                }
                float3 _974;
                if (_970)
                {
                    _974 = fast::normalize(_963);
                }
                else
                {
                    _974 = _964;
                }
                float _1017;
                float _1018;
                bool _1025;
                float3 _990 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1000 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_974 * _712) * _990), 1.0);
                float2 _1004 = _1000.xy / float2(_1000.w);
                float2 _1011 = float2((_1004.x * 0.5) + 0.5, 0.5 - (_1004.y * 0.5));
                float3 _1078;
                do
                {
                    _1017 = float(Frame.frameFlags.z & 65535u);
                    _1018 = log2(_1017);
                    float _1023 = _1018 * (_774 * fast::clamp((_958 * 2.0) - 2.0, 0.0, 1.0));
                    _1025 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_1025)
                    {
                        _1078 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1011, level(_1023)).xyz;
                        break;
                    }
                    float _1034 = exp2(_1023) - 1.0;
                    if (_1034 < 0.5)
                    {
                        _1078 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1011, level(0.0)).xyz;
                        break;
                    }
                    float _1044 = (0.5 * _1034) / _1017;
                    float _1047 = -_1044;
                    _1078 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1011 + float2(_1047)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1011 + float2(_1044, _1047)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1011 + float2(_1047, _1044)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1011 + float2(_1044)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1081 = refract(_960, _961, 1.0 / _665);
                float _1082 = dot(_1081, _1081);
                bool _1087;
                if (_1082 > 0.0)
                {
                    _1087 = _1082 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1087 = false;
                }
                float3 _1091;
                if (_1087)
                {
                    _1091 = fast::normalize(_1081);
                }
                else
                {
                    _1091 = _964;
                }
                float4 _1099 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1091 * _712) * _990), 1.0);
                float2 _1103 = _1099.xy / float2(_1099.w);
                float2 _1110 = float2((_1103.x * 0.5) + 0.5, 0.5 - (_1103.y * 0.5));
                float3 _1170;
                do
                {
                    float _1117 = _1018 * (_774 * fast::clamp((_665 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1025)
                    {
                        _1170 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1110, level(_1117)).xyz;
                        break;
                    }
                    float _1126 = exp2(_1117) - 1.0;
                    if (_1126 < 0.5)
                    {
                        _1170 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1110, level(0.0)).xyz;
                        break;
                    }
                    float _1136 = (0.5 * _1126) / _1017;
                    float _1139 = -_1136;
                    _1170 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1110 + float2(_1139)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1110 + float2(_1136, _1139)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1110 + float2(_1139, _1136)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1110 + float2(_1136)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1173 = refract(_960, _961, 1.0 / _959);
                float _1174 = dot(_1173, _1173);
                bool _1179;
                if (_1174 > 0.0)
                {
                    _1179 = _1174 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1179 = false;
                }
                float3 _1183;
                if (_1179)
                {
                    _1183 = fast::normalize(_1173);
                }
                else
                {
                    _1183 = _964;
                }
                float3 _1185 = (_1183 * _712) * _990;
                float4 _1192 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1185, 1.0);
                float2 _1196 = _1192.xy / float2(_1192.w);
                float2 _1203 = float2((_1196.x * 0.5) + 0.5, 0.5 - (_1196.y * 0.5));
                float3 _1263;
                do
                {
                    float _1210 = _1018 * (_774 * fast::clamp((_959 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1025)
                    {
                        _1263 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1203, level(_1210)).xyz;
                        break;
                    }
                    float _1219 = exp2(_1210) - 1.0;
                    if (_1219 < 0.5)
                    {
                        _1263 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1203, level(0.0)).xyz;
                        break;
                    }
                    float _1229 = (0.5 * _1219) / _1017;
                    float _1232 = -_1229;
                    _1263 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1203 + float2(_1232)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1203 + float2(_1229, _1232)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1203 + float2(_1232, _1229)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1203 + float2(_1229)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1266 = float3(_1078.x, _1170.y, _1263.z);
                _1267 = length(_1185);
            }
            else
            {
                float3 _836 = fast::normalize(_351);
                float3 _838 = refract(-_268, _836, 1.0 / _665);
                float _840 = dot(_838, _838);
                bool _845;
                if (_840 > 0.0)
                {
                    _845 = _840 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _845 = false;
                }
                float3 _849;
                if (_845)
                {
                    _849 = fast::normalize(_838);
                }
                else
                {
                    _849 = -_836;
                }
                float3 _867 = (_849 * _712) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _876 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _867, 1.0);
                float2 _880 = _876.xy / float2(_876.w);
                float2 _887 = float2((_880.x * 0.5) + 0.5, 0.5 - (_880.y * 0.5));
                float3 _954;
                do
                {
                    float _893 = float(Frame.frameFlags.z & 65535u);
                    float _899 = log2(_893) * (_774 * fast::clamp((_665 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _954 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _887, level(_899)).xyz;
                        break;
                    }
                    float _910 = exp2(_899) - 1.0;
                    if (_910 < 0.5)
                    {
                        _954 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _887, level(0.0)).xyz;
                        break;
                    }
                    float _920 = (0.5 * _910) / _893;
                    float _923 = -_920;
                    _954 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_887 + float2(_923)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_887 + float2(_920, _923)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_887 + float2(_923, _920)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_887 + float2(_920)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1266 = _954;
                _1267 = length(_867);
            }
            float3 _1281;
            do
            {
                if (_714 == 0.0)
                {
                    _1281 = _1266;
                    break;
                }
                if (_1267 == 0.0)
                {
                    _1281 = _1266;
                    break;
                }
                _1281 = powr(_713, float3(precise::min(_1267 / _714, 3.0000000054977557577780399428115e+38))) * _1266;
                break;
            } while(false);
            float4 _1289 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(fast::clamp(dot(_351, _268), 0.0, 1.0), _774), float2(0.0), float2(1.0)), level(0.0));
            _1300 = mix(_826, ((float3(1.0) - ((_666 * _1289.x) + (float3(1.0) * _1289.y))) * _1281) * _263.xyz, float3(_690));
        }
        else
        {
            _1300 = _826;
        }
        float _1302 = fast::clamp(dot(_351, _268), 0.0, 1.0);
        float2 _1304 = fast::clamp(float2(_1302, _774), float2(0.0), float2(1.0));
        float4 _1308 = brdfLutTexture.sample(brdfLutSampler, _1304);
        float3 _1310 = float3(1.0 - _774);
        float _1314 = powr(1.0 - _1302, 5.0);
        float _1317 = _1308.x;
        float _1319 = _1308.y;
        float3 _1322 = (((_263.xyz + ((precise::max(_1310, _263.xyz) - _263.xyz) * _1314)) * _1317) + float3(_1319)) * 1.0;
        float _1324 = 1.0 - (_1317 + _1319);
        float3 _1325 = float3(1.0) - _263.xyz;
        float3 _1328 = (_263.xyz + (_1325 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _1338 = brdfLutTexture.sample(brdfLutSampler, _1304);
        float _1343 = _1338.x;
        float _1345 = _1338.y;
        float3 _1348 = (((_666 + ((precise::max(_1310, _666) - _666) * _1314)) * _1343) + float3(_1345)) * 1.0;
        float _1350 = 1.0 - (_1343 + _1345);
        float3 _1351 = float3(1.0) - _666;
        float3 _1354 = (_666 + (_1351 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1365 = -_268;
        float3 _1375 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(_1365, _351)) * _787), level(_774 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float3 _1378 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _373.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1386 = (mix(mix(_1300, _1375, _1348 + (((_1348 * _1350) * _1354) / (float3(1.0) - (_1354 * _1350)))), (_1322 + (((_1322 * _1324) * _1328) / (float3(1.0) - (_1328 * _1324)))) * _1375, _1378) * 1.0) * (1.0 + (Material.pbrParams.w * (_648.x - 1.0)));
        float3 _2233;
        if (Lights.lightInfo.x != 0u)
        {
            uint _1392 = min(Lights.lightInfo.x, 64u);
            float3 _1394;
            _1394 = float3(0.0);
            float3 _1395;
            for (uint _1397 = 0u; _1397 < _1392; _1394 = _1395, _1397++)
            {
                uint _1402 = 4u * _1397;
                uint _1405 = _1402 + 2u;
                uint _1408 = _1402 + 3u;
                float3 _1420;
                if (uint(Lights.lights[_1408].y) != 0u)
                {
                    _1420 = Lights.lights[_1405].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1420 = -Lights.lights[_1402].xyz;
                }
                float3 _1421 = fast::normalize(_1420);
                float _1423 = fast::clamp(dot(_351, _1421), 0.0, 1.0);
                uint _1424 = _1402 + 1u;
                uint _1430 = uint(Lights.lights[_1408].y);
                bool _1431 = _1430 != 0u;
                float _1451;
                if (_1431)
                {
                    float _1435 = length(_1420);
                    float _1450;
                    do
                    {
                        if (Lights.lights[_1402].w <= 0.0)
                        {
                            _1450 = 1.0 / powr(_1435, 2.0);
                            break;
                        }
                        _1450 = precise::max(precise::min(1.0 - powr(_1435 / Lights.lights[_1402].w, 4.0), 1.0), 0.0) / powr(_1435, 2.0);
                        break;
                    } while(false);
                    _1451 = _1450;
                }
                else
                {
                    _1451 = 1.0;
                }
                bool _1452 = _1430 == 2u;
                float _1475;
                if (_1452)
                {
                    float _1474;
                    do
                    {
                        float _1463 = dot(fast::normalize(Lights.lights[_1402].xyz), fast::normalize(-_1420));
                        if (_1463 > Lights.lights[_1408].x)
                        {
                            if (_1463 < Lights.lights[_1405].w)
                            {
                                float _1472 = (_1463 - Lights.lights[_1408].x) / (Lights.lights[_1405].w - Lights.lights[_1408].x);
                                _1474 = _1472 * _1472;
                                break;
                            }
                            _1474 = 1.0;
                            break;
                        }
                        _1474 = 0.0;
                        break;
                    } while(false);
                    _1475 = _1474;
                }
                else
                {
                    _1475 = 1.0;
                }
                float3 _1480 = Lights.lights[_1424].xyz * ((_1451 * _1475) * Lights.lights[_1424].w);
                uint _1484 = uint(precise::max(Lights.lights[_1408].z, 0.0));
                uint _1487 = uint(precise::max(Lights.lights[_1408].w, 1.0));
                bool _1488 = Lights.lights[_1408].z >= 0.0;
                bool _1489 = _1430 == 0u;
                uint _1555;
                bool _1556;
                if (_1489)
                {
                    float _1530 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _1532;
                    bool _1535;
                    _1532 = _1484;
                    _1535 = false;
                    bool _1536;
                    uint _1533;
                    for (uint _1537 = 0u; _1537 < _1487; _1532 = _1533, _1535 = _1536, _1537++)
                    {
                        bool _1542 = !_1535;
                        bool _1549;
                        if (_1542)
                        {
                            _1549 = _1530 <= Shadows.shadowRects[_1484 + _1537].w;
                        }
                        else
                        {
                            _1549 = false;
                        }
                        if (_1549)
                        {
                            _1533 = _1484 + _1537;
                        }
                        else
                        {
                            _1533 = _1532;
                        }
                        _1536 = _1542 ? _1549 : true;
                    }
                    _1555 = _1532;
                    _1556 = _1488 ? _1535 : false;
                }
                else
                {
                    uint _1525;
                    if (_1430 == 1u)
                    {
                        float3 _1496 = in.in_var_WORLD_POSITION - Lights.lights[_1405].xyz;
                        float3 _1497 = abs(_1496);
                        float _1507 = _1497.x;
                        float _1508 = _1497.y;
                        bool _1514;
                        if (_1507 >= _1508)
                        {
                            _1514 = _1507 >= _1497.z;
                        }
                        else
                        {
                            _1514 = false;
                        }
                        uint _1521;
                        if (_1514)
                        {
                            _1521 = (_1496.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _1521 = (_1508 >= _1497.z) ? ((_1496.y >= 0.0) ? 2u : 3u) : ((_1496.z >= 0.0) ? 4u : 5u);
                        }
                        _1525 = _1484 + min(_1521, (_1487 - 1u));
                    }
                    else
                    {
                        _1525 = _1484;
                    }
                    _1555 = _1525;
                    _1556 = _1488;
                }
                float _1725;
                if (_1556)
                {
                    bool _1564 = Shadows.shadowParams[_1555].y > 0.5;
                    float _1574;
                    if (_1564)
                    {
                        _1574 = Shadows.shadowParams[_1555].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1405].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _1574 = Shadows.shadowParams[_1555].x;
                    }
                    float4 _1586 = Shadows.shadowMatrices[_1555] * float4(in.in_var_WORLD_POSITION + (_301 * (Lights.shadowInfo.x * _1574)), 1.0);
                    float _1588 = _1586.w;
                    float3 _1592 = _1586.xyz / float3(precise::max(abs(_1588), 9.9999996826552253889678874634872e-21));
                    bool _1598;
                    if (_1588 > 0.0)
                    {
                        _1598 = _1592.z >= 0.0;
                    }
                    else
                    {
                        _1598 = false;
                    }
                    bool _1603;
                    if (_1598)
                    {
                        _1603 = _1592.z <= 1.0;
                    }
                    else
                    {
                        _1603 = false;
                    }
                    bool _1609;
                    if (_1603)
                    {
                        _1609 = abs(_1592.x) <= 1.0;
                    }
                    else
                    {
                        _1609 = false;
                    }
                    bool _1615;
                    if (_1609)
                    {
                        _1615 = abs(_1592.y) <= 1.0;
                    }
                    else
                    {
                        _1615 = false;
                    }
                    float _1617 = fast::clamp(_1592.z, 0.0, 1.0);
                    float _1635;
                    do
                    {
                        if (_1564)
                        {
                            float _1624 = Shadows.shadowParams[_1555].z - Shadows.shadowParams[_1555].w;
                            _1635 = ((Shadows.shadowParams[_1555].z * Shadows.shadowParams[_1555].w) / _1624) / (_1617 + (Shadows.shadowParams[_1555].w / _1624));
                            break;
                        }
                        _1635 = Shadows.shadowParams[_1555].z + (_1617 * (Shadows.shadowParams[_1555].w - Shadows.shadowParams[_1555].z));
                        break;
                    } while(false);
                    float _1639 = _1635 - (Lights.shadowInfo.y * _1574);
                    int2 _1653 = int2(Shadows.shadowRects[_1555].xy);
                    int2 _1657 = (_1653 + int2(Shadows.shadowRects[_1555].zz)) - int2(1);
                    int2 _1660 = clamp(int2(floor(Shadows.shadowRects[_1555].xy + (float2(fast::clamp((_1592.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1592.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1555].z))), _1653, _1657);
                    int _1664 = int(Lights.lightInfo.z != 0u);
                    int _1665 = -_1664;
                    float _1667;
                    float _1670;
                    _1667 = 0.0;
                    _1670 = 0.0;
                    float _1668;
                    float _1671;
                    for (int _1672 = _1665; _1672 <= _1664; _1667 = _1668, _1670 = _1671, _1672++)
                    {
                        _1668 = _1667;
                        _1671 = _1670;
                        float _1678;
                        float _1680;
                        for (int _1681 = _1665; _1681 <= _1664; _1668 = _1678, _1671 = _1680, _1681++)
                        {
                            float4 _1698 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1660 + int2(_1681, _1672), _1653, _1657)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _1699 = _1698.x;
                            float _1717;
                            do
                            {
                                if (_1564)
                                {
                                    float _1706 = Shadows.shadowParams[_1555].z - Shadows.shadowParams[_1555].w;
                                    _1717 = ((Shadows.shadowParams[_1555].z * Shadows.shadowParams[_1555].w) / _1706) / (_1699 + (Shadows.shadowParams[_1555].w / _1706));
                                    break;
                                }
                                _1717 = Shadows.shadowParams[_1555].z + (_1699 * (Shadows.shadowParams[_1555].w - Shadows.shadowParams[_1555].z));
                                break;
                            } while(false);
                            _1680 = _1671 + float(_1717 >= _1639);
                            _1678 = _1668 + 1.0;
                        }
                    }
                    float _1724;
                    if (_1615)
                    {
                        _1724 = _1670 / _1667;
                    }
                    else
                    {
                        _1724 = 1.0;
                    }
                    _1725 = _1724;
                }
                else
                {
                    _1725 = 1.0;
                }
                float _1973;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _1736;
                    if (dot(_301, _1421) < 0.0)
                    {
                        _1736 = -_301;
                    }
                    else
                    {
                        _1736 = _301;
                    }
                    uint _1802;
                    bool _1803;
                    if (_1489)
                    {
                        float _1777 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1779;
                        bool _1782;
                        _1779 = _1484;
                        _1782 = false;
                        bool _1783;
                        uint _1780;
                        for (uint _1784 = 0u; _1784 < _1487; _1779 = _1780, _1782 = _1783, _1784++)
                        {
                            bool _1789 = !_1782;
                            bool _1796;
                            if (_1789)
                            {
                                _1796 = _1777 <= Shadows.shadowRects[_1484 + _1784].w;
                            }
                            else
                            {
                                _1796 = false;
                            }
                            if (_1796)
                            {
                                _1780 = _1484 + _1784;
                            }
                            else
                            {
                                _1780 = _1779;
                            }
                            _1783 = _1789 ? _1796 : true;
                        }
                        _1802 = _1779;
                        _1803 = _1488 ? _1782 : false;
                    }
                    else
                    {
                        uint _1772;
                        if (_1430 == 1u)
                        {
                            float3 _1743 = in.in_var_WORLD_POSITION - Lights.lights[_1405].xyz;
                            float3 _1744 = abs(_1743);
                            float _1754 = _1744.x;
                            float _1755 = _1744.y;
                            bool _1761;
                            if (_1754 >= _1755)
                            {
                                _1761 = _1754 >= _1744.z;
                            }
                            else
                            {
                                _1761 = false;
                            }
                            uint _1768;
                            if (_1761)
                            {
                                _1768 = (_1743.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1768 = (_1755 >= _1744.z) ? ((_1743.y >= 0.0) ? 2u : 3u) : ((_1743.z >= 0.0) ? 4u : 5u);
                            }
                            _1772 = _1484 + min(_1768, (_1487 - 1u));
                        }
                        else
                        {
                            _1772 = _1484;
                        }
                        _1802 = _1772;
                        _1803 = _1488;
                    }
                    float _1972;
                    if (_1803)
                    {
                        bool _1811 = Shadows.shadowParams[_1802].y > 0.5;
                        float _1821;
                        if (_1811)
                        {
                            _1821 = Shadows.shadowParams[_1802].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1405].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1821 = Shadows.shadowParams[_1802].x;
                        }
                        float4 _1833 = Shadows.shadowMatrices[_1802] * float4(in.in_var_WORLD_POSITION + (_1736 * (Lights.shadowInfo.x * _1821)), 1.0);
                        float _1835 = _1833.w;
                        float3 _1839 = _1833.xyz / float3(precise::max(abs(_1835), 9.9999996826552253889678874634872e-21));
                        bool _1845;
                        if (_1835 > 0.0)
                        {
                            _1845 = _1839.z >= 0.0;
                        }
                        else
                        {
                            _1845 = false;
                        }
                        bool _1850;
                        if (_1845)
                        {
                            _1850 = _1839.z <= 1.0;
                        }
                        else
                        {
                            _1850 = false;
                        }
                        bool _1856;
                        if (_1850)
                        {
                            _1856 = abs(_1839.x) <= 1.0;
                        }
                        else
                        {
                            _1856 = false;
                        }
                        bool _1862;
                        if (_1856)
                        {
                            _1862 = abs(_1839.y) <= 1.0;
                        }
                        else
                        {
                            _1862 = false;
                        }
                        float _1864 = fast::clamp(_1839.z, 0.0, 1.0);
                        float _1882;
                        do
                        {
                            if (_1811)
                            {
                                float _1871 = Shadows.shadowParams[_1802].z - Shadows.shadowParams[_1802].w;
                                _1882 = ((Shadows.shadowParams[_1802].z * Shadows.shadowParams[_1802].w) / _1871) / (_1864 + (Shadows.shadowParams[_1802].w / _1871));
                                break;
                            }
                            _1882 = Shadows.shadowParams[_1802].z + (_1864 * (Shadows.shadowParams[_1802].w - Shadows.shadowParams[_1802].z));
                            break;
                        } while(false);
                        float _1886 = _1882 - (Lights.shadowInfo.y * _1821);
                        int2 _1900 = int2(Shadows.shadowRects[_1802].xy);
                        int2 _1904 = (_1900 + int2(Shadows.shadowRects[_1802].zz)) - int2(1);
                        int2 _1907 = clamp(int2(floor(Shadows.shadowRects[_1802].xy + (float2(fast::clamp((_1839.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1839.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1802].z))), _1900, _1904);
                        int _1911 = int(Lights.lightInfo.z != 0u);
                        int _1912 = -_1911;
                        float _1914;
                        float _1917;
                        _1914 = 0.0;
                        _1917 = 0.0;
                        float _1915;
                        float _1918;
                        for (int _1919 = _1912; _1919 <= _1911; _1914 = _1915, _1917 = _1918, _1919++)
                        {
                            _1915 = _1914;
                            _1918 = _1917;
                            float _1925;
                            float _1927;
                            for (int _1928 = _1912; _1928 <= _1911; _1915 = _1925, _1918 = _1927, _1928++)
                            {
                                float4 _1945 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_1907 + int2(_1928, _1919), _1900, _1904)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1946 = _1945.x;
                                float _1964;
                                do
                                {
                                    if (_1811)
                                    {
                                        float _1953 = Shadows.shadowParams[_1802].z - Shadows.shadowParams[_1802].w;
                                        _1964 = ((Shadows.shadowParams[_1802].z * Shadows.shadowParams[_1802].w) / _1953) / (_1946 + (Shadows.shadowParams[_1802].w / _1953));
                                        break;
                                    }
                                    _1964 = Shadows.shadowParams[_1802].z + (_1946 * (Shadows.shadowParams[_1802].w - Shadows.shadowParams[_1802].z));
                                    break;
                                } while(false);
                                _1927 = _1918 + float(_1964 >= _1886);
                                _1925 = _1915 + 1.0;
                            }
                        }
                        float _1971;
                        if (_1862)
                        {
                            _1971 = _1917 / _1914;
                        }
                        else
                        {
                            _1971 = 1.0;
                        }
                        _1972 = _1971;
                    }
                    else
                    {
                        _1972 = 1.0;
                    }
                    _1973 = _1972;
                }
                else
                {
                    _1973 = _1725;
                }
                float3 _1974 = _1480 * _1973;
                float3 _1975 = _1480 * _1725;
                float3 _1978 = (_1975 * _1423) * (_263.xyz * float3(0.3183098733425140380859375));
                float3 _2006;
                if (_716)
                {
                    float3 _1986 = (_1974 * fast::clamp(dot(-_351, _1421), 0.0, 1.0)) * (_773 * float3(0.3183098733425140380859375));
                    float3 _2003;
                    if (_693)
                    {
                        float3 _2002;
                        do
                        {
                            if (_714 == 0.0)
                            {
                                _2002 = _1986;
                                break;
                            }
                            if (_772 == 0.0)
                            {
                                _2002 = _1986;
                                break;
                            }
                            _2002 = powr(_713, float3(precise::min(_772 / _714, 3.0000000054977557577780399428115e+38))) * _1986;
                            break;
                        } while(false);
                        _2003 = _2002;
                    }
                    else
                    {
                        _2003 = _1986;
                    }
                    _2006 = mix(_1978, _2003, float3(_771));
                }
                else
                {
                    _2006 = _1978;
                }
                float3 _2172;
                float3 _2173;
                if (_668)
                {
                    float3 _2011 = fast::normalize(_351);
                    float3 _2013 = refract(_1365, _2011, 1.0 / _665);
                    float _2015 = dot(_2013, _2013);
                    bool _2020;
                    if (_2015 > 0.0)
                    {
                        _2020 = _2015 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _2020 = false;
                    }
                    float3 _2024;
                    if (_2020)
                    {
                        _2024 = fast::normalize(_2013);
                    }
                    else
                    {
                        _2024 = -_2011;
                    }
                    float3 _2042 = (_2024 * _712) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _2043 = _1420 - _2042;
                    float _2049 = precise::max(_776 * fast::clamp((_665 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _2050 = fast::normalize(_268);
                    float3 _2051 = fast::normalize(fast::normalize(_2043));
                    float3 _2057 = fast::normalize(_2051 + ((_2011 * 2.0) * dot(-_2051, _2011)));
                    float3 _2059 = fast::normalize(_2057 + _2050);
                    float _2061 = fast::clamp(dot(_2011, _2059), 0.0, 1.0);
                    float _2062 = _2049 * _2049;
                    float _2066 = ((_2061 * _2061) * (_2062 - 1.0)) + 1.0;
                    float _2078 = fast::clamp(dot(_2011, _2057), 0.0, 1.0);
                    float _2080 = fast::clamp(dot(_2011, _2050), 0.0, 1.0);
                    float _2099;
                    do
                    {
                        float _2084 = 1.0 - _2062;
                        float _2094 = (_2078 * sqrt(((_2080 * _2080) * _2084) + _2062)) + (_2080 * sqrt(((_2078 * _2078) * _2084) + _2062));
                        if (_2094 > 0.0)
                        {
                            _2099 = 0.5 / _2094;
                            break;
                        }
                        _2099 = 0.0;
                        break;
                    } while(false);
                    float3 _2104 = _1974 * ((((float3(1.0) - (_666 + (_1351 * powr(fast::clamp(1.0 - fast::clamp(dot(_2050, _2059), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _263.xyz) * (_2062 / ((3.1415927410125732421875 * _2066) * _2066))) * _2099);
                    float3 _2122;
                    if (_693)
                    {
                        float _2107 = length(_2042);
                        float3 _2121;
                        do
                        {
                            if (_714 == 0.0)
                            {
                                _2121 = _2104;
                                break;
                            }
                            if (_2107 == 0.0)
                            {
                                _2121 = _2104;
                                break;
                            }
                            _2121 = powr(_713, float3(precise::min(_2107 / _714, 3.0000000054977557577780399428115e+38))) * _2104;
                            break;
                        } while(false);
                        _2122 = _2121;
                    }
                    else
                    {
                        _2122 = _2104;
                    }
                    float _2144;
                    if (_1431)
                    {
                        float _2128 = length(_2043);
                        float _2143;
                        do
                        {
                            if (Lights.lights[_1402].w <= 0.0)
                            {
                                _2143 = 1.0 / powr(_2128, 2.0);
                                break;
                            }
                            _2143 = precise::max(precise::min(1.0 - powr(_2128 / Lights.lights[_1402].w, 4.0), 1.0), 0.0) / powr(_2128, 2.0);
                            break;
                        } while(false);
                        _2144 = _2143;
                    }
                    else
                    {
                        _2144 = 1.0;
                    }
                    float _2167;
                    if (_1452)
                    {
                        float _2166;
                        do
                        {
                            float _2155 = dot(fast::normalize(Lights.lights[_1402].xyz), fast::normalize(-_2043));
                            if (_2155 > Lights.lights[_1408].x)
                            {
                                if (_2155 < Lights.lights[_1405].w)
                                {
                                    float _2164 = (_2155 - Lights.lights[_1408].x) / (Lights.lights[_1405].w - Lights.lights[_1408].x);
                                    _2166 = _2164 * _2164;
                                    break;
                                }
                                _2166 = 1.0;
                                break;
                            }
                            _2166 = 0.0;
                            break;
                        } while(false);
                        _2167 = _2166;
                    }
                    else
                    {
                        _2167 = 1.0;
                    }
                    _2172 = mix(_2006, _2122, float3(_690));
                    _2173 = (Lights.lights[_1424].xyz * ((_2144 * _2167) * Lights.lights[_1424].w)) * _1725;
                }
                else
                {
                    _2172 = _2006;
                    _2173 = _1975;
                }
                float3 _2175 = fast::normalize(_1421 + _268);
                float _2177 = fast::clamp(dot(_351, _2175), 0.0, 1.0);
                float3 _2180 = _666 * 1.0;
                float _2185 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_268, _2175), 0.0, 1.0)), 0.0, 1.0), 5.0);
                float3 _2227;
                if (Lights.lightInfo.y != 0u)
                {
                    float _2199;
                    float _2196 = precise::max(_776, 0.00202500005252659320831298828125);
                    float _2216;
                    do
                    {
                        _2199 = _2196 * _2196;
                        float _2201 = 1.0 - _2199;
                        float _2211 = (_1423 * sqrt(((_1302 * _1302) * _2201) + _2199)) + (_1302 * sqrt(((_1423 * _1423) * _2201) + _2199));
                        if (_2211 > 0.0)
                        {
                            _2216 = 0.5 / _2211;
                            break;
                        }
                        _2216 = 0.0;
                        break;
                    } while(false);
                    float _2220 = ((_2177 * _2177) * (_2199 - 1.0)) + 1.0;
                    _2227 = (_2173 * _1423) * float3(_2216 * (_2199 / ((3.1415927410125732421875 * _2220) * _2220)));
                }
                else
                {
                    _2227 = float3(0.0);
                }
                _1395 = _1394 + (mix(mix(_2172, _2227, _2180 + ((float3(1.0) - _2180) * _2185)), (_263.xyz + (_1325 * _2185)) * _2227, _1378) * 1.0);
            }
            _2233 = _1386 + _1394;
        }
        else
        {
            _2233 = _1386;
        }
        float2 _2240 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2255 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2240) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2240) + Material.uvTransform[9u].z));
        float3 _2263 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2255.xyz;
        float3 _2270;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2270 = _2263 + _263.xyz;
        }
        else
        {
            _2270 = _2263 + _2233;
        }
        float4 _2281;
        if (Material.materialFlags.x == 1u)
        {
            if (_263.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2280;
            _2280.w = 1.0;
            _2281 = _2280;
        }
        else
        {
            _2281 = _263;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _2368 = float4(_2270, _2281.w);
            break;
        }
        float3 _2298 = _2270 * Frame.iblParams.x;
        float3 _2357;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2356;
            do
            {
                float _2324 = precise::min(_2298.x, precise::min(_2298.y, _2298.z));
                float _2332;
                if (_2324 < 0.07999999821186065673828125)
                {
                    _2332 = _2324 - ((6.25 * _2324) * _2324);
                }
                else
                {
                    _2332 = 0.039999999105930328369140625;
                }
                float3 _2334 = _2298 - float3(_2332);
                float _2339 = precise::max(_2334.x, precise::max(_2334.y, _2334.z));
                if (_2339 < 0.7599999904632568359375)
                {
                    _2356 = _2334;
                    break;
                }
                float _2345 = 1.0 - (0.0576000027358531951904296875 / (_2339 + (-0.519999980926513671875)));
                _2356 = mix(_2334 * (_2345 / _2339), float3(1.0) * _2345, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2339 - _2345)) + 1.0))));
                break;
            } while(false);
            _2357 = _2356;
        }
        else
        {
            float3 _2317;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2306 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2298;
                _2317 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2306 * (_2306 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2306 * ((_2306 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _2317 = _2298;
            }
            _2357 = _2317;
        }
        float3 _2362;
        if (Frame.frameFlags.x != 0u)
        {
            _2362 = powr(_2357, float3(0.454545438289642333984375));
        }
        else
        {
            _2362 = _2357;
        }
        _2368 = float4(_2362, _2281.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _2368;
    return out;
}

