// Passes of a glTF scene (plan F3 Task 4). See Passes.h.
#include "Passes.h"

#include "Jitter.h"

#include "AssetIbl.h"
#include "CpuDeform.h"
#include "DeviceLimits.h"
#include "StageTimer.h"
#include "builtin/Ibl.h"
#include "core/Log.h"
#include "core/Progress.h"
#include "rhi/ShaderLibrary.h"
#include "scene/Animation.h"

#include <algorithm>
#include <set>
#include <tuple>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <format>

namespace eng::renderer {

namespace {

using namespace rhi;

constexpr uint32_t kEnvSize = 32, kEnvMips = 6, kIrradianceSize = 32, kLutSize = 128, kLutSamples = 512;

void copyMat(float* dst, const scene::Mat4& m) {
    std::memcpy(dst, m.m.data(), 64);
}

// The sRGB encode of a linear value (the inverse of the facade's clear-colour linearisation, Renderer.cpp).
float linearToSrgb(float c) {
    return c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}

// The built-in IBL is a pure function of the constants above: its CPU data (prefiltered specular, irradiance, BRDF
// LUT) is built once per process and shared by every ModelRenderer (each Renderer / scene used to rebuild it: ~10 s
// per Debug renderer test case). GPU textures stay per device.
struct BuiltinIbl {
    scenes::ibl::Cube specular;
    scenes::ibl::Cube irradiance;
};
const BuiltinIbl& builtinIbl() {
    static const BuiltinIbl data = [] {
        namespace ibl = scenes::ibl;
        const ibl::Cube env = ibl::environmentCube(kEnvSize);
        return BuiltinIbl{ibl::prefilterGgx(env, kEnvMips), ibl::irradiance(env, kIrradianceSize)};
    }();
    return data;
}
// The LUTs do not depend on the environment: the asset's light uses them too.
const std::vector<float>& builtinLut() {
    static const std::vector<float> lut = scenes::ibl::brdfLut(kLutSize, kLutSamples);
    return lut;
}
const std::vector<float>& builtinCharlieLut() {
    static const std::vector<float> lut = [] {
        ibl::Params p;
        p.lutResolution = kLutSize;
        p.lutSampleCount = kLutSamples;
        return ibl::sampleCharlieLut(p);
    }();
    return lut;
}

// Plan F6 Task 5: the builtin environment's sheen IBL from the CPU twin (IblCpu.cpp): the Charlie filter over the
// environment cube's box mip chain, kEnvMips levels (roughness = level / (kEnvMips - 1), the builtin u_MipCount). Built once
// per process, on the first scene with a LAYER key.
const ibl::Cube& builtinSheen() {
    static const ibl::Cube data = [] {
        const scenes::ibl::Cube env = scenes::ibl::environmentCube(kEnvSize);
        const ibl::Cube source = ibl::withBoxMips(kEnvSize, env.levels[0]);
        ibl::Params p;
        p.textureSize = kEnvSize;
        return ibl::cubeMapToSheenLevels(source, p, kEnvMips);
    }();
    return data;
}

std::vector<uint16_t> toHalf(std::span<const float> v) {
    std::vector<uint16_t> out(v.size());
    for (size_t i = 0; i < v.size(); ++i) {
        out[i] = scenes::ibl::floatToHalf(v[i]);
    }
    return out;
}

} // namespace

const BindGroupLayout* ModelRenderer::Pipeline::layout(uint32_t space) const {
    for (const BindGroupLayout& l : layouts) {
        if (l.space == space) {
            return &l;
        }
    }
    return nullptr;
}

struct ModelRenderer::AtlasPass { // a shadow pass: the frame's ShadowPlan into one atlas
    struct Caster {
        const Pipeline* pipeline;
        BindGroupHandle material, draw;
        const DrawItem* item;
    };
    std::vector<Caster> casters;                    // the ones that can share a draw stand together
    std::vector<std::vector<uint32_t>> tileCasters; // per tile, indices of `casters`, ascending
    std::vector<std::vector<Caster>> tileDraws;     // per drawn tile: a caster, or the first of several
    std::deque<DrawItem> instanced;                 // the items of the latter
    std::vector<std::vector<IndexRange>> tileRanges; // per drawn tile: of merged_ (plan F8 Task 8)
    std::vector<BindGroupHandle> tileRangeGroups;    // their space-0 group
    std::vector<TileKey> tileKeys;
    std::vector<bool> tileDirty;
    std::vector<std::map<const Pipeline*, BindGroupHandle>> tileGroups; // per drawn tile: the space-0 group with its Frame cbuffer
    const Pipeline* tileClear = nullptr; // null: the whole atlas is cleared and every tile drawn
};

// `frame` with its jitter in the projection. Without jitter the matrix keeps its bits.
static FrameParams jittered(FrameParams frame, FgSize size) {
    if (frame.jitterPixels != std::array<float, 2>{}) {
        applyJitter(frame.proj.m, frame.jitterPixels, size);
    }
    return frame;
}

// The callbacks of a frame's passes hold it. The items point into its own lists, so it is filled in place and not moved.
struct ModelRenderer::Frame {
    Frame(IDevice& d, const FrameParams& p, FgSize size) : dev(d), params(jittered(p, size)), unjitteredProj(p.proj) {}
    ~Frame() { // deferred until the GPU is done with this frame
        for (BindGroupHandle g : groups) {
            dev.destroy(g);
        }
    }
    Frame(const Frame&) = delete;
    Frame& operator=(const Frame&) = delete;

    IDevice& dev;
    const FrameParams params;          // proj with the jitter
    const scene::Mat4 unjitteredProj;
    scene::Mat4 envRotation;
    float iblIntensity = 1.0f; // with the intensity of the asset's light
    std::vector<BindGroupHandle> groups; // made for this frame only
    DrawLists lists;
    std::vector<DrawItem> mainOpaque, mainBlend, transmissiveItems;
    std::vector<InstanceBatch> opaqueBatches; // of mainOpaque (plan F8 Task 7)
    std::vector<DrawItem> opaqueDraws;        // one per batch: what the passes draw
    std::vector<PreparedDraw> opaque, blend, transmissive, copyOpaque, copyBlend;
    std::vector<PreparedDraw> depthOnly; // plan F8 Task 10
    ShadowPlan plan;
    AtlasPass shadow, opaqueShadow; // into atlas_ and opaqueAtlas_
};

ModelRenderer::~ModelRenderer() {
    releaseIbl();
    background_.release(dev_);
    hdrBackground_.release(dev_);
    transmissionBackground_.release(dev_); // plan F6 Task 7 (a no-op when never made)
    transmission_.release(dev_);
    for (const DrawGroups* m : {&drawGroups_, &shadowDrawGroups_}) {
        for (const auto& [k, g] : *m) {
            dev_.destroy(g);
        }
    }
    for (const MaterialGroups* m : {&materialGroups_, &shadowMaterialGroups_}) {
        for (const auto& [k, g] : *m) {
            dev_.destroy(g);
        }
    }
    for (const ShadowAtlas* a : {&atlas_, &opaqueAtlas_}) {
        if (a->texture) {
            dev_.destroy(a->texture);
        }
    }
    for (InstanceBuffers* b : {&mainInstances_, &shadowInstances_, &opaqueShadowInstances_}) {
        b->release(dev_);
    }
    for (GrowingBuffer* b : {&clusterLights_, &clusterCells_, &clusterIndices_}) {
        b->release(dev_);
    }
    merged_.release(dev_);
    for (auto it = owned_.rbegin(); it != owned_.rend(); ++it) {
        dev_.destroy(*it);
    }
    gpu_.reset();
}

Result<std::unique_ptr<ModelRenderer>> ModelRenderer::create(IDevice& device, const std::filesystem::path& shaderDir,
                                                             Format colorFormat, const asset::ModelData& model,
                                                             scene::SceneInstance& scene,
                                                             const EnvironmentDesc& environment,
                                                             std::vector<asset::Diagnostic>& diags, int variant,
                                                             const interactivity::WriteSet* writes) {
    std::unique_ptr<ModelRenderer> r(new ModelRenderer(device, model, scene));
    r->colorFormat_ = colorFormat;
    r->variant_ = variant; // plan F6 Task 8
    r->environment_ = environment;
    if (auto e = r->init(shaderDir, diags, writes); !e) {
        return std::unexpected(e.error());
    }
    return r;
}

Result<void> ModelRenderer::init(const std::filesystem::path& shaderDir, std::vector<asset::Diagnostic>& diags,
                                 const interactivity::WriteSet* writes) {
    shaderDir_ = shaderDir;
    const DeviceCaps& caps = dev_.caps();
    tier_ = "T" + std::to_string(caps.tier);
    tierIndex_ = tier_ == "T0" ? 0 : tier_ == "T1" ? 1 : 2;
    vertexStorage_ = lacksVertexStorage(caps).empty();
    clusterStorage_ = lacksClusterStorage(caps).empty();
    InstantiateStats& ms = createStats_; // plan F8 Task 12
    {
        const StageTimer timer(ms.geometryMs, &ms.textureMs);
        auto gpu = GpuModel::create(dev_, model_, diags, variant_, &ms.textureMs);
        if (!gpu) {
            return std::unexpected(gpu.error());
        }
        gpu_ = std::move(*gpu);
    }
    // Plan F6b Task 3: GpuModel leaves splat primitives without a point cloud when r.Splat.Enable = 1.
    if (splatCVars().enable->getBool() && splatTotals(model_, scene_).primitives > 0) {
        const StageTimer timer(ms.geometryMs);
        auto splats = SplatRenderer::create(dev_, shaderDir_, colorFormat_, model_, scene_);
        if (!splats) {
            return std::unexpected(splats.error());
        }
        splats_ = std::move(*splats);
    }
    // Plan F4 Task 4: the deformation path of every draw (T0 uniform / vertex-attribute limits, the CPU fallback beyond
    // them, r.Deform.ForceCpu) and the scene's skinning / morph feature status.
    planDeformation();
    // Plan F4 Task 5: every channel's target, resolved once (the per-frame pose reuses it: no pointer parsing per
    // frame); then the KHR_animation_pointer report (warnings for the ones nothing animates, Off features).
    targets_ = scene::channelTargets(model_);
    reportPointers(diags);
    {
        const StageTimer timer(ms.pipelineMs);
        if (auto r = background_.init(dev_, shaderDir_, colorFormat_, Format::D32_FLOAT); !r) {
            return r;
        }
    }
    // Punctual lights (plan F3 Task 7): the scene's lights, the tier's loop limit, world bounding spheres of the draws
    // (per-object light selection, shadow-tile culling) and the scene box (shadow ranges).
    // The pose instantiate drew (the default set at t = 0): materials and lights take their animated values from it.
    // Plan F16 Task 6: with a behaviour graph, the rest pose.
    if (!writes) {
        active_ = scene::defaultAnimationSet(model_);
    }
    pose_ = scene::restPose(model_);
    scene::applyAnimations(model_, targets_, active_, 0.0, true, pose_);
    lights_ = sceneLights(model_, scene_, &pose_.lights);
    tierMaxLights_ = tier_ == "T0" ? kMaxLightsT0 : kMaxLightsT12;
    refreshBounds();
    {
        const uint8_t white[4] = {255, 255, 255, 255};
        const SubresourceData init{std::as_bytes(std::span(white)), 0};
        TextureDesc td;
        td.format = Format::RGBA8_UNORM;
        td.usage = TextureUsage::Sampled;
        td.debugName = "shadow atlas placeholder (no tile)";
        auto t = dev_.createTexture(td, {&init, 1});
        if (!t) {
            return std::unexpected(t.error());
        }
        noShadowTexture_ = keep(*t);
        SamplerDesc sd;
        sd.minFilter = sd.magFilter = sd.mipFilter = Filter::Nearest;
        sd.addressU = sd.addressV = sd.addressW = AddressMode::ClampToEdge;
        auto smp = dev_.createSampler(sd);
        if (!smp) {
            return std::unexpected(smp.error());
        }
        shadowSampler_ = keep(*smp);
    }
    {
        const StageTimer timer(ms.iblMs);
        if (auto r = makeIbl(environment_); !r) {
            return r;
        }
    }
    const StageTimer timer(ms.geometryMs);
    return makeDrawResources(writes);
}

void ModelRenderer::releaseIbl() {
    for (auto it = iblOwned_.rbegin(); it != iblOwned_.rend(); ++it) {
        dev_.destroy(*it);
    }
    iblOwned_.clear();
    frameResources_.clear();
    specularMips_ = 0;
    shIrradiance_.reset();
}

Result<void> ModelRenderer::setEnvironment(const EnvironmentDesc& environment) {
    if (environment == environment_ && specularMips_ != 0) {
        return {};
    }
    (void)dev_.submitAndWait(); // the material / frame groups of earlier frames may still reference the textures
    releaseIbl();
    environment_ = environment;
    return makeIbl(environment_);
}

bool ModelRenderer::hasKey(uint8_t groups) const {
    for (const auto& [key, res] : drawRes_) {
        if ((res.key.groups & groups) != 0) {
            return true;
        }
    }
    return false;
}

Result<void> ModelRenderer::makeIbl(const EnvironmentDesc& environment) {
    TextureHandle specTex, irrTex, lutTex, charlieTex, charlieLutTex;
    const bool sheen = hasKey(FG_CLEARCOAT_SHEEN_SPEC); // plan F6 Task 5
    // Plan F10 Task 14: the packed keys read the lookup tables from one texture.
    const bool packed = hasPackedSlots(dev_.caps());
    ibl::LutTexels lutTexels; // with a LAYER key on a packed target: the texels of the GGX and the Charlie table
    uint32_t lutSize = kLutSize;
    const asset::ImageBasedLight* light =
        environment.assetLight >= 0 ? &model_.imageBasedLights.at(static_cast<size_t>(environment.assetLight)) : nullptr;
    if (light || environment.source == "builtin") {
        const auto halfCube = [&](uint32_t size, const std::vector<std::vector<uint16_t>>& levels, const char* name) {
            const auto mips = static_cast<uint32_t>(levels.size());
            std::vector<SubresourceData> init;
            for (uint32_t face = 0; face < 6; ++face) {
                for (uint32_t m = 0; m < mips; ++m) {
                    const uint32_t sz = std::max(1u, size >> m);
                    const size_t faceElems = size_t(sz) * sz * 4u;
                    init.push_back({std::as_bytes(std::span(levels[m]).subspan(face * faceElems, faceElems)), 0});
                }
            }
            TextureDesc td;
            td.width = td.height = size;
            td.mipLevels = mips;
            td.arrayLayers = 6;
            td.cube = true;
            td.format = Format::RGBA16_FLOAT;
            td.usage = TextureUsage::Sampled;
            td.debugName = name;
            return dev_.createTexture(td, init);
        };
        const auto cube = [&](const auto& c, const char* name) {
            std::vector<std::vector<uint16_t>> halves;
            for (const auto& level : c.levels) {
                halves.push_back(toHalf(level));
            }
            return halfCube(c.size, halves, name);
        };
        Result<TextureHandle> spec = std::unexpected(Error{2, "IBL: not built"});
        if (light) {
            std::vector<std::vector<uint16_t>> halves;
            for (uint32_t m = 0; m < assetMips(*light); ++m) {
                halves.push_back(toHalf(assetRadiance(model_, *light, m)));
            }
            specularMips_ = assetMips(*light);
            shIrradiance_ = assetIrradiance(*light);
            spec = halfCube(light->specularSize, halves, "IBL specular (asset)");
        } else {
            specularMips_ = kEnvMips;
            spec = cube(builtinIbl().specular, "IBL specular (builtin)");
        }
        if (!spec) {
            return std::unexpected(spec.error());
        }
        specTex = *spec;
        iblOwned_.push_back(specTex);
        if (light) {
            irrTex = specTex; // bound, not read: the diffuse light comes from the coefficients
        } else {
            auto irr = cube(builtinIbl().irradiance, "IBL irradiance (builtin)");
            if (!irr) {
                return std::unexpected(irr.error());
            }
            irrTex = *irr;
            iblOwned_.push_back(irrTex);
        }
        const std::vector<uint16_t> lutHalf = toHalf(builtinLut());
        const SubresourceData lutInit{std::as_bytes(std::span(lutHalf)), 0};
        TextureDesc ld;
        ld.width = ld.height = kLutSize;
        ld.format = Format::RGBA16_FLOAT;
        ld.usage = TextureUsage::Sampled;
        ld.debugName = "IBL BRDF LUT (builtin)";
        auto lut = dev_.createTexture(ld, {&lutInit, 1});
        if (!lut) {
            return std::unexpected(lut.error());
        }
        lutTex = *lut;
        iblOwned_.push_back(lutTex);
        if (sheen) {
            auto ch = light ? cube(assetSheen(model_, *light, environment.params.textureSize), "IBL sheen (Charlie, asset)")
                            : cube(builtinSheen(), "IBL sheen (Charlie, builtin)");
            if (!ch) {
                return std::unexpected(ch.error());
            }
            charlieTex = *ch;
            iblOwned_.push_back(charlieTex);
            if (packed) {
                lutTexels = {builtinLut(), builtinCharlieLut()};
            } else {
                const std::vector<uint16_t> clHalf = toHalf(builtinCharlieLut());
                const SubresourceData clInit{std::as_bytes(std::span(clHalf)), 0};
                ld.debugName = "IBL Charlie LUT (builtin)";
                auto cl = dev_.createTexture(ld, {&clInit, 1});
                if (!cl) {
                    return std::unexpected(cl.error());
                }
                charlieLutTex = *cl;
                iblOwned_.push_back(charlieLutTex);
            }
        }
    } else {
        // An .hdr environment (Ibl.h): the GPU passes, or the CPU twin on a device that cannot run them.
        Result<ibl::GpuIbl> built = std::unexpected(Error{2, "IBL: not built"});
        ibl::LutTexels* texels = packed && sheen ? &lutTexels : nullptr;
        lutSize = environment.params.lutResolution;
        if (const std::string lacks = lacksIblPasses(dev_.caps()); !lacks.empty()) {
            ENG_LOG_INFO("IBL: the environment is filtered on the CPU: {}", lacks);
            built = ibl::buildCpu(dev_, environment.source, environment.params, false, sheen, texels);
        } else {
            auto pano = ibl::loadHdr(environment.source);
            if (!pano) {
                return std::unexpected(pano.error());
            }
            built = ibl::buildGpu(dev_, shaderDir_, *pano, environment.params, false, sheen, texels);
        }
        if (!built) {
            return std::unexpected(built.error());
        }
        specTex = built->specular;
        irrTex = built->irradiance;
        lutTex = built->lut;
        iblOwned_.push_back(specTex);
        iblOwned_.push_back(irrTex);
        iblOwned_.push_back(lutTex);
        specularMips_ = built->mipCount;
        charlieTex = built->charlie;
        charlieLutTex = built->charlieLut;
        if (packed && charlieLutTex) { // its texels are in lutTexels
            dev_.destroy(charlieLutTex);
            charlieLutTex = {};
        }
        if (charlieTex) {
            iblOwned_.push_back(charlieTex);
        }
        if (charlieLutTex) {
            iblOwned_.push_back(charlieLutTex);
        }
    }
    // Sample-Renderer samplers (_loadEnvironmentFromPanorama): specular LINEAR_MIPMAP_LINEAR, diffuse and LUT LINEAR,
    // all CLAMP_TO_EDGE.
    SamplerDesc envSd;
    envSd.addressU = envSd.addressV = envSd.addressW = AddressMode::ClampToEdge;
    auto envSmp = dev_.createSampler(envSd);
    if (!envSmp) {
        return std::unexpected(envSmp.error());
    }
    iblOwned_.push_back(*envSmp);
    SamplerDesc lutSd = envSd;
    lutSd.mipFilter = Filter::Nearest;
    auto lutSmp = dev_.createSampler(lutSd);
    if (!lutSmp) {
        return std::unexpected(lutSmp.error());
    }
    iblOwned_.push_back(*lutSmp);
    frameResources_ = {{"specularEnvTexture", specTex}, {"irradianceEnvTexture", irrTex}, {"brdfLutTexture", lutTex},
                       {"envSampler", *envSmp},          {"brdfLutSampler", *lutSmp}};
    if (packed) {
        frameResources_["iblLutTexture"] = lutTex; // a TRANS key without LAYER reads .rg only
    }
    // Plan F6 Task 5: the LAYER group's sheen frame bindings (material_ext.hlsli): the Charlie cube and LUT of this
    // environment and Sample-Renderer's lut_sheen_E.png, made only for a scene with a LAYER key (no LAYER pipeline binds
    // them otherwise).
    if (sheen) {
        static const Result<ibl::SheenELut> sheenE = ibl::sheenELut(ibl::embeddedSheenELutPng());
        if (!sheenE) {
            return std::unexpected(sheenE.error());
        }
        // r.IBL.SheenAlbedoLut = 0 (reference mode, RenderSettings.h): the texture Sample-Viewer 1.1.0 samples, an
        // incomplete one = (0, 0, 0, 1) everywhere: a 1 x 1 black texel.
        static const ibl::SheenELut zero{1, 1, {0, 0, 0, 255}};
        const ibl::SheenELut& lutData = renderCVars().iblSheenAlbedoLut->getBool() ? *sheenE : zero;
        frameResources_["charlieEnvTexture"] = charlieTex;
        if (packed) {
            auto one = ibl::uploadIblLut(dev_, lutTexels, lutSize, lutData);
            if (!one) {
                return std::unexpected(one.error());
            }
            iblOwned_.push_back(*one);
            frameResources_["iblLutTexture"] = *one;
            return {};
        }
        TextureDesc sd;
        sd.width = lutData.width;
        sd.height = lutData.height;
        sd.format = Format::RGBA8_UNORM; // linear (gltfTextureInfo linear = true)
        sd.usage = TextureUsage::Sampled;
        sd.debugName = &lutData == &zero ? "IBL sheen E LUT (r.IBL.SheenAlbedoLut = 0: 0)"
                                         : "IBL sheen E LUT (lut_sheen_E.png)";
        const SubresourceData sInit{std::as_bytes(std::span(lutData.rgba8)), 0};
        auto st = dev_.createTexture(sd, {&sInit, 1});
        if (!st) {
            return std::unexpected(st.error());
        }
        iblOwned_.push_back(*st);
        frameResources_["charlieLutTexture"] = charlieLutTex;
        frameResources_["sheenELutTexture"] = *st;
    }
    return {};
}

void ModelRenderer::refreshBounds() {
    drawSpheres_.clear();
    sceneBounds_ = {};
    for (uint32_t d = 0; d < scene_.draws.size(); ++d) {
        const scene::DrawNode& dn = scene_.draws[d];
        if (!dn.visible || !dn.nodeVisible) { // plan F6 Task 3: a hidden draw lights nothing and bounds nothing
            continue;
        }
        const auto& prims = gpu_->meshes()[dn.mesh];
        for (uint32_t p = 0; p < prims.size(); ++p) {
            asset::Bounds b = prims[p].bounds;
            // Plan F4 Task 4: a skinned / morphed primitive's box at the current pose (Deform.h animatedBounds).
            if (auto rit = drawRes_.find({d, p}); rit != drawRes_.end() && rit->second.animatedBounds) {
                const Box ab = animatedBounds(rit->second.bounds, dn.joints, dn.morphWeights);
                b.valid = ab.valid;
                b.min = ab.min;
                b.max = ab.max;
            }
            if (!b.valid) {
                continue;
            }
            scene::Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
            for (int c = 0; c < 8; ++c) {
                const scene::Vec3 corner{(c & 1) ? b.max[0] : b.min[0], (c & 2) ? b.max[1] : b.min[1],
                                         (c & 4) ? b.max[2] : b.min[2]};
                const scene::Vec3 w = scene::transformPoint(dn.world, corner);
                for (int k = 0; k < 3; ++k) {
                    lo[k] = std::min(lo[k], w[k]);
                    hi[k] = std::max(hi[k], w[k]);
                }
            }
            if (!(std::isfinite(lo[0]) && std::isfinite(lo[1]) && std::isfinite(lo[2]) && std::isfinite(hi[0]) &&
                  std::isfinite(hi[1]) && std::isfinite(hi[2]))) {
                continue;
            }
            const scene::Vec3 centre{(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f};
            const scene::Vec3 half = scene::sub(hi, centre);
            drawSpheres_[{d, p}] = {centre, std::sqrt(scene::dot(half, half))};
            for (int k = 0; k < 3; ++k) {
                sceneBounds_.min[k] = sceneBounds_.valid ? std::min(sceneBounds_.min[k], lo[k]) : lo[k];
                sceneBounds_.max[k] = sceneBounds_.valid ? std::max(sceneBounds_.max[k], hi[k]) : hi[k];
            }
            sceneBounds_.valid = true;
        }
    }
}

ObjectCB ModelRenderer::objectData(uint32_t d, const GpuPrimitive& g) const {
    const scene::DrawNode& dn = scene_.draws[d];
    ObjectCB ob{};
    copyMat(ob.world, dn.world);
    copyMat(ob.normalMatrix, dn.normalMatrix);
    ob.morphInfo[0] = std::min<uint32_t>(g.targetCount, static_cast<uint32_t>(dn.morphWeights.size()));
    ob.morphInfo[1] = g.vertexCount;
    ob.morphInfo[2] = g.targetCount > 0 ? g.morphStride : 0u; // T1/T2 delta stride (plan F4 Task 4)
    ob.morphInfo[3] = (g.unlitNoNormal ? kObjectUnlit : 0u) | (g.ignoreNormalMap ? kObjectNoNormalMap : 0u) |
                      (g.flatNormal ? kObjectFlatNormal : 0u);
    for (uint32_t t = 0; t < 8 && t < dn.morphWeights.size(); ++t) {
        ob.morphWeights[t / 4][t % 4] = dn.morphWeights[t];
    }
    return ob;
}

// T0: the cbuffer array of T0_MAX_JOINTS pairs (the first 64 joints; zeros after the skin's); T1/T2: every joint.
std::vector<float> ModelRenderer::jointData(uint32_t d) const {
    const scene::DrawNode& dn = scene_.draws[d];
    std::vector<float> j(dn.joints.size() * 16, 0.0f);
    size_t count = dn.joints.size();
    if (tier_ == "T0") {
        count = std::min<size_t>(count, 2 * kT0MaxJoints);
        j.assign(2 * kT0MaxJoints * 16, 0.0f);
    }
    for (size_t i = 0; i < count; ++i) {
        std::memcpy(&j[i * 16], dn.joints[i].m.data(), 64);
    }
    return j;
}

std::vector<float> ModelRenderer::weightData(uint32_t d, const GpuPrimitive& g) const {
    const scene::DrawNode& dn = scene_.draws[d];
    std::vector<float> w(std::max<size_t>(g.targetCount, 4), 0.0f);
    for (uint32_t t = 0; t < g.targetCount && t < dn.morphWeights.size(); ++t) {
        w[t] = dn.morphWeights[t];
    }
    return w;
}

MaterialCB ModelRenderer::materialData(int i) const {
    MaterialCB cb = gpu_->material(i).constants;
    const scene::MaterialFactors& f = pose_.materials[static_cast<size_t>(i)];
    std::copy(f.baseColorFactor.begin(), f.baseColorFactor.end(), cb.baseColorFactor);
    cb.emissiveFactor[0] = f.emissiveFactor[0];
    cb.emissiveFactor[1] = f.emissiveFactor[1];
    cb.emissiveFactor[2] = f.emissiveFactor[2];
    cb.pbrParams[0] = f.metallicFactor;
    cb.pbrParams[1] = f.roughnessFactor;
    cb.pbrParams[2] = f.normalScale;
    cb.pbrParams[3] = f.occlusionStrength;
    cb.alphaParams[0] = f.alphaCutoff;
    // Plan F6 Task 2: KHR_texture_transform of the base slots from the pose (animatable; the rest value = the file's).
    for (size_t s = 0; s < f.uv.size(); ++s) {
        uvTransformRows(f.uv[s], cb.uvTransform[2 * s], cb.uvTransform[2 * s + 1]);
    }
    // Plan F6 Task 3: emissive strength and ior from the pose (animatable), with the r.Material.* cvars.
    // Plan F6 Task 3 review (Review Focus 1): a posed ior / strength outside the loader's range is clamped there; one
    // warning per material and property.
    const uint32_t clamped =
        materialExtensionParams(model_.materials[static_cast<size_t>(i)], f.emissiveStrength, f.ior, cb);
    if (clamped != 0) {
        if (extClampWarned_.size() < model_.materials.size()) {
            extClampWarned_.resize(model_.materials.size(), 0u);
        }
        uint32_t& warned = extClampWarned_[static_cast<size_t>(i)];
        if ((clamped & ~warned) != 0) {
            ENG_LOG_WARN("glTF passes: {}", materialClampWarning(i, clamped & ~warned, f.emissiveStrength, f.ior));
            warned |= clamped;
        }
    }
    return cb;
}

MaterialExtCB ModelRenderer::materialExtData(int i) const {
    MaterialExtCB x = gpu_->material(i).ext;
    const scene::MaterialFactors& f = pose_.materials[static_cast<size_t>(i)];
    std::array<float, scene::kExtValues> v = f.ext;
    // Review Focus 1 (as the Task 3 review's ior / emissive strength): a posed value is clamped to its range
    // (ExtPointerProperty: the schema range; iridescenceIor / thicknesses: also the finite bound of the Task 6 review,
    // which applies to the static value too) where it enters the cbuffer; NaN takes the schema default. One warning per
    // material and property; ModelRenderer::init calls this once for every material whose values are not animated, so
    // a static value over the bound (clamped at upload, GpuModel) warns as well.
    // One bit per property in `clamped` / extValueClampWarned_ (Task 6 review: no out-of-range shift or write).
    static_assert(scene::kExtPointerPropertyCount <= 32, "materialExtData: more than 32 properties need a wider mask");
    uint32_t clamped = 0;
    const std::span<const scene::ExtPointerProperty> props = scene::extPointerProperties();
    // Per property: the first changed component, before / after.
    std::array<std::pair<float, float>, scene::kExtPointerPropertyCount> change{};
    for (size_t p = 0; p < props.size(); ++p) {
        for (uint32_t k = 0; k < props[p].components; ++k) {
            float& value = v[static_cast<size_t>(props[p].offset) + k];
            const float before = value;
            value = std::isnan(value) ? props[p].defaultValue : std::clamp(value, props[p].minValue, props[p].maxValue);
            if (!std::isfinite(value)) {
                value = props[p].defaultValue; // +-inf of an unbounded property
            }
            // Bitwise: a NaN input differs from its clamp (NaN != x).
            if (!(value == before) && (clamped & (1u << p)) == 0) {
                clamped |= 1u << p;
                change[p] = {before, value};
            }
        }
    }
    if (clamped != 0) {
        if (extValueClampWarned_.size() < model_.materials.size()) {
            extValueClampWarned_.resize(model_.materials.size(), 0u);
        }
        uint32_t& warned = extValueClampWarned_[static_cast<size_t>(i)];
        for (size_t p = 0; p < props.size(); ++p) {
            if ((clamped & ~warned & (1u << p)) != 0) {
                ENG_LOG_WARN("glTF passes: material {}: {}.{}{}{} {} outside [{}, {}], clamped to {} (warned once per "
                             "material and property)",
                             i, props[p].extension, props[p].texture, props[p].texture.empty() ? "" : ".",
                             props[p].property, change[p].first, props[p].minValue, props[p].maxValue,
                             change[p].second);
            }
        }
        warned |= clamped;
    }
    x.clearcoat[0] = v[scene::kExtClearcoatFactor];
    x.clearcoat[1] = v[scene::kExtClearcoatRoughness];
    x.clearcoat[2] = v[scene::kExtClearcoatNormalScale];
    for (int k = 0; k < 3; ++k) {
        x.sheen[k] = v[static_cast<size_t>(scene::kExtSheenColor + k)];
        x.specular[k] = v[static_cast<size_t>(scene::kExtSpecularColor + k)];
    }
    x.sheen[3] = v[scene::kExtSheenRoughness];
    x.specular[3] = v[scene::kExtSpecularFactor];
    // Plan F6 Task 6.
    x.iridescence[0] = v[scene::kExtIridescenceFactor];
    x.iridescence[1] = v[scene::kExtIridescenceIor];
    x.iridescence[2] = v[scene::kExtIridescenceThicknessMin];
    x.iridescence[3] = v[scene::kExtIridescenceThicknessMax];
    x.anisotropy[0] = v[scene::kExtAnisotropyStrength];
    x.anisotropy[1] = v[scene::kExtAnisotropyRotation];
    // Plan F6 Task 7 (attenuationDistance: +inf = none = 0 in the cbuffer, as GpuModel).
    x.transmission[0] = v[scene::kExtTransmissionFactor];
    x.transmission[1] = v[scene::kExtDispersion];
    x.transmission[2] = v[scene::kExtThicknessFactor];
    x.transmission[3] = std::isfinite(v[scene::kExtAttenuationDistance]) ? v[scene::kExtAttenuationDistance] : 0.0f;
    for (int k = 0; k < 3; ++k) {
        x.attenuation[k] = v[static_cast<size_t>(scene::kExtAttenuationColor + k)];
        x.diffuseTransmission[k] = v[static_cast<size_t>(scene::kExtDiffuseTransmissionColor + k)]; // plan F6 Task 8
    }
    x.diffuseTransmission[3] = v[scene::kExtDiffuseTransmissionFactor];
    for (size_t s = 0; s < f.extUv.size(); ++s) {
        uvTransformRows(f.extUv[s], x.uvTransformExt[2 * s], x.uvTransformExt[2 * s + 1]);
    }
    return x;
}

void ModelRenderer::reportPointers(std::vector<asset::Diagnostic>& diags) {
    // Plan F4 Task 5: every KHR_animation_pointer channel of the asset (any animation: the active set can change).
    // Unsupported: one warning per pointer ("cannot animate <pointer>", Sample-Renderer's "Cannot animate", once per
    // property). Off: one info line and one SceneInfo::features entry per extension. Animated targets: one On entry.
    using Kind = scene::PointerTarget::Kind;
    std::vector<std::string> warned, kinds;
    for (size_t ai = 0; ai < model_.animations.size(); ++ai) {
        const asset::Animation& a = model_.animations[ai];
        for (size_t ci = 0; ci < a.channels.size(); ++ci) {
            const asset::AnimationChannel& c = a.channels[ci];
            if (c.path != asset::AnimationChannel::Path::Pointer) {
                continue;
            }
            const scene::PointerTarget& t = targets_[ai][ci];
            if (t.kind == Kind::Unsupported) {
                if (std::find(warned.begin(), warned.end(), c.pointer) == warned.end()) {
                    warned.push_back(c.pointer);
                    diags.push_back({asset::Diagnostic::Warning,
                                     std::format("KHR_animation_pointer: {}; the channel is ignored", t.reason)});
                }
                continue;
            }
            const char* what = t.kind <= Kind::MeshWeights                 ? "node"
                               : t.kind <= Kind::MaterialUvScale           ? "material"
                               : t.kind <= Kind::LightSpotOuter            ? "light"
                                                                           : "camera";
            if (std::find(kinds.begin(), kinds.end(), what) == kinds.end()) {
                kinds.push_back(what);
            }
        }
    }
    // Plan F5 Task 3: the "KHR_animation_pointer" row comes from the capability resolver (Capabilities.h,
    // AssetUsage::pointerKinds; plan F6 Task 9: no "KHR_animation_pointer: <extension>" Off row any more).
}

Result<void> ModelRenderer::makeDrawResources(const interactivity::WriteSet* writes) {
    const bool t0 = tier_ == "T0";
    // Plan F4 Task 3: which draws an animation of the model can change, over every animation (the active set changes
    // at run time). A node is animated when a translation / rotation / scale channel targets it or an ancestor; a mesh
    // when a weights channel targets a node that draws it (node.weights or the shared mesh.weights). Plan F4 Task 5:
    // the targets come from scene::channelTarget, so KHR_animation_pointer channels to node TRS / node or mesh weights
    // count too, and a material a pointer animates gets its own dynamic cbuffer.
    using Kind = scene::PointerTarget::Kind;
    std::vector<char> nodeAnimated(model_.nodes.size(), 0), meshWeightsAnimated(model_.meshes.size(), 0);
    std::vector<char> materialAnimated(model_.materials.size(), 0);
    std::vector<char> materialExtAnimated(model_.materials.size(), 0); // plan F6 Task 5
    for (const std::vector<scene::PointerTarget>& channels : targets_) {
        for (const scene::PointerTarget& t : channels) {
            const auto i = static_cast<size_t>(t.index);
            switch (t.kind) {
            case Kind::NodeTranslation:
            case Kind::NodeRotation:
            case Kind::NodeScale: nodeAnimated[i] = 1; break;
            case Kind::NodeWeights: {
                const int m = model_.nodes[i].mesh;
                if (m >= 0 && static_cast<size_t>(m) < model_.meshes.size()) {
                    meshWeightsAnimated[m] = 1;
                }
                break;
            }
            case Kind::MeshWeights: meshWeightsAnimated[i] = 1; break;
            case Kind::MaterialBaseColorFactor:
            case Kind::MaterialMetallicFactor:
            case Kind::MaterialRoughnessFactor:
            case Kind::MaterialEmissiveFactor:
            case Kind::MaterialAlphaCutoff:
            case Kind::MaterialNormalScale:
            case Kind::MaterialOcclusionStrength:
            case Kind::MaterialUvOffset: // plan F6 Task 2
            case Kind::MaterialUvRotation:
            case Kind::MaterialUvScale:
            case Kind::MaterialEmissiveStrength: // plan F6 Task 3
            case Kind::MaterialIor: materialAnimated[i] = 1; break;
            case Kind::MaterialExtValue: // plan F6 Task 5
            case Kind::MaterialExtUvOffset:
            case Kind::MaterialExtUvRotation:
            case Kind::MaterialExtUvScale: materialExtAnimated[i] = 1; break;
            default: break;
            }
        }
    }
    if (writes) { // plan F16 Task 6: the behaviour graph writes them
        for (size_t i = 0; i < nodeAnimated.size(); ++i) {
            nodeAnimated[i] = nodeAnimated[i] || writes->nodes[i];
        }
        for (size_t i = 0; i < meshWeightsAnimated.size(); ++i) {
            meshWeightsAnimated[i] = meshWeightsAnimated[i] || writes->meshWeights[i];
        }
        for (size_t i = 0; i < materialAnimated.size(); ++i) {
            materialAnimated[i] = materialAnimated[i] || writes->materials[i];
            materialExtAnimated[i] = materialExtAnimated[i] || writes->materials[i];
        }
    }
    // Plan F6 Task 3 review: a static emissive strength above kMaxEmissiveStrength is clamped at upload (GpuModel); this
    // pass warns for it, as for the animated values materialData() checks per frame.
    for (size_t i = 0; i < materialAnimated.size(); ++i) {
        if (!materialAnimated[i]) {
            (void)materialData(static_cast<int>(i));
        }
    }
    // Plan F6 Task 6 review: the same for a static iridescenceIor / thickness above its finite bound (GpuModel).
    for (size_t i = 0; i < materialExtAnimated.size(); ++i) {
        if (!materialExtAnimated[i]) {
            (void)materialExtData(static_cast<int>(i));
        }
    }
    for (size_t i = 0; i < materialAnimated.size(); ++i) {
        if (!materialAnimated[i]) {
            continue;
        }
        const MaterialCB cb = materialData(static_cast<int>(i));
        BufferDesc bd;
        bd.size = sizeof(cb);
        bd.usage = BufferUsage::Uniform;
        bd.dynamic = true;
        bd.debugName = std::format("material {} constants (animated)", i);
        auto b = dev_.createBuffer(bd, std::as_bytes(std::span(&cb, 1)));
        if (!b) {
            return std::unexpected(b.error());
        }
        materialBuffers_[static_cast<int>(i)] = keep(*b);
    }
    for (size_t i = 0; i < materialExtAnimated.size(); ++i) {
        if (!materialExtAnimated[i]) {
            continue;
        }
        const MaterialExtCB xb = materialExtData(static_cast<int>(i));
        BufferDesc bd;
        bd.size = sizeof(xb);
        bd.usage = BufferUsage::Uniform;
        bd.dynamic = true;
        bd.debugName = std::format("material {} extension constants (animated)", i);
        auto b = dev_.createBuffer(bd, std::as_bytes(std::span(&xb, 1)));
        if (!b) {
            return std::unexpected(b.error());
        }
        materialExtBuffers_[static_cast<int>(i)] = keep(*b);
    }
    {
        // Top-down over every hierarchy (iterative: deep chains).
        std::vector<int> stack;
        for (size_t n = 0; n < model_.nodes.size(); ++n) {
            if (model_.nodes[n].parent < 0) {
                stack.push_back(static_cast<int>(n));
            }
        }
        while (!stack.empty()) {
            const int n = stack.back();
            stack.pop_back();
            for (const int c : model_.nodes[n].children) {
                nodeAnimated[c] = nodeAnimated[c] || nodeAnimated[n];
                stack.push_back(c);
            }
        }
    }
    for (uint32_t d = 0; d < scene_.draws.size(); ++d) {
        const scene::DrawNode& dn = scene_.draws[d];
        const auto& prims = gpu_->meshes()[dn.mesh];
        const asset::Node& node = model_.nodes[dn.node];
        bool jointsAnimated = nodeAnimated[dn.node] != 0;
        if (node.skin >= 0) {
            for (const int j : model_.skins[node.skin].joints) {
                jointsAnimated = jointsAnimated || nodeAnimated[j] != 0;
            }
        }
        const bool weightsAnimated = meshWeightsAnimated[dn.mesh] != 0;
        for (uint32_t p = 0; p < prims.size(); ++p) {
            const GpuPrimitive& g = prims[p];
            if (g.indexCount == 0) {
                continue;
            }
            DrawResources& res = drawRes_[{d, p}]; // planDeformation made it (plan, bounds)
            const bool cpu = res.plan.skin == DeformPath::Cpu || res.plan.morph == DeformPath::Cpu;
            res.objectDynamic = nodeAnimated[dn.node] != 0 || (t0 && !cpu && g.targetCount > 0 && weightsAnimated);
            const ObjectCB ob = objectData(d, g);
            BufferDesc bd;
            bd.size = sizeof(ob);
            bd.usage = BufferUsage::Uniform;
            bd.dynamic = res.objectDynamic;
            bd.debugName = std::format("draw {} primitive {} object", d, p);
            auto ob_ = dev_.createBuffer(bd, std::as_bytes(std::span(&ob, 1)));
            if (!ob_) {
                return std::unexpected(ob_.error());
            }
            res.object = keep(*ob_);
            if (cpu) {
                // Plan F4 Task 4: CPU-deformed stream 0 (morph then skin, CpuDeform.h), rewritten when an animation
                // moves the joints / weights; no joint or morph buffers.
                res.cpuDynamic = (res.plan.skin == DeformPath::Cpu && jointsAnimated) ||
                                 (res.plan.morph == DeformPath::Cpu && weightsAnimated);
                if (auto r = writeCpuVertices(d, p, true); !r) {
                    return r;
                }
                continue;
            }
            if (!dn.joints.empty() && g.skinned) {
                res.jointsDynamic = jointsAnimated;
                const std::vector<float> j = jointData(d);
                BufferDesc jd;
                jd.size = j.size() * sizeof(float);
                jd.usage = t0 ? BufferUsage::Uniform : BufferUsage::Storage;
                jd.dynamic = res.jointsDynamic;
                jd.debugName = std::format("draw {} joints", d);
                auto jb = dev_.createBuffer(jd, std::as_bytes(std::span(j)));
                if (!jb) {
                    return std::unexpected(jb.error());
                }
                res.joints = keep(*jb);
            }
            if (g.targetCount > 0 && !t0) {
                res.weightsDynamic = weightsAnimated;
                const std::vector<float> w = weightData(d, g);
                BufferDesc wd;
                wd.size = w.size() * sizeof(float);
                wd.usage = BufferUsage::Storage;
                wd.dynamic = res.weightsDynamic;
                wd.debugName = std::format("draw {} morph weights", d);
                auto wb = dev_.createBuffer(wd, std::as_bytes(std::span(w)));
                if (!wb) {
                    return std::unexpected(wb.error());
                }
                res.morphWeights = keep(*wb);
            }
        }
    }
    return {};
}

void ModelRenderer::planDeformation() {
    const RenderCVars& rc = renderCVars();
    forceCpu_ = rc.deformForceCpu->getBool();
    const int tier = tier_ == "T0" ? 0 : tier_ == "T1" ? 1 : 2;
    const auto maxJoints = static_cast<uint32_t>(std::max(0, rc.skinT0MaxJoints->getInt()));
    const auto maxTargets = static_cast<uint32_t>(std::max(0, rc.morphT0MaxTargets->getInt()));
    for (uint32_t d = 0; d < scene_.draws.size(); ++d) {
        const scene::DrawNode& dn = scene_.draws[d];
        const asset::Node& node = model_.nodes[dn.node];
        const auto& prims = gpu_->meshes()[dn.mesh];
        for (uint32_t p = 0; p < prims.size(); ++p) {
            const GpuPrimitive& g = prims[p];
            if (g.indexCount == 0) {
                continue;
            }
            const asset::Primitive& ap = model_.meshes[dn.mesh].primitives[p];
            const bool skinned = node.skin >= 0 && !dn.joints.empty() && g.skinned;
            const bool morph = !ap.targets.empty();
            const auto joints = skinned ? static_cast<uint32_t>(model_.skins[node.skin].joints.size()) : 0u;
            DrawResources& res = drawRes_[{d, p}];
            res.plan = planDeform(ap, joints, tier, maxJoints, maxTargets, vertexStorage_);
            if (forceCpu_ && (skinned || morph)) {
                res.plan.skin = skinned ? DeformPath::Cpu : DeformPath::Gpu;
                res.plan.morph = morph ? DeformPath::Cpu : DeformPath::Gpu;
                res.plan.reason = "r.Deform.ForceCpu";
            }
            res.plan.skinned = skinned;
            res.plan.morphed = morph;
            res.plan.mesh = dn.mesh;
            res.plan.primitive = p;
            res.plan.skinIndex = skinned ? node.skin : -1;
            res.plan.joints = joints;
            res.plan.targets = static_cast<uint32_t>(ap.targets.size());
            // Plan F6 Task 3 / 4: the material's key bits (UNLIT, LAYER, TRANS from the material and the r.Material.*
            // / r.Transmission.Enable cvars) that this device can bind (the binding budget, Review Focus 4).
            const MaterialKeyBits mb = gpu_->material(g.material).key;
            res.key = permutationFor(tierIndex_, res.plan, skinned, morph, mb); // plan F5 Task 4: the one key source
            res.animatedBounds = skinned || morph;
            if (res.animatedBounds) {
                res.bounds = makePrimitiveBounds(ap, skinned);
            }
        }
    }
}

std::vector<std::string> ModelRenderer::permutationNames() const {
    std::vector<std::string> out;
    for (const auto& [k, res] : drawRes_) {
        std::string n = res.key.name(kPbrAxes);
        if (std::find(out.begin(), out.end(), n) == out.end()) {
            out.push_back(std::move(n));
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

PermutationKey ModelRenderer::keyOf(const DrawItem& item) const {
    PermutationKey k;
    k.tier = static_cast<uint8_t>(tierIndex_);
    k.groups = item.groups;
    return k;
}

PermutationKey ModelRenderer::shadowKeyOf(const DrawItem& item) const {
    PermutationKey k = keyOf(item);
    k.groups &= FG_SKIN | FG_MORPH | FG_INSTANCED;
    return k;
}

uint32_t ModelRenderer::samplerAnisotropy() const { return gpu_->samplerAnisotropy(); }

Result<void> ModelRenderer::setMipBias(float bias) {
    auto changed = gpu_->setMipBias(bias);
    if (!changed) {
        return std::unexpected(changed.error());
    }
    if (*changed) {
        for (const auto& [k, g] : materialGroups_) {
            dev_.destroy(g);
        }
        materialGroups_.clear();
    }
    return {};
}

std::vector<DeformPlan> ModelRenderer::deformPlans() const {
    std::vector<DeformPlan> out;
    for (const auto& [key, res] : drawRes_) { // (draw, primitive) order, as F4's feature report
        if (res.plan.skinned || res.plan.morphed) {
            out.push_back(res.plan);
        }
    }
    return out;
}

void ModelRenderer::adoptState(const ModelRenderer& old) {
    active_ = old.active_;
    layers_ = old.layers_;
    lights_ = old.lights_;
    externalPose_ = old.externalPose_; // plan F16 Task 6
    externalVersion_ = old.externalVersion_;
    poseVersion_ = old.poseVersion_;
    poseDirty_ = true;
}

std::vector<PbrVertex> ModelRenderer::cpuVertexData(uint32_t d, uint32_t p) const {
    const DrawResources& res = drawRes_.at({d, p});
    const scene::DrawNode& dn = scene_.draws[d];
    const asset::Primitive& ap = model_.meshes[dn.mesh].primitives[p];
    std::vector<PbrVertex> v(ap.vertexCount);
    const std::span<const scene::Mat4> joints =
        res.plan.skin == DeformPath::Cpu ? std::span<const scene::Mat4>(dn.joints) : std::span<const scene::Mat4>{};
    const int material = gpu_->meshes()[dn.mesh][p].material; // the selected variant's, as the GPU vertices
    deformCpu(ap, joints, dn.morphWeights, v,
              material >= 0 ? &model_.materials[static_cast<size_t>(material)] : nullptr);
    return v;
}

Result<void> ModelRenderer::writeCpuVertices(uint32_t d, uint32_t p, bool create) {
    DrawResources& res = drawRes_.at({d, p});
    std::vector<PbrVertex> v = cpuVertexData(d, p);
    if (!create) {
        auto r = dev_.updateBuffer(res.cpuVertices, std::as_bytes(std::span(v)));
        if (motion_) {
            res.cpuData = std::move(v);
        }
        return r;
    }
    BufferDesc bd;
    bd.size = std::max<uint64_t>(v.size() * sizeof(PbrVertex), 16);
    bd.usage = BufferUsage::Vertex;
    bd.dynamic = res.cpuDynamic;
    bd.debugName = std::format("draw {} primitive {} CPU-deformed vertices", d, p);
    auto b = dev_.createBuffer(bd, std::as_bytes(std::span(v)));
    if (!b) {
        return std::unexpected(b.error());
    }
    res.cpuVertices = keep(*b);
    return {};
}

void ModelRenderer::setActiveAnimations(std::vector<uint32_t> active) {
    if (active != active_) {
        active_ = std::move(active);
        poseDirty_ = true;
    }
}

void ModelRenderer::setLayers(std::vector<scene::ResolvedLayer> layers) {
    layers_ = std::move(layers);
    poseDirty_ = true;
}

void ModelRenderer::setExternalPose(const scene::Pose* pose, uint64_t version) {
    if (pose != externalPose_ || version != externalVersion_) {
        externalPose_ = pose;
        externalVersion_ = version;
        poseDirty_ = true;
    }
}

// The buffer contents of the last update(), read back from the scene.
PreviousPose ModelRenderer::currentPose(uint32_t d, uint32_t p) {
    DrawResources& res = drawRes_.at({d, p});
    const GpuPrimitive& g = gpu_->meshes()[scene_.draws[d].mesh][p];
    PreviousPose pose;
    pose.object = objectData(d, g);
    if (res.joints) {
        pose.joints = jointData(d);
    }
    if (res.morphWeights) {
        pose.weights = weightData(d, g);
    }
    if (res.cpuDynamic) {
        pose.vertices = res.cpuData.empty() ? cpuVertexData(d, p) : std::move(res.cpuData);
        res.cpuData.clear();
    }
    return pose;
}

Result<void> ModelRenderer::update(double time, bool loop) {
    // Plan F16 Task 6: an external pose changes only through setExternalPose.
    // Layered mode (plan F4 Task 7): only setLayers re-poses (the layers carry their own times).
    const bool moved = !externalPose_ && layers_.empty() && !active_.empty() && (time != posedTime_ || loop != posedLoop_);
    lastUpdateMs_ = 0.0;
    if (!poseDirty_ && !moved) {
        return {};
    }
    const auto started = std::chrono::steady_clock::now();
    struct Timer { // FrameStats::animationCpuMs (plan F4 Task 7): every return below is timed
        double& out;
        std::chrono::steady_clock::time_point t0;
        ~Timer() { out = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
    } timer{lastUpdateMs_, started};
    // Always from the rest pose (a property no active animation drives returns to its rest value).
    pose_ = poseAt(time, loop);
    std::map<std::pair<uint32_t, uint32_t>, PreviousPose> before; // plan F8 Task 4
    if (motion_) {
        for (const auto& [key, res] : drawRes_) {
            if (res.objectDynamic || res.jointsDynamic || res.weightsDynamic || res.cpuDynamic) {
                before.emplace(key, currentPose(key.first, key.second));
            }
        }
    }
    scene::updatePose(model_, pose_, scene_);
    poseDirty_ = false;
    posedTime_ = time;
    posedLoop_ = loop;
    ++poseVersion_; // plan F5 Task 5: the shadow cache keys of the draws / materials rewritten below
    for (auto& [key, res] : drawRes_) {
        const auto [d, p] = key;
        if (res.objectDynamic || res.jointsDynamic || res.weightsDynamic || res.cpuDynamic) {
            res.poseVersion = poseVersion_;
        }
        const GpuPrimitive& g = gpu_->meshes()[scene_.draws[d].mesh][p];
        if (res.objectDynamic) {
            const ObjectCB ob = objectData(d, g);
            if (auto r = dev_.updateBuffer(res.object, std::as_bytes(std::span(&ob, 1))); !r) {
                return r;
            }
        }
        if (res.jointsDynamic) {
            const std::vector<float> j = jointData(d);
            if (auto r = dev_.updateBuffer(res.joints, std::as_bytes(std::span(j))); !r) {
                return r;
            }
        }
        if (res.weightsDynamic) {
            const std::vector<float> w = weightData(d, g);
            if (auto r = dev_.updateBuffer(res.morphWeights, std::as_bytes(std::span(w))); !r) {
                return r;
            }
        }
        if (res.cpuDynamic) {
            if (auto r = writeCpuVertices(d, p, false); !r) {
                return r;
            }
        }
        if (const auto it = before.find(key); it != before.end()) {
            PreviousPose& old = it->second;
            const auto differs = [](const auto& a, const auto& b) {
                return a.size() != b.size() || std::memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) != 0;
            };
            const bool drawMoved = std::memcmp(old.object.world, scene_.draws[d].world.m.data(), sizeof(old.object.world)) != 0 ||
                                   (res.jointsDynamic && differs(old.joints, jointData(d))) ||
                                   (res.weightsDynamic && differs(old.weights, weightData(d, g))) ||
                                   (res.cpuDynamic && differs(old.vertices, res.cpuData));
            if (drawMoved) {
                velocity_->keepPrevious(d, p, std::move(old));
            }
        }
    }
    for (const auto& [i, buffer] : materialBuffers_) {
        materialVersions_[i] = poseVersion_;
        const MaterialCB cb = materialData(i);
        if (auto r = dev_.updateBuffer(buffer, std::as_bytes(std::span(&cb, 1))); !r) {
            return r;
        }
    }
    for (const auto& [i, buffer] : materialExtBuffers_) { // plan F6 Task 5; no material version: a
        // transmission factor that crosses 0 changes the caster list of the opaque atlas, which is in its tile key
        const MaterialExtCB xb = materialExtData(i);
        if (auto r = dev_.updateBuffer(buffer, std::as_bytes(std::span(&xb, 1))); !r) {
            return r;
        }
    }
    refreshBounds();
    // Asset lights follow their nodes and their animated values (plan F4 Task 5: colour, intensity, range, cones); the
    // facade's enabled flags and the added lights stay.
    const std::vector<SceneLight> fresh = sceneLights(model_, scene_, &pose_.lights);
    for (size_t i = 0; i < fresh.size() && i < lights_.size(); ++i) {
        const bool enabled = lights_[i].enabled;
        lights_[i] = fresh[i];
        lights_[i].enabled = enabled;
    }
    return {};
}

scene::Pose ModelRenderer::poseAt(double time, bool loop) const {
    if (externalPose_) {
        return *externalPose_;
    }
    scene::Pose pose = scene::restPose(model_);
    if (!layers_.empty()) {
        scene::applyLayers(model_, targets_, layers_, pose);
    } else {
        scene::applyAnimations(model_, targets_, active_, time, loop, pose);
    }
    return pose;
}

Result<const ModelRenderer::Permutation*> ModelRenderer::permutation(const PermutationKey& pk) {
    const uint8_t key = pk.groups;
    if (auto it = permutations_.find(key); it != permutations_.end()) {
        return &it->second;
    }
    const std::string name = pk.name(kPbrAxes); // plan F5 Task 4: PermutationKey, the compile_shaders.py key
    const DeviceCaps& caps = dev_.caps();
    auto vsBlob = ShaderLibrary::load(shaderDir_, "pbr", "VSMain", caps, name);
    if (!vsBlob) {
        return std::unexpected(vsBlob.error());
    }
    auto psBlob = ShaderLibrary::load(shaderDir_, "pbr", "PSMain", caps, name);
    if (!psBlob) {
        return std::unexpected(psBlob.error());
    }
    // cbuffer sizes of the reflection = the CPU structs.
    for (const ShaderReflection* r : {&vsBlob->reflection, &psBlob->reflection}) {
        for (const ReflectedResource& res : r->resources) {
            const size_t want = res.name == "Frame"      ? sizeof(FrameCB)
                                : res.name == "Material" ? sizeof(MaterialCB)
                                : res.name == "MaterialExt" ? sizeof(MaterialExtCB) // plan F6 Task 4
                                : res.name == "MaterialSlots" ? sizeof(MaterialSlotsCB) // plan F10 Task 14
                                : res.name == "Object"   ? sizeof(ObjectCB)
                                : res.name == "Lights"   ? lightsCBSize(tierMaxLights_)
                                : res.name == "Shadows"  ? sizeof(ShadowsCB)
                                                         : 0;
            if (want && res.sizeBytes != want) {
                return std::unexpected(Error{2, std::format("pbr {}: cbuffer {} is {} bytes in the reflection, {} on the CPU",
                                                            name, res.name, res.sizeBytes, want)});
            }
        }
    }
    auto layouts = deriveBindGroupLayouts(vsBlob->reflection, psBlob->reflection);
    if (!layouts) {
        return std::unexpected(layouts.error());
    }
    auto vs = dev_.createShader(*vsBlob);
    if (!vs) {
        return std::unexpected(vs.error());
    }
    keep(*vs);
    auto ps = dev_.createShader(*psBlob);
    if (!ps) {
        return std::unexpected(ps.error());
    }
    keep(*ps);
    return &(permutations_[key] = Permutation{*vs, *ps, std::move(*layouts)});
}

bool ModelRenderer::transmissive(const DrawItem& item) {
    return (item.groups & FG_TRANSMISSION_VOLUME) != 0 && (item.material->ext.extFlags[0] & kExtTransmission) != 0;
}

bool ModelRenderer::transmitsLight(const DrawItem& item) const {
    if ((item.groups & FG_TRANSMISSION_VOLUME) == 0) {
        return false;
    }
    const MaterialExtCB& x = item.material->ext;
    float transmission = x.transmission[0], diffuse = x.diffuseTransmission[3];
    if (materialExtBuffers_.contains(item.prim->material)) { // animated: the posed factors
        const auto& v = pose_.materials[static_cast<size_t>(item.prim->material)].ext;
        transmission = v[scene::kExtTransmissionFactor];
        diffuse = v[scene::kExtDiffuseTransmissionFactor];
    }
    return ((x.extFlags[0] & kExtTransmission) != 0 && transmission > 0.0f) ||
           ((x.extFlags[0] & kExtDiffuseTransmission) != 0 && diffuse > 0.0f);
}

ModelRenderer::PipelineKey ModelRenderer::pipelineKey(const DrawItem& item, Format color) {
    const GpuMaterial& m = *item.material;
    const CullMode cull = m.doubleSided || !item.prim->triangles ? CullMode::None : CullMode::Back;
    // glTF front faces are counter-clockwise as seen on screen; a negative determinant flips them.
    const FrontFace front = item.flipWinding ? FrontFace::Clockwise : FrontFace::CounterClockwise;
    return {item.groups, cull, front, m.alphaMode == asset::AlphaMode::Blend, item.prim->topology, color};
}

Result<const ModelRenderer::Pipeline*> ModelRenderer::pipeline(const DrawItem& item, Format color) {
    const PipelineKey key = pipelineKey(item, color);
    if (auto it = pipelines_.find(key); it != pipelines_.end()) {
        return &it->second;
    }
    const auto [groups, cull, front, blend, topology, format] = key;
    if (progressReceiver && missingPipelines_) {
        if (programsTotal_ == 0) {
            programsTotal_ = missingPipelines_();
        }
        reportProgress(LoadProgress::Stage::Programs, programsDone_++, programsTotal_);
    }
    const PermutationKey pk = keyOf(item);
    auto perm = permutation(pk);
    if (!perm) {
        return std::unexpected(perm.error());
    }
    const std::string name = pk.name(kPbrAxes);
    GraphicsPipelineDesc pd;
    pd.vs = (*perm)->vs;
    pd.ps = (*perm)->ps;
    pd.vertexLayout = vertexLayout(item);
    pd.topology = item.prim->topology;
    pd.raster.cull = cull;
    pd.raster.frontFace = front;
    pd.depth = {true, !blend, CompareOp::Less};
    pd.colorFormats = {color};
    pd.blend = {BlendState{blend}};
    pd.depthFormat = Format::D32_FLOAT;
    pd.debugName = "glTF pbr " + name;
    auto pipe = dev_.createGraphicsPipeline(pd);
    if (!pipe) {
        return std::unexpected(pipe.error());
    }
    Pipeline p;
    p.handle = keep(*pipe);
    p.layouts = (*perm)->layouts;
    return &(pipelines_[key] = std::move(p));
}

Result<void> ModelRenderer::enableMotion(bool on) {
    on = on && tierIndex_ > 0;
    if (on == motion_) {
        return {};
    }
    if (on && !velocity_) {
        auto v = VelocityPass::create(dev_, shaderDir_);
        if (!v) {
            return std::unexpected(v.error());
        }
        velocity_ = std::move(*v);
    }
    motion_ = on;
    for (auto& [key, res] : drawRes_) {
        res.cpuData = {};
    }
    resetHistory();
    return {};
}

void ModelRenderer::resetHistory() {
    historyReset_ = true;
    historyFrame_ = 0;
    if (velocity_) {
        velocity_->resetHistory();
    }
}

// pipeline()'s state and the bindings of materialGroup() and drawGroup() that velocity.hlsl reads.
VelocityDraw ModelRenderer::velocityDraw(const DrawItem& item) const {
    const GpuMaterial& m = *item.material;
    const DrawResources& r = drawRes_.at({item.draw, item.primitive});
    VelocityDraw v;
    v.key = shadowKeyOf(item);
    v.layout = vertexLayout(item);
    v.cull = m.doubleSided || !item.prim->triangles ? CullMode::None : CullMode::Back;
    const auto bind = [&](const char* name, BufferHandle buffer, uint64_t size) {
        if (buffer) {
            BufferBinding b;
            b.buffer = buffer;
            b.size = size;
            v.resources[name] = b;
        }
    };
    const auto animated = materialBuffers_.find(item.prim->material);
    bind("Material", animated != materialBuffers_.end() ? animated->second : m.cbuffer, sizeof(MaterialCB));
    v.resources["baseColorTexture"] = m.textures[0];
    v.resources["baseColorSampler"] = gpu_->biased(m.samplers[0]);
    bind("Object", r.object, sizeof(ObjectCB));
    bind("jointMatrices", r.joints, 0);
    bind("morphDeltas", item.prim->morphDeltas, 0);
    bind("morphTargetWeights", r.morphWeights, 0);
    return v;
}

Result<void> ModelRenderer::addMotion(FrameGraph& graph, const std::shared_ptr<Frame>& f, FgTexture depth) {
    const scene::Mat4 viewProj = f->unjitteredProj * f->params.view;
    MotionFrame mf;
    mf.viewProj = viewProj.m;
    mf.prevViewProj = prevViewProj_.m;
    mf.jitterPixels = f->params.jitterPixels;
    mf.reset = historyReset_;
    std::vector<DrawItem> drawn; // one by one: each instance has its own motion
    drawn.reserve(f->mainOpaque.size());
    for (const PreparedDraw& p : f->opaque) {
        const InstanceBatch& b = f->opaqueBatches[static_cast<size_t>(p.item - f->opaqueDraws.data())];
        const auto first = f->mainOpaque.begin() + b.firstDraw;
        drawn.insert(drawn.end(), first, first + b.count);
    }
    auto t = velocity_->addPasses(graph, depth, {width_, height_}, mf, drawn,
                                  [this](const DrawItem& item) { return velocityDraw(item); });
    if (!t) {
        return std::unexpected(t.error());
    }
    motionTexture_ = *t;
    motionReset_ = historyReset_;
    prevViewProj_ = viewProj;
    historyReset_ = false;
    ++historyFrame_;
    return {};
}

// Vertex streams of a draw item (GpuModel.h): PbrVertex, then the skin stream, then the T0 morph stream.
VertexLayout ModelRenderer::vertexLayout(const DrawItem& item) const {
    VertexLayout vl;
    vl.buffers = {{sizeof(PbrVertex), false}};
    vl.attributes = {{"POSITION", Format::RGB32_FLOAT, 0, offsetof(PbrVertex, position)},
                     {"NORMAL", Format::RGB32_FLOAT, 0, offsetof(PbrVertex, normal)},
                     {"TANGENT", Format::RGBA32_FLOAT, 0, offsetof(PbrVertex, tangent)},
                     {"TEXCOORD0", Format::RG32_FLOAT, 0, offsetof(PbrVertex, uv0)},
                     {"TEXCOORD1", Format::RG32_FLOAT, 0, offsetof(PbrVertex, uv1)},
                     {"COLOR0", Format::RGBA32_FLOAT, 0, offsetof(PbrVertex, color)}};
    uint32_t slot = 1;
    if (item.skinned) {
        vl.buffers.push_back({sizeof(SkinVertex), false});
        vl.attributes.push_back({"BLENDINDICES0", Format::RGBA16_UINT, slot, offsetof(SkinVertex, joints)});
        vl.attributes.push_back({"BLENDWEIGHT0", Format::RGBA32_FLOAT, slot, offsetof(SkinVertex, weights)});
        if (!(tier_ == "T0" && item.morph)) { // vertex.hlsli SKIN_EIGHT_INFLUENCES (plan F4 Task 4)
            vl.attributes.push_back(
                {"BLENDINDICES1", Format::RGBA16_UINT, slot, uint32_t(offsetof(SkinVertex, joints) + 8)});
            vl.attributes.push_back(
                {"BLENDWEIGHT1", Format::RGBA32_FLOAT, slot, uint32_t(offsetof(SkinVertex, weights) + 16)});
        }
        ++slot;
    }
    if (item.morph && tier_ == "T0") {
        vl.buffers.push_back({kT0MaxMorphTargets * 12, false});
        for (uint32_t t = 0; t < kT0MaxMorphTargets; ++t) {
            vl.attributes.push_back({std::format("MORPH_POSITION{}", t), Format::RGB32_FLOAT, slot, t * 12});
        }
        ++slot;
    }
    return vl;
}

Result<const ModelRenderer::Permutation*> ModelRenderer::shadowPermutation(const PermutationKey& pk) {
    const uint8_t key = pk.groups;
    if (auto it = shadowPermutations_.find(key); it != shadowPermutations_.end()) {
        return &it->second;
    }
    const std::string name = pk.name(kShadowAxes); // plan F5 Task 4
    const DeviceCaps& caps = dev_.caps();
    auto vsBlob = ShaderLibrary::load(shaderDir_, "shadow", "VSMain", caps, name);
    if (!vsBlob) {
        return std::unexpected(vsBlob.error());
    }
    auto psBlob = ShaderLibrary::load(shaderDir_, "shadow", "PSMain", caps, name);
    if (!psBlob) {
        return std::unexpected(psBlob.error());
    }
    auto layouts = deriveBindGroupLayouts(vsBlob->reflection, psBlob->reflection);
    if (!layouts) {
        return std::unexpected(layouts.error());
    }
    auto vs = dev_.createShader(*vsBlob);
    if (!vs) {
        return std::unexpected(vs.error());
    }
    keep(*vs);
    auto ps = dev_.createShader(*psBlob);
    if (!ps) {
        return std::unexpected(ps.error());
    }
    keep(*ps);
    return &(shadowPermutations_[key] = Permutation{*vs, *ps, std::move(*layouts)});
}

// Depth-only caster pipeline (shaders/shadow/shadow.hlsl): no colour target, cull none (open meshes and back faces
// cast too; the lit pass offsets along the normal instead of a raster depth bias), depth test / write Less.
Result<const ModelRenderer::Pipeline*> ModelRenderer::shadowPipeline(const DrawItem& item, bool asDrawn) {
    const PermutationKey pk = shadowKeyOf(item);
    const bool cull = asDrawn && !item.material->doubleSided && item.prim->triangles;
    const FrontFace front = cull && item.flipWinding ? FrontFace::Clockwise : FrontFace::CounterClockwise;
    const ShadowPipelineKey key{pk.groups, item.prim->topology, cull ? CullMode::Back : CullMode::None, front};
    if (auto it = shadowPipelines_.find(key); it != shadowPipelines_.end()) {
        return &it->second;
    }
    auto perm = shadowPermutation(pk);
    if (!perm) {
        return std::unexpected(perm.error());
    }
    GraphicsPipelineDesc pd;
    pd.vs = (*perm)->vs;
    pd.ps = (*perm)->ps;
    pd.vertexLayout = vertexLayout(item);
    pd.topology = item.prim->topology;
    pd.raster.cull = std::get<CullMode>(key);
    pd.raster.frontFace = front;
    pd.depth = {true, true, CompareOp::Less};
    pd.depthFormat = Format::D32_FLOAT;
    pd.debugName = (asDrawn ? "glTF depth " : "glTF shadow ") + pk.name(kShadowAxes);
    auto pipe = dev_.createGraphicsPipeline(pd);
    if (!pipe) {
        return std::unexpected(pipe.error());
    }
    Pipeline p;
    p.handle = keep(*pipe);
    p.layouts = (*perm)->layouts;
    return &(shadowPipelines_[key] = std::move(p));
}

// Shadow atlas pass: one depth-only render pass over the whole atlas (cleared to 1), every tile its viewport / scissor,
// its Frame cbuffer (viewProj = the tile's) and the casters whose world bounding sphere touches the tile's frustum
// (casterIndicesInTile; plan F4 Task 4: skinned / morphed casters by their animated bounds at the current pose).
// Plan F5 Task 5 (r.Shadow.Cache): every tile gets a key (TileKey) each frame. With the cache on, a tile whose key equals
// the one stored for its index last frame keeps the atlas depth it has; the pass then loads the atlas, clears only the
// changed tiles' rects (tile_clear.hlsl: a depth-1 fullscreen triangle in the tile's viewport, compare Always) and
// redraws them. The first frame, an atlas (re)creation, the cache off, or every tile changed: the whole-atlas clear and
// every tile, exactly as before. No tile changed: no pass at all (the atlas stays in ShaderRead).
// `opaqueOnly`: into opaqueAtlas_, without the casters that transmit light; each atlas has its own cache.
Result<FgTexture> ModelRenderer::addShadowPass(FrameGraph& graph, const std::shared_ptr<Frame>& frame, bool cache,
                                               bool opaqueOnly) {
    const ShadowPlan& plan = frame->plan;
    ShadowAtlas& target = opaqueOnly ? opaqueAtlas_ : atlas_;
    AtlasPass& pass = opaqueOnly ? frame->opaqueShadow : frame->shadow;
    if (!target.texture || target.size != plan.atlasSize) {
        if (target.texture) {
            dev_.destroy(target.texture);
            target.texture = {};
        }
        target.keys.clear(); // a new atlas holds no tile
        TextureDesc td;
        td.width = td.height = plan.atlasSize;
        td.format = Format::D32_FLOAT;
        td.usage = TextureUsage::DepthStencil | TextureUsage::Sampled;
        td.debugName = std::format("shadow atlas {0}x{0}{1}", plan.atlasSize, opaqueOnly ? " (opaque casters)" : "");
        auto t = dev_.createTexture(td);
        if (!t) {
            return std::unexpected(t.error());
        }
        target.texture = *t;
        target.size = plan.atlasSize;
        target.state = ResourceState::Undefined;
    }
    const FgTexture atlas = graph.import(opaqueOnly ? "shadow atlas (opaque casters)" : "shadow atlas", target.texture,
                                         &target.state, std::nullopt, {target.size, target.size});
    std::vector<AtlasPass::Caster>& casters = pass.casters;
    for (const DrawItem& it : frame->lists.opaque) {
        if (!it.prim->triangles) {
            continue; // points / lines cast no shadow
        }
        if (opaqueOnly && transmitsLight(it)) {
            continue;
        }
        auto p = shadowPipeline(it);
        if (!p) {
            return std::unexpected(p.error());
        }
        auto mg = materialGroup(**p, it, shadowMaterialGroups_);
        if (!mg) {
            return std::unexpected(mg.error());
        }
        auto dg = drawGroup(**p, it, shadowDrawGroups_);
        if (!dg) {
            return std::unexpected(dg.error());
        }
        casters.push_back({*p, *mg, *dg, &it});
    }
    // Plan F8 Task 7: casters that can share a draw side by side, in an order that does not follow the camera. The depth
    // of a tile does not depend on the order of its casters.
    const bool instancing = vertexStorage_ && renderCVars().instancing->getBool();
    std::vector<uint64_t> batchOf(casters.size());
    if (instancing) {
        BatchIds ids;
        std::vector<std::pair<uint64_t, AtlasPass::Caster>> order;
        order.reserve(casters.size());
        for (const AtlasPass::Caster& c : casters) {
            order.emplace_back(batchKey(ids, *c.item, true, false, shadowKeyOf(*c.item).groups, 0), c);
        }
        std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) {
            return std::tie(a.first, a.second.item->draw, a.second.item->primitive) <
                   std::tie(b.first, b.second.item->draw, b.second.item->primitive);
        });
        for (size_t i = 0; i < order.size(); ++i) {
            batchOf[i] = order[i].first;
            casters[i] = order[i].second;
        }
    }
    std::vector<std::optional<uint32_t>> places(casters.size()); // plan F8 Task 8: in merged_
    std::vector<bool> drawable; // by place: a caster of this pass, so drawing it into a tile that does not see it is harmless
    if (vertexStorage_ && frame->params.lighting.mergeCasters) {
        if (auto r = makeMergedCasters(frame->lists.opaque); !r) {
            return std::unexpected(r.error());
        }
        drawable.assign(merged_.worlds.size(), false);
        for (size_t i = 0; i < casters.size(); ++i) {
            places[i] = mergedPlace(*casters[i].item);
            if (places[i]) {
                drawable[*places[i]] = true;
            }
        }
    }
    std::vector<CasterSphere> spheres(casters.size());
    for (size_t i = 0; i < casters.size(); ++i) {
        if (auto sp = drawSpheres_.find({casters[i].item->draw, casters[i].item->primitive}); sp != drawSpheres_.end()) {
            spheres[i] = {sp->second.first, sp->second.second, true};
        }
    }
    // Per tile: its casters and its key. A caster is keyed by (draw, primitive) (the draw lists are re-sorted by camera
    // distance every frame), its world matrix and the pose version of its dynamic buffers and animated material.
    // The cache off builds no key (and forgets the stored ones: turning it on starts with every tile drawn).
    std::vector<std::vector<uint32_t>>& tileCasters = pass.tileCasters;
    tileCasters.resize(plan.tiles.size());
    std::vector<TileKey>& keys = pass.tileKeys;
    keys.resize(cache ? plan.tiles.size() : 0);
    for (size_t t = 0; t < plan.tiles.size(); ++t) {
        const ShadowTile& tile = plan.tiles[t];
        tileCasters[t] = casterIndicesInTile(tile, spheres);
        if (!cache) {
            continue;
        }
        TileKey& k = keys[t];
        k.viewProj = tile.viewProj.m;
        k.rect = tile.rect;
        k.casters.reserve(tileCasters[t].size());
        for (const uint32_t ci : tileCasters[t]) {
            const DrawItem& it = *casters[ci].item;
            TileKey::CasterKey ck;
            ck.draw = it.draw;
            ck.primitive = it.primitive;
            ck.world = scene_.draws[it.draw].world.m;
            if (auto r = drawRes_.find({it.draw, it.primitive}); r != drawRes_.end()) {
                ck.version = r->second.poseVersion;
            }
            if (auto mv = materialVersions_.find(it.prim->material); mv != materialVersions_.end()) {
                ck.materialVersion = mv->second;
            }
            k.casters.push_back(ck);
        }
        std::sort(k.casters.begin(), k.casters.end(), [](const TileKey::CasterKey& a, const TileKey::CasterKey& b) {
            return std::tie(a.draw, a.primitive) < std::tie(b.draw, b.primitive);
        });
    }
    std::vector<bool>& dirty = pass.tileDirty;
    dirty.assign(plan.tiles.size(), true);
    size_t dirtyCount = plan.tiles.size();
    if (cache) {
        dirtyCount = 0;
        for (size_t t = 0; t < plan.tiles.size(); ++t) {
            dirty[t] = t >= target.keys.size() || !(keys[t] == target.keys[t]);
            dirtyCount += dirty[t] ? 1 : 0;
        }
    }
    const bool wholeAtlas = dirtyCount == plan.tiles.size(); // the F3 path: clear everything, draw every tile
    if (dirtyCount == 0) {
        target.keys = std::move(keys);
        return atlas; // every tile is still in it
    }
    if (!wholeAtlas) {
        auto c = tileClearPipeline();
        if (!c) {
            return std::unexpected(c.error());
        }
        pass.tileClear = *c;
    }
    pass.tileRanges.resize(plan.tiles.size());
    pass.tileRangeGroups.resize(plan.tiles.size());
    if (!merged_.worlds.empty()) {
        for (size_t t = 0; t < plan.tiles.size(); ++t) {
            std::vector<uint32_t> merged;
            std::erase_if(tileCasters[t], [&](uint32_t ci) {
                if (places[ci]) {
                    merged.push_back(*places[ci]);
                }
                return places[ci].has_value();
            });
            if (dirty[t]) {
                std::sort(merged.begin(), merged.end());
                pass.tileRanges[t] = mergedRanges(merged_, merged, drawable);
            }
        }
    }
    if (auto r = shadowTileDraws(*frame, pass, batchOf, opaqueOnly ? opaqueShadowInstances_ : shadowInstances_); !r) {
        return std::unexpected(r.error());
    }
    std::vector<std::map<const Pipeline*, BindGroupHandle>>& tileGroups = pass.tileGroups;
    tileGroups.resize(plan.tiles.size());
    for (size_t t = 0; t < plan.tiles.size(); ++t) {
        if (!dirty[t]) {
            continue;
        }
        FrameCB fcb{};
        copyMat(fcb.viewProj, plan.tiles[t].viewProj);
        const BufferBinding cb = dev_.allocTransient(sizeof(fcb), 256);
        if (!cb.buffer) {
            return std::unexpected(Error{2, "glTF passes: allocTransient failed (shadow tile)"});
        }
        std::memcpy(cb.cpu, &fcb, sizeof(fcb));
        const std::map<std::string, Resource> res{{"Frame", cb}};
        if (!pass.tileRanges[t].empty()) {
            auto g = group(mergedPipeline_, 0, res);
            if (!g) {
                return std::unexpected(g.error());
            }
            pass.tileRangeGroups[t] = *g;
            frame->groups.push_back(*g);
        }
        for (const AtlasPass::Caster& c : pass.tileDraws[t]) {
            if (tileGroups[t].count(c.pipeline)) {
                continue;
            }
            auto g = group(*c.pipeline, 0, res);
            if (!g) {
                return std::unexpected(g.error());
            }
            tileGroups[t][c.pipeline] = *g;
            if (*g) {
                frame->groups.push_back(*g);
            }
        }
    }
    graph.raw(opaqueOnly ? "shadow.opaque" : "shadow", [this, frame, &target, &pass, atlas](FgContext& context) -> Result<void> {
             ICommandList& cmd = context.cmd();
             RenderPassDesc rp;
             rp.depth.texture = context.texture(atlas);
             rp.depth.load = pass.tileClear ? LoadOp::Load : LoadOp::Clear;
             rp.depth.store = StoreOp::Store;
             rp.depth.clearDepth = 1.0f;
             cmd.beginRenderPass(rp);
             for (size_t t = 0; t < pass.tileDirty.size(); ++t) {
                 if (pass.tileDirty[t]) {
                     drawShadowTile(cmd, frame->plan.tiles[t], pass, t);
                 }
             }
             cmd.endRenderPass();
             target.keys = std::move(pass.tileKeys);
             return {};
         })
        .use(atlas, FgAccess::Depth);
    return atlas;
}

std::optional<uint32_t> ModelRenderer::mergedPlace(const DrawItem& item) const {
    const auto it = mergedPlaces_.find({item.draw, item.primitive});
    if (it == mergedPlaces_.end() || item.material->alphaMode != asset::AlphaMode::Opaque ||
        std::memcmp(&merged_.worlds[it->second], &scene_.draws[item.draw].world, sizeof(scene::Mat4)) != 0) {
        return std::nullopt;
    }
    return it->second;
}

Result<void> ModelRenderer::makeMergedCasters(const std::vector<DrawItem>& items) {
    if (mergedMade_) {
        return {};
    }
    mergedMade_ = true;
    std::vector<MergeInput> inputs;
    std::vector<std::pair<uint32_t, uint32_t>> ids;
    for (const DrawItem& it : items) {
        if (!it.prim->triangles || it.skinned || it.morph || drawRes_.at({it.draw, it.primitive}).cpuVertices ||
            it.material->alphaMode != asset::AlphaMode::Opaque) {
            continue;
        }
        const scene::DrawNode& dn = scene_.draws[it.draw];
        const asset::Primitive& p = model_.meshes[static_cast<size_t>(dn.mesh)].primitives[it.primitive];
        const auto sphere = drawSpheres_.find({it.draw, it.primitive});
        if (sphere == drawSpheres_.end()) {
            continue;
        }
        inputs.push_back({p.position, p.indices, dn.world, sphere->second.first});
        ids.emplace_back(it.draw, it.primitive);
    }
    auto m = mergeCasters(dev_, inputs);
    if (!m) {
        return std::unexpected(m.error());
    }
    merged_ = std::move(*m);
    if (merged_.worlds.empty()) {
        if (!inputs.empty()) {
            ENG_LOG_INFO("glTF passes: more than {} indices or vertices of rigid opaque shadow casters: they are not merged",
                         kMaxMergedIndices);
        }
        return {};
    }
    for (uint32_t c = 0; c < merged_.source.size(); ++c) {
        mergedPlaces_[ids[merged_.source[c]]] = c;
    }
    ENG_LOG_INFO("glTF passes: {} shadow casters merged, {:.2f} MB", merged_.worlds.size(), double(merged_.bytes) / 1e6);
    const std::string key = std::format("T{}", tierIndex_);
    const DeviceCaps& caps = dev_.caps();
    auto vsBlob = ShaderLibrary::load(shaderDir_, "shadow_merged", "VSMain", caps, key);
    if (!vsBlob) {
        return std::unexpected(vsBlob.error());
    }
    auto psBlob = ShaderLibrary::load(shaderDir_, "shadow_merged", "PSMain", caps, key);
    if (!psBlob) {
        return std::unexpected(psBlob.error());
    }
    auto layouts = deriveBindGroupLayouts(vsBlob->reflection, psBlob->reflection);
    if (!layouts) {
        return std::unexpected(layouts.error());
    }
    auto vs = dev_.createShader(*vsBlob);
    if (!vs) {
        return std::unexpected(vs.error());
    }
    keep(*vs);
    auto ps = dev_.createShader(*psBlob);
    if (!ps) {
        return std::unexpected(ps.error());
    }
    keep(*ps);
    GraphicsPipelineDesc pd; // shadowPipeline()'s state
    pd.vs = *vs;
    pd.ps = *ps;
    pd.vertexLayout.buffers = {{16, false}};
    pd.vertexLayout.attributes = {{"POSITION", Format::RGB32_FLOAT, 0, 0}, {"BLENDINDICES0", Format::R32_UINT, 0, 12}};
    pd.raster.cull = CullMode::None;
    pd.depth = {true, true, CompareOp::Less};
    pd.depthFormat = Format::D32_FLOAT;
    pd.debugName = "merged shadow casters";
    auto pipe = dev_.createGraphicsPipeline(pd);
    if (!pipe) {
        return std::unexpected(pipe.error());
    }
    mergedPipeline_.handle = keep(*pipe);
    mergedPipeline_.layouts = std::move(*layouts);
    BufferBinding matrices;
    matrices.buffer = merged_.matrices;
    auto g = group(mergedPipeline_, 3, {{"casterMatrices", matrices}});
    if (!g) {
        return std::unexpected(g.error());
    }
    mergedGroup_ = keep(*g);
    return {};
}

// The draws of every drawn tile: neighbours in `casters` with the same `batchOf` value become one instanced draw.
Result<void> ModelRenderer::shadowTileDraws(Frame& frame, AtlasPass& pass, std::span<const uint64_t> batchOf,
                                            InstanceBuffers& buffers) {
    struct Run {
        size_t tile;
        uint32_t first, count;
    };
    const std::vector<AtlasPass::Caster>& casters = pass.casters;
    std::vector<Run> runs;
    bool instances = false;
    for (size_t t = 0; t < pass.tileCasters.size(); ++t) {
        if (!pass.tileDirty[t]) {
            continue;
        }
        const size_t begin = runs.size();
        for (const uint32_t ci : pass.tileCasters[t]) {
            if (runs.size() > begin && ci == runs.back().first + runs.back().count && batchOf[ci] == batchOf[ci - 1] &&
                vertexStorage_ && renderCVars().instancing->getBool()) {
                ++runs.back().count;
                instances = true;
            } else {
                runs.push_back({t, ci, 1});
            }
        }
    }
    // Every caster is in the buffer, at its own index: the tiles share the matrices.
    std::map<uint32_t, uint32_t> slots; // first caster -> InstanceBuffers::draw
    buffers.clear();
    if (instances) {
        for (const AtlasPass::Caster& c : casters) {
            const scene::DrawNode& dn = scene_.draws[c.item->draw];
            buffers.add(dn.world, dn.normalMatrix);
        }
        for (const Run& r : runs) {
            if (r.count > 1 && !slots.contains(r.first)) {
                slots[r.first] = buffers.addDraw(r.first);
            }
        }
        if (auto r = buffers.upload(dev_); !r) {
            return r;
        }
    }
    pass.tileDraws.resize(pass.tileCasters.size());
    std::map<uint32_t, AtlasPass::Caster> made; // by first caster, for any count
    for (const Run& r : runs) {
        if (r.count == 1) {
            pass.tileDraws[r.tile].push_back(casters[r.first]);
            continue;
        }
        DrawItem& item = pass.instanced.emplace_back(*casters[r.first].item);
        item.groups |= FG_INSTANCED;
        item.instances = r.count;
        item.instanceDraw = slots.at(r.first);
        auto it = made.find(r.first);
        if (it == made.end()) {
            auto p = shadowPipeline(item);
            if (!p) {
                return std::unexpected(p.error());
            }
            auto mg = materialGroup(**p, item, shadowMaterialGroups_);
            if (!mg) {
                return std::unexpected(mg.error());
            }
            auto dg = instancedGroup(**p, item, buffers, frame);
            if (!dg) {
                return std::unexpected(dg.error());
            }
            it = made.emplace(r.first, AtlasPass::Caster{*p, *mg, *dg, nullptr}).first;
        }
        AtlasPass::Caster draw = it->second;
        draw.item = &item;
        pass.tileDraws[r.tile].push_back(draw);
    }
    return {};
}

void ModelRenderer::drawShadowTile(ICommandList& cmd, const ShadowTile& tile, const AtlasPass& pass, size_t t) {
    const auto x = static_cast<int32_t>(tile.rect[0]), y = static_cast<int32_t>(tile.rect[1]);
    const auto size = static_cast<uint32_t>(tile.rect[2]);
    cmd.setViewport({float(x), float(y), float(size), float(size), 0.0f, 1.0f});
    cmd.setScissor({x, y, size, size});
    if (pass.tileClear) {
        cmd.setPipeline(pass.tileClear->handle);
        cmd.draw(3, 1, 0, 0); // depth 1 inside the tile's rect only
    }
    if (!pass.tileRanges[t].empty()) {
        cmd.setPipeline(mergedPipeline_.handle);
        cmd.setBindGroup(0, pass.tileRangeGroups[t]);
        cmd.setBindGroup(3, mergedGroup_);
        cmd.setVertexBuffer(0, merged_.vertices, 0);
        cmd.setIndexBuffer(merged_.indices, IndexType::Uint32, 0);
        for (const IndexRange& r : pass.tileRanges[t]) {
            cmd.drawIndexed(r.count, 1, r.first, 0, 0);
            ++lastShadowDraws_;
        }
    }
    for (const AtlasPass::Caster& c : pass.tileDraws[t]) {
        cmd.setPipeline(c.pipeline->handle);
        if (BindGroupHandle g = pass.tileGroups[t].at(c.pipeline)) {
            cmd.setBindGroup(0, g);
        }
        if (c.material) {
            cmd.setBindGroup(2, c.material);
        }
        if (c.draw) {
            cmd.setBindGroup(3, c.draw);
        }
        drawGeometry(cmd, *c.item);
        ++lastShadowDraws_;
    }
    ++lastShadowTilesDrawn_;
}

// Vertex streams, index buffer and draw call of an item whose pipeline and groups are set.
void ModelRenderer::drawGeometry(ICommandList& cmd, const DrawItem& item) const {
    const GpuPrimitive& g = *item.prim;
    uint32_t slot = 0;
    cmd.setVertexBuffer(slot++, item.vertices, 0);
    if (item.skinned) {
        cmd.setVertexBuffer(slot++, g.skin, 0);
    }
    if (item.morph && tier_ == "T0") {
        cmd.setVertexBuffer(slot++, g.morphAttributes, 0);
    }
    cmd.setIndexBuffer(g.indices, IndexType::Uint32, 0);
    cmd.drawIndexed(g.indexCount, item.instances, 0, 0, 0);
}

// Plan F5 Task 5: the r.Shadow.Cache tile clear (shaders/shadow/tile_clear.hlsl): a fullscreen triangle at clip depth 1
// drawn with the tile's viewport / scissor, depth compare Always + write, no colour target, no resources.
Result<const ModelRenderer::Pipeline*> ModelRenderer::tileClearPipeline() {
    if (tileClear_.handle) {
        return &tileClear_;
    }
    const DeviceCaps& caps = dev_.caps();
    const std::string key = tierKey(caps, "default");
    auto vsBlob = ShaderLibrary::load(shaderDir_, "tile_clear", "VSMain", caps, key);
    if (!vsBlob) {
        return std::unexpected(vsBlob.error());
    }
    auto psBlob = ShaderLibrary::load(shaderDir_, "tile_clear", "PSMain", caps, key);
    if (!psBlob) {
        return std::unexpected(psBlob.error());
    }
    auto layouts = deriveBindGroupLayouts(vsBlob->reflection, psBlob->reflection);
    if (!layouts) {
        return std::unexpected(layouts.error());
    }
    auto vs = dev_.createShader(*vsBlob);
    if (!vs) {
        return std::unexpected(vs.error());
    }
    keep(*vs);
    auto ps = dev_.createShader(*psBlob);
    if (!ps) {
        return std::unexpected(ps.error());
    }
    keep(*ps);
    GraphicsPipelineDesc pd;
    pd.vs = *vs;
    pd.ps = *ps;
    pd.raster.cull = CullMode::None;
    pd.depth = {true, true, CompareOp::Always};
    pd.depthFormat = Format::D32_FLOAT;
    pd.debugName = "shadow tile clear";
    auto pipe = dev_.createGraphicsPipeline(pd);
    if (!pipe) {
        return std::unexpected(pipe.error());
    }
    tileClear_.handle = keep(*pipe);
    tileClear_.layouts = std::move(*layouts);
    return &tileClear_;
}

Result<BindGroupHandle> ModelRenderer::group(const Pipeline& p, uint32_t space,
                                             const std::map<std::string, Resource>& res) {
    const BindGroupLayout* l = p.layout(space);
    if (!l) {
        return BindGroupHandle{};
    }
    BindGroupDesc d;
    d.pipeline = p.handle;
    d.space = space;
    for (const BindGroupLayoutEntry& e : l->entries) {
        auto it = res.find(e.name);
        if (it == res.end()) {
            return std::unexpected(Error{2, std::format("glTF passes: no resource for space {} {}", space, e.name)});
        }
        d.entries.push_back({e.name, it->second});
    }
    return dev_.createBindGroup(d);
}

Result<BindGroupHandle> ModelRenderer::materialGroup(const Pipeline& p, const DrawItem& item, MaterialGroups& cache) {
    const auto key = std::make_tuple(item.prim->material, item.groups);
    if (auto it = cache.find(key); it != cache.end()) {
        return it->second;
    }
    const GpuMaterial& m = *item.material;
    BufferBinding cb;
    cb.buffer = m.cbuffer;
    if (auto it = materialBuffers_.find(item.prim->material); it != materialBuffers_.end()) {
        cb.buffer = it->second; // plan F4 Task 5: this scene's animated copy
    }
    cb.size = sizeof(MaterialCB);
    // The mip bias of an upscaler is for the main pass: a shadow map has no lower resolution.
    const auto sampler = [&](SamplerHandle s) { return &cache == &materialGroups_ ? gpu_->biased(s) : s; };
    std::map<std::string, Resource> res{{"Material", cb}};
    const char* names[5] = {"baseColor", "metallicRoughness", "normal", "occlusion", "emissive"};
    for (int s = 0; s < 5; ++s) {
        res[std::string(names[s]) + "Texture"] = m.textures[s];
        res[std::string(names[s]) + "Sampler"] = sampler(m.samplers[s]);
    }
    // Plan F6 Task 4: the LAYER / TRANS bindings (shaders/pbr/material_ext.hlsli), named for every key: group() binds
    // only the ones the pipeline's reflection lists.
    BufferBinding xb;
    xb.buffer = m.extCbuffer;
    if (auto it = materialExtBuffers_.find(item.prim->material); it != materialExtBuffers_.end()) {
        xb.buffer = it->second; // plan F6 Task 5: this scene's animated copy
    }
    xb.size = sizeof(MaterialExtCB);
    res["MaterialExt"] = xb;
    static constexpr const char* kExtTextureNames[kExtSlots] = {
        "clearcoatTexture",     "clearcoatRoughnessTexture",   "clearcoatNormalTexture", "sheenColorTexture",
        "sheenRoughnessTexture", "specularTexture",            "specularColorTexture",   "iridescenceTexture",
        "iridescenceThicknessTexture", "anisotropyTexture",    "transmissionTexture",    "thicknessTexture",
        "diffuseTransmissionTexture",  "diffuseTransmissionColorTexture", "retroreflectionTexture"};
    static constexpr const char* kExtSamplerNames[kExtSamplers] = {
        "clearcoatSampler", "sheenSampler", "specularSampler", "iridescenceSampler", "anisotropySampler",
        "transmissionSampler", "diffuseTransmissionSampler"};
    for (uint32_t s = 0; s < kExtSlots; ++s) {
        res[kExtTextureNames[s]] = m.extTextures[s];
    }
    for (uint32_t s = 0; s < kExtSamplers; ++s) {
        res[kExtSamplerNames[s]] = sampler(m.extSamplers[s]);
    }
    if (m.slotsCbuffer) { // plan F10 Task 14: material_slots.hlsli
        BufferBinding sb;
        sb.buffer = m.slotsCbuffer;
        sb.size = sizeof(MaterialSlotsCB);
        res["MaterialSlots"] = sb;
        for (uint32_t u = 0; u < kMaterialUnits; ++u) {
            res[std::format("materialTex{}", u)] = m.packed.units[u].first;
            res[std::format("materialSamp{}", u)] = sampler(m.packed.units[u].second);
        }
    }
    auto g = group(p, 2, res);
    if (!g) {
        return std::unexpected(g.error());
    }
    cache[key] = *g;
    return *g;
}

Result<BindGroupHandle> ModelRenderer::drawGroup(const Pipeline& p, const DrawItem& item, DrawGroups& cache) {
    const auto key = std::make_tuple(item.draw, item.primitive, item.skinned, item.morph);
    if (auto it = cache.find(key); it != cache.end()) {
        return it->second;
    }
    auto g = group(p, 3, drawResources(item));
    if (!g) {
        return std::unexpected(g.error());
    }
    cache[key] = *g;
    return *g;
}

std::map<std::string, ModelRenderer::Resource> ModelRenderer::drawResources(const DrawItem& item) const {
    const DrawResources& r = drawRes_.at({item.draw, item.primitive});
    std::map<std::string, Resource> res;
    BufferBinding ob;
    ob.buffer = r.object;
    ob.size = sizeof(ObjectCB);
    res["Object"] = ob;
    if (r.joints) {
        BufferBinding jb;
        jb.buffer = r.joints;
        res["jointMatrices"] = jb; // T1/T2 storage
        res["Skin"] = jb;          // T0 cbuffer
    }
    if (item.prim->morphDeltas) {
        BufferBinding db;
        db.buffer = item.prim->morphDeltas;
        res["morphDeltas"] = db;
    }
    if (r.morphWeights) {
        BufferBinding wb;
        wb.buffer = r.morphWeights;
        res["morphTargetWeights"] = wb;
    }
    return res;
}

Result<BindGroupHandle> ModelRenderer::instancedGroup(const Pipeline& p, const DrawItem& item, const InstanceBuffers& buffers,
                                                      Frame& frame) {
    std::map<std::string, Resource> res = drawResources(item);
    res["instanceMatrices"] = buffers.matrices();
    res["Instance"] = buffers.draw(item.instanceDraw);
    auto g = group(p, 3, res);
    if (g && *g) {
        frame.groups.push_back(*g);
    }
    return g;
}

uint64_t ModelRenderer::batchKey(BatchIds& ids, const DrawItem& item, bool batchable, bool front, uint8_t groups,
                                 size_t lights) const {
    if (!batchable || item.skinned) {
        return ids.next++;
    }
    // The morph weights are the node's: the same for its instances only.
    const uint32_t node = item.morph ? static_cast<uint32_t>(scene_.draws[item.draw].node) : 0u;
    const auto [it, added] = ids.ids.try_emplace(BatchIds::Key{item.prim, item.vertices.id, front, groups, lights, node}, ids.next);
    ids.next += added ? 1 : 0;
    return it->second;
}

void ModelRenderer::resize(uint32_t width, uint32_t height) {
    width_ = std::max(1u, width);
    height_ = std::max(1u, height);
    if (splats_) {
        splats_->resize(width_, height_);
    }
}

// drawEnvironmentMap: u_GGXEnvSampler at LOD u_EnvBlurNormalized * (u_MipCount - 1). `pass` is the pass of the target's
// format; every one but the direct path's writes linear colour (plan F6 Task 7: drawEnvironmentMap(...,
// ["LINEAR_OUTPUT 1"])).
Result<void> ModelRenderer::drawBackground(ICommandList& cmd, const Frame& f, BackgroundPass& pass) {
    const bool linear = &pass != &background_;
    BackgroundParams bp;
    bp.viewProj = f.params.proj * f.params.view;
    bp.envRotation = f.envRotation;
    bp.exposure = f.params.exposure;
    bp.intensity = f.iblIntensity;
    bp.lod = f.params.backgroundBlur * float(specularMips_ - 1);
    bp.gammaEncode = f.params.gammaEncode && !linear;
    bp.tonemap = f.params.tonemap;
    bp.linearOutput = linear;
    return pass.record(dev_, cmd, bp, std::get<TextureHandle>(frameResources_.at("specularEnvTexture")),
                       std::get<SamplerHandle>(frameResources_.at("envSampler")));
}

void ModelRenderer::drawPrepared(ICommandList& cmd, std::span<const PreparedDraw> items) const {
    for (const PreparedDraw& p : items) {
        cmd.setPipeline(p.pipeline->handle);
        if (p.frame) {
            cmd.setBindGroup(0, p.frame);
        }
        if (p.lights) {
            cmd.setBindGroup(1, p.lights);
        }
        if (p.material) {
            cmd.setBindGroup(2, p.material);
        }
        if (p.draw) {
            cmd.setBindGroup(3, p.draw);
        }
        drawGeometry(cmd, *p.item);
    }
}

Result<FgTexture> ModelRenderer::addAmbientOcclusion(FrameGraph& graph, const std::shared_ptr<Frame>& frame,
                                                     const BufferBinding& frameCb) {
    std::map<const Pipeline*, BindGroupHandle> frameGroups;
    const auto add = [&](const DrawItem& it) -> Result<void> {
        if (!it.prim->triangles || it.material->alphaMode == asset::AlphaMode::Blend) {
            return {};
        }
        auto p = shadowPipeline(it, true);
        if (!p) {
            return std::unexpected(p.error());
        }
        if (!frameGroups.contains(*p)) {
            auto g = group(**p, 0, {{"Frame", frameCb}});
            if (!g) {
                return std::unexpected(g.error());
            }
            frameGroups[*p] = *g;
            if (*g) {
                frame->groups.push_back(*g);
            }
        }
        auto mg = materialGroup(**p, it, shadowMaterialGroups_);
        if (!mg) {
            return std::unexpected(mg.error());
        }
        auto dg = it.instances > 1 ? instancedGroup(**p, it, mainInstances_, *frame) : drawGroup(**p, it, shadowDrawGroups_);
        if (!dg) {
            return std::unexpected(dg.error());
        }
        frame->depthOnly.push_back({*p, frameGroups[*p], {}, *mg, *dg, &it});
        return {};
    };
    for (const std::vector<DrawItem>* items : {&frame->opaqueDraws, &frame->transmissiveItems}) {
        for (const DrawItem& it : *items) {
            if (auto r = add(it); !r) {
                return std::unexpected(r.error());
            }
        }
    }
    if (frame->depthOnly.empty()) {
        return FgTexture{};
    }
    if (!ssao_) {
        auto s = SsaoPass::create(dev_, shaderDir_);
        if (!s) {
            return std::unexpected(s.error());
        }
        ssao_ = std::move(*s);
    }
    TextureDesc td;
    td.width = width_;
    td.height = height_;
    td.format = Format::D32_FLOAT;
    td.usage = TextureUsage::DepthStencil | TextureUsage::Sampled;
    const FgTexture depth = graph.create("ssao depth", td);
    graph
        .raster("ssao.depth",
                [this, frame](FgContext& c) -> Result<void> {
                    c.cmd().setViewport({0.0f, 0.0f, float(width_), float(height_), 0.0f, 1.0f});
                    c.cmd().setScissor({0, 0, width_, height_});
                    drawPrepared(c.cmd(), frame->depthOnly);
                    return {};
                })
        .depth(depth, FgLoad::Clear, 1.0f);
    return ssao_->addPasses(graph, depth, {width_, height_}, frame->params, frame->params.aoRadius, frame->params.aoIntensity);
}

Result<void> ModelRenderer::addPasses(FrameGraph& graph, FgTexture color, const FrameParams& output) {
    if (width_ == 0) {
        return std::unexpected(Error{2, "glTF passes: addPasses before resize"});
    }
    const auto f = std::make_shared<Frame>(dev_, output, FgSize{width_, height_});
    const FrameParams& frame = f->params;
    motionTexture_ = opaqueColor_ = ambientOcclusion_ = {};
    DrawLists& lists = f->lists;
    lists = buildDrawLists(scene_, model_, *gpu_, frame.cameraPosition);
    // Plan F4 Task 4: CPU-deformed primitives draw their own stream 0 with the SKIN0 MORPH0 pipeline; skinned / morphed
    // primitives sort by their animated bounds' centre.
    bool resort = false;
    for (std::vector<DrawItem>* l : {&lists.opaque, &lists.blend}) {
        for (DrawItem& it : *l) {
            const DrawResources& r = drawRes_.at({it.draw, it.primitive});
            // Plan F5 Task 4: the draw's permutation flags from its key (permutationFor: SKIN / MORPH off the CPU path).
            it.skinned = (r.key.groups & FG_SKIN) != 0;
            it.morph = (r.key.groups & FG_MORPH) != 0;
            it.groups = r.key.groups; // plan F6 Task 3: UNLIT (and later LAYER / TRANS) too
            if (r.cpuVertices) {
                it.vertices = r.cpuVertices;
            }
            if (r.animatedBounds) {
                if (auto sp = drawSpheres_.find({it.draw, it.primitive}); sp != drawSpheres_.end()) {
                    const scene::Vec3 dv = scene::sub(sp->second.first, frame.cameraPosition);
                    it.distance = std::sqrt(scene::dot(dv, dv));
                    resort = true;
                }
            }
        }
    }
    if (resort) {
        std::stable_sort(lists.opaque.begin(), lists.opaque.end(),
                         [](const DrawItem& a, const DrawItem& b) { return a.distance < b.distance; });
        std::stable_sort(lists.blend.begin(), lists.blend.end(),
                         [](const DrawItem& a, const DrawItem& b) { return a.distance > b.distance; });
    }

    FrameCB fcb{};
    copyMat(fcb.viewProj, frame.proj * frame.view);
    // u_EnvRotation: gl-matrix rotateY(identity, rotation) (renderer.js applyEnvironmentMap), upper 3x3 used.
    scene::Mat4& envRotation = f->envRotation;
    const asset::ImageBasedLight* light =
        environment_.assetLight >= 0 ? &model_.imageBasedLights.at(static_cast<size_t>(environment_.assetLight)) : nullptr;
    f->iblIntensity = light ? frame.intensity * light->intensity : frame.intensity;
    if (light) {
        envRotation = assetRotation(*light);
    } else {
        envRotation = scene::Mat4::identity();
        const float rad = frame.rotationDeg / 180.0f * 3.14159265358979323846f;
        const float c = std::cos(rad), sn = std::sin(rad);
        envRotation.at(0, 0) = c;
        envRotation.at(2, 0) = -sn;
        envRotation.at(0, 2) = sn;
        envRotation.at(2, 2) = c;
    }
    copyMat(fcb.envRotation, envRotation);
    fcb.cameraPosition[0] = frame.cameraPosition[0];
    fcb.cameraPosition[1] = frame.cameraPosition[1];
    fcb.cameraPosition[2] = frame.cameraPosition[2];
    fcb.cameraPosition[3] = 1.0f;
    fcb.iblParams[0] = frame.exposure;
    fcb.iblParams[1] = f->iblIntensity;
    fcb.iblParams[2] = static_cast<float>(specularMips_);
    if (frame.shDiffuse || light) {
        if (!shIrradiance_) { // of this environment, once
            if (environment_.source == "builtin") {
                const auto& env = builtinIbl().specular; // level 0 = the environment itself
                shIrradiance_ = projectIrradiance(env.size, env.levels[0]);
            } else {
                auto sh = irradianceOf(environment_.source, environment_.params.textureSize);
                if (!sh) {
                    return std::unexpected(sh.error());
                }
                shIrradiance_ = *sh;
            }
        }
        std::memcpy(fcb.shIrradiance, shIrradiance_->data(), sizeof(fcb.shIrradiance));
        fcb.featureFlags[0] |= 1u; // bindings.hlsli FEATURE_SH_IRRADIANCE
    }
    fcb.frameFlags[0] = frame.gammaEncode ? 1u : 0u;
    fcb.frameFlags[1] = frame.tonemap;
    fcb.frameFlags[3] = frame.linearOutput ? 1u : 0u;
    const Format mainFormat = frame.linearOutput ? Format::RGBA16_FLOAT : colorFormat_;
    if (frame.linearOutput) {
        if (frame.environmentBackground && !hdrBackgroundReady_) {
            if (auto r = hdrBackground_.init(dev_, shaderDir_, mainFormat, Format::D32_FLOAT); !r) {
                return r;
            }
            hdrBackgroundReady_ = true;
        }
        if (splats_) {
            if (auto r = splats_->prepareLinearOutput(); !r) {
                return r;
            }
        }
    }
    const BufferBinding frameCb = dev_.allocTransient(sizeof(fcb), 256);
    if (!frameCb.buffer) {
        return std::unexpected(Error{2, "glTF passes: allocTransient failed"});
    }
    std::memcpy(frameCb.cpu, &fcb, sizeof(fcb));
    std::map<std::string, Resource> frameRes = frameResources_;
    frameRes["Frame"] = frameCb;

    // Punctual lights and shadows (plan F3 Task 7): the per-object light count of this frame, the shadow tiles.
    const LightingSettings& lighting = frame.lighting;
    uint32_t maxLights = lighting.punctual ? std::min(lighting.maxLights, tierMaxLights_) : 0u;
    if (lighting.punctual && lighting.maxLights > tierMaxLights_ && !maxLightsWarned_) {
        ENG_LOG_WARN("r.Lighting.MaxLights {}: this tier ({}) draws at most {} lights per object", lighting.maxLights,
                     tier_, tierMaxLights_);
        maxLightsWarned_ = true;
    }
    const bool clustered = lighting.clustered && clusterStorage_ && maxLights > 0; // plan F8 Task 8
    // Camera basis from the view matrix (lookAt rows: s, u, -f).
    const scene::Vec3 forward{-frame.view.at(2, 0), -frame.view.at(2, 1), -frame.view.at(2, 2)};
    ShadowPlan& plan = f->plan;
    if (maxLights > 0 && lighting.shadows) {
        ShadowCamera sc;
        sc.position = frame.cameraPosition;
        sc.forward = forward;
        sc.up = {frame.view.at(1, 0), frame.view.at(1, 1), frame.view.at(1, 2)};
        sc.yfov = frame.yfov;
        sc.aspect = frame.aspect;
        sc.znear = frame.znear;
        sc.zfar = frame.zfar;
        plan = planShadows(lights_, lighting, sc, sceneBounds_, std::min(8192u, std::max(16u, dev_.caps().maxTexture2D)));
        if (plan.truncated && !truncatedWarned_) {
            ENG_LOG_WARN("glTF passes: more shadow tiles than {}; some lights cast no shadow", kMaxShadowTiles);
            truncatedWarned_ = true;
        }
        if (plan.pointShadowLights < plan.pointShadowCandidates && !pointBudgetLogged_) { // plan F5 Task 5
            ENG_LOG_INFO("glTF passes: r.Shadow.MaxPointLights {}: {} of {} point lights cast shadows (the brightest at "
                         "the camera); the others light without a shadow",
                         lighting.maxPointShadows, plan.pointShadowLights, plan.pointShadowCandidates);
            pointBudgetLogged_ = true;
        }
    }
    lastShadowTiles_ = static_cast<uint32_t>(plan.tiles.size());
    lastShadowTilesDrawn_ = 0;
    lastShadowDraws_ = 0;
    // Shadows cbuffer (per frame) and one Lights cbuffer per distinct per-object light selection.
    const BufferBinding shadowsCb = dev_.allocTransient(sizeof(ShadowsCB), 256);
    if (!shadowsCb.buffer) {
        return std::unexpected(Error{2, "glTF passes: allocTransient failed (shadows)"});
    }
    {
        auto* sh = reinterpret_cast<ShadowsCB*>(shadowsCb.cpu);
        std::memset(sh, 0, sizeof(ShadowsCB));
        for (size_t t = 0; t < plan.tiles.size(); ++t) {
            copyMat(sh->matrices[t], plan.tiles[t].viewProj);
            std::memcpy(sh->rects[t], plan.tiles[t].rect.data(), 16);
            std::memcpy(sh->params[t], plan.tiles[t].params.data(), 16);
        }
    }
    LightsHeader header{};
    header.lightInfo[1] = lighting.specular ? 1u : 0u;
    header.lightInfo[2] = lighting.pcf ? 1u : 0u;
    header.shadowInfo[0] = 1.0f; // normal offset (texels)
    header.shadowInfo[1] = 1.5f; // depth bias (texels)
    header.shadowInfo[2] = plan.atlasSize ? 1.0f / float(plan.atlasSize) : 1.0f;
    header.shadowInfo[3] = header.shadowInfo[2];
    header.viewForward[0] = forward[0];
    header.viewForward[1] = forward[1];
    header.viewForward[2] = forward[2];
    // Plan F8 Task 8: with clusters every draw has the same light group, whose lists hang on the pixel's cell. The buffers
    // exist with forward lighting too: the shaders declare them.
    clusters_ = {};
    std::vector<uint32_t> listed; // indices into lights_
    if (tierIndex_ > 0) {
        std::vector<float> packed;
        if (clustered) {
            std::vector<SceneLight> sceneList;
            for (uint32_t i = 0; i < lights_.size(); ++i) {
                if (lights_[i].enabled && lights_[i].visible) {
                    listed.push_back(i);
                }
            }
            if (listed.size() > kMaxClusteredLights) {
                if (!clusterLimitWarned_) {
                    ENG_LOG_WARN("glTF passes: {} lights: only the first {} are drawn", listed.size(), kMaxClusteredLights);
                    clusterLimitWarned_ = true;
                }
                listed.resize(kMaxClusteredLights);
            }
            packed.resize(listed.size() * 16);
            for (size_t k = 0; k < listed.size(); ++k) {
                sceneList.push_back(lights_[listed[k]]);
                packLight(lights_[listed[k]], listed[k] < plan.perLight.size() ? plan.perLight[listed[k]] : LightShadow{}, &packed[k * 16]);
            }
            const ClusterView cv{frame.view.m, f->unjitteredProj.m, frame.znear, frame.zfar, {width_, height_}};
            buildClusters(cv, sceneList, maxLights, clusters_);
            const ClusterSlices slices = clusterSlices(cv);
            fcb.featureFlags[0] |= 4u; // bindings.hlsli FEATURE_CLUSTERED
            fcb.clusterScale[0] = float(width_) / float(kClusterX);
            fcb.clusterScale[1] = float(height_) / float(kClusterY);
            fcb.clusterScale[2] = slices.scale;
            fcb.clusterScale[3] = slices.bias;
            const uint32_t dim[4] = {kClusterX, kClusterY, kClusterZ, static_cast<uint32_t>(listed.size())};
            std::memcpy(fcb.clusterDim, dim, sizeof(dim));
            std::memcpy(frameCb.cpu, &fcb, sizeof(fcb));
        }
        if (auto r = clusterLights_.write(dev_, std::as_bytes(std::span(packed)), BufferUsage::Storage, "cluster lights"); !r) {
            return r;
        }
        if (auto r = clusterCells_.write(dev_, std::as_bytes(std::span(clusters_.cells)), BufferUsage::Storage, "cluster cells"); !r) {
            return r;
        }
        if (auto r = clusterIndices_.write(dev_, std::as_bytes(std::span(clusters_.indices)), BufferUsage::Storage, "cluster light indices"); !r) {
            return r;
        }
    }
    std::vector<std::vector<uint32_t>> selections;
    std::vector<BufferBinding> lightsCbs;
    const auto selectionOf = [&](const DrawItem& it) -> Result<size_t> {
        std::vector<uint32_t> sel;
        if (clustered) {
            if (!selections.empty()) {
                return size_t{0};
            }
            sel = listed;
        } else if (maxLights > 0) {
            auto sp = drawSpheres_.find({it.draw, it.primitive});
            const scene::Vec3 c = sp != drawSpheres_.end() ? sp->second.first : scene::Vec3{0, 0, 0};
            const float r = sp != drawSpheres_.end() ? sp->second.second : 0.0f;
            sel = selectLights(lights_, maxLights, c, r);
        }
        for (size_t i = 0; i < selections.size(); ++i) {
            if (selections[i] == sel) {
                return i;
            }
        }
        const size_t bytes = lightsCBSize(tierMaxLights_);
        const BufferBinding cb = dev_.allocTransient(bytes, 256);
        if (!cb.buffer) {
            return std::unexpected(Error{2, "glTF passes: allocTransient failed (lights)"});
        }
        packLights(lights_, plan.perLight, sel, header, tierMaxLights_, cb.cpu);
        selections.push_back(std::move(sel));
        lightsCbs.push_back(cb);
        return selections.size() - 1;
    };

    // Plan F6 Task 7: transmissive draws leave the opaque / blend lists (never in the transmission copy; drawn after the
    // opaque draws, back to front). The shadow pass above still takes them as casters by alpha mode, as before.
    std::vector<DrawItem>&mainOpaque = f->mainOpaque, &mainBlend = f->mainBlend, &transmissiveItems = f->transmissiveItems;
    mainOpaque.reserve(lists.opaque.size());
    mainBlend.reserve(lists.blend.size());
    for (const DrawItem& it : lists.opaque) {
        (transmissive(it) ? transmissiveItems : mainOpaque).push_back(it);
    }
    for (const DrawItem& it : lists.blend) {
        (transmissive(it) ? transmissiveItems : mainBlend).push_back(it);
    }
    std::stable_sort(transmissiveItems.begin(), transmissiveItems.end(),
                     [](const DrawItem& a, const DrawItem& b) { return a.distance > b.distance; });
    const bool transmissionPass = !transmissiveItems.empty();
    TransmissionSettings tset;
    if (transmissionPass) {
        const RenderCVars& rc = renderCVars();
        tset = transmissionSettings(rc.transmissionQuality->getInt(), rc.referenceMode->getBool(), tierIndex_);
    }
    FgSize splatCopy; // plan F8 Task 11
    if (splats_) { // plan F6b Task 3
        if (transmissionPass && renderCVars().transmissionSplats->getBool()) {
            splatCopy = {tset.size, tset.size};
        }
        SplatCamera sc;
        sc.view = frame.view;
        sc.proj = frame.proj;
        sc.position = frame.cameraPosition;
        sc.width = float(width_);
        sc.height = float(height_);
        sc.znear = frame.znear;
        sc.orthographic = frame.proj.at(3, 3) == 1.0f;
        if (auto r = splats_->prepare(sc, mainBlend, splatCopy); !r) {
            return r;
        }
    }
    transmissionPass_ = transmissionPass;
    transmissionStart_ = std::chrono::steady_clock::now();
    if (transmissionPass) {
        if (auto r = transmission_.ensure(dev_, tset); !r) {
            return r;
        }
        if (frame.environmentBackground && !transmissionBackgroundReady_) {
            if (auto r = transmissionBackground_.init(dev_, shaderDir_, Format::RGBA8_UNORM, Format::D32_FLOAT); !r) {
                return r;
            }
            transmissionBackgroundReady_ = true;
        }
    }
    // Frame cbuffers: the main pass (frameFlags.z = the transmission target when the pass runs) and the transmission
    // copy (LINEAR_OUTPUT: frameFlags.w = 1, no target).
    std::map<std::string, Resource> copyFrameRes;
    if (transmissionPass) {
        FrameCB ccb = fcb;
        ccb.frameFlags[2] = 0u;
        ccb.frameFlags[3] = 1u;
        ccb.clusterScale[0] = float(tset.size) / float(kClusterX);
        ccb.clusterScale[1] = float(tset.size) / float(kClusterY);
        const BufferBinding copyCb = dev_.allocTransient(sizeof(ccb), 256);
        if (!copyCb.buffer) {
            return std::unexpected(Error{2, "glTF passes: allocTransient failed (transmission frame)"});
        }
        std::memcpy(copyCb.cpu, &ccb, sizeof(ccb));
        copyFrameRes = frameResources_;
        copyFrameRes["Frame"] = copyCb;
        auto* main = reinterpret_cast<FrameCB*>(frameCb.cpu);
        main->frameFlags[2] = transmissionFrameFlags(tset);
    }

    // Pass 0 = the main pass, 1 = the transmission copy (plan F6 Task 7): frame and light groups differ per pass (the
    // copy's Frame cbuffer, and its space-1 group never binds the target it renders into).
    enum : int { kMainPass = 0, kCopyPass = 1 };
    std::map<std::pair<const Pipeline*, int>, BindGroupHandle> frameGroups;
    std::map<std::tuple<const Pipeline*, size_t, int>, BindGroupHandle> lightGroups;
    // Null: no tile (atlas), no caster that transmits light (opaqueAtlas). Made before the space-1 groups that hold them.
    FgTexture atlas, opaqueAtlas;
    if (!plan.tiles.empty()) {
        auto a = addShadowPass(graph, f, lighting.shadowCache, false);
        if (!a) {
            return std::unexpected(a.error());
        }
        atlas = *a;
        // The light that passes through an object is not shadowed by the object itself (lights.hlsli lightVisibility
        // opaqueOnly). Without a caster that transmits, the two atlases would be equal: one is drawn and read for both.
        if (std::any_of(lists.opaque.begin(), lists.opaque.end(),
                        [this](const DrawItem& it) { return it.prim->triangles && transmitsLight(it); })) {
            auto o = addShadowPass(graph, f, lighting.shadowCache, true);
            if (!o) {
                return std::unexpected(o.error());
            }
            opaqueAtlas = *o;
            lastShadowTiles_ *= 2;
        }
    }
    // Plan F8 Task 7: neighbours in the sorted opaque list that differ in nothing but their matrices become one draw. BLEND
    // and transmissive draws stay single (their order counts), and so does diffuse transmission, whose pixel shader reads
    // the scale of Object.world.
    {
        const bool instancing = vertexStorage_ && renderCVars().instancing->getBool();
        BatchIds ids;
        std::vector<uint64_t> keys;
        keys.reserve(mainOpaque.size());
        for (const DrawItem& it : mainOpaque) {
            size_t lights = 0;
            if (instancing) {
                auto sel = selectionOf(it);
                if (!sel) {
                    return std::unexpected(sel.error());
                }
                lights = *sel;
            }
            const bool ownScale = (it.groups & FG_TRANSMISSION_VOLUME) != 0 &&
                                  (it.material->ext.extFlags[0] & kExtDiffuseTransmission) != 0;
            keys.push_back(batchKey(ids, it, instancing && !ownScale, it.flipWinding, it.groups, lights));
        }
        f->opaqueBatches = buildInstanceBatches(mainOpaque, [&](const DrawItem& it) { return keys[size_t(&it - mainOpaque.data())]; });
        mainInstances_.clear();
        f->opaqueDraws.reserve(f->opaqueBatches.size());
        for (const InstanceBatch& b : f->opaqueBatches) {
            DrawItem& it = f->opaqueDraws.emplace_back(mainOpaque[b.firstDraw]);
            if (b.count == 1) {
                continue;
            }
            it.groups |= FG_INSTANCED;
            it.instances = b.count;
            it.instanceDraw = mainInstances_.addDraw(b.firstInstance);
            for (uint32_t i = 0; i < b.count; ++i) {
                const scene::DrawNode& dn = scene_.draws[mainOpaque[b.firstDraw + i].draw];
                mainInstances_.add(dn.world, dn.normalMatrix);
            }
        }
        if (auto r = mainInstances_.upload(dev_); !r) {
            return r;
        }
    }
    if (frame.ssao && tierIndex_ > 0) { // plan F8 Task 10
        auto ao = addAmbientOcclusion(graph, f, frameCb);
        if (!ao) {
            return std::unexpected(ao.error());
        }
        ambientOcclusion_ = *ao;
        if (*ao) { // for the main pass only: the transmission copy has its own cbuffer
            auto* main = reinterpret_cast<FrameCB*>(frameCb.cpu);
            main->featureFlags[0] |= 2u; // bindings.hlsli FEATURE_SSAO
            main->aoScale[0] = 1.0f / float(width_);
            main->aoScale[1] = 1.0f / float(height_);
        }
    }
    const TextureHandle shadowTexture = atlas ? atlas_.texture : noShadowTexture_;
    const TextureHandle opaqueShadowTexture = opaqueAtlas ? opaqueAtlas_.texture : shadowTexture;
    const auto prepare = [&](const std::vector<DrawItem>& in, std::vector<PreparedDraw>& out, int pass,
                             Format color) -> Result<void> {
        for (const DrawItem& it : in) {
            auto p = pipeline(it, color);
            if (!p && it.prim->topology == PrimitiveTopology::PointList) {
                // A device that cannot draw points with these shaders (none of today's backends, plan F11 Task 6): the point
                // primitives are skipped, logged once (never a silent wrong render).
                if (!pointsWarned_) {
                    ENG_LOG_WARN("glTF passes: POINTS primitives are not drawn: {}", p.error().message);
                    pointsWarned_ = true;
                }
                continue;
            }
            if (!p) {
                return std::unexpected(p.error());
            }
            const auto fkey = std::make_pair(*p, pass);
            if (!frameGroups.count(fkey)) {
                auto fg = group(**p, 0, pass == kCopyPass ? copyFrameRes : frameRes);
                if (!fg) {
                    return std::unexpected(fg.error());
                }
                frameGroups[fkey] = *fg;
                if (*fg) {
                    f->groups.push_back(*fg);
                }
            }
            auto sel = selectionOf(it);
            if (!sel) {
                return std::unexpected(sel.error());
            }
            const auto lkey = std::make_tuple(*p, *sel, pass);
            if (!lightGroups.count(lkey)) {
                // Plan F6 Task 7: the TRANS group's transmission target (material_ext.hlsli space1 t4 / s5) in the main
                // pass when the transmission pass ran; else (and always in the copy, which renders into the target) the
                // 1 x 1 white placeholder, which only a transmissive draw would sample.
                const bool target = pass == kMainPass && transmissionPass;
                const std::map<std::string, Resource> res{
                    {"Lights", lightsCbs[*sel]},
                    {"Shadows", shadowsCb},
                    {"shadowAtlas", shadowTexture},
                    {"shadowAtlasOpaque", opaqueShadowTexture}, // TRANS keys (material_ext.hlsli)
                    {"shadowSampler", shadowSampler_},
                    {"clusterLights", clusterLights_.binding()},
                    {"clusterCells", clusterCells_.binding()},
                    {"clusterIndices", clusterIndices_.binding()},
                    {"ssaoTexture", ambientOcclusion_ && pass == kMainPass ? ssao_->texture() : noShadowTexture_},
                    {"transmissionFramebufferTexture", target ? transmission_.target() : noShadowTexture_},
                    {"transmissionFramebufferSampler", target ? transmission_.sampler() : shadowSampler_}};
                auto lg = group(**p, 1, res);
                if (!lg) {
                    return std::unexpected(lg.error());
                }
                lightGroups[lkey] = *lg;
                if (*lg) {
                    f->groups.push_back(*lg);
                }
            }
            auto mg = materialGroup(**p, it, materialGroups_);
            if (!mg) {
                return std::unexpected(mg.error());
            }
            auto dg = it.instances > 1 ? instancedGroup(**p, it, mainInstances_, *f) : drawGroup(**p, it, drawGroups_);
            if (!dg) {
                return std::unexpected(dg.error());
            }
            out.push_back({*p, frameGroups[fkey], lightGroups[lkey], *mg, *dg, &it});
        }
        return {};
    };
    // Plan F10 Task 16: how many pipelines the calls below will make, asked at the first one.
    missingPipelines_ = [&] {
        std::set<PipelineKey> keys;
        const auto add = [&](const std::vector<DrawItem>& items, Format color) {
            for (const DrawItem& it : items) {
                if (const PipelineKey key = pipelineKey(it, color); !pipelines_.contains(key)) {
                    keys.insert(key);
                }
            }
        };
        add(f->opaqueDraws, mainFormat);
        add(transmissiveItems, mainFormat);
        add(mainBlend, mainFormat);
        if (transmissionPass) {
            add(f->opaqueDraws, Format::RGBA8_UNORM);
            if (tset.blendInCopy) {
                add(mainBlend, Format::RGBA8_UNORM);
            }
        }
        return keys.size();
    };
    programsDone_ = programsTotal_ = 0;
    struct EndOfPrograms { // the function above holds references to this frame
        ModelRenderer& r;
        ~EndOfPrograms() { r.missingPipelines_ = nullptr; }
    } endOfPrograms{*this};
    if (transmissionPass) {
        if (auto r = prepare(f->opaqueDraws, f->copyOpaque, kCopyPass, Format::RGBA8_UNORM); !r) {
            return r;
        }
        if (tset.blendInCopy) {
            if (auto r = prepare(mainBlend, f->copyBlend, kCopyPass, Format::RGBA8_UNORM); !r) {
                return r;
            }
        }
    }
    if (auto r = prepare(f->opaqueDraws, f->opaque, kMainPass, mainFormat); !r) {
        return r;
    }
    if (auto r = prepare(transmissiveItems, f->transmissive, kMainPass, mainFormat); !r) {
        return r;
    }
    if (auto r = prepare(mainBlend, f->blend, kMainPass, mainFormat); !r) {
        return r;
    }
    reportProgress(LoadProgress::Stage::Programs, programsTotal_, programsTotal_);

    // The first draw of a prepared blend list, from `next`, that comes after `end` draws of mainBlend: the list may lack
    // skipped items, so a splat run's position counts in mainBlend.
    const auto blendUntil = [&](const std::vector<PreparedDraw>& blend, size_t next, size_t end) {
        while (next < blend.size() && size_t(blend[next].item - mainBlend.data()) < end) {
            ++next;
        }
        return next;
    };
    std::span<const SplatRenderer::Run> splatRuns;
    if (splats_) {
        splatRuns = splats_->runs();
    }
    const auto addSplatSort = [&] {
        if (splats_ && splats_->gpuSort()) {
            graph.raw("splats.sort", [this](FgContext& c) { return splats_->recordSort(c.cmd()); }).sideEffect(); // buffers
        }
    };
    const SplatRenderer::Output splatOutput{frame.gammaEncode, frame.linearOutput, frame.exposure, frame.tonemap};
    FgTexture transmissionTarget;
    const bool splatsInCopy = splatCopy.width > 0 && !splatRuns.empty();
    if (splatsInCopy) {
        addSplatSort();
    }
    if (transmissionPass) {
        const size_t copyBlendFirst = splatsInCopy ? blendUntil(f->copyBlend, 0, splatRuns[0].afterBlend) : f->copyBlend.size();
        // Sample-Renderer clears the target with the canvas clear colour as given (clearFrame); frame.clear is the main
        // target's value (linearised for an sRGB target), so an sRGB main target's value is encoded back.
        std::array<float, 4> clear{frame.clear[0], frame.clear[1], frame.clear[2], frame.clear[3]};
        if (isSrgbFormat(colorFormat_)) {
            for (int k = 0; k < 3; ++k) {
                clear[k] = linearToSrgb(clear[k]);
            }
        }
        // Plan F8 Task 11: as main.<n> and splats.<n> below, into the copy.
        const auto addSplats = [&](FgTexture copy, FgTexture copyDepth) {
            const FgTexture copyLayer = splats_->createLayer(graph, splatCopy);
            size_t next = copyBlendFirst;
            for (size_t i = 0; i < splatRuns.size(); ++i) {
                graph.raw(std::format("transmission.splats.{}", i),
                          [this, run = splatRuns[i], copy, copyDepth, copyLayer, splatCopy, splatOutput](FgContext& c) {
                              auto r = splats_->recordIntoCopy(c, run, copy, copyDepth, copyLayer, splatCopy, splatOutput);
                              transmission_.markRecorded();
                              return r;
                          })
                    .use(copy, FgAccess::Color)
                    .use(copyDepth, FgAccess::Depth)
                    .use(copyLayer, FgAccess::Color)
                    .leaves(copyLayer, ResourceState::ShaderRead);
                const size_t end = i + 1 < splatRuns.size() ? blendUntil(f->copyBlend, next, splatRuns[i + 1].afterBlend) : f->copyBlend.size();
                if (end == next) {
                    continue;
                }
                FgPassBuilder blend = graph.raster(std::format("transmission.blend.{}", i), [this, f, next, end, splatCopy](FgContext& c) -> Result<void> {
                    c.cmd().setViewport({0.0f, 0.0f, float(splatCopy.width), float(splatCopy.height), 0.0f, 1.0f});
                    c.cmd().setScissor({0, 0, splatCopy.width, splatCopy.height});
                    drawPrepared(c.cmd(), std::span(f->copyBlend).subspan(next, end - next));
                    transmission_.markRecorded();
                    return {};
                });
                blend.color(copy, FgLoad::Load).depth(copyDepth, FgLoad::Load);
                for (const FgTexture shadows : {atlas, opaqueAtlas}) {
                    if (shadows) {
                        blend.read(shadows);
                    }
                }
                next = end;
            }
        };
        const FgExecute drawScene = [this, f, copyBlendFirst](FgContext& c) -> Result<void> {
            if (f->params.environmentBackground) {
                if (auto b = drawBackground(c.cmd(), *f, transmissionBackground_); !b) {
                    return b;
                }
            }
            drawPrepared(c.cmd(), f->copyOpaque);
            drawPrepared(c.cmd(), std::span(f->copyBlend).first(copyBlendFirst));
            return {};
        };
        auto t = splatsInCopy ? transmission_.addPasses(graph, clear, {{atlas, opaqueAtlas}}, drawScene, addSplats)
                              : transmission_.addPasses(graph, clear, {{atlas, opaqueAtlas}}, drawScene);
        if (!t) {
            return std::unexpected(t.error());
        }
        transmissionTarget = *t;
    }
    if (!splatsInCopy) {
        addSplatSort();
    }

    TextureDesc dd;
    dd.width = width_;
    dd.height = height_;
    dd.format = Format::D32_FLOAT;
    dd.usage = frame.linearOutput || motion_ ? TextureUsage::DepthStencil | TextureUsage::Sampled : TextureUsage::DepthStencil;
    const FgTexture depth = graph.create("scene depth", dd);
    sceneDepth_ = depth;
    std::array<float, 4> clear{frame.clear[0], frame.clear[1], frame.clear[2], frame.clear[3]};
    if (frame.linearOutput) { // the linear colour that the output shows as frame.clear
        std::array<float, 3> display{clear[0], clear[1], clear[2]};
        if (frame.gammaEncode) {
            for (float& v : display) {
                v = std::pow(v, 2.2f);
            }
        }
        const std::array<float, 3> linear = inverseToneMap(display, static_cast<TonemapOp>(frame.tonemap));
        for (size_t k = 0; k < 3; ++k) {
            clear[k] = linear[k] / std::max(frame.exposure, 1e-4f);
        }
    }
    // main.<n>: the blend draws [first, end), before them the transmissive draws when asked for; main.0 also clears and
    // draws the background and the opaque draws.
    uint32_t mains = 0;
    const auto addMain = [&](bool transmissive, size_t first, size_t end) {
        const bool opening = mains == 0;
        FgPassBuilder main = graph.raster(std::format("main.{}", mains++), [this, f, transmissive, first, end, opening](FgContext& c) -> Result<void> {
            ICommandList& cmd = c.cmd();
            cmd.setViewport({0.0f, 0.0f, float(width_), float(height_), 0.0f, 1.0f});
            cmd.setScissor({0, 0, width_, height_});
            if (opening) {
                if (f->params.environmentBackground) {
                    if (auto r = drawBackground(cmd, *f, f->params.linearOutput ? hdrBackground_ : background_); !r) {
                        return r;
                    }
                }
                drawPrepared(cmd, f->opaque);
            }
            if (transmissive) {
                drawPrepared(cmd, f->transmissive); // plan F6 Task 7
            }
            drawPrepared(cmd, std::span(f->blend).subspan(first, end - first));
            return {};
        });
        const FgLoad load = opening ? FgLoad::Clear : FgLoad::Load;
        main.color(color, load, clear).depth(depth, load, 1.0f);
        for (const FgTexture shadows : {atlas, opaqueAtlas}) {
            if (shadows) {
                main.read(shadows);
            }
        }
        if (transmissionTarget) {
            main.read(transmissionTarget);
        }
        if (ambientOcclusion_) {
            main.read(ambientOcclusion_);
        }
    };
    // Plan F6b Task 3: the blend draws up to each splat run, the run in its own passes, then the rest.
    size_t next = blendUntil(f->blend, 0, splatRuns.empty() ? mainBlend.size() : splatRuns[0].afterBlend);
    if (frame.copyColor && (!f->transmissive.empty() || !f->blend.empty() || !splatRuns.empty())) { // plan F8 Task 4
        addMain(false, 0, 0);
        auto copy = frame.copyColor(color);
        if (!copy) {
            return std::unexpected(copy.error());
        }
        opaqueColor_ = *copy;
        if (!f->transmissive.empty() || next > 0) {
            addMain(true, 0, next);
        }
    } else {
        addMain(true, 0, next);
    }
    const FgTexture layer = splatRuns.empty() ? FgTexture{} : splats_->createLayer(graph);
    for (size_t i = 0; i < splatRuns.size(); ++i) {
        graph.raw(std::format("splats.{}", i), [this, run = splatRuns[i], color, depth, layer, splatOutput](FgContext& c) {
                 return splats_->record(c, run, color, depth, layer, splatOutput);
             })
            .use(color, FgAccess::Color)
            .use(depth, FgAccess::Depth)
            .use(layer, FgAccess::Color)
            .leaves(layer, ResourceState::ShaderRead);
        const size_t end = blendUntil(f->blend, next, i + 1 < splatRuns.size() ? splatRuns[i + 1].afterBlend : mainBlend.size());
        if (end != next) {
            addMain(false, next, end);
            next = end;
        }
    }
    return motion_ ? addMotion(graph, f, depth) : Result<void>{};
}

} // namespace eng::renderer
