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

constant float4 _272 = {};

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

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Lights& Lights [[buffer(1)]], constant type_Shadows& Shadows [[buffer(2)]], constant type_Material& Material [[buffer(3)]], constant type_MaterialExt& MaterialExt [[buffer(4)]], texturecube<float> specularEnvTexture [[texture(0)]], texturecube<float> irradianceEnvTexture [[texture(1)]], texture2d<float> brdfLutTexture [[texture(2)]], texturecube<float> charlieEnvTexture [[texture(3)]], texture2d<float> charlieLutTexture [[texture(4)]], texture2d<float> sheenELutTexture [[texture(5)]], texture2d<float> shadowAtlas [[texture(6)]], texture2d<float> baseColorTexture [[texture(7)]], texture2d<float> metallicRoughnessTexture [[texture(8)]], texture2d<float> normalTexture [[texture(9)]], texture2d<float> occlusionTexture [[texture(10)]], texture2d<float> emissiveTexture [[texture(11)]], texture2d<float> clearcoatTexture [[texture(12)]], texture2d<float> clearcoatRoughnessTexture [[texture(13)]], texture2d<float> clearcoatNormalTexture [[texture(14)]], texture2d<float> sheenColorTexture [[texture(15)]], texture2d<float> sheenRoughnessTexture [[texture(16)]], texture2d<float> specularTexture [[texture(17)]], texture2d<float> specularColorTexture [[texture(18)]], texture2d<float> iridescenceTexture [[texture(19)]], texture2d<float> iridescenceThicknessTexture [[texture(20)]], texture2d<float> anisotropyTexture [[texture(21)]], texture2d<float> retroreflectionTexture [[texture(22)]], sampler envSampler [[sampler(0)]], sampler brdfLutSampler [[sampler(1)]], sampler shadowSampler [[sampler(2)]], sampler baseColorSampler [[sampler(3)]], sampler metallicRoughnessSampler [[sampler(4)]], sampler normalSampler [[sampler(5)]], sampler occlusionSampler [[sampler(6)]], sampler emissiveSampler [[sampler(7)]], sampler clearcoatSampler [[sampler(8)]], sampler sheenSampler [[sampler(9)]], sampler specularSampler [[sampler(10)]], sampler iridescenceSampler [[sampler(11)]], sampler anisotropySampler [[sampler(12)]], bool gl_FrontFacing [[front_facing]])
{
    PSMain_out out = {};
    float4 _2923;
    do
    {
        float2 _297 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _312 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _297) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _297) + Material.uvTransform[1u].z));
        float4 _314 = (Material.baseColorFactor * _312) * in.in_var_COLOR0;
        float4 _321;
        if (Material.materialFlags.x == 0u)
        {
            float4 _320 = _314;
            _320.w = 1.0;
            _321 = _320;
        }
        else
        {
            _321 = _314;
        }
        float3 _325 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _326 = fast::normalize(_325);
        float3 _327 = fast::normalize(in.in_var_TANGENT);
        float3 _328 = fast::normalize(in.in_var_BINORMAL);
        float3 _329 = fast::normalize(in.in_var_NORMAL);
        float3 _330 = dfdx(in.in_var_WORLD_POSITION);
        float3 _331 = dfdy(in.in_var_WORLD_POSITION);
        float3 _332 = cross(_330, _331);
        float3 _350;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _349;
            if (dot(_332, _332) > 1.0000000031710768509710513471353e-30)
            {
                float3 _341 = fast::normalize(_332);
                float3 _348;
                if (dot(_341, _325) < 0.0)
                {
                    _348 = -_341;
                }
                else
                {
                    _348 = _341;
                }
                _349 = _348;
            }
            else
            {
                _349 = _329;
            }
            _350 = _349;
        }
        else
        {
            _350 = _329;
        }
        float3 _357;
        float3 _358;
        float3 _359;
        if (!gl_FrontFacing)
        {
            _357 = -_328;
            _358 = -_327;
            _359 = -_350;
        }
        else
        {
            _357 = _328;
            _358 = _327;
            _359 = _350;
        }
        float2 _366 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _381 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _366) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _366) + Material.uvTransform[5u].z));
        bool _390;
        if (Material.materialFlags.z != 0u)
        {
            _390 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _390 = false;
        }
        float3 _409;
        if (_390)
        {
            float3 _399 = fast::normalize(((_381.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _409 = fast::normalize(((_358 * _399.x) + (_357 * _399.y)) + (_359 * _399.z));
        }
        else
        {
            _409 = _359;
        }
        float2 _416 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _431 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _416) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _416) + Material.uvTransform[3u].z));
        float2 _447 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].x & 255u) == 1u));
        float2 _460 = float2(dot(MaterialExt.uvTransformExt[0u].xy, _447) + MaterialExt.uvTransformExt[0u].z, dot(MaterialExt.uvTransformExt[1u].xy, _447) + MaterialExt.uvTransformExt[1u].z);
        bool _463 = MaterialExt.extFlags.z == 0u;
        float4 _512;
        if (_463)
        {
            _512 = clearcoatTexture.sample(clearcoatSampler, _460);
        }
        else
        {
            uint _471 = MaterialExt.texCoordSetsExt[0u].x >> 8u;
            float4 _479;
            if (_471 == 0u)
            {
                _479 = clearcoatTexture.sample(clearcoatSampler, _460);
            }
            else
            {
                _479 = float4(0.0);
            }
            float4 _487;
            if (_471 == 1u)
            {
                _487 = clearcoatTexture.sample(sheenSampler, _460);
            }
            else
            {
                _487 = _479;
            }
            float4 _495;
            if (_471 == 2u)
            {
                _495 = clearcoatTexture.sample(specularSampler, _460);
            }
            else
            {
                _495 = _487;
            }
            float4 _503;
            if (_471 == 3u)
            {
                _503 = clearcoatTexture.sample(iridescenceSampler, _460);
            }
            else
            {
                _503 = _495;
            }
            float4 _511;
            if (_471 == 4u)
            {
                _511 = clearcoatTexture.sample(anisotropySampler, _460);
            }
            else
            {
                _511 = _503;
            }
            _512 = _511;
        }
        float2 _518 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].y & 255u) == 1u));
        float2 _531 = float2(dot(MaterialExt.uvTransformExt[2u].xy, _518) + MaterialExt.uvTransformExt[2u].z, dot(MaterialExt.uvTransformExt[3u].xy, _518) + MaterialExt.uvTransformExt[3u].z);
        float4 _580;
        if (_463)
        {
            _580 = clearcoatRoughnessTexture.sample(clearcoatSampler, _531);
        }
        else
        {
            uint _539 = MaterialExt.texCoordSetsExt[0u].y >> 8u;
            float4 _547;
            if (_539 == 0u)
            {
                _547 = clearcoatRoughnessTexture.sample(clearcoatSampler, _531);
            }
            else
            {
                _547 = float4(0.0);
            }
            float4 _555;
            if (_539 == 1u)
            {
                _555 = clearcoatRoughnessTexture.sample(sheenSampler, _531);
            }
            else
            {
                _555 = _547;
            }
            float4 _563;
            if (_539 == 2u)
            {
                _563 = clearcoatRoughnessTexture.sample(specularSampler, _531);
            }
            else
            {
                _563 = _555;
            }
            float4 _571;
            if (_539 == 3u)
            {
                _571 = clearcoatRoughnessTexture.sample(iridescenceSampler, _531);
            }
            else
            {
                _571 = _563;
            }
            float4 _579;
            if (_539 == 4u)
            {
                _579 = clearcoatRoughnessTexture.sample(anisotropySampler, _531);
            }
            else
            {
                _579 = _571;
            }
            _580 = _579;
        }
        float2 _586 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].z & 255u) == 1u));
        float2 _599 = float2(dot(MaterialExt.uvTransformExt[4u].xy, _586) + MaterialExt.uvTransformExt[4u].z, dot(MaterialExt.uvTransformExt[5u].xy, _586) + MaterialExt.uvTransformExt[5u].z);
        float4 _648;
        if (_463)
        {
            _648 = clearcoatNormalTexture.sample(clearcoatSampler, _599);
        }
        else
        {
            uint _607 = MaterialExt.texCoordSetsExt[0u].z >> 8u;
            float4 _615;
            if (_607 == 0u)
            {
                _615 = clearcoatNormalTexture.sample(clearcoatSampler, _599);
            }
            else
            {
                _615 = float4(0.0);
            }
            float4 _623;
            if (_607 == 1u)
            {
                _623 = clearcoatNormalTexture.sample(sheenSampler, _599);
            }
            else
            {
                _623 = _615;
            }
            float4 _631;
            if (_607 == 2u)
            {
                _631 = clearcoatNormalTexture.sample(specularSampler, _599);
            }
            else
            {
                _631 = _623;
            }
            float4 _639;
            if (_607 == 3u)
            {
                _639 = clearcoatNormalTexture.sample(iridescenceSampler, _599);
            }
            else
            {
                _639 = _631;
            }
            float4 _647;
            if (_607 == 4u)
            {
                _647 = clearcoatNormalTexture.sample(anisotropySampler, _599);
            }
            else
            {
                _647 = _639;
            }
            _648 = _647;
        }
        float2 _654 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[0u].w & 255u) == 1u));
        float2 _667 = float2(dot(MaterialExt.uvTransformExt[6u].xy, _654) + MaterialExt.uvTransformExt[6u].z, dot(MaterialExt.uvTransformExt[7u].xy, _654) + MaterialExt.uvTransformExt[7u].z);
        float4 _716;
        if (_463)
        {
            _716 = sheenColorTexture.sample(sheenSampler, _667);
        }
        else
        {
            uint _675 = MaterialExt.texCoordSetsExt[0u].w >> 8u;
            float4 _683;
            if (_675 == 0u)
            {
                _683 = sheenColorTexture.sample(clearcoatSampler, _667);
            }
            else
            {
                _683 = float4(0.0);
            }
            float4 _691;
            if (_675 == 1u)
            {
                _691 = sheenColorTexture.sample(sheenSampler, _667);
            }
            else
            {
                _691 = _683;
            }
            float4 _699;
            if (_675 == 2u)
            {
                _699 = sheenColorTexture.sample(specularSampler, _667);
            }
            else
            {
                _699 = _691;
            }
            float4 _707;
            if (_675 == 3u)
            {
                _707 = sheenColorTexture.sample(iridescenceSampler, _667);
            }
            else
            {
                _707 = _699;
            }
            float4 _715;
            if (_675 == 4u)
            {
                _715 = sheenColorTexture.sample(anisotropySampler, _667);
            }
            else
            {
                _715 = _707;
            }
            _716 = _715;
        }
        float2 _722 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].x & 255u) == 1u));
        float2 _735 = float2(dot(MaterialExt.uvTransformExt[8u].xy, _722) + MaterialExt.uvTransformExt[8u].z, dot(MaterialExt.uvTransformExt[9u].xy, _722) + MaterialExt.uvTransformExt[9u].z);
        float4 _784;
        if (_463)
        {
            _784 = sheenRoughnessTexture.sample(sheenSampler, _735);
        }
        else
        {
            uint _743 = MaterialExt.texCoordSetsExt[1u].x >> 8u;
            float4 _751;
            if (_743 == 0u)
            {
                _751 = sheenRoughnessTexture.sample(clearcoatSampler, _735);
            }
            else
            {
                _751 = float4(0.0);
            }
            float4 _759;
            if (_743 == 1u)
            {
                _759 = sheenRoughnessTexture.sample(sheenSampler, _735);
            }
            else
            {
                _759 = _751;
            }
            float4 _767;
            if (_743 == 2u)
            {
                _767 = sheenRoughnessTexture.sample(specularSampler, _735);
            }
            else
            {
                _767 = _759;
            }
            float4 _775;
            if (_743 == 3u)
            {
                _775 = sheenRoughnessTexture.sample(iridescenceSampler, _735);
            }
            else
            {
                _775 = _767;
            }
            float4 _783;
            if (_743 == 4u)
            {
                _783 = sheenRoughnessTexture.sample(anisotropySampler, _735);
            }
            else
            {
                _783 = _775;
            }
            _784 = _783;
        }
        float2 _790 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].y & 255u) == 1u));
        float2 _803 = float2(dot(MaterialExt.uvTransformExt[10u].xy, _790) + MaterialExt.uvTransformExt[10u].z, dot(MaterialExt.uvTransformExt[11u].xy, _790) + MaterialExt.uvTransformExt[11u].z);
        float4 _852;
        if (_463)
        {
            _852 = specularTexture.sample(specularSampler, _803);
        }
        else
        {
            uint _811 = MaterialExt.texCoordSetsExt[1u].y >> 8u;
            float4 _819;
            if (_811 == 0u)
            {
                _819 = specularTexture.sample(clearcoatSampler, _803);
            }
            else
            {
                _819 = float4(0.0);
            }
            float4 _827;
            if (_811 == 1u)
            {
                _827 = specularTexture.sample(sheenSampler, _803);
            }
            else
            {
                _827 = _819;
            }
            float4 _835;
            if (_811 == 2u)
            {
                _835 = specularTexture.sample(specularSampler, _803);
            }
            else
            {
                _835 = _827;
            }
            float4 _843;
            if (_811 == 3u)
            {
                _843 = specularTexture.sample(iridescenceSampler, _803);
            }
            else
            {
                _843 = _835;
            }
            float4 _851;
            if (_811 == 4u)
            {
                _851 = specularTexture.sample(anisotropySampler, _803);
            }
            else
            {
                _851 = _843;
            }
            _852 = _851;
        }
        float2 _858 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].z & 255u) == 1u));
        float2 _871 = float2(dot(MaterialExt.uvTransformExt[12u].xy, _858) + MaterialExt.uvTransformExt[12u].z, dot(MaterialExt.uvTransformExt[13u].xy, _858) + MaterialExt.uvTransformExt[13u].z);
        float4 _920;
        if (_463)
        {
            _920 = specularColorTexture.sample(specularSampler, _871);
        }
        else
        {
            uint _879 = MaterialExt.texCoordSetsExt[1u].z >> 8u;
            float4 _887;
            if (_879 == 0u)
            {
                _887 = specularColorTexture.sample(clearcoatSampler, _871);
            }
            else
            {
                _887 = float4(0.0);
            }
            float4 _895;
            if (_879 == 1u)
            {
                _895 = specularColorTexture.sample(sheenSampler, _871);
            }
            else
            {
                _895 = _887;
            }
            float4 _903;
            if (_879 == 2u)
            {
                _903 = specularColorTexture.sample(specularSampler, _871);
            }
            else
            {
                _903 = _895;
            }
            float4 _911;
            if (_879 == 3u)
            {
                _911 = specularColorTexture.sample(iridescenceSampler, _871);
            }
            else
            {
                _911 = _903;
            }
            float4 _919;
            if (_879 == 4u)
            {
                _919 = specularColorTexture.sample(anisotropySampler, _871);
            }
            else
            {
                _919 = _911;
            }
            _920 = _919;
        }
        float2 _926 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[1u].w & 255u) == 1u));
        float2 _939 = float2(dot(MaterialExt.uvTransformExt[14u].xy, _926) + MaterialExt.uvTransformExt[14u].z, dot(MaterialExt.uvTransformExt[15u].xy, _926) + MaterialExt.uvTransformExt[15u].z);
        float4 _988;
        if (_463)
        {
            _988 = iridescenceTexture.sample(iridescenceSampler, _939);
        }
        else
        {
            uint _947 = MaterialExt.texCoordSetsExt[1u].w >> 8u;
            float4 _955;
            if (_947 == 0u)
            {
                _955 = iridescenceTexture.sample(clearcoatSampler, _939);
            }
            else
            {
                _955 = float4(0.0);
            }
            float4 _963;
            if (_947 == 1u)
            {
                _963 = iridescenceTexture.sample(sheenSampler, _939);
            }
            else
            {
                _963 = _955;
            }
            float4 _971;
            if (_947 == 2u)
            {
                _971 = iridescenceTexture.sample(specularSampler, _939);
            }
            else
            {
                _971 = _963;
            }
            float4 _979;
            if (_947 == 3u)
            {
                _979 = iridescenceTexture.sample(iridescenceSampler, _939);
            }
            else
            {
                _979 = _971;
            }
            float4 _987;
            if (_947 == 4u)
            {
                _987 = iridescenceTexture.sample(anisotropySampler, _939);
            }
            else
            {
                _987 = _979;
            }
            _988 = _987;
        }
        float2 _994 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].x & 255u) == 1u));
        float2 _1007 = float2(dot(MaterialExt.uvTransformExt[16u].xy, _994) + MaterialExt.uvTransformExt[16u].z, dot(MaterialExt.uvTransformExt[17u].xy, _994) + MaterialExt.uvTransformExt[17u].z);
        float4 _1056;
        if (_463)
        {
            _1056 = iridescenceThicknessTexture.sample(iridescenceSampler, _1007);
        }
        else
        {
            uint _1015 = MaterialExt.texCoordSetsExt[2u].x >> 8u;
            float4 _1023;
            if (_1015 == 0u)
            {
                _1023 = iridescenceThicknessTexture.sample(clearcoatSampler, _1007);
            }
            else
            {
                _1023 = float4(0.0);
            }
            float4 _1031;
            if (_1015 == 1u)
            {
                _1031 = iridescenceThicknessTexture.sample(sheenSampler, _1007);
            }
            else
            {
                _1031 = _1023;
            }
            float4 _1039;
            if (_1015 == 2u)
            {
                _1039 = iridescenceThicknessTexture.sample(specularSampler, _1007);
            }
            else
            {
                _1039 = _1031;
            }
            float4 _1047;
            if (_1015 == 3u)
            {
                _1047 = iridescenceThicknessTexture.sample(iridescenceSampler, _1007);
            }
            else
            {
                _1047 = _1039;
            }
            float4 _1055;
            if (_1015 == 4u)
            {
                _1055 = iridescenceThicknessTexture.sample(anisotropySampler, _1007);
            }
            else
            {
                _1055 = _1047;
            }
            _1056 = _1055;
        }
        float2 _1062 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].y & 255u) == 1u));
        float2 _1075 = float2(dot(MaterialExt.uvTransformExt[18u].xy, _1062) + MaterialExt.uvTransformExt[18u].z, dot(MaterialExt.uvTransformExt[19u].xy, _1062) + MaterialExt.uvTransformExt[19u].z);
        float4 _1124;
        if (_463)
        {
            _1124 = anisotropyTexture.sample(anisotropySampler, _1075);
        }
        else
        {
            uint _1083 = MaterialExt.texCoordSetsExt[2u].y >> 8u;
            float4 _1091;
            if (_1083 == 0u)
            {
                _1091 = anisotropyTexture.sample(clearcoatSampler, _1075);
            }
            else
            {
                _1091 = float4(0.0);
            }
            float4 _1099;
            if (_1083 == 1u)
            {
                _1099 = anisotropyTexture.sample(sheenSampler, _1075);
            }
            else
            {
                _1099 = _1091;
            }
            float4 _1107;
            if (_1083 == 2u)
            {
                _1107 = anisotropyTexture.sample(specularSampler, _1075);
            }
            else
            {
                _1107 = _1099;
            }
            float4 _1115;
            if (_1083 == 3u)
            {
                _1115 = anisotropyTexture.sample(iridescenceSampler, _1075);
            }
            else
            {
                _1115 = _1107;
            }
            float4 _1123;
            if (_1083 == 4u)
            {
                _1123 = anisotropyTexture.sample(anisotropySampler, _1075);
            }
            else
            {
                _1123 = _1115;
            }
            _1124 = _1123;
        }
        float2 _1130 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].z & 255u) == 1u));
        float2 _1143 = float2(dot(MaterialExt.uvTransformExt[28u].xy, _1130) + MaterialExt.uvTransformExt[28u].z, dot(MaterialExt.uvTransformExt[29u].xy, _1130) + MaterialExt.uvTransformExt[29u].z);
        float4 _1192;
        if (_463)
        {
            _1192 = retroreflectionTexture.sample(anisotropySampler, _1143);
        }
        else
        {
            uint _1151 = MaterialExt.texCoordSetsExt[3u].z >> 8u;
            float4 _1159;
            if (_1151 == 0u)
            {
                _1159 = retroreflectionTexture.sample(clearcoatSampler, _1143);
            }
            else
            {
                _1159 = float4(0.0);
            }
            float4 _1167;
            if (_1151 == 1u)
            {
                _1167 = retroreflectionTexture.sample(sheenSampler, _1143);
            }
            else
            {
                _1167 = _1159;
            }
            float4 _1175;
            if (_1151 == 2u)
            {
                _1175 = retroreflectionTexture.sample(specularSampler, _1143);
            }
            else
            {
                _1175 = _1167;
            }
            float4 _1183;
            if (_1151 == 3u)
            {
                _1183 = retroreflectionTexture.sample(iridescenceSampler, _1143);
            }
            else
            {
                _1183 = _1175;
            }
            float4 _1191;
            if (_1151 == 4u)
            {
                _1191 = retroreflectionTexture.sample(anisotropySampler, _1143);
            }
            else
            {
                _1191 = _1183;
            }
            _1192 = _1191;
        }
        float2 _1199 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _1214 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _1199) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _1199) + Material.uvTransform[7u].z));
        float3 _1231;
        if (Material.materialFlags2.x != 0u)
        {
            _1231 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _1231 = float3(0.039999999105930328369140625);
        }
        bool _1233 = (MaterialExt.extFlags.x & 2u) != 0u;
        float _1257;
        float3 _1258;
        if (_1233)
        {
            float3 _1249;
            if ((MaterialExt.extFlags.y & 8u) != 0u)
            {
                _1249 = MaterialExt.sheen.xyz * _716.xyz;
            }
            else
            {
                _1249 = MaterialExt.sheen.xyz;
            }
            float _1256;
            if ((MaterialExt.extFlags.y & 16u) != 0u)
            {
                _1256 = MaterialExt.sheen.w * _784.w;
            }
            else
            {
                _1256 = MaterialExt.sheen.w;
            }
            _1257 = _1256;
            _1258 = _1249;
        }
        else
        {
            _1257 = 0.0;
            _1258 = float3(0.0);
        }
        bool _1260 = (MaterialExt.extFlags.x & 1u) != 0u;
        float _1312;
        float3 _1313;
        float _1314;
        if (_1260)
        {
            float _1276;
            if ((MaterialExt.extFlags.y & 1u) != 0u)
            {
                _1276 = MaterialExt.clearcoat.x * _512.x;
            }
            else
            {
                _1276 = MaterialExt.clearcoat.x;
            }
            float _1283;
            if ((MaterialExt.extFlags.y & 2u) != 0u)
            {
                _1283 = MaterialExt.clearcoat.y * _580.y;
            }
            else
            {
                _1283 = MaterialExt.clearcoat.y;
            }
            float3 _1310;
            do
            {
                bool _1291;
                if ((MaterialExt.extFlags.y & 4u) != 0u)
                {
                    _1291 = (in.in_var_DRAWFLAGS & 2u) == 0u;
                }
                else
                {
                    _1291 = false;
                }
                if (_1291)
                {
                    float3 _1301 = fast::normalize(((_648.xyz * 2.0) - float3(1.0)) * float3(MaterialExt.clearcoat.z, MaterialExt.clearcoat.z, 1.0));
                    _1310 = ((_358 * _1301.x) + (_357 * _1301.y)) + (_359 * _1301.z);
                    break;
                }
                _1310 = _359;
                break;
            } while(false);
            _1312 = _1276;
            _1313 = _1310;
            _1314 = fast::clamp(_1283, 0.0, 1.0);
        }
        else
        {
            _1312 = 0.0;
            _1313 = _359;
            _1314 = 0.0;
        }
        bool3 _1315 = bool3(_1260);
        float3 _1348;
        float3 _1349;
        float _1350;
        if ((MaterialExt.extFlags.x & 4u) != 0u)
        {
            float4 _1329;
            if ((MaterialExt.extFlags.y & 32u) != 0u)
            {
                float4 _1328 = float4(1.0);
                _1328.w = _852.w;
                _1329 = _1328;
            }
            else
            {
                _1329 = float4(1.0);
            }
            float4 _1335;
            if ((MaterialExt.extFlags.y & 64u) != 0u)
            {
                _1335 = float4(_920.x, _920.y, _920.z, _1329.w);
            }
            else
            {
                _1335 = _1329;
            }
            float _1346 = MaterialExt.specular.w * _1335.w;
            _1348 = precise::min((_1231 * MaterialExt.specular.xyz) * _1335.xyz, float3(1.0));
            _1349 = float3(_1346);
            _1350 = _1346;
        }
        else
        {
            _1348 = _1231;
            _1349 = float3(1.0);
            _1350 = 1.0;
        }
        bool _1352 = (MaterialExt.extFlags.x & 8u) != 0u;
        float _1379;
        float _1380;
        float _1381;
        if (_1352)
        {
            float _1369;
            if ((MaterialExt.extFlags.y & 128u) != 0u)
            {
                _1369 = MaterialExt.iridescence.x * _988.x;
            }
            else
            {
                _1369 = MaterialExt.iridescence.x;
            }
            float _1378;
            if ((MaterialExt.extFlags.y & 256u) != 0u)
            {
                _1378 = mix(MaterialExt.iridescence.z, MaterialExt.iridescence.w, _1056.y);
            }
            else
            {
                _1378 = MaterialExt.iridescence.w;
            }
            _1379 = _1369;
            _1380 = MaterialExt.iridescence.y;
            _1381 = _1378;
        }
        else
        {
            _1379 = 0.0;
            _1380 = 1.2999999523162841796875;
            _1381 = 0.0;
        }
        bool _1383 = (MaterialExt.extFlags.x & 16u) != 0u;
        float3 _1425;
        float3 _1426;
        float _1427;
        if (_1383)
        {
            float2 _1396;
            float _1397;
            if ((MaterialExt.extFlags.y & 512u) != 0u)
            {
                _1396 = (_1124.xy * 2.0) - float2(1.0);
                _1397 = _1124.z;
            }
            else
            {
                _1396 = float2(1.0, 0.0);
                _1397 = 1.0;
            }
            float _1400 = cos(MaterialExt.anisotropy.y);
            float _1401 = sin(MaterialExt.anisotropy.y);
            float3 _1411 = fast::normalize(float3((_1400 * _1396.x) - (_1401 * _1396.y), (_1401 * _1396.x) + (_1400 * _1396.y), 0.0));
            float3 _1419 = ((_358 * _1411.x) + (_357 * _1411.y)) + (_409 * _1411.z);
            _1425 = _1419;
            _1426 = cross(_359, _1419);
            _1427 = fast::clamp(MaterialExt.anisotropy.x * _1397, 0.0, 1.0);
        }
        else
        {
            _1425 = _358;
            _1426 = _357;
            _1427 = 0.0;
        }
        float _1443;
        if ((MaterialExt.extFlags.x & 32u) != 0u)
        {
            float _1442;
            if ((MaterialExt.extFlags.y & 16384u) != 0u)
            {
                _1442 = MaterialExt.retroreflection.x * _1192.x;
            }
            else
            {
                _1442 = MaterialExt.retroreflection.x;
            }
            _1443 = _1442;
        }
        else
        {
            _1443 = 0.0;
        }
        float _1444 = fast::clamp(fast::clamp(Material.pbrParams.y * _431.y, 0.0, 1.0), 0.0, 1.0);
        float _1446 = _1444 * _1444;
        float _1447 = dot(_409, _326);
        float _1448 = fast::clamp(_1447, 0.0, 1.0);
        float3 _1722;
        float3 _1723;
        float _1724;
        if (_1352)
        {
            float _1454;
            float _1460;
            bool _1461;
            float3 _1589;
            do
            {
                _1454 = mix(1.0, _1380, smoothstep(0.0, 0.02999999932944774627685546875, _1381));
                _1460 = 1.0 - ((1.0 / (_1454 * _1454)) * (1.0 - (_1448 * _1448)));
                _1461 = _1460 < 0.0;
                if (_1461)
                {
                    _1589 = float3(1.0);
                    break;
                }
                float _1464 = sqrt(_1460);
                float _1467 = (_1454 - 1.0) / (_1454 + 1.0);
                float _1468 = _1467 * _1467;
                float _1470 = fast::clamp(1.0 - _1448, 0.0, 1.0);
                float _1471 = _1470 * _1470;
                float _1476 = _1468 + ((1.0 - _1468) * ((_1470 * _1471) * _1471));
                float _1477 = 1.0 - _1476;
                bool _1478 = _1454 < 1.0;
                float _1480 = 0.0;
                float _1481 = 3.1415927410125732421875;
                float3 _1484 = sqrt(fast::clamp(_1348, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1487 = (float3(1.0) + _1484) / (float3(1.0) - _1484);
                float3 _1488 = float3(_1454);
                float3 _1491 = (_1487 - _1488) / (_1487 + _1488);
                float3 _1492 = _1491 * _1491;
                float _1494 = fast::clamp(1.0 - _1464, 0.0, 1.0);
                float _1495 = _1494 * _1494;
                float3 _1500 = _1492 + ((float3(1.0) - _1492) * ((_1494 * _1495) * _1495));
                float3 _1504 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1487.x < _1454));
                float3 _1510;
                if (_1487.y < _1454)
                {
                    float3 _1509 = _1504;
                    _1509.y = 3.1415927410125732421875;
                    _1510 = _1509;
                }
                else
                {
                    _1510 = _1504;
                }
                float3 _1516;
                if (_1487.z < _1454)
                {
                    float3 _1515 = _1510;
                    _1515.z = 3.1415927410125732421875;
                    _1516 = _1515;
                }
                else
                {
                    _1516 = _1510;
                }
                float _1519 = ((2.0 * _1454) * _1381) * _1464;
                float3 _1521 = float3(_1478 ? 0.0 : 3.1415927410125732421875) + _1516;
                float3 _1523 = fast::clamp(_1500 * _1476, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1524 = sqrt(_1523);
                float3 _1528 = (_1500 * (_1477 * _1477)) / (float3(1.0) - _1523);
                float3 _1533 = (_1528 - float3(_1477)) * _1524;
                float3 _1534 = _1521 * 1.0;
                float _1540 = _1519 * _1519;
                float3 _1544 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1519 * 6.2831850833333646733080968260765e-09)) + _1534)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1540 * (-3.9478415652677374052086090028268e-17)));
                _1544.x = _1544.x + ((1.6440829142538859741762280464172e-08 * cos((_1519 * 0.014073706232011318206787109375) + _1534.x)) * exp(_1540 * (-1.7876617164347408106550574302673e-07)));
                float3 _1562 = _1521 * 2.0;
                float3 _1571 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1519 * 1.2566370166666729346616193652153e-08)) + _1562)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1540 * (-1.5791366261070949620834436011307e-16)));
                _1571.x = _1571.x + ((1.6440829142538859741762280464172e-08 * cos((_1519 * 0.02814741246402263641357421875) + _1562.x)) * exp(_1540 * (-7.1506468657389632426202297210693e-07)));
                _1589 = precise::max(((float3(_1476) + _1528) + (_1533 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1544 * float3(9358914.0))) * 2.0))) + ((_1533 * _1524) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1571 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            float3 _1719;
            do
            {
                if (_1461)
                {
                    _1719 = float3(1.0);
                    break;
                }
                float _1594 = sqrt(_1460);
                float _1597 = (_1454 - 1.0) / (_1454 + 1.0);
                float _1598 = _1597 * _1597;
                float _1600 = fast::clamp(1.0 - _1448, 0.0, 1.0);
                float _1601 = _1600 * _1600;
                float _1606 = _1598 + ((1.0 - _1598) * ((_1600 * _1601) * _1601));
                float _1607 = 1.0 - _1606;
                bool _1608 = _1454 < 1.0;
                float _1610 = 0.0;
                float _1611 = 3.1415927410125732421875;
                float3 _1614 = sqrt(fast::clamp(_321.xyz, float3(0.0), float3(0.99989998340606689453125)));
                float3 _1617 = (float3(1.0) + _1614) / (float3(1.0) - _1614);
                float3 _1618 = float3(_1454);
                float3 _1621 = (_1617 - _1618) / (_1617 + _1618);
                float3 _1622 = _1621 * _1621;
                float _1624 = fast::clamp(1.0 - _1594, 0.0, 1.0);
                float _1625 = _1624 * _1624;
                float3 _1630 = _1622 + ((float3(1.0) - _1622) * ((_1624 * _1625) * _1625));
                float3 _1634 = select(float3(0.0), float3(3.1415927410125732421875, 0.0, 0.0), bool3(_1617.x < _1454));
                float3 _1640;
                if (_1617.y < _1454)
                {
                    float3 _1639 = _1634;
                    _1639.y = 3.1415927410125732421875;
                    _1640 = _1639;
                }
                else
                {
                    _1640 = _1634;
                }
                float3 _1646;
                if (_1617.z < _1454)
                {
                    float3 _1645 = _1640;
                    _1645.z = 3.1415927410125732421875;
                    _1646 = _1645;
                }
                else
                {
                    _1646 = _1640;
                }
                float _1649 = ((2.0 * _1454) * _1381) * _1594;
                float3 _1651 = float3(_1608 ? 0.0 : 3.1415927410125732421875) + _1646;
                float3 _1653 = fast::clamp(_1630 * _1606, float3(9.9999997473787516355514526367188e-06), float3(0.99989998340606689453125));
                float3 _1654 = sqrt(_1653);
                float3 _1658 = (_1630 * (_1607 * _1607)) / (float3(1.0) - _1653);
                float3 _1663 = (_1658 - float3(_1607)) * _1654;
                float3 _1664 = _1651 * 1.0;
                float _1670 = _1649 * _1649;
                float3 _1674 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1649 * 6.2831850833333646733080968260765e-09)) + _1664)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1670 * (-3.9478415652677374052086090028268e-17)));
                _1674.x = _1674.x + ((1.6440829142538859741762280464172e-08 * cos((_1649 * 0.014073706232011318206787109375) + _1664.x)) * exp(_1670 * (-1.7876617164347408106550574302673e-07)));
                float3 _1692 = _1651 * 2.0;
                float3 _1701 = (float3(9.0458144086369429714977741241455e-08, 1.0687371343465201789513230323792e-07, 1.0696994223735600826330482959747e-07) * cos((float3(1681000.0, 1795300.0, 2208400.0) * (_1649 * 1.2566370166666729346616193652153e-08)) + _1692)) * exp(float3(4327799808.0, 9304599552.0, 6612100096.0) * (_1670 * (-1.5791366261070949620834436011307e-16)));
                _1701.x = _1701.x + ((1.6440829142538859741762280464172e-08 * cos((_1649 * 0.02814741246402263641357421875) + _1692.x)) * exp(_1670 * (-7.1506468657389632426202297210693e-07)));
                _1719 = precise::max(((float3(_1606) + _1658) + (_1663 * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1674 * float3(9358914.0))) * 2.0))) + ((_1663 * _1654) * ((float3x3(float3(3.240454196929931640625, -0.969265997409820556640625, 0.0556433983147144317626953125), float3(-1.537138462066650390625, 1.87601077556610107421875, -0.2040258944034576416015625), float3(-0.498531401157379150390625, 0.04155600070953369140625, 1.05722522735595703125)) * (_1701 * float3(9358914.0))) * 2.0)), float3(0.0));
                break;
            } while(false);
            _1722 = _1719;
            _1723 = _1589;
            _1724 = (_1381 == 0.0) ? 0.0 : _1379;
        }
        else
        {
            _1722 = float3(0.0);
            _1723 = float3(0.0);
            _1724 = _1379;
        }
        float3 _1737;
        if (_1260)
        {
            float3 _1729 = float3(0.959999978542327880859375);
            float3 _1730 = float3(1.0);
            _1737 = select(float3(0.0), float3(0.039999999105930328369140625), _1315) + (select(float3(1.0), float3(0.959999978542327880859375), _1315) * powr(fast::clamp(1.0 - fast::clamp(dot(_1313, _326), 0.0, 1.0), 0.0, 1.0), 5.0));
        }
        else
        {
            _1737 = float3(0.0);
        }
        float3x3 _1749 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _1752 = irradianceEnvTexture.sample(envSampler, (_409 * _1749));
        float3 _1757 = (_1752.xyz * Frame.iblParams.y) * _321.xyz;
        float2 _1759 = fast::clamp(float2(_1448, _1444), float2(0.0), float2(1.0));
        float4 _1763 = brdfLutTexture.sample(brdfLutSampler, _1759);
        float _1764 = 1.0 - _1444;
        float3 _1765 = float3(_1764);
        float _1768 = 1.0 - _1448;
        float _1769 = powr(_1768, 5.0);
        float _1772 = _1763.x;
        float _1774 = _1763.y;
        float3 _1777 = (((_321.xyz + ((precise::max(_1765, _321.xyz) - _321.xyz) * _1769)) * _1772) + float3(_1774)) * 1.0;
        float _1779 = 1.0 - (_1772 + _1774);
        float3 _1780 = float3(1.0) - _321.xyz;
        float3 _1783 = (_321.xyz + (_1780 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1789 = _1777 + (((_1777 * _1779) * _1783) / (float3(1.0) - (_1783 * _1779)));
        float4 _1793 = brdfLutTexture.sample(brdfLutSampler, _1759);
        float _1798 = _1793.x;
        float _1800 = _1793.y;
        float3 _1803 = (((_1348 + ((precise::max(_1765, _1348) - _1348) * _1769)) * _1798) + float3(_1800)) * _1350;
        float _1805 = 1.0 - (_1798 + _1800);
        float3 _1809 = (_1348 + ((float3(1.0) - _1348) * float3(0.0476190485060214996337890625))) * _1350;
        float3 _1815 = _1803 + (((_1803 * _1805) * _1809) / (float3(1.0) - (_1809 * _1805)));
        float3 _1859;
        if (_1383)
        {
            float _1822 = 1.0 - (_1427 * _1764);
            _1859 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_326, fast::normalize(mix(cross(cross(_1426, _326), _1426), _409, float3(((_1822 * _1822) * _1822) * _1822))))) * _1749), level(_1444 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1859 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_326, _409)) * _1749), level(_1444 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        float3 _1860 = _1789 * _1859;
        float3 _1861 = mix(_1757, _1859, _1815);
        float3 _1877;
        float3 _1878;
        if (_1352)
        {
            float3 _1865 = float3(_1724);
            _1877 = mix(_1861, (_1757 * (1.0 - precise::max(_1723.x, precise::max(_1723.y, _1723.z)))) + (_1723 * _1859), _1865);
            _1878 = mix(_1860, _1859 * _1722, _1865);
        }
        else
        {
            _1877 = _1861;
            _1878 = _1860;
        }
        bool _1879 = _1443 != 0.0;
        float3 _1951;
        float3 _1952;
        if (_1879)
        {
            float3 _1884 = ((_409 * 2.0) * _1447) - _326;
            float3 _1928;
            if (_1383)
            {
                float _1891 = 1.0 - (_1427 * _1764);
                _1928 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1884, fast::normalize(mix(cross(cross(_1426, _1884), _1426), _409, float3(((_1891 * _1891) * _1891) * _1891))))) * _1749), level(_1444 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            else
            {
                _1928 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_1884, _409)) * _1749), level(_1444 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
            }
            float3 _1929 = _1789 * _1928;
            float3 _1930 = mix(_1757, _1928, _1815);
            float3 _1946;
            float3 _1947;
            if (_1352)
            {
                float3 _1934 = float3(_1724);
                _1946 = mix(_1930, (_1757 * (1.0 - precise::max(_1723.x, precise::max(_1723.y, _1723.z)))) + (_1723 * _1928), _1934);
                _1947 = mix(_1929, _1928 * _1722, _1934);
            }
            else
            {
                _1946 = _1930;
                _1947 = _1929;
            }
            float3 _1948 = float3(_1443);
            _1951 = mix(_1878, _1947, _1948);
            _1952 = mix(_1877, _1946, _1948);
        }
        else
        {
            _1951 = _1878;
            _1952 = _1877;
        }
        float3 _1970;
        if (_1260)
        {
            _1970 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(-_326, _1313)) * _1749), level(_1314 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        }
        else
        {
            _1970 = float3(0.0);
        }
        float _2009;
        float3 _2010;
        if (_1233)
        {
            float2 _1980 = float2(_1448, _1257);
            _2009 = 1.0 - (precise::max(precise::max(_1258.x, _1258.y), _1258.z) * sheenELutTexture.sample(brdfLutSampler, _1980, level(0.0)).x);
            _2010 = ((charlieEnvTexture.sample(envSampler, (fast::normalize(reflect(-_326, _409)) * _1749), level(_1257 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz * _1258) * charlieLutTexture.sample(brdfLutSampler, fast::clamp(_1980, float2(0.0), float2(1.0)), level(0.0)).z;
        }
        else
        {
            _2009 = 1.0;
            _2010 = float3(0.0);
        }
        float3 _2011 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _431.z, 0.0, 1.0), 0.0, 1.0));
        float3 _2015 = _1737 * (_1260 ? _1312 : 0.0);
        float3 _2022 = mix(_2010 + (mix(_1952, _1951, _2011) * _2009), _1970, _2015) * (1.0 + (Material.pbrParams.w * (_1214.x - 1.0)));
        float3 _2786;
        if (Lights.lightInfo.x != 0u)
        {
            float3 _2030 = ((_409 * 2.0) * _1447) - _326;
            uint _2031 = min(Lights.lightInfo.x, 64u);
            float3 _2033;
            _2033 = float3(0.0);
            float3 _2034;
            for (uint _2036 = 0u; _2036 < _2031; _2033 = _2034, _2036++)
            {
                uint _2041 = 4u * _2036;
                uint _2044 = _2041 + 2u;
                uint _2047 = _2041 + 3u;
                float3 _2059;
                if (uint(Lights.lights[_2047].y) != 0u)
                {
                    _2059 = Lights.lights[_2044].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _2059 = -Lights.lights[_2041].xyz;
                }
                float3 _2060 = fast::normalize(_2059);
                float3 _2062 = fast::normalize(_2060 + _326);
                float _2064 = fast::clamp(dot(_409, _2060), 0.0, 1.0);
                float _2065 = dot(_409, _2062);
                float _2066 = fast::clamp(_2065, 0.0, 1.0);
                uint _2067 = _2041 + 1u;
                uint _2073 = uint(Lights.lights[_2047].y);
                float _2094;
                if (_2073 != 0u)
                {
                    float _2078 = length(_2059);
                    float _2093;
                    do
                    {
                        if (Lights.lights[_2041].w <= 0.0)
                        {
                            _2093 = 1.0 / powr(_2078, 2.0);
                            break;
                        }
                        _2093 = precise::max(precise::min(1.0 - powr(_2078 / Lights.lights[_2041].w, 4.0), 1.0), 0.0) / powr(_2078, 2.0);
                        break;
                    } while(false);
                    _2094 = _2093;
                }
                else
                {
                    _2094 = 1.0;
                }
                float _2118;
                if (_2073 == 2u)
                {
                    float _2117;
                    do
                    {
                        float _2106 = dot(fast::normalize(Lights.lights[_2041].xyz), fast::normalize(-_2059));
                        if (_2106 > Lights.lights[_2047].x)
                        {
                            if (_2106 < Lights.lights[_2044].w)
                            {
                                float _2115 = (_2106 - Lights.lights[_2047].x) / (Lights.lights[_2044].w - Lights.lights[_2047].x);
                                _2117 = _2115 * _2115;
                                break;
                            }
                            _2117 = 1.0;
                            break;
                        }
                        _2117 = 0.0;
                        break;
                    } while(false);
                    _2118 = _2117;
                }
                else
                {
                    _2118 = 1.0;
                }
                float3 _2123 = Lights.lights[_2067].xyz * ((_2094 * _2118) * Lights.lights[_2067].w);
                float3 _2124 = _2123 * _2064;
                float3 _2126 = _2124 * (_321.xyz * float3(0.3183098733425140380859375));
                float3 _2129 = _1348 * _1350;
                float3 _2131 = _1349 - _2129;
                float _2134 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_326, _2062), 0.0, 1.0)), 0.0, 1.0), 5.0);
                bool _2141 = Lights.lightInfo.y != 0u;
                float3 _2216;
                if (_2141)
                {
                    float3 _2215;
                    if (_1383)
                    {
                        float _2147 = precise::max(_1446, 0.00202500005252659320831298828125);
                        float _2149 = mix(_2147, 1.0, _1427 * _1427);
                        float _2150 = precise::min(_2147, 1.0);
                        float _2171 = _2149 * _2150;
                        float3 _2175 = float3(_2150 * dot(_1425, _2062), _2149 * dot(_1426, _2062), _2171 * fast::clamp(_2065, 0.001000000047497451305389404296875, 1.0));
                        float _2177 = _2171 / dot(_2175, _2175);
                        _2215 = _2124 * float3(fast::clamp(0.5 / ((_2064 * length(float3(_2149 * dot(_1425, _326), _2150 * dot(_1426, _326), _1447))) + (_1447 * length(float3(_2149 * dot(_1425, _2060), _2150 * dot(_1426, _2060), _2064)))), 0.0, 1.0) * (((_2171 * _2177) * _2177) * 0.3183098733425140380859375));
                    }
                    else
                    {
                        float _2187;
                        float _2184 = precise::max(_1446, 0.00202500005252659320831298828125);
                        float _2204;
                        do
                        {
                            _2187 = _2184 * _2184;
                            float _2189 = 1.0 - _2187;
                            float _2199 = (_2064 * sqrt(((_1448 * _1448) * _2189) + _2187)) + (_1448 * sqrt(((_2064 * _2064) * _2189) + _2187));
                            if (_2199 > 0.0)
                            {
                                _2204 = 0.5 / _2199;
                                break;
                            }
                            _2204 = 0.0;
                            break;
                        } while(false);
                        float _2208 = ((_2066 * _2066) * (_2187 - 1.0)) + 1.0;
                        _2215 = _2124 * float3(_2204 * (_2187 / ((3.1415927410125732421875 * _2208) * _2208)));
                    }
                    _2216 = _2215;
                }
                else
                {
                    _2216 = float3(0.0);
                }
                float3 _2217 = (_321.xyz + (_1780 * _2134)) * _2216;
                float3 _2218 = mix(_2126, _2216, _2129 + (_2131 * _2134));
                float3 _2234;
                float3 _2235;
                if (_1352)
                {
                    float3 _2222 = float3(_1724);
                    _2234 = mix(_2218, (_2126 * (1.0 - precise::max(_1723.x, precise::max(_1723.y, _1723.z)))) + (_1723 * _2216), _2222);
                    _2235 = mix(_2217, _2216 * _1722, _2222);
                }
                else
                {
                    _2234 = _2218;
                    _2235 = _2217;
                }
                float3 _2351;
                float3 _2352;
                if (_1879)
                {
                    float3 _2239 = fast::normalize(_2060 + _2030);
                    float _2240 = dot(_409, _2030);
                    float _2241 = fast::clamp(_2240, 0.0, 1.0);
                    float _2242 = dot(_409, _2239);
                    float _2243 = fast::clamp(_2242, 0.0, 1.0);
                    float _2249 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_2030, _2239), 0.0, 1.0)), 0.0, 1.0), 5.0);
                    float3 _2328;
                    if (_2141)
                    {
                        float3 _2327;
                        if (_1383)
                        {
                            float _2259 = precise::max(_1446, 0.00202500005252659320831298828125);
                            float _2261 = mix(_2259, 1.0, _1427 * _1427);
                            float _2262 = precise::min(_2259, 1.0);
                            float _2283 = _2261 * _2262;
                            float3 _2287 = float3(_2262 * dot(_1425, _2239), _2261 * dot(_1426, _2239), _2283 * fast::clamp(_2242, 0.001000000047497451305389404296875, 1.0));
                            float _2289 = _2283 / dot(_2287, _2287);
                            _2327 = _2124 * float3(fast::clamp(0.5 / ((_2064 * length(float3(_2261 * dot(_1425, _2030), _2262 * dot(_1426, _2030), _2240))) + (_2240 * length(float3(_2261 * dot(_1425, _2060), _2262 * dot(_1426, _2060), _2064)))), 0.0, 1.0) * (((_2283 * _2289) * _2289) * 0.3183098733425140380859375));
                        }
                        else
                        {
                            float _2299;
                            float _2296 = precise::max(_1446, 0.00202500005252659320831298828125);
                            float _2316;
                            do
                            {
                                _2299 = _2296 * _2296;
                                float _2301 = 1.0 - _2299;
                                float _2311 = (_2064 * sqrt(((_2241 * _2241) * _2301) + _2299)) + (_2241 * sqrt(((_2064 * _2064) * _2301) + _2299));
                                if (_2311 > 0.0)
                                {
                                    _2316 = 0.5 / _2311;
                                    break;
                                }
                                _2316 = 0.0;
                                break;
                            } while(false);
                            float _2320 = ((_2243 * _2243) * (_2299 - 1.0)) + 1.0;
                            _2327 = _2124 * float3(_2316 * (_2299 / ((3.1415927410125732421875 * _2320) * _2320)));
                        }
                        _2328 = _2327;
                    }
                    else
                    {
                        _2328 = float3(0.0);
                    }
                    float3 _2329 = (_321.xyz + (_1780 * _2249)) * _2328;
                    float3 _2330 = mix(_2126, _2328, _2129 + (_2131 * _2249));
                    float3 _2346;
                    float3 _2347;
                    if (_1352)
                    {
                        float3 _2334 = float3(_1724);
                        _2346 = mix(_2330, (_2126 * (1.0 - precise::max(_1723.x, precise::max(_1723.y, _1723.z)))) + (_1723 * _2328), _2334);
                        _2347 = mix(_2329, _2328 * _1722, _2334);
                    }
                    else
                    {
                        _2346 = _2330;
                        _2347 = _2329;
                    }
                    float3 _2348 = float3(_1443);
                    _2351 = mix(_2235, _2347, _2348);
                    _2352 = mix(_2234, _2346, _2348);
                }
                else
                {
                    _2351 = _2235;
                    _2352 = _2234;
                }
                float3 _2394;
                if (_1260)
                {
                    float _2365;
                    float _2356 = fast::clamp(dot(_1313, _2060), 0.0, 1.0);
                    float _2358 = fast::clamp(dot(_1313, _326), 0.0, 1.0);
                    float _2360 = fast::clamp(dot(_1313, _2062), 0.0, 1.0);
                    float _2362 = precise::max(_1314 * _1314, 0.00202500005252659320831298828125);
                    float _2382;
                    do
                    {
                        _2365 = _2362 * _2362;
                        float _2367 = 1.0 - _2365;
                        float _2377 = (_2356 * sqrt(((_2358 * _2358) * _2367) + _2365)) + (_2358 * sqrt(((_2356 * _2356) * _2367) + _2365));
                        if (_2377 > 0.0)
                        {
                            _2382 = 0.5 / _2377;
                            break;
                        }
                        _2382 = 0.0;
                        break;
                    } while(false);
                    float _2386 = ((_2360 * _2360) * (_2365 - 1.0)) + 1.0;
                    _2394 = _2123 * (float3(_2382 * (_2365 / ((3.1415927410125732421875 * _2386) * _2386))) * _2356);
                }
                else
                {
                    _2394 = float3(0.0);
                }
                float _2533;
                float3 _2534;
                if (_1233)
                {
                    float _2397 = precise::max(_1257, 9.9999999747524270787835121154785e-07);
                    float _2398 = _2397 * _2397;
                    float _2452;
                    do
                    {
                        if (abs(_1448) < 0.5)
                        {
                            float _2413 = 1.0 - _2398;
                            float _2414 = _2413 * _2413;
                            _2452 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2414) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2414) * powr(_1448, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2414))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2414) * _1448)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2414));
                            break;
                        }
                        float _2428 = 1.0 - _2398;
                        float _2429 = _2428 * _2428;
                        float _2430 = mix(21.5473003387451171875, 25.3244991302490234375, _2429);
                        float _2431 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2429);
                        float _2432 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2429);
                        float _2433 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2429);
                        float _2434 = mix(-4.320539951324462890625, -4.859670162200927734375, _2429);
                        _2452 = exp((2.0 * (((_2430 / (1.0 + (_2431 * powr(0.5, _2432)))) + (_2433 * 0.5)) + _2434)) - (((_2430 / (1.0 + (_2431 * powr(_1768, _2432)))) + (_2433 * _1768)) + _2434));
                        break;
                    } while(false);
                    float _2500;
                    do
                    {
                        if (abs(_2064) < 0.5)
                        {
                            float _2460 = 1.0 - _2398;
                            float _2461 = _2460 * _2460;
                            _2500 = exp(((mix(21.5473003387451171875, 25.3244991302490234375, _2461) / (1.0 + (mix(3.8298699855804443359375, 3.3243501186370849609375, _2461) * powr(_2064, mix(0.1982299983501434326171875, 0.1680099964141845703125, _2461))))) + (mix(-1.97759997844696044921875, -1.27392995357513427734375, _2461) * _2064)) + mix(-4.320539951324462890625, -4.859670162200927734375, _2461));
                            break;
                        }
                        float _2475 = 1.0 - _2398;
                        float _2476 = _2475 * _2475;
                        float _2477 = mix(21.5473003387451171875, 25.3244991302490234375, _2476);
                        float _2478 = mix(3.8298699855804443359375, 3.3243501186370849609375, _2476);
                        float _2479 = mix(0.1982299983501434326171875, 0.1680099964141845703125, _2476);
                        float _2480 = mix(-1.97759997844696044921875, -1.27392995357513427734375, _2476);
                        float _2481 = mix(-4.320539951324462890625, -4.859670162200927734375, _2476);
                        float _2490 = 1.0 - _2064;
                        _2500 = exp((2.0 * (((_2477 / (1.0 + (_2478 * powr(0.5, _2479)))) + (_2480 * 0.5)) + _2481)) - (((_2477 / (1.0 + (_2478 * powr(_2490, _2479)))) + (_2480 * _2490)) + _2481));
                        break;
                    } while(false);
                    float _2515 = precise::max(precise::max(_1258.x, _1258.y), _1258.z);
                    _2533 = precise::min(1.0 - (_2515 * sheenELutTexture.sample(brdfLutSampler, float2(_1448, _1257), level(0.0)).x), 1.0 - (_2515 * sheenELutTexture.sample(brdfLutSampler, float2(_2064, _1257), level(0.0)).x));
                    _2534 = _2123 * (((_1258 * (((2.0 + (1.0 / _2398)) * powr(1.0 - (_2066 * _2066), 0.5 / _2398)) * 0.15915493667125701904296875)) * fast::clamp(1.0 / (((1.0 + _2452) + _2500) * ((4.0 * _1448) * _2064)), 0.0, 1.0)) * _2064);
                }
                else
                {
                    _2533 = 1.0;
                    _2534 = float3(0.0);
                }
                uint _2542 = uint(precise::max(Lights.lights[_2047].z, 0.0));
                uint _2545 = uint(precise::max(Lights.lights[_2047].w, 1.0));
                bool _2546 = Lights.lights[_2047].z >= 0.0;
                uint _2613;
                bool _2614;
                if (_2073 == 0u)
                {
                    float _2555 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _2557;
                    bool _2560;
                    _2557 = _2542;
                    _2560 = false;
                    bool _2561;
                    uint _2558;
                    for (uint _2562 = 0u; _2562 < _2545; _2557 = _2558, _2560 = _2561, _2562++)
                    {
                        bool _2567 = !_2560;
                        bool _2574;
                        if (_2567)
                        {
                            _2574 = _2555 <= Shadows.shadowRects[_2542 + _2562].w;
                        }
                        else
                        {
                            _2574 = false;
                        }
                        if (_2574)
                        {
                            _2558 = _2542 + _2562;
                        }
                        else
                        {
                            _2558 = _2557;
                        }
                        _2561 = _2567 ? _2574 : true;
                    }
                    _2613 = _2557;
                    _2614 = _2546 ? _2560 : false;
                }
                else
                {
                    uint _2612;
                    if (_2073 == 1u)
                    {
                        float3 _2583 = in.in_var_WORLD_POSITION - Lights.lights[_2044].xyz;
                        float3 _2584 = abs(_2583);
                        float _2594 = _2584.x;
                        float _2595 = _2584.y;
                        bool _2601;
                        if (_2594 >= _2595)
                        {
                            _2601 = _2594 >= _2584.z;
                        }
                        else
                        {
                            _2601 = false;
                        }
                        uint _2608;
                        if (_2601)
                        {
                            _2608 = (_2583.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _2608 = (_2595 >= _2584.z) ? ((_2583.y >= 0.0) ? 2u : 3u) : ((_2583.z >= 0.0) ? 4u : 5u);
                        }
                        _2612 = _2542 + min(_2608, (_2545 - 1u));
                    }
                    else
                    {
                        _2612 = _2542;
                    }
                    _2613 = _2612;
                    _2614 = _2546;
                }
                float _2783;
                if (_2614)
                {
                    bool _2622 = Shadows.shadowParams[_2613].y > 0.5;
                    float _2632;
                    if (_2622)
                    {
                        _2632 = Shadows.shadowParams[_2613].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_2044].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _2632 = Shadows.shadowParams[_2613].x;
                    }
                    float4 _2644 = Shadows.shadowMatrices[_2613] * float4(in.in_var_WORLD_POSITION + (_359 * (Lights.shadowInfo.x * _2632)), 1.0);
                    float _2646 = _2644.w;
                    float3 _2650 = _2644.xyz / float3(precise::max(abs(_2646), 9.9999996826552253889678874634872e-21));
                    bool _2656;
                    if (_2646 > 0.0)
                    {
                        _2656 = _2650.z >= 0.0;
                    }
                    else
                    {
                        _2656 = false;
                    }
                    bool _2661;
                    if (_2656)
                    {
                        _2661 = _2650.z <= 1.0;
                    }
                    else
                    {
                        _2661 = false;
                    }
                    bool _2667;
                    if (_2661)
                    {
                        _2667 = abs(_2650.x) <= 1.0;
                    }
                    else
                    {
                        _2667 = false;
                    }
                    bool _2673;
                    if (_2667)
                    {
                        _2673 = abs(_2650.y) <= 1.0;
                    }
                    else
                    {
                        _2673 = false;
                    }
                    float _2675 = fast::clamp(_2650.z, 0.0, 1.0);
                    float _2693;
                    do
                    {
                        if (_2622)
                        {
                            float _2682 = Shadows.shadowParams[_2613].z - Shadows.shadowParams[_2613].w;
                            _2693 = ((Shadows.shadowParams[_2613].z * Shadows.shadowParams[_2613].w) / _2682) / (_2675 + (Shadows.shadowParams[_2613].w / _2682));
                            break;
                        }
                        _2693 = Shadows.shadowParams[_2613].z + (_2675 * (Shadows.shadowParams[_2613].w - Shadows.shadowParams[_2613].z));
                        break;
                    } while(false);
                    float _2697 = _2693 - (Lights.shadowInfo.y * _2632);
                    int2 _2711 = int2(Shadows.shadowRects[_2613].xy);
                    int2 _2715 = (_2711 + int2(Shadows.shadowRects[_2613].zz)) - int2(1);
                    int2 _2718 = clamp(int2(floor(Shadows.shadowRects[_2613].xy + (float2(fast::clamp((_2650.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_2650.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_2613].z))), _2711, _2715);
                    int _2722 = int(Lights.lightInfo.z != 0u);
                    int _2723 = -_2722;
                    float _2725;
                    float _2728;
                    _2725 = 0.0;
                    _2728 = 0.0;
                    float _2726;
                    float _2729;
                    for (int _2730 = _2723; _2730 <= _2722; _2725 = _2726, _2728 = _2729, _2730++)
                    {
                        _2726 = _2725;
                        _2729 = _2728;
                        float _2736;
                        float _2738;
                        for (int _2739 = _2723; _2739 <= _2722; _2726 = _2736, _2729 = _2738, _2739++)
                        {
                            float4 _2756 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_2718 + int2(_2739, _2730), _2711, _2715)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _2757 = _2756.x;
                            float _2775;
                            do
                            {
                                if (_2622)
                                {
                                    float _2764 = Shadows.shadowParams[_2613].z - Shadows.shadowParams[_2613].w;
                                    _2775 = ((Shadows.shadowParams[_2613].z * Shadows.shadowParams[_2613].w) / _2764) / (_2757 + (Shadows.shadowParams[_2613].w / _2764));
                                    break;
                                }
                                _2775 = Shadows.shadowParams[_2613].z + (_2757 * (Shadows.shadowParams[_2613].w - Shadows.shadowParams[_2613].z));
                                break;
                            } while(false);
                            _2738 = _2729 + float(_2775 >= _2697);
                            _2736 = _2726 + 1.0;
                        }
                    }
                    float _2782;
                    if (_2673)
                    {
                        _2782 = _2728 / _2725;
                    }
                    else
                    {
                        _2782 = 1.0;
                    }
                    _2783 = _2782;
                }
                else
                {
                    _2783 = 1.0;
                }
                _2034 = _2033 + (mix(_2534 + (mix(_2352, _2351, _2011) * _2533), _2394, _2015) * _2783);
            }
            _2786 = _2022 + _2033;
        }
        else
        {
            _2786 = _2022;
        }
        float2 _2793 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2808 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2793) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2793) + Material.uvTransform[9u].z));
        float3 _2816 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2808.xyz;
        float3 _2825;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2825 = _2816 + _321.xyz;
        }
        else
        {
            _2825 = (_2816 * (float3(1.0) - _2015)) + _2786;
        }
        float4 _2836;
        if (Material.materialFlags.x == 1u)
        {
            if (_321.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2835;
            _2835.w = 1.0;
            _2836 = _2835;
        }
        else
        {
            _2836 = _321;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _2923 = float4(_2825, _2836.w);
            break;
        }
        float3 _2853 = _2825 * Frame.iblParams.x;
        float3 _2912;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2896;
            do
            {
                float _2864 = precise::min(_2853.x, precise::min(_2853.y, _2853.z));
                float _2872;
                if (_2864 < 0.07999999821186065673828125)
                {
                    _2872 = _2864 - ((6.25 * _2864) * _2864);
                }
                else
                {
                    _2872 = 0.039999999105930328369140625;
                }
                float3 _2874 = _2853 - float3(_2872);
                float _2879 = precise::max(_2874.x, precise::max(_2874.y, _2874.z));
                if (_2879 < 0.7599999904632568359375)
                {
                    _2896 = _2874;
                    break;
                }
                float _2885 = 1.0 - (0.0576000027358531951904296875 / (_2879 + (-0.519999980926513671875)));
                _2896 = mix(_2874 * (_2885 / _2879), float3(1.0) * _2885, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2879 - _2885)) + 1.0))));
                break;
            } while(false);
            _2912 = _2896;
        }
        else
        {
            float3 _2911;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2900 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2853;
                _2911 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2900 * (_2900 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2900 * ((_2900 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _2911 = _2853;
            }
            _2912 = _2911;
        }
        float3 _2917;
        if (Frame.frameFlags.x != 0u)
        {
            _2917 = powr(_2912, float3(0.454545438289642333984375));
        }
        else
        {
            _2917 = _2912;
        }
        _2923 = float4(_2917, _2836.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _2923;
    return out;
}

