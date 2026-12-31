// The upscaler SDKs in the frame (plan F9 Task 8). See UpscalePass.h.
#include "UpscalePass.h"

#include "RenderSettings.h"
#include "core/Log.h"

#include <algorithm>
#include <utility>

namespace eng::renderer {

using namespace rhi;
using upscale::Kind;
using upscale::Mode;
using upscale::Quality;

namespace {

FgSize fg(upscale::Size s) { return {s.width, s.height}; }
upscale::Size up(FgSize s) { return {s.width, s.height}; }

// The options that the upscaler was made with and that `kind` reads.
bool sameOptions(Kind kind, const upscale::Options& a, const upscale::Options& b) {
    switch (kind) {
    case Kind::Dlss: return a.dlssPreset == b.dlssPreset;
    case Kind::Fsr: return a.fsrVersion == b.fsrVersion && a.sharpness == b.sharpness;
    default: return true;
    }
}

} // namespace

Mode upscalerMode() {
    const RenderCVars& c = renderCVars();
    // Reference mode sets None with the first frame, unless the console says otherwise (applyReferenceMode).
    if (c.referenceMode->getBool() && c.upscalerMode->source() <= CVarSource::Code) {
        return Mode::None;
    }
    return upscale::parseMode(c.upscalerMode->getString()).value_or(Mode::None);
}

Quality upscalerQuality() {
    return upscale::parseQuality(renderCVars().upscalerQuality->getString()).value_or(Quality::Quality);
}

upscale::Options upscalerOptions() {
    const RenderCVars& c = renderCVars();
    upscale::Options o;
    o.dlssPreset = c.upscalerDlssPreset->getString();
    o.fsrVersion = c.upscalerFsrVersion->getString();
    o.sharpness = std::clamp(c.upscalerSharpness->getFloat(), 0.0f, 1.0f);
    return o;
}

std::vector<IVulkanNeeds*> upscalerNeeds(Mode mode, bool prepare) {
    std::vector<IVulkanNeeds*> out;
    for (const upscale::Provider& p : upscale::providers()) {
        if (!prepare && mode != Mode::Auto && mode != static_cast<Mode>(p.kind)) {
            continue;
        }
        if (IVulkanNeeds* const needs = p.vulkanNeeds()) {
            out.push_back(needs);
        }
    }
    return out;
}

// --- UpscalePass --------------------------------------------------------------------------------------

Result<std::unique_ptr<UpscalePass>> UpscalePass::create(IDevice&, std::unique_ptr<upscale::IUpscaler> upscaler) {
    if (!upscaler) {
        return std::unexpected(Error{2, "upscale pass: no upscaler"});
    }
    return std::unique_ptr<UpscalePass>(new UpscalePass(std::move(upscaler)));
}

Result<FgSize> UpscalePass::configure(Quality quality, FgSize output) {
    if (configured_ && configured_->quality == quality && configured_->output == output) {
        return configured_->render;
    }
    configured_.reset();
    const auto size = upscaler_->optimalRenderSize(quality, up(output));
    if (!size) {
        return std::unexpected(size.error());
    }
    if (auto r = upscaler_->configure(quality, up(output)); !r) {
        return std::unexpected(r.error());
    }
    configured_ = {quality, output, fg(*size)};
    masked_ = false; // a new history in any case
    return configured_->render;
}

Result<FgTexture> UpscalePass::addPass(FrameGraph& graph, const UpscalerInputs& in) {
    const bool temporal = !spatial();
    if (!in.color || (temporal && (!in.depth || !in.motion))) {
        return std::unexpected(Error{2, "upscale pass: colour is needed, for a temporal upscaler depth and motion too"});
    }
    TextureDesc td = postTexture(in.outputSize, Format::RGBA16_FLOAT);
    td.usage = td.usage | TextureUsage::Storage | TextureUsage::CopyDst; // Upscaler.h Frame::output
    const FgTexture output = graph.create("upscaled color", td);
    // XeSS makes its context again, without the history, when the mask comes or goes (xess/Xess.cpp). So a scene whose last BLEND
    // draw was hidden goes on with an empty mask; one that never had such a draw pays nothing.
    FgTexture reactive = temporal ? in.reactive : FgTexture{};
    if (!reactive && masked_) {
        reactive = graph.create("no reactive", postTexture(in.renderSize, Format::R8_UNORM));
        graph.raster("no reactive", [](FgContext&) -> Result<void> { return {}; }).color(reactive, FgLoad::Clear, {});
    }
    masked_ = bool(reactive);
    FgPassBuilder pass = graph.raw(std::string("upscale ") + std::string(upscale::kindName(kind())), [this, in, output, reactive, temporal](FgContext& c) -> Result<void> {
        upscale::Frame f;
        f.color = c.texture(in.color);
        if (temporal) {
            f.depth = c.texture(in.depth);
            f.motion = c.texture(in.motion);
        }
        if (reactive) {
            f.reactive = c.texture(reactive);
        }
        f.output = c.texture(output);
        f.jitterPixels = in.jitterPixels;
        f.render = up(in.renderSize);
        f.outputSize = up(in.outputSize);
        f.exposure = in.exposure;
        f.znear = in.znear;
        f.zfar = in.zfar;
        f.yfov = in.yfov;
        f.frameMs = in.frameMs;
        f.infiniteFar = in.infiniteFar;
        f.reset = in.reset || fresh_;
        fresh_ = false;
        if (auto r = upscaler_->record(c.cmd(), f); !r) {
            error_ = r.error().message;
            // The passes after this one read the texture.
            const TextureBarrier toTarget{f.output, ResourceState::ComputeWrite, ResourceState::RenderTarget};
            const TextureBarrier back{f.output, ResourceState::RenderTarget, ResourceState::ComputeWrite};
            RenderPassDesc rp;
            rp.colors.push_back({f.output, LoadOp::Clear, StoreOp::Store, {0.0f, 0.0f, 0.0f, 1.0f}});
            c.cmd().barrier({&toTarget, 1});
            c.cmd().beginRenderPass(rp);
            c.cmd().endRenderPass();
            c.cmd().barrier({&back, 1});
        }
        return {};
    });
    pass.use(in.color, FgAccess::ComputeRead);
    if (temporal) {
        pass.use(in.depth, FgAccess::ComputeRead).use(in.motion, FgAccess::ComputeRead);
    }
    if (reactive) {
        pass.use(reactive, FgAccess::ComputeRead);
    }
    pass.use(output, FgAccess::ComputeWrite);
    return output;
}

// --- UpscalerChoice -----------------------------------------------------------------------------------

UpscalerChoice::UpscalerChoice(IDevice& device) : device_(device), options_(upscalerOptions()) {
    const upscale::StatusSet fixed = upscale::fixedStatus(device);
    for (const Kind k : {Kind::Fsr1, Kind::MetalFx}) {
        probed_[size_t(k)] = fixed[size_t(k)];
        done_[size_t(k)] = true;
    }
    for (const upscale::Provider& p : upscale::providers()) {
        probed_[size_t(p.kind)].reason = upscale::reason::notChecked();
        done_[size_t(p.kind)] = false; // MetalFX has a provider on Apple platforms
    }
}

UpscalerChoice::~UpscalerChoice() = default;

void UpscalerChoice::idle() {
    pass_.reset();
    kind_ = Kind::None;
}

void UpscalerChoice::probe(const upscale::Provider& p) {
    if (!std::exchange(done_[size_t(p.kind)], true)) {
        probed_[size_t(p.kind)] = p.probe(device_, options_);
    }
}

void UpscalerChoice::probeFor(Mode mode) {
    for (const upscale::Provider& p : upscale::providers()) {
        if (mode == Mode::Auto || mode == static_cast<Mode>(p.kind)) {
            probe(p);
        }
    }
}

upscale::StatusSet UpscalerChoice::effective() const {
    upscale::StatusSet set = probed_;
    for (size_t k = 0; k < set.size(); ++k) {
        const std::optional<Failure>& f = failures_[k];
        if (f && set[k].available && (f->always || (f->quality == upscalerQuality() && f->output == output_))) {
            set[k].available = false;
            set[k].reason = f->reason;
        }
    }
    return set;
}

void UpscalerChoice::readOptions() {
    const upscale::Options now = upscalerOptions();
    for (const upscale::Provider& p : upscale::providers()) {
        if (!sameOptions(p.kind, options_, now)) {
            failures_[size_t(p.kind)].reset();
            // Its provider text can depend on them, and whether a GPU has a version of FSR.
            if (probed_[size_t(p.kind)].available || (p.kind == Kind::Fsr && options_.fsrVersion != now.fsrVersion)) {
                done_[size_t(p.kind)] = false;
            }
        }
    }
    options_ = now;
}

const upscale::StatusSet& UpscalerChoice::status() {
    readOptions();
    probeFor(upscalerMode());
    status_ = effective();
    return status_;
}

upscale::StatusSet UpscalerChoice::report(bool probeAll, std::array<bool, 6>& checked) {
    readOptions();
    const Mode mode = upscalerMode();
    for (const upscale::Provider& p : upscale::providers()) {
        const size_t k = size_t(p.kind);
        if (probeAll || !p.quickReason || mode == Mode::Auto || mode == static_cast<Mode>(p.kind)) {
            probe(p);
        } else if (!done_[k]) {
            if (std::string why = p.quickReason(device_); !why.empty()) { // that is final: nothing is left to probe
                probed_[k].reason = std::move(why);
                done_[k] = true;
            }
        }
    }
    return known(checked);
}

upscale::StatusSet UpscalerChoice::known(std::array<bool, 6>& checked) const {
    checked = done_;
    return effective();
}

void UpscalerChoice::logOnce(const std::string& reason) {
    if (std::ranges::find(logged_, reason) == logged_.end()) {
        logged_.push_back(reason);
        ENG_LOG_WARN("r.Upscaler.Mode: {}", reason);
    }
}

void UpscalerChoice::fail(Kind kind, Failure failure) {
    logOnce(failure.reason);
    failures_[size_t(kind)] = std::move(failure);
    pass_.reset();
}

void UpscalerChoice::update(FgSize output) {
    output_ = output;
    quality_ = upscalerQuality();
    const Mode mode = upscalerMode();
    readOptions();
    if (const std::string& text = renderCVars().upscalerMode->getString(); !upscale::parseMode(text)) {
        logOnce("unknown value '" + text + "': None is used");
    }
    if (const std::string& text = renderCVars().upscalerQuality->getString(); !upscale::parseQuality(text)) {
        logOnce("unknown r.Upscaler.Quality '" + text + "': Quality is used");
    }
    probeFor(mode);
    // Each round either ends or turns one upscaler off.
    for (;;) {
        const upscale::Choice choice = upscale::choose(mode, quality_, effective());
        kind_ = choice.kind;
        if (!choice.reason.empty()) {
            logOnce(choice.reason);
        }
        if (kind_ == Kind::None || kind_ == Kind::Fsr1) {
            pass_.reset();
            return;
        }
        if (pass_ && (pass_->kind() != kind_ || !sameOptions(kind_, passOptions_, options_))) {
            pass_.reset();
        }
        if (!pass_) {
            const auto all = upscale::providers();
            const auto provider = std::ranges::find(all, kind_, &upscale::Provider::kind);
            auto made = provider->create(device_, options_);
            if (!made) {
                fail(kind_, {.reason = upscale::reason::failedToRender(kind_, made.error().message)});
                continue;
            }
            auto pass = UpscalePass::create(device_, std::move(*made));
            if (!pass) {
                fail(kind_, {.reason = upscale::reason::failedToRender(kind_, pass.error().message)});
                continue;
            }
            pass_ = std::move(*pass);
            passOptions_ = options_;
            const upscale::Status& used = probed_[size_t(kind_)];
            ENG_LOG_INFO("r.Upscaler.Mode: {} is used{}{}", used.provider, used.fallback.empty() ? "" : "; ", used.fallback);
        }
        if (auto size = pass_->configure(quality_, output); !size) {
            fail(kind_, {.reason = upscale::reason::failedToRender(kind_, size.error().message), .always = false, .quality = quality_,
                         .output = output});
            continue;
        }
        return;
    }
}

void UpscalerChoice::frameDone() {
    if (!pass_) {
        return;
    }
    if (const auto error = pass_->takeError()) {
        fail(kind_, {.reason = upscale::reason::failedToRender(kind_, *error)});
    }
}

void UpscalerChoice::apply(PostSettings& settings) const {
    settings.upscaler = kind_;
    settings.spatial = pass_ && pass_->spatial();
    settings.quality = quality_;
    settings.mipBiasScale = std::clamp(renderCVars().upscalerMipBias->getFloat(), 0.0f, 2.0f);
    settings.sharpness = options_.sharpness;
    if (kind_ != Kind::None) {
        settings.screenPercentage = 100; // not used: the render size is that of the upscaler
    }
}

} // namespace eng::renderer
