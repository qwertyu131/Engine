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

constant float4 _301 = {};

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
    float4 _3340;
    do
    {
        float2 _324 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _339 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _324) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _324) + Material.uvTransform[1u].z));
        float4 _341 = (Material.baseColorFactor * _339) * in.in_var_COLOR0;
        float4 _348;
        if (Material.materialFlags.x == 0u)
        {
            float4 _347 = _341;
            _347.w = 1.0;
            _348 = _347;
        }
        else
        {
            _348 = _341;
        }
        float3 _352 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _353 = fast::normalize(_352);
        float3 _354 = fast::normalize(in.in_var_TANGENT);
        float3 _355 = fast::normalize(in.in_var_BINORMAL);
        float3 _356 = fast::normalize(in.in_var_NORMAL);
        float3 _357 = dfdx(in.in_var_WORLD_POSITION);
        float3 _358 = dfdy(in.in_var_WORLD_POSITION);
        float3 _359 = cross(_357, _358);
        float3 _377;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _376;
            if (dot(_359, _359) > 1.0000000031710768509710513471353e-30)
            {
                float3 _368 = fast::normalize(_359);
                float3 _375;
                if (dot(_368, _352) < 0.0)
                {
                    _375 = -_368;
                }
                else
                {
                    _375 = _368;
                }
                _376 = _375;
            }
            else
            {
                _376 = _356;
            }
            _377 = _376;
        }
        else
        {
            _377 = _356;
        }
        float3 _384;
        float3 _385;
        float3 _386;
        if (!gl_FrontFacing)
        {
            _384 = -_355;
            _385 = -_354;
            _386 = -_377;
        }
        else
        {
            _384 = _355;
            _385 = _354;
            _386 = _377;
        }
        float2 _393 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _408 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _393) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _393) + Material.uvTransform[5u].z));
        bool _417;
        if (Material.materialFlags.z != 0u)
        {
            _417 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _417 = false;
        }
        float3 _436;
        if (_417)
        {
            float3 _426 = fast::normalize(((_408.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _436 = fast::normalize(((_385 * _426.x) + (_384 * _426.y)) + (_386 * _426.z));
        }
        else
        {
            _436 = _386;
        }
        float2 _443 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _458 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _443) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _443) + Material.uvTransform[3u].z));
        float2 _475 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].x == 1u));
        float4 _490 = clearcoatTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[0u].xy, _475) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _475) + MaterialExt.uvTransformExt[1u].z));
        float2 _497 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].y == 1u));
        float4 _512 = clearcoatRoughnessTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[2u].xy, _497) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _497) + MaterialExt.uvTransformExt[3u].z));
        float2 _519 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].z == 1u));
        float4 _534 = clearcoatNormalTexture.sample(clearcoatSampler, float2(dot(MaterialExt.uvTransformExt[4u].xy, _519) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _519) + MaterialExt.uvTransformExt[5u].z));
        float2 _541 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[0u].w == 1u));
        float4 _556 = sheenColorTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[6u].xy, _541) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _541) + MaterialExt.uvTransformExt[7u].z));
        float2 _563 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].x == 1u));
        float4 _578 = sheenRoughnessTexture.sample(sheenSampler, float2(dot(MaterialExt.uvTransformExt[8u].xy, _563) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _563) + MaterialExt.uvTransformExt[9u].z));
        float2 _585 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].y == 1u));
        float4 _600 = specularTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[10u].xy, _585) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _585) + MaterialExt.uvTransformExt[11u].z));
        float2 _607 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].z == 1u));
        float4 _622 = specularColorTexture.sample(specularSampler, float2(dot(MaterialExt.uvTransformExt[12u].xy, _607) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _607) + MaterialExt.uvTransformExt[13u].z));
        float2 _629 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[1u].w == 1u));
        float4 _644 = iridescenceTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[14u].xy, _629) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _629) + MaterialExt.uvTransformExt[15u].z));
        float2 _651 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].x == 1u));
        float4 _666 = iridescenceThicknessTexture.sample(iridescenceSampler, float2(dot(MaterialExt.uvTransformExt[16u].xy, _651) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _651) + MaterialExt.uvTransformExt[17u].z));
        float2 _673 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].y == 1u));
        float4 _688 = anisotropyTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[18u].xy, _673) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _673) + MaterialExt.uvTransformExt[19u].z));
        float2 _695 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].z == 1u));
        float4 _710 = retroreflectionTexture.sample(anisotropySampler, float2(dot(MaterialExt.uvTransformExt[28u].xy, _695) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _695) + MaterialExt.uvTransformExt[29u].z));
        float2 _717 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].z == 1u));
        float4 _732 = transmissionTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[20u].xy, _717) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _717) + MaterialExt.uvTransformExt[21u].z));
        float2 _739 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[2u].w == 1u));
        float4 _754 = thicknessTexture.sample(transmissionSampler, float2(dot(MaterialExt.uvTransformExt[22u].xy, _739) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _739) + MaterialExt.uvTransformExt[23u].z));
        float2 _761 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].x == 1u));
        float4 _776 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, float2(dot(MaterialExt.uvTransformExt[24u].xy, _761) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _761) + MaterialExt.uvTransformExt[25u].z));
        float2 _783 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(MaterialExt.texCoordSetsExt[3u].y == 1u));
        float4 _798 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, float2(dot(MaterialExt.uvTransformExt[26u].xy, _783) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _783) + MaterialExt.uvTransformExt[27u].z));
        float2 _805 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _820 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _805) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _805) + Material.uvTransform[7u].z));
        float _837;
        float3 _838;
        if (Material.materialFlags2.x != 0u)
        {
            _837 = Material.extParams0.y;
            _838 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _837 = 1.5;
            _838 = float3(0.039999999105930328369140625);
        }
        bool _840 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _864;
        float3 _865;
        if (_840)
        {
            float3 _856;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _856 = MaterialExt.sheen.xyz * _556.xyz;
            }
            else
            {
                _856 = MaterialExt.sheen.xyz;
            }
            float _863;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _863 = MaterialExt.sheen.w * _578.w;
            }
            else
            {
                _863 = MaterialExt.sheen.w;
            }
            _864 = _863;
            _865 = _856;
        }
        else
        {
            _864 = 0.0;
            _865 = float3(0.0);
        }
        bool _867 = (MaterialExt.extFlags.x & 1u) != 0u;
        float3 _924;
        float _925;
        float3 _926;
        float _927;
        if (_867)
        {
            float _888;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _888 = MaterialExt.clearcoat.x * _490.x;
            }
            else
            {
                _888 = MaterialExt.clearcoat.x;
            }
            float _895;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _895 = MaterialExt.clearcoat.y * _512.y;
            }
            else
            {
                _895 = MaterialExt.clearcoat.y;
            }
            float3 _922;
            do
            {
                bool _903;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _903 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _903 = false;
                }
                if (_903)
                {
                    float3 _913 = fast::normalize(((_534.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _922 = ((_385 * _913.x) + (_384 * _913.y)) + (_386 * _913.z);
                    break;
                }
                _922 = _386;
                break;
            } while(false);
            _924 = float3(powr((_837 - 1.0) / (_837 + 1.0), 2.0));
            _925 = _888;
            _926 = _922;
            _927 = fast::clamp(_895, 0.0, 1.0);
        }
        else
        {
            _924 = float3(0.0);
            _925 = 0.0;
            _926 = _386;
            _927 = 0.0;
        }
        float3 _959;
        float3 _960;
        float _961;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _940;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _939 = float4(1.0);
                _939.w = _600.w;
                _940 = _939;
            }
            else
            {
                _940 = float4(1.0);
            }
            float4 _946;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _946 = float4(_622.x, _622.y, _622.z, _940.w);
            }
            else
            {
                _946 = _940;
            }
            float _957 = MaterialExt.specular.w * _946.w;
            _959 = precise::min((_838 * MaterialExt.specular.xyz) * _946.xyz, float3(1.0));
            _960 = float3(_957);
            _961 = _957;
        }
        else
        {
            _959 = _838;
            _960 = float3(1.0);
            _961 = 1.0;
        }
        bool _963 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _985;
        float _986;
        if (_963)
        {
            float _976;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _976 = MaterialExt.transmission.x * _732.x;
            }
            else
            {
                _976 = MaterialExt.transmission.x;
            }
            float _984;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _984 = MaterialExt.transmission.y;
            }
            else
            {
                _984 = 0.0;
            }
            _985 = _976;
            _986 = _984;
        }
        else
        {
            _985 = 0.0;
            _986 = 0.0;
        }
        bool _988 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _1007;
        float3 _1008;
        float _1009;
        if (_988)
        {
            float _1006;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _1006 = MaterialExt.transmission.z * _754.y;
            }
            else
            {
                _1006 = MaterialExt.transmission.z;
            }
            _1007 = _1006;
            _1008 = MaterialExt.attenuation.xyz;
            _1009 = MaterialExt.transmission.w;
        }
        else
        {
            _1007 = 0.0;
            _1008 = float3(0.0);
            _1009 = 0.0;
        }
        bool _1011 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _1066;
        float3 _1067;
        float _1068;
        if (_1011)
        {
            float _1027;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _1027 = MaterialExt.diffuseTransmission.w * _776.w;
            }
            else
            {
                _1027 = MaterialExt.diffuseTransmission.w;
            }
            float3 _1034;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _1034 = MaterialExt.diffuseTransmission.xyz * _798.xyz;
            }
            else
            {
                _1034 = MaterialExt.diffuseTransmission.xyz;
            }
            float _1065;
            if (_988)
            {
                _1065 = (_1007 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _1065 = 1.0;
            }
            _1066 = _1027;
            _1067 = _1034;
            _1068 = _1065;
        }
        else
        {
            _1066 = 0.0;
            _1067 = float3(0.0);
            _1068 = 1.0;
        }
        bool _1070 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _1097;
        float _1098;
        float _1099;
        if (_1070)
        {
            float _1087;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _1087 = MaterialExt.iridescence.x * _644.x;
            }
            else
            {
                _1087 = MaterialExt.iridescence.x;
            }
            float _1096;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _1096 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _666.y);
            }
            else
            {
                _1096 = MaterialExt.iridescence.w;
            }
            _1097 = _1087;
            _1098 = MaterialExt.iridescence.y;
            _1099 = _1096;
        }
        else
        {
            _1097 = 0.0;
            _1098 = 1.2999999523162841796875;
            _1099 = 0.0;
        }
        bool _1101 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _1143;
        float3 _1144;
        float _1145;
        if (_1101)
        {
            float2 _1114;
            float _1115;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _1114 = (_688.xy * 2.0) - float2(1.0);
                _1115 = _688.z;
            }
            else
            {
                _1114 = float2(1.0, 0.0);
                _1115 = 1.0;
            }
            float _1118 = cos(MaterialExt.anisotropy.y);
            float _1119 = sin(MaterialExt.anisotropy.y);
            float3 _1129 = fast::normalize(float3((_1118 * _1114.x) - (_1119 * _1114.y), (_1119 * _1114.x) + (_1118 * _1114.y), 0.0));
            float3 _1137 = ((_385 * _1129.x) + (_384 * _1129.y)) + (_436 * _1129.z);
            _1143 = _1137;
            _1144 = cross(_386, _1137);
            _1145 = fast::clamp(MaterialExt.anisotropy.x * _1115, 0.0, 1.0);
        }
        else
        {
            _1143 = _385;
            _1144 = _384;
            _1145 = 0.0;
        }
        float _1161;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _1160;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _1160 = MaterialExt.retroreflection.x * _710.x;
            }
            else
            {
                _1160 = MaterialExt.retroreflection.x;
            }
            _1161 = _1160;
        }
        else
        {
            _1161 = 0.0;
        }
        float _1162 = fast::clamp(fast::clamp(Material.pbrParams.y * _458.y, 0.0, 1.0), 0.0, 1.0);
        float _1164 = _1162 * _1162;
        float _1165 = dot(_436, _353);
        float _1166 = fast::clamp(_1165, 0.0, 1.0);
        float3 _1440;
        float3 _1441;
        float _1442;
        if (_1070)
        {
            float _1172;
            float _1178;
            bool _1179;
            float3 _1307;
            do
            {
                _1172 = mix(1.0, _1098, smoothstep(0.0, 0.02999999932944774627685546875, _1099));
                _1178 = 1.0 - ((1.0 / (_1172 * _1172)) * (1.0 - (_1166 * _1166)));
                _1179 = _1178 < 0.0;
                if (_1179)
                {
                    _1307 = float3(1.0);
                    break;
                }
                float _1182 = sqrt(_1178);
                float _1185 = (_1172 - 1.0) / (_1172 + 1.0);
                float _1186 = _1185 * _1185;
                float _1188 = fast::clamp(1.0 - _1166, 0.0, 1.0);
                float _1189 = _1188 * _1188;
                float _1194 = _1186 + ((1.0 - _1186) * ((_1188 * _1189) * _1189));
                float _1195 = 1.0 - _1194;
                bool _1196 = _1172 < 1.0;
                float _1198 = 0.0;
                float _1199 = 3.1415927410125732421875;
                float3 _1202 = sqrt(fast::clamp(_959, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1205 = (float3(1.0) + _1202) / (float3(1.0) - _1202);
                float3 _1206 = float3(_1172);
                float3 _1209 = (_1205 - _1206) / (_1205 + _1206);
                float3 _1210 = _1209 * _1209;
                float _1212 = fast::clamp(1.0 - _1182, 0.0, 1.0);
                float _1213 = _1212 * _1212;
                float3 _1218 = _1210 + ((float3(1.0) - _1210) * ((_1212 * _1213) * _1213));
                float3 _1222 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1205.x < _1172));
                float3 _1228;
                if (_1205.y < _1172)
                {
                    float3 _1227 = _1222;
                    _1227.y = 3.1415927410125732421875;
                    _1228 = _1227;
                }
                else
                {
                    _1228 = _1222;
                }
                float3 _1234;
                if (_1205.z < _1172)
                {
                    float3 _1233 = _1228;
                    _1233.z = 3.1415927410125732421875;
                    _1234 = _1233;
                }
                else
                {
                    _1234 = _1228;
                }
                float _1237 = ((2.0 * _1172) * _1099) * _1182;
                float3 _1239 = float3(_1196 ? 0.0 : 3.1415927410125732421875) + _1234;
                float3 _1241 = fast::clamp(_1218 * _1194, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1242 = sqrt(_1241);
                float3 _1246 = (_1218 * (_1195 * _1195)) / (float3(1.0) - _1241);
                float3 _1251 = (_1246 - float3(_1195)) * _1242;
                float3 _1252 = _1239 * 1.0;
                float _1258 = _1237 * _1237;
                float3 _1262 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1237 * 6.2831850833333646733080968260765e-09)) + _1252)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1258 * (-3.9478415652677374052086090028268e-17)));
                _1262.x = _1262.x + ((1.6440829142538859741762280464172e-08 * cos((_1237 * 0.014073706232011318206787109375) + _1252.x)) * exp(_1258 * (-1.7876617164347408106550574302673e-07)));
                float3 _1280 = _1239 * 2.0;
                float3 _1289 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1237 * 1.2566370166666729346616193652153e-08)) + _1280)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1258 * (-1.5791366261070949620834436011307e-16)));
                _1289.x = _1289.x + ((1.6440829142538859741762280464172e-08 * cos((_1237 * 0.02814741246402263641357421875) + _1280.x)) * exp(_1258 * (-7.1506468657389632426202297210693e-07)));
                _1307 = precise::max(((float3(_1194) + _1246) + (_1251 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1262 * float3(9358914.0))) * 2.0))) + ((_1251 * _1242) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1289 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1437;
            do
            {
                if (_1179)
                {
                    _1437 = float3(1.0);
                    break;
                }
                float _1312 = sqrt(_1178);
                float _1315 = (_1172 - 1.0) / (_1172 + 1.0);
                float _1316 = _1315 * _1315;
                float _1318 = fast::clamp(1.0 - _1166, 0.0, 1.0);
                float _1319 = _1318 * _1318;
                float _1324 = _1316 + ((1.0 - _1316) * ((_1318 * _1319) * _1319));
                float _1325 = 1.0 - _1324;
                bool _1326 = _1172 < 1.0;
                float _1328 = 0.0;
                float _1329 = 3.1415927410125732421875;
                float3 _1332 = sqrt(fast::clamp(_348.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1335 = (float3(1.0) + _1332) / (float3(1.0) - _1332);
                float3 _1336 = float3(_1172);
                float3 _1339 = (_1335 - _1336) / (_1335 + _1336);
                float3 _1340 = _1339 * _1339;
                float _1342 = fast::clamp(1.0 - _1312, 0.0, 1.0);
                float _1343 = _1342 * _1342;
                float3 _1348 = _1340 + ((float3(1.0) - _1340) * ((_1342 * _1343) * _1343));
                float3 _1352 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1335.x < _1172));
                float3 _1358;
                if (_1335.y < _1172)
                {
                    float3 _1357 = _1352;
                    _1357.y = 3.1415927410125732421875;
                    _1358 = _1357;
                }
                else
                {
                    _1358 = _1352;
                }
                float3 _1364;
                if (_1335.z < _1172)
                {
                    float3 _1363 = _1358;
                    _1363.z = 3.1415927410125732421875;
                    _1364 = _1363;
                }
                else
                {
                    _1364 = _1358;
                }
                float _1367 = ((2.0 * _1172) * _1099) * _1312;
                float3 _1369 = float3(_1326 ? 0.0 : 3.1415927410125732421875) + _1364;
                float3 _1371 = fast::clamp(_1348 * _1324, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1372 = sqrt(_1371);
                float3 _1376 = (_1348 * (_1325 * _1325)) / (float3(1.0) - _1371);
                float3 _1381 = (_1376 - float3(_1325)) * _1372;
                float3 _1382 = _1369 * 1.0;
                float _1388 = _1367 * _1367;
                float3 _1392 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1367 * 6.2831850833333646733080968260765e-09)) + _1382)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1388 * (-3.9478415652677374052086090028268e-17)));
                _1392.x = _1392.x + ((1.6440829142538859741762280464172e-08 * cos((_1367 * 0.014073706232011318206787109375) + _1382.x)) * exp(_1388 * (-1.7876617164347408106550574302673e-07)));
                float3 _1410 = _1369 * 2.0;
                float3 _1419 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1367 * 1.2566370166666729346616193652153e-08)) + _1410)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1388 * (-1.5791366261070949620834436011307e-16)));
                _1419.x = _1419.x + ((1.6440829142538859741762280464172e-08 * cos((_1367 * 0.02814741246402263641357421875) + _1410.x)) * exp(_1388 * (-7.1506468657389632426202297210693e-07)));
                _1437 = precise::max(((float3(_1324) + _1376) + (_1381 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1392 * float3(9358914.0))) * 2.0))) + ((_1381 * _1372) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1419 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1440 = _1437;
            _1441 = _1307;
            _1442 = (_1099 == 0.0) ? 0.0 : _1097;
        }
        else
        {
            _1440 = float3(0.0);
            _1441 = float3(0.0);
            _1442 = _1097;
        }
        float3 _1453;
        if (_867)
        {
            _1453 = _924 + ((float3(1.0) - _924) * powr(fast::clamp(1.0 - fast::clamp(dot(_926, _353), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1453 = float3(0.0);
        }
        float3x3 _1465 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _1468 = irradianceEnvTexture.sample(envSampler, (_436 * _1465));
        float3 _1473 = (_1468.xyz * Frame.iblParams.y) * _348.xyz;
        float3 _1504;
        if (_1011)
        {
            float4 _1481 = irradianceEnvTexture.sample(envSampler, ((-_436) * _1465));
            float3 _1484 = (_1481.xyz * Frame.iblParams.y) * _1067;
            float3 _1501;
            if (_988)
            {
                float3 _1500;
                do
                {
                    if (_1009 == 0.0)
                    {
                        _1500 = _1484;
                        break;
                    }
                    if (_1068 == 0.0)
                    {
                        _1500 = _1484;
                        break;
                    }
                    _1500 = powr(_1008, float3(precise::min(_1068 / _1009, 3.0000000054977557577780399428115e+38))) * _1484;
                    break;
                } while(false);
                _1501 = _1500;
            }
            else
            {
                _1501 = _1484;
            }
            _1504 = mix(_1473, _1501, float3(_1066));
        }
        else
        {
            _1504 = _1473;
        }
        float3 _1976;
        if (_963)
        {
            float3 _1944;
            float _1945;
            if (_986 != 0.0)
            {
                float _1515 = ((_837 - 1.0) * 0.02500000037252902984619140625) * _986;
                float _1516 = _837 - _1515;
                float _1517 = _837 + _1515;
                float3 _1518 = -_353;
                float3 _1519 = fast::normalize(_436);
                float3 _1521 = refract(_1518, _1519, 1.0 / _1516);
                float3 _1522 = -_1519;
                float _1523 = dot(_1521, _1521);
                bool _1528;
                if (_1523 > 0.0)
                {
                    _1528 = _1523 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1528 = false;
                }
                float3 _1532;
                if (_1528)
                {
                    _1532 = fast::normalize(_1521);
                }
                else
                {
                    _1532 = _1522;
                }
                float _1575;
                float _1576;
                bool _1583;
                float3 _1548 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1558 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1532 * _1007) * _1548), 1.0);
                float2 _1562 = _1558.xy / float2(_1558.w);
                float2 _1569 = float2((_1562.x * 0.5) + 0.5, 0.5 - (_1562.y * 0.5));
                float3 _1636;
                do
                {
                    _1575 = float(Frame.frameFlags.z & 65535u);
                    _1576 = log2(_1575);
                    float _1581 = _1576 * (_1162 * fast::clamp((_1516 * 2.0) - 2.0, 0.0, 1.0));
                    _1583 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_1583)
                    {
                        _1636 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1569, level(_1581)).xyz;
                        break;
                    }
                    float _1592 = exp2(_1581) - 1.0;
                    if (_1592 < 0.5)
                    {
                        _1636 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1569, level(0.0)).xyz;
                        break;
                    }
                    float _1602 = (0.5 * _1592) / _1575;
                    float _1605 = -_1602;
                    _1636 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1569 + float2(_1605)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1569 + float2(_1602, _1605)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1569 + float2(_1605, _1602)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1569 + float2(_1602)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1639 = refract(_1518, _1519, 1.0 / _837);
                float _1640 = dot(_1639, _1639);
                bool _1645;
                if (_1640 > 0.0)
                {
                    _1645 = _1640 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1645 = false;
                }
                float3 _1649;
                if (_1645)
                {
                    _1649 = fast::normalize(_1639);
                }
                else
                {
                    _1649 = _1522;
                }
                float4 _1657 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1649 * _1007) * _1548), 1.0);
                float2 _1661 = _1657.xy / float2(_1657.w);
                float2 _1668 = float2((_1661.x * 0.5) + 0.5, 0.5 - (_1661.y * 0.5));
                float3 _1728;
                do
                {
                    float _1675 = _1576 * (_1162 * fast::clamp((_837 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1583)
                    {
                        _1728 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1668, level(_1675)).xyz;
                        break;
                    }
                    float _1684 = exp2(_1675) - 1.0;
                    if (_1684 < 0.5)
                    {
                        _1728 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1668, level(0.0)).xyz;
                        break;
                    }
                    float _1694 = (0.5 * _1684) / _1575;
                    float _1697 = -_1694;
                    _1728 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1668 + float2(_1697)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1668 + float2(_1694, _1697)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1668 + float2(_1697, _1694)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1668 + float2(_1694)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1731 = refract(_1518, _1519, 1.0 / _1517);
                float _1732 = dot(_1731, _1731);
                bool _1737;
                if (_1732 > 0.0)
                {
                    _1737 = _1732 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1737 = false;
                }
                float3 _1741;
                if (_1737)
                {
                    _1741 = fast::normalize(_1731);
                }
                else
                {
                    _1741 = _1522;
                }
                float3 _1743 = (_1741 * _1007) * _1548;
                float4 _1750 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1743, 1.0);
                float2 _1754 = _1750.xy / float2(_1750.w);
                float2 _1761 = float2((_1754.x * 0.5) + 0.5, 0.5 - (_1754.y * 0.5));
                float3 _1821;
                do
                {
                    float _1768 = _1576 * (_1162 * fast::clamp((_1517 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1583)
                    {
                        _1821 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1761, level(_1768)).xyz;
                        break;
                    }
                    float _1777 = exp2(_1768) - 1.0;
                    if (_1777 < 0.5)
                    {
                        _1821 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1761, level(0.0)).xyz;
                        break;
                    }
                    float _1787 = (0.5 * _1777) / _1575;
                    float _1790 = -_1787;
                    _1821 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1761 + float2(_1790)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1761 + float2(_1787, _1790)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1761 + float2(_1790, _1787)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1761 + float2(_1787)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1944 = float3(_1636.x, _1728.y, _1821.z);
                _1945 = length(_1743);
            }
            else
            {
                float3 _1825 = fast::normalize(_436);
                float3 _1827 = refract(-_353, _1825, 1.0 / _837);
                float _1829 = dot(_1827, _1827);
                bool _1834;
                if (_1829 > 0.0)
                {
                    _1834 = _1829 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1834 = false;
                }
                float3 _1838;
                if (_1834)
                {
                    _1838 = fast::normalize(_1827);
                }
                else
                {
                    _1838 = -_1825;
                }
                float3 _1856 = (_1838 * _1007) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _1865 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1856, 1.0);
                float2 _1869 = _1865.xy / float2(_1865.w);
                float2 _1876 = float2((_1869.x * 0.5) + 0.5, 0.5 - (_1869.y * 0.5));
                float3 _1943;
                do
                {
                    float _1882 = float(Frame.frameFlags.z & 65535u);
                    float _1888 = log2(_1882) * (_1162 * fast::clamp((_837 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _1943 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1876, level(_1888)).xyz;
                        break;
                    }
                    float _1899 = exp2(_1888) - 1.0;
                    if (_1899 < 0.5)
                    {
                        _1943 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1876, level(0.0)).xyz;
                        break;
                    }
                    float _1909 = (0.5 * _1899) / _1882;
                    float _1912 = -_1909;
                    _1943 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1876 + float2(_1912)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1876 + float2(_1909, _1912)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1876 + float2(_1912, _1909)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1876 + float2(_1909)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1944 = _1943;
                _1945 = length(_1856);
            }
            float3 _1959;
            do
            {
                if (_1009 == 0.0)
                {
                    _1959 = _1944;
                    break;
                }
                if (_1945 == 0.0)
                {
                    _1959 = _1944;
                    break;
                }
                _1959 = powr(_1008, float3(precise::min(_1945 / _1009, 3.0000000054977557577780399428115e+38))) * _1944;
                break;
            } while(false);
            float4 _1965 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(_1166, _1162), float2(0.0), float2(1.0)), level(0.0));
            _1976 = mix(_1504, ((float3(1.0) - ((_959 * _1965.x) + (float3(1.0) * _1965.y))) * _1959) * _348.xyz, float3(_985));
        }
        else
        {
            _1976 = _1504;
        }
        float2 _1978 = fast::clamp(float2(_1166, _1162), float2(0.0), float2(1.0));
        float4 _1982 = brdfLutTexture.sample(brdfLutSampler, _1978);
        float _1983 = 1.0 - _1162;
        float3 _1984 = float3(_1983);
        float _1987 = 1.0 - _1166;
        float _1988 = powr(_1987, 5.0);
        float _1991 = _1982.x;
        float _1993 = _1982.y;
        float3 _1996 = (((_348.xyz + ((precise::max(_1984, _348.xyz) - _348.xyz) * _1988)) * _1991) + float3(_1993)) * 1.0;
        float _1998 = 1.0 - (_1991 + _1993);
        float3 _1999 = float3(1.0) - _348.xyz;
        float3 _2002 = (_348.xyz + (_1999 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _2008 = _1996 + (((_1996 * _1998) * _2002) / (float3(1.0) - (_2002 * _1998)));
        float4 _2012 = brdfLutTexture.sample(brdfLutSampler, _1978);
        float _2017 = _2012.x;
        float _2019 = _2012.y;
        float3 _2022 = (((_959 + ((precise::max(_1984, _959) - _959) * _1988)) * _2017) + float3(_2019)) * _961;
        float _2024 = 1.0 - (_2017 + _2019);
        float3 _2025 = float3(1.0) - _959;
        float3 _2028 = (_959 + (_2025 * float3(0.0476190485060214996337890625))) * _961;
        float3 _2034 = _2022 + (((_2022 * _2024) * _2028) / (float3(1.0) - (_2028 * _2024)));
        float3 _2078;
        if (_1101)
        {
            float _2041 = 1.0 - (_1145 * _1983);
            _2078 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_353, fast::normalize(mix(cross(cross(_1144, _353), _1144), _436, float3(((_2041 * _2041) * _2041) * _2041))))) * _1465), level(_1162 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _2078 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_353, _436)) * _1465), level(_1162 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _2079 = _2008 * _2078;
        float3 _2080 = mix(_1976, _2078, _2034);
        float3 _2096;
        float3 _2097;
        if (_1070)
        {
            float3 _2084 = float3(_1442);
            _2096 = mix(_2080, (_1976 * (1.0 - precise::max(_1441.x, precise::max(_1441.y, _1441.z)))) + (_1441 * _2078), _2084);
            _2097 = mix(_2079, _2078 * _1440, _2084);
        }
        else
        {
            _2096 = _2080;
            _2097 = _2079;
        }
        bool _2098 = _1161 != 0.0;
        float3 _2170;
        float3 _2171;
        if (_2098)
        {
            float3 _2103 = ((_436 * 2.0) * _1165) - _353;
            float3 _2147;
            if (_1101)
            {
                float _2110 = 1.0 - (_1145 * _1983);
                _2147 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_2103, fast::normalize(mix(cross(cross(_1144, _2103), _1144), _436, float3(((_2110 * _2110) * _2110) * _2110))))) * _1465), level(_1162 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _2147 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_2103, _436)) * _1465), level(_1162 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _2148 = _2008 * _2147;
            float3 _2149 = mix(_1976, _2147, _2034);
            float3 _2165;
            float3 _2166;
            if (_1070)
            {
                float3 _2153 = float3(_1442);
                _2165 = mix(_2149, (_1976 * (1.0 - precise::max(_1441.x, precise::max(_1441.y, _1441.z)))) + (_1441 * _2147), _2153);
                _2166 = mix(_2148, _2147 * _1440, _2153);
            }
            else
            {
                _2165 = _2149;
                _2166 = _2148;
            }
            float3 _2167 = float3(_1161);
            _2170 = mix(_2097, _2166, _2167);
            _2171 = mix(_2096, _2165, _2167);
        }
        else
        {
            _2170 = _2097;
            _2171 = _2096;
        }
        float3 _2189;
        if (_867)
        {
            _2189 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_353, _926)) * _1465), level(_927 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _2189 = float3(0.0);
        }
        float _2228;
        float3 _2229;
        if (_840)
        {
            float2 _2199 = float2(_1166, _864);
            _2228 = 1.0 - (precise::max(precise::max(_865.x, _865.y), _865.z) * sheenELutTexture.sample(brdfLutSampler, _2199, level(0.0)).x);
            _2229 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_353, _436)) * _1465), level(_864 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _865) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_2199, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _2228 = 1.0;
            _2229 = float3(0.0);
        }
        float3 _2230 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _458.z, 0.0, 1.0), 0.0, 1.0));
        float3 _2234 = _1453 * (_867 ? _925 : 0.0);
        float3 _2241 = mix(_2229 + (mix(_2171, _2170, _2230) * _2228), _2189, _2234) * (1.0 + (Material.pbrParams.w * (_820.x - 1.0)));
        float3 _3203;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _2249 = ((_436 * 2.0) * _1165) - _353;
            uint _2250 = min(Lights.lightInfo.x, 64u);
            float3 _2252;
            _2252 = float3(0.0);
            float3 _2253;
            for (uint _2255 = 0u; _2255 < _2250; _2252 = _2253, _2255++)
            {
                uint _2260 = 4u * _2255;
                uint _2263 = _2260 + 2u;
                uint _2266 = _2260 + 3u;
                float3 _2278;
                if (uint(Lights.lights[_2266].y) != 0u)
                {
                    _2278 = Lights.lights[_2263].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _2278 = -Lights.lights[_2260].xyz;
                }
                float3 _2279 = fast::normalize(_2278);
                float3 _2281 = fast::normalize(_2279 + _353);
                float _2283 = fast::clamp(dot(_436, _2279), 0.0, 1.0);
                float _2284 = dot(_436, _2281);
                float _2285 = fast::clamp(_2284, 0.0, 1.0);
                uint _2286 = _2260 + 1u;
                uint _2292 = uint(Lights.lights[_2266].y);
                bool _2293 = _2292 != 0u;
                float _2313;
                if (_2293)
                {
                    float _2297 = length(_2278);
                    float _2312;
                    do
                    {
                        if (Lights.lights[_2260].w <= 0.0)
                        {
                            _2312 = 1.0 / powr(_2297, 2.0);
                            break;
                        }
                        _2312 = precise::max(precise::min(1.0 - powr(_2297 / Lights.lights[_2260].w, 4.0), 1.0), 0.0) / powr(_2297, 2.0);
                        break;
                    } while(false);
                    _2313 = _2312;
                }
                else
                {
                    _2313 = 1.0;
                }
                bool _2314 = _2292 == 2u;
                float _2337;
                if (_2314)
                {
                    float _2336;
                    do
                    {
                        float _2325 = dot(fast::normalize(Lights.lights[_2260].xyz), fast::normalize(-_2278));
                        if (_2325 > Lights.lights[_2266].x)
                        {
                            if (_2325 < Lights.lights[_2263].w)
                            {
                                float _2334 = (_2325 - Lights.lights[_2266].x) / (Lights.lights[_2263].w - Lights.lights[_2266].x);
                                _2336 = _2334 * _2334;
                                break;
                            }
                            _2336 = 1.0;
                            break;
                        }
                        _2336 = 0.0;
                        break;
                    } while(false);
                    _2337 = _2336;
                }
                else
                {
                    _2337 = 1.0;
                }
                float3 _2342 = Lights.lights[_2286].xyz * ((_2313 * _2337) * Lights.lights[_2286].w);
                float3 _2345 = (_2342 * _2283) * (_348.xyz * float3(0.3183098733425140380859375));
                float3 _2373;
                if (_1011)
                {
                    float3 _2353 = (_2342 * fast::clamp(dot(-_436, _2279), 0.0, 1.0)) * (_1067 * float3(0.3183098733425140380859375));
                    float3 _2370;
                    if (_988)
                    {
                        float3 _2369;
                        do
                        {
                            if (_1009 == 0.0)
                            {
                                _2369 = _2353;
                                break;
                            }
                            if (_1068 == 0.0)
                            {
                                _2369 = _2353;
                                break;
                            }
                            _2369 = powr(_1008, float3(precise::min(_1068 / _1009, 3.0000000054977557577780399428115e+38))) * _2353;
                            break;
                        } while(false);
                        _2370 = _2369;
                    }
                    else
                    {
                        _2370 = _2353;
                    }
                    _2373 = mix(_2345, _2370, float3(_1066));
                }
                else
                {
                    _2373 = _2345;
                }
                float3 _2538;
                float3 _2539;
                float3 _2540;
                if (_963)
                {
                    float3 _2379 = fast::normalize(_436);
                    float3 _2381 = refract(-_353, _2379, 1.0 / _837);
                    float _2383 = dot(_2381, _2381);
                    bool _2388;
                    if (_2383 > 0.0)
                    {
                        _2388 = _2383 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _2388 = false;
                    }
                    float3 _2392;
                    if (_2388)
                    {
                        _2392 = fast::normalize(_2381);
                    }
                    else
                    {
                        _2392 = -_2379;
                    }
                    float3 _2410 = (_2392 * _1007) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _2411 = _2278 - _2410;
                    float3 _2412 = fast::normalize(_2411);
                    float _2416 = _1164 * fast::clamp((_837 * 2.0) - 2.0, 0.0, 1.0);
                    float3 _2417 = fast::normalize(_353);
                    float3 _2418 = fast::normalize(_2412);
                    float3 _2424 = fast::normalize(_2418 + ((_2379 * 2.0) * dot(-_2418, _2379)));
                    float3 _2426 = fast::normalize(_2424 + _2417);
                    float _2428 = fast::clamp(dot(_2379, _2426), 0.0, 1.0);
                    float _2429 = _2416 * _2416;
                    float _2433 = ((_2428 * _2428) * (_2429 - 1.0)) + 1.0;
                    float _2445 = fast::clamp(dot(_2379, _2424), 0.0, 1.0);
                    float _2447 = fast::clamp(dot(_2379, _2417), 0.0, 1.0);
                    float _2466;
                    do
                    {
                        float _2451 = 1.0 - _2429;
                        float _2461 = (_2445 * sqrt(((_2447 * _2447) * _2451) + _2429)) + (_2447 * sqrt(((_2445 * _2445) * _2451) + _2429));
                        if (_2461 > 0.0)
                        {
                            _2466 = 0.5 / _2461;
                            break;
                        }
                        _2466 = 0.0;
                        break;
                    } while(false);
                    float3 _2471 = _2342 * ((((float3(1.0) - (_959 + (_2025 * powr(fast::clamp(1.0 - fast::clamp(dot(_2417, _2426), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _348.xyz) * (_2429 / ((3.1415927410125732421875 * _2433) * _2433))) * _2466);
                    float3 _2489;
                    if (_988)
                    {
                        float _2474 = length(_2410);
                        float3 _2488;
                        do
                        {
                            if (_1009 == 0.0)
                            {
                                _2488 = _2471;
                                break;
                            }
                            if (_2474 == 0.0)
                            {
                                _2488 = _2471;
                                break;
                            }
                            _2488 = powr(_1008, float3(precise::min(_2474 / _1009, 3.0000000054977557577780399428115e+38))) * _2471;
                            break;
                        } while(false);
                        _2489 = _2488;
                    }
                    else
                    {
                        _2489 = _2471;
                    }
                    float _2511;
                    if (_2293)
                    {
                        float _2495 = length(_2411);
                        float _2510;
                        do
                        {
                            if (Lights.lights[_2260].w <= 0.0)
                            {
                                _2510 = 1.0 / powr(_2495, 2.0);
                                break;
                            }
                            _2510 = precise::max(precise::min(1.0 - powr(_2495 / Lights.lights[_2260].w, 4.0), 1.0), 0.0) / powr(_2495, 2.0);
                            break;
                        } while(false);
                        _2511 = _2510;
                    }
                    else
                    {
                        _2511 = 1.0;
                    }
                    float _2534;
                    if (_2314)
                    {
                        float _2533;
                        do
                        {
                            float _2522 = dot(fast::normalize(Lights.lights[_2260].xyz), fast::normalize(-_2411));
                            if (_2522 > Lights.lights[_2266].x)
                            {
                                if (_2522 < Lights.lights[_2263].w)
                                {
                                    float _2531 = (_2522 - Lights.lights[_2266].x) / (Lights.lights[_2263].w - Lights.lights[_2266].x);
                                    _2533 = _2531 * _2531;
                                    break;
                                }
                                _2533 = 1.0;
                                break;
                            }
                            _2533 = 0.0;
                            break;
                        } while(false);
                        _2534 = _2533;
                    }
                    else
                    {
                        _2534 = 1.0;
                    }
                    _2538 = mix(_2373, _2489, float3(_985));
                    _2539 = Lights.lights[_2286].xyz * ((_2511 * _2534) * Lights.lights[_2286].w);
                    _2540 = _2412;
                }
                else
                {
                    _2538 = _2373;
                    _2539 = _2342;
                    _2540 = _2279;
                }
                float3 _2543 = _959 * _961;
                float3 _2545 = _960 - _2543;
                float _2548 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_353, _2281), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _2555 = Lights.lightInfo.y != 0u;
                float3 _2632;
                if (_2555)
                {
                    float3 _2631;
                    if (_1101)
                    {
                        float _2563 = mix(_1164, 1.0, _1145 * _1145);
                        float _2564 = fast::clamp(_1164, 0.001000000047497451305389404296875, 1.0);
                        float _2566 = fast::clamp(dot(_436, _2540), 0.0, 1.0);
                        float _2587 = _2563 * _2564;
                        float3 _2591 = float3(_2564 * dot(_1143, _2281), _2563 * dot(_1144, _2281), _2587 * fast::clamp(_2284, 0.001000000047497451305389404296875, 1.0));
                        float _2593 = _2587 / dot(_2591, _2591);
                        _2631 = (_2539 * _2283) * float3(fast::clamp(0.5 / ((_2566 * length(float3(_2563 * dot(_1143, _353), _2564 * dot(_1144, _353), _1165))) + (_1165 * length(float3(_2563 * dot(_1143, _2540), _2564 * dot(_1144, _2540), _2566)))), 0.0, 1.0) * (((_2587 * _2593) * _2593) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _2603;
                        float _2620;
                        do
                        {
                            _2603 = _1164 * _1164;
                            float _2605 = 1.0 - _2603;
                            float _2615 = (_2283 * sqrt(((_1166 * _1166) * _2605) + _2603)) + (_1166 * sqrt(((_2283 * _2283) * _2605) + _2603));
                            if (_2615 > 0.0)
                            {
                                _2620 = 0.5 / _2615;
                                break;
                            }
                            _2620 = 0.0;
                            break;
                        } while(false);
                        float _2624 = ((_2285 * _2285) * (_2603 - 1.0)) + 1.0;
                        _2631 = (_2539 * _2283) * float3(_2620 * (_2603 / ((3.1415927410125732421875 * _2624) * _2624)));
                    }
                    _2632 = _2631;
                }
                else
                {
                    _2632 = float3(0.0);
                }
                float3 _2633 = (_348.xyz + (_1999 * _2548)) * _2632;
                float3 _2634 = mix(_2538, _2632, _2543 + (_2545 * _2548));
                float3 _2650;
                float3 _2651;
                if (_1070)
                {
                    float3 _2638 = float3(_1442);
                    _2650 = mix(_2634, (_2538 * (1.0 - precise::max(_1441.x, precise::max(_1441.y, _1441.z)))) + (_1441 * _2632), _2638);
                    _2651 = mix(_2633, _2632 * _1440, _2638);
                }
                else
                {
                    _2650 = _2634;
                    _2651 = _2633;
                }
                float3 _2769;
                float3 _2770;
                if (_2098)
                {
                    float3 _2655 = fast::normalize(_2279 + _2249);
                    float _2656 = dot(_436, _2249);
                    float _2657 = fast::clamp(_2656, 0.0, 1.0);
                    float _2658 = dot(_436, _2655);
                    float _2659 = fast::clamp(_2658, 0.0, 1.0);
                    float _2665 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_2249, _2655), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _2746;
                    if (_2555)
                    {
                        float3 _2745;
                        if (_1101)
                        {
                            float _2677 = mix(_1164, 1.0, _1145 * _1145);
                            float _2678 = fast::clamp(_1164, 0.001000000047497451305389404296875, 1.0);
                            float _2680 = fast::clamp(dot(_436, _2540), 0.0, 1.0);
                            float _2701 = _2677 * _2678;
                            float3 _2705 = float3(_2678 * dot(_1143, _2655), _2677 * dot(_1144, _2655), _2701 * fast::clamp(_2658, 0.001000000047497451305389404296875, 1.0));
                            float _2707 = _2701 / dot(_2705, _2705);
                            _2745 = (_2539 * _2283) * float3(fast::clamp(0.5 / ((_2680 * length(float3(_2677 * dot(_1143, _2249), _2678 * dot(_1144, _2249), _2656))) + (_2656 * length(float3(_2677 * dot(_1143, _2540), _2678 * dot(_1144, _2540), _2680)))), 0.0, 1.0) * (((_2701 * _2707) * _2707) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _2717;
                            float _2734;
                            do
                            {
                                _2717 = _1164 * _1164;
                                float _2719 = 1.0 - _2717;
                                float _2729 = (_2283 * sqrt(((_2657 * _2657) * _2719) + _2717)) + (_2657 * sqrt(((_2283 * _2283) * _2719) + _2717));
                                if (_2729 > 0.0)
                                {
                                    _2734 = 0.5 / _2729;
                                    break;
                                }
                                _2734 = 0.0;
                                break;
                            } while(false);
                            float _2738 = ((_2659 * _2659) * (_2717 - 1.0)) + 1.0;
                            _2745 = (_2539 * _2283) * float3(_2734 * (_2717 / ((3.1415927410125732421875 * _2738) * _2738)));
                        }
                        _2746 = _2745;
                    }
                    else
                    {
                        _2746 = float3(0.0);
                    }
                    float3 _2747 = (_348.xyz + (_1999 * _2665)) * _2746;
                    float3 _2748 = mix(_2538, _2746, _2543 + (_2545 * _2665));
                    float3 _2764;
                    float3 _2765;
                    if (_1070)
                    {
                        float3 _2752 = float3(_1442);
                        _2764 = mix(_2748, (_2538 * (1.0 - precise::max(_1441.x, precise::max(_1441.y, _1441.z)))) + (_1441 * _2746), _2752);
                        _2765 = mix(_2747, _2746 * _1440, _2752);
                    }
                    else
                    {
                        _2764 = _2748;
                        _2765 = _2747;
                    }
                    float3 _2766 = float3(_1161);
                    _2769 = mix(_2651, _2765, _2766);
                    _2770 = mix(_2650, _2764, _2766);
                }
                else
                {
                    _2769 = _2651;
                    _2770 = _2650;
                }
                float3 _2811;
                if (_867)
                {
                    float _2782;
                    float _2774 = fast::clamp(dot(_926, _2540), 0.0, 1.0);
                    float _2776 = fast::clamp(dot(_926, _353), 0.0, 1.0);
                    float _2778 = fast::clamp(dot(_926, _2281), 0.0, 1.0);
                    float _2779 = _927 * _927;
                    float _2799;
                    do
                    {
                        _2782 = _2779 * _2779;
                        float _2784 = 1.0 - _2782;
                        float _2794 = (_2774 * sqrt(((_2776 * _2776) * _2784) + _2782)) + (_2776 * sqrt(((_2774 * _2774) * _2784) + _2782));
                        if (_2794 > 0.0)
                        {
                            _2799 = 0.5 / _2794;
                            break;
                        }
                        _2799 = 0.0;
                        break;
                    } while(false);
                    float _2803 = ((_2778 * _2778) * (_2782 - 1.0)) + 1.0;
                    _2811 = _2539 * (float3(_2799 * (_2782 / ((3.1415927410125732421875 * _2803) * _2803))) * _2774);
                }
                else
                {
                    _2811 = float3(0.0);
                }
                float _2950;
                float3 _2951;
                if (_840)
                {
                    float _2814 = precise::max(_864, 9.9999999747524270787835121154785e-07);
                    float _2815 = _2814 * _2814;
                    float _2869;
                    do
                    {
                        if (abs(_1166) < 0.5)
                        {
                            float _2830 = 1.0 - _2815;
                            float _2831 = _2830 * _2830;
                            _2869 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2831) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2831) * powr(_1166, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2831))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2831) * _1166)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2831));
                            break;
                        }
                        float _2845 = 1.0 - _2815;
                        float _2846 = _2845 * _2845;
                        float _2847 = mix(21.5473003387451171875, 25.3244991302490234375, _2846);
                        float _2848 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2846);
                        float _2849 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2846);
                        float _2850 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2846);
                        float _2851 = mix(-4.320539951324462890625, -4.859670162200927734375, _2846);
                        _2869 = exp((2.0 * (((_2847 / (1.0 + (_2848 * powr(0.5, _2849)))) + (_2850 * 0.5)) + _2851)) - (((_2847 / (1.0 + (_2848 * powr(_1987, _2849)))) + (_2850 * _1987)) + _2851));
                        break;
                    } while(false);
                    float _2917;
                    do
                    {
                        if (abs(_2283) < 0.5)
                        {
                            float _2877 = 1.0 - _2815;
                            float _2878 = _2877 * _2877;
                            _2917 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2878) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2878) * powr(_2283, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2878))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2878) * _2283)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2878));
                            break;
                        }
                        float _2892 = 1.0 - _2815;
                        float _2893 = _2892 * _2892;
                        float _2894 = mix(21.5473003387451171875, 25.3244991302490234375, _2893);
                        float _2895 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2893);
                        float _2896 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2893);
                        float _2897 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2893);
                        float _2898 = mix(-4.320539951324462890625, -4.859670162200927734375, _2893);
                        float _2907 = 1.0 - _2283;
                        _2917 = exp((2.0 * (((_2894 / (1.0 + (_2895 * powr(0.5, _2896)))) + (_2897 * 0.5)) + _2898)) - (((_2894 / (1.0 + (_2895 * powr(_2907, _2896)))) + (_2897 * _2907)) + _2898));
                        break;
                    } while(false);
                    float _2932 = precise::max(precise::max(_865.x, _865.y), _865.z);
                    _2950 = precise::min(1.0 - (_2932 * sheenELutTexture.sample(brdfLutSampler, float2(_1166, _864), level(0.0)).x), 1.0 - (_2932 * sheenELutTexture.sample(brdfLutSampler, float2(_2283, _864), level(0.0)).x));
                    _2951 = _2539 * (((_865 * (((2.0 + (1.0 / _2815)) * powr(1.0 - (_2285 * _2285), 0.5 / _2815)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _2869) + _2917) * ((4.0 * _1166) * _2283)), 0.0, 1.0)) * _2283);
                }
                else
                {
                    _2950 = 1.0;
                    _2951 = float3(0.0);
                }
                uint _2959 = uint(precise::max(Lights.lights[_2266].z, 0.0));
                uint _2962 = uint(precise::max(Lights.lights[_2266].w, 1.0));
                bool _2963 = Lights.lights[_2266].z >= 0.0;
                uint _3030;
                bool _3031;
                if (_2292 == 0u)
                {
                    float _2972 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2974;
                    bool _2977;
                    _2974 = _2959;
                    _2977 = false;
                    bool _2978;
                    uint _2975;
                    for (uint _2979 = 0u; _2979 < _2962; _2974 = _2975, _2977 = _2978, _2979++)
                    {
                        bool _2984 = !_2977;
                        bool _2991;
                        if (_2984)
                        {
                            _2991 = _2972 <= Shadows.shadowRects[_2959 + _2979].w;
                        }
                        else
                        {
                            _2991 = false;
                        }
                        if (_2991)
                        {
                            _2975 = _2959 + _2979;
                        }
                        else
                        {
                            _2975 = _2974;
                        }
                        _2978 = _2984 ? _2991 : true;
                    }
                    _3030 = _2974;
                    _3031 = _2963 ? _2977 : false;
                }
                else
                {
                    uint _3029;
                    if (_2292 == 1u)
                    {
                        float3 _3000 = in.in_var_WORLD_POSITION - Lights.lights[_2263].xyz;
                        float3 _3001 = abs(_3000);
                        float _3011 = _3001.x;
                        float _3012 = _3001.y;
                        bool _3018;
                        if (_3011 >= _3012)
                        {
                            _3018 = _3011 >= _3001.z;
                        }
                        else
                        {
                            _3018 = false;
                        }
                        uint _3025;
                        if (_3018)
                        {
                            _3025 = (_3000.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _3025 = (_3012 >= _3001.z) ? ((_3000.y >= 0.0) ? 2u : 3u) : ((_3000.z >= 0.0) ? 4u : 5u);
                        }
                        _3029 = _2959 + min(_3025, (_2962 - 1u));
                    }
                    else
                    {
                        _3029 = _2959;
                    }
                    _3030 = _3029;
                    _3031 = _2963;
                }
                float _3200;
                if (_3031)
                {
                    bool _3039 = Shadows.shadowParams[_3030].y > 0.5;
                    float _3049;
                    if (_3039)
                    {
                        _3049 = Shadows.shadowParams[_3030].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_2263].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _3049 = Shadows.shadowParams[_3030].x;
                    }
                    float4 _3061 = Shadows.shadowMatrices[_3030] * float4(in.in_var_WORLD_POSITION + (_386 * (Lights.shadowInfo.x * _3049)), 1.0);
                    float _3063 = _3061.w;
                    float3 _3067 = _3061.xyz / float3(precise::max(abs(_3063), 9.9999996826552253889678874634872e-21));
                    bool _3073;
                    if (_3063 > 0.0)
                    {
                        _3073 = _3067.z >= 0.0;
                    }
                    else
                    {
                        _3073 = false;
                    }
                    bool _3078;
                    if (_3073)
                    {
                        _3078 = _3067.z <= 1.0;
                    }
                    else
                    {
                        _3078 = false;
                    }
                    bool _3084;
                    if (_3078)
                    {
                        _3084 = abs(_3067.x) <= 1.0;
                    }
                    else
                    {
                        _3084 = false;
                    }
                    bool _3090;
                    if (_3084)
                    {
                        _3090 = abs(_3067.y) <= 1.0;
                    }
                    else
                    {
                        _3090 = false;
                    }
                    float _3092 = fast::clamp(_3067.z, 0.0, 1.0);
                    float _3110;
                    do
                    {
                        if (_3039)
                        {
                            float _3099 = Shadows.shadowParams[_3030].z - Shadows.shadowParams[_3030].w;
                            _3110 = ((Shadows.shadowParams[_3030].z * Shadows.shadowParams[_3030].w) / _3099) / (_3092 + (Shadows.shadowParams[_3030].w / _3099));
                            break;
                        }
                        _3110 = Shadows.shadowParams[_3030].z + (_3092 * (Shadows.shadowParams[_3030].w - Shadows.shadowParams[_3030].z));
                        break;
                    } while(false);
                    float _3114 = _3110 - (Lights.shadowInfo.y * _3049);
                    int2 _3128 = int2(Shadows.shadowRects[_3030].xy);
                    int2 _3132 = (_3128 + int2(Shadows.shadowRects[_3030].zz)) - int2(1);
                    int2 _3135 = clamp(int2(floor(Shadows.shadowRects[_3030].xy + (float2(fast::clamp((_3067.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_3067.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_3030].z))), _3128, _3132);
                    int _3139 = int(Lights.lightInfo.z != 0u);
                    int _3140 = -_3139;
                    float _3142;
                    float _3145;
                    _3142 = 0.0;
                    _3145 = 0.0;
                    float _3143;
                    float _3146;
                    for (int _3147 = _3140; _3147 <= _3139; _3142 = _3143, _3145 = _3146, _3147++)
                    {
                        _3143 = _3142;
                        _3146 = _3145;
                        float _3153;
                        float _3155;
                        for (int _3156 = _3140; _3156 <= _3139; _3143 = _3153, _3146 = _3155, _3156++)
                        {
                            float4 _3173 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_3135 + int2(_3156, _3147), _3128, _3132)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _3174 = _3173.x;
                            float _3192;
                            do
                            {
                                if (_3039)
                                {
                                    float _3181 = Shadows.shadowParams[_3030].z - Shadows.shadowParams[_3030].w;
                                    _3192 = ((Shadows.shadowParams[_3030].z * Shadows.shadowParams[_3030].w) / _3181) / (_3174 + (Shadows.shadowParams[_3030].w / _3181));
                                    break;
                                }
                                _3192 = Shadows.shadowParams[_3030].z + (_3174 * (Shadows.shadowParams[_3030].w - Shadows.shadowParams[_3030].z));
                                break;
                            } while(false);
                            _3155 = _3146 + float(_3192 >= _3114);
                            _3153 = _3143 + 1.0;
                        }
                    }
                    float _3199;
                    if (_3090)
                    {
                        _3199 = _3145 / _3142;
                    }
                    else
                    {
                        _3199 = 1.0;
                    }
                    _3200 = _3199;
                }
                else
                {
                    _3200 = 1.0;
                }
                _2253 = _2252 + (mix(_2951 + (mix(_2770, _2769, _2230) * _2950), _2811, _2234) * _3200);
            }
            _3203 = _2241 + _2252;
        }
        else
        {
            _3203 = _2241;
        }
        float2 _3210 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _3225 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _3210) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _3210) + Material.uvTransform[9u].z));
        float3 _3233 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _3225.xyz;
        float3 _3242;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _3242 = _3233 + _348.xyz;
        }
        else
        {
            _3242 = (_3233 * (float3(1.0) - _2234)) + _3203;
        }
        float4 _3253;
        if (Material.materialFlags.x == 1u)
        {
            if (_348.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _3252;
            _3252.w = 1.0;
            _3253 = _3252;
        }
        else
        {
            _3253 = _348;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _3340 = float4(_3242, _3253.w);
            break;
        }
        float3 _3270 = _3242 * Frame.iblParams.x;
        float3 _3329;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _3313;
            do
            {
                float _3281 = precise::min(_3270.x, precise::min(_3270.y, _3270.z));
                float _3289;
                if (_3281 < 0.07999999821186065673828125)
                {
                    _3289 = _3281 - ((6.25 * _3281) * _3281);
                }
                else
                {
                    _3289 = 0.039999999105930328369140625;
                }
                float3 _3291 = _3270 - float3(_3289);
                float _3296 = precise::max(_3291.x, precise::max(_3291.y, _3291.z));
                if (_3296 < 0.7599999904632568359375)
                {
                    _3313 = _3291;
                    break;
                }
                float _3302 = 1.0 - (0.0576000027358531951904296875 / (_3296 + (-0.519999980926513671875)));
                _3313 = mix(_3291 * (_3302 / _3296), float3(1.0) * _3302, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_3296 - _3302)) + 1.0))));
                break;
            } while(false);
            _3329 = _3313;
        }
        else
        {
            float3 _3328;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _3317 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _3270;
                _3328 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_3317 * (_3317 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_3317 * ((_3317 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _3328 = _3270;
            }
            _3329 = _3328;
        }
        float3 _3334;
        if (Frame.frameFlags.x != 0u)
        {
            _3334 = powr(_3329, float3(0.454545438289642333984375));
        }
        else
        {
            _3334 = _3329;
        }
        _3340 = float4(_3334, _3253.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _3340;
    return out;
}

