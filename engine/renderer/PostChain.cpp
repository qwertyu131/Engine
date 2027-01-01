// The HDR path (plan F8 Task 3). See PostChain.h.
#include "PostChain.h"

#include "Jitter.h"
#include "RenderSettings.h"
#include "UpscalePass.h"
#include "core/Log.h"

#include <algorithm>
#include <set>
#include <string>

namespace eng::renderer {

using namespace rhi;

namespace {

struct TonemapCB { // tonemap_pass.hlsl
    float params[4];
    uint32_t flags[4];
};
struct UpscaleCB { // upscale.hlsl
    uint32_t sizes[4];
    uint32_t mode[4];
};
struct FxaaCB { // fxaa.hlsl
    float size[4];
    uint32_t flags[4];
};
enum : uint32_t { kBilinear = 0, kCatmullRom = 1, kBox = 2, kCopy = 3 };

bool catmullRomFromCVar() {
    const std::string& v = renderCVars().upscaleFilter->getString();
    if (v == "Bilinear") {
        return false;
    }
    if (v != "CatmullRom") {
        static std::set<std::string> warned;
        if (warned.insert(v).second) {
            ENG_LOG_WARN("r.Upscale.Filter '{}' is not CatmullRom | Bilinear; CatmullRom is used", v);
        }
    }
    return true;
}

template <typename T>
std::span<const std::byte> bytes(const T& constants) {
    return std::as_bytes(std::span(&constants, 1));
}

} // namespace

PostSettings resolvePostSettings(const DeviceCaps& caps) {
    const RenderCVars& c = renderCVars();
    const bool t0 = caps.tier == 0;
    PostSettings s;
    s.taa = !t0 && c.taaEnable->getBool();
    s.fxaa = t0 && c.taaEnable->getBool();
    s.taaSamples = static_cast<uint32_t>(std::clamp(c.taaSamples->getInt(), 1, 64));
    s.taaHistoryWeight = std::clamp(c.taaHistoryWeight->getFloat(), 0.0f, 0.98f);
    s.forceHdr = c.hdrForce->getBool();
    s.bloomIntensity = std::clamp(c.bloomIntensity->getFloat(), 0.0f, 1.0f);
    s.bloomQuality = static_cast<uint32_t>(std::clamp(c.bloomQuality->getInt(), 0, t0 ? 1 : 3));
    s.screenPercentage = static_cast<uint32_t>(std::clamp(c.screenPercentage->getInt(), 25, 200));
    s.catmullRom = catmullRomFromCVar() && !t0;
    return s;
}

FgSize renderSize(FgSize output, uint32_t screenPercentage) {
    const auto scaled = [&](uint32_t v) {
        return static_cast<uint32_t>(std::clamp<uint64_t>((uint64_t(v) * screenPercentage + 99) / 100, 1, 16384));
    };
    return {scaled(output.width), scaled(output.height)};
}

Result<std::unique_ptr<PostChain>> PostChain::create(IDevice& device, const std::filesystem::path& shaderDir) {
    std::unique_ptr<PostChain> p(new PostChain(device, shaderDir));
    if (auto r = p->tonemap_.load(shaderDir, "tonemap_pass"); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = p->upscale_.load(shaderDir, "upscale"); !r) {
        return std::unexpected(r.error());
    }
    SamplerDesc sd;
    sd.addressU = sd.addressV = sd.addressW = AddressMode::ClampToEdge;
    auto s = device.createSampler(sd);
    if (!s) {
        return std::unexpected(s.error());
    }
    p->linearClamp_ = *s;
    return p;
}

PostChain::~PostChain() {
    if (linearClamp_) {
        dev_.destroy(linearClamp_);
    }
}

void PostChain::releaseHistory() {
    if (taa_) {
        taa_->releaseHistory();
    }
}

Result<FgTexture> PostChain::addCopy(FrameGraph& graph, FgTexture source, FgSize size, const char* name,
                                     FgTexture target) {
    const UpscaleCB cb{{size.width, size.height, size.width, size.height}, {kCopy, 0, 0, 0}};
    const FgTexture out = target ? target : graph.create(name, postTexture(size, Format::RGBA16_FLOAT));
    if (auto r = upscale_.add(graph, name, out, Format::RGBA16_FLOAT, "Upscale", bytes(cb), {{"sceneColor", source}}); !r) {
        return std::unexpected(r.error());
    }
    return out;
}

Result<void> PostChain::addPart(FrameGraph& graph, FgTexture source, FgTexture target, FgSize size, Format format) {
    const UpscaleCB cb{{size.width, size.height, size.width, size.height}, {kCopy, 0, 0, 0}};
    return upscale_.add(graph, "image part", target, format, "Upscale", bytes(cb), {{"sceneColor", source}}, {}, size);
}

Result<FgTexture> PostChain::addTaa(FrameGraph& graph, const UpscalerInputs& in, float historyWeight) {
    if (!taa_) {
        auto t = TaaPass::create(dev_, shaderDir_);
        if (!t) {
            return std::unexpected(t.error());
        }
        taa_ = std::move(*t);
    }
    return taa_->addPass(graph, in, historyWeight);
}

Result<FgTexture> PostChain::addReactive(FrameGraph& graph, FgTexture opaqueColor, FgTexture finalColor, FgSize size) {
    if (!reactive_) {
        auto r = ReactivePass::create(dev_, shaderDir_);
        if (!r) {
            return std::unexpected(r.error());
        }
        reactive_ = std::move(*r);
    }
    return reactive_->addPass(graph, opaqueColor, finalColor, size);
}

Result<void> PostChain::addFxaa(FrameGraph& graph, FgTexture source, FgTexture target, FgSize size, Format format) {
    if (!fxaa_) {
        auto p = std::make_unique<PostPass>(dev_);
        if (auto r = p->load(shaderDir_, "fxaa"); !r) {
            return r;
        }
        fxaa_ = std::move(p);
    }
    const FxaaCB cb{{1.0f / float(size.width), 1.0f / float(size.height), float(size.width), float(size.height)},
                    {isSrgbFormat(format) ? 0u : 1u, 0, 0, 0}};
    return fxaa_->add(graph, "fxaa", target, format, "Fxaa", bytes(cb), {{"displayColor", source}, {"linearClamp", linearClamp_}});
}

Result<void> PostChain::addPasses(FrameGraph& graph, const UpscalerInputs& in, FgTexture target, Format targetFormat,
                                  const PostSettings& settings, const FrameParams& frame, UpscalePass* upscaler) {
    lastInputs_ = in;
    FgTexture color = in.color;
    if (settings.sdkUpscaler() && !upscaler) {
        return std::unexpected(Error{2, "post chain: an upscaler is set, but there is none"});
    }
    if (settings.temporalUpscaler()) {
        releaseHistory();
        auto t = upscaler->addPass(graph, in);
        if (!t) {
            return std::unexpected(t.error());
        }
        color = *t;
    } else if (settings.taa && in.motion) {
        auto t = addTaa(graph, in, settings.taaHistoryWeight);
        if (!t) {
            return std::unexpected(t.error());
        }
        color = *t;
    } else {
        releaseHistory();
    }
    FgTexture bloomInput; // null: `color` after the scaling
    if (settings.upscaler == upscale::Kind::Fsr1) {
        // EASU works on compressed colours: a one-texel highlight of 1000 becomes 2.7 at 2x, and RCAS makes some spots up to 3.2
        // times as bright. Both are right for the picture, neither for the light that bloom spreads. BloomPass still gets the output
        // size: its taps lie as far apart as after the scaling, and the sampler interpolates between the texels.
        bloomInput = color;
        if (!fsr1_) {
            auto p = Fsr1Pass::create(dev_, shaderDir_);
            if (!p) {
                return std::unexpected(p.error());
            }
            fsr1_ = std::move(*p);
        }
        auto s = fsr1_->addPasses(graph, color, in.renderSize, in.outputSize, in.exposure, settings.sharpness);
        if (!s) {
            return std::unexpected(s.error());
        }
        color = *s;
    } else if (settings.sdkUpscaler() && settings.spatial) {
        bloomInput = color; // it compresses the range too (MTLFXSpatialScalerColorProcessingModeHDR)
        UpscalerInputs scaled = in;
        scaled.color = color;
        auto s = upscaler->addPass(graph, scaled);
        if (!s) {
            return std::unexpected(s.error());
        }
        color = *s;
    } else if (!settings.temporalUpscaler() && in.renderSize != in.outputSize) {
        const bool larger = in.renderSize.width > in.outputSize.width || in.renderSize.height > in.outputSize.height;
        const UpscaleCB cb{{in.renderSize.width, in.renderSize.height, in.outputSize.width, in.outputSize.height},
                           {larger ? kBox : settings.catmullRom ? kCatmullRom : kBilinear, 0, 0, 0}};
        const FgTexture out = graph.create("scene color, output size", postTexture(in.outputSize, Format::RGBA16_FLOAT));
        if (auto r = upscale_.add(graph, "upscale", out, Format::RGBA16_FLOAT, "Upscale", bytes(cb), {{"sceneColor", color}}); !r) {
            return r;
        }
        color = out;
    }
    FgTexture bloom;
    if (const BloomPlan plan = bloomPlan(settings.bloomQuality, in.outputSize); plan.levels > 0) {
        if (!bloom_) {
            auto b = BloomPass::create(dev_, shaderDir_);
            if (!b) {
                return std::unexpected(b.error());
            }
            bloom_ = std::move(*b);
        }
        auto b = bloom_->addPasses(graph, bloomInput ? bloomInput : color, in.outputSize, plan);
        if (!b) {
            return std::unexpected(b.error());
        }
        bloom = *b;
    }
    const TonemapCB cb{{in.exposure, settings.bloomIntensity, 1.0f / float(in.outputSize.width), 1.0f / float(in.outputSize.height)},
                       {frame.gammaEncode ? 1u : 0u, frame.tonemap, bloom ? 1u : 0u, settings.sdkUpscaler() ? 1u : 0u}};
    return tonemap_.add(graph, "tonemap", target, targetFormat, "TonemapPass", bytes(cb),
                        {{"sceneColor", color}, {"bloomColor", bloom ? bloom : color}, {"linearClamp", linearClamp_}});
}

Result<FgSize> addScenePasses(FrameGraph& graph, ModelRenderer& model, std::unique_ptr<PostChain>& post,
                              const std::filesystem::path& shaderDir, FgTexture target, Format targetFormat, FgSize output,
                              const FrameParams& frame, const PostSettings& settings, UpscalePass* upscaler) {
    if (!post && (settings.hdrPath() || settings.fxaa)) {
        auto p = PostChain::create(model.device(), shaderDir);
        if (!p) {
            return std::unexpected(p.error());
        }
        post = std::move(*p);
    }
    // FXAA reads the image that the scene or the tonemap pass would have written into `target`.
    const FgTexture display = settings.fxaa ? graph.create("display color", postTexture(output, targetFormat)) : target;
    const auto finish = [&](FgSize rendered) -> Result<FgSize> {
        if (settings.fxaa) {
            if (auto r = post->addFxaa(graph, display, target, output, targetFormat); !r) {
                return std::unexpected(r.error());
            }
        }
        return rendered;
    };
    if (!settings.hdrPath()) {
        if (post) {
            post->releaseHistory();
        }
        if (auto r = model.setMipBias(0.0f); !r) {
            return std::unexpected(r.error());
        }
        model.resize(output.width, output.height);
        if (auto r = model.addPasses(graph, display, frame); !r) {
            return std::unexpected(r.error());
        }
        return finish(output);
    }
    UpscalerInputs in;
    in.outputSize = output;
    const uint32_t limit = model.device().caps().maxTexture2D; // 8192 on T0; 0 = not known
    if (settings.sdkUpscaler()) {
        if (!upscaler) {
            return std::unexpected(Error{2, "post chain: an upscaler is set, but there is none"});
        }
        const auto size = upscaler->configure(settings.quality, output);
        if (!size) {
            return std::unexpected(size.error());
        }
        in.renderSize = *size;
    } else if (settings.upscaler == upscale::Kind::Fsr1) {
        const upscale::Size size = upscale::renderSize(settings.quality, {output.width, output.height});
        in.renderSize = {size.width, size.height};
    } else {
        in.renderSize = renderSize(output, settings.screenPercentage);
    }
    if (limit != 0) {
        in.renderSize = {std::min(in.renderSize.width, limit), std::min(in.renderSize.height, limit)};
    }
    in.color = graph.create("scene color", postTexture(in.renderSize, Format::RGBA16_FLOAT));
    model.resize(in.renderSize.width, in.renderSize.height);
    FrameParams scene = frame;
    scene.linearOutput = true;
    if (auto r = model.setMipBias(settings.mipBiasScale * upscale::mipBias(settings.upscaler, {in.renderSize.width, in.renderSize.height},
                                                                           {output.width, output.height}, settings.spatial));
        !r) {
        return std::unexpected(r.error());
    }
    if (settings.temporalUpscaler()) {
        const uint32_t length = upscale::jitterPhases(settings.quality);
        scene.jitterPixels = jitterOffset(static_cast<uint32_t>(model.historyFrame() % length), length);
    } else if (settings.taa && settings.taaSamples != 0) {
        const uint32_t length = jitterLength(settings.taaSamples, in.renderSize, output);
        scene.jitterPixels = jitterOffset(static_cast<uint32_t>(model.historyFrame() % length), length);
    }
    if (settings.needsMotion() || settings.opaqueColor) {
        scene.copyColor = [&graph, &post, size = in.renderSize](FgTexture color) {
            return post->addCopy(graph, color, size, "opaque color");
        };
    }
    if (auto r = model.addPasses(graph, in.color, scene); !r) {
        return std::unexpected(r.error());
    }
    in.depth = model.sceneDepth();
    in.motion = model.motion();
    if (settings.needsMotion() && model.opaqueColor()) {
        auto r = post->addReactive(graph, model.opaqueColor(), in.color, in.renderSize);
        if (!r) {
            return std::unexpected(r.error());
        }
        in.reactive = *r;
    }
    in.jitterPixels = scene.jitterPixels;
    in.reset = model.motionReset();
    in.exposure = frame.exposure;
    in.znear = frame.znear;
    in.zfar = frame.zfar;
    in.yfov = frame.yfov;
    in.infiniteFar = frame.infiniteFar;
    in.frameMs = frame.frameMs;
    in.deltaSeconds = in.reset ? 0.0f : frame.deltaSeconds;
    if (auto r = post->addPasses(graph, in, display, targetFormat, settings, frame, upscaler); !r) {
        return std::unexpected(r.error());
    }
    return finish(in.renderSize);
}

} // namespace eng::renderer
