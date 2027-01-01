// GPU path of the IBL (plan F3 Task 5, T1 / T2 devices; plan F10 Task 14b, OpenGL ES 3.0) and the texture upload shared
// with the CPU path. See Ibl.h.
//
// glTF-Sample-Renderer v1.1.0 (d59d1d6) iblSampler.filterAll (source/ibl_sampler.js), pass by pass:
//   panoramaToCubeMap   shaders/ibl/equirect_to_cube.hlsl, every face and mip of the source cube (the box mip chain of
//                       generateMipmap computed from the panorama, see the shader);
//   cubeMapToLambertian shaders/ibl/prefilter_lambert.hlsl, mip 0, lambertianSampleCount;
//   cubeMapToGGX        shaders/ibl/prefilter_ggx.hlsl, levels 0..mipmapLevels, roughness = level / (mipmapLevels - 1);
//   sampleGGXLut        shaders/ibl/brdf_lut.hlsl, lutResolution^2, lutSampleCount;
//   cubeMapToSheen      plan F6 Task 5 (on request): prefilter_ggx.hlsl PSCharlie (u_distribution = cCharlie), levels
//                       0..mipmapLevels, sheenSampleCount;
//   sampleCharlieLut    brdf_lut.hlsl PSCharlie (u_distribution = cCharlie), lutResolution^2, lutSampleCount.
// applyFilter's uniforms: u_roughness, u_sampleCount, u_width = textureSize (not the mip's edge), u_lodBias,
// u_distribution, u_currentFace, u_intensityScale = scaleValue = 1 (FLOAT path). Every target is iblFormat().
#include "Ibl.h"

#include "builtin/Ibl.h"

#include "core/Log.h"
#include "core/Progress.h"
#include "rhi/ShaderLibrary.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <memory>

namespace eng::renderer::ibl {

namespace {

using namespace rhi;

struct FilterCB {
    int32_t ints[4];  // face, sampleCount, width, distribution
    float floats[4];  // roughness, lodBias, intensityScale, target size
};
static_assert(sizeof(FilterCB) == 32);

struct Pass {
    PipelineHandle pipeline;
    std::vector<BindGroupLayout> layouts;
    ShaderHandle vs, ps;
};

Result<Pass> makePass(IDevice& dev, const std::filesystem::path& shaderDir, const char* shader, Format format,
                      const char* psEntry = "PSMain") {
    const DeviceCaps& caps = dev.caps();
    const std::string key = singleBuildKey(caps, "default");
    auto vsBlob = ShaderLibrary::load(shaderDir, shader, "VSMain", caps, key);
    if (!vsBlob) {
        return std::unexpected(vsBlob.error());
    }
    auto psBlob = ShaderLibrary::load(shaderDir, shader, psEntry, caps, key);
    if (!psBlob) {
        return std::unexpected(psBlob.error());
    }
    auto layouts = deriveBindGroupLayouts(vsBlob->reflection, psBlob->reflection);
    if (!layouts) {
        return std::unexpected(layouts.error());
    }
    Pass p;
    auto vs = dev.createShader(*vsBlob);
    if (!vs) {
        return std::unexpected(vs.error());
    }
    p.vs = *vs;
    auto ps = dev.createShader(*psBlob);
    if (!ps) {
        dev.destroy(p.vs);
        return std::unexpected(ps.error());
    }
    p.ps = *ps;
    GraphicsPipelineDesc pd;
    pd.vs = p.vs;
    pd.ps = p.ps;
    pd.colorFormats = {format};
    pd.debugName = std::string("IBL ") + shader + " " + psEntry;
    auto pipe = dev.createGraphicsPipeline(pd);
    if (!pipe) {
        dev.destroy(p.ps);
        dev.destroy(p.vs);
        return std::unexpected(pipe.error());
    }
    p.pipeline = *pipe;
    p.layouts = std::move(*layouts);
    return p;
}

void destroyPass(IDevice& dev, Pass& p) {
    if (p.pipeline) {
        dev.destroy(p.pipeline);
    }
    if (p.ps) {
        dev.destroy(p.ps);
    }
    if (p.vs) {
        dev.destroy(p.vs);
    }
    p = {};
}

// RGBA texels as an upload in iblFormat(): the floats themselves or their halves, kept alive by the object.
struct Texels {
    std::vector<uint16_t> half;
    std::span<const std::byte> bytes;
    Texels(Format format, std::span<const float> v) : bytes(std::as_bytes(v)) {
        if (format != Format::RGBA32_FLOAT) {
            half.reserve(v.size());
            for (const float f : v) {
                half.push_back(scenes::ibl::floatToHalf(std::clamp(f, -65504.0f, 65504.0f)));
            }
            bytes = std::as_bytes(std::span(half));
        }
    }
    Texels(const Texels&) = delete;
    Texels& operator=(const Texels&) = delete;
};

float halfToFloat(uint16_t h) {
    const int e = (h >> 10) & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(float(m), -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp(float(1024 + m), e - 25);
    return (h & 0x8000) != 0 ? -v : v;
}

TextureUsage usage(bool renderTarget, bool copySrc) {
    TextureUsage u = TextureUsage::Sampled;
    if (renderTarget) {
        u = u | TextureUsage::RenderTarget;
    }
    if (copySrc) {
        u = u | TextureUsage::CopySrc;
    }
    return u;
}

Result<TextureHandle> cubeTexture(IDevice& dev, uint32_t size, uint32_t mips, bool renderTarget, bool copySrc,
                                  const char* name, std::span<const SubresourceData> init = {}, bool generateMips = false) {
    TextureDesc td;
    td.width = td.height = size;
    td.mipLevels = mips;
    td.arrayLayers = 6;
    td.cube = true;
    td.format = iblFormat(dev.caps());
    td.usage = usage(renderTarget, copySrc);
    if (generateMips) {
        td.usage = td.usage | TextureUsage::GenerateMips;
    }
    td.debugName = name;
    return dev.createTexture(td, init);
}

} // namespace

Format iblFormat(const DeviceCaps& caps) {
    const FormatCaps f = caps.format(Format::RGBA32_FLOAT);
    return f.filter && f.render ? Format::RGBA32_FLOAT : Format::RGBA16_FLOAT;
}

std::vector<Band> filterBands(uint32_t edge, uint32_t samples) {
    const uint64_t perRow = uint64_t(edge) * std::max(1u, samples);
    const auto rows = static_cast<uint32_t>(std::clamp<uint64_t>(kBandSamples / perRow, 1, edge));
    std::vector<Band> bands;
    for (uint32_t y = 0; y < edge; y += rows) {
        bands.push_back({y, std::min(rows, edge - y)});
    }
    return bands;
}

void destroy(IDevice& dev, GpuIbl& ibl) {
    for (TextureHandle t : {ibl.specular, ibl.irradiance, ibl.lut, ibl.charlie, ibl.charlieLut}) {
        if (t) {
            dev.destroy(t);
        }
    }
    ibl = {};
}

Result<GpuIbl> upload(IDevice& dev, const Cube& specular, const Cube& irradiance, const std::vector<float>& lut,
                      uint32_t lutResolution, uint32_t mipCount, bool copySrc, const SheenData* sheen) {
    GpuIbl out;
    out.mipCount = mipCount;
    const Format format = iblFormat(dev.caps());
    const auto cube = [&](const Cube& c, const char* name) -> Result<TextureHandle> {
        const auto mips = static_cast<uint32_t>(c.levels.size());
        std::vector<std::unique_ptr<Texels>> texels;
        for (const std::vector<float>& level : c.levels) {
            texels.push_back(std::make_unique<Texels>(format, level));
        }
        std::vector<SubresourceData> init;
        for (uint32_t face = 0; face < 6; ++face) {
            for (uint32_t m = 0; m < mips; ++m) {
                const uint32_t s = std::max(1u, c.size >> m);
                const size_t faceBytes = size_t(s) * s * formatBytes(format);
                init.push_back({texels[m]->bytes.subspan(face * faceBytes, faceBytes), 0});
            }
        }
        return cubeTexture(dev, c.size, mips, false, copySrc, name, init);
    };
    auto spec = cube(specular, "IBL specular (GGX)");
    if (!spec) {
        return std::unexpected(spec.error());
    }
    out.specular = *spec;
    auto irr = cube(irradiance, "IBL irradiance (Lambertian)");
    if (!irr) {
        destroy(dev, out);
        return std::unexpected(irr.error());
    }
    out.irradiance = *irr;
    TextureDesc ld;
    ld.width = ld.height = lutResolution;
    ld.format = format;
    ld.usage = usage(false, copySrc);
    ld.debugName = "IBL GGX LUT";
    const Texels lutTexels(format, lut);
    const SubresourceData lutInit{lutTexels.bytes, 0};
    auto l = dev.createTexture(ld, {&lutInit, 1});
    if (!l) {
        destroy(dev, out);
        return std::unexpected(l.error());
    }
    out.lut = *l;
    if (sheen && !sheen->charlie.levels.empty()) {
        // Plan F6 Task 5: the CPU Charlie cube and LUT.
        auto ch = cube(sheen->charlie, "IBL sheen (Charlie)");
        if (!ch) {
            destroy(dev, out);
            return std::unexpected(ch.error());
        }
        out.charlie = *ch;
        ld.debugName = "IBL Charlie LUT";
        const Texels charlieTexels(format, sheen->charlieLut);
        const SubresourceData cInit{charlieTexels.bytes, 0};
        auto cl = dev.createTexture(ld, {&cInit, 1});
        if (!cl) {
            destroy(dev, out);
            return std::unexpected(cl.error());
        }
        out.charlieLut = *cl;
    }
    return out;
}

Result<GpuIbl> buildGpu(IDevice& dev, const std::filesystem::path& shaderDir, const Panorama& pano, const Params& p,
                        bool copySrc, bool sheen, LutTexels* texels) {
    const Format format = iblFormat(dev.caps());
    const uint32_t size = p.textureSize;
    const uint32_t sourceMips = static_cast<uint32_t>(std::floor(std::log2(double(size)))) + 1u;
    const uint32_t mipmapLevels = p.mipmapLevels();
    GpuIbl out;
    out.mipCount = mipmapLevels;
    std::vector<Handle> temp; // destroyed at the end (deferred until the GPU is done)
    Pass passes[6]; // + plan F6 Task 5: prefilter_ggx / brdf_lut PSCharlie (built only with `sheen`)
    const auto cleanup = [&] {
        for (Pass& ps : passes) {
            destroyPass(dev, ps);
        }
        for (auto it = temp.rbegin(); it != temp.rend(); ++it) {
            dev.destroy(*it);
        }
        temp.clear();
    };
    const auto fail = [&](const Error& e) -> Result<GpuIbl> {
        cleanup();
        destroy(dev, out);
        return std::unexpected(e);
    };
    const char* names[4] = {"equirect_to_cube", "prefilter_lambert", "prefilter_ggx", "brdf_lut"};
    for (int i = 0; i < 4; ++i) {
        reportProgress(LoadProgress::Stage::Environment, 0, 100);
        auto ps = makePass(dev, shaderDir, names[i], format);
        if (!ps) {
            return fail(ps.error());
        }
        passes[i] = std::move(*ps);
    }
    for (int i = 0; i < 2 && sheen; ++i) {
        auto ps = makePass(dev, shaderDir, names[2 + i], format, "PSCharlie");
        if (!ps) {
            return fail(ps.error());
        }
        passes[4 + i] = std::move(*ps);
    }

    // Panorama: RGB32F padded to RGBA32F (loadTextureHDR's FLOAT branch keeps RGB32F; alpha is never read).
    std::vector<float> rgba(size_t(pano.width) * pano.height * 4);
    for (size_t i = 0, n = size_t(pano.width) * pano.height; i < n; ++i) {
        rgba[i * 4 + 0] = pano.rgb[i * 3 + 0];
        rgba[i * 4 + 1] = pano.rgb[i * 3 + 1];
        rgba[i * 4 + 2] = pano.rgb[i * 3 + 2];
        rgba[i * 4 + 3] = 1.0f;
    }
    TextureDesc pd;
    pd.width = pano.width;
    pd.height = pano.height;
    pd.format = format;
    pd.usage = TextureUsage::Sampled;
    pd.debugName = "IBL panorama";
    const Texels panoTexels(format, rgba);
    const SubresourceData panoInit{panoTexels.bytes, 0};
    auto panoTex = dev.createTexture(pd, {&panoInit, 1});
    if (!panoTex) {
        return fail(panoTex.error());
    }
    temp.push_back(*panoTex);
    SamplerDesc panoSd; // LINEAR, MIRRORED_REPEAT, no mips (loadTextureHDR)
    panoSd.mipFilter = Filter::Nearest;
    panoSd.addressU = panoSd.addressV = panoSd.addressW = AddressMode::MirroredRepeat;
    auto panoSmp = dev.createSampler(panoSd);
    if (!panoSmp) {
        return fail(panoSmp.error());
    }
    temp.push_back(*panoSmp);
    SamplerDesc cubeSd; // createCubemapTexture(true): LINEAR_MIPMAP_LINEAR, LINEAR, CLAMP_TO_EDGE
    cubeSd.addressU = cubeSd.addressV = cubeSd.addressW = AddressMode::ClampToEdge;
    auto cubeSmp = dev.createSampler(cubeSd);
    if (!cubeSmp) {
        return fail(cubeSmp.error());
    }
    temp.push_back(*cubeSmp);

    // The mip chain of the source cube. The pass below computes a texel of mip m from the 2^m x 2^m panorama samples it
    // covers. From size 512 on the last mip is one pixel with 262144 samples, and Metal ended that pass with "Caused GPU
    // Hang Error" (Actions run 52642717770: mip 9 failed alone in its command buffer, mips 0 to 8 passed). So Metal makes
    // the chain level by level, as iblSampler does. The other backends keep the pass, which their golden hashes contain.
    const bool generatedMips = dev.caps().backend == Backend::Metal;
    auto source = cubeTexture(dev, size, sourceMips, true, copySrc, "IBL source cube", {}, generatedMips);
    if (!source) {
        return fail(source.error());
    }
    temp.push_back(*source);
    auto irr = cubeTexture(dev, size, 1, true, copySrc, "IBL irradiance (Lambertian)");
    if (!irr) {
        return fail(irr.error());
    }
    out.irradiance = *irr;
    auto spec = cubeTexture(dev, size, p.ggxLevels(), true, copySrc, "IBL specular (GGX)");
    if (!spec) {
        return fail(spec.error());
    }
    out.specular = *spec;
    TextureDesc ld;
    ld.width = ld.height = p.lutResolution;
    ld.format = format;
    ld.usage = usage(true, copySrc || texels);
    ld.debugName = "IBL GGX LUT";
    auto lut = dev.createTexture(ld);
    if (!lut) {
        return fail(lut.error());
    }
    out.lut = *lut;
    if (sheen) {
        // Plan F6 Task 5: iblSampler.sheenTextureID (createCubemapTexture(true): the GGX cube's size and levels) and
        // charlieLutTextureID (createLutTexture: lutResolution^2).
        auto ch = cubeTexture(dev, size, p.ggxLevels(), true, copySrc, "IBL sheen (Charlie)");
        if (!ch) {
            return fail(ch.error());
        }
        out.charlie = *ch;
        ld.debugName = "IBL Charlie LUT";
        auto cl = dev.createTexture(ld);
        if (!cl) {
            return fail(cl.error());
        }
        out.charlieLut = *cl;
    }

    ICommandList* cmd = &dev.beginFrame();
    struct Input {
        TextureHandle texture;
        SamplerHandle sampler;
        const char *textureName = "", *samplerName = "";
    };
    const auto group = [&](const Pass& pass, const FilterCB& cb, const Input& in) -> Result<BindGroupHandle> {
        const BufferBinding b = dev.allocTransient(sizeof(cb), 256);
        if (!b.buffer) {
            return std::unexpected(Error{2, "IBL: allocTransient failed"});
        }
        std::memcpy(b.cpu, &cb, sizeof(cb));
        BindGroupDesc d;
        d.pipeline = pass.pipeline;
        d.space = 0;
        for (const BindGroupLayout& l : pass.layouts) {
            if (l.space != 0) {
                continue;
            }
            for (const BindGroupLayoutEntry& e : l.entries) {
                if (e.name == "Filter") {
                    d.entries.push_back({e.name, b});
                } else if (e.name == in.textureName) {
                    d.entries.push_back({e.name, in.texture});
                } else if (e.name == in.samplerName) {
                    d.entries.push_back({e.name, in.sampler});
                } else {
                    return std::unexpected(Error{2, std::format("IBL: unexpected resource '{}'", e.name)});
                }
            }
        }
        auto g = dev.createBindGroup(d);
        if (g) {
            temp.push_back(*g);
        }
        return g;
    };
    Result<void> rec; // the first error: nothing is drawn after it
    const bool inBands = dev.caps().backend == Backend::GLES; // the other backends keep their one draw per target
    uint64_t frameSamples = 0;
    // The samples of the whole filter, for the progress.
    const auto squared = [](uint32_t edge) { return uint64_t(edge) * edge; };
    uint64_t samplesDone = 0;
    uint64_t samplesTotal = squared(size) * 6 * (sourceMips + p.lambertianSampleCount) + // a mip of the source: 1 << 2 * mip each
                            squared(p.lutResolution) * p.lutSampleCount * (sheen ? 2 : 1);
    for (uint32_t level = 0; level <= mipmapLevels; ++level) {
        samplesTotal += squared(std::max(1u, size >> level)) * 6 * (p.ggxSampleCount + (sheen ? p.sheenSampleCount : 0));
    }
    // One face of one mip (or a table): `samples` samples per texel. The edge of the target is cb.floats[3].
    const auto draw = [&](const Pass& pass, const FilterCB& cb, const Input& in, TextureHandle target, uint32_t mip,
                          uint32_t layer, uint32_t samples) {
        const auto edge = static_cast<uint32_t>(cb.floats[3]);
        for (const Band& band : inBands ? filterBands(edge, samples) : std::vector<Band>{{0, edge}}) {
            if (rec && inBands && frameSamples >= kFrameSamples) {
                rec = dev.submitAndWait();
                reportProgress(LoadProgress::Stage::Environment, size_t(samplesDone * 100 / samplesTotal), 100);
                cmd = &dev.beginFrame();
                frameSamples = 0;
            }
            if (!rec) {
                return;
            }
            auto g = group(pass, cb, in); // a new one per draw: its uniforms belong to the frame
            if (!g) {
                rec = std::unexpected(g.error());
                return;
            }
            RenderPassDesc rp;
            ColorAttachment ca;
            ca.texture = target;
            ca.mipLevel = mip;
            ca.arrayLayer = layer;
            ca.load = band.y == 0 ? LoadOp::DontCare : LoadOp::Load;
            rp.colors.push_back(ca);
            cmd->beginRenderPass(rp);
            cmd->setViewport({0.0f, 0.0f, float(edge), float(edge), 0.0f, 1.0f});
            cmd->setScissor({0, int32_t(band.y), edge, band.height});
            cmd->setPipeline(pass.pipeline);
            cmd->setBindGroup(0, *g);
            cmd->draw(3, 1, 0, 0);
            cmd->endRenderPass();
            const uint64_t drawn = uint64_t(edge) * band.height * samples;
            frameSamples += drawn;
            samplesDone += drawn;
        }
    };
    const Input pano2d{*panoTex, *panoSmp, "u_panorama", "u_panoramaSampler"};
    const Input cubeIn{*source, *cubeSmp, "uCubeMap", "uCubeMapSampler"};
    const TextureBarrier toRt[4] = {{*source, ResourceState::Undefined, ResourceState::RenderTarget},
                                    {out.irradiance, ResourceState::Undefined, ResourceState::RenderTarget},
                                    {out.specular, ResourceState::Undefined, ResourceState::RenderTarget},
                                    {out.lut, ResourceState::Undefined, ResourceState::RenderTarget}};
    cmd->barrier(toRt);
    if (sheen) {
        const TextureBarrier sheenRt[2] = {{out.charlie, ResourceState::Undefined, ResourceState::RenderTarget},
                                           {out.charlieLut, ResourceState::Undefined, ResourceState::RenderTarget}};
        cmd->barrier(sheenRt);
    }
    // 1. panoramaToCubeMap + generateMipmap.
    for (uint32_t mip = 0; mip < (generatedMips ? 1 : sourceMips); ++mip) {
        for (int32_t face = 0; face < 6; ++face) {
            const FilterCB cb{{face, int32_t(1u << mip), int32_t(size), 0}, {0, 0, 1, float(std::max(1u, size >> mip))}};
            draw(passes[0], cb, pano2d, *source, mip, uint32_t(face), 1u << (2 * mip));
        }
    }
    if (generatedMips) {
        cmd->generateMips(*source); // leaves every mip in ShaderRead
    } else {
        const TextureBarrier srcRead{*source, ResourceState::RenderTarget, ResourceState::ShaderRead};
        cmd->barrier({&srcRead, 1});
    }
    // 2. cubeMapToLambertian.
    for (int32_t face = 0; face < 6; ++face) {
        const FilterCB cb{{face, int32_t(p.lambertianSampleCount), int32_t(size), 0},
                          {0.0f, p.lodBias, 1.0f, float(size)}};
        draw(passes[1], cb, cubeIn, out.irradiance, 0, uint32_t(face), p.lambertianSampleCount);
    }
    // 3. cubeMapToGGX.
    for (uint32_t level = 0; level <= mipmapLevels; ++level) {
        const float roughness = float(level) / float(mipmapLevels - 1);
        const uint32_t edge = std::max(1u, size >> level);
        for (int32_t face = 0; face < 6; ++face) {
            const FilterCB cb{{face, int32_t(p.ggxSampleCount), int32_t(size), 1}, {roughness, p.lodBias, 1.0f, float(edge)}};
            draw(passes[2], cb, cubeIn, out.specular, level, uint32_t(face), p.ggxSampleCount);
        }
    }
    // 4. sampleGGXLut.
    const FilterCB ggxLut{{0, int32_t(p.lutSampleCount), 0, 1}, {0.0f, 0.0f, 1.0f, float(p.lutResolution)}};
    draw(passes[3], ggxLut, {}, out.lut, 0, 0, p.lutSampleCount);
    if (sheen) {
        // 5. cubeMapToSheen (plan F6 Task 5): the GGX loop with u_distribution = 2 and sheenSamplCount samples.
        for (uint32_t level = 0; level <= mipmapLevels; ++level) {
            const float roughness = float(level) / float(mipmapLevels - 1);
            const uint32_t edge = std::max(1u, size >> level);
            for (int32_t face = 0; face < 6; ++face) {
                const FilterCB cb{{face, int32_t(p.sheenSampleCount), int32_t(size), 2},
                                  {roughness, p.lodBias, 1.0f, float(edge)}};
                draw(passes[4], cb, cubeIn, out.charlie, level, uint32_t(face), p.sheenSampleCount);
            }
        }
        // 6. sampleCharlieLut: sampleLut(2, ...).
        const FilterCB charlieLut{{0, int32_t(p.lutSampleCount), 0, 2}, {0.0f, 0.0f, 1.0f, float(p.lutResolution)}};
        draw(passes[5], charlieLut, {}, out.charlieLut, 0, 0, p.lutSampleCount);
        const TextureBarrier sheenRead[2] = {{out.charlie, ResourceState::RenderTarget, ResourceState::ShaderRead},
                                             {out.charlieLut, ResourceState::RenderTarget, ResourceState::ShaderRead}};
        cmd->barrier(sheenRead);
    }
    const TextureBarrier toRead[3] = {{out.irradiance, ResourceState::RenderTarget, ResourceState::ShaderRead},
                                      {out.specular, ResourceState::RenderTarget, ResourceState::ShaderRead},
                                      {out.lut, ResourceState::RenderTarget, ResourceState::ShaderRead}};
    cmd->barrier(toRead);
    Result<void> sub = dev.submitAndWait();
    reportProgress(LoadProgress::Stage::Environment, 100, 100);
    cleanup();
    if (!rec) {
        destroy(dev, out);
        return std::unexpected(rec.error());
    }
    if (!sub) {
        destroy(dev, out);
        return std::unexpected(sub.error());
    }
    const std::pair<TextureHandle, std::vector<float>*> tables[2] = {{out.lut, texels ? &texels->ggx : nullptr},
                                                                     {out.charlieLut, texels ? &texels->charlie : nullptr}};
    for (const auto& [texture, to] : tables) {
        if (!to || !texture) {
            continue;
        }
        auto bytes = dev.readbackSubresource(texture, 0, 0);
        if (!bytes) {
            destroy(dev, out);
            return std::unexpected(bytes.error());
        }
        to->resize(size_t(p.lutResolution) * p.lutResolution * 4);
        if (format == Format::RGBA32_FLOAT) {
            std::memcpy(to->data(), bytes->data(), bytes->size());
        } else {
            for (size_t i = 0; i < to->size(); ++i) {
                uint16_t h = 0;
                std::memcpy(&h, bytes->data() + i * sizeof(h), sizeof(h));
                (*to)[i] = halfToFloat(h);
            }
        }
    }
    return out;
}

Result<TextureHandle> uploadIblLut(IDevice& dev, const LutTexels& luts, uint32_t size, const SheenELut& sheenE, bool copySrc) {
    const IblLut lut = packLuts(luts, size, sheenE);
    TextureDesc td;
    td.width = td.height = lut.size;
    td.format = iblFormat(dev.caps());
    td.usage = usage(false, copySrc);
    td.debugName = "IBL lookup tables (GGX, Charlie, sheen E)";
    const Texels texels(td.format, lut.rgba);
    const SubresourceData init{texels.bytes, 0};
    return dev.createTexture(td, {&init, 1});
}

} // namespace eng::renderer::ibl
