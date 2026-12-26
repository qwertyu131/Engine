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

constant float4 _101 = {};

struct PSMain_out
{
    float4 out_var_SV_Target0 [[color(0)]];
};

struct PSMain_in
{
    float2 in_var_TEXCOORD0 [[user(locn4)]];
    float2 in_var_TEXCOORD1 [[user(locn5)]];
    float4 in_var_COLOR0 [[user(locn6)]];
    uint in_var_DRAWFLAGS [[user(locn7)]];
};

fragment PSMain_out PSMain(PSMain_in in [[stage_in]], constant type_Frame& Frame [[buffer(0)]], constant type_Material& Material [[buffer(1)]], texture2d<float> baseColorTexture [[texture(0)]], sampler baseColorSampler [[sampler(0)]])
{
    PSMain_out out = {};
    float4 _245;
    do
    {
        float2 _118 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _133 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _118) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _118) + Material.uvTransform[1u].z));
        float4 _135 = (Material.baseColorFactor * _133) * in.in_var_COLOR0;
        float4 _142;
        if (Material.materialFlags.x == 0u)
        {
            float4 _141 = _135;
            _141.w = 1.0;
            _142 = _141;
        }
        else
        {
            _142 = _135;
        }
        if ((in.in_var_DRAWFLAGS & 2147483648u) != 0u)
        {
            discard_fragment();
        }
        float4 _158;
        if (Material.materialFlags.x == 1u)
        {
            if (_142.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _157;
            _157.w = 1.0;
            _158 = _157;
        }
        else
        {
            _158 = _142;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _245 = float4(_142.xyz, _158.w);
            break;
        }
        float3 _175 = _142.xyz * Frame.iblParams.x;
        float3 _234;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _218;
            do
            {
                float _186 = precise::min(_175.x, precise::min(_175.y, _175.z));
                float _194;
                if (_186 < 0.07999999821186065673828125)
                {
                    _194 = _186 - ((6.25 * _186) * _186);
                }
                else
                {
                    _194 = 0.039999999105930328369140625;
                }
                float3 _196 = _175 - float3(_194);
                float _201 = precise::max(_196.x, precise::max(_196.y, _196.z));
                if (_201 < 0.7599999904632568359375)
                {
                    _218 = _196;
                    break;
                }
                float _207 = 1.0 - (0.0576000027358531951904296875 / (_201 + (-0.519999980926513671875)));
                _218 = mix(_196 * (_207 / _201), float3(1.0) * _207, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_201 - _207)) + 1.0))));
                break;
            } while(false);
            _234 = _218;
        }
        else
        {
            float3 _233;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _222 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _175;
                _233 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_222 * (_222 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_222 * ((_222 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _233 = _175;
            }
            _234 = _233;
        }
        float3 _239;
        if (Frame.frameFlags.x != 0u)
        {
            _239 = powr(_234, float3(0.454545438289642333984375));
        }
        else
        {
            _239 = _234;
        }
        _245 = float4(_239, _158.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _245;
    return out;
}

