// Packed material slots (plan F10 Task 5, section 1.4): WebGPU, GLES 3.2 and WebGL2 promise 16 texture units per fragment
// stage, fewer than the 20 material textures of a LAYER1 / TRANS1 key. A material uses few of them (at most 6 distinct ones
// in the glTF-Sample-Assets), so with PACKED_MATERIAL_TEXTURES = 1 the shader has 8 generic (texture, sampler) pairs and
// the cbuffer MaterialSlots names the pair of each logical slot. shaders/pbr/permutations.json "targetDefines" sets it for
// glsl-es300, glsl-es320 and wgsl, never for the other targets.
//
// Logical slot: TEX_* (0..4), or MATERIAL_SLOT_EXT(TEX_EXT_*) (5..19).
//
// Registers continue those of material_ext.hlsli: space2 b34, t35..t42, s43..s50 and space0 t11. On GLSL ES a unit is a
// (texture, sampler) pair, so materialTex<i> is read with materialSamp<i> only.
#ifndef MATERIAL_SLOTS_HLSLI
#define MATERIAL_SLOTS_HLSLI

#ifndef PACKED_MATERIAL_TEXTURES
#define PACKED_MATERIAL_TEXTURES 0
#endif

#if PACKED_MATERIAL_TEXTURES

#if !FG_CLEARCOAT_SHEEN_SPEC && !FG_TRANSMISSION_VOLUME
#error "PACKED_MATERIAL_TEXTURES needs FG_CLEARCOAT_SHEEN_SPEC or FG_TRANSMISSION_VOLUME"
#endif

#define MATERIAL_UNITS 8
#define MATERIAL_UNIT_WHITE 254u       // no texture: (1, 1, 1, 1)
#define MATERIAL_UNIT_FLAT_NORMAL 255u // no texture: the tangent-space normal (0, 0, 1)
#define MATERIAL_SLOT_EXT(ext) (5u + (ext))

cbuffer MaterialSlots : register(b34, space2)
{
    uint4 slotUnits[5]; // unit of logical slot i = slotUnits[i >> 2][i & 3]: 0..7 or MATERIAL_UNIT_*
};
Texture2D<float4> materialTex0 : register(t35, space2);
Texture2D<float4> materialTex1 : register(t36, space2);
Texture2D<float4> materialTex2 : register(t37, space2);
Texture2D<float4> materialTex3 : register(t38, space2);
Texture2D<float4> materialTex4 : register(t39, space2);
Texture2D<float4> materialTex5 : register(t40, space2);
Texture2D<float4> materialTex6 : register(t41, space2);
Texture2D<float4> materialTex7 : register(t42, space2);
SamplerState materialSamp0 : register(s43, space2);
SamplerState materialSamp1 : register(s44, space2);
SamplerState materialSamp2 : register(s45, space2);
SamplerState materialSamp3 : register(s46, space2);
SamplerState materialSamp4 : register(s47, space2);
SamplerState materialSamp5 : register(s48, space2);
SamplerState materialSamp6 : register(s49, space2);
SamplerState materialSamp7 : register(s50, space2);

// The three lookup tables in one texture, read through brdfLutSampler: (GGX.r, GGX.g, Charlie, sheen E). The GGX and Charlie
// tables keep the channels that the shader reads, so the two names stand for it (common/brdf.hlsli, volume.hlsli,
// material_info.hlsli); the sheen E table moves from .r to .a (material_info.hlsli albedoSheenScalingLUT).
Texture2D<float4> iblLutTexture : register(t11, space0);
#define brdfLutTexture iblLutTexture    // .rg
#define charlieLutTexture iblLutTexture // .b

// The texel of logical slot `slot`. Call it in uniform control flow: it takes the derivatives of `uv`, once and before the
// switch. The samples have explicit gradients, so no implicit derivative is left inside a branch.
#define MATERIAL_UNIT_CASE(i)                                                                                          \
    case i:                                                                                                            \
        s = materialTex##i.SampleGrad(materialSamp##i, uv, dx, dy);                                                    \
        break;
float4 sampleMaterial(uint slot, float2 uv)
{
    const float2 dx = ddx(uv);
    const float2 dy = ddy(uv);
    const uint unit = slotUnits[slot >> 2u][slot & 3u];
    float4 s = float4(1.0, 1.0, 1.0, 1.0); // MATERIAL_UNIT_WHITE
    switch (unit)
    {
        MATERIAL_UNIT_CASE(0)
        MATERIAL_UNIT_CASE(1)
        MATERIAL_UNIT_CASE(2)
        MATERIAL_UNIT_CASE(3)
        MATERIAL_UNIT_CASE(4)
        MATERIAL_UNIT_CASE(5)
        MATERIAL_UNIT_CASE(6)
        MATERIAL_UNIT_CASE(7)
    case MATERIAL_UNIT_FLAT_NORMAL:
        s = float4(0.5, 0.5, 1.0, 1.0);
        break;
    default:
        break;
    }
    return s;
}

// A core texture of the material: SAMPLE_MATERIAL(TEX_NORMAL, normal, uv).
#define SAMPLE_MATERIAL(slot, name, uv) sampleMaterial(slot, uv)

#else

#define SAMPLE_MATERIAL(slot, name, uv) name##Texture.Sample(name##Sampler, uv)

#endif // PACKED_MATERIAL_TEXTURES

#endif // MATERIAL_SLOTS_HLSLI
