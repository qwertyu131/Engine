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

constant float4 _300 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], constant type_MaterialExt& MaterialExt [[buffer(4)]], constant type_Object& Object [[buffer(5)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> transmissionFramebufferTexture [[texture(7)]], texture2d<float> baseColorTexture [[texture(8)]], texture2d<float> metallicRoughnessTexture [[texture(9)]], texture2d<float> normalTexture [[texture(10)]], texture2d<float> occlusionTexture [[texture(11)]], texture2d<float> emissiveTexture [[texture(12)]], texture2d<float> clearcoatTexture [[texture(13)]], texture2d<float> clearcoatRoughnessTexture [[texture(14)]], texture2d<float> clearcoatNormalTexture [[texture(15)]], texture2d<float> sheenColorTexture [[texture(16)]], texture2d<float> sheenRoughnessTexture [[texture(17)]], texture2d<float> specularTexture [[texture(18)]], texture2d<float> specularColorTexture [[texture(19)]], texture2d<float> iridescenceTexture [[texture(20)]], texture2d<float> iridescenceThicknessTexture [[texture(21)]], texture2d<float> anisotropyTexture [[texture(22)]], texture2d<float> transmissionTexture [[texture(23)]], texture2d<float> thicknessTexture [[texture(24)]], texture2d<float> diffuseTransmissionTexture [[texture(25)]], texture2d<float> diffuseTransmissionColorTexture [[texture(26)]], texture2d<float> retroreflectionTexture [[texture(27)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler transmissionFramebufferSampler [[sampler(3)]], sampler baseColorSampler [[sampler(4)]], sampler metallicRoughnessSampler [[sampler(5)]], sampler normalSampler [[sampler(6)]], sampler occlusionSampler [[sampler(7)]], sampler emissiveSampler [[sampler(8)]], sampler clearcoatSampler [[sampler(9)]], sampler sheenSampler [[sampler(10)]], sampler specularSampler [[sampler(11)]], sampler iridescenceSampler [[sampler(12)]], sampler anisotropySampler [[sampler(13)]], sampler transmissionSampler [[sampler(14)]], sampler diffuseTransmissionSampler [[sampler(15)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _3339;
    do
    {
        float2 _323 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _338 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _323) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _323) + Material.uvTransform[1u].z));
        float4 _340 = (Material.baseColorFactor * _338) * in.in_var_COLOR0;
        float4 _347;
        if (Material.materialFlags.x == 0u)
        {
            float4 _346 = _340;
            _346.w = 1.0;
            _347 = _346;
        }
        else
        {
            _347 = _340;
        }
        float3 _351 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _352 = fast::normalize(_351);
        float3 _353 = fast::normalize(in.in_var_TANGENT);
        float3 _354 = fast::normalize(in.in_var_BINORMAL);
        float3 _355 = fast::normalize(in.in_var_NORMAL);
        float3 _356 = dfdx(in.in_var_WORLD_POSITION);
        float3 _357 = dfdy(in.in_var_WORLD_POSITION);
        float3 _358 = cross(_356, _357);
        float3 _376;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _375;
            if (dot(_358, _358) > 1.0000000031710768509710513471353e-30)
            {
                float3 _367 = fast::normalize(_358);
                float3 _374;
                if (dot(_367, _351) < 0.0)
                {
                    _374 = -_367;
                }
                else
                {
                    _374 = _367;
                }
                _375 = _374;
            }
            else
            {
                _375 = _355;
            }
            _376 = _375;
        }
        else
        {
            _376 = _355;
        }
        float3 _383;
        float3 _384;
        float3 _385;
        if (!gl_FrontFacing)
        {
            _383 = -_354;
            _384 = -_353;
            _385 = -_376;
        }
        else
        {
            _383 = _354;
            _384 = _353;
            _385 = _376;
        }
        float2 _392 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _407 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _392) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _392) + Material.uvTransform[5u].z));
        bool _416;
        if (Material.materialFlags.z != 0u)
        {
            _416 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _416 = false;
        }
        float3 _435;
        if (_416)
        {
            float3 _425 = fast::normalize(((_407.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _435 = fast::normalize(((_384 * _425.x) + (_383 * _425.y)) + (_385 * _425.z));
        }
        else
        {
            _435 = _385;
        }
        float2 _442 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _457 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _442) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _442) + Material.uvTransform[3u].z));
        float2 _474 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].x == 1u));
        float4 _489 = clearcoatTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[0u].xy, _474) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _474) + MaterialExt.uvTransformExt[1u].z));
        float2 _496 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].y == 1u));
        float4 _511 = clearcoatRoughnessTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[2u].xy, _496) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _496) + MaterialExt.uvTransformExt[3u].z));
        float2 _518 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].z == 1u));
        float4 _533 = clearcoatNormalTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[4u].xy, _518) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _518) + MaterialExt.uvTransformExt[5u].z));
        float2 _540 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].w == 1u));
        float4 _555 = sheenColorTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[6u].xy, _540) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _540) + MaterialExt.uvTransformExt[7u].z));
        float2 _562 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].x == 1u));
        float4 _577 = sheenRoughnessTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[8u].xy, _562) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _562) + MaterialExt.uvTransformExt[9u].z));
        float2 _584 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].y == 1u));
        float4 _599 = specularTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[10u].xy, _584) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _584) + MaterialExt.uvTransformExt[11u].z));
        float2 _606 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].z == 1u));
        float4 _621 = specularColorTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[12u].xy, _606) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _606) + MaterialExt.uvTransformExt[13u].z));
        float2 _628 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].w == 1u));
        float4 _643 = iridescenceTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[14u].xy, _628) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _628) + MaterialExt.uvTransformExt[15u].z));
        float2 _650 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].x == 1u));
        float4 _665 = iridescenceThicknessTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[16u].xy, _650) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _650) + MaterialExt.uvTransformExt[17u].z));
        float2 _672 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].y == 1u));
        float4 _687 = anisotropyTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[18u].xy, _672) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _672) + MaterialExt.uvTransformExt[19u].z));
        float2 _694 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].z == 1u));
        float4 _709 = retroreflectionTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[28u].xy, _694) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _694) + MaterialExt.uvTransformExt[29u].z));
        float2 _716 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].z == 1u));
        float4 _731 = transmissionTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[20u].xy, _716) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _716) + MaterialExt.uvTransformExt[21u].z));
        float2 _738 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].w == 1u));
        float4 _753 = thicknessTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[22u].xy, _738) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _738) + MaterialExt.uvTransformExt[23u].z));
        float2 _760 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].x == 1u));
        float4 _775 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, float2(dot(MaterialExt.uvTransformExt[24u].xy, _760) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _760) + MaterialExt.uvTransformExt[25u].z));
        float2 _782 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].y == 1u));
        float4 _797 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, float2(dot(MaterialExt.uvTransformExt[26u].xy, _782) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _782) + MaterialExt.uvTransformExt[27u].z));
        float2 _804 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _819 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _804) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _804) + Material.uvTransform[7u].z));
        float _836;
        float3 _837;
        if (Material.materialFlags2.x != 0u)
        {
            _836 = Material.extParams0.y;
            _837 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _836 = 1.5;
            _837 = float3(0.039999999105930328369140625);
        }
        bool _839 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _863;
        float3 _864;
        if (_839)
        {
            float3 _855;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _855 = MaterialExt.sheen.xyz * _555.xyz;
            }
            else
            {
                _855 = MaterialExt.sheen.xyz;
            }
            float _862;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _862 = MaterialExt.sheen.w * _577.w;
            }
            else
            {
                _862 = MaterialExt.sheen.w;
            }
            _863 = _862;
            _864 = _855;
        }
        else
        {
            _863 = 0.0;
            _864 = float3(0.0);
        }
        bool _866 = (MaterialExt.extFlags.x & 1u) != 0u;
        float3 _923;
        float _924;
        float3 _925;
        float _926;
        if (_866)
        {
            float _887;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _887 = MaterialExt.clearcoat.x * _489.x;
            }
            else
            {
                _887 = MaterialExt.clearcoat.x;
            }
            float _894;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _894 = MaterialExt.clearcoat.y * _511.y;
            }
            else
            {
                _894 = MaterialExt.clearcoat.y;
            }
            float3 _921;
            do
            {
                bool _902;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _902 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _902 = false;
                }
                if (_902)
                {
                    float3 _912 = fast::normalize(((_533.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _921 = ((_384 * _912.x) + (_383 * _912.y)) + (_385 * _912.z);
                    break;
                }
                _921 = _385;
                break;
            } while(false);
            _923 = float3(powr((_836 - 1.0) / (_836 + 1.0), 2.0));
            _924 = _887;
            _925 = _921;
            _926 = fast::clamp(_894, 0.0, 1.0);
        }
        else
        {
            _923 = float3(0.0);
            _924 = 0.0;
            _925 = _385;
            _926 = 0.0;
        }
        float3 _958;
        float3 _959;
        float _960;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _939;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _938 = float4(1.0);
                _938.w = _599.w;
                _939 = _938;
            }
            else
            {
                _939 = float4(1.0);
            }
            float4 _945;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _945 = float4(_621.x, _621.y, _621.z, _939.w);
            }
            else
            {
                _945 = _939;
            }
            float _956 = MaterialExt.specular.w * _945.w;
            _958 = precise::min((_837 * MaterialExt.specular.xyz) * _945.xyz, float3(1.0));
            _959 = float3(_956);
            _960 = _956;
        }
        else
        {
            _958 = _837;
            _959 = float3(1.0);
            _960 = 1.0;
        }
        bool _962 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _984;
        float _985;
        if (_962)
        {
            float _975;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _975 = MaterialExt.transmission.x * _731.x;
            }
            else
            {
                _975 = MaterialExt.transmission.x;
            }
            float _983;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _983 = MaterialExt.transmission.y;
            }
            else
            {
                _983 = 0.0;
            }
            _984 = _975;
            _985 = _983;
        }
        else
        {
            _984 = 0.0;
            _985 = 0.0;
        }
        bool _987 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _1006;
        float3 _1007;
        float _1008;
        if (_987)
        {
            float _1005;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _1005 = MaterialExt.transmission.z * _753.y;
            }
            else
            {
                _1005 = MaterialExt.transmission.z;
            }
            _1006 = _1005;
            _1007 = MaterialExt.attenuation.xyz;
            _1008 = MaterialExt.transmission.w;
        }
        else
        {
            _1006 = 0.0;
            _1007 = float3(0.0);
            _1008 = 0.0;
        }
        bool _1010 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _1065;
        float3 _1066;
        float _1067;
        if (_1010)
        {
            float _1026;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _1026 = MaterialExt.diffuseTransmission.w * _775.w;
            }
            else
            {
                _1026 = MaterialExt.diffuseTransmission.w;
            }
            float3 _1033;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _1033 = MaterialExt.diffuseTransmission.xyz * _797.xyz;
            }
            else
            {
                _1033 = MaterialExt.diffuseTransmission.xyz;
            }
            float _1064;
            if (_987)
            {
                _1064 = (_1006 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _1064 = 1.0;
            }
            _1065 = _1026;
            _1066 = _1033;
            _1067 = _1064;
        }
        else
        {
            _1065 = 0.0;
            _1066 = float3(0.0);
            _1067 = 1.0;
        }
        bool _1069 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _1096;
        float _1097;
        float _1098;
        if (_1069)
        {
            float _1086;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _1086 = MaterialExt.iridescence.x * _643.x;
            }
            else
            {
                _1086 = MaterialExt.iridescence.x;
            }
            float _1095;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _1095 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _665.y);
            }
            else
            {
                _1095 = MaterialExt.iridescence.w;
            }
            _1096 = _1086;
            _1097 = MaterialExt.iridescence.y;
            _1098 = _1095;
        }
        else
        {
            _1096 = 0.0;
            _1097 = 1.2999999523162841796875;
            _1098 = 0.0;
        }
        bool _1100 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _1142;
        float3 _1143;
        float _1144;
        if (_1100)
        {
            float2 _1113;
            float _1114;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _1113 = (_687.xy * 2.0) - float2(1.0);
                _1114 = _687.z;
            }
            else
            {
                _1113 = float2(1.0, 0.0);
                _1114 = 1.0;
            }
            float _1117 = cos(MaterialExt.anisotropy.y);
            float _1118 = sin(MaterialExt.anisotropy.y);
            float3 _1128 = fast::normalize(float3((_1117 * _1113.x) - (_1118 * _1113.y), (_1118 * _1113.x) + (_1117 * _1113.y), 0.0));
            float3 _1136 = ((_384 * _1128.x) + (_383 * _1128.y)) + (_435 * _1128.z);
            _1142 = _1136;
            _1143 = cross(_385, _1136);
            _1144 = fast::clamp(MaterialExt.anisotropy.x * _1114, 0.0, 1.0);
        }
        else
        {
            _1142 = _384;
            _1143 = _383;
            _1144 = 0.0;
        }
        float _1160;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _1159;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _1159 = MaterialExt.retroreflection.x * _709.x;
            }
            else
            {
                _1159 = MaterialExt.retroreflection.x;
            }
            _1160 = _1159;
        }
        else
        {
            _1160 = 0.0;
        }
        float _1161 = fast::clamp(fast::clamp(Material.pbrParams.y * _457.y, 0.0, 1.0), 0.0, 1.0);
        float _1163 = _1161 * _1161;
        float _1164 = dot(_435, _352);
        float _1165 = fast::clamp(_1164, 0.0, 1.0);
        float3 _1439;
        float3 _1440;
        float _1441;
        if (_1069)
        {
            float _1171;
            float _1177;
            bool _1178;
            float3 _1306;
            do
            {
                _1171 = mix(1.0, _1097, smoothstep(0.0, 0.02999999932944774627685546875, _1098));
                _1177 = 1.0 - ((1.0 / (_1171 * _1171)) * (1.0 - (_1165 * _1165)));
                _1178 = _1177 < 0.0;
                if (_1178)
                {
                    _1306 = float3(1.0);
                    break;
                }
                float _1181 = sqrt(_1177);
                float _1184 = (_1171 - 1.0) / (_1171 + 1.0);
                float _1185 = _1184 * _1184;
                float _1187 = fast::clamp(1.0 - _1165, 0.0, 1.0);
                float _1188 = _1187 * _1187;
                float _1193 = _1185 + ((1.0 - _1185) * ((_1187 * _1188) * _1188));
                float _1194 = 1.0 - _1193;
                bool _1195 = _1171 < 1.0;
                float _1197 = 0.0;
                float _1198 = 3.1415927410125732421875;
                float3 _1201 = sqrt(fast::clamp(_958, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1204 = (float3(1.0) + _1201) / (float3(1.0) - _1201);
                float3 _1205 = float3(_1171);
                float3 _1208 = (_1204 - _1205) / (_1204 + _1205);
                float3 _1209 = _1208 * _1208;
                float _1211 = fast::clamp(1.0 - _1181, 0.0, 1.0);
                float _1212 = _1211 * _1211;
                float3 _1217 = _1209 + ((float3(1.0) - _1209) * ((_1211 * _1212) * _1212));
                float3 _1221 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1204.x < _1171));
                float3 _1227;
                if (_1204.y < _1171)
                {
                    float3 _1226 = _1221;
                    _1226.y = 3.1415927410125732421875;
                    _1227 = _1226;
                }
                else
                {
                    _1227 = _1221;
                }
                float3 _1233;
                if (_1204.z < _1171)
                {
                    float3 _1232 = _1227;
                    _1232.z = 3.1415927410125732421875;
                    _1233 = _1232;
                }
                else
                {
                    _1233 = _1227;
                }
                float _1236 = ((2.0 * _1171) * _1098) * _1181;
                float3 _1238 = float3(_1195 ? 0.0 : 3.1415927410125732421875) + _1233;
                float3 _1240 = fast::clamp(_1217 * _1193, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1241 = sqrt(_1240);
                float3 _1245 = (_1217 * (_1194 * _1194)) / (float3(1.0) - _1240);
                float3 _1250 = (_1245 - float3(_1194)) * _1241;
                float3 _1251 = _1238 * 1.0;
                float _1257 = _1236 * _1236;
                float3 _1261 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1236 * 6.2831850833333646733080968260765e-09)) + _1251)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1257 * (-3.9478415652677374052086090028268e-17)));
                _1261.x = _1261.x + ((1.6440829142538859741762280464172e-08 * cos((_1236 * 0.014073706232011318206787109375) + _1251.x)) * exp(_1257 * (-1.7876617164347408106550574302673e-07)));
                float3 _1279 = _1238 * 2.0;
                float3 _1288 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1236 * 1.2566370166666729346616193652153e-08)) + _1279)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1257 * (-1.5791366261070949620834436011307e-16)));
                _1288.x = _1288.x + ((1.6440829142538859741762280464172e-08 * cos((_1236 * 0.02814741246402263641357421875) + _1279.x)) * exp(_1257 * (-7.1506468657389632426202297210693e-07)));
                _1306 = precise::max(((float3(_1193) + _1245) + (_1250 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1261 * float3(9358914.0))) * 2.0))) + ((_1250 * _1241) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1288 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1436;
            do
            {
                if (_1178)
                {
                    _1436 = float3(1.0);
                    break;
                }
                float _1311 = sqrt(_1177);
                float _1314 = (_1171 - 1.0) / (_1171 + 1.0);
                float _1315 = _1314 * _1314;
                float _1317 = fast::clamp(1.0 - _1165, 0.0, 1.0);
                float _1318 = _1317 * _1317;
                float _1323 = _1315 + ((1.0 - _1315) * ((_1317 * _1318) * _1318));
                float _1324 = 1.0 - _1323;
                bool _1325 = _1171 < 1.0;
                float _1327 = 0.0;
                float _1328 = 3.1415927410125732421875;
                float3 _1331 = sqrt(fast::clamp(_347.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1334 = (float3(1.0) + _1331) / (float3(1.0) - _1331);
                float3 _1335 = float3(_1171);
                float3 _1338 = (_1334 - _1335) / (_1334 + _1335);
                float3 _1339 = _1338 * _1338;
                float _1341 = fast::clamp(1.0 - _1311, 0.0, 1.0);
                float _1342 = _1341 * _1341;
                float3 _1347 = _1339 + ((float3(1.0) - _1339) * ((_1341 * _1342) * _1342));
                float3 _1351 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1334.x < _1171));
                float3 _1357;
                if (_1334.y < _1171)
                {
                    float3 _1356 = _1351;
                    _1356.y = 3.1415927410125732421875;
                    _1357 = _1356;
                }
                else
                {
                    _1357 = _1351;
                }
                float3 _1363;
                if (_1334.z < _1171)
                {
                    float3 _1362 = _1357;
                    _1362.z = 3.1415927410125732421875;
                    _1363 = _1362;
                }
                else
                {
                    _1363 = _1357;
                }
                float _1366 = ((2.0 * _1171) * _1098) * _1311;
                float3 _1368 = float3(_1325 ? 0.0 : 3.1415927410125732421875) + _1363;
                float3 _1370 = fast::clamp(_1347 * _1323, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1371 = sqrt(_1370);
                float3 _1375 = (_1347 * (_1324 * _1324)) / (float3(1.0) - _1370);
                float3 _1380 = (_1375 - float3(_1324)) * _1371;
                float3 _1381 = _1368 * 1.0;
                float _1387 = _1366 * _1366;
                float3 _1391 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1366 * 6.2831850833333646733080968260765e-09)) + _1381)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1387 * (-3.9478415652677374052086090028268e-17)));
                _1391.x = _1391.x + ((1.6440829142538859741762280464172e-08 * cos((_1366 * 0.014073706232011318206787109375) + _1381.x)) * exp(_1387 * (-1.7876617164347408106550574302673e-07)));
                float3 _1409 = _1368 * 2.0;
                float3 _1418 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1366 * 1.2566370166666729346616193652153e-08)) + _1409)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1387 * (-1.5791366261070949620834436011307e-16)));
                _1418.x = _1418.x + ((1.6440829142538859741762280464172e-08 * cos((_1366 * 0.02814741246402263641357421875) + _1409.x)) * exp(_1387 * (-7.1506468657389632426202297210693e-07)));
                _1436 = precise::max(((float3(_1323) + _1375) + (_1380 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1391 * float3(9358914.0))) * 2.0))) + ((_1380 * _1371) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1418 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1439 = _1436;
            _1440 = _1306;
            _1441 = (_1098 == 0.0) ? 0.0 : _1096;
        }
        else
        {
            _1439 = float3(0.0);
            _1440 = float3(0.0);
            _1441 = _1096;
        }
        float3 _1452;
        if (_866)
        {
            _1452 = _923 + ((float3(1.0) - _923) * powr(fast::clamp(1.0 - fast::clamp(dot(_925, _352), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1452 = float3(0.0);
        }
        float3x3 _1464 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _1467 = irradianceEnvTexture.sample(envSampler, (_435 * _1464));
        float3 _1472 = (_1467.xyz * Frame.iblParams.y) * _347.xyz;
        float3 _1503;
        if (_1010)
        {
            float4 _1480 = irradianceEnvTexture.sample(envSampler, ((-_435) * _1464));
            float3 _1483 = (_1480.xyz * Frame.iblParams.y) * _1066;
            float3 _1500;
            if (_987)
            {
                float3 _1499;
                do
                {
                    if (_1008 == 0.0)
                    {
                        _1499 = _1483;
                        break;
                    }
                    if (_1067 == 0.0)
                    {
                        _1499 = _1483;
                        break;
                    }
                    _1499 = powr(_1007, float3(precise::min(_1067 / _1008, 3.0000000054977557577780399428115e+38))) * _1483;
                    break;
                } while(false);
                _1500 = _1499;
            }
            else
            {
                _1500 = _1483;
            }
            _1503 = mix(_1472, _1500, float3(_1065));
        }
        else
        {
            _1503 = _1472;
        }
        float3 _1975;
        if (_962)
        {
            float3 _1943;
            float _1944;
            if (_985 != 0.0)
            {
                float _1514 = ((_836 - 1.0) * 0.02500000037252902984619140625) * _985;
                float _1515 = _836 - _1514;
                float _1516 = _836 + _1514;
                float3 _1517 = -_352;
                float3 _1518 = fast::normalize(_435);
                float3 _1520 = refract(_1517, _1518, 1.0 / _1515);
                float3 _1521 = -_1518;
                float _1522 = dot(_1520, _1520);
                bool _1527;
                if (_1522 > 0.0)
                {
                    _1527 = _1522 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1527 = false;
                }
                float3 _1531;
                if (_1527)
                {
                    _1531 = fast::normalize(_1520);
                }
                else
                {
                    _1531 = _1521;
                }
                float _1574;
                float _1575;
                bool _1582;
                float3 _1547 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1557 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1531 * _1006) * _1547), 1.0);
                float2 _1561 = _1557.xy / float2(_1557.w);
                float2 _1568 = float2((_1561.x * 0.5) + 0.5, 0.5 - (_1561.y * 0.5));
                float3 _1635;
                do
                {
                    _1574 = float(Frame.frameFlags.z & 65535u);
                    _1575 = log2(_1574);
                    float _1580 = _1575 * (_1161 * fast::clamp((_1515 * 2.0) - 2.0, 0.0, 1.0));
                    _1582 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_1582)
                    {
                        _1635 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1568, level(_1580)).xyz;
                        break;
                    }
                    float _1591 = exp2(_1580) - 1.0;
                    if (_1591 < 0.5)
                    {
                        _1635 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1568, level(0.0)).xyz;
                        break;
                    }
                    float _1601 = (0.5 * _1591) / _1574;
                    float _1604 = -_1601;
                    _1635 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1568 + float2(_1604)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1568 + float2(_1601, _1604)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1568 + float2(_1604, _1601)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1568 + float2(_1601)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1638 = refract(_1517, _1518, 1.0 / _836);
                float _1639 = dot(_1638, _1638);
                bool _1644;
                if (_1639 > 0.0)
                {
                    _1644 = _1639 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1644 = false;
                }
                float3 _1648;
                if (_1644)
                {
                    _1648 = fast::normalize(_1638);
                }
                else
                {
                    _1648 = _1521;
                }
                float4 _1656 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1648 * _1006) * _1547), 1.0);
                float2 _1660 = _1656.xy / float2(_1656.w);
                float2 _1667 = float2((_1660.x * 0.5) + 0.5, 0.5 - (_1660.y * 0.5));
                float3 _1727;
                do
                {
                    float _1674 = _1575 * (_1161 * fast::clamp((_836 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1582)
                    {
                        _1727 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1667, level(_1674)).xyz;
                        break;
                    }
                    float _1683 = exp2(_1674) - 1.0;
                    if (_1683 < 0.5)
                    {
                        _1727 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1667, level(0.0)).xyz;
                        break;
                    }
                    float _1693 = (0.5 * _1683) / _1574;
                    float _1696 = -_1693;
                    _1727 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1667 + float2(_1696)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1667 + float2(_1693, _1696)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1667 + float2(_1696, _1693)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1667 + float2(_1693)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1730 = refract(_1517, _1518, 1.0 / _1516);
                float _1731 = dot(_1730, _1730);
                bool _1736;
                if (_1731 > 0.0)
                {
                    _1736 = _1731 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1736 = false;
                }
                float3 _1740;
                if (_1736)
                {
                    _1740 = fast::normalize(_1730);
                }
                else
                {
                    _1740 = _1521;
                }
                float3 _1742 = (_1740 * _1006) * _1547;
                float4 _1749 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1742, 1.0);
                float2 _1753 = _1749.xy / float2(_1749.w);
                float2 _1760 = float2((_1753.x * 0.5) + 0.5, 0.5 - (_1753.y * 0.5));
                float3 _1820;
                do
                {
                    float _1767 = _1575 * (_1161 * fast::clamp((_1516 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1582)
                    {
                        _1820 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1760, level(_1767)).xyz;
                        break;
                    }
                    float _1776 = exp2(_1767) - 1.0;
                    if (_1776 < 0.5)
                    {
                        _1820 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1760, level(0.0)).xyz;
                        break;
                    }
                    float _1786 = (0.5 * _1776) / _1574;
                    float _1789 = -_1786;
                    _1820 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1760 + float2(_1789)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1760 + float2(_1786, _1789)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1760 + float2(_1789, _1786)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1760 + float2(_1786)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1943 = float3(_1635.x, _1727.y, _1820.z);
                _1944 = length(_1742);
            }
            else
            {
                float3 _1824 = fast::normalize(_435);
                float3 _1826 = refract(-_352, _1824, 1.0 / _836);
                float _1828 = dot(_1826, _1826);
                bool _1833;
                if (_1828 > 0.0)
                {
                    _1833 = _1828 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1833 = false;
                }
                float3 _1837;
                if (_1833)
                {
                    _1837 = fast::normalize(_1826);
                }
                else
                {
                    _1837 = -_1824;
                }
                float3 _1855 = (_1837 * _1006) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1864 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1855, 1.0);
                float2 _1868 = _1864.xy / float2(_1864.w);
                float2 _1875 = float2((_1868.x * 0.5) + 0.5, 0.5 - (_1868.y * 0.5));
                float3 _1942;
                do
                {
                    float _1881 = float(Frame.frameFlags.z & 65535u);
                    float _1887 = log2(_1881) * (_1161 * fast::clamp((_836 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _1942 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1875, level(_1887)).xyz;
                        break;
                    }
                    float _1898 = exp2(_1887) - 1.0;
                    if (_1898 < 0.5)
                    {
                        _1942 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1875, level(0.0)).xyz;
                        break;
                    }
                    float _1908 = (0.5 * _1898) / _1881;
                    float _1911 = -_1908;
                    _1942 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1875 + float2(_1911)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1875 + float2(_1908, _1911)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1875 + float2(_1911, _1908)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1875 + float2(_1908)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1943 = _1942;
                _1944 = length(_1855);
            }
            float3 _1958;
            do
            {
                if (_1008 == 0.0)
                {
                    _1958 = _1943;
                    break;
                }
                if (_1944 == 0.0)
                {
                    _1958 = _1943;
                    break;
                }
                _1958 = powr(_1007, float3(precise::min(_1944 / _1008, 3.0000000054977557577780399428115e+38))) * _1943;
                break;
            } while(false);
            float4 _1964 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(_1165, _1161), float2(0.0), float2(1.0)), level(0.0));
            _1975 = mix(_1503, ((float3(1.0) - ((_958 * _1964.x) + (float3(1.0) * _1964.y))) * _1958) * _347.xyz, float3(_984));
        }
        else
        {
            _1975 = _1503;
        }
        float2 _1977 = fast::clamp(float2(_1165, _1161), float2(0.0), float2(1.0));
        float4 _1981 = brdfLutTexture.sample(brdfLutSampler, _1977);
        float _1982 = 1.0 - _1161;
        float3 _1983 = float3(_1982);
        float _1986 = 1.0 - _1165;
        float _1987 = powr(_1986, 5.0);
        float _1990 = _1981.x;
        float _1992 = _1981.y;
        float3 _1995 = (((_347.xyz + ((precise::max(_1983, _347.xyz) - _347.xyz) * _1987)) * _1990) + float3(_1992)) * 1.0;
        float _1997 = 1.0 - (_1990 + _1992);
        float3 _1998 = float3(1.0) - _347.xyz;
        float3 _2001 = (_347.xyz + (_1998 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _2007 = _1995 + (((_1995 * _1997) * _2001) / (float3(1.0) - (_2001 * _1997)));
        float4 _2011 = brdfLutTexture.sample(brdfLutSampler, _1977);
        float _2016 = _2011.x;
        float _2018 = _2011.y;
        float3 _2021 = (((_958 + ((precise::max(_1983, _958) - _958) * _1987)) * _2016) + float3(_2018)) * _960;
        float _2023 = 1.0 - (_2016 + _2018);
        float3 _2024 = float3(1.0) - _958;
        float3 _2027 = (_958 + (_2024 * float3(0.0476190485060214996337890625))) * _960;
        float3 _2033 = _2021 + (((_2021 * _2023) * _2027) / (float3(1.0) - (_2027 * _2023)));
        float3 _2077;
        if (_1100)
        {
            float _2040 = 1.0 - (_1144 * _1982);
            _2077 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_352, fast::normalize(mix(cross(cross(_1143, _352), _1143), _435, float3(((_2040 * _2040) * _2040) * _2040))))) * _1464), level(_1161 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _2077 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_352, _435)) * _1464), level(_1161 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _2078 = _2007 * _2077;
        float3 _2079 = mix(_1975, _2077, _2033);
        float3 _2095;
        float3 _2096;
        if (_1069)
        {
            float3 _2083 = float3(_1441);
            _2095 = mix(_2079, (_1975 * (1.0 - precise::max(_1440.x, precise::max(_1440.y, _1440.z)))) + (_1440 * _2077), _2083);
            _2096 = mix(_2078, _2077 * _1439, _2083);
        }
        else
        {
            _2095 = _2079;
            _2096 = _2078;
        }
        bool _2097 = _1160 != 0.0;
        float3 _2169;
        float3 _2170;
        if (_2097)
        {
            float3 _2102 = ((_435 * 2.0) * _1164) - _352;
            float3 _2146;
            if (_1100)
            {
                float _2109 = 1.0 - (_1144 * _1982);
                _2146 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_2102, fast::normalize(mix(cross(cross(_1143, _2102), _1143), _435, float3(((_2109 * _2109) * _2109) * _2109))))) * _1464), level(_1161 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _2146 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_2102, _435)) * _1464), level(_1161 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _2147 = _2007 * _2146;
            float3 _2148 = mix(_1975, _2146, _2033);
            float3 _2164;
            float3 _2165;
            if (_1069)
            {
                float3 _2152 = float3(_1441);
                _2164 = mix(_2148, (_1975 * (1.0 - precise::max(_1440.x, precise::max(_1440.y, _1440.z)))) + (_1440 * _2146), _2152);
                _2165 = mix(_2147, _2146 * _1439, _2152);
            }
            else
            {
                _2164 = _2148;
                _2165 = _2147;
            }
            float3 _2166 = float3(_1160);
            _2169 = mix(_2096, _2165, _2166);
            _2170 = mix(_2095, _2164, _2166);
        }
        else
        {
            _2169 = _2096;
            _2170 = _2095;
        }
        float3 _2188;
        if (_866)
        {
            _2188 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_352, _925)) * _1464), level(_926 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _2188 = float3(0.0);
        }
        float _2227;
        float3 _2228;
        if (_839)
        {
            float2 _2198 = float2(_1165, _863);
            _2227 = 1.0 - (precise::max(precise::max(_864.x, _864.y), _864.z) * sheenELutTexture.sample(brdfLutSampler, _2198, level(0.0)).x);
            _2228 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_352, _435)) * _1464), level(_863 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _864) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_2198, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _2227 = 1.0;
            _2228 = float3(0.0);
        }
        float3 _2229 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _457.z, 0.0, 1.0), 0.0, 1.0));
        float3 _2233 = _1452 * (_866 ? _924 : 0.0);
        float3 _2240 = mix(_2228 + (mix(_2170, _2169, _2229) * _2227), _2188, _2233) * (1.0 + (Material.pbrParams.w * (_819.x - 1.0)));
        float3 _3202;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _2248 = ((_435 * 2.0) * _1164) - _352;
            uint _2249 = min(Lights.lightInfo.x, 64u);
            float3 _2251;
            _2251 = float3(0.0);
            float3 _2252;
            for (uint _2254 = 0u; _2254 < _2249; _2251 = _2252, _2254++)
            {
                uint _2259 = 4u * _2254;
                uint _2262 = _2259 + 2u;
                uint _2265 = _2259 + 3u;
                float3 _2277;
                if (uint(Lights.lights[_2265].y) != 0u)
                {
                    _2277 = Lights.lights[_2262].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _2277 = -Lights.lights[_2259].xyz;
                }
                float3 _2278 = fast::normalize(_2277);
                float3 _2280 = fast::normalize(_2278 + _352);
                float _2282 = fast::clamp(dot(_435, _2278), 0.0, 1.0);
                float _2283 = dot(_435, _2280);
                float _2284 = fast::clamp(_2283, 0.0, 1.0);
                uint _2285 = _2259 + 1u;
                uint _2291 = uint(Lights.lights[_2265].y);
                bool _2292 = _2291 != 0u;
                float _2312;
                if (_2292)
                {
                    float _2296 = length(_2277);
                    float _2311;
                    do
                    {
                        if (Lights.lights[_2259].w <= 0.0)
                        {
                            _2311 = 1.0 / powr(_2296, 2.0);
                            break;
                        }
                        _2311 = precise::max(precise::min(1.0 - powr(_2296 / Lights.lights[_2259].w, 4.0), 1.0), 0.0) / powr(_2296, 2.0);
                        break;
                    } while(false);
                    _2312 = _2311;
                }
                else
                {
                    _2312 = 1.0;
                }
                bool _2313 = _2291 == 2u;
                float _2336;
                if (_2313)
                {
                    float _2335;
                    do
                    {
                        float _2324 = dot(fast::normalize(Lights.lights[_2259].xyz), fast::normalize(-_2277));
                        if (_2324 > Lights.lights[_2265].x)
                        {
                            if (_2324 < Lights.lights[_2262].w)
                            {
                                float _2333 = (_2324 - Lights.lights[_2265].x) / (Lights.lights[_2262].w - Lights.lights[_2265].x);
                                _2335 = _2333 * _2333;
                                break;
                            }
                            _2335 = 1.0;
                            break;
                        }
                        _2335 = 0.0;
                        break;
                    } while(false);
                    _2336 = _2335;
                }
                else
                {
                    _2336 = 1.0;
                }
                float3 _2341 = Lights.lights[_2285].xyz * ((_2312 * _2336) * Lights.lights[_2285].w);
                float3 _2344 = (_2341 * _2282) * (_347.xyz * float3(0.3183098733425140380859375));
                float3 _2372;
                if (_1010)
                {
                    float3 _2352 = (_2341 * fast::clamp(dot(-_435, _2278), 0.0, 1.0)) * (_1066 * float3(0.3183098733425140380859375));
                    float3 _2369;
                    if (_987)
                    {
                        float3 _2368;
                        do
                        {
                            if (_1008 == 0.0)
                            {
                                _2368 = _2352;
                                break;
                            }
                            if (_1067 == 0.0)
                            {
                                _2368 = _2352;
                                break;
                            }
                            _2368 = powr(_1007, float3(precise::min(_1067 / _1008, 3.0000000054977557577780399428115e+38))) * _2352;
                            break;
                        } while(false);
                        _2369 = _2368;
                    }
                    else
                    {
                        _2369 = _2352;
                    }
                    _2372 = mix(_2344, _2369, float3(_1065));
                }
                else
                {
                    _2372 = _2344;
                }
                float3 _2537;
                float3 _2538;
                float3 _2539;
                if (_962)
                {
                    float3 _2378 = fast::normalize(_435);
                    float3 _2380 = refract(-_352, _2378, 1.0 / _836);
                    float _2382 = dot(_2380, _2380);
                    bool _2387;
                    if (_2382 > 0.0)
                    {
                        _2387 = _2382 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _2387 = false;
                    }
                    float3 _2391;
                    if (_2387)
                    {
                        _2391 = fast::normalize(_2380);
                    }
                    else
                    {
                        _2391 = -_2378;
                    }
                    float3 _2409 = (_2391 * _1006) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _2410 = _2277 - _2409;
                    float3 _2411 = fast::normalize(_2410);
                    float _2415 = _1163 * fast::clamp((_836 * 2.0) - 2.0, 0.0, 1.0);
                    float3 _2416 = fast::normalize(_352);
                    float3 _2417 = fast::normalize(_2411);
                    float3 _2423 = fast::normalize(_2417 + ((_2378 * 2.0) * dot(-_2417, _2378)));
                    float3 _2425 = fast::normalize(_2423 + _2416);
                    float _2427 = fast::clamp(dot(_2378, _2425), 0.0, 1.0);
                    float _2428 = _2415 * _2415;
                    float _2432 = ((_2427 * _2427) * (_2428 - 1.0)) + 1.0;
                    float _2444 = fast::clamp(dot(_2378, _2423), 0.0, 1.0);
                    float _2446 = fast::clamp(dot(_2378, _2416), 0.0, 1.0);
                    float _2465;
                    do
                    {
                        float _2450 = 1.0 - _2428;
                        float _2460 = (_2444 * sqrt(((_2446 * _2446) * _2450) + _2428)) + (_2446 * sqrt(((_2444 * _2444) * _2450) + _2428));
                        if (_2460 > 0.0)
                        {
                            _2465 = 0.5 / _2460;
                            break;
                        }
                        _2465 = 0.0;
                        break;
                    } while(false);
                    float3 _2470 = _2341 * ((((float3(1.0) - (_958 + (_2024 * powr(fast::clamp(1.0 - fast::clamp(dot(_2416, _2425), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _347.xyz) * (_2428 / ((3.1415927410125732421875 * _2432) * _2432))) * _2465);
                    float3 _2488;
                    if (_987)
                    {
                        float _2473 = length(_2409);
                        float3 _2487;
                        do
                        {
                            if (_1008 == 0.0)
                            {
                                _2487 = _2470;
                                break;
                            }
                            if (_2473 == 0.0)
                            {
                                _2487 = _2470;
                                break;
                            }
                            _2487 = powr(_1007, float3(precise::min(_2473 / _1008, 3.0000000054977557577780399428115e+38))) * _2470;
                            break;
                        } while(false);
                        _2488 = _2487;
                    }
                    else
                    {
                        _2488 = _2470;
                    }
                    float _2510;
                    if (_2292)
                    {
                        float _2494 = length(_2410);
                        float _2509;
                        do
                        {
                            if (Lights.lights[_2259].w <= 0.0)
                            {
                                _2509 = 1.0 / powr(_2494, 2.0);
                                break;
                            }
                            _2509 = precise::max(precise::min(1.0 - powr(_2494 / Lights.lights[_2259].w, 4.0), 1.0), 0.0) / powr(_2494, 2.0);
                            break;
                        } while(false);
                        _2510 = _2509;
                    }
                    else
                    {
                        _2510 = 1.0;
                    }
                    float _2533;
                    if (_2313)
                    {
                        float _2532;
                        do
                        {
                            float _2521 = dot(fast::normalize(Lights.lights[_2259].xyz), fast::normalize(-_2410));
                            if (_2521 > Lights.lights[_2265].x)
                            {
                                if (_2521 < Lights.lights[_2262].w)
                                {
                                    float _2530 = (_2521 - Lights.lights[_2265].x) / (Lights.lights[_2262].w - Lights.lights[_2265].x);
                                    _2532 = _2530 * _2530;
                                    break;
                                }
                                _2532 = 1.0;
                                break;
                            }
                            _2532 = 0.0;
                            break;
                        } while(false);
                        _2533 = _2532;
                    }
                    else
                    {
                        _2533 = 1.0;
                    }
                    _2537 = mix(_2372, _2488, float3(_984));
                    _2538 = Lights.lights[_2285].xyz * ((_2510 * _2533) * Lights.lights[_2285].w);
                    _2539 = _2411;
                }
                else
                {
                    _2537 = _2372;
                    _2538 = _2341;
                    _2539 = _2278;
                }
                float3 _2542 = _958 * _960;
                float3 _2544 = _959 - _2542;
                float _2547 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_352, _2280), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _2554 = Lights.lightInfo.y != 0u;
                float3 _2631;
                if (_2554)
                {
                    float3 _2630;
                    if (_1100)
                    {
                        float _2562 = mix(_1163, 1.0, _1144 * _1144);
                        float _2563 = fast::clamp(_1163, 0.001000000047497451305389404296875, 1.0);
                        float _2565 = fast::clamp(dot(_435, _2539), 0.0, 1.0);
                        float _2586 = _2562 * _2563;
                        float3 _2590 = float3(_2563 * dot(_1142, _2280), _2562 * dot(_1143, _2280), _2586 * fast::clamp(_2283, 0.001000000047497451305389404296875, 1.0));
                        float _2592 = _2586 / dot(_2590, _2590);
                        _2630 = (_2538 * _2282) * float3(fast::clamp(0.5 / ((_2565 * length(float3(_2562 * dot(_1142, _352), _2563 * dot(_1143, _352), _1164))) + (_1164 * length(float3(_2562 * dot(_1142, _2539), _2563 * dot(_1143, _2539), _2565)))), 0.0, 1.0) * (((_2586 * _2592) * _2592) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _2602;
                        float _2619;
                        do
                        {
                            _2602 = _1163 * _1163;
                            float _2604 = 1.0 - _2602;
                            float _2614 = (_2282 * sqrt(((_1165 * _1165) * _2604) + _2602)) + (_1165 * sqrt(((_2282 * _2282) * _2604) + _2602));
                            if (_2614 > 0.0)
                            {
                                _2619 = 0.5 / _2614;
                                break;
                            }
                            _2619 = 0.0;
                            break;
                        } while(false);
                        float _2623 = ((_2284 * _2284) * (_2602 - 1.0)) + 1.0;
                        _2630 = (_2538 * _2282) * float3(_2619 * (_2602 / ((3.1415927410125732421875 * _2623) * _2623)));
                    }
                    _2631 = _2630;
                }
                else
                {
                    _2631 = float3(0.0);
                }
                float3 _2632 = (_347.xyz + (_1998 * _2547)) * _2631;
                float3 _2633 = mix(_2537, _2631, _2542 + (_2544 * _2547));
                float3 _2649;
                float3 _2650;
                if (_1069)
                {
                    float3 _2637 = float3(_1441);
                    _2649 = mix(_2633, (_2537 * (1.0 - precise::max(_1440.x, precise::max(_1440.y, _1440.z)))) + (_1440 * _2631), _2637);
                    _2650 = mix(_2632, _2631 * _1439, _2637);
                }
                else
                {
                    _2649 = _2633;
                    _2650 = _2632;
                }
                float3 _2768;
                float3 _2769;
                if (_2097)
                {
                    float3 _2654 = fast::normalize(_2278 + _2248);
                    float _2655 = dot(_435, _2248);
                    float _2656 = fast::clamp(_2655, 0.0, 1.0);
                    float _2657 = dot(_435, _2654);
                    float _2658 = fast::clamp(_2657, 0.0, 1.0);
                    float _2664 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_2248, _2654), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _2745;
                    if (_2554)
                    {
                        float3 _2744;
                        if (_1100)
                        {
                            float _2676 = mix(_1163, 1.0, _1144 * _1144);
                            float _2677 = fast::clamp(_1163, 0.001000000047497451305389404296875, 1.0);
                            float _2679 = fast::clamp(dot(_435, _2539), 0.0, 1.0);
                            float _2700 = _2676 * _2677;
                            float3 _2704 = float3(_2677 * dot(_1142, _2654), _2676 * dot(_1143, _2654), _2700 * fast::clamp(_2657, 0.001000000047497451305389404296875, 1.0));
                            float _2706 = _2700 / dot(_2704, _2704);
                            _2744 = (_2538 * _2282) * float3(fast::clamp(0.5 / ((_2679 * length(float3(_2676 * dot(_1142, _2248), _2677 * dot(_1143, _2248), _2655))) + (_2655 * length(float3(_2676 * dot(_1142, _2539), _2677 * dot(_1143, _2539), _2679)))), 0.0, 1.0) * (((_2700 * _2706) * _2706) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _2716;
                            float _2733;
                            do
                            {
                                _2716 = _1163 * _1163;
                                float _2718 = 1.0 - _2716;
                                float _2728 = (_2282 * sqrt(((_2656 * _2656) * _2718) + _2716)) + (_2656 * sqrt(((_2282 * _2282) * _2718) + _2716));
                                if (_2728 > 0.0)
                                {
                                    _2733 = 0.5 / _2728;
                                    break;
                                }
                                _2733 = 0.0;
                                break;
                            } while(false);
                            float _2737 = ((_2658 * _2658) * (_2716 - 1.0)) + 1.0;
                            _2744 = (_2538 * _2282) * float3(_2733 * (_2716 / ((3.1415927410125732421875 * _2737) * _2737)));
                        }
                        _2745 = _2744;
                    }
                    else
                    {
                        _2745 = float3(0.0);
                    }
                    float3 _2746 = (_347.xyz + (_1998 * _2664)) * _2745;
                    float3 _2747 = mix(_2537, _2745, _2542 + (_2544 * _2664));
                    float3 _2763;
                    float3 _2764;
                    if (_1069)
                    {
                        float3 _2751 = float3(_1441);
                        _2763 = mix(_2747, (_2537 * (1.0 - precise::max(_1440.x, precise::max(_1440.y, _1440.z)))) + (_1440 * _2745), _2751);
                        _2764 = mix(_2746, _2745 * _1439, _2751);
                    }
                    else
                    {
                        _2763 = _2747;
                        _2764 = _2746;
                    }
                    float3 _2765 = float3(_1160);
                    _2768 = mix(_2650, _2764, _2765);
                    _2769 = mix(_2649, _2763, _2765);
                }
                else
                {
                    _2768 = _2650;
                    _2769 = _2649;
                }
                float3 _2810;
                if (_866)
                {
                    float _2781;
                    float _2773 = fast::clamp(dot(_925, _2539), 0.0, 1.0);
                    float _2775 = fast::clamp(dot(_925, _352), 0.0, 1.0);
                    float _2777 = fast::clamp(dot(_925, _2280), 0.0, 1.0);
                    float _2778 = _926 * _926;
                    float _2798;
                    do
                    {
                        _2781 = _2778 * _2778;
                        float _2783 = 1.0 - _2781;
                        float _2793 = (_2773 * sqrt(((_2775 * _2775) * _2783) + _2781)) + (_2775 * sqrt(((_2773 * _2773) * _2783) + _2781));
                        if (_2793 > 0.0)
                        {
                            _2798 = 0.5 / _2793;
                            break;
                        }
                        _2798 = 0.0;
                        break;
                    } while(false);
                    float _2802 = ((_2777 * _2777) * (_2781 - 1.0)) + 1.0;
                    _2810 = _2538 * (float3(_2798 * (_2781 / ((3.1415927410125732421875 * _2802) * _2802))) * _2773);
                }
                else
                {
                    _2810 = float3(0.0);
                }
                float _2949;
                float3 _2950;
                if (_839)
                {
                    float _2813 = precise::max(_863, 9.9999999747524270787835121154785e-07);
                    float _2814 = _2813 * _2813;
                    float _2868;
                    do
                    {
                        if (abs(_1165) < 0.5)
                        {
                            float _2829 = 1.0 - _2814;
                            float _2830 = _2829 * _2829;
                            _2868 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2830) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2830) * powr(_1165, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2830))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2830) * _1165)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2830));
                            break;
                        }
                        float _2844 = 1.0 - _2814;
                        float _2845 = _2844 * _2844;
                        float _2846 = mix(21.5473003387451171875, 25.3244991302490234375, _2845);
                        float _2847 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2845);
                        float _2848 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2845);
                        float _2849 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2845);
                        float _2850 = mix(-4.320539951324462890625, -4.859670162200927734375, _2845);
                        _2868 = exp((2.0 * (((_2846 / (1.0 + (_2847 * powr(0.5, _2848)))) + (_2849 * 0.5)) + _2850)) - (((_2846 / (1.0 + (_2847 * powr(_1986, _2848)))) + (_2849 * _1986)) + _2850));
                        break;
                    } while(false);
                    float _2916;
                    do
                    {
                        if (abs(_2282) < 0.5)
                        {
                            float _2876 = 1.0 - _2814;
                            float _2877 = _2876 * _2876;
                            _2916 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2877) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2877) * powr(_2282, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2877))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2877) * _2282)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2877));
                            break;
                        }
                        float _2891 = 1.0 - _2814;
                        float _2892 = _2891 * _2891;
                        float _2893 = mix(21.5473003387451171875, 25.3244991302490234375, _2892);
                        float _2894 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2892);
                        float _2895 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2892);
                        float _2896 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2892);
                        float _2897 = mix(-4.320539951324462890625, -4.859670162200927734375, _2892);
                        float _2906 = 1.0 - _2282;
                        _2916 = exp((2.0 * (((_2893 / (1.0 + (_2894 * powr(0.5, _2895)))) + (_2896 * 0.5)) + _2897)) - (((_2893 / (1.0 + (_2894 * powr(_2906, _2895)))) + (_2896 * _2906)) + _2897));
                        break;
                    } while(false);
                    float _2931 = precise::max(precise::max(_864.x, _864.y), _864.z);
                    _2949 = precise::min(1.0 - (_2931 * sheenELutTexture.sample(brdfLutSampler, float2(_1165, _863), level(0.0)).x), 1.0 - (_2931 * sheenELutTexture.sample(brdfLutSampler, float2(_2282, _863), level(0.0)).x));
                    _2950 = _2538 * (((_864 * (((2.0 + (1.0 / _2814)) * powr(1.0 - (_2284 * _2284), 0.5 / _2814)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _2868) + _2916) * ((4.0 * _1165) * _2282)), 0.0, 1.0)) * _2282);
                }
                else
                {
                    _2949 = 1.0;
                    _2950 = float3(0.0);
                }
                uint _2958 = uint(precise::max(Lights.lights[_2265].z, 0.0));
                uint _2961 = uint(precise::max(Lights.lights[_2265].w, 1.0));
                bool _2962 = Lights.lights[_2265].z >= 0.0;
                uint _3029;
                bool _3030;
                if (_2291 == 0u)
                {
                    float _2971 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2973;
                    bool _2976;
                    _2973 = _2958;
                    _2976 = false;
                    bool _2977;
                    uint _2974;
                    for (uint _2978 = 0u; _2978 < _2961; _2973 = _2974, _2976 = _2977, _2978++)
                    {
                        bool _2983 = !_2976;
                        bool _2990;
                        if (_2983)
                        {
                            _2990 = _2971 <= Shadows.shadowRects[_2958 + _2978].w;
                        }
                        else
                        {
                            _2990 = false;
                        }
                        if (_2990)
                        {
                            _2974 = _2958 + _2978;
                        }
                        else
                        {
                            _2974 = _2973;
                        }
                        _2977 = _2983 ? _2990 : true;
                    }
                    _3029 = _2973;
                    _3030 = _2962 ? _2976 : false;
                }
                else
                {
                    uint _3028;
                    if (_2291 == 1u)
                    {
                        float3 _2999 = in.in_var_WORLD_POSITION - Lights.lights[_2262].xyz;
                        float3 _3000 = abs(_2999);
                        float _3010 = _3000.x;
                        float _3011 = _3000.y;
                        bool _3017;
                        if (_3010 >= _3011)
                        {
                            _3017 = _3010 >= _3000.z;
                        }
                        else
                        {
                            _3017 = false;
                        }
                        uint _3024;
                        if (_3017)
                        {
                            _3024 = (_2999.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _3024 = (_3011 >= _3000.z) ? ((_2999.y >= 0.0) ? 2u : 3u) : ((_2999.z >= 0.0) ? 4u : 5u);
                        }
                        _3028 = _2958 + min(_3024, (_2961 - 1u));
                    }
                    else
                    {
                        _3028 = _2958;
                    }
                    _3029 = _3028;
                    _3030 = _2962;
                }
                float _3199;
                if (_3030)
                {
                    bool _3038 = Shadows.shadowParams[_3029].y > 0.5;
                    float _3048;
                    if (_3038)
                    {
                        _3048 = Shadows.shadowParams[_3029].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_2262].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _3048 = Shadows.shadowParams[_3029].x;
                    }
                    float4 _3060 = Shadows.shadowMatrices[_3029] * float4(in.in_var_WORLD_POSITION + (_385 * (Lights.shadowInfo.x * _3048)), 1.0);
                    float _3062 = _3060.w;
                    float3 _3066 = _3060.xyz / float3(precise::max(abs(_3062), 9.9999996826552253889678874634872e-21));
                    bool _3072;
                    if (_3062 > 0.0)
                    {
                        _3072 = _3066.z >= 0.0;
                    }
                    else
                    {
                        _3072 = false;
                    }
                    bool _3077;
                    if (_3072)
                    {
                        _3077 = _3066.z <= 1.0;
                    }
                    else
                    {
                        _3077 = false;
                    }
                    bool _3083;
                    if (_3077)
                    {
                        _3083 = abs(_3066.x) <= 1.0;
                    }
                    else
                    {
                        _3083 = false;
                    }
                    bool _3089;
                    if (_3083)
                    {
                        _3089 = abs(_3066.y) <= 1.0;
                    }
                    else
                    {
                        _3089 = false;
                    }
                    float _3091 = fast::clamp(_3066.z, 0.0, 1.0);
                    float _3109;
                    do
                    {
                        if (_3038)
                        {
                            float _3098 = Shadows.shadowParams[_3029].z - Shadows.shadowParams[_3029].w;
                            _3109 = ((Shadows.shadowParams[_3029].z * Shadows.shadowParams[_3029].w) / _3098) / (_3091 + (Shadows.shadowParams[_3029].w / _3098));
                            break;
                        }
                        _3109 = Shadows.shadowParams[_3029].z + (_3091 * (Shadows.shadowParams[_3029].w - Shadows.shadowParams[_3029].z));
                        break;
                    } while(false);
                    float _3113 = _3109 - (Lights.shadowInfo.y * _3048);
                    int2 _3127 = int2(Shadows.shadowRects[_3029].xy);
                    int2 _3131 = (_3127 + int2(Shadows.shadowRects[_3029].zz)) - int2(1);
                    int2 _3134 = clamp(int2(floor(Shadows.shadowRects[_3029].xy + (float2(fast::clamp((_3066.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3066.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3029].z))), _3127, _3131);
                    int _3138 = int(Lights.lightInfo.z != 0u);
                    int _3139 = -_3138;
                    float _3141;
                    float _3144;
                    _3141 = 0.0;
                    _3144 = 0.0;
                    float _3142;
                    float _3145;
                    for (int _3146 = _3139; _3146 <= _3138; _3141 = _3142, _3144 = _3145, _3146++)
                    {
                        _3142 = _3141;
                        _3145 = _3144;
                        float _3152;
                        float _3154;
                        for (int _3155 = _3139; _3155 <= _3138; _3142 = _3152, _3145 = _3154, _3155++)
                        {
                            float4 _3172 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_3134 + int2(_3155, _3146), _3127, _3131)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _3173 = _3172.x;
                            float _3191;
                            do
                            {
                                if (_3038)
                                {
                                    float _3180 = Shadows.shadowParams[_3029].z - Shadows.shadowParams[_3029].w;
                                    _3191 = ((Shadows.shadowParams[_3029].z * Shadows.shadowParams[_3029].w) / _3180) / (_3173 + (Shadows.shadowParams[_3029].w / _3180));
                                    break;
                                }
                                _3191 = Shadows.shadowParams[_3029].z + (_3173 * (Shadows.shadowParams[_3029].w - Shadows.shadowParams[_3029].z));
                                break;
                            } while(false);
                            _3154 = _3145 + float(_3191 >= _3113);
                            _3152 = _3142 + 1.0;
                        }
                    }
                    float _3198;
                    if (_3089)
                    {
                        _3198 = _3144 / _3141;
                    }
                    else
                    {
                        _3198 = 1.0;
                    }
                    _3199 = _3198;
                }
                else
                {
                    _3199 = 1.0;
                }
                _2252 = _2251 + (mix(_2950 + (mix(_2769, _2768, _2229) * _2949), _2810, _2233) * _3199);
            }
            _3202 = _2240 + _2251;
        }
        else
        {
            _3202 = _2240;
        }
        float2 _3209 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _3224 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _3209) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _3209) + Material.uvTransform[9u].z));
        float3 _3232 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _3224.xyz;
        float3 _3241;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _3241 = _3232 + _347.xyz;
        }
        else
        {
            _3241 = (_3232 * (float3(1.0) - _2233)) + _3202;
        }
        float4 _3252;
        if (Material.materialFlags.x == 1u)
        {
            if (_347.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _3251;
            _3251.w = 1.0;
            _3252 = _3251;
        }
        else
        {
            _3252 = _347;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _3339 = float4(_3241, _3252.w);
            break;
        }
        float3 _3269 = _3241 * Frame.iblParams.x;
        float3 _3328;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _3312;
            do
            {
                float _3280 = precise::min(_3269.x, precise::min(_3269.y, _3269.z));
                float _3288;
                if (_3280 < 0.07999999821186065673828125)
                {
                    _3288 = _3280 - ((6.25 * _3280) * _3280);
                }
                else
                {
                    _3288 = 0.039999999105930328369140625;
                }
                float3 _3290 = _3269 - float3(_3288);
                float _3295 = precise::max(_3290.x, precise::max(_3290.y, _3290.z));
                if (_3295 < 0.7599999904632568359375)
                {
                    _3312 = _3290;
                    break;
                }
                float _3301 = 1.0 - (0.0576000027358531951904296875 / (_3295 + (-0.519999980926513671875)));
                _3312 = mix(_3290 * (_3301 / _3295), float3(1.0) * _3301, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_3295 - _3301)) + 1.0))));
                break;
            } while(false);
            _3328 = _3312;
        }
        else
        {
            float3 _3327;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _3316 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _3269;
                _3327 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_3316 * (_3316 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_3316 * ((_3316 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _3327 = _3269;
            }
            _3328 = _3327;
        }
        float3 _3333;
        if (Frame.frameFlags.x != 0u)
        {
            _3333 = powr(_3328, float3(0.454545438289642333984375));
        }
        else
        {
            _3333 = _3328;
        }
        _3339 = float4(_3333, _3252.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _3339;
    return out;
}

