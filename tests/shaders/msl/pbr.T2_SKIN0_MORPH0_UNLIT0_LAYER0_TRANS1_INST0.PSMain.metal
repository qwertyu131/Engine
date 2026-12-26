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

constant float4 _236 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], const device type_StructuredBuffer_v4float& clusterLights [[buffer(3)]], const device type_StructuredBuffer_v2uint& clusterCells [[buffer(4)]], const device type_StructuredBuffer_uint& clusterIndices [[buffer(5)]], constant type_Material& Material [[buffer(6)]], constant type_MaterialExt& MaterialExt [[buffer(7)]], constant type_Object& Object [[buffer(8)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texture2d<float> shadowAtlas [[texture(3)]], texture2d<float> transmissionFramebufferTexture [[texture(4)]], texture2d<float> shadowAtlasOpaque [[texture(5)]], texture2d<float> ssaoTexture [[texture(6)]], texture2d<float> baseColorTexture [[texture(7)]], texture2d<float> metallicRoughnessTexture [[texture(8)]], texture2d<float> normalTexture [[texture(9)]], texture2d<float> occlusionTexture [[texture(10)]], texture2d<float> emissiveTexture [[texture(11)]], texture2d<float> transmissionTexture [[texture(12)]], texture2d<float> thicknessTexture [[texture(13)]], texture2d<float> diffuseTransmissionTexture [[texture(14)]], texture2d<float> diffuseTransmissionColorTexture [[texture(15)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler clearcoatSampler [[sampler(9)]], sampler sheenSampler [[sampler(10)]], sampler transmissionSampler [[sampler(11)]], sampler diffuseTransmissionSampler [[sampler(12)]], float4 gl_FragCoord [[position]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _2638;
    do
    {
        float2 _259 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _274 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _259) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _259) + Material.uvTransform[1u].z));
        float4 _276 = (Material.baseColorFactor * _274) * in.in_var_COLOR0;
        float4 _283;
        if (Material.materialFlags.x == 0u)
        {
            float4 _282 = _276;
            _282.w = 1.0;
            _283 = _282;
        }
        else
        {
            _283 = _276;
        }
        float3 _287 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _288 = fast::normalize(_287);
        float3 _289 = fast::normalize(in.in_var_TANGENT);
        float3 _290 = fast::normalize(in.in_var_BINORMAL);
        float3 _291 = fast::normalize(in.in_var_NORMAL);
        float3 _292 = dfdx(in.in_var_WORLD_POSITION);
        float3 _293 = dfdy(in.in_var_WORLD_POSITION);
        float3 _294 = cross(_292, _293);
        float3 _312;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _311;
            if (dot(_294, _294) > 1.0000000031710768509710513471353e-30)
            {
                float3 _303 = fast::normalize(_294);
                float3 _310;
                if (dot(_303, _287) < 0.0)
                {
                    _310 = -_303;
                }
                else
                {
                    _310 = _303;
                }
                _311 = _310;
            }
            else
            {
                _311 = _291;
            }
            _312 = _311;
        }
        else
        {
            _312 = _291;
        }
        float3 _319;
        float3 _320;
        float3 _321;
        if (!gl_FrontFacing)
        {
            _319 = -_290;
            _320 = -_289;
            _321 = -_312;
        }
        else
        {
            _319 = _290;
            _320 = _289;
            _321 = _312;
        }
        float2 _328 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _343 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _328) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _328) + Material.uvTransform[5u].z));
        bool _352;
        if (Material.materialFlags.z != 0u)
        {
            _352 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _352 = false;
        }
        float3 _371;
        if (_352)
        {
            float3 _361 = fast::normalize(((_343.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _371 = fast::normalize(((_320 * _361.x) + (_319 * _361.y)) + (_321 * _361.z));
        }
        else
        {
            _371 = _321;
        }
        float2 _378 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _393 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _378) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _378) + Material.uvTransform[3u].z));
        float2 _409 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _422 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _409) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _409) + MaterialExt.uvTransformExt[21u].z);
        bool _425 = MaterialExt.extFlags.z == 0u;
        float4 _466;
        if (_425)
        {
            _466 = transmissionTexture.sample(transmissionSampler, _422);
        }
        else
        {
            uint _429 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _437;
            if (_429 == 0u)
            {
                _437 = transmissionTexture.sample(clearcoatSampler, _422);
            }
            else
            {
                _437 = float4(0.0);
            }
            float4 _445;
            if (_429 == 1u)
            {
                _445 = transmissionTexture.sample(sheenSampler, _422);
            }
            else
            {
                _445 = _437;
            }
            float4 _453;
            if (_429 == 5u)
            {
                _453 = transmissionTexture.sample(transmissionSampler, _422);
            }
            else
            {
                _453 = _445;
            }
            float4 _461;
            if (_429 == 6u)
            {
                _461 = transmissionTexture.sample(diffuseTransmissionSampler, _422);
            }
            else
            {
                _461 = _453;
            }
            _466 = _461;
        }
        float2 _472 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _485 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _472) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _472) + MaterialExt.uvTransformExt[23u].z);
        float4 _526;
        if (_425)
        {
            _526 = thicknessTexture.sample(transmissionSampler, _485);
        }
        else
        {
            uint _489 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _497;
            if (_489 == 0u)
            {
                _497 = thicknessTexture.sample(clearcoatSampler, _485);
            }
            else
            {
                _497 = float4(0.0);
            }
            float4 _505;
            if (_489 == 1u)
            {
                _505 = thicknessTexture.sample(sheenSampler, _485);
            }
            else
            {
                _505 = _497;
            }
            float4 _513;
            if (_489 == 5u)
            {
                _513 = thicknessTexture.sample(transmissionSampler, _485);
            }
            else
            {
                _513 = _505;
            }
            float4 _521;
            if (_489 == 6u)
            {
                _521 = thicknessTexture.sample(diffuseTransmissionSampler, _485);
            }
            else
            {
                _521 = _513;
            }
            _526 = _521;
        }
        float2 _532 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _545 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _532) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _532) + MaterialExt.uvTransformExt[25u].z);
        float4 _586;
        if (_425)
        {
            _586 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _545);
        }
        else
        {
            uint _549 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _557;
            if (_549 == 0u)
            {
                _557 = diffuseTransmissionTexture.sample(clearcoatSampler, _545);
            }
            else
            {
                _557 = float4(0.0);
            }
            float4 _565;
            if (_549 == 1u)
            {
                _565 = diffuseTransmissionTexture.sample(sheenSampler, _545);
            }
            else
            {
                _565 = _557;
            }
            float4 _573;
            if (_549 == 5u)
            {
                _573 = diffuseTransmissionTexture.sample(transmissionSampler, _545);
            }
            else
            {
                _573 = _565;
            }
            float4 _581;
            if (_549 == 6u)
            {
                _581 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _545);
            }
            else
            {
                _581 = _573;
            }
            _586 = _581;
        }
        float2 _592 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _605 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _592) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _592) + MaterialExt.uvTransformExt[27u].z);
        float4 _646;
        if (_425)
        {
            _646 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _605);
        }
        else
        {
            uint _609 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _617;
            if (_609 == 0u)
            {
                _617 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _605);
            }
            else
            {
                _617 = float4(0.0);
            }
            float4 _625;
            if (_609 == 1u)
            {
                _625 = diffuseTransmissionColorTexture.sample(sheenSampler, _605);
            }
            else
            {
                _625 = _617;
            }
            float4 _633;
            if (_609 == 5u)
            {
                _633 = diffuseTransmissionColorTexture.sample(transmissionSampler, _605);
            }
            else
            {
                _633 = _625;
            }
            float4 _641;
            if (_609 == 6u)
            {
                _641 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _605);
            }
            else
            {
                _641 = _633;
            }
            _646 = _641;
        }
        float2 _653 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _668 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _653) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _653) + Material.uvTransform[7u].z));
        float _669 = _668.x;
        bool _677;
        if ((Frame.featureFlags.x & 2u) != 0u)
        {
            _677 = Material.materialFlags.x != 2u;
        }
        else
        {
            _677 = false;
        }
        float _691;
        if (_677)
        {
            _691 = precise::min(_669, ssaoTexture.sample(shadowSampler, (gl_FragCoord.xy * Frame.aoScale.xy), level(0.0)).x);
        }
        else
        {
            _691 = _669;
        }
        float _707;
        float3 _708;
        if (Material.materialFlags2.x != 0u)
        {
            _707 = Material.extParams0.y;
            _708 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _707 = 1.5;
            _708 = float3(0.039999999105930328369140625);
        }
        bool _710 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _732;
        float _733;
        if (_710)
        {
            float _723;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _723 = MaterialExt.transmission.x * _466.x;
            }
            else
            {
                _723 = MaterialExt.transmission.x;
            }
            float _731;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _731 = MaterialExt.transmission.y;
            }
            else
            {
                _731 = 0.0;
            }
            _732 = _723;
            _733 = _731;
        }
        else
        {
            _732 = 0.0;
            _733 = 0.0;
        }
        bool _735 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _754;
        float3 _755;
        float _756;
        if (_735)
        {
            float _753;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _753 = MaterialExt.transmission.z * _526.y;
            }
            else
            {
                _753 = MaterialExt.transmission.z;
            }
            _754 = _753;
            _755 = MaterialExt.attenuation.xyz;
            _756 = MaterialExt.transmission.w;
        }
        else
        {
            _754 = 0.0;
            _755 = float3(0.0);
            _756 = 0.0;
        }
        bool _758 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _813;
        float _814;
        float3 _815;
        if (_758)
        {
            float _774;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _774 = MaterialExt.diffuseTransmission.w * _586.w;
            }
            else
            {
                _774 = MaterialExt.diffuseTransmission.w;
            }
            float3 _781;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _781 = MaterialExt.diffuseTransmission.xyz * _646.xyz;
            }
            else
            {
                _781 = MaterialExt.diffuseTransmission.xyz;
            }
            float _812;
            if (_735)
            {
                _812 = (_754 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _812 = 1.0;
            }
            _813 = _774;
            _814 = _812;
            _815 = _781;
        }
        else
        {
            _813 = 0.0;
            _814 = 1.0;
            _815 = float3(0.0);
        }
        float _816 = fast::clamp(fast::clamp(Material.pbrParams.y * _393.y, 0.0, 1.0), 0.0, 1.0);
        float _818 = _816 * _816;
        bool _820 = (Frame.featureFlags.x & 1u) != 0u;
        float3 _905;
        if (_820)
        {
            float3 _848 = _371 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
            float _855 = _848.y;
            float _861 = _848.z;
            float _867 = _848.x;
            _905 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _855)) + (Frame.shIrradiance[2].xyz * _861)) + (Frame.shIrradiance[3].xyz * _867)) + (Frame.shIrradiance[4].xyz * (_867 * _855))) + (Frame.shIrradiance[5].xyz * (_855 * _861))) + (Frame.shIrradiance[6].xyz * (((3.0 * _861) * _861) - 1.0))) + (Frame.shIrradiance[7].xyz * (_867 * _861))) + (Frame.shIrradiance[8].xyz * ((_867 * _867) - (_855 * _855))), float3(0.0));
        }
        else
        {
            _905 = irradianceEnvTexture.sample(envSampler, (_371 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
        }
        float3 _909 = (_905 * Frame.iblParams.y) * _283.xyz;
        float3 _1019;
        if (_758)
        {
            float3 _912 = -_371;
            float3 _997;
            if (_820)
            {
                float3 _940 = _912 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
                float _947 = _940.y;
                float _953 = _940.z;
                float _959 = _940.x;
                _997 = precise::max((((((((Frame.shIrradiance[0].xyz + (Frame.shIrradiance[1].xyz * _947)) + (Frame.shIrradiance[2].xyz * _953)) + (Frame.shIrradiance[3].xyz * _959)) + (Frame.shIrradiance[4].xyz * (_959 * _947))) + (Frame.shIrradiance[5].xyz * (_947 * _953))) + (Frame.shIrradiance[6].xyz * (((3.0 * _953) * _953) - 1.0))) + (Frame.shIrradiance[7].xyz * (_959 * _953))) + (Frame.shIrradiance[8].xyz * ((_959 * _959) - (_947 * _947))), float3(0.0));
            }
            else
            {
                _997 = irradianceEnvTexture.sample(envSampler, (_912 * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz))).xyz;
            }
            float3 _999 = (_997 * Frame.iblParams.y) * _815;
            float3 _1016;
            if (_735)
            {
                float3 _1015;
                do
                {
                    if (_756 == 0.0)
                    {
                        _1015 = _999;
                        break;
                    }
                    if (_814 == 0.0)
                    {
                        _1015 = _999;
                        break;
                    }
                    _1015 = powr(_755, float3(precise::min(_814 / _756, 3.0000000054977557577780399428115e+38))) * _999;
                    break;
                } while(false);
                _1016 = _1015;
            }
            else
            {
                _1016 = _999;
            }
            _1019 = mix(_909, _1016, float3(_813));
        }
        else
        {
            _1019 = _909;
        }
        float3 _1493;
        if (_710)
        {
            float3 _1459;
            float _1460;
            if (_733 != 0.0)
            {
                float _1150 = ((_707 - 1.0) * 0.02500000037252902984619140625) * _733;
                float _1151 = _707 - _1150;
                float _1152 = _707 + _1150;
                float3 _1153 = -_288;
                float3 _1154 = fast::normalize(_371);
                float3 _1156 = refract(_1153, _1154, 1.0 / _1151);
                float3 _1157 = -_1154;
                float _1158 = dot(_1156, _1156);
                bool _1163;
                if (_1158 > 0.0)
                {
                    _1163 = _1158 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1163 = false;
                }
                float3 _1167;
                if (_1163)
                {
                    _1167 = fast::normalize(_1156);
                }
                else
                {
                    _1167 = _1157;
                }
                float _1210;
                float _1211;
                bool _1218;
                float3 _1183 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1193 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1167 * _754) * _1183), 1.0);
                float2 _1197 = _1193.xy / float2(_1193.w);
                float2 _1204 = float2((_1197.x * 0.5) + 0.5, 0.5 - (_1197.y * 0.5));
                float3 _1271;
                do
                {
                    _1210 = float(Frame.frameFlags.z & 65535u);
                    _1211 = log2(_1210);
                    float _1216 = _1211 * (_816 * fast::clamp((_1151 * 2.0) - 2.0, 0.0, 1.0));
                    _1218 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_1218)
                    {
                        _1271 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1204, level(_1216)).xyz;
                        break;
                    }
                    float _1227 = exp2(_1216) - 1.0;
                    if (_1227 < 0.5)
                    {
                        _1271 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1204, level(0.0)).xyz;
                        break;
                    }
                    float _1237 = (0.5 * _1227) / _1210;
                    float _1240 = -_1237;
                    _1271 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1204 + float2(_1240)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1204 + float2(_1237, _1240)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1204 + float2(_1240, _1237)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1204 + float2(_1237)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1274 = refract(_1153, _1154, 1.0 / _707);
                float _1275 = dot(_1274, _1274);
                bool _1280;
                if (_1275 > 0.0)
                {
                    _1280 = _1275 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1280 = false;
                }
                float3 _1284;
                if (_1280)
                {
                    _1284 = fast::normalize(_1274);
                }
                else
                {
                    _1284 = _1157;
                }
                float4 _1292 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1284 * _754) * _1183), 1.0);
                float2 _1296 = _1292.xy / float2(_1292.w);
                float2 _1303 = float2((_1296.x * 0.5) + 0.5, 0.5 - (_1296.y * 0.5));
                float3 _1363;
                do
                {
                    float _1310 = _1211 * (_816 * fast::clamp((_707 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1218)
                    {
                        _1363 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1303, level(_1310)).xyz;
                        break;
                    }
                    float _1319 = exp2(_1310) - 1.0;
                    if (_1319 < 0.5)
                    {
                        _1363 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1303, level(0.0)).xyz;
                        break;
                    }
                    float _1329 = (0.5 * _1319) / _1210;
                    float _1332 = -_1329;
                    _1363 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1303 + float2(_1332)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1303 + float2(_1329, _1332)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1303 + float2(_1332, _1329)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1303 + float2(_1329)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1366 = refract(_1153, _1154, 1.0 / _1152);
                float _1367 = dot(_1366, _1366);
                bool _1372;
                if (_1367 > 0.0)
                {
                    _1372 = _1367 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1372 = false;
                }
                float3 _1376;
                if (_1372)
                {
                    _1376 = fast::normalize(_1366);
                }
                else
                {
                    _1376 = _1157;
                }
                float3 _1378 = (_1376 * _754) * _1183;
                float4 _1385 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1378, 1.0);
                float2 _1389 = _1385.xy / float2(_1385.w);
                float2 _1396 = float2((_1389.x * 0.5) + 0.5, 0.5 - (_1389.y * 0.5));
                float3 _1456;
                do
                {
                    float _1403 = _1211 * (_816 * fast::clamp((_1152 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1218)
                    {
                        _1456 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1396, level(_1403)).xyz;
                        break;
                    }
                    float _1412 = exp2(_1403) - 1.0;
                    if (_1412 < 0.5)
                    {
                        _1456 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1396, level(0.0)).xyz;
                        break;
                    }
                    float _1422 = (0.5 * _1412) / _1210;
                    float _1425 = -_1422;
                    _1456 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1396 + float2(_1425)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1396 + float2(_1422, _1425)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1396 + float2(_1425, _1422)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1396 + float2(_1422)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1459 = float3(_1271.x, _1363.y, _1456.z);
                _1460 = length(_1378);
            }
            else
            {
                float3 _1029 = fast::normalize(_371);
                float3 _1031 = refract(-_288, _1029, 1.0 / _707);
                float _1033 = dot(_1031, _1031);
                bool _1038;
                if (_1033 > 0.0)
                {
                    _1038 = _1033 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1038 = false;
                }
                float3 _1042;
                if (_1038)
                {
                    _1042 = fast::normalize(_1031);
                }
                else
                {
                    _1042 = -_1029;
                }
                float3 _1060 = (_1042 * _754) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1069 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1060, 1.0);
                float2 _1073 = _1069.xy / float2(_1069.w);
                float2 _1080 = float2((_1073.x * 0.5) + 0.5, 0.5 - (_1073.y * 0.5));
                float3 _1147;
                do
                {
                    float _1086 = float(Frame.frameFlags.z & 65535u);
                    float _1092 = log2(_1086) * (_816 * fast::clamp((_707 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _1147 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1080, level(_1092)).xyz;
                        break;
                    }
                    float _1103 = exp2(_1092) - 1.0;
                    if (_1103 < 0.5)
                    {
                        _1147 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1080, level(0.0)).xyz;
                        break;
                    }
                    float _1113 = (0.5 * _1103) / _1086;
                    float _1116 = -_1113;
                    _1147 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1080 + float2(_1116)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1080 + float2(_1113, _1116)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1080 + float2(_1116, _1113)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1080 + float2(_1113)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1459 = _1147;
                _1460 = length(_1060);
            }
            float3 _1474;
            do
            {
                if (_756 == 0.0)
                {
                    _1474 = _1459;
                    break;
                }
                if (_1460 == 0.0)
                {
                    _1474 = _1459;
                    break;
                }
                _1474 = powr(_755, float3(precise::min(_1460 / _756, 3.0000000054977557577780399428115e+38))) * _1459;
                break;
            } while(false);
            float4 _1482 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(fast::clamp(dot(_371, _288), 0.0, 1.0), _816), float2(0.0), float2(1.0)), level(0.0));
            _1493 = mix(_1019, ((float3(1.0) - ((_708 * _1482.x) + (float3(1.0) * _1482.y))) * _1474) * _283.xyz, float3(_732));
        }
        else
        {
            _1493 = _1019;
        }
        float _1495 = fast::clamp(dot(_371, _288), 0.0, 1.0);
        float2 _1497 = fast::clamp(float2(_1495, _816), float2(0.0), float2(1.0));
        float4 _1501 = brdfLutTexture.sample(brdfLutSampler, _1497);
        float3 _1503 = float3(1.0 - _816);
        float _1507 = powr(1.0 - _1495, 5.0);
        float _1510 = _1501.x;
        float _1512 = _1501.y;
        float3 _1515 = (((_283.xyz + ((precise::max(_1503, _283.xyz) - _283.xyz) * _1507)) * _1510) + float3(_1512)) * 1.0;
        float _1517 = 1.0 - (_1510 + _1512);
        float3 _1518 = float3(1.0) - _283.xyz;
        float3 _1521 = (_283.xyz + (_1518 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _1531 = brdfLutTexture.sample(brdfLutSampler, _1497);
        float _1536 = _1531.x;
        float _1538 = _1531.y;
        float3 _1541 = (((_708 + ((precise::max(_1503, _708) - _708) * _1507)) * _1536) + float3(_1538)) * 1.0;
        float _1543 = 1.0 - (_1536 + _1538);
        float3 _1544 = float3(1.0) - _708;
        float3 _1547 = (_708 + (_1544 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1558 = -_288;
        float3 _1577 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(_1558, _371)) * float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz)), level(_816 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float3 _1580 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _393.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1588 = (mix(mix(_1493, _1577, _1541 + (((_1541 * _1543) * _1547) / (float3(1.0) - (_1547 * _1543)))), (_1515 + (((_1515 * _1517) * _1521) / (float3(1.0) - (_1521 * _1517)))) * _1577, _1580) * 1.0) * (1.0 + (Material.pbrParams.w * (_691 - 1.0)));
        float3 _2503;
        if (Lights.lightInfo.x != 0u)
        {
            bool _1598 = (Frame.featureFlags.x & 4u) != 0u;
            uint2 _1642;
            if (_1598)
            {
                uint2 _1616 = min(uint2(gl_FragCoord.xy / Frame.clusterScale.xy), (Frame.clusterDim.xy - uint2(1u)));
                _1642 = clusterCells._m0[_1616.x + (Frame.clusterDim.x * (_1616.y + (Frame.clusterDim.y * uint(fast::clamp((log(precise::max(dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz), 9.9999996826552253889678874634872e-21)) * Frame.clusterScale.z) + Frame.clusterScale.w, 0.0, float(Frame.clusterDim.z - 1u))))))];
            }
            else
            {
                _1642 = uint2(0u, min(Lights.lightInfo.x, 64u));
            }
            float3 _1644;
            _1644 = float3(0.0);
            float3 _1645;
            for (uint _1647 = 0u; _1647 < _1642.y; _1644 = _1645, _1647++)
            {
                uint _1654 = _1642.x + _1647;
                float4 _1684;
                float4 _1685;
                float4 _1686;
                float4 _1687;
                if (_1598)
                {
                    uint _1672 = 4u * clusterIndices._m0[_1654];
                    _1684 = clusterLights._m0[_1672];
                    _1685 = clusterLights._m0[_1672 + 1u];
                    _1686 = clusterLights._m0[_1672 + 2u];
                    _1687 = clusterLights._m0[_1672 + 3u];
                }
                else
                {
                    uint _1658 = 4u * _1654;
                    _1684 = Lights.lights[_1658];
                    _1685 = Lights.lights[_1658 + 1u];
                    _1686 = Lights.lights[_1658 + 2u];
                    _1687 = Lights.lights[_1658 + 3u];
                }
                uint _1689 = uint(_1687.y);
                bool _1690 = _1689 != 0u;
                float3 _1698;
                if (_1690)
                {
                    _1698 = _1686.xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1698 = -_1684.xyz;
                }
                float3 _1699 = fast::normalize(_1698);
                float _1701 = fast::clamp(dot(_371, _1699), 0.0, 1.0);
                float _1721;
                if (_1690)
                {
                    float _1705 = length(_1698);
                    float _1720;
                    do
                    {
                        if (_1684.w <= 0.0)
                        {
                            _1720 = 1.0 / powr(_1705, 2.0);
                            break;
                        }
                        _1720 = precise::max(precise::min(1.0 - powr(_1705 / _1684.w, 4.0), 1.0), 0.0) / powr(_1705, 2.0);
                        break;
                    } while(false);
                    _1721 = _1720;
                }
                else
                {
                    _1721 = 1.0;
                }
                bool _1722 = _1689 == 2u;
                float _1745;
                if (_1722)
                {
                    float _1744;
                    do
                    {
                        float _1733 = dot(fast::normalize(_1684.xyz), fast::normalize(-_1698));
                        if (_1733 > _1687.x)
                        {
                            if (_1733 < _1686.w)
                            {
                                float _1742 = (_1733 - _1687.x) / (_1686.w - _1687.x);
                                _1744 = _1742 * _1742;
                                break;
                            }
                            _1744 = 1.0;
                            break;
                        }
                        _1744 = 0.0;
                        break;
                    } while(false);
                    _1745 = _1744;
                }
                else
                {
                    _1745 = 1.0;
                }
                float3 _1750 = _1685.xyz * ((_1721 * _1745) * _1685.w);
                uint _1754 = uint(precise::max(_1687.z, 0.0));
                uint _1757 = uint(precise::max(_1687.w, 1.0));
                bool _1758 = _1687.z >= 0.0;
                bool _1759 = _1689 == 0u;
                uint _1825;
                bool _1826;
                if (_1759)
                {
                    float _1800 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _1802;
                    bool _1805;
                    _1802 = _1754;
                    _1805 = false;
                    bool _1806;
                    uint _1803;
                    for (uint _1807 = 0u; _1807 < _1757; _1802 = _1803, _1805 = _1806, _1807++)
                    {
                        bool _1812 = !_1805;
                        bool _1819;
                        if (_1812)
                        {
                            _1819 = _1800 <= Shadows.shadowRects[_1754 + _1807].w;
                        }
                        else
                        {
                            _1819 = false;
                        }
                        if (_1819)
                        {
                            _1803 = _1754 + _1807;
                        }
                        else
                        {
                            _1803 = _1802;
                        }
                        _1806 = _1812 ? _1819 : true;
                    }
                    _1825 = _1802;
                    _1826 = _1758 ? _1805 : false;
                }
                else
                {
                    uint _1795;
                    if (_1689 == 1u)
                    {
                        float3 _1766 = in.in_var_WORLD_POSITION - _1686.xyz;
                        float3 _1767 = abs(_1766);
                        float _1777 = _1767.x;
                        float _1778 = _1767.y;
                        bool _1784;
                        if (_1777 >= _1778)
                        {
                            _1784 = _1777 >= _1767.z;
                        }
                        else
                        {
                            _1784 = false;
                        }
                        uint _1791;
                        if (_1784)
                        {
                            _1791 = (_1766.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _1791 = (_1778 >= _1767.z) ? ((_1766.y >= 0.0) ? 2u : 3u) : ((_1766.z >= 0.0) ? 4u : 5u);
                        }
                        _1795 = _1754 + min(_1791, (_1757 - 1u));
                    }
                    else
                    {
                        _1795 = _1754;
                    }
                    _1825 = _1795;
                    _1826 = _1758;
                }
                float _1995;
                if (_1826)
                {
                    bool _1834 = Shadows.shadowParams[_1825].y > 0.5;
                    float _1844;
                    if (_1834)
                    {
                        _1844 = Shadows.shadowParams[_1825].x * precise::max(length(in.in_var_WORLD_POSITION - _1686.xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _1844 = Shadows.shadowParams[_1825].x;
                    }
                    float4 _1856 = Shadows.shadowMatrices[_1825] * float4(in.in_var_WORLD_POSITION + (_321 * (Lights.shadowInfo.x * _1844)), 1.0);
                    float _1858 = _1856.w;
                    float3 _1862 = _1856.xyz / float3(precise::max(abs(_1858), 9.9999996826552253889678874634872e-21));
                    bool _1868;
                    if (_1858 > 0.0)
                    {
                        _1868 = _1862.z >= 0.0;
                    }
                    else
                    {
                        _1868 = false;
                    }
                    bool _1873;
                    if (_1868)
                    {
                        _1873 = _1862.z <= 1.0;
                    }
                    else
                    {
                        _1873 = false;
                    }
                    bool _1879;
                    if (_1873)
                    {
                        _1879 = abs(_1862.x) <= 1.0;
                    }
                    else
                    {
                        _1879 = false;
                    }
                    bool _1885;
                    if (_1879)
                    {
                        _1885 = abs(_1862.y) <= 1.0;
                    }
                    else
                    {
                        _1885 = false;
                    }
                    float _1887 = fast::clamp(_1862.z, 0.0, 1.0);
                    float _1905;
                    do
                    {
                        if (_1834)
                        {
                            float _1894 = Shadows.shadowParams[_1825].z - Shadows.shadowParams[_1825].w;
                            _1905 = ((Shadows.shadowParams[_1825].z * Shadows.shadowParams[_1825].w) / _1894) / (_1887 + (Shadows.shadowParams[_1825].w / _1894));
                            break;
                        }
                        _1905 = Shadows.shadowParams[_1825].z + (_1887 * (Shadows.shadowParams[_1825].w - Shadows.shadowParams[_1825].z));
                        break;
                    } while(false);
                    float _1909 = _1905 - (Lights.shadowInfo.y * _1844);
                    int2 _1923 = int2(Shadows.shadowRects[_1825].xy);
                    int2 _1927 = (_1923 + int2(Shadows.shadowRects[_1825].zz)) - int2(1);
                    int2 _1930 = clamp(int2(floor(Shadows.shadowRects[_1825].xy + (float2(fast::clamp((_1862.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1862.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1825].z))), _1923, _1927);
                    int _1934 = int(Lights.lightInfo.z != 0u);
                    int _1935 = -_1934;
                    float _1937;
                    float _1940;
                    _1937 = 0.0;
                    _1940 = 0.0;
                    float _1938;
                    float _1941;
                    for (int _1942 = _1935; _1942 <= _1934; _1937 = _1938, _1940 = _1941, _1942++)
                    {
                        _1938 = _1937;
                        _1941 = _1940;
                        float _1948;
                        float _1950;
                        for (int _1951 = _1935; _1951 <= _1934; _1938 = _1948, _1941 = _1950, _1951++)
                        {
                            float4 _1968 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1930 + int2(_1951, _1942), _1923, _1927)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _1969 = _1968.x;
                            float _1987;
                            do
                            {
                                if (_1834)
                                {
                                    float _1976 = Shadows.shadowParams[_1825].z - Shadows.shadowParams[_1825].w;
                                    _1987 = ((Shadows.shadowParams[_1825].z * Shadows.shadowParams[_1825].w) / _1976) / (_1969 + (Shadows.shadowParams[_1825].w / _1976));
                                    break;
                                }
                                _1987 = Shadows.shadowParams[_1825].z + (_1969 * (Shadows.shadowParams[_1825].w - Shadows.shadowParams[_1825].z));
                                break;
                            } while(false);
                            _1950 = _1941 + float(_1987 >= _1909);
                            _1948 = _1938 + 1.0;
                        }
                    }
                    float _1994;
                    if (_1885)
                    {
                        _1994 = _1940 / _1937;
                    }
                    else
                    {
                        _1994 = 1.0;
                    }
                    _1995 = _1994;
                }
                else
                {
                    _1995 = 1.0;
                }
                float _2243;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _2006;
                    if (dot(_321, _1699) < 0.0)
                    {
                        _2006 = -_321;
                    }
                    else
                    {
                        _2006 = _321;
                    }
                    uint _2072;
                    bool _2073;
                    if (_1759)
                    {
                        float _2047 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _2049;
                        bool _2052;
                        _2049 = _1754;
                        _2052 = false;
                        bool _2053;
                        uint _2050;
                        for (uint _2054 = 0u; _2054 < _1757; _2049 = _2050, _2052 = _2053, _2054++)
                        {
                            bool _2059 = !_2052;
                            bool _2066;
                            if (_2059)
                            {
                                _2066 = _2047 <= Shadows.shadowRects[_1754 + _2054].w;
                            }
                            else
                            {
                                _2066 = false;
                            }
                            if (_2066)
                            {
                                _2050 = _1754 + _2054;
                            }
                            else
                            {
                                _2050 = _2049;
                            }
                            _2053 = _2059 ? _2066 : true;
                        }
                        _2072 = _2049;
                        _2073 = _1758 ? _2052 : false;
                    }
                    else
                    {
                        uint _2042;
                        if (_1689 == 1u)
                        {
                            float3 _2013 = in.in_var_WORLD_POSITION - _1686.xyz;
                            float3 _2014 = abs(_2013);
                            float _2024 = _2014.x;
                            float _2025 = _2014.y;
                            bool _2031;
                            if (_2024 >= _2025)
                            {
                                _2031 = _2024 >= _2014.z;
                            }
                            else
                            {
                                _2031 = false;
                            }
                            uint _2038;
                            if (_2031)
                            {
                                _2038 = (_2013.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _2038 = (_2025 >= _2014.z) ? ((_2013.y >= 0.0) ? 2u : 3u) : ((_2013.z >= 0.0) ? 4u : 5u);
                            }
                            _2042 = _1754 + min(_2038, (_1757 - 1u));
                        }
                        else
                        {
                            _2042 = _1754;
                        }
                        _2072 = _2042;
                        _2073 = _1758;
                    }
                    float _2242;
                    if (_2073)
                    {
                        bool _2081 = Shadows.shadowParams[_2072].y > 0.5;
                        float _2091;
                        if (_2081)
                        {
                            _2091 = Shadows.shadowParams[_2072].x * precise::max(length(in.in_var_WORLD_POSITION - _1686.xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _2091 = Shadows.shadowParams[_2072].x;
                        }
                        float4 _2103 = Shadows.shadowMatrices[_2072] * float4(in.in_var_WORLD_POSITION + (_2006 * (Lights.shadowInfo.x * _2091)), 1.0);
                        float _2105 = _2103.w;
                        float3 _2109 = _2103.xyz / float3(precise::max(abs(_2105), 9.9999996826552253889678874634872e-21));
                        bool _2115;
                        if (_2105 > 0.0)
                        {
                            _2115 = _2109.z >= 0.0;
                        }
                        else
                        {
                            _2115 = false;
                        }
                        bool _2120;
                        if (_2115)
                        {
                            _2120 = _2109.z <= 1.0;
                        }
                        else
                        {
                            _2120 = false;
                        }
                        bool _2126;
                        if (_2120)
                        {
                            _2126 = abs(_2109.x) <= 1.0;
                        }
                        else
                        {
                            _2126 = false;
                        }
                        bool _2132;
                        if (_2126)
                        {
                            _2132 = abs(_2109.y) <= 1.0;
                        }
                        else
                        {
                            _2132 = false;
                        }
                        float _2134 = fast::clamp(_2109.z, 0.0, 1.0);
                        float _2152;
                        do
                        {
                            if (_2081)
                            {
                                float _2141 = Shadows.shadowParams[_2072].z - Shadows.shadowParams[_2072].w;
                                _2152 = ((Shadows.shadowParams[_2072].z * Shadows.shadowParams[_2072].w) / _2141) / (_2134 + (Shadows.shadowParams[_2072].w / _2141));
                                break;
                            }
                            _2152 = Shadows.shadowParams[_2072].z + (_2134 * (Shadows.shadowParams[_2072].w - Shadows.shadowParams[_2072].z));
                            break;
                        } while(false);
                        float _2156 = _2152 - (Lights.shadowInfo.y * _2091);
                        int2 _2170 = int2(Shadows.shadowRects[_2072].xy);
                        int2 _2174 = (_2170 + int2(Shadows.shadowRects[_2072].zz)) - int2(1);
                        int2 _2177 = clamp(int2(floor(Shadows.shadowRects[_2072].xy + (float2(fast::clamp((_2109.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2109.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2072].z))), _2170, _2174);
                        int _2181 = int(Lights.lightInfo.z != 0u);
                        int _2182 = -_2181;
                        float _2184;
                        float _2187;
                        _2184 = 0.0;
                        _2187 = 0.0;
                        float _2185;
                        float _2188;
                        for (int _2189 = _2182; _2189 <= _2181; _2184 = _2185, _2187 = _2188, _2189++)
                        {
                            _2185 = _2184;
                            _2188 = _2187;
                            float _2195;
                            float _2197;
                            for (int _2198 = _2182; _2198 <= _2181; _2185 = _2195, _2188 = _2197, _2198++)
                            {
                                float4 _2215 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_2177 + int2(_2198, _2189), _2170, _2174)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _2216 = _2215.x;
                                float _2234;
                                do
                                {
                                    if (_2081)
                                    {
                                        float _2223 = Shadows.shadowParams[_2072].z - Shadows.shadowParams[_2072].w;
                                        _2234 = ((Shadows.shadowParams[_2072].z * Shadows.shadowParams[_2072].w) / _2223) / (_2216 + (Shadows.shadowParams[_2072].w / _2223));
                                        break;
                                    }
                                    _2234 = Shadows.shadowParams[_2072].z + (_2216 * (Shadows.shadowParams[_2072].w - Shadows.shadowParams[_2072].z));
                                    break;
                                } while(false);
                                _2197 = _2188 + float(_2234 >= _2156);
                                _2195 = _2185 + 1.0;
                            }
                        }
                        float _2241;
                        if (_2132)
                        {
                            _2241 = _2187 / _2184;
                        }
                        else
                        {
                            _2241 = 1.0;
                        }
                        _2242 = _2241;
                    }
                    else
                    {
                        _2242 = 1.0;
                    }
                    _2243 = _2242;
                }
                else
                {
                    _2243 = _1995;
                }
                float3 _2244 = _1750 * _2243;
                float3 _2245 = _1750 * _1995;
                float3 _2248 = (_2245 * _1701) * (_283.xyz * float3(0.3183098733425140380859375));
                float3 _2276;
                if (_758)
                {
                    float3 _2256 = (_2244 * fast::clamp(dot(-_371, _1699), 0.0, 1.0)) * (_815 * float3(0.3183098733425140380859375));
                    float3 _2273;
                    if (_735)
                    {
                        float3 _2272;
                        do
                        {
                            if (_756 == 0.0)
                            {
                                _2272 = _2256;
                                break;
                            }
                            if (_814 == 0.0)
                            {
                                _2272 = _2256;
                                break;
                            }
                            _2272 = powr(_755, float3(precise::min(_814 / _756, 3.0000000054977557577780399428115e+38))) * _2256;
                            break;
                        } while(false);
                        _2273 = _2272;
                    }
                    else
                    {
                        _2273 = _2256;
                    }
                    _2276 = mix(_2248, _2273, float3(_813));
                }
                else
                {
                    _2276 = _2248;
                }
                float3 _2442;
                float3 _2443;
                if (_710)
                {
                    float3 _2281 = fast::normalize(_371);
                    float3 _2283 = refract(_1558, _2281, 1.0 / _707);
                    float _2285 = dot(_2283, _2283);
                    bool _2290;
                    if (_2285 > 0.0)
                    {
                        _2290 = _2285 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _2290 = false;
                    }
                    float3 _2294;
                    if (_2290)
                    {
                        _2294 = fast::normalize(_2283);
                    }
                    else
                    {
                        _2294 = -_2281;
                    }
                    float3 _2312 = (_2294 * _754) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _2313 = _1698 - _2312;
                    float _2319 = precise::max(_818 * fast::clamp((_707 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _2320 = fast::normalize(_288);
                    float3 _2321 = fast::normalize(fast::normalize(_2313));
                    float3 _2327 = fast::normalize(_2321 + ((_2281 * 2.0) * dot(-_2321, _2281)));
                    float3 _2329 = fast::normalize(_2327 + _2320);
                    float _2331 = fast::clamp(dot(_2281, _2329), 0.0, 1.0);
                    float _2332 = _2319 * _2319;
                    float _2336 = ((_2331 * _2331) * (_2332 - 1.0)) + 1.0;
                    float _2348 = fast::clamp(dot(_2281, _2327), 0.0, 1.0);
                    float _2350 = fast::clamp(dot(_2281, _2320), 0.0, 1.0);
                    float _2369;
                    do
                    {
                        float _2354 = 1.0 - _2332;
                        float _2364 = (_2348 * sqrt(((_2350 * _2350) * _2354) + _2332)) + (_2350 * sqrt(((_2348 * _2348) * _2354) + _2332));
                        if (_2364 > 0.0)
                        {
                            _2369 = 0.5 / _2364;
                            break;
                        }
                        _2369 = 0.0;
                        break;
                    } while(false);
                    float3 _2374 = _2244 * ((((float3(1.0) - (_708 + (_1544 * powr(fast::clamp(1.0 - fast::clamp(dot(_2320, _2329), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _283.xyz) * (_2332 / ((3.1415927410125732421875 * _2336) * _2336))) * _2369);
                    float3 _2392;
                    if (_735)
                    {
                        float _2377 = length(_2312);
                        float3 _2391;
                        do
                        {
                            if (_756 == 0.0)
                            {
                                _2391 = _2374;
                                break;
                            }
                            if (_2377 == 0.0)
                            {
                                _2391 = _2374;
                                break;
                            }
                            _2391 = powr(_755, float3(precise::min(_2377 / _756, 3.0000000054977557577780399428115e+38))) * _2374;
                            break;
                        } while(false);
                        _2392 = _2391;
                    }
                    else
                    {
                        _2392 = _2374;
                    }
                    float _2414;
                    if (_1690)
                    {
                        float _2398 = length(_2313);
                        float _2413;
                        do
                        {
                            if (_1684.w <= 0.0)
                            {
                                _2413 = 1.0 / powr(_2398, 2.0);
                                break;
                            }
                            _2413 = precise::max(precise::min(1.0 - powr(_2398 / _1684.w, 4.0), 1.0), 0.0) / powr(_2398, 2.0);
                            break;
                        } while(false);
                        _2414 = _2413;
                    }
                    else
                    {
                        _2414 = 1.0;
                    }
                    float _2437;
                    if (_1722)
                    {
                        float _2436;
                        do
                        {
                            float _2425 = dot(fast::normalize(_1684.xyz), fast::normalize(-_2313));
                            if (_2425 > _1687.x)
                            {
                                if (_2425 < _1686.w)
                                {
                                    float _2434 = (_2425 - _1687.x) / (_1686.w - _1687.x);
                                    _2436 = _2434 * _2434;
                                    break;
                                }
                                _2436 = 1.0;
                                break;
                            }
                            _2436 = 0.0;
                            break;
                        } while(false);
                        _2437 = _2436;
                    }
                    else
                    {
                        _2437 = 1.0;
                    }
                    _2442 = mix(_2276, _2392, float3(_732));
                    _2443 = (_1685.xyz * ((_2414 * _2437) * _1685.w)) * _1995;
                }
                else
                {
                    _2442 = _2276;
                    _2443 = _2245;
                }
                float3 _2445 = fast::normalize(_1699 + _288);
                float _2447 = fast::clamp(dot(_371, _2445), 0.0, 1.0);
                float3 _2450 = _708 * 1.0;
                float _2455 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_288, _2445), 0.0, 1.0)), 0.0, 1.0), 5.0);
                float3 _2497;
                if (Lights.lightInfo.y != 0u)
                {
                    float _2469;
                    float _2466 = precise::max(_818, 0.00202500005252659320831298828125);
                    float _2486;
                    do
                    {
                        _2469 = _2466 * _2466;
                        float _2471 = 1.0 - _2469;
                        float _2481 = (_1701 * sqrt(((_1495 * _1495) * _2471) + _2469)) + (_1495 * sqrt(((_1701 * _1701) * _2471) + _2469));
                        if (_2481 > 0.0)
                        {
                            _2486 = 0.5 / _2481;
                            break;
                        }
                        _2486 = 0.0;
                        break;
                    } while(false);
                    float _2490 = ((_2447 * _2447) * (_2469 - 1.0)) + 1.0;
                    _2497 = (_2443 * _1701) * float3(_2486 * (_2469 / ((3.1415927410125732421875 * _2490) * _2490)));
                }
                else
                {
                    _2497 = float3(0.0);
                }
                _1645 = _1644 + (mix(mix(_2442, _2497, _2450 + ((float3(1.0) - _2450) * _2455)), (_283.xyz + (_1518 * _2455)) * _2497, _1580) * 1.0);
            }
            _2503 = _1588 + _1644;
        }
        else
        {
            _2503 = _1588;
        }
        float2 _2510 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2525 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2510) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2510) + Material.uvTransform[9u].z));
        float3 _2533 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2525.xyz;
        float3 _2540;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2540 = _2533 + _283.xyz;
        }
        else
        {
            _2540 = _2533 + _2503;
        }
        float4 _2551;
        if (Material.materialFlags.x == 1u)
        {
            if (_283.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2550;
            _2550.w = 1.0;
            _2551 = _2550;
        }
        else
        {
            _2551 = _283;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _2638 = float4(_2540, _2551.w);
            break;
        }
        float3 _2568 = _2540 * Frame.iblParams.x;
        float3 _2627;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2626;
            do
            {
                float _2594 = precise::min(_2568.x, precise::min(_2568.y, _2568.z));
                float _2602;
                if (_2594 < 0.07999999821186065673828125)
                {
                    _2602 = _2594 - ((6.25 * _2594) * _2594);
                }
                else
                {
                    _2602 = 0.039999999105930328369140625;
                }
                float3 _2604 = _2568 - float3(_2602);
                float _2609 = precise::max(_2604.x, precise::max(_2604.y, _2604.z));
                if (_2609 < 0.7599999904632568359375)
                {
                    _2626 = _2604;
                    break;
                }
                float _2615 = 1.0 - (0.0576000027358531951904296875 / (_2609 + (-0.519999980926513671875)));
                _2626 = mix(_2604 * (_2615 / _2609), float3(1.0) * _2615, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2609 - _2615)) + 1.0))));
                break;
            } while(false);
            _2627 = _2626;
        }
        else
        {
            float3 _2587;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2576 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2568;
                _2587 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2576 * (_2576 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2576 * ((_2576 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _2587 = _2568;
            }
            _2627 = _2587;
        }
        float3 _2632;
        if (Frame.frameFlags.x != 0u)
        {
            _2632 = powr(_2627, float3(0.454545438289642333984375));
        }
        else
        {
            _2632 = _2627;
        }
        _2638 = float4(_2632, _2551.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _2638;
    return out;
}

