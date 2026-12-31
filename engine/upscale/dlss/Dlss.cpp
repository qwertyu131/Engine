// NVIDIA DLSS super resolution through NGX (plan F9 Task 6): D3D11, D3D12 and Vulkan. A stub in a build without the SDK.
//
// The signs of the jitter and the motion were found by the tests (tests/unit/upscale/test_dlss.cpp).
#include "NgxInstance.h"
#include "upscale/Resolve.h"

#if ENG_UPSCALE_HAS_DLSS
#include "NgxIdentity.h"

#include <format>
#include <system_error>
#include <utility>
#endif

namespace eng::upscale::detail {

#if ENG_UPSCALE_HAS_DLSS

namespace {

constexpr uint32_t kNvidia = 0x10DE;
// Our depth is 0 near .. 1 far, and the motion has render size and no jitter. The alpha of the output is that of the input, also
// without AlphaUpscaling (test_dlss.cpp).
constexpr int kCreateFlags =
    NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;

Error sdkError(const char* what, uint32_t result) {
    return {5, std::format("DLSS: {}: {}", what, ngxError(result))};
}

// r.Upscaler.DLSS.Preset; the other letters of the SDK are deprecated or reserved.
Result<NVSDK_NGX_DLSS_Hint_Render_Preset> presetOf(const std::string& name) {
    if (name == "Default") {
        return NVSDK_NGX_DLSS_Hint_Render_Preset_Default;
    }
    if (name == "J") {
        return NVSDK_NGX_DLSS_Hint_Render_Preset_J;
    }
    if (name == "K") {
        return NVSDK_NGX_DLSS_Hint_Render_Preset_K;
    }
    if (name == "L") {
        return NVSDK_NGX_DLSS_Hint_Render_Preset_L;
    }
    if (name == "M") {
        return NVSDK_NGX_DLSS_Hint_Render_Preset_M;
    }
    return std::unexpected(Error{2, std::format("DLSS: unknown preset \"{}\" (Default, J, K, L, M)", name)});
}

Result<NVSDK_NGX_PerfQuality_Value> modeOf(Quality q) {
    switch (q) {
    case Quality::UltraPerformance: return NVSDK_NGX_PerfQuality_Value_UltraPerformance;
    case Quality::Performance: return NVSDK_NGX_PerfQuality_Value_MaxPerf;
    case Quality::Balanced: return NVSDK_NGX_PerfQuality_Value_Balanced;
    case Quality::Quality: return NVSDK_NGX_PerfQuality_Value_MaxQuality;
    case Quality::Native: return NVSDK_NGX_PerfQuality_Value_DLAA;
    default: return std::unexpected(Error{2, reason::unsupportedQuality(Kind::Dlss, q)});
    }
}

class Dlss final : public IUpscaler {
public:
    Dlss(rhi::IDevice& device, const Options& options, NVSDK_NGX_DLSS_Hint_Render_Preset preset, std::shared_ptr<NgxInstance> ngx,
         NVSDK_NGX_Parameter* query, NVSDK_NGX_Parameter* parameters)
        : device_(device), signs_(options.signs), preset_(preset), ngx_(std::move(ngx)), query_(query), parameters_(parameters) {}
    ~Dlss() override {
        device_.foreign()->defer([ngx = std::move(ngx_), feature = feature_, query = query_, parameters = parameters_]() mutable {
            {
                const std::scoped_lock lock(ngxMutex());
                ngx->release(feature);
                ngx->destroy(parameters);
                ngx->destroy(query);
            }
            ngx.reset(); // the last one shuts NGX down, while the native device lives
        });
    }

    Kind kind() const override { return Kind::Dlss; }

    Result<Size> optimalRenderSize(Quality q, Size output) override {
        const auto mode = modeOf(q);
        if (!mode) {
            return std::unexpected(mode.error());
        }
        Size optimal, most, least;
        float sharpness = 0;
        const std::scoped_lock lock(ngxMutex());
        const NVSDK_NGX_Result r =
            NGX_DLSS_GET_OPTIMAL_SETTINGS(query_, output.width, output.height, *mode, &optimal.width, &optimal.height, &most.width,
                                          &most.height, &least.width, &least.height, &sharpness);
        if (NVSDK_NGX_FAILED(r)) {
            return std::unexpected(sdkError("optimal settings", r));
        }
        if (optimal.width == 0 || optimal.height == 0) {
            return std::unexpected(Error{3, std::format("DLSS does not offer this quality at {} x {}", output.width, output.height)});
        }
        return optimal;
    }

    // The feature is made on the command list of the next record().
    Result<void> configure(Quality q, Size output) override {
        if (configured_ && q == quality_ && output == output_) {
            return {};
        }
        const auto render = optimalRenderSize(q, output);
        if (!render) {
            return std::unexpected(render.error());
        }
        if (feature_) {
            device_.foreign()->defer([ngx = ngx_, feature = std::exchange(feature_, nullptr)] {
                const std::scoped_lock lock(ngxMutex());
                ngx->release(feature);
            });
        }
        configured_ = true;
        quality_ = q;
        output_ = output;
        render_ = *render;
        return {};
    }

    Result<void> record(rhi::ICommandList& cmd, const Frame& frame) override {
        if (!configured_ || !(frame.render == render_) || !(frame.outputSize == output_)) {
            return std::unexpected(Error{2, "DLSS: record() with other sizes than configure()"});
        }
        rhi::IForeignAccess& foreign = *device_.foreign();
        Textures t;
        for (const auto& [to, from] : {std::pair{&t.color, frame.color}, std::pair{&t.depth, frame.depth},
                                       std::pair{&t.motion, frame.motion}, std::pair{&t.output, frame.output}}) {
            const auto native = foreign.texture(from);
            if (!native) {
                return std::unexpected(native.error());
            }
            *to = *native;
        }
        return foreign.record(cmd, [&](const rhi::ForeignCommands& c) -> Result<void> {
            const std::scoped_lock lock(ngxMutex());
            if (!feature_) {
                if (const NVSDK_NGX_Result r = create(c); NVSDK_NGX_FAILED(r)) {
                    feature_ = nullptr;
                    return std::unexpected(sdkError("create", r));
                }
            }
            if (const NVSDK_NGX_Result r = evaluate(c, t, frame); NVSDK_NGX_FAILED(r)) {
                return std::unexpected(sdkError("evaluate", r));
            }
            return {};
        });
    }

private:
    struct Textures {
        rhi::ForeignTexture color, depth, motion, output;
    };

    NVSDK_NGX_Result create(const rhi::ForeignCommands& c) {
        for (const char* mode :
             {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
              NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
              NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance}) {
            NVSDK_NGX_Parameter_SetUI(parameters_, mode, static_cast<unsigned int>(preset_));
        }
        NVSDK_NGX_DLSS_Create_Params p{};
        p.Feature = {render_.width, render_.height, output_.width, output_.height, *modeOf(quality_)};
        p.InFeatureCreateFlags = kCreateFlags;
        if (c.d3d11Context) {
            return NGX_D3D11_CREATE_DLSS_EXT(static_cast<ID3D11DeviceContext*>(c.d3d11Context), &feature_, parameters_, &p);
        }
        if (c.d3d12List) {
            return NGX_D3D12_CREATE_DLSS_EXT(static_cast<ID3D12GraphicsCommandList*>(c.d3d12List), 1, 1, &feature_, parameters_, &p);
        }
#if defined(ENG_RHI_HAS_VULKAN)
        if (c.vkCommandBuffer) {
            return NGX_VULKAN_CREATE_DLSS_EXT1(static_cast<VkDevice>(device_.nativeHandles().vkDevice),
                                               static_cast<VkCommandBuffer>(c.vkCommandBuffer), 1, 1, &feature_, parameters_, &p);
        }
#endif
        return NVSDK_NGX_Result_FAIL_NotImplemented;
    }

    // The members that the parameters of the three APIs share. What is not set here stays 0: no masks, no exposure texture, no
    // sharpness.
    template <class P>
    P parametersOf(const Frame& f) const {
        P p{};
        p.InJitterOffsetX = f.jitterPixels[0] * signs_.jitter;
        p.InJitterOffsetY = f.jitterPixels[1] * signs_.jitter;
        p.InRenderSubrectDimensions = {render_.width, render_.height};
        p.InReset = f.reset ? 1 : 0;
        p.InMVScaleX = -float(render_.width) * signs_.motion; // ours: uv(current) - uv(previous); NGX: pixels, current to previous
        p.InMVScaleY = -float(render_.height) * signs_.motion;
        return p;
    }

    NVSDK_NGX_Result evaluate(const rhi::ForeignCommands& c, const Textures& t, const Frame& f) {
        if (c.d3d11Context) {
            auto p = parametersOf<NVSDK_NGX_D3D11_DLSS_Eval_Params>(f);
            p.Feature.pInColor = static_cast<ID3D11Resource*>(t.color.d3d11);
            p.Feature.pInOutput = static_cast<ID3D11Resource*>(t.output.d3d11);
            p.pInDepth = static_cast<ID3D11Resource*>(t.depth.d3d11);
            p.pInMotionVectors = static_cast<ID3D11Resource*>(t.motion.d3d11);
            return NGX_D3D11_EVALUATE_DLSS_EXT(static_cast<ID3D11DeviceContext*>(c.d3d11Context), feature_, parameters_, &p);
        }
        if (c.d3d12List) {
            auto p = parametersOf<NVSDK_NGX_D3D12_DLSS_Eval_Params>(f);
            p.Feature.pInColor = static_cast<ID3D12Resource*>(t.color.d3d12);
            p.Feature.pInOutput = static_cast<ID3D12Resource*>(t.output.d3d12);
            p.pInDepth = static_cast<ID3D12Resource*>(t.depth.d3d12);
            p.pInMotionVectors = static_cast<ID3D12Resource*>(t.motion.d3d12);
            return NGX_D3D12_EVALUATE_DLSS_EXT(static_cast<ID3D12GraphicsCommandList*>(c.d3d12List), feature_, parameters_, &p);
        }
#if defined(ENG_RHI_HAS_VULKAN)
        if (c.vkCommandBuffer) {
            const auto resource = [](const rhi::ForeignTexture& x, bool readWrite) {
                const VkImageSubresourceRange range{x.vkAspect, 0, 1, 0, 1};
                return NVSDK_NGX_Create_ImageView_Resource_VK((VkImageView)x.vkView, (VkImage)x.vkImage, range, // NOLINT: handles
                                                              static_cast<VkFormat>(x.vkFormat), x.width, x.height, readWrite);
            };
            // The first evaluation clears the output with vkCmdClearColorImage without a barrier of its own, but ComputeWrite
            // covers the compute stage only: one barrier before NGX, and one after it for the next pass.
            const auto between = [cmd = static_cast<VkCommandBuffer>(c.vkCommandBuffer)](
                                     VkPipelineStageFlags from, VkAccessFlags written, VkPipelineStageFlags to, VkAccessFlags access) {
                const VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, written, access};
                vkCmdPipelineBarrier(cmd, from, to, 0, 1, &barrier, 0, nullptr, 0, nullptr);
            };
            between(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_ACCESS_TRANSFER_WRITE_BIT);
            NVSDK_NGX_Resource_VK color = resource(t.color, false), depth = resource(t.depth, false), motion = resource(t.motion, false),
                                  output = resource(t.output, true);
            auto p = parametersOf<NVSDK_NGX_VK_DLSS_Eval_Params>(f);
            p.Feature.pInColor = &color;
            p.Feature.pInOutput = &output;
            p.pInDepth = &depth;
            p.pInMotionVectors = &motion;
            const NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSS_EXT(static_cast<VkCommandBuffer>(c.vkCommandBuffer), feature_, parameters_, &p);
            between(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                    VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
            return r;
        }
#endif
        return NVSDK_NGX_Result_FAIL_NotImplemented;
    }

    rhi::IDevice& device_;
    TestSigns signs_;
    NVSDK_NGX_DLSS_Hint_Render_Preset preset_;
    std::shared_ptr<NgxInstance> ngx_;
    NVSDK_NGX_Parameter* query_;      // capabilities, for the optimal sizes: the query overwrites Width and Height
    NVSDK_NGX_Parameter* parameters_; // of the feature
    NVSDK_NGX_Handle* feature_ = nullptr;
    bool configured_ = false;
    Quality quality_ = Quality::Quality;
    Size output_, render_;
};

Result<NgxCapabilities> startNgx(rhi::IDevice& device, std::shared_ptr<NgxInstance>& ngx) {
    auto started = NgxInstance::acquire(device);
    if (!started) {
        return std::unexpected(started.error());
    }
    ngx = std::move(*started);
    const std::scoped_lock lock(ngxMutex());
    NVSDK_NGX_Parameter* parameters = nullptr;
    if (const uint32_t r = ngx->capabilities(&parameters); NVSDK_NGX_FAILED(r)) {
        return std::unexpected(Error{3, ngxError(r)});
    }
    int oldDriver = 0, available = 0, result = 0;
    unsigned int major = 0, minor = 0;
    parameters->Get(NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &oldDriver);
    parameters->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &major);
    parameters->Get(NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &minor);
    parameters->Get(NVSDK_NGX_Parameter_SuperSampling_Available, &available);
    parameters->Get(NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &result);
    ngx->destroy(parameters);
    return NgxCapabilities{.oldDriver = oldDriver != 0,
                           .driverMajor = major,
                           .driverMinor = minor,
                           .available = available != 0,
                           .result = static_cast<uint32_t>(result)};
}

// What can be told without NGX.
std::string quickReason(rhi::IDevice& device) {
    const rhi::DeviceCaps& caps = device.caps();
    if (std::string why = reason::unsupportedDevice(Kind::Dlss, caps); !why.empty()) {
        return why;
    }
    std::error_code ignored;
    if (!std::filesystem::exists(ngxDllDirectory() / kNgxDll, ignored)) {
        return reason::dllMissing(kNgxDll);
    }
    if (!device.foreign()) {
        return reason::failedToStart(Kind::Dlss, "the backend has no access for native code");
    }
    const std::string missing = caps.backend == rhi::Backend::Vulkan ? device.foreign()->vulkanNeedsMissing(kDlssNeeds) : std::string();
    if (missing == rhi::kVulkanNeedsNotRequested) {
        return reason::vulkanNeedsMissing(Kind::Dlss);
    }
    if (caps.vendorId != kNvidia) { // before what the GPU lacks: the extensions exist on NVIDIA only
        return reason::dlssGpu();
    }
    // The advice of the first text would be wrong for a GPU or driver that lacks something.
    return missing.empty() ? std::string() : reason::failedToStart(Kind::Dlss, missing);
}

// Why DLSS is off on this device; empty when it is on. NGX is asked once per device: each answer can make the driver contact
// NVIDIA, and after a shutdown it answers less. `ngx`: started when this call asked, so that a caller who needs NGX goes on
// with it instead of a shutdown and a second start.
std::string offReason(rhi::IDevice& device, std::shared_ptr<NgxInstance>& ngx) {
    if (std::string why = quickReason(device); !why.empty()) {
        return why;
    }
    static const char key = 0;
    std::shared_ptr<void>& known = device.foreign()->memory(&key);
    if (!known) {
        known = std::make_shared<std::string>(
            ngxOffReason(device.caps().vendorId, {.requirements = [&] { return ngxRequirements(device); },
                                                  .start = [&] { return startNgx(device, ngx); }}));
    }
    return *std::static_pointer_cast<std::string>(known);
}

Status probe(rhi::IDevice& device, const Options& options) {
    Status s;
    std::shared_ptr<NgxInstance> ngx; // shut down again at the end, unless an upscaler of the device uses it
    s.reason = offReason(device, ngx);
    s.available = s.reason.empty();
    if (s.available) {
        s.provider = std::format("DLSS {} preset {}", ngxDllVersion(), options.dlssPreset);
    }
    return s;
}

Result<std::unique_ptr<IUpscaler>> createDlss(rhi::IDevice& device, const Options& options) {
    const auto preset = presetOf(options.dlssPreset);
    if (!preset) {
        return std::unexpected(preset.error());
    }
    std::shared_ptr<NgxInstance> ngx;
    if (std::string why = offReason(device, ngx); !why.empty()) {
        return std::unexpected(Error{3, std::move(why)});
    }
    if (!ngx) { // the answer is from an earlier call
        auto started = NgxInstance::acquire(device);
        if (!started) {
            return std::unexpected(Error{3, reason::failedToStart(Kind::Dlss, started.error().message)});
        }
        ngx = std::move(*started);
    }
    NVSDK_NGX_Parameter *query = nullptr, *parameters = nullptr;
    {
        const std::scoped_lock lock(ngxMutex());
        uint32_t r = ngx->capabilities(&query);
        if (!NVSDK_NGX_FAILED(r)) {
            r = ngx->allocate(&parameters);
        }
        if (NVSDK_NGX_FAILED(r)) {
            ngx->destroy(query);
            return std::unexpected(sdkError("parameters", r));
        }
    }
    return std::make_unique<Dlss>(device, options, *preset, std::move(ngx), query, parameters);
}

} // namespace

std::string ngxOffReason(uint32_t vendorId, const NgxQuestions& ask) {
    if (vendorId != kNvidia) {
        return reason::dlssGpu();
    }
    const NgxRequirements needs = ask.requirements();
    if (needs.wrongGpu) {
        return reason::dlssGpu();
    }
    // An old driver: the version that is needed comes from the capabilities. No answer: they decide alone.
    if (needs.answered && !needs.supported && !needs.oldDriver) {
        return reason::failedToStart(Kind::Dlss, needs.text);
    }
    const Result<NgxCapabilities> can = ask.start();
    if (!can) {
        return reason::failedToStart(Kind::Dlss, can.error().message);
    }
    if (can->oldDriver || needs.oldDriver) {
        return reason::dlssDriver(can->driverMajor, can->driverMinor);
    }
    if (!can->available) {
        return reason::failedToStart(Kind::Dlss, ngxError(can->result));
    }
    return {};
}

Provider dlssProvider() {
    return {.kind = Kind::Dlss, .probe = probe, .create = createDlss, .vulkanNeeds = dlssVulkanNeeds, .quickReason = quickReason};
}

#else

Provider dlssProvider() {
    return {
        .kind = Kind::Dlss,
        .probe =
            [](rhi::IDevice&, const Options&) {
                Status s;
                s.reason = reason::builtWithout(Kind::Dlss);
                return s;
            },
        .create = [](rhi::IDevice&, const Options&) -> Result<std::unique_ptr<IUpscaler>> {
            return std::unexpected(Error{2, reason::builtWithout(Kind::Dlss)});
        },
        .vulkanNeeds = dlssVulkanNeeds,
    };
}

#endif

} // namespace eng::upscale::detail
