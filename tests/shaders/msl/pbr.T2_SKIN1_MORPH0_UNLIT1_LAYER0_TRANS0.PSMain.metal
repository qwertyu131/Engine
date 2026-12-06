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

constant float4 _99 = {};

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
    float4 _243;
    do
    {
        float2 _116 = select(in.in_var_TEXCOORD0, in.in_var_TEXCOORD1, bool2(Material.texCoordSets.x == 1u));
        float4 _131 = baseColorTexture.sample(baseColorSampler, float2(dot(Material.uvTransform[0u].xy, _116) + Material.uvTransform[0u].z, dot(Material.uvTransform[1u].xy, _116) + Material.uvTransform[1u].z));
        float4 _133 = (Material.baseColorFactor * _131) * in.in_var_COLOR0;
        float4 _140;
        if (Material.materialFlags.x == 0u)
        {
            float4 _139 = _133;
            _139.w = 1.0;
            _140 = _139;
        }
        else
        {
            _140 = _133;
        }
        if ((in.in_var_DRAWFLAGS & 2147483648u) != 0u)
        {
            discard_fragment();
        }
        float4 _156;
        if (Material.materialFlags.x == 1u)
        {
            if (_140.w < Material.alphaParams.x)
            {
                discard_fragment();
            }
            float4 _155;
            _155.w = 1.0;
            _156 = _155;
        }
        else
        {
            _156 = _140;
        }
        if (Frame.frameFlags.w != 0u)
        {
            _243 = float4(_140.xyz, _156.w);
            break;
        }
        float3 _173 = _140.xyz * Frame.iblParams.x;
        float3 _232;
        if (Frame.frameFlags.y == 0u)
        {
            float3 _216;
            do
            {
                float _184 = precise::min(_173.x, precise::min(_173.y, _173.z));
                float _192;
                if (_184 < 0.07999999821186065673828125)
                {
                    _192 = _184 - ((6.25 * _184) * _184);
                }
                else
                {
                    _192 = 0.039999999105930328369140625;
                }
                float3 _194 = _173 - float3(_192);
                float _199 = precise::max(_194.x, precise::max(_194.y, _194.z));
                if (_199 < 0.7599999904632568359375)
                {
                    _216 = _194;
                    break;
                }
                float _205 = 1.0 - (0.0576000027358531951904296875 / (_199 + (-0.519999980926513671875)));
                _216 = mix(_194 * (_205 / _199), float3(1.0) * _205, float3(1.0 - (1.0 / ((0.1500000059604644775390625 * (_199 - _205)) + 1.0))));
                break;
            } while(false);
            _232 = _216;
        }
        else
        {
            float3 _231;
            if (Frame.frameFlags.y == 1u)
            {
                float3 _220 = float3x3(float3(0.59719002246856689453125, 0.075999997556209564208984375, 0.0284000001847743988037109375), float3(0.354579985141754150390625, 0.908339977264404296875, 0.13382999598979949951171875), float3(0.048229999840259552001953125, 0.0156599991023540496826171875, 0.837769985198974609375)) * _173;
                _231 = fast::clamp(float3x3(float3(1.60475003719329833984375, -0.10208000242710113525390625, -0.00326999998651444911956787109375), float3(-0.5310800075531005859375, 1.108129978179931640625, -0.07276000082492828369140625), float3(-0.0736699998378753662109375, -0.00604999996721744537353515625, 1.0760200023651123046875)) * (((_220 * (_220 + float3(0.02457859925925731658935546875))) - float3(9.0537003416102379560470581054688e-05)) / ((_220 * ((_220 * 0.98372900485992431640625) + float3(0.4329510033130645751953125))) + float3(0.23808099329471588134765625))), float3(0.0), float3(1.0));
            }
            else
            {
                _231 = _173;
            }
            _232 = _231;
        }
        float3 _237;
        if (Frame.frameFlags.x != 0u)
        {
            _237 = powr(_232, float3(0.454545438289642333984375));
        }
        else
        {
            _237 = _232;
        }
        _243 = float4(_237, _156.w);
        break;
    } while(false);
    out.out_var_SV_Target0 = _243;
    return out;
}

