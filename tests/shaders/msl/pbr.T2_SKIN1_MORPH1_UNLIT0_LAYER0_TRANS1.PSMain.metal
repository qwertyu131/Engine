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

constant float4 _216 = {};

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
    float4 _2367;
    do
    {
        float2 _238 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _253 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _238) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _238) + Material.uvTransform[1u].z));
        float4 _255 = (Material.baseColorFactor * _253) * in.in_var_COLOR0;
        float4 _262;
        if (Material.materialFlags.x == 0u)
        {
            float4 _261 = _255;
            _261.w = 1.0;
            _262 = _261;
        }
        else
        {
            _262 = _255;
        }
        float3 _266 = Frame.cameraPosition.xyz - in.in_var_WORLD_POSITION;
        float3 _267 = fast::normalize(_266);
        float3 _268 = fast::normalize(in.in_var_TANGENT);
        float3 _269 = fast::normalize(in.in_var_BINORMAL);
        float3 _270 = fast::normalize(in.in_var_NORMAL);
        float3 _271 = dfdx(in.in_var_WORLD_POSITION);
        float3 _272 = dfdy(in.in_var_WORLD_POSITION);
        float3 _273 = cross(_271, _272);
        float3 _291;
        if ((in.in_var_DRAWFLAGS & 4u) != 0u)
        {
            float3 _290;
            if (dot(_273, _273) > 1.0000000031710768509710513471353e-30)
            {
                float3 _282 = fast::normalize(_273);
                float3 _289;
                if (dot(_282, _266) < 0.0)
                {
                    _289 = -_282;
                }
                else
                {
                    _289 = _282;
                }
                _290 = _289;
            }
            else
            {
                _290 = _270;
            }
            _291 = _290;
        }
        else
        {
            _291 = _270;
        }
        float3 _298;
        float3 _299;
        float3 _300;
        if (!gl_FrontFacing)
        {
            _298 = -_269;
            _299 = -_268;
            _300 = -_291;
        }
        else
        {
            _298 = _269;
            _299 = _268;
            _300 = _291;
        }
        float2 _307 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.z == 1u));
        float4 _322 = normalTexture.sample(normalSampler, float2(dot(Material.uvTransform[4u].xy, _307) + Material.uvTransform[4u].z, dot(Material.uvTransform[5u].xy, _307) + Material.uvTransform[5u].z));
        bool _331;
        if (Material.materialFlags.z != 0u)
        {
            _331 = (in.in_var_DRAWFLAGS & 2u) == 0u;
        }
        else
        {
            _331 = false;
        }
        float3 _350;
        if (_331)
        {
            float3 _340 = fast::normalize(((_322.xyz * 2.0) - float3(1.0)) * float3(Material.pbrParams.z, Material.pbrParams.z, 1.0));
            _350 = fast::normalize(((_299 * _340.x) + (_298 * _340.y)) + (_300 * _340.z));
        }
        else
        {
            _350 = _300;
        }
        float2 _357 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.y == 1u));
        float4 _372 = metallicRoughnessTexture.sample(metallicRoughnessSampler, float2(dot(Material.uvTransform[2u].xy, _357) + Material.uvTransform[2u].z, dot(Material.uvTransform[3u].xy, _357) + Material.uvTransform[3u].z));
        float2 _388 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].z & 255u) == 1u));
        float2 _401 = float2(dot(MaterialExt.uvTransformExt[20u].xy, _388) + MaterialExt.uvTransformExt[20u].z, dot(MaterialExt.uvTransformExt[21u].xy, _388) + MaterialExt.uvTransformExt[21u].z);
        bool _404 = MaterialExt.extFlags.z == 0u;
        float4 _445;
        if (_404)
        {
            _445 = transmissionTexture.sample(transmissionSampler, _401);
        }
        else
        {
            uint _408 = MaterialExt.texCoordSetsExt[2u].z >> 8u;
            float4 _416;
            if (_408 == 0u)
            {
                _416 = transmissionTexture.sample(clearcoatSampler, _401);
            }
            else
            {
                _416 = float4(0.0);
            }
            float4 _424;
            if (_408 == 1u)
            {
                _424 = transmissionTexture.sample(sheenSampler, _401);
            }
            else
            {
                _424 = _416;
            }
            float4 _432;
            if (_408 == 5u)
            {
                _432 = transmissionTexture.sample(transmissionSampler, _401);
            }
            else
            {
                _432 = _424;
            }
            float4 _440;
            if (_408 == 6u)
            {
                _440 = transmissionTexture.sample(diffuseTransmissionSampler, _401);
            }
            else
            {
                _440 = _432;
            }
            _445 = _440;
        }
        float2 _451 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[2u].w & 255u) == 1u));
        float2 _464 = float2(dot(MaterialExt.uvTransformExt[22u].xy, _451) + MaterialExt.uvTransformExt[22u].z, dot(MaterialExt.uvTransformExt[23u].xy, _451) + MaterialExt.uvTransformExt[23u].z);
        float4 _505;
        if (_404)
        {
            _505 = thicknessTexture.sample(transmissionSampler, _464);
        }
        else
        {
            uint _468 = MaterialExt.texCoordSetsExt[2u].w >> 8u;
            float4 _476;
            if (_468 == 0u)
            {
                _476 = thicknessTexture.sample(clearcoatSampler, _464);
            }
            else
            {
                _476 = float4(0.0);
            }
            float4 _484;
            if (_468 == 1u)
            {
                _484 = thicknessTexture.sample(sheenSampler, _464);
            }
            else
            {
                _484 = _476;
            }
            float4 _492;
            if (_468 == 5u)
            {
                _492 = thicknessTexture.sample(transmissionSampler, _464);
            }
            else
            {
                _492 = _484;
            }
            float4 _500;
            if (_468 == 6u)
            {
                _500 = thicknessTexture.sample(diffuseTransmissionSampler, _464);
            }
            else
            {
                _500 = _492;
            }
            _505 = _500;
        }
        float2 _511 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].x & 255u) == 1u));
        float2 _524 = float2(dot(MaterialExt.uvTransformExt[24u].xy, _511) + MaterialExt.uvTransformExt[24u].z, dot(MaterialExt.uvTransformExt[25u].xy, _511) + MaterialExt.uvTransformExt[25u].z);
        float4 _565;
        if (_404)
        {
            _565 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _524);
        }
        else
        {
            uint _528 = MaterialExt.texCoordSetsExt[3u].x >> 8u;
            float4 _536;
            if (_528 == 0u)
            {
                _536 = diffuseTransmissionTexture.sample(clearcoatSampler, _524);
            }
            else
            {
                _536 = float4(0.0);
            }
            float4 _544;
            if (_528 == 1u)
            {
                _544 = diffuseTransmissionTexture.sample(sheenSampler, _524);
            }
            else
            {
                _544 = _536;
            }
            float4 _552;
            if (_528 == 5u)
            {
                _552 = diffuseTransmissionTexture.sample(transmissionSampler, _524);
            }
            else
            {
                _552 = _544;
            }
            float4 _560;
            if (_528 == 6u)
            {
                _560 = diffuseTransmissionTexture.sample(diffuseTransmissionSampler, _524);
            }
            else
            {
                _560 = _552;
            }
            _565 = _560;
        }
        float2 _571 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2((MaterialExt.texCoordSetsExt[3u].y & 255u) == 1u));
        float2 _584 = float2(dot(MaterialExt.uvTransformExt[26u].xy, _571) + MaterialExt.uvTransformExt[26u].z, dot(MaterialExt.uvTransformExt[27u].xy, _571) + MaterialExt.uvTransformExt[27u].z);
        float4 _625;
        if (_404)
        {
            _625 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _584);
        }
        else
        {
            uint _588 = MaterialExt.texCoordSetsExt[3u].y >> 8u;
            float4 _596;
            if (_588 == 0u)
            {
                _596 = diffuseTransmissionColorTexture.sample(clearcoatSampler, _584);
            }
            else
            {
                _596 = float4(0.0);
            }
            float4 _604;
            if (_588 == 1u)
            {
                _604 = diffuseTransmissionColorTexture.sample(sheenSampler, _584);
            }
            else
            {
                _604 = _596;
            }
            float4 _612;
            if (_588 == 5u)
            {
                _612 = diffuseTransmissionColorTexture.sample(transmissionSampler, _584);
            }
            else
            {
                _612 = _604;
            }
            float4 _620;
            if (_588 == 6u)
            {
                _620 = diffuseTransmissionColorTexture.sample(diffuseTransmissionSampler, _584);
            }
            else
            {
                _620 = _612;
            }
            _625 = _620;
        }
        float2 _632 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.w == 1u));
        float4 _647 = occlusionTexture.sample(occlusionSampler, float2(dot(Material.uvTransform[6u].xy, _632) + Material.uvTransform[6u].z, dot(Material.uvTransform[7u].xy, _632) + Material.uvTransform[7u].z));
        float _664;
        float3 _665;
        if (Material.materialFlags2.x != 0u)
        {
            _664 = Material.extParams0.y;
            _665 = float3(powr((Material.extParams0.y - 1.0) / (Material.extParams0.y + 1.0), 2.0));
        }
        else
        {
            _664 = 1.5;
            _665 = float3(0.039999999105930328369140625);
        }
        bool _667 = (MaterialExt.extFlags.x & 64u) != 0u;
        float _689;
        float _690;
        if (_667)
        {
            float _680;
            if ((MaterialExt.extFlags.y & 1024u) != 0u)
            {
                _680 = MaterialExt.transmission.x * _445.x;
            }
            else
            {
                _680 = MaterialExt.transmission.x;
            }
            float _688;
            if ((MaterialExt.extFlags.x & 256u) != 0u)
            {
                _688 = MaterialExt.transmission.y;
            }
            else
            {
                _688 = 0.0;
            }
            _689 = _680;
            _690 = _688;
        }
        else
        {
            _689 = 0.0;
            _690 = 0.0;
        }
        bool _692 = (MaterialExt.extFlags.x & 128u) != 0u;
        float _711;
        float3 _712;
        float _713;
        if (_692)
        {
            float _710;
            if ((MaterialExt.extFlags.y & 2048u) != 0u)
            {
                _710 = MaterialExt.transmission.z * _505.y;
            }
            else
            {
                _710 = MaterialExt.transmission.z;
            }
            _711 = _710;
            _712 = MaterialExt.attenuation.xyz;
            _713 = MaterialExt.transmission.w;
        }
        else
        {
            _711 = 0.0;
            _712 = float3(0.0);
            _713 = 0.0;
        }
        bool _715 = (MaterialExt.extFlags.x & 512u) != 0u;
        float _770;
        float _771;
        float3 _772;
        if (_715)
        {
            float _731;
            if ((MaterialExt.extFlags.y & 4096u) != 0u)
            {
                _731 = MaterialExt.diffuseTransmission.w * _565.w;
            }
            else
            {
                _731 = MaterialExt.diffuseTransmission.w;
            }
            float3 _738;
            if ((MaterialExt.extFlags.y & 8192u) != 0u)
            {
                _738 = MaterialExt.diffuseTransmission.xyz * _625.xyz;
            }
            else
            {
                _738 = MaterialExt.diffuseTransmission.xyz;
            }
            float _769;
            if (_692)
            {
                _769 = (_711 * ((length(float3(Object.world[0u][0u], Object.world[0u][1u], Object.world[0u][2u])) + length(float3(Object.world[1u][0u], Object.world[1u][1u], Object.world[1u][2u]))) + length(float3(Object.world[2u][0u], Object.world[2u][1u], Object.world[2u][2u])))) * 0.3333333432674407958984375;
            }
            else
            {
                _769 = 1.0;
            }
            _770 = _731;
            _771 = _769;
            _772 = _738;
        }
        else
        {
            _770 = 0.0;
            _771 = 1.0;
            _772 = float3(0.0);
        }
        float _773 = fast::clamp(fast::clamp(Material.pbrParams.y * _372.y, 0.0, 1.0), 0.0, 1.0);
        float _775 = _773 * _773;
        float3x3 _786 = float3x3(float4(Frame.envRotation[0][0], Frame.envRotation[1][0], Frame.envRotation[2][0], Frame.envRotation[3][0]).xyz, float4(Frame.envRotation[0][1], Frame.envRotation[1][1], Frame.envRotation[2][1], Frame.envRotation[3][1]).xyz, float4(Frame.envRotation[0][2], Frame.envRotation[1][2], Frame.envRotation[2][2], Frame.envRotation[3][2]).xyz);
        float4 _789 = irradianceEnvTexture.sample(envSampler, (_350 * _786));
        float3 _794 = (_789.xyz * Frame.iblParams.y) * _262.xyz;
        float3 _825;
        if (_715)
        {
            float4 _802 = irradianceEnvTexture.sample(envSampler, ((-_350) * _786));
            float3 _805 = (_802.xyz * Frame.iblParams.y) * _772;
            float3 _822;
            if (_692)
            {
                float3 _821;
                do
                {
                    if (_713 == 0.0)
                    {
                        _821 = _805;
                        break;
                    }
                    if (_771 == 0.0)
                    {
                        _821 = _805;
                        break;
                    }
                    _821 = powr(_712, float3(precise::min(_771 / _713, 3.0000000054977557577780399428115e+38))) * _805;
                    break;
                } while(false);
                _822 = _821;
            }
            else
            {
                _822 = _805;
            }
            _825 = mix(_794, _822, float3(_770));
        }
        else
        {
            _825 = _794;
        }
        float3 _1299;
        if (_667)
        {
            float3 _1265;
            float _1266;
            if (_690 != 0.0)
            {
                float _956 = ((_664 - 1.0) * 0.02500000037252902984619140625) * _690;
                float _957 = _664 - _956;
                float _958 = _664 + _956;
                float3 _959 = -_267;
                float3 _960 = fast::normalize(_350);
                float3 _962 = refract(_959, _960, 1.0 / _957);
                float3 _963 = -_960;
                float _964 = dot(_962, _962);
                bool _969;
                if (_964 > 0.0)
                {
                    _969 = _964 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _969 = false;
                }
                float3 _973;
                if (_969)
                {
                    _973 = fast::normalize(_962);
                }
                else
                {
                    _973 = _963;
                }
                float _1016;
                float _1017;
                bool _1024;
                float3 _989 = float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _999 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_973 * _711) * _989), 1.0);
                float2 _1003 = _999.xy / float2(_999.w);
                float2 _1010 = float2((_1003.x * 0.5) + 0.5, 0.5 - (_1003.y * 0.5));
                float3 _1077;
                do
                {
                    _1016 = float(Frame.frameFlags.z & 65535u);
                    _1017 = log2(_1016);
                    float _1022 = _1017 * (_773 * fast::clamp((_957 * 2.0) - 2.0, 0.0, 1.0));
                    _1024 = (Frame.frameFlags.z & 65536u) == 0u;
                    if (_1024)
                    {
                        _1077 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1010, level(_1022)).xyz;
                        break;
                    }
                    float _1033 = exp2(_1022) - 1.0;
                    if (_1033 < 0.5)
                    {
                        _1077 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1010, level(0.0)).xyz;
                        break;
                    }
                    float _1043 = (0.5 * _1033) / _1016;
                    float _1046 = -_1043;
                    _1077 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1010 + float2(_1046)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1010 + float2(_1043, _1046)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1010 + float2(_1046, _1043)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1010 + float2(_1043)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1080 = refract(_959, _960, 1.0 / _664);
                float _1081 = dot(_1080, _1080);
                bool _1086;
                if (_1081 > 0.0)
                {
                    _1086 = _1081 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1086 = false;
                }
                float3 _1090;
                if (_1086)
                {
                    _1090 = fast::normalize(_1080);
                }
                else
                {
                    _1090 = _963;
                }
                float4 _1098 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + ((_1090 * _711) * _989), 1.0);
                float2 _1102 = _1098.xy / float2(_1098.w);
                float2 _1109 = float2((_1102.x * 0.5) + 0.5, 0.5 - (_1102.y * 0.5));
                float3 _1169;
                do
                {
                    float _1116 = _1017 * (_773 * fast::clamp((_664 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1024)
                    {
                        _1169 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1109, level(_1116)).xyz;
                        break;
                    }
                    float _1125 = exp2(_1116) - 1.0;
                    if (_1125 < 0.5)
                    {
                        _1169 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1109, level(0.0)).xyz;
                        break;
                    }
                    float _1135 = (0.5 * _1125) / _1016;
                    float _1138 = -_1135;
                    _1169 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1109 + float2(_1138)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1109 + float2(_1135, _1138)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1109 + float2(_1138, _1135)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1109 + float2(_1135)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                float3 _1172 = refract(_959, _960, 1.0 / _958);
                float _1173 = dot(_1172, _1172);
                bool _1178;
                if (_1173 > 0.0)
                {
                    _1178 = _1173 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _1178 = false;
                }
                float3 _1182;
                if (_1178)
                {
                    _1182 = fast::normalize(_1172);
                }
                else
                {
                    _1182 = _963;
                }
                float3 _1184 = (_1182 * _711) * _989;
                float4 _1191 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _1184, 1.0);
                float2 _1195 = _1191.xy / float2(_1191.w);
                float2 _1202 = float2((_1195.x * 0.5) + 0.5, 0.5 - (_1195.y * 0.5));
                float3 _1262;
                do
                {
                    float _1209 = _1017 * (_773 * fast::clamp((_958 * 2.0) - 2.0, 0.0, 1.0));
                    if (_1024)
                    {
                        _1262 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1202, level(_1209)).xyz;
                        break;
                    }
                    float _1218 = exp2(_1209) - 1.0;
                    if (_1218 < 0.5)
                    {
                        _1262 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _1202, level(0.0)).xyz;
                        break;
                    }
                    float _1228 = (0.5 * _1218) / _1016;
                    float _1231 = -_1228;
                    _1262 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1202 + float2(_1231)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1202 + float2(_1228, _1231)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1202 + float2(_1231, _1228)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_1202 + float2(_1228)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1265 = float3(_1077.x, _1169.y, _1262.z);
                _1266 = length(_1184);
            }
            else
            {
                float3 _835 = fast::normalize(_350);
                float3 _837 = refract(-_267, _835, 1.0 / _664);
                float _839 = dot(_837, _837);
                bool _844;
                if (_839 > 0.0)
                {
                    _844 = _839 < 3.0000000054977557577780399428115e+38;
                }
                else
                {
                    _844 = false;
                }
                float3 _848;
                if (_844)
                {
                    _848 = fast::normalize(_837);
                }
                else
                {
                    _848 = -_835;
                }
                float3 _866 = (_848 * _711) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                float4 _875 = Frame.viewProj * float4(in.in_var_WORLD_POSITION + _866, 1.0);
                float2 _879 = _875.xy / float2(_875.w);
                float2 _886 = float2((_879.x * 0.5) + 0.5, 0.5 - (_879.y * 0.5));
                float3 _953;
                do
                {
                    float _892 = float(Frame.frameFlags.z & 65535u);
                    float _898 = log2(_892) * (_773 * fast::clamp((_664 * 2.0) - 2.0, 0.0, 1.0));
                    if ((Frame.frameFlags.z & 65536u) == 0u)
                    {
                        _953 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _886, level(_898)).xyz;
                        break;
                    }
                    float _909 = exp2(_898) - 1.0;
                    if (_909 < 0.5)
                    {
                        _953 = transmissionFramebufferTexture.sample(transmissionFramebufferSampler, _886, level(0.0)).xyz;
                        break;
                    }
                    float _919 = (0.5 * _909) / _892;
                    float _922 = -_919;
                    _953 = (((transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_886 + float2(_922)), level(0.0)).xyz + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_886 + float2(_919, _922)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_886 + float2(_922, _919)), level(0.0)).xyz) + transmissionFramebufferTexture.sample(transmissionFramebufferSampler, (_886 + float2(_919)), level(0.0)).xyz) * 0.25;
                    break;
                } while(false);
                _1265 = _953;
                _1266 = length(_866);
            }
            float3 _1280;
            do
            {
                if (_713 == 0.0)
                {
                    _1280 = _1265;
                    break;
                }
                if (_1266 == 0.0)
                {
                    _1280 = _1265;
                    break;
                }
                _1280 = powr(_712, float3(precise::min(_1266 / _713, 3.0000000054977557577780399428115e+38))) * _1265;
                break;
            } while(false);
            float4 _1288 = brdfLutTexture.sample(brdfLutSampler, fast::clamp(float2(fast::clamp(dot(_350, _267), 0.0, 1.0), _773), float2(0.0), float2(1.0)), level(0.0));
            _1299 = mix(_825, ((float3(1.0) - ((_665 * _1288.x) + (float3(1.0) * _1288.y))) * _1280) * _262.xyz, float3(_689));
        }
        else
        {
            _1299 = _825;
        }
        float _1301 = fast::clamp(dot(_350, _267), 0.0, 1.0);
        float2 _1303 = fast::clamp(float2(_1301, _773), float2(0.0), float2(1.0));
        float4 _1307 = brdfLutTexture.sample(brdfLutSampler, _1303);
        float3 _1309 = float3(1.0 - _773);
        float _1313 = powr(1.0 - _1301, 5.0);
        float _1316 = _1307.x;
        float _1318 = _1307.y;
        float3 _1321 = (((_262.xyz + ((precise::max(_1309, _262.xyz) - _262.xyz) * _1313)) * _1316) + float3(_1318)) * 1.0;
        float _1323 = 1.0 - (_1316 + _1318);
        float3 _1324 = float3(1.0) - _262.xyz;
        float3 _1327 = (_262.xyz + (_1324 * float3(0.0476190485060214996337890625))) * 1.0;
        float4 _1337 = brdfLutTexture.sample(brdfLutSampler, _1303);
        float _1342 = _1337.x;
        float _1344 = _1337.y;
        float3 _1347 = (((_665 + ((precise::max(_1309, _665) - _665) * _1313)) * _1342) + float3(_1344)) * 1.0;
        float _1349 = 1.0 - (_1342 + _1344);
        float3 _1350 = float3(1.0) - _665;
        float3 _1353 = (_665 + (_1350 * float3(0.0476190485060214996337890625))) * 1.0;
        float3 _1364 = -_267;
        float3 _1374 = (specularEnvTexture.sample(envSampler, (fast::normalize(reflect(_1364, _350)) * _786), level(_773 * (Frame.iblParams.z - 1.0))).xyz * Frame.iblParams.y).xyz;
        float3 _1377 = float3(fast::clamp(fast::clamp(Material.pbrParams.x * _372.z, 0.0, 1.0), 0.0, 1.0));
        float3 _1385 = (mix(mix(_1299, _1374, _1347 + (((_1347 * _1349) * _1353) / (float3(1.0) - (_1353 * _1349)))), (_1321 + (((_1321 * _1323) * _1327) / (float3(1.0) - (_1327 * _1323)))) * _1374, _1377) * 1.0) * (1.0 + (Material.pbrParams.w * (_647.x - 1.0)));
        float3 _2232;
        if (Lights.lightInfo.x != 0u)
        {
            uint _1391 = min(Lights.lightInfo.x, 64u);
            float3 _1393;
            _1393 = float3(0.0);
            float3 _1394;
            for (uint _1396 = 0u; _1396 < _1391; _1393 = _1394, _1396++)
            {
                uint _1401 = 4u * _1396;
                uint _1404 = _1401 + 2u;
                uint _1407 = _1401 + 3u;
                float3 _1419;
                if (uint(Lights.lights[_1407].y) != 0u)
                {
                    _1419 = Lights.lights[_1404].xyz - in.in_var_WORLD_POSITION;
                }
                else
                {
                    _1419 = -Lights.lights[_1401].xyz;
                }
                float3 _1420 = fast::normalize(_1419);
                float _1422 = fast::clamp(dot(_350, _1420), 0.0, 1.0);
                uint _1423 = _1401 + 1u;
                uint _1429 = uint(Lights.lights[_1407].y);
                bool _1430 = _1429 != 0u;
                float _1450;
                if (_1430)
                {
                    float _1434 = length(_1419);
                    float _1449;
                    do
                    {
                        if (Lights.lights[_1401].w <= 0.0)
                        {
                            _1449 = 1.0 / powr(_1434, 2.0);
                            break;
                        }
                        _1449 = precise::max(precise::min(1.0 - powr(_1434 / Lights.lights[_1401].w, 4.0), 1.0), 0.0) / powr(_1434, 2.0);
                        break;
                    } while(false);
                    _1450 = _1449;
                }
                else
                {
                    _1450 = 1.0;
                }
                bool _1451 = _1429 == 2u;
                float _1474;
                if (_1451)
                {
                    float _1473;
                    do
                    {
                        float _1462 = dot(fast::normalize(Lights.lights[_1401].xyz), fast::normalize(-_1419));
                        if (_1462 > Lights.lights[_1407].x)
                        {
                            if (_1462 < Lights.lights[_1404].w)
                            {
                                float _1471 = (_1462 - Lights.lights[_1407].x) / (Lights.lights[_1404].w - Lights.lights[_1407].x);
                                _1473 = _1471 * _1471;
                                break;
                            }
                            _1473 = 1.0;
                            break;
                        }
                        _1473 = 0.0;
                        break;
                    } while(false);
                    _1474 = _1473;
                }
                else
                {
                    _1474 = 1.0;
                }
                float3 _1479 = Lights.lights[_1423].xyz * ((_1450 * _1474) * Lights.lights[_1423].w);
                uint _1483 = uint(precise::max(Lights.lights[_1407].z, 0.0));
                uint _1486 = uint(precise::max(Lights.lights[_1407].w, 1.0));
                bool _1487 = Lights.lights[_1407].z >= 0.0;
                bool _1488 = _1429 == 0u;
                uint _1554;
                bool _1555;
                if (_1488)
                {
                    float _1529 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                    uint _1531;
                    bool _1534;
                    _1531 = _1483;
                    _1534 = false;
                    bool _1535;
                    uint _1532;
                    for (uint _1536 = 0u; _1536 < _1486; _1531 = _1532, _1534 = _1535, _1536++)
                    {
                        bool _1541 = !_1534;
                        bool _1548;
                        if (_1541)
                        {
                            _1548 = _1529 <= Shadows.shadowRects[_1483 + _1536].w;
                        }
                        else
                        {
                            _1548 = false;
                        }
                        if (_1548)
                        {
                            _1532 = _1483 + _1536;
                        }
                        else
                        {
                            _1532 = _1531;
                        }
                        _1535 = _1541 ? _1548 : true;
                    }
                    _1554 = _1531;
                    _1555 = _1487 ? _1534 : false;
                }
                else
                {
                    uint _1524;
                    if (_1429 == 1u)
                    {
                        float3 _1495 = in.in_var_WORLD_POSITION - Lights.lights[_1404].xyz;
                        float3 _1496 = abs(_1495);
                        float _1506 = _1496.x;
                        float _1507 = _1496.y;
                        bool _1513;
                        if (_1506 >= _1507)
                        {
                            _1513 = _1506 >= _1496.z;
                        }
                        else
                        {
                            _1513 = false;
                        }
                        uint _1520;
                        if (_1513)
                        {
                            _1520 = (_1495.x >= 0.0) ? 0u : 1u;
                        }
                        else
                        {
                            _1520 = (_1507 >= _1496.z) ? ((_1495.y >= 0.0) ? 2u : 3u) : ((_1495.z >= 0.0) ? 4u : 5u);
                        }
                        _1524 = _1483 + min(_1520, (_1486 - 1u));
                    }
                    else
                    {
                        _1524 = _1483;
                    }
                    _1554 = _1524;
                    _1555 = _1487;
                }
                float _1724;
                if (_1555)
                {
                    bool _1563 = Shadows.shadowParams[_1554].y > 0.5;
                    float _1573;
                    if (_1563)
                    {
                        _1573 = Shadows.shadowParams[_1554].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1404].xyz), 9.9999997473787516355514526367188e-05);
                    }
                    else
                    {
                        _1573 = Shadows.shadowParams[_1554].x;
                    }
                    float4 _1585 = Shadows.shadowMatrices[_1554] * float4(in.in_var_WORLD_POSITION + (_300 * (Lights.shadowInfo.x * _1573)), 1.0);
                    float _1587 = _1585.w;
                    float3 _1591 = _1585.xyz / float3(precise::max(abs(_1587), 9.9999996826552253889678874634872e-21));
                    bool _1597;
                    if (_1587 > 0.0)
                    {
                        _1597 = _1591.z >= 0.0;
                    }
                    else
                    {
                        _1597 = false;
                    }
                    bool _1602;
                    if (_1597)
                    {
                        _1602 = _1591.z <= 1.0;
                    }
                    else
                    {
                        _1602 = false;
                    }
                    bool _1608;
                    if (_1602)
                    {
                        _1608 = abs(_1591.x) <= 1.0;
                    }
                    else
                    {
                        _1608 = false;
                    }
                    bool _1614;
                    if (_1608)
                    {
                        _1614 = abs(_1591.y) <= 1.0;
                    }
                    else
                    {
                        _1614 = false;
                    }
                    float _1616 = fast::clamp(_1591.z, 0.0, 1.0);
                    float _1634;
                    do
                    {
                        if (_1563)
                        {
                            float _1623 = Shadows.shadowParams[_1554].z - Shadows.shadowParams[_1554].w;
                            _1634 = ((Shadows.shadowParams[_1554].z * Shadows.shadowParams[_1554].w) / _1623) / (_1616 + (Shadows.shadowParams[_1554].w / _1623));
                            break;
                        }
                        _1634 = Shadows.shadowParams[_1554].z + (_1616 * (Shadows.shadowParams[_1554].w - Shadows.shadowParams[_1554].z));
                        break;
                    } while(false);
                    float _1638 = _1634 - (Lights.shadowInfo.y * _1573);
                    int2 _1652 = int2(Shadows.shadowRects[_1554].xy);
                    int2 _1656 = (_1652 + int2(Shadows.shadowRects[_1554].zz)) - int2(1);
                    int2 _1659 = clamp(int2(floor(Shadows.shadowRects[_1554].xy + (float2(fast::clamp((_1591.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1591.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1554].z))), _1652, _1656);
                    int _1663 = int(Lights.lightInfo.z != 0u);
                    int _1664 = -_1663;
                    float _1666;
                    float _1669;
                    _1666 = 0.0;
                    _1669 = 0.0;
                    float _1667;
                    float _1670;
                    for (int _1671 = _1664; _1671 <= _1663; _1666 = _1667, _1669 = _1670, _1671++)
                    {
                        _1667 = _1666;
                        _1670 = _1669;
                        float _1677;
                        float _1679;
                        for (int _1680 = _1664; _1680 <= _1663; _1667 = _1677, _1670 = _1679, _1680++)
                        {
                            float4 _1697 = shadowAtlas.sample(shadowSampler, ((float2(clamp(_1659 + int2(_1680, _1671), _1652, _1656)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                            float _1698 = _1697.x;
                            float _1716;
                            do
                            {
                                if (_1563)
                                {
                                    float _1705 = Shadows.shadowParams[_1554].z - Shadows.shadowParams[_1554].w;
                                    _1716 = ((Shadows.shadowParams[_1554].z * Shadows.shadowParams[_1554].w) / _1705) / (_1698 + (Shadows.shadowParams[_1554].w / _1705));
                                    break;
                                }
                                _1716 = Shadows.shadowParams[_1554].z + (_1698 * (Shadows.shadowParams[_1554].w - Shadows.shadowParams[_1554].z));
                                break;
                            } while(false);
                            _1679 = _1670 + float(_1716 >= _1638);
                            _1677 = _1667 + 1.0;
                        }
                    }
                    float _1723;
                    if (_1614)
                    {
                        _1723 = _1669 / _1666;
                    }
                    else
                    {
                        _1723 = 1.0;
                    }
                    _1724 = _1723;
                }
                else
                {
                    _1724 = 1.0;
                }
                float _1972;
                if ((MaterialExt.extFlags.x & 576u) != 0u)
                {
                    float3 _1735;
                    if (dot(_300, _1420) < 0.0)
                    {
                        _1735 = -_300;
                    }
                    else
                    {
                        _1735 = _300;
                    }
                    uint _1801;
                    bool _1802;
                    if (_1488)
                    {
                        float _1776 = dot(in.in_var_WORLD_POSITION - Frame.cameraPosition.xyz, Lights.viewForward.xyz);
                        uint _1778;
                        bool _1781;
                        _1778 = _1483;
                        _1781 = false;
                        bool _1782;
                        uint _1779;
                        for (uint _1783 = 0u; _1783 < _1486; _1778 = _1779, _1781 = _1782, _1783++)
                        {
                            bool _1788 = !_1781;
                            bool _1795;
                            if (_1788)
                            {
                                _1795 = _1776 <= Shadows.shadowRects[_1483 + _1783].w;
                            }
                            else
                            {
                                _1795 = false;
                            }
                            if (_1795)
                            {
                                _1779 = _1483 + _1783;
                            }
                            else
                            {
                                _1779 = _1778;
                            }
                            _1782 = _1788 ? _1795 : true;
                        }
                        _1801 = _1778;
                        _1802 = _1487 ? _1781 : false;
                    }
                    else
                    {
                        uint _1771;
                        if (_1429 == 1u)
                        {
                            float3 _1742 = in.in_var_WORLD_POSITION - Lights.lights[_1404].xyz;
                            float3 _1743 = abs(_1742);
                            float _1753 = _1743.x;
                            float _1754 = _1743.y;
                            bool _1760;
                            if (_1753 >= _1754)
                            {
                                _1760 = _1753 >= _1743.z;
                            }
                            else
                            {
                                _1760 = false;
                            }
                            uint _1767;
                            if (_1760)
                            {
                                _1767 = (_1742.x >= 0.0) ? 0u : 1u;
                            }
                            else
                            {
                                _1767 = (_1754 >= _1743.z) ? ((_1742.y >= 0.0) ? 2u : 3u) : ((_1742.z >= 0.0) ? 4u : 5u);
                            }
                            _1771 = _1483 + min(_1767, (_1486 - 1u));
                        }
                        else
                        {
                            _1771 = _1483;
                        }
                        _1801 = _1771;
                        _1802 = _1487;
                    }
                    float _1971;
                    if (_1802)
                    {
                        bool _1810 = Shadows.shadowParams[_1801].y > 0.5;
                        float _1820;
                        if (_1810)
                        {
                            _1820 = Shadows.shadowParams[_1801].x * precise::max(length(in.in_var_WORLD_POSITION - Lights.lights[_1404].xyz), 9.9999997473787516355514526367188e-05);
                        }
                        else
                        {
                            _1820 = Shadows.shadowParams[_1801].x;
                        }
                        float4 _1832 = Shadows.shadowMatrices[_1801] * float4(in.in_var_WORLD_POSITION + (_1735 * (Lights.shadowInfo.x * _1820)), 1.0);
                        float _1834 = _1832.w;
                        float3 _1838 = _1832.xyz / float3(precise::max(abs(_1834), 9.9999996826552253889678874634872e-21));
                        bool _1844;
                        if (_1834 > 0.0)
                        {
                            _1844 = _1838.z >= 0.0;
                        }
                        else
                        {
                            _1844 = false;
                        }
                        bool _1849;
                        if (_1844)
                        {
                            _1849 = _1838.z <= 1.0;
                        }
                        else
                        {
                            _1849 = false;
                        }
                        bool _1855;
                        if (_1849)
                        {
                            _1855 = abs(_1838.x) <= 1.0;
                        }
                        else
                        {
                            _1855 = false;
                        }
                        bool _1861;
                        if (_1855)
                        {
                            _1861 = abs(_1838.y) <= 1.0;
                        }
                        else
                        {
                            _1861 = false;
                        }
                        float _1863 = fast::clamp(_1838.z, 0.0, 1.0);
                        float _1881;
                        do
                        {
                            if (_1810)
                            {
                                float _1870 = Shadows.shadowParams[_1801].z - Shadows.shadowParams[_1801].w;
                                _1881 = ((Shadows.shadowParams[_1801].z * Shadows.shadowParams[_1801].w) / _1870) / (_1863 + (Shadows.shadowParams[_1801].w / _1870));
                                break;
                            }
                            _1881 = Shadows.shadowParams[_1801].z + (_1863 * (Shadows.shadowParams[_1801].w - Shadows.shadowParams[_1801].z));
                            break;
                        } while(false);
                        float _1885 = _1881 - (Lights.shadowInfo.y * _1820);
                        int2 _1899 = int2(Shadows.shadowRects[_1801].xy);
                        int2 _1903 = (_1899 + int2(Shadows.shadowRects[_1801].zz)) - int2(1);
                        int2 _1906 = clamp(int2(floor(Shadows.shadowRects[_1801].xy + (float2(fast::clamp((_1838.x * 0.5) + 0.5, 0.0, 1.0), fast::clamp(0.5 - (_1838.y * 0.5), 0.0, 1.0)) * Shadows.shadowRects[_1801].z))), _1899, _1903);
                        int _1910 = int(Lights.lightInfo.z != 0u);
                        int _1911 = -_1910;
                        float _1913;
                        float _1916;
                        _1913 = 0.0;
                        _1916 = 0.0;
                        float _1914;
                        float _1917;
                        for (int _1918 = _1911; _1918 <= _1910; _1913 = _1914, _1916 = _1917, _1918++)
                        {
                            _1914 = _1913;
                            _1917 = _1916;
                            float _1924;
                            float _1926;
                            for (int _1927 = _1911; _1927 <= _1910; _1914 = _1924, _1917 = _1926, _1927++)
                            {
                                float4 _1944 = shadowAtlasOpaque.sample(shadowSampler, ((float2(clamp(_1906 + int2(_1927, _1918), _1899, _1903)) + float2(0.5)) * Lights.shadowInfo.zw), level(0.0));
                                float _1945 = _1944.x;
                                float _1963;
                                do
                                {
                                    if (_1810)
                                    {
                                        float _1952 = Shadows.shadowParams[_1801].z - Shadows.shadowParams[_1801].w;
                                        _1963 = ((Shadows.shadowParams[_1801].z * Shadows.shadowParams[_1801].w) / _1952) / (_1945 + (Shadows.shadowParams[_1801].w / _1952));
                                        break;
                                    }
                                    _1963 = Shadows.shadowParams[_1801].z + (_1945 * (Shadows.shadowParams[_1801].w - Shadows.shadowParams[_1801].z));
                                    break;
                                } while(false);
                                _1926 = _1917 + float(_1963 >= _1885);
                                _1924 = _1914 + 1.0;
                            }
                        }
                        float _1970;
                        if (_1861)
                        {
                            _1970 = _1916 / _1913;
                        }
                        else
                        {
                            _1970 = 1.0;
                        }
                        _1971 = _1970;
                    }
                    else
                    {
                        _1971 = 1.0;
                    }
                    _1972 = _1971;
                }
                else
                {
                    _1972 = _1724;
                }
                float3 _1973 = _1479 * _1972;
                float3 _1974 = _1479 * _1724;
                float3 _1977 = (_1974 * _1422) * (_262.xyz * float3(0.3183098733425140380859375));
                float3 _2005;
                if (_715)
                {
                    float3 _1985 = (_1973 * fast::clamp(dot(-_350, _1420), 0.0, 1.0)) * (_772 * float3(0.3183098733425140380859375));
                    float3 _2002;
                    if (_692)
                    {
                        float3 _2001;
                        do
                        {
                            if (_713 == 0.0)
                            {
                                _2001 = _1985;
                                break;
                            }
                            if (_771 == 0.0)
                            {
                                _2001 = _1985;
                                break;
                            }
                            _2001 = powr(_712, float3(precise::min(_771 / _713, 3.0000000054977557577780399428115e+38))) * _1985;
                            break;
                        } while(false);
                        _2002 = _2001;
                    }
                    else
                    {
                        _2002 = _1985;
                    }
                    _2005 = mix(_1977, _2002, float3(_770));
                }
                else
                {
                    _2005 = _1977;
                }
                float3 _2171;
                float3 _2172;
                if (_667)
                {
                    float3 _2010 = fast::normalize(_350);
                    float3 _2012 = refract(_1364, _2010, 1.0 / _664);
                    float _2014 = dot(_2012, _2012);
                    bool _2019;
                    if (_2014 > 0.0)
                    {
                        _2019 = _2014 < 3.0000000054977557577780399428115e+38;
                    }
                    else
                    {
                        _2019 = false;
                    }
                    float3 _2023;
                    if (_2019)
                    {
                        _2023 = fast::normalize(_2012);
                    }
                    else
                    {
                        _2023 = -_2010;
                    }
                    float3 _2041 = (_2023 * _711) * float3(length(float3(Object.world[0][0], Object.world[0][1], Object.world[0][2])), length(float3(Object.world[1][0], Object.world[1][1], Object.world[1][2])), length(float3(Object.world[2][0], Object.world[2][1], Object.world[2][2])));
                    float3 _2042 = _1419 - _2041;
                    float _2048 = precise::max(_775 * fast::clamp((_664 * 2.0) - 2.0, 0.0, 1.0), 0.00202500005252659320831298828125);
                    float3 _2049 = fast::normalize(_267);
                    float3 _2050 = fast::normalize(fast::normalize(_2042));
                    float3 _2056 = fast::normalize(_2050 + ((_2010 * 2.0) * dot(-_2050, _2010)));
                    float3 _2058 = fast::normalize(_2056 + _2049);
                    float _2060 = fast::clamp(dot(_2010, _2058), 0.0, 1.0);
                    float _2061 = _2048 * _2048;
                    float _2065 = ((_2060 * _2060) * (_2061 - 1.0)) + 1.0;
                    float _2077 = fast::clamp(dot(_2010, _2056), 0.0, 1.0);
                    float _2079 = fast::clamp(dot(_2010, _2049), 0.0, 1.0);
                    float _2098;
                    do
                    {
                        float _2083 = 1.0 - _2061;
                        float _2093 = (_2077 * sqrt(((_2079 * _2079) * _2083) + _2061)) + (_2079 * sqrt(((_2077 * _2077) * _2083) + _2061));
                        if (_2093 > 0.0)
                        {
                            _2098 = 0.5 / _2093;
                            break;
                        }
                        _2098 = 0.0;
                        break;
                    } while(false);
                    float3 _2103 = _1973 * ((((float3(1.0) - (_665 + (_1350 * powr(fast::clamp(1.0 - fast::clamp(dot(_2049, _2058), 0.0, 1.0), 0.0, 1.0), 5.0)))) * _262.xyz) * (_2061 / ((3.1415927410125732421875 * _2065) * _2065))) * _2098);
                    float3 _2121;
                    if (_692)
                    {
                        float _2106 = length(_2041);
                        float3 _2120;
                        do
                        {
                            if (_713 == 0.0)
                            {
                                _2120 = _2103;
                                break;
                            }
                            if (_2106 == 0.0)
                            {
                                _2120 = _2103;
                                break;
                            }
                            _2120 = powr(_712, float3(precise::min(_2106 / _713, 3.0000000054977557577780399428115e+38))) * _2103;
                            break;
                        } while(false);
                        _2121 = _2120;
                    }
                    else
                    {
                        _2121 = _2103;
                    }
                    float _2143;
                    if (_1430)
                    {
                        float _2127 = length(_2042);
                        float _2142;
                        do
                        {
                            if (Lights.lights[_1401].w <= 0.0)
                            {
                                _2142 = 1.0 / powr(_2127, 2.0);
                                break;
                            }
                            _2142 = precise::max(precise::min(1.0 - powr(_2127 / Lights.lights[_1401].w, 4.0), 1.0), 0.0) / powr(_2127, 2.0);
                            break;
                        } while(false);
                        _2143 = _2142;
                    }
                    else
                    {
                        _2143 = 1.0;
                    }
                    float _2166;
                    if (_1451)
                    {
                        float _2165;
                        do
                        {
                            float _2154 = dot(fast::normalize(Lights.lights[_1401].xyz), fast::normalize(-_2042));
                            if (_2154 > Lights.lights[_1407].x)
                            {
                                if (_2154 < Lights.lights[_1404].w)
                                {
                                    float _2163 = (_2154 - Lights.lights[_1407].x) / (Lights.lights[_1404].w - Lights.lights[_1407].x);
                                    _2165 = _2163 * _2163;
                                    break;
                                }
                                _2165 = 1.0;
                                break;
                            }
                            _2165 = 0.0;
                            break;
                        } while(false);
                        _2166 = _2165;
                    }
                    else
                    {
                        _2166 = 1.0;
                    }
                    _2171 = mix(_2005, _2121, float3(_689));
                    _2172 = (Lights.lights[_1423].xyz * ((_2143 * _2166) * Lights.lights[_1423].w)) * _1724;
                }
                else
                {
                    _2171 = _2005;
                    _2172 = _1974;
                }
                float3 _2174 = fast::normalize(_1420 + _267);
                float _2176 = fast::clamp(dot(_350, _2174), 0.0, 1.0);
                float3 _2179 = _665 * 1.0;
                float _2184 = powr(fast::clamp(1.0 - abs(fast::clamp(dot(_267, _2174), 0.0, 1.0)), 0.0, 1.0), 5.0);
                float3 _2226;
                if (Lights.lightInfo.y != 0u)
                {
                    float _2198;
                    float _2195 = precise::max(_775, 0.00202500005252659320831298828125);
                    float _2215;
                    do
                    {
                        _2198 = _2195 * _2195;
                        float _2200 = 1.0 - _2198;
                        float _2210 = (_1422 * sqrt(((_1301 * _1301) * _2200) + _2198)) + (_1301 * sqrt(((_1422 * _1422) * _2200) + _2198));
                        if (_2210 > 0.0)
                        {
                            _2215 = 0.5 / _2210;
                            break;
                        }
                        _2215 = 0.0;
                        break;
                    } while(false);
                    float _2219 = ((_2176 * _2176) * (_2198 - 1.0)) + 1.0;
                    _2226 = (_2172 * _1422) * float3(_2215 * (_2198 / ((3.1415927410125732421875 * _2219) * _2219)));
                }
                else
                {
                    _2226 = float3(0.0);
                }
                _1394 = _1393 + (mix(mix(_2171, _2226, _2179 + ((float3(1.0) - _2179) * _2184)), (_262.xyz + (_1324 * _2184)) * _2226, _1377) * 1.0);
            }
            _2232 = _1385 + _1393;
        }
        else
        {
            _2232 = _1385;
        }
        float2 _2239 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets2.x == 1u));
        float4 _2254 = emissiveTexture.sample(emissiveSampler, float2(dot(Material.uvTransform[8u].xy, _2239) + Material.uvTransform[8u].z, dot(Material.uvTransform[9u].xy, _2239) + Material.uvTransform[9u].z));
        float3 _2262 = (Material.emissiveFactor.xyz * Material.extParams0.x) * _2254.xyz;
        float3 _2269;
        if ((in.in_var_DRAWFLAGS & 1u) != 0u)
        {
            _2269 = _2262 + _262.xyz;
        }
        else
        {
            _2269 = _2262 + _2232;
        }
        float4 _2280;
        if (Material.materialFlags.x == 1u)
        {
            if (_262.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _2279;
            _2279.w = 1.0;
            _2280 = _2279;
        }
        else
        {
            _2280 = _262;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _2367 = float4(_2269, _2280.w);
            break;
        }
        float3 _2297 = _2269 * Frame.iblParams.x;
        float3 _2356;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _2355;
            do
            {
                float _2323 = precise::min(_2297.x, precise::min(_2297.y, _2297.z));
                float _2331;
                if (_2323 < 0.07999999821186065673828125)
                {
                    _2331 = _2323 - ((6.25 * _2323) * _2323);
                }
                else
                {
                    _2331 = 0.039999999105930328369140625;
                }
                float3 _2333 = _2297 - float3(_2331);
                float _2338 = precise::max(_2333.x, precise::max(_2333.y, _2333.z));
                if (_2338 < 0.7599999904632568359375)
                {
                    _2355 = _2333;
                    break;
                }
                float _2344 = 1.0 - (0.0576000027358531951904296875 / (_2338 + (-0.519999980926513671875)));
                _2355 = mix(_2333 * (_2344 / _2338), float3(1.0) * _2344, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_2338 - _2344)) + 1.0))));
                break;
            } while(false);
            _2356 = _2355;
        }
        else
        {
            float3 _2316;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _2305 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _2297;
                _2316 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_2305 * (_2305 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_2305 * ((_2305 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _2316 = _2297;
            }
            _2356 = _2316;
        }
        float3 _2361;
        if (Frame.frameFlags.x != 0u)
        {
            _2361 = powr(_2356, float3(0.454545438289642333984375));
        }
        else
        {
            _2361 = _2356;
        }
        _2367 = float4(_2361, _2280.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _2367;
    return out;
}

