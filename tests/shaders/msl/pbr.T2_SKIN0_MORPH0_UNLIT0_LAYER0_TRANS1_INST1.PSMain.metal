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

constant float4 _234 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], const device type_StructuredBuffer_v4float& clusterLights [[buffer(3)]], const device type_StructuredBuffer_v2uint& clusterCells [[buffer(4)]], const device type_StructuredBuffer_uint& clusterIndices [[buffer(5)]], constant type_Material& Material [[buffer(6)]], constant type_MaterialExt& MaterialExt [[buffer(7)]], constant type_Object& Object [[buffer(8)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texture2d<float> shadowAtlas [[texture(3)]], texture2d<float> transmissionFramebufferTexture [[texture(4)]], texture2d<float> shadowAtlasOpaque [[texture(5)]], texture2d<float> baseColorTexture [[texture(6)]], texture2d<float> metallicRoughnessTexture [[texture(7)]], texture2d<float> normalTexture [[texture(8)]], texture2d<float> occlusionTexture [[texture(9)]], texture2d<float> emissiveTexture [[texture(10)]], texture2d<float> transmissionTexture [[texture(11)]], texture2d<float> thicknessTexture [[texture(12)]], texture2d<float> diffuseTransmissionTexture [[texture(13)]], texture2d<float> diffuseTransmissionColorTexture [[texture(14)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler clearcoatSampler [[sampler(9)]], sampler sheenSampler [[sampler(10)]], sampler transmissionSampler [[sampler(11)]], sampler diffuseTransmissionSampler [[sampler(12)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _2456;
    do
    {
        float2 _257 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _272 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _257) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _257) + Material.uvTransform[1u].z));
        float4 _274 = (Material.baseColorFactor * _272) * in.in_var_COLOR0;
        float4 _281;
        if (Material.materialFlags.x == 0u)
        {
            float4 _280 = _274;
            _280.w = 1.0;
            _281 = _280;
        }
        else
        {
            _281 = _274;
        }
        float3 _285 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _286 = fast::normalize(_285);
        float3 _287 = fast::normalize(in.in_var_TANGENT);
        float3 _288 = fast::normalize(in.in_var_BINORMAL);
        float3 _289 = fast::normalize(in.in_var_NORMAL);
        float3 _290 = dfdx(in.in_var_WORLD_POSITION);
        float3 _291 = dfdy(in.in_var_WORLD_POSITION);
        float3 _292 = cross(_290, _291);
        float3 _310;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _309;
            if (dot(_292, _292) > 1.0000000031710768509710513471353e-30)
            {
                float3 _301 = fast::normalize(_292);
                float3 _308;
                if (dot(_301, _285) < 0.0)
                {
                    _308 = -_301;
                }
                else
                {
                    _308 = _301;
                }
                _309 = _308;
            }
            else
            {
                _309 = _289;
            }
            _310 = _309;
        }
        else
        {
            _310 = _289;
        }
        float3 _317;
        float3 _318;
        float3 _319;
        if (!gl_FrontFacing)
        {
            _317 = -_288;
            _318 = -_287;
            _319 = -_310;
        }
        else
        {
            _317 = _288;
            _318 = _287;
            _319 = _310;
        }
        float2 _326 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _341 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _326) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _326) + Material.uvTransform[5u].z));
        bool _350;
        if (Material.materialFlags.z != 0u)
        {
            _350 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _350 = false;
        }
        float3 _369;
        if (_350)
        {
            float3 _359 = fast::normalize(((_341.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _369 = fast::normalize(((_318 * _359.x) + (_317 * _359.y)) + (_319 * _359.z));
        }
        else
        {
            _369 = _319;
        }
        float2 _376 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _391 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _376) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _376) + Material.uvTransform[3u].z));
        float2 _407 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _420 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _407) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _407) + MaterialExt.uvTransformExt[21u].z);
        bool _423 = MaterialExt.extFlags.z == 0u;
        float4 _464;
        if (_423)
        {
            _464 = transmissionTexture.sample(transmissionSampler, _420);
        }
        else
        {
            uint _427 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _435;
            if (_427 == 0u)
            {
                _435 = transmissionTexture.sample(clearcoatSampler, _420);
            }
            else
            {
                _435 = float4(0.0);
            }
            float4 _443;
            if (_427 == 1u)
            {
                _443 = transmissionTexture.sample(sheenSampler, _420);
            }
            else
            {
                _443 = _435;
            }
            float4 _451;
            if (_427 == 5u)
            {
                _451 = transmissionTexture.sample(transmissionSampler, _420);
            }
            else
            {
                _451 = _443;
            }
            float4 _459;
            if (_427 == 6u)
            {
                _459 = transmissionTexture.sample(diffuseTransmissionSampler, _420);
            }
            else
            {
                _459 = _451;
            }
            _464 = _459;
        }
        float2 _470 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _483 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _470) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _470) + MaterialExt.uvTransformExt[23u].z);
        float4 _524;
        if (_423)
        {
            _524 = thicknessTexture.sample(transmissionSampler, _483);
        }
        else
        {
            uint _487 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _495;
            if (_487 == 0u)
            {
                _495 = thicknessTexture.sample(clearcoatSampler, _483);
            }
            else
            {
                _495 = float4(0.0);
            }
            float4 _503;
            if (_487 == 1u)
            {
                _503 = thicknessTexture.sample(sheenSampler, _483);
            }
            else
            {
                _503 = _495;
            }
            float4 _511;
            if (_487 == 5u)
            {
                _511 = thicknessTexture.sample(transmissionSampler, _483);
            }
            else
            {
                _511 = _503;
            }
            float4 _519;
            if (_487 == 6u)
            {
                _519 = thicknessTexture.sample(diffuseTransmissionSampler, _483);
            }
            else
            {
                _519 = _511;
            }
            _524 = _519;
        }
        float2 _530 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _543 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _530) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _530) + MaterialExt.uvTransformExt[25u].z);
        float4 _584;
        if (_423)
        {
            _584 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _543);
        }
        else
        {
            uint _547 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _555;
            if (_547 == 0u)
            {
                _555 = diffuseTransmissionTexture.sample(clearcoatSampler, _543);
            }
            else
            {
                _555 = float4(0.0);
            }
            float4 _563;
            if (_547 == 1u)
            {
                _563 = diffuseTransmissionTexture.sample(sheenSampler, _543);
            }
            else
            {
                _563 = _555;
            }
            float4 _571;
            if (_547 == 5u)
            {
                _571 = diffuseTransmissionTexture.sample(transmissionSampler, _543);
            }
            else
            {
                _571 = _563;
            }
            float4 _579;
            if (_547 == 6u)
            {
                _579 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _543);
            }
            else
            {
                _579 = _571;
            }
            _584 = _579;
        }
        float2 _590 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _603 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _590) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _590) + MaterialExt.uvTransformExt[27u].z);
        float4 _644;
        if (_423)
        {
            _644 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _603);
        }
        else
        {
            uint _607 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _615;
            if (_607 == 0u)
            {
                _615 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _603);
            }
            else
            {
                _615 = float4(0.0);
            }
            float4 _623;
            if (_607 == 1u)
            {
                _623 = diffuseTransmissionColorTexture.sample(sheenSampler, _603);
            }
            else
            {
                _623 = _615;
            }
            float4 _631;
            if (_607 == 5u)
            {
                _631 = diffuseTransmissionColorTexture.sample(transmissionSampler, _603);
            }
            else
            {
                _631 = _623;
            }
            float4 _639;
            if (_607 == 6u)
            {
                _639 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _603);
            }
            else
            {
                _639 = _631;
            }
            _644 = _639;
        }
        float2 _651 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _666 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _651) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _651) + Material.uvTransform[7u].z));
        float _683;
        float3 _684;
        if (Material.materialFlags2.x != 0u)
        {
            _683 = Material.extParams0.y;
            _684 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _683 = 1.5;
            _684 = float3(0.039999999105930328369140625);
        }
        bool _686 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _708;
        float _709;
        if (_686)
        {
            float _699;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _699 = MaterialExt.transmission.x * _464.x;
            }
            else
            {
                _699 = MaterialExt.transmission.x;
            }
            float _707;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _707 = MaterialExt.transmission.y;
            }
            else
            {
                _707 = 0.0;
            }
            _708 = _699;
            _709 = _707;
        }
        else
        {
            _708 = 0.0;
            _709 = 0.0;
        }
        bool _711 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _730;
        float3 _731;
        float _732;
        if (_711)
        {
            float _729;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _729 = MaterialExt.transmission.z * _524.y;
            }
            else
            {
                _729 = MaterialExt.transmission.z;
            }
            _730 = _729;
            _731 = MaterialExt.attenuation.xyz;
            _732 = MaterialExt.transmission.w;
        }
        else
        {
            _730 = 0.0;
            _731 = float3(0.0);
            _732 = 0.0;
        }
        bool _734 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _789;
        float _790;
        float3 _791;
        if (_734)
        {
            float _750;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _750 = MaterialExt.diffuseTransmission.w * _584.w;
            }
            else
            {
                _750 = MaterialExt.diffuseTransmission.w;
            }
            float3 _757;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _757 = MaterialExt.diffuseTransmission.xyz * _644.xyz;
            }
            else
            {
                _757 = MaterialExt.diffuseTransmission.xyz;
            }
            float _788;
            if (_711)
            {
                _788 = (_730 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _788 = 1.0;
            }
            _789 = _750;
            _790 = _788;
            _791 = _757;
        }
        else
        {
            _789 = 0.0;
            _790 = 1.0;
            _791 = float3(0.0);
        }
        float _792 = fast::clamp(fast::clamp(Material.pbrParams.y * _391.y, 0.0, 1.0), 0.0, 1.0);
        float _794 = _792 * _792;
        float3x3 _805 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _808 = irradianceEnvTexture.sample(envSampler, (_369 * _805));
        float3 _813 = (_808.xyz * Frame.iblParams.y) * _281.xyz;
        float3 _844;
        if (_734)
        {
            float4 _821 = irradianceEnvTexture.sample(envSampler, ((-_369) * _805));
            float3 _824 = (_821.xyz * Frame.iblParams.y) * _791;
            float3 _841;
            if (_711)
            {
                float3 _840;
                do
                {
                    if (_732 == 0.0)
                    {
                        _840 = _824;
                        break;
                    }
                    if (_790 == 0.0)
                    {
                        _840 = _824;
                        break;
                    }
                    _840 = powr(_731, float3(precise::min(_790 / _732, 3.0000000054977557577780399428115e+38))) * _824;
                    break;
                } while(false);
                _841 = _840;
            }
            else
            {
                _841 = _824;
            }
            _844 = mix(_813, _841, float3(_789));
        }
        else
        {
            _844 = _813;
        }
        float3 _1318;
        if (_686)
        {
            float3 _1284;
            float _1285;
            if (_709 != 0.0)
            {
                float _975 = ((_683 - 1.0) * 0.02500000037252902984619140625) * _709;
                float _976 = _683 - _975;
                float _977 = _683 + _975;
                float3 _978 = -_286;
                float3 _979 = fast::normalize(_369);
                float3 _981 = refract(_978, _979, 1.0 / _976);
                float3 _982 = -_979;
                float _983 = dot(_981, _981);
                bool _988;
                if (_983 > 0.0)
                {
                    _988 = _983 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _988 = false;
                }
                float3 _992;
                if (_988)
                {
                    _992 = fast::normalize(_981);
                }
                else
                {
                    _992 = _982;
                }
                float _1035;
                float _1036;
                bool _1043;
                float3 _1008 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1018 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_992 * _730) * _1008), 1.0);
                float2 _1022 = _1018.xy / float2(_1018.w);
                float2 _1029 = float2((_1022.x * 0.5) + 0.5, 0.5 - (_1022.y * 0.5));
                float3 _1096;
                do
                {
                    _1035 = float(Frame.frameFlags.z & 65535u);
                    _1036 = log2(_1035);
                    float _1041 = _1036 * (_792 * fast::clamp((_976 * 2.0) - 2.0, 0.0, 1.0));
                    _1043 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_1043)
                    {
                        _1096 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1029, level(_1041)).xyz;
                        break;
                    }
                    float _1052 = exp2(_1041) - 1.0;
                    if (_1052 < 0.5)
                    {
                        _1096 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1029, level(0.0)).xyz;
                        break;
                    }
                    float _1062 = (0.5 * _1052) / _1035;
                    float _1065 = -_1062;
                    _1096 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1029 + float2(_1065)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1029 + float2(_1062, _1065)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1029 + float2(_1065, _1062)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1029 + float2(_1062)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1099 = refract(_978, _979, 1.0 / _683);
                float _1100 = dot(_1099, _1099);
                bool _1105;
                if (_1100 > 0.0)
                {
                    _1105 = _1100 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1105 = false;
                }
                float3 _1109;
                if (_1105)
                {
                    _1109 = fast::normalize(_1099);
                }
                else
                {
                    _1109 = _982;
                }
                float4 _1117 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1109 * _730) * _1008), 1.0);
                float2 _1121 = _1117.xy / float2(_1117.w);
                float2 _1128 = float2((_1121.x * 0.5) + 0.5, 0.5 - (_1121.y * 0.5));
                float3 _1188;
                do
                {
                    float _1135 = _1036 * (_792 * fast::clamp((_683 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1043)
                    {
                        _1188 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1128, level(_1135)).xyz;
                        break;
                    }
                    float _1144 = exp2(_1135) - 1.0;
                    if (_1144 < 0.5)
                    {
                        _1188 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1128, level(0.0)).xyz;
                        break;
                    }
                    float _1154 = (0.5 * _1144) / _1035;
                    float _1157 = -_1154;
                    _1188 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1128 + float2(_1157)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1128 + float2(_1154, _1157)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1128 + float2(_1157, _1154)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1128 + float2(_1154)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1191 = refract(_978, _979, 1.0 / _977);
                float _1192 = dot(_1191, _1191);
                bool _1197;
                if (_1192 > 0.0)
                {
                    _1197 = _1192 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1197 = false;
                }
                float3 _1201;
                if (_1197)
                {
                    _1201 = fast::normalize(_1191);
                }
                else
                {
                    _1201 = _982;
                }
                float3 _1203 = (_1201 * _730) * _1008;
                float4 _1210 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1203, 1.0);
                float2 _1214 = _1210.xy / float2(_1210.w);
                float2 _1221 = float2((_1214.x * 0.5) + 0.5, 0.5 - (_1214.y * 0.5));
                float3 _1281;
                do
                {
                    float _1228 = _1036 * (_792 * fast::clamp((_977 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1043)
                    {
                        _1281 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1221, level(_1228)).xyz;
                        break;
                    }
                    float _1237 = exp2(_1228) - 1.0;
                    if (_1237 < 0.5)
                    {
                        _1281 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1221, level(0.0)).xyz;
                        break;
                    }
                    float _1247 = (0.5 * _1237) / _1035;
                    float _1250 = -_1247;
                    _1281 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1221 + float2(_1250)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1221 + float2(_1247, _1250)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1221 + float2(_1250, _1247)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1221 + float2(_1247)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1284 = float3(_1096.x, _1188.y, _1281.z);
                _1285 = length(_1203);
            }
            else
            {
                float3 _854 = fast::normalize(_369);
                float3 _856 = refract(-_286, _854, 1.0 / _683);
                float _858 = dot(_856, _856);
                bool _863;
                if (_858 > 0.0)
                {
                    _863 = _858 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _863 = false;
                }
                float3 _867;
                if (_863)
                {
                    _867 = fast::normalize(_856);
                }
                else
                {
                    _867 = -_854;
                }
                float3 _885 = (_867 * _730) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _894 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _885, 1.0);
                float2 _898 = _894.xy / float2(_894.w);
                float2 _905 = float2((_898.x * 0.5) + 0.5, 0.5 - (_898.y * 0.5));
                float3 _972;
                do
                {
                    float _911 = float(Frame.frameFlags.z & 65535u);
                    float _917 = log2(_911) * (_792 * fast::clamp((_683 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _972 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _905, level(_917)).xyz;
                        break;
                    }
                    float _928 = exp2(_917) - 1.0;
                    if (_928 < 0.5)
                    {
                        _972 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _905, level(0.0)).xyz;
                        break;
                    }
                    float _938 = (0.5 * _928) / _911;
                    float _941 = -_938;
                    _972 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_905 + float2(_941)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_905 + float2(_938, _941)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_905 + float2(_941, _938)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_905 + float2(_938)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1284 = _972;
                _1285 = length(_885);
            }
            float3 _1299;
            do
            {
                if (_732 == 0.0)
                {
                    _1299 = _1284;
                    break;
                }
                if (_1285 == 0.0)
                {
                    _1299 = _1284;
                    break;
                }
                _1299 = powr(_731, float3(precise::min(_1285 / _732, 3.0000000054977557577780399428115e+38))) * _1284;
                break;
            } while(false);
            float4 _1307 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(fast::clamp(dot(_369, _286), 0.0, 1.0), _792), float2(0.0), float2(1.0)), level(0.0));
            _1318 = mix(_844, ((float3(1.0) - ((_684 * _1307.x) + (float3(1.0) * _1307.y))) * _1299) * _281.xyz, float3(_708));
        }
        else
        {
            _1318 = _844;
        }
        float _1320 = fast::clamp(dot(_369, _286), 0.0, 1.0);
        float2 _1322 = fast::clamp(float2(_1320, _792), float2(0.0), float2(1.0));
        float4 _1326 = brdfLutTexture.sample(brdfLutSampler, _1322);
        float3 _1328 = float3(1.0 - _792);
        float _1332 = powr(1.0 - _1320, 5.0);
        float _1335 = _1326.x;
        float _1337 = _1326.y;
        float3 _1340 = (((_281.xyz + ((precise::max(_1328, _281.xyz) - _281.xyz) * _1332)) * _1335) + float3(_1337)) * 1.0;
        float _1342 = 1.0 - (_1335 + _1337);
        float3 _1343 = float3(1.0) - _281.xyz;
        float3 _1346 = (_281.xyz + (_1343 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _1356 = brdfLutTexture.sample(brdfLutSampler, _1322);
        float _1361 = _1356.x;
        float _1363 = _1356.y;
        float3 _1366 = (((_684 + ((precise::max(_1328, _684) - _684) * _1332)) * _1361) + float3(_1363)) * 1.0;
        float _1368 = 1.0 - (_1361 + _1363);
        float3 _1369 = float3(1.0) - _684;
        float3 _1372 = (_684 + (_1369 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1383 = -_286;
        float3 _1393 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(_1383, _369)) * _805), level(_792 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float3 _1396 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _391.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1404 = (mix(mix(_1318, _1393, _1366 + (((_1366 * _1368) * _1372) / (float3(1.0) - (_1372 * _1368)))), (_1340 + (((_1340 * _1342) * _1346) / (float3(1.0) - (_1346 * _1342)))) * _1393, _1396) * 1.0) * (1.0 + (Material.pbrParams.w * (_666.x - 1.0)));
        float3 _2321;
        if (Lights.lightInfo.x != 0u)
        {
            bool _1416 = (Frame.featureFlags.x & 4u) != 0u;
            uint2 _1460;
            if (_1416)
            {
                uint2 _1434 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                _1460 = clusterCells._m0[_1434.x + (Frame.clusterDim.x * (_1434.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
            }
            else
            {
                _1460 = uint2(0u, min(Lights.lightInfo.x, 64u));
            }
            float3 _1462;
            _1462 = float3(0.0);
            float3 _1463;
            for (uint _1465 = 0u; _1465 < _1460.y; _1462 = _1463, _1465++)
            {
                uint _1472 = _1460.x + _1465;
                float4 _1502;
                float4 _1503;
                float4 _1504;
                float4 _1505;
                if (_1416)
                {
                    uint _1490 = 4u * clusterIndices._m0[_1472];
                    _1502 = clusterLights._m0[_1490];
                    _1503 = clusterLights._m0[_1490 + 1u];
                    _1504 = clusterLights._m0[_1490 + 2u];
                    _1505 = clusterLights._m0[_1490 + 3u];
                }
                else
                {
                    uint _1476 = 4u * _1472;
                    _1502 = Lights.lights[_1476];
                    _1503 = Lights.lights[_1476 + 1u];
                    _1504 = Lights.lights[_1476 + 2u];
                    _1505 = Lights.lights[_1476 + 3u];
                }
                uint _1507 = uint(_1505.y);
                bool _1508 = _1507 != 0u;
                float3 _1516;
                if (_1508)
                {
                    _1516 = _1504.xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1516 = -_1502.xyz;
                }
                float3 _1517 = fast::normalize(_1516);
                float _1519 = fast::clamp(dot(_369, _1517), 0.0, 1.0);
                float _1539;
                if (_1508)
                {
                    float _1523 = length(_1516);
                    float _1538;
                    do
                    {
                        if (_1502.w <= 0.0)
                        {
                            _1538 = 1.0 / powr(_1523, 2.0);
                            break;
                        }
                        _1538 = precise::max(precise::min(1.0 - powr(_1523 / _1502.w, 4.0), 1.0), 0.0) / powr(_1523, 2.0);
                        break;
                    } while(false);
                    _1539 = _1538;
                }
                else
                {
                    _1539 = 1.0;
                }
                bool _1540 = _1507 == 2u;
                float _1563;
                if (_1540)
                {
                    float _1562;
                    do
                    {
                        float _1551 = dot(fast::normalize(_1502.xyz), fast::normalize(-_1516));
                        if (_1551 > _1505.x)
                        {
                            if (_1551 < _1504.w)
                            {
                                float _1560 = (_1551 - _1505.x) / (_1504.w - _1505.x);
                                _1562 = _1560 * _1560;
                                break;
                            }
                            _1562 = 1.0;
                            break;
                        }
                        _1562 = 0.0;
                        break;
                    } while(false);
                    _1563 = _1562;
                }
                else
                {
                    _1563 = 1.0;
                }
                float3 _1568 = _1503.xyz * ((_1539 * _1563) * _1503.w);
                uint _1572 = uint(precise::max(_1505.z, 0.0));
                uint _1575 = uint(precise::max(_1505.w, 1.0));
                bool _1576 = _1505.z >= 0.0;
                bool _1577 = _1507 == 0u;
                uint _1643;
                bool _1644;
                if (_1577)
                {
                    float _1618 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _1620;
                    bool _1623;
                    _1620 = _1572;
                    _1623 = false;
                    bool _1624;
                    uint _1621;
                    for (uint _1625 = 0u; _1625 < _1575; _1620 = _1621, _1623 = _1624, _1625++)
                    {
                        bool _1630 = !_1623;
                        bool _1637;
                        if (_1630)
                        {
                            _1637 = _1618 <= Shadows.shadowRects[_1572 + _1625].w;
                        }
                        else
                        {
                            _1637 = false;
                        }
                        if (_1637)
                        {
                            _1621 = _1572 + _1625;
                        }
                        else
                        {
                            _1621 = _1620;
                        }
                        _1624 = _1630 ? _1637 : true;
                    }
                    _1643 = _1620;
                    _1644 = _1576 ? _1623 : false;
                }
                else
                {
                    uint _1613;
                    if (_1507 == 1u)
                    {
                        float3 _1584 = in.in_var_WORLD_POSITION - _1504.xyz;
                        float3 _1585 = abs(_1584);
                        float _1595 = _1585.x;
                        float _1596 = _1585.y;
                        bool _1602;
                        if (_1595 >= _1596)
                        {
                            _1602 = _1595 >= _1585.z;
                        }
                        else
                        {
                            _1602 = false;
                        }
                        uint _1609;
                        if (_1602)
                        {
                            _1609 = (_1584.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _1609 = (_1596 >= _1585.z) ? ((_1584.y >= 0.0) ? 2u : 3u) : ((_1584.z >= 0.0) ? 4u : 5u);
                        }
                        _1613 = _1572 + min(_1609, (_1575 - 1u));
                    }
                    else
                    {
                        _1613 = _1572;
                    }
                    _1643 = _1613;
                    _1644 = _1576;
                }
                float _1813;
                if (_1644)
                {
                    bool _1652 = Shadows.shadowParams[_1643].y > 0.5;
                    float _1662;
                    if (_1652)
                    {
                        _1662 = Shadows.shadowParams[_1643].x * precise::max(length(in.in_var_WORLD_POSITION - _1504.xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _1662 = Shadows.shadowParams[_1643].x;
                    }
                    float4 _1674 = Shadows.shadowMatrices[_1643] * float4(in.in_var_WORLD_POSITION + (_319 * (Lights.shadowInfo.x * _1662)), 1.0);
                    float _1676 = _1674.w;
                    float3 _1680 = _1674.xyz / float3(precise::max(abs(_1676), 9.9999996826552253889678874634872e-21));
                    bool _1686;
                    if (_1676 > 0.0)
                    {
                        _1686 = _1680.z >= 0.0;
                    }
                    else
                    {
                        _1686 = false;
                    }
                    bool _1691;
                    if (_1686)
                    {
                        _1691 = _1680.z <= 1.0;
                    }
                    else
                    {
                        _1691 = false;
                    }
                    bool _1697;
                    if (_1691)
                    {
                        _1697 = abs(_1680.x) <= 1.0;
                    }
                    else
                    {
                        _1697 = false;
                    }
                    bool _1703;
                    if (_1697)
                    {
                        _1703 = abs(_1680.y) <= 1.0;
                    }
                    else
                    {
                        _1703 = false;
                    }
                    float _1705 = fast::clamp(_1680.z, 0.0, 1.0);
                    float _1723;
                    do
                    {
                        if (_1652)
                        {
                            float _1712 = Shadows.shadowParams[_1643].z - Shadows.shadowParams[_1643].w;
                            _1723 = ((Shadows.shadowParams[_1643].z * Shadows.shadowParams[_1643].w) / _1712) / (_1705 + (Shadows.shadowParams[_1643].w / _1712));
                            break;
                        }
                        _1723 = Shadows.shadowParams[_1643].z + (_1705 * (Shadows.shadowParams[_1643].w - Shadows.shadowParams[_1643].z));
                        break;
                    } while(false);
                    float _1727 = _1723 - (Lights.shadowInfo.y * _1662);
                    int2 _1741 = int2(Shadows.shadowRects[_1643].xy);
                    int2 _1745 = (_1741 + int2(Shadows.shadowRects[_1643].zz)) - int2(1);
                    int2 _1748 = clamp(int2(floor(Shadows.shadowRects[_1643].xy + (float2(fast::clamp((_1680.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1680.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1643].z))), _1741, _1745);
                    int _1752 = int(Lights.lightInfo.z != 0u);
                    int _1753 = -_1752;
                    float _1755;
                    float _1758;
                    _1755 = 0.0;
                    _1758 = 0.0;
                    float _1756;
                    float _1759;
                    for (int _1760 = _1753; _1760 <= _1752; _1755 = _1756, _1758 = _1759, _1760++)
                    {
                        _1756 = _1755;
                        _1759 = _1758;
                        float _1766;
                        float _1768;
                        for (int _1769 = _1753; _1769 <= _1752; _1756 = _1766, _1759 = _1768, _1769++)
                        {
                            float4 _1786 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1748 + int2(_1769, _1760), _1741, _1745)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _1787 = _1786.x;
                            float _1805;
                            do
                            {
                                if (_1652)
                                {
                                    float _1794 = Shadows.shadowParams[_1643].z - Shadows.shadowParams[_1643].w;
                                    _1805 = ((Shadows.shadowParams[_1643].z * Shadows.shadowParams[_1643].w) / _1794) / (_1787 + (Shadows.shadowParams[_1643].w / _1794));
                                    break;
                                }
                                _1805 = Shadows.shadowParams[_1643].z + (_1787 * (Shadows.shadowParams[_1643].w - Shadows.shadowParams[_1643].z));
                                break;
                            } while(false);
                            _1768 = _1759 + float(_1805 >= _1727);
                            _1766 = _1756 + 1.0;
                        }
                    }
                    float _1812;
                    if (_1703)
                    {
                        _1812 = _1758 / _1755;
                    }
                    else
                    {
                        _1812 = 1.0;
                    }
                    _1813 = _1812;
                }
                else
                {
                    _1813 = 1.0;
                }
                float _2061;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _1824;
                    if (dot(_319, _1517) < 0.0)
                    {
                        _1824 = -_319;
                    }
                    else
                    {
                        _1824 = _319;
                    }
                    uint _1890;
                    bool _1891;
                    if (_1577)
                    {
                        float _1865 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1867;
                        bool _1870;
                        _1867 = _1572;
                        _1870 = false;
                        bool _1871;
                        uint _1868;
                        for (uint _1872 = 0u; _1872 < _1575; _1867 = _1868, _1870 = _1871, _1872++)
                        {
                            bool _1877 = !_1870;
                            bool _1884;
                            if (_1877)
                            {
                                _1884 = _1865 <= Shadows.shadowRects[_1572 + _1872].w;
                            }
                            else
                            {
                                _1884 = false;
                            }
                            if (_1884)
                            {
                                _1868 = _1572 + _1872;
                            }
                            else
                            {
                                _1868 = _1867;
                            }
                            _1871 = _1877 ? _1884 : true;
                        }
                        _1890 = _1867;
                        _1891 = _1576 ? _1870 : false;
                    }
                    else
                    {
                        uint _1860;
                        if (_1507 == 1u)
                        {
                            float3 _1831 = in.in_var_WORLD_POSITION - _1504.xyz;
                            float3 _1832 = abs(_1831);
                            float _1842 = _1832.x;
                            float _1843 = _1832.y;
                            bool _1849;
                            if (_1842 >= _1843)
                            {
                                _1849 = _1842 >= _1832.z;
                            }
                            else
                            {
                                _1849 = false;
                            }
                            uint _1856;
                            if (_1849)
                            {
                                _1856 = (_1831.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1856 = (_1843 >= _1832.z) ? ((_1831.y >= 0.0) ? 2u : 3u) : ((_1831.z >= 0.0) ? 4u : 5u);
                            }
                            _1860 = _1572 + min(_1856, (_1575 - 1u));
                        }
                        else
                        {
                            _1860 = _1572;
                        }
                        _1890 = _1860;
                        _1891 = _1576;
                    }
                    float _2060;
                    if (_1891)
                    {
                        bool _1899 = Shadows.shadowParams[_1890].y > 0.5;
                        float _1909;
                        if (_1899)
                        {
                            _1909 = Shadows.shadowParams[_1890].x * precise::max(length(in.in_var_WORLD_POSITION - _1504.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1909 = Shadows.shadowParams[_1890].x;
                        }
                        float4 _1921 = Shadows.shadowMatrices[_1890] * float4(in.in_var_WORLD_POSITION + (_1824 * (Lights.shadowInfo.x * _1909)), 1.0);
                        float _1923 = _1921.w;
                        float3 _1927 = _1921.xyz / float3(precise::max(abs(_1923), 9.9999996826552253889678874634872e-21));
                        bool _1933;
                        if (_1923 > 0.0)
                        {
                            _1933 = _1927.z >= 0.0;
                        }
                        else
                        {
                            _1933 = false;
                        }
                        bool _1938;
                        if (_1933)
                        {
                            _1938 = _1927.z <= 1.0;
                        }
                        else
                        {
                            _1938 = false;
                        }
                        bool _1944;
                        if (_1938)
                        {
                            _1944 = abs(_1927.x) <= 1.0;
                        }
                        else
                        {
                            _1944 = false;
                        }
                        bool _1950;
                        if (_1944)
                        {
                            _1950 = abs(_1927.y) <= 1.0;
                        }
                        else
                        {
                            _1950 = false;
                        }
                        float _1952 = fast::clamp(_1927.z, 0.0, 1.0);
                        float _1970;
                        do
                        {
                            if (_1899)
                            {
                                float _1959 = Shadows.shadowParams[_1890].z - Shadows.shadowParams[_1890].w;
                                _1970 = ((Shadows.shadowParams[_1890].z * Shadows.shadowParams[_1890].w) / _1959) / (_1952 + (Shadows.shadowParams[_1890].w / _1959));
                                break;
                            }
                            _1970 = Shadows.shadowParams[_1890].z + (_1952 * (Shadows.shadowParams[_1890].w - Shadows.shadowParams[_1890].z));
                            break;
                        } while(false);
                        float _1974 = _1970 - (Lights.shadowInfo.y * _1909);
                        int2 _1988 = int2(Shadows.shadowRects[_1890].xy);
                        int2 _1992 = (_1988 + int2(Shadows.shadowRects[_1890].zz)) - int2(1);
                        int2 _1995 = clamp(int2(floor(Shadows.shadowRects[_1890].xy + (float2(fast::clamp((_1927.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1927.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1890].z))), _1988, _1992);
                        int _1999 = int(Lights.lightInfo.z != 0u);
                        int _2000 = -_1999;
                        float _2002;
                        float _2005;
                        _2002 = 0.0;
                        _2005 = 0.0;
                        float _2003;
                        float _2006;
                        for (int _2007 = _2000; _2007 <= _1999; _2002 = _2003, _2005 = _2006, _2007++)
                        {
                            _2003 = _2002;
                            _2006 = _2005;
                            float _2013;
                            float _2015;
                            for (int _2016 = _2000; _2016 <= _1999; _2003 = _2013, _2006 = _2015, _2016++)
                            {
                                float4 _2033 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_1995 + int2(_2016, _2007), _1988, _1992)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _2034 = _2033.x;
                                float _2052;
                                do
                                {
                                    if (_1899)
                                    {
                                        float _2041 = Shadows.shadowParams[_1890].z - Shadows.shadowParams[_1890].w;
                                        _2052 = ((Shadows.shadowParams[_1890].z * Shadows.shadowParams[_1890].w) / _2041) / (_2034 + (Shadows.shadowParams[_1890].w / _2041));
                                        break;
                                    }
                                    _2052 = Shadows.shadowParams[_1890].z + (_2034 * (Shadows.shadowParams[_1890].w - Shadows.shadowParams[_1890].z));
                                    break;
                                } while(false);
                                _2015 = _2006 + float(_2052 >= _1974);
                                _2013 = _2003 + 1.0;
                            }
                        }
                        float _2059;
                        if (_1950)
                        {
                            _2059 = _2005 / _2002;
                        }
                        else
                        {
                            _2059 = 1.0;
                        }
                        _2060 = _2059;
                    }
                    else
                    {
                        _2060 = 1.0;
                    }
                    _2061 = _2060;
                }
                else
                {
                    _2061 = _1813;
                }
                float3 _2062 = _1568 * _2061;
                float3 _2063 = _1568 * _1813;
                float3 _2066 = (_2063 * _1519) * (_281.xyz * float3(0.3183098733425140380859375));
                float3 _2094;
                if (_734)
                {
                    float3 _2074 = (_2062 * fast::clamp(dot(-_369, _1517), 0.0, 1.0)) * (_791 * float3(0.3183098733425140380859375));
                    float3 _2091;
                    if (_711)
                    {
                        float3 _2090;
                        do
                        {
                            if (_732 == 0.0)
                            {
                                _2090 = _2074;
                                break;
                            }
                            if (_790 == 0.0)
                            {
                                _2090 = _2074;
                                break;
                            }
                            _2090 = powr(_731, float3(precise::min(_790 / _732, 3.0000000054977557577780399428115e+38))) * _2074;
                            break;
                        } while(false);
                        _2091 = _2090;
                    }
                    else
                    {
                        _2091 = _2074;
                    }
                    _2094 = mix(_2066, _2091, float3(_789));
                }
                else
                {
                    _2094 = _2066;
                }
                float3 _2260;
                float3 _2261;
                if (_686)
                {
                    float3 _2099 = fast::normalize(_369);
                    float3 _2101 = refract(_1383, _2099, 1.0 / _683);
                    float _2103 = dot(_2101, _2101);
                    bool _2108;
                    if (_2103 > 0.0)
                    {
                        _2108 = _2103 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _2108 = false;
                    }
                    float3 _2112;
                    if (_2108)
                    {
                        _2112 = fast::normalize(_2101);
                    }
                    else
                    {
                        _2112 = -_2099;
                    }
                    float3 _2130 = (_2112 * _730) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _2131 = _1516 - _2130;
                    float _2137 = precise::max(_794 * fast::clamp((_683 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _2138 = fast::normalize(_286);
                    float3 _2139 = fast::normalize(fast::normalize(_2131));
                    float3 _2145 = fast::normalize(_2139 + ((_2099 * 2.0) * dot(-_2139, _2099)));
                    float3 _2147 = fast::normalize(_2145 + _2138);
                    float _2149 = fast::clamp(dot(_2099, _2147), 0.0, 1.0);
                    float _2150 = _2137 * _2137;
                    float _2154 = ((_2149 * _2149) * (_2150 - 1.0)) + 1.0;
                    float _2166 = fast::clamp(dot(_2099, _2145), 0.0, 1.0);
                    float _2168 = fast::clamp(dot(_2099, _2138), 0.0, 1.0);
                    float _2187;
                    do
                    {
                        float _2172 = 1.0 - _2150;
                        float _2182 = (_2166 * sqrt(((_2168 * _2168) * _2172) + _2150)) + (_2168 * sqrt(((_2166 * _2166) * _2172) + _2150));
                        if (_2182 > 0.0)
                        {
                            _2187 = 0.5 / _2182;
                            break;
                        }
                        _2187 = 0.0;
                        break;
                    } while(false);
                    float3 _2192 = _2062 * ((((float3(1.0) - (_684 + (_1369 * powr(fast::clamp(1.0 - fast::clamp(dot(_2138, _2147), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _281.xyz) * (_2150 / ((3.1415927410125732421875 * _2154) * _2154))) * _2187);
                    float3 _2210;
                    if (_711)
                    {
                        float _2195 = length(_2130);
                        float3 _2209;
                        do
                        {
                            if (_732 == 0.0)
                            {
                                _2209 = _2192;
                                break;
                            }
                            if (_2195 == 0.0)
                            {
                                _2209 = _2192;
                                break;
                            }
                            _2209 = powr(_731, float3(precise::min(_2195 / _732, 3.0000000054977557577780399428115e+38))) * _2192;
                            break;
                        } while(false);
                        _2210 = _2209;
                    }
                    else
                    {
                        _2210 = _2192;
                    }
                    float _2232;
                    if (_1508)
                    {
                        float _2216 = length(_2131);
                        float _2231;
                        do
                        {
                            if (_1502.w <= 0.0)
                            {
                                _2231 = 1.0 / powr(_2216, 2.0);
                                break;
                            }
                            _2231 = precise::max(precise::min(1.0 - powr(_2216 / _1502.w, 4.0), 1.0), 0.0) / powr(_2216, 2.0);
                            break;
                        } while(false);
                        _2232 = _2231;
                    }
                    else
                    {
                        _2232 = 1.0;
                    }
                    float _2255;
                    if (_1540)
                    {
                        float _2254;
                        do
                        {
                            float _2243 = dot(fast::normalize(_1502.xyz), fast::normalize(-_2131));
                            if (_2243 > _1505.x)
                            {
                                if (_2243 < _1504.w)
                                {
                                    float _2252 = (_2243 - _1505.x) / (_1504.w - _1505.x);
                                    _2254 = _2252 * _2252;
                                    break;
                                }
                                _2254 = 1.0;
                                break;
                            }
                            _2254 = 0.0;
                            break;
                        } while(false);
                        _2255 = _2254;
                    }
                    else
                    {
                        _2255 = 1.0;
                    }
                    _2260 = mix(_2094, _2210, float3(_708));
                    _2261 = (_1503.xyz * ((_2232 * _2255) * _1503.w)) * _1813;
                }
                else
                {
                    _2260 = _2094;
                    _2261 = _2063;
                }
                float3 _2263 = fast::normalize(_1517 + _286);
                float _2265 = fast::clamp(dot(_369, _2263), 0.0, 1.0);
                float3 _2268 = _684 * 1.0;
                float _2273 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_286, _2263), 0.0, 1.0)), 0.0, 1.0), 5.0);
                float3 _2315;
                if (Lights.lightInfo.y != 0u)
                {
                    float _2287;
                    float _2284 = precise::max(_794, 0.00202500005252659320831298828125);
                    float _2304;
                    do
                    {
                        _2287 = _2284 * _2284;
                        float _2289 = 1.0 - _2287;
                        float _2299 = (_1519 * sqrt(((_1320 * _1320) * _2289) + _2287)) + (_1320 * sqrt(((_1519 * _1519) * _2289) + _2287));
                        if (_2299 > 0.0)
                        {
                            _2304 = 0.5 / _2299;
                            break;
                        }
                        _2304 = 0.0;
                        break;
                    } while(false);
                    float _2308 = ((_2265 * _2265) * (_2287 - 1.0)) + 1.0;
                    _2315 = (_2261 * _1519) * float3(_2304 * (_2287 / ((3.1415927410125732421875 * _2308) * _2308)));
                }
                else
                {
                    _2315 = float3(0.0);
                }
                _1463 = _1462 + (mix(mix(_2260, _2315, _2268 + ((float3(1.0) - _2268) * _2273)), (_281.xyz + (_1343 * _2273)) * _2315, _1396) * 1.0);
            }
            _2321 = _1404 + _1462;
        }
        else
        {
            _2321 = _1404;
        }
        float2 _2328 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2343 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2328) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2328) + Material.uvTransform[9u].z));
        float3 _2351 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2343.xyz;
        float3 _2358;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2358 = _2351 + _281.xyz;
        }
        else
        {
            _2358 = _2351 + _2321;
        }
        float4 _2369;
        if (Material.materialFlags.x == 1u)
        {
            if (_281.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2368;
            _2368.w = 1.0;
            _2369 = _2368;
        }
        else
        {
            _2369 = _281;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _2456 = float4(_2358, _2369.w);
            break;
        }
        float3 _2386 = _2358 * Frame.iblParams.x;
        float3 _2445;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2444;
            do
            {
                float _2412 = precise::min(_2386.x, precise::min(_2386.y, _2386.z));
                float _2420;
                if (_2412 < 0.07999999821186065673828125)
                {
                    _2420 = _2412 - ((6.25 * _2412) * _2412);
                }
                else
                {
                    _2420 = 0.039999999105930328369140625;
                }
                float3 _2422 = _2386 - float3(_2420);
                float _2427 = precise::max(_2422.x, precise::max(_2422.y, _2422.z));
                if (_2427 < 0.7599999904632568359375)
                {
                    _2444 = _2422;
                    break;
                }
                float _2433 = 1.0 - (0.0576000027358531951904296875 / (_2427 + (-0.519999980926513671875)));
                _2444 = mix(_2422 * (_2433 / _2427), float3(1.0) * _2433, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2427 - _2433)) + 1.0))));
                break;
            } while(false);
            _2445 = _2444;
        }
        else
        {
            float3 _2405;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2394 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2386;
                _2405 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2394 * (_2394 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2394 * ((_2394 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _2405 = _2386;
            }
            _2445 = _2405;
        }
        float3 _2450;
        if (Frame.frameFlags.x != 0u)
        {
            _2450 = powr(_2445, float3(0.454545438289642333984375));
        }
        else
        {
            _2450 = _2445;
        }
        _2456 = float4(_2450, _2369.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _2456;
    return out;
}

