#pragma once
// Image-based lighting from an equirectangular HDR (plan F3 Task 5, spec K-B reference mode / K-F).
//
// A by-value port of glTF-Sample-Renderer v1.1.0 (d59d1d6) iblSampler (source/ibl_sampler.js) with its shaders
// (panorama_to_cubemap.frag, ibl_filtering.frag, fullscreen.vert), on the FLOAT path (RGBA32F everywhere: the
// reference browser, Firefox 160 / ANGLE D3D11 on this machine, has EXT_color_buffer_float and
// OES_texture_float_linear, so prepareTextureData keeps the HDR in float and scaleValue = 1):
//   1. the HDR (loadHDR / _rgbeToFloat; here stb_image .hdr, the same RGBE decode: byte * 2^(e - 136)) is a LINEAR,
//      MIRRORED_REPEAT, single-level texture;
//   2. panoramaToCubeMap: a textureSize cube, then generateMipmap (2 x 2 box filter down to 1 x 1);
//   3. cubeMapToLambertian: mip 0 of a textureSize cube, lambertianSampleCount samples;
//   4. cubeMapToGGX: levels 0..mipmapLevels (inclusive) of a textureSize cube, roughness = level / (mipmapLevels - 1),
//      ggxSampleCount samples, u_width = textureSize at every level, lodBias;
//   5. sampleGGXLut: lutResolution^2, 512 samples (hard-coded in sampleLut);
//   6. plan F6 Task 5, the sheen IBL, built only on request (a scene with a LAYER key): cubeMapToSheen (levels
//      0..mipmapLevels as cubeMapToGGX, u_distribution = cCharlie, sheenSamplCount samples) and sampleCharlieLut
//      (lutResolution^2, 512 samples, the Charlie result in .b).
// mipmapLevels = floor(log2(textureSize)) + 1 - lowestMipLevel = u_MipCount of the PBR and background shaders
// (lod = roughness * (u_MipCount - 1)), also of the sheen cube (getIBLRadianceCharlie).
//
// Two implementations with the same Params and the same functions (names as ibl_filtering.frag):
//   GPU (Ibl.cpp, T1 / T2, and OpenGL ES at T0: DeviceLimits.h lacksIblPasses): full-screen passes
//       shaders/ibl/{equirect_to_cube, prefilter_ggx, prefilter_lambert, brdf_lut}.hlsl into each face / mip
//       (ColorAttachment::{arrayLayer, mipLevel});
//   CPU (IblCpu.cpp, D3D11 at T0): the same math in C++, multi-threaded, with seamless trilinear cube sampling.
// Both give the same cubes and LUT within 2 / 255 (tests/unit/renderer/test_reference_mode.cpp).
//
// Cube data layout (CPU): per mip, the 6 faces one after the other (+X, -X, +Y, -Y, +Z, -Z), each s x s RGBA float
// texels, row 0 first in memory (the GL / D3D / Vulkan face texel order: the same direction -> (face, s, t) table).
#include "core/Result.h"
#include "rhi/Rhi.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace eng::renderer::ibl {

// iblSampler constructor values (ibl_sampler.js); sampleLut's u_sampleCount 512.
struct Params {
    uint32_t textureSize = 256;           // r.IBL.Resolution
    uint32_t ggxSampleCount = 1024;       // r.IBL.SpecularSamples
    uint32_t lambertianSampleCount = 2048; // r.IBL.DiffuseSamples
    float lodBias = 0.0f;
    uint32_t lowestMipLevel = 4;
    uint32_t lutResolution = 1024;
    uint32_t lutSampleCount = 512;
    uint32_t sheenSampleCount = 64;       // iblSampler.sheenSamplCount (sic), plan F6 Task 5
    uint32_t threads = 0;                 // CPU path: 0 = one per hardware thread; the result is the same with any number
    // floor(log2(textureSize)) + 1 - lowestMipLevel (at least 2, so roughness = level / (mipmapLevels - 1) is finite).
    uint32_t mipmapLevels() const;
    // Levels written by cubeMapToGGX: 0..mipmapLevels.
    uint32_t ggxLevels() const { return mipmapLevels() + 1; }
    bool operator==(const Params&) const = default;
};

struct Panorama {
    uint32_t width = 0, height = 0;
    std::vector<float> rgb; // linear, rows top-down (first HDR scanline first)
};
// stb_image .hdr (Radiance RGBE). Error{2} for a missing or undecodable file.
Result<Panorama> loadHdr(const std::filesystem::path& path);

struct Cube {
    uint32_t size = 0;                      // mip 0 edge
    std::vector<std::vector<float>> levels; // [mip] = 6 * s * s * 4 floats, s = max(1, size >> mip)
    // How sampleCube treats a tap past a corner of a face: false = the mean of the three texels that meet there (D3D11,
    // D3D12, Vulkan), true = the one of the three on a face +X or -X, as the Metal device of the CI filters. For the
    // tests that compare with a Metal device; what the engine builds on the CPU keeps the mean.
    bool cornerFromXFace = false;
};

// CPU path (IblCpu.cpp).
Cube panoramaToCube(const Panorama& pano, uint32_t size, uint32_t threads = 0); // mip 0 + the full box mip chain
Cube cubeMapToLambertian(const Cube& source, const Params& p);         // 1 level, p.textureSize
Cube cubeMapToGGX(const Cube& source, const Params& p);                // p.ggxLevels() levels
std::vector<float> sampleGGXLut(const Params& p);                      // lutResolution^2 RGBA, row 0 = roughness ~0
// Plan F6 Task 5: iblSampler.cubeMapToSheen (p.ggxLevels() levels, roughness = level / (mipmapLevels - 1)) and
// sampleCharlieLut (lutResolution^2 RGBA = (0, 0, Charlie, 1), row 0 = roughness ~0).
Cube cubeMapToSheen(const Cube& source, const Params& p);
std::vector<float> sampleCharlieLut(const Params& p);
// The same Charlie filter over `levels` levels with roughness = level / (levels - 1) (the builtin environment: its
// specular cube has u_MipCount = levels, lod = roughness * (levels - 1)). `source` needs its box mip chain.
Cube cubeMapToSheenLevels(const Cube& source, const Params& p, uint32_t levels);
// Mip 0 + the full 2 x 2 box chain (generateMipmap) of a size x size cube level (6 faces, RGBA float).
Cube withBoxMips(uint32_t size, std::vector<float> level0);
// Seamless trilinear cube sample as the GPU's SampleLevel (exposed for the tests).
void sampleCubeLod(const Cube& c, const float dir[3], float lod, float out[3]);

// GPU textures of one environment (RGBA32F, sampled).
struct GpuIbl {
    rhi::TextureHandle specular;   // ggxLevels() mips (u_GGXEnvSampler)
    rhi::TextureHandle irradiance; // 1 mip (u_LambertianEnvSampler)
    rhi::TextureHandle lut;        // lutResolution^2 (u_GGXLUT)
    uint32_t mipCount = 0;         // u_MipCount = mipmapLevels()
    // Plan F6 Task 5: the sheen IBL, only when built with `sheen` (else null).
    rhi::TextureHandle charlie;    // ggxLevels() mips (u_CharlieEnvSampler)
    rhi::TextureHandle charlieLut; // lutResolution^2, Charlie in .b (u_CharlieLUT)
};

// The sheen data of a CPU build (plan F6 Task 5); empty `charlie.levels` = none.
struct SheenData {
    Cube charlie;
    std::vector<float> charlieLut;
};

// Plan F10 Task 13: the format of every texture below: RGBA32_FLOAT, as Sample-Renderer's FLOAT path, or RGBA16_FLOAT on a
// device that cannot filter it or render into it (WebGPU and GLES promise neither). Values above the largest half are then 65504.
rhi::Format iblFormat(const rhi::DeviceCaps& caps);

// Uploads CPU results (the CPU path, and the built-in environment).
Result<GpuIbl> upload(rhi::IDevice& dev, const Cube& specular, const Cube& irradiance, const std::vector<float>& lut,
                      uint32_t lutResolution, uint32_t mipCount, bool copySrc = false, const SheenData* sheen = nullptr);
// Plan F10 Task 14b: the rows of one draw into a target `edge` wide with `samples` samples per texel. OpenGL ES draws a face in
// such bands and ends the frame after a few of them: phones and browsers take the context away when the GPU works on one piece
// for seconds. Every texel has all its samples in one draw, so the bands change no value and need no blending into a float target.
struct Band {
    uint32_t y = 0, height = 0;
};
inline constexpr uint64_t kBandSamples = 1ull << 24;  // of a draw
inline constexpr uint64_t kFrameSamples = 1ull << 27; // of the draws between two submits
std::vector<Band> filterBands(uint32_t edge, uint32_t samples);
// GPU path: runs the passes on `dev` (submits and waits). copySrc adds TextureUsage::CopySrc (tests read back). `sheen`
// (plan F6 Task 5) also runs cubeMapToSheen and sampleCharlieLut.
// `texels`: + the texels of the two tables (read back from the device), for uploadIblLut.
struct LutTexels {
    std::vector<float> ggx, charlie; // RGBA as GpuIbl::lut and charlieLut
};
Result<GpuIbl> buildGpu(rhi::IDevice& dev, const std::filesystem::path& shaderDir, const Panorama& pano,
                        const Params& p, bool copySrc = false, bool sheen = false, LutTexels* texels = nullptr);
// CPU path, cached per process by (file, Params): the T0 renderer reuses it across scenes. `sheen`: + the CPU Charlie
// cube and LUT (cached too, computed on the first request).
Result<GpuIbl> buildCpu(rhi::IDevice& dev, const std::filesystem::path& hdr, const Params& p, bool copySrc = false,
                        bool sheen = false, LutTexels* texels = nullptr);

void destroy(rhi::IDevice& dev, GpuIbl& ibl);

// Plan F6 Task 5: Sample-Renderer's u_SheenELUT (assets/images/lut_sheen_E.png, engine/renderer/data). The viewer loads
// it as a browser image (16-bit RGB PNG -> RGBA8: Firefox's libpng png_set_scale_16, round(v * 255 / 65535)), linear
// (gltfTextureInfo linear = true), UNPACK_FLIP_Y false (row 0 = the PNG's first row = roughness ~0), LUTSampler LINEAR /
// CLAMP_TO_EDGE, no mips; the shader reads .r at (N.V, sheenRoughness). Decoded here the same way.
struct SheenELut {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba8;
};
Result<SheenELut> sheenELut(std::span<const uint8_t> png);
// Plan F10 Task 14 (shaders/pbr/material_slots.hlsli iblLutTexture): the three tables in one texture of one level, texel =
// (GGX.r, GGX.g, Charlie, sheen E). It has the size of the largest table; the others are read with a bilinear filter, so a
// table of that size keeps its values. `size`: the edge of ggx and charlie.
struct IblLut {
    uint32_t size = 0;
    std::vector<float> rgba;
};
IblLut packLuts(const LutTexels& luts, uint32_t size, const SheenELut& sheenE);
Result<rhi::TextureHandle> uploadIblLut(rhi::IDevice& dev, const LutTexels& luts, uint32_t size, const SheenELut& sheenE,
                                        bool copySrc = false);
// The embedded file (generated at build from engine/renderer/data/lut_sheen_E.png).
std::span<const uint8_t> embeddedSheenELutPng();

} // namespace eng::renderer::ibl
