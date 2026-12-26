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

constant float4 _235 = {};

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
    float4 _2617;
    do
    {
        float2 _258 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _273 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _258) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _258) + Material.uvTransform[1u].z));
        float4 _275 = (Material.baseColorFactor * _273) * in.in_var_COLOR0;
        float4 _282;
        if (Material.materialFlags.x == 0u)
        {
            float4 _281 = _275;
            _281.w = 1.0;
            _282 = _281;
        }
        else
        {
            _282 = _275;
        }
        float3 _286 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _287 = fast::normalize(_286);
        float3 _288 = fast::normalize(in.in_var_TANGENT);
        float3 _289 = fast::normalize(in.in_var_BINORMAL);
        float3 _290 = fast::normalize(in.in_var_NORMAL);
        float3 _291 = dfdx(in.in_var_WORLD_POSITION);
        float3 _292 = dfdy(in.in_var_WORLD_POSITION);
        float3 _293 = cross(_291, _292);
        float3 _311;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _310;
            if (dot(_293, _293) > 1.0000000031710768509710513471353e-30)
            {
                float3 _302 = fast::normalize(_293);
                float3 _309;
                if (dot(_302, _286) < 0.0)
                {
                    _309 = -_302;
                }
                else
                {
                    _309 = _302;
                }
                _310 = _309;
            }
            else
            {
                _310 = _290;
            }
            _311 = _310;
        }
        else
        {
            _311 = _290;
        }
        float3 _318;
        float3 _319;
        float3 _320;
        if (!gl_FrontFacing)
        {
            _318 = -_289;
            _319 = -_288;
            _320 = -_311;
        }
        else
        {
            _318 = _289;
            _319 = _288;
            _320 = _311;
        }
        float2 _327 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _342 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _327) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _327) + Material.uvTransform[5u].z));
        bool _351;
        if (Material.materialFlags.z != 0u)
        {
            _351 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _351 = false;
        }
        float3 _370;
        if (_351)
        {
            float3 _360 = fast::normalize(((_342.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _370 = fast::normalize(((_319 * _360.x) + (_318 * _360.y)) + (_320 * _360.z));
        }
        else
        {
            _370 = _320;
        }
        float2 _377 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _392 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _377) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _377) + Material.uvTransform[3u].z));
        float2 _408 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _421 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _408) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _408) + MaterialExt.uvTransformExt[21u].z);
        bool _424 = MaterialExt.extFlags.z == 0u;
        float4 _465;
        if (_424)
        {
            _465 = transmissionTexture.sample(transmissionSampler, _421);
        }
        else
        {
            uint _428 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _436;
            if (_428 == 0u)
            {
                _436 = transmissionTexture.sample(clearcoatSampler, _421);
            }
            else
            {
                _436 = float4(0.0);
            }
            float4 _444;
            if (_428 == 1u)
            {
                _444 = transmissionTexture.sample(sheenSampler, _421);
            }
            else
            {
                _444 = _436;
            }
            float4 _452;
            if (_428 == 5u)
            {
                _452 = transmissionTexture.sample(transmissionSampler, _421);
            }
            else
            {
                _452 = _444;
            }
            float4 _460;
            if (_428 == 6u)
            {
                _460 = transmissionTexture.sample(diffuseTransmissionSampler, _421);
            }
            else
            {
                _460 = _452;
            }
            _465 = _460;
        }
        float2 _471 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _484 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _471) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _471) + MaterialExt.uvTransformExt[23u].z);
        float4 _525;
        if (_424)
        {
            _525 = thicknessTexture.sample(transmissionSampler, _484);
        }
        else
        {
            uint _488 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _496;
            if (_488 == 0u)
            {
                _496 = thicknessTexture.sample(clearcoatSampler, _484);
            }
            else
            {
                _496 = float4(0.0);
            }
            float4 _504;
            if (_488 == 1u)
            {
                _504 = thicknessTexture.sample(sheenSampler, _484);
            }
            else
            {
                _504 = _496;
            }
            float4 _512;
            if (_488 == 5u)
            {
                _512 = thicknessTexture.sample(transmissionSampler, _484);
            }
            else
            {
                _512 = _504;
            }
            float4 _520;
            if (_488 == 6u)
            {
                _520 = thicknessTexture.sample(diffuseTransmissionSampler, _484);
            }
            else
            {
                _520 = _512;
            }
            _525 = _520;
        }
        float2 _531 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _544 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _531) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _531) + MaterialExt.uvTransformExt[25u].z);
        float4 _585;
        if (_424)
        {
            _585 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _544);
        }
        else
        {
            uint _548 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _556;
            if (_548 == 0u)
            {
                _556 = diffuseTransmissionTexture.sample(clearcoatSampler, _544);
            }
            else
            {
                _556 = float4(0.0);
            }
            float4 _564;
            if (_548 == 1u)
            {
                _564 = diffuseTransmissionTexture.sample(sheenSampler, _544);
            }
            else
            {
                _564 = _556;
            }
            float4 _572;
            if (_548 == 5u)
            {
                _572 = diffuseTransmissionTexture.sample(transmissionSampler, _544);
            }
            else
            {
                _572 = _564;
            }
            float4 _580;
            if (_548 == 6u)
            {
                _580 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _544);
            }
            else
            {
                _580 = _572;
            }
            _585 = _580;
        }
        float2 _591 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _604 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _591) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _591) + MaterialExt.uvTransformExt[27u].z);
        float4 _645;
        if (_424)
        {
            _645 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _604);
        }
        else
        {
            uint _608 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _616;
            if (_608 == 0u)
            {
                _616 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _604);
            }
            else
            {
                _616 = float4(0.0);
            }
            float4 _624;
            if (_608 == 1u)
            {
                _624 = diffuseTransmissionColorTexture.sample(sheenSampler, _604);
            }
            else
            {
                _624 = _616;
            }
            float4 _632;
            if (_608 == 5u)
            {
                _632 = diffuseTransmissionColorTexture.sample(transmissionSampler, _604);
            }
            else
            {
                _632 = _624;
            }
            float4 _640;
            if (_608 == 6u)
            {
                _640 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _604);
            }
            else
            {
                _640 = _632;
            }
            _645 = _640;
        }
        float2 _652 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _667 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _652) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _652) + Material.uvTransform[7u].z));
        float _684;
        float3 _685;
        if (Material.materialFlags2.x != 0u)
        {
            _684 = Material.extParams0.y;
            _685 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _684 = 1.5;
            _685 = float3(0.039999999105930328369140625);
        }
        bool _687 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _709;
        float _710;
        if (_687)
        {
            float _700;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _700 = MaterialExt.transmission.x * _465.x;
            }
            else
            {
                _700 = MaterialExt.transmission.x;
            }
            float _708;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _708 = MaterialExt.transmission.y;
            }
            else
            {
                _708 = 0.0;
            }
            _709 = _700;
            _710 = _708;
        }
        else
        {
            _709 = 0.0;
            _710 = 0.0;
        }
        bool _712 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _731;
        float3 _732;
        float _733;
        if (_712)
        {
            float _730;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _730 = MaterialExt.transmission.z * _525.y;
            }
            else
            {
                _730 = MaterialExt.transmission.z;
            }
            _731 = _730;
            _732 = MaterialExt.attenuation.xyz;
            _733 = MaterialExt.transmission.w;
        }
        else
        {
            _731 = 0.0;
            _732 = float3(0.0);
            _733 = 0.0;
        }
        bool _735 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _790;
        float _791;
        float3 _792;
        if (_735)
        {
            float _751;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _751 = MaterialExt.diffuseTransmission.w * _585.w;
            }
            else
            {
                _751 = MaterialExt.diffuseTransmission.w;
            }
            float3 _758;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _758 = MaterialExt.diffuseTransmission.xyz * _645.xyz;
            }
            else
            {
                _758 = MaterialExt.diffuseTransmission.xyz;
            }
            float _789;
            if (_712)
            {
                _789 = (_731 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _789 = 1.0;
            }
            _790 = _751;
            _791 = _789;
            _792 = _758;
        }
        else
        {
            _790 = 0.0;
            _791 = 1.0;
            _792 = float3(0.0);
        }
        float _793 = fast::clamp(fast::clamp(Material.pbrParams.y * _392.y, 0.0, 1.0), 0.0, 1.0);
        float _795 = _793 * _793;
        bool _799 = (Frame.featureFlags.x & 1u) != 0u;
        float3 _884;
        if (_799)
        {
            float3 _827 = _370 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float _834 = _827.y;
            float _840 = _827.z;
            float _846 = _827.x;
            _884 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _834)) + (Frame.shIrradiance[2].xyz * _840)) + (Frame.shIrradiance[3].xyz * _846)) + (Frame.shIrradiance[4].xyz * (_846 * _834))) + (Frame.shIrradiance[5].xyz * (_834 * _840))) + (Frame.shIrradiance[6].xyz * (((3.0 * _840) * _840) - 1.0))) + (Frame.shIrradiance[7].xyz * (_846 * _840))) + (Frame.shIrradiance[8].xyz * ((_846 * _846) - (_834 * _834))), float3(0.0));
        }
        else
        {
            _884 = irradianceEnvTexture.sample(envSampler, (_370 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
        }
        float3 _888 = (_884 * Frame.iblParams.y) * _282.xyz;
        float3 _998;
        if (_735)
        {
            float3 _891 = -_370;
            float3 _976;
            if (_799)
            {
                float3 _919 = _891 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
                float _926 = _919.y;
                float _932 = _919.z;
                float _938 = _919.x;
                _976 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _926)) + (Frame.shIrradiance[2].xyz * _932)) + (Frame.shIrradiance[3].xyz * _938)) + (Frame.shIrradiance[4].xyz * (_938 * _926))) + (Frame.shIrradiance[5].xyz * (_926 * _932))) + (Frame.shIrradiance[6].xyz * (((3.0 * _932) * _932) - 1.0))) + (Frame.shIrradiance[7].xyz * (_938 * _932))) + (Frame.shIrradiance[8].xyz * ((_938 * _938) - (_926 * _926))), float3(0.0));
            }
            else
            {
                _976 = irradianceEnvTexture.sample(envSampler, (_891 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
            }
            float3 _978 = (_976 * Frame.iblParams.y) * _792;
            float3 _995;
            if (_712)
            {
                float3 _994;
                do
                {
                    if (_733 == 0.0)
                    {
                        _994 = _978;
                        break;
                    }
                    if (_791 == 0.0)
                    {
                        _994 = _978;
                        break;
                    }
                    _994 = powr(_732, float3(precise::min(_791 / _733, 3.0000000054977557577780399428115e+38))) * _978;
                    break;
                } while(false);
                _995 = _994;
            }
            else
            {
                _995 = _978;
            }
            _998 = mix(_888, _995, float3(_790));
        }
        else
        {
            _998 = _888;
        }
        float3 _1472;
        if (_687)
        {
            float3 _1438;
            float _1439;
            if (_710 != 0.0)
            {
                float _1129 = ((_684 - 1.0) * 0.02500000037252902984619140625) * _710;
                float _1130 = _684 - _1129;
                float _1131 = _684 + _1129;
                float3 _1132 = -_287;
                float3 _1133 = fast::normalize(_370);
                float3 _1135 = refract(_1132, _1133, 1.0 / _1130);
                float3 _1136 = -_1133;
                float _1137 = dot(_1135, _1135);
                bool _1142;
                if (_1137 > 0.0)
                {
                    _1142 = _1137 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1142 = false;
                }
                float3 _1146;
                if (_1142)
                {
                    _1146 = fast::normalize(_1135);
                }
                else
                {
                    _1146 = _1136;
                }
                float _1189;
                float _1190;
                bool _1197;
                float3 _1162 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1172 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1146 * _731) * _1162), 1.0);
                float2 _1176 = _1172.xy / float2(_1172.w);
                float2 _1183 = float2((_1176.x * 0.5) + 0.5, 0.5 - (_1176.y * 0.5));
                float3 _1250;
                do
                {
                    _1189 = float(Frame.frameFlags.z & 65535u);
                    _1190 = log2(_1189);
                    float _1195 = _1190 * (_793 * fast::clamp((_1130 * 2.0) - 2.0, 0.0, 1.0));
                    _1197 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_1197)
                    {
                        _1250 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1183, level(_1195)).xyz;
                        break;
                    }
                    float _1206 = exp2(_1195) - 1.0;
                    if (_1206 < 0.5)
                    {
                        _1250 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1183, level(0.0)).xyz;
                        break;
                    }
                    float _1216 = (0.5 * _1206) / _1189;
                    float _1219 = -_1216;
                    _1250 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1183 + float2(_1219)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1183 + float2(_1216, _1219)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1183 + float2(_1219, _1216)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1183 + float2(_1216)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1253 = refract(_1132, _1133, 1.0 / _684);
                float _1254 = dot(_1253, _1253);
                bool _1259;
                if (_1254 > 0.0)
                {
                    _1259 = _1254 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1259 = false;
                }
                float3 _1263;
                if (_1259)
                {
                    _1263 = fast::normalize(_1253);
                }
                else
                {
                    _1263 = _1136;
                }
                float4 _1271 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1263 * _731) * _1162), 1.0);
                float2 _1275 = _1271.xy / float2(_1271.w);
                float2 _1282 = float2((_1275.x * 0.5) + 0.5, 0.5 - (_1275.y * 0.5));
                float3 _1342;
                do
                {
                    float _1289 = _1190 * (_793 * fast::clamp((_684 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1197)
                    {
                        _1342 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1282, level(_1289)).xyz;
                        break;
                    }
                    float _1298 = exp2(_1289) - 1.0;
                    if (_1298 < 0.5)
                    {
                        _1342 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1282, level(0.0)).xyz;
                        break;
                    }
                    float _1308 = (0.5 * _1298) / _1189;
                    float _1311 = -_1308;
                    _1342 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1282 + float2(_1311)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1282 + float2(_1308, _1311)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1282 + float2(_1311, _1308)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1282 + float2(_1308)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1345 = refract(_1132, _1133, 1.0 / _1131);
                float _1346 = dot(_1345, _1345);
                bool _1351;
                if (_1346 > 0.0)
                {
                    _1351 = _1346 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1351 = false;
                }
                float3 _1355;
                if (_1351)
                {
                    _1355 = fast::normalize(_1345);
                }
                else
                {
                    _1355 = _1136;
                }
                float3 _1357 = (_1355 * _731) * _1162;
                float4 _1364 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1357, 1.0);
                float2 _1368 = _1364.xy / float2(_1364.w);
                float2 _1375 = float2((_1368.x * 0.5) + 0.5, 0.5 - (_1368.y * 0.5));
                float3 _1435;
                do
                {
                    float _1382 = _1190 * (_793 * fast::clamp((_1131 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1197)
                    {
                        _1435 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1375, level(_1382)).xyz;
                        break;
                    }
                    float _1391 = exp2(_1382) - 1.0;
                    if (_1391 < 0.5)
                    {
                        _1435 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1375, level(0.0)).xyz;
                        break;
                    }
                    float _1401 = (0.5 * _1391) / _1189;
                    float _1404 = -_1401;
                    _1435 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1375 + float2(_1404)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1375 + float2(_1401, _1404)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1375 + float2(_1404, _1401)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1375 + float2(_1401)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1438 = float3(_1250.x, _1342.y, _1435.z);
                _1439 = length(_1357);
            }
            else
            {
                float3 _1008 = fast::normalize(_370);
                float3 _1010 = refract(-_287, _1008, 1.0 / _684);
                float _1012 = dot(_1010, _1010);
                bool _1017;
                if (_1012 > 0.0)
                {
                    _1017 = _1012 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1017 = false;
                }
                float3 _1021;
                if (_1017)
                {
                    _1021 = fast::normalize(_1010);
                }
                else
                {
                    _1021 = -_1008;
                }
                float3 _1039 = (_1021 * _731) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1048 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1039, 1.0);
                float2 _1052 = _1048.xy / float2(_1048.w);
                float2 _1059 = float2((_1052.x * 0.5) + 0.5, 0.5 - (_1052.y * 0.5));
                float3 _1126;
                do
                {
                    float _1065 = float(Frame.frameFlags.z & 65535u);
                    float _1071 = log2(_1065) * (_793 * fast::clamp((_684 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _1126 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1059, level(_1071)).xyz;
                        break;
                    }
                    float _1082 = exp2(_1071) - 1.0;
                    if (_1082 < 0.5)
                    {
                        _1126 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1059, level(0.0)).xyz;
                        break;
                    }
                    float _1092 = (0.5 * _1082) / _1065;
                    float _1095 = -_1092;
                    _1126 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1059 + float2(_1095)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1059 + float2(_1092, _1095)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1059 + float2(_1095, _1092)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1059 + float2(_1092)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1438 = _1126;
                _1439 = length(_1039);
            }
            float3 _1453;
            do
            {
                if (_733 == 0.0)
                {
                    _1453 = _1438;
                    break;
                }
                if (_1439 == 0.0)
                {
                    _1453 = _1438;
                    break;
                }
                _1453 = powr(_732, float3(precise::min(_1439 / _733, 3.0000000054977557577780399428115e+38))) * _1438;
                break;
            } while(false);
            float4 _1461 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(fast::clamp(dot(_370, _287), 0.0, 1.0), _793), float2(0.0), float2(1.0)), level(0.0));
            _1472 = mix(_998, ((float3(1.0) - ((_685 * _1461.x) + (float3(1.0) * _1461.y))) * _1453) * _282.xyz, float3(_709));
        }
        else
        {
            _1472 = _998;
        }
        float _1474 = fast::clamp(dot(_370, _287), 0.0, 1.0);
        float2 _1476 = fast::clamp(float2(_1474, _793), float2(0.0), float2(1.0));
        float4 _1480 = brdfLutTexture.sample(brdfLutSampler, _1476);
        float3 _1482 = float3(1.0 - _793);
        float _1486 = powr(1.0 - _1474, 5.0);
        float _1489 = _1480.x;
        float _1491 = _1480.y;
        float3 _1494 = (((_282.xyz + ((precise::max(_1482, _282.xyz) - _282.xyz) * _1486)) * _1489) + float3(_1491)) * 1.0;
        float _1496 = 1.0 - (_1489 + _1491);
        float3 _1497 = float3(1.0) - _282.xyz;
        float3 _1500 = (_282.xyz + (_1497 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _1510 = brdfLutTexture.sample(brdfLutSampler, _1476);
        float _1515 = _1510.x;
        float _1517 = _1510.y;
        float3 _1520 = (((_685 + ((precise::max(_1482, _685) - _685) * _1486)) * _1515) + float3(_1517)) * 1.0;
        float _1522 = 1.0 - (_1515 + _1517);
        float3 _1523 = float3(1.0) - _685;
        float3 _1526 = (_685 + (_1523 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1537 = -_287;
        float3 _1556 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(_1537, _370)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_793 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float3 _1559 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _392.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1567 = (mix(mix(_1472, _1556, _1520 + (((_1520 * _1522) * _1526) / (float3(1.0) - (_1526 * _1522)))), (_1494 + (((_1494 * _1496) * _1500) / (float3(1.0) - (_1500 * _1496)))) * _1556, _1559) * 1.0) * (1.0 + (Material.pbrParams.w * (_667.x - 1.0)));
        float3 _2482;
        if (Lights.lightInfo.x != 0u)
        {
            bool _1577 = (Frame.featureFlags.x & 4u) != 0u;
            uint2 _1621;
            if (_1577)
            {
                uint2 _1595 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                _1621 = clusterCells._m0[_1595.x + (Frame.clusterDim.x * (_1595.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
            }
            else
            {
                _1621 = uint2(0u, min(Lights.lightInfo.x, 64u));
            }
            float3 _1623;
            _1623 = float3(0.0);
            float3 _1624;
            for (uint _1626 = 0u; _1626 < _1621.y; _1623 = _1624, _1626++)
            {
                uint _1633 = _1621.x + _1626;
                float4 _1663;
                float4 _1664;
                float4 _1665;
                float4 _1666;
                if (_1577)
                {
                    uint _1651 = 4u * clusterIndices._m0[_1633];
                    _1663 = clusterLights._m0[_1651];
                    _1664 = clusterLights._m0[_1651 + 1u];
                    _1665 = clusterLights._m0[_1651 + 2u];
                    _1666 = clusterLights._m0[_1651 + 3u];
                }
                else
                {
                    uint _1637 = 4u * _1633;
                    _1663 = Lights.lights[_1637];
                    _1664 = Lights.lights[_1637 + 1u];
                    _1665 = Lights.lights[_1637 + 2u];
                    _1666 = Lights.lights[_1637 + 3u];
                }
                uint _1668 = uint(_1666.y);
                bool _1669 = _1668 != 0u;
                float3 _1677;
                if (_1669)
                {
                    _1677 = _1665.xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1677 = -_1663.xyz;
                }
                float3 _1678 = fast::normalize(_1677);
                float _1680 = fast::clamp(dot(_370, _1678), 0.0, 1.0);
                float _1700;
                if (_1669)
                {
                    float _1684 = length(_1677);
                    float _1699;
                    do
                    {
                        if (_1663.w <= 0.0)
                        {
                            _1699 = 1.0 / powr(_1684, 2.0);
                            break;
                        }
                        _1699 = precise::max(precise::min(1.0 - powr(_1684 / _1663.w, 4.0), 1.0), 0.0) / powr(_1684, 2.0);
                        break;
                    } while(false);
                    _1700 = _1699;
                }
                else
                {
                    _1700 = 1.0;
                }
                bool _1701 = _1668 == 2u;
                float _1724;
                if (_1701)
                {
                    float _1723;
                    do
                    {
                        float _1712 = dot(fast::normalize(_1663.xyz), fast::normalize(-_1677));
                        if (_1712 > _1666.x)
                        {
                            if (_1712 < _1665.w)
                            {
                                float _1721 = (_1712 - _1666.x) / (_1665.w - _1666.x);
                                _1723 = _1721 * _1721;
                                break;
                            }
                            _1723 = 1.0;
                            break;
                        }
                        _1723 = 0.0;
                        break;
                    } while(false);
                    _1724 = _1723;
                }
                else
                {
                    _1724 = 1.0;
                }
                float3 _1729 = _1664.xyz * ((_1700 * _1724) * _1664.w);
                uint _1733 = uint(precise::max(_1666.z, 0.0));
                uint _1736 = uint(precise::max(_1666.w, 1.0));
                bool _1737 = _1666.z >= 0.0;
                bool _1738 = _1668 == 0u;
                uint _1804;
                bool _1805;
                if (_1738)
                {
                    float _1779 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _1781;
                    bool _1784;
                    _1781 = _1733;
                    _1784 = false;
                    bool _1785;
                    uint _1782;
                    for (uint _1786 = 0u; _1786 < _1736; _1781 = _1782, _1784 = _1785, _1786++)
                    {
                        bool _1791 = !_1784;
                        bool _1798;
                        if (_1791)
                        {
                            _1798 = _1779 <= Shadows.shadowRects[_1733 + _1786].w;
                        }
                        else
                        {
                            _1798 = false;
                        }
                        if (_1798)
                        {
                            _1782 = _1733 + _1786;
                        }
                        else
                        {
                            _1782 = _1781;
                        }
                        _1785 = _1791 ? _1798 : true;
                    }
                    _1804 = _1781;
                    _1805 = _1737 ? _1784 : false;
                }
                else
                {
                    uint _1774;
                    if (_1668 == 1u)
                    {
                        float3 _1745 = in.in_var_WORLD_POSITION - _1665.xyz;
                        float3 _1746 = abs(_1745);
                        float _1756 = _1746.x;
                        float _1757 = _1746.y;
                        bool _1763;
                        if (_1756 >= _1757)
                        {
                            _1763 = _1756 >= _1746.z;
                        }
                        else
                        {
                            _1763 = false;
                        }
                        uint _1770;
                        if (_1763)
                        {
                            _1770 = (_1745.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _1770 = (_1757 >= _1746.z) ? ((_1745.y >= 0.0) ? 2u : 3u) : ((_1745.z >= 0.0) ? 4u : 5u);
                        }
                        _1774 = _1733 + min(_1770, (_1736 - 1u));
                    }
                    else
                    {
                        _1774 = _1733;
                    }
                    _1804 = _1774;
                    _1805 = _1737;
                }
                float _1974;
                if (_1805)
                {
                    bool _1813 = Shadows.shadowParams[_1804].y > 0.5;
                    float _1823;
                    if (_1813)
                    {
                        _1823 = Shadows.shadowParams[_1804].x * precise::max(length(in.in_var_WORLD_POSITION - _1665.xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _1823 = Shadows.shadowParams[_1804].x;
                    }
                    float4 _1835 = Shadows.shadowMatrices[_1804] * float4(in.in_var_WORLD_POSITION + (_320 * (Lights.shadowInfo.x * _1823)), 1.0);
                    float _1837 = _1835.w;
                    float3 _1841 = _1835.xyz / float3(precise::max(abs(_1837), 9.9999996826552253889678874634872e-21));
                    bool _1847;
                    if (_1837 > 0.0)
                    {
                        _1847 = _1841.z >= 0.0;
                    }
                    else
                    {
                        _1847 = false;
                    }
                    bool _1852;
                    if (_1847)
                    {
                        _1852 = _1841.z <= 1.0;
                    }
                    else
                    {
                        _1852 = false;
                    }
                    bool _1858;
                    if (_1852)
                    {
                        _1858 = abs(_1841.x) <= 1.0;
                    }
                    else
                    {
                        _1858 = false;
                    }
                    bool _1864;
                    if (_1858)
                    {
                        _1864 = abs(_1841.y) <= 1.0;
                    }
                    else
                    {
                        _1864 = false;
                    }
                    float _1866 = fast::clamp(_1841.z, 0.0, 1.0);
                    float _1884;
                    do
                    {
                        if (_1813)
                        {
                            float _1873 = Shadows.shadowParams[_1804].z - Shadows.shadowParams[_1804].w;
                            _1884 = ((Shadows.shadowParams[_1804].z * Shadows.shadowParams[_1804].w) / _1873) / (_1866 + (Shadows.shadowParams[_1804].w / _1873));
                            break;
                        }
                        _1884 = Shadows.shadowParams[_1804].z + (_1866 * (Shadows.shadowParams[_1804].w - Shadows.shadowParams[_1804].z));
                        break;
                    } while(false);
                    float _1888 = _1884 - (Lights.shadowInfo.y * _1823);
                    int2 _1902 = int2(Shadows.shadowRects[_1804].xy);
                    int2 _1906 = (_1902 + int2(Shadows.shadowRects[_1804].zz)) - int2(1);
                    int2 _1909 = clamp(int2(floor(Shadows.shadowRects[_1804].xy + (float2(fast::clamp((_1841.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1841.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1804].z))), _1902, _1906);
                    int _1913 = int(Lights.lightInfo.z != 0u);
                    int _1914 = -_1913;
                    float _1916;
                    float _1919;
                    _1916 = 0.0;
                    _1919 = 0.0;
                    float _1917;
                    float _1920;
                    for (int _1921 = _1914; _1921 <= _1913; _1916 = _1917, _1919 = _1920, _1921++)
                    {
                        _1917 = _1916;
                        _1920 = _1919;
                        float _1927;
                        float _1929;
                        for (int _1930 = _1914; _1930 <= _1913; _1917 = _1927, _1920 = _1929, _1930++)
                        {
                            float4 _1947 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1909 + int2(_1930, _1921), _1902, _1906)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _1948 = _1947.x;
                            float _1966;
                            do
                            {
                                if (_1813)
                                {
                                    float _1955 = Shadows.shadowParams[_1804].z - Shadows.shadowParams[_1804].w;
                                    _1966 = ((Shadows.shadowParams[_1804].z * Shadows.shadowParams[_1804].w) / _1955) / (_1948 + (Shadows.shadowParams[_1804].w / _1955));
                                    break;
                                }
                                _1966 = Shadows.shadowParams[_1804].z + (_1948 * (Shadows.shadowParams[_1804].w - Shadows.shadowParams[_1804].z));
                                break;
                            } while(false);
                            _1929 = _1920 + float(_1966 >= _1888);
                            _1927 = _1917 + 1.0;
                        }
                    }
                    float _1973;
                    if (_1864)
                    {
                        _1973 = _1919 / _1916;
                    }
                    else
                    {
                        _1973 = 1.0;
                    }
                    _1974 = _1973;
                }
                else
                {
                    _1974 = 1.0;
                }
                float _2222;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _1985;
                    if (dot(_320, _1678) < 0.0)
                    {
                        _1985 = -_320;
                    }
                    else
                    {
                        _1985 = _320;
                    }
                    uint _2051;
                    bool _2052;
                    if (_1738)
                    {
                        float _2026 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _2028;
                        bool _2031;
                        _2028 = _1733;
                        _2031 = false;
                        bool _2032;
                        uint _2029;
                        for (uint _2033 = 0u; _2033 < _1736; _2028 = _2029, _2031 = _2032, _2033++)
                        {
                            bool _2038 = !_2031;
                            bool _2045;
                            if (_2038)
                            {
                                _2045 = _2026 <= Shadows.shadowRects[_1733 + _2033].w;
                            }
                            else
                            {
                                _2045 = false;
                            }
                            if (_2045)
                            {
                                _2029 = _1733 + _2033;
                            }
                            else
                            {
                                _2029 = _2028;
                            }
                            _2032 = _2038 ? _2045 : true;
                        }
                        _2051 = _2028;
                        _2052 = _1737 ? _2031 : false;
                    }
                    else
                    {
                        uint _2021;
                        if (_1668 == 1u)
                        {
                            float3 _1992 = in.in_var_WORLD_POSITION - _1665.xyz;
                            float3 _1993 = abs(_1992);
                            float _2003 = _1993.x;
                            float _2004 = _1993.y;
                            bool _2010;
                            if (_2003 >= _2004)
                            {
                                _2010 = _2003 >= _1993.z;
                            }
                            else
                            {
                                _2010 = false;
                            }
                            uint _2017;
                            if (_2010)
                            {
                                _2017 = (_1992.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _2017 = (_2004 >= _1993.z) ? ((_1992.y >= 0.0) ? 2u : 3u) : ((_1992.z >= 0.0) ? 4u : 5u);
                            }
                            _2021 = _1733 + min(_2017, (_1736 - 1u));
                        }
                        else
                        {
                            _2021 = _1733;
                        }
                        _2051 = _2021;
                        _2052 = _1737;
                    }
                    float _2221;
                    if (_2052)
                    {
                        bool _2060 = Shadows.shadowParams[_2051].y > 0.5;
                        float _2070;
                        if (_2060)
                        {
                            _2070 = Shadows.shadowParams[_2051].x * precise::max(length(in.in_var_WORLD_POSITION - _1665.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _2070 = Shadows.shadowParams[_2051].x;
                        }
                        float4 _2082 = Shadows.shadowMatrices[_2051] * float4(in.in_var_WORLD_POSITION + (_1985 * (Lights.shadowInfo.x * _2070)), 1.0);
                        float _2084 = _2082.w;
                        float3 _2088 = _2082.xyz / float3(precise::max(abs(_2084), 9.9999996826552253889678874634872e-21));
                        bool _2094;
                        if (_2084 > 0.0)
                        {
                            _2094 = _2088.z >= 0.0;
                        }
                        else
                        {
                            _2094 = false;
                        }
                        bool _2099;
                        if (_2094)
                        {
                            _2099 = _2088.z <= 1.0;
                        }
                        else
                        {
                            _2099 = false;
                        }
                        bool _2105;
                        if (_2099)
                        {
                            _2105 = abs(_2088.x) <= 1.0;
                        }
                        else
                        {
                            _2105 = false;
                        }
                        bool _2111;
                        if (_2105)
                        {
                            _2111 = abs(_2088.y) <= 1.0;
                        }
                        else
                        {
                            _2111 = false;
                        }
                        float _2113 = fast::clamp(_2088.z, 0.0, 1.0);
                        float _2131;
                        do
                        {
                            if (_2060)
                            {
                                float _2120 = Shadows.shadowParams[_2051].z - Shadows.shadowParams[_2051].w;
                                _2131 = ((Shadows.shadowParams[_2051].z * Shadows.shadowParams[_2051].w) / _2120) / (_2113 + (Shadows.shadowParams[_2051].w / _2120));
                                break;
                            }
                            _2131 = Shadows.shadowParams[_2051].z + (_2113 * (Shadows.shadowParams[_2051].w - Shadows.shadowParams[_2051].z));
                            break;
                        } while(false);
                        float _2135 = _2131 - (Lights.shadowInfo.y * _2070);
                        int2 _2149 = int2(Shadows.shadowRects[_2051].xy);
                        int2 _2153 = (_2149 + int2(Shadows.shadowRects[_2051].zz)) - int2(1);
                        int2 _2156 = clamp(int2(floor(Shadows.shadowRects[_2051].xy + (float2(fast::clamp((_2088.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2088.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2051].z))), _2149, _2153);
                        int _2160 = int(Lights.lightInfo.z != 0u);
                        int _2161 = -_2160;
                        float _2163;
                        float _2166;
                        _2163 = 0.0;
                        _2166 = 0.0;
                        float _2164;
                        float _2167;
                        for (int _2168 = _2161; _2168 <= _2160; _2163 = _2164, _2166 = _2167, _2168++)
                        {
                            _2164 = _2163;
                            _2167 = _2166;
                            float _2174;
                            float _2176;
                            for (int _2177 = _2161; _2177 <= _2160; _2164 = _2174, _2167 = _2176, _2177++)
                            {
                                float4 _2194 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_2156 + int2(_2177, _2168), _2149, _2153)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _2195 = _2194.x;
                                float _2213;
                                do
                                {
                                    if (_2060)
                                    {
                                        float _2202 = Shadows.shadowParams[_2051].z - Shadows.shadowParams[_2051].w;
                                        _2213 = ((Shadows.shadowParams[_2051].z * Shadows.shadowParams[_2051].w) / _2202) / (_2195 + (Shadows.shadowParams[_2051].w / _2202));
                                        break;
                                    }
                                    _2213 = Shadows.shadowParams[_2051].z + (_2195 * (Shadows.shadowParams[_2051].w - Shadows.shadowParams[_2051].z));
                                    break;
                                } while(false);
                                _2176 = _2167 + float(_2213 >= _2135);
                                _2174 = _2164 + 1.0;
                            }
                        }
                        float _2220;
                        if (_2111)
                        {
                            _2220 = _2166 / _2163;
                        }
                        else
                        {
                            _2220 = 1.0;
                        }
                        _2221 = _2220;
                    }
                    else
                    {
                        _2221 = 1.0;
                    }
                    _2222 = _2221;
                }
                else
                {
                    _2222 = _1974;
                }
                float3 _2223 = _1729 * _2222;
                float3 _2224 = _1729 * _1974;
                float3 _2227 = (_2224 * _1680) * (_282.xyz * float3(0.3183098733425140380859375));
                float3 _2255;
                if (_735)
                {
                    float3 _2235 = (_2223 * fast::clamp(dot(-_370, _1678), 0.0, 1.0)) * (_792 * float3(0.3183098733425140380859375));
                    float3 _2252;
                    if (_712)
                    {
                        float3 _2251;
                        do
                        {
                            if (_733 == 0.0)
                            {
                                _2251 = _2235;
                                break;
                            }
                            if (_791 == 0.0)
                            {
                                _2251 = _2235;
                                break;
                            }
                            _2251 = powr(_732, float3(precise::min(_791 / _733, 3.0000000054977557577780399428115e+38))) * _2235;
                            break;
                        } while(false);
                        _2252 = _2251;
                    }
                    else
                    {
                        _2252 = _2235;
                    }
                    _2255 = mix(_2227, _2252, float3(_790));
                }
                else
                {
                    _2255 = _2227;
                }
                float3 _2421;
                float3 _2422;
                if (_687)
                {
                    float3 _2260 = fast::normalize(_370);
                    float3 _2262 = refract(_1537, _2260, 1.0 / _684);
                    float _2264 = dot(_2262, _2262);
                    bool _2269;
                    if (_2264 > 0.0)
                    {
                        _2269 = _2264 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _2269 = false;
                    }
                    float3 _2273;
                    if (_2269)
                    {
                        _2273 = fast::normalize(_2262);
                    }
                    else
                    {
                        _2273 = -_2260;
                    }
                    float3 _2291 = (_2273 * _731) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _2292 = _1677 - _2291;
                    float _2298 = precise::max(_795 * fast::clamp((_684 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _2299 = fast::normalize(_287);
                    float3 _2300 = fast::normalize(fast::normalize(_2292));
                    float3 _2306 = fast::normalize(_2300 + ((_2260 * 2.0) * dot(-_2300, _2260)));
                    float3 _2308 = fast::normalize(_2306 + _2299);
                    float _2310 = fast::clamp(dot(_2260, _2308), 0.0, 1.0);
                    float _2311 = _2298 * _2298;
                    float _2315 = ((_2310 * _2310) * (_2311 - 1.0)) + 1.0;
                    float _2327 = fast::clamp(dot(_2260, _2306), 0.0, 1.0);
                    float _2329 = fast::clamp(dot(_2260, _2299), 0.0, 1.0);
                    float _2348;
                    do
                    {
                        float _2333 = 1.0 - _2311;
                        float _2343 = (_2327 * sqrt(((_2329 * _2329) * _2333) + _2311)) + (_2329 * sqrt(((_2327 * _2327) * _2333) + _2311));
                        if (_2343 > 0.0)
                        {
                            _2348 = 0.5 / _2343;
                            break;
                        }
                        _2348 = 0.0;
                        break;
                    } while(false);
                    float3 _2353 = _2223 * ((((float3(1.0) - (_685 + (_1523 * powr(fast::clamp(1.0 - fast::clamp(dot(_2299, _2308), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _282.xyz) * (_2311 / ((3.1415927410125732421875 * _2315) * _2315))) * _2348);
                    float3 _2371;
                    if (_712)
                    {
                        float _2356 = length(_2291);
                        float3 _2370;
                        do
                        {
                            if (_733 == 0.0)
                            {
                                _2370 = _2353;
                                break;
                            }
                            if (_2356 == 0.0)
                            {
                                _2370 = _2353;
                                break;
                            }
                            _2370 = powr(_732, float3(precise::min(_2356 / _733, 3.0000000054977557577780399428115e+38))) * _2353;
                            break;
                        } while(false);
                        _2371 = _2370;
                    }
                    else
                    {
                        _2371 = _2353;
                    }
                    float _2393;
                    if (_1669)
                    {
                        float _2377 = length(_2292);
                        float _2392;
                        do
                        {
                            if (_1663.w <= 0.0)
                            {
                                _2392 = 1.0 / powr(_2377, 2.0);
                                break;
                            }
                            _2392 = precise::max(precise::min(1.0 - powr(_2377 / _1663.w, 4.0), 1.0), 0.0) / powr(_2377, 2.0);
                            break;
                        } while(false);
                        _2393 = _2392;
                    }
                    else
                    {
                        _2393 = 1.0;
                    }
                    float _2416;
                    if (_1701)
                    {
                        float _2415;
                        do
                        {
                            float _2404 = dot(fast::normalize(_1663.xyz), fast::normalize(-_2292));
                            if (_2404 > _1666.x)
                            {
                                if (_2404 < _1665.w)
                                {
                                    float _2413 = (_2404 - _1666.x) / (_1665.w - _1666.x);
                                    _2415 = _2413 * _2413;
                                    break;
                                }
                                _2415 = 1.0;
                                break;
                            }
                            _2415 = 0.0;
                            break;
                        } while(false);
                        _2416 = _2415;
                    }
                    else
                    {
                        _2416 = 1.0;
                    }
                    _2421 = mix(_2255, _2371, float3(_709));
                    _2422 = (_1664.xyz * ((_2393 * _2416) * _1664.w)) * _1974;
                }
                else
                {
                    _2421 = _2255;
                    _2422 = _2224;
                }
                float3 _2424 = fast::normalize(_1678 + _287);
                float _2426 = fast::clamp(dot(_370, _2424), 0.0, 1.0);
                float3 _2429 = _685 * 1.0;
                float _2434 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_287, _2424), 0.0, 1.0)), 0.0, 1.0), 5.0);
                float3 _2476;
                if (Lights.lightInfo.y != 0u)
                {
                    float _2448;
                    float _2445 = precise::max(_795, 0.00202500005252659320831298828125);
                    float _2465;
                    do
                    {
                        _2448 = _2445 * _2445;
                        float _2450 = 1.0 - _2448;
                        float _2460 = (_1680 * sqrt(((_1474 * _1474) * _2450) + _2448)) + (_1474 * sqrt(((_1680 * _1680) * _2450) + _2448));
                        if (_2460 > 0.0)
                        {
                            _2465 = 0.5 / _2460;
                            break;
                        }
                        _2465 = 0.0;
                        break;
                    } while(false);
                    float _2469 = ((_2426 * _2426) * (_2448 - 1.0)) + 1.0;
                    _2476 = (_2422 * _1680) * float3(_2465 * (_2448 / ((3.1415927410125732421875 * _2469) * _2469)));
                }
                else
                {
                    _2476 = float3(0.0);
                }
                _1624 = _1623 + (mix(mix(_2421, _2476, _2429 + ((float3(1.0) - _2429) * _2434)), (_282.xyz + (_1497 * _2434)) * _2476, _1559) * 1.0);
            }
            _2482 = _1567 + _1623;
        }
        else
        {
            _2482 = _1567;
        }
        float2 _2489 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2504 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2489) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2489) + Material.uvTransform[9u].z));
        float3 _2512 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2504.xyz;
        float3 _2519;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2519 = _2512 + _282.xyz;
        }
        else
        {
            _2519 = _2512 + _2482;
        }
        float4 _2530;
        if (Material.materialFlags.x == 1u)
        {
            if (_282.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2529;
            _2529.w = 1.0;
            _2530 = _2529;
        }
        else
        {
            _2530 = _282;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _2617 = float4(_2519, _2530.w);
            break;
        }
        float3 _2547 = _2519 * Frame.iblParams.x;
        float3 _2606;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2605;
            do
            {
                float _2573 = precise::min(_2547.x, precise::min(_2547.y, _2547.z));
                float _2581;
                if (_2573 < 0.07999999821186065673828125)
                {
                    _2581 = _2573 - ((6.25 * _2573) * _2573);
                }
                else
                {
                    _2581 = 0.039999999105930328369140625;
                }
                float3 _2583 = _2547 - float3(_2581);
                float _2588 = precise::max(_2583.x, precise::max(_2583.y, _2583.z));
                if (_2588 < 0.7599999904632568359375)
                {
                    _2605 = _2583;
                    break;
                }
                float _2594 = 1.0 - (0.0576000027358531951904296875 / (_2588 + (-0.519999980926513671875)));
                _2605 = mix(_2583 * (_2594 / _2588), float3(1.0) * _2594, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2588 - _2594)) + 1.0))));
                break;
            } while(false);
            _2606 = _2605;
        }
        else
        {
            float3 _2566;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2555 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2547;
                _2566 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2555 * (_2555 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2555 * ((_2555 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _2566 = _2547;
            }
            _2606 = _2566;
        }
        float3 _2611;
        if (Frame.frameFlags.x != 0u)
        {
            _2611 = powr(_2606, float3(0.454545438289642333984375));
        }
        else
        {
            _2611 = _2606;
        }
        _2617 = float4(_2611, _2530.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _2617;
    return out;
}

