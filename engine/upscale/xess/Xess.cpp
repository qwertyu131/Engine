// Intel XeSS Super Resolution on D3D12 and Vulkan (plan F9 Task 7). libxess.dll is loaded at run time from the directory of the
// executable. On D3D11 the SDK needs an Intel Arc GPU and another DLL, so that is only a reason. A stub in a build without the
// SDK.
#include "XessApi.h"
#include "upscale/Resolve.h"

#if ENG_UPSCALE_HAS_XESS

#include "core/Log.h"

#include <windows.h>

#include <xess/xess_d3d12.h>

#include <cmath>
#include <format>
#include <map>
#include <mutex>
#include <type_traits>
#include <utility>

namespace eng::upscale::detail {

namespace {

std::filesystem::path g_directory; // setXessDirectory

constexpr const char* kDll = "libxess.dll";

std::filesystem::path executableDirectory() {
    std::wstring name(32768, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size())));
    return std::filesystem::path(name).parent_path();
}

// From any thread. The SDK gives no user pointer, so the messages of every context go to the log.
void logMessage(const char* message, xess_logging_level_t level) {
    if (level >= XESS_LOGGING_LEVEL_ERROR) {
        ENG_LOG_ERROR("XeSS: {}", message ? message : "");
    } else {
        ENG_LOG_WARN("XeSS: {}", message ? message : "");
    }
}

class D3D12Backend final : public XessBackend {
public:
    D3D12Backend(const XessLibrary& library, const rhi::NativeHandles& handles)
        : device_(static_cast<ID3D12Device*>(handles.d3d12Device)), create_(ENG_XESS_FUNCTION(library, xessD3D12CreateContext)),
          init_(ENG_XESS_FUNCTION(library, xessD3D12Init)), execute_(ENG_XESS_FUNCTION(library, xessD3D12Execute)) {}
    bool complete() const { return create_ && init_ && execute_; }

    xess_result_t create(xess_context_handle_t& context) const override { return create_(device_, &context); }
    xess_result_t init(xess_context_handle_t context, const XessInit& i) const override {
        xess_d3d12_init_params_t p{}; // no external heap: the SDK owns its descriptors and memory
        p.outputResolution = {i.output.width, i.output.height};
        p.qualitySetting = i.quality;
        p.initFlags = i.flags;
        return init_(context, &p);
    }
    xess_result_t execute(xess_context_handle_t context, const rhi::ForeignCommands& commands, const XessExecute& e) const override {
        const auto resource = [](const rhi::ForeignTexture& t) { return static_cast<ID3D12Resource*>(t.d3d12); };
        xess_d3d12_execute_params_t p{};
        xessFillCommon(p, e);
        p.pColorTexture = resource(e.color);
        p.pVelocityTexture = resource(e.motion);
        p.pDepthTexture = resource(e.depth);
        p.pResponsivePixelMaskTexture = resource(e.mask);
        p.pOutputTexture = resource(e.output);
        return execute_(context, static_cast<ID3D12GraphicsCommandList*>(commands.d3d12List), &p);
    }

private:
    ID3D12Device* device_;
    decltype(&xessD3D12CreateContext) create_;
    decltype(&xessD3D12Init) init_;
    decltype(&xessD3D12Execute) execute_;
};

// The SDK on one device.
struct Sdk {
    const XessLibrary* library = nullptr;
    std::shared_ptr<const XessBackend> backend;
};

// One context of the SDK. It goes when no command list that used it is in flight.
class Context {
public:
    static std::expected<std::shared_ptr<Context>, std::string> create(const Sdk& sdk) {
        std::shared_ptr<Context> c(new Context(sdk));
        if (const xess_result_t rc = sdk.backend->create(c->handle_); xessFailed(rc) || !c->handle_) {
            c->handle_ = nullptr;
            return std::unexpected(xessResultText(rc));
        }
        sdk.library->setLoggingCallback(c->handle_, XESS_LOGGING_LEVEL_WARNING, logMessage);
        return c;
    }
    ~Context() {
        if (handle_) {
            if (const xess_result_t rc = sdk_.library->destroyContext(handle_); xessFailed(rc)) {
                ENG_LOG_ERROR("XeSS: xessDestroyContext: {}", xessResultText(rc));
            }
        }
    }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    xess_context_handle_t handle() const { return handle_; }

private:
    explicit Context(const Sdk& sdk) : sdk_(sdk) {}

    Sdk sdk_;
    xess_context_handle_t handle_ = nullptr;
};

std::expected<Sdk, std::string> open(rhi::IDevice& device) {
    if (std::string why = reason::unsupportedDevice(Kind::Xess, device.caps()); !why.empty()) {
        return std::unexpected(std::move(why));
    }
    const auto library = XessLibrary::load();
    if (!library) {
        return std::unexpected(library.error());
    }
    const bool vulkan = device.caps().backend == rhi::Backend::Vulkan;
    rhi::IForeignAccess* foreign = device.foreign();
    const rhi::NativeHandles handles = device.nativeHandles();
    if (!foreign || !(vulkan ? handles.vkDevice : handles.d3d12Device)) {
        return std::unexpected(reason::failedToStart(Kind::Xess, "the device has no native access"));
    }
    if (vulkan) {
        if (const std::string missing = foreign->vulkanNeedsMissing(xessVulkanNeeds()->name()); !missing.empty()) {
            // The advice of the first text would be wrong for a GPU that lacks something.
            return std::unexpected(missing == "not requested when the device was created" ? reason::vulkanNeedsMissing(Kind::Xess)
                                                                                         : reason::failedToStart(Kind::Xess, missing));
        }
    }
    Sdk sdk{*library, nullptr};
    if (vulkan) {
        sdk.backend = xessVulkanBackend(**library, handles);
    } else if (auto d3d12 = std::make_shared<D3D12Backend>(**library, handles); d3d12->complete()) {
        sdk.backend = std::move(d3d12);
    }
    if (!sdk.backend) {
        return std::unexpected(reason::failedToStart(Kind::Xess, std::string(kDll) + " lacks a function"));
    }
    return sdk;
}

// The setting of the SDK with the ratio of our quality table: its names moved with XeSS 1.3.
xess_quality_settings_t setting(Quality q) {
    switch (q) {
    case Quality::UltraPerformance: return XESS_QUALITY_SETTING_ULTRA_PERFORMANCE; // 3.0
    case Quality::Performance: return XESS_QUALITY_SETTING_BALANCED;               // 2.0
    case Quality::Balanced: return XESS_QUALITY_SETTING_QUALITY;                   // 1.7
    case Quality::Quality: return XESS_QUALITY_SETTING_ULTRA_QUALITY;              // 1.5
    case Quality::UltraQuality: return XESS_QUALITY_SETTING_ULTRA_QUALITY_PLUS;    // 1.3
    case Quality::Native: return XESS_QUALITY_SETTING_AA;                          // 1.0
    }
    return XESS_QUALITY_SETTING_AA;
}

class XessUpscaler final : public IUpscaler {
public:
    XessUpscaler(rhi::IDevice& device, Sdk sdk, std::shared_ptr<Context> context, const Options& options)
        : foreign_(*device.foreign()), sdk_(std::move(sdk)), signs_(options.signs), context_(std::move(context)) {}
    ~XessUpscaler() override { release(); }

    Kind kind() const override { return Kind::Xess; }

    Result<Size> optimalRenderSize(Quality q, Size output) override {
        if (!output.width || !output.height) {
            return std::unexpected(Error{rhi::kExitUsage, "XeSS: an output without a size"});
        }
        if (auto made = needContext(); !made) {
            return std::unexpected(made.error());
        }
        const xess_2d_t out{output.width, output.height};
        xess_2d_t optimal{}, smallest{}, largest{};
        if (const xess_result_t rc = sdk_.library->getOptimalInputResolution(context_->handle(), &out, setting(q), &optimal,
                                                                             &smallest, &largest);
            xessFailed(rc)) {
            return std::unexpected(failure("the render size", rc));
        }
        return Size{optimal.x, optimal.y};
    }

    Result<void> configure(Quality q, Size output) override {
        if (initialized_ && q == quality_ && output == output_) {
            return {};
        }
        const auto render = optimalRenderSize(q, output);
        if (!render) {
            return std::unexpected(render.error());
        }
        return prepare(q, *render, output, masked_);
    }

    Result<void> record(rhi::ICommandList& cmd, const Frame& f) override {
        if (!initialized_) {
            return std::unexpected(Error{rhi::kExitUsage, "XeSS: record() before configure()"});
        }
        if (f.outputSize != output_ || f.render != render_) {
            return std::unexpected(Error{rhi::kExitUsage, "XeSS: a frame of another size than configure() got"});
        }
        XessExecute e;
        e.jitter = {f.jitterPixels[0] * signs_.jitter, f.jitterPixels[1] * signs_.jitter};
        if (!(std::abs(e.jitter[0]) <= 0.5f && std::abs(e.jitter[1]) <= 0.5f)) {
            return std::unexpected(Error{rhi::kExitUsage, "XeSS: a jitter of more than half a render pixel"});
        }
        const std::pair<rhi::ForeignTexture*, rhi::TextureHandle> textures[] = {
            {&e.color, f.color}, {&e.depth, f.depth}, {&e.motion, f.motion}, {&e.output, f.output}, {&e.mask, f.reactive}};
        for (const auto& [to, handle] : textures) {
            if (to == &e.mask && !handle) {
                continue;
            }
            const auto native = foreign_.texture(handle);
            if (!native) {
                return std::unexpected(native.error());
            }
            *to = *native;
        }
        // Whether there is a mask is a flag of the initialisation, known only from the first frame on.
        if (auto done = prepare(quality_, render_, output_, bool(f.reactive)); !done) {
            return done;
        }
        e.render = f.render;
        e.reset = f.reset || fresh_;
        // uv(current) - uv(previous) to pixels from the current to the previous frame.
        if (const xess_result_t rc = sdk_.library->setVelocityScale(context_->handle(), -float(f.render.width) * signs_.motion,
                                                                    -float(f.render.height) * signs_.motion);
            xessFailed(rc)) {
            return std::unexpected(failure("the scale of the motion", rc));
        }
        const auto done = foreign_.record(cmd, [&](const rhi::ForeignCommands& c) -> Result<void> {
            if (const xess_result_t rc = sdk_.backend->execute(context_->handle(), c, e); xessFailed(rc)) {
                return std::unexpected(failure("the dispatch", rc));
            }
            return {};
        });
        if (done) {
            fresh_ = false;
        }
        return done;
    }

private:
    static Error failure(std::string_view what, xess_result_t rc) {
        return Error{rhi::kExitDeviceLost, std::format("XeSS: {}: {}", what, xessResultText(rc))};
    }

    Result<void> needContext() {
        if (!context_) {
            auto made = Context::create(sdk_);
            if (!made) {
                return std::unexpected(Error{rhi::kExitDeviceLost, reason::failedToStart(Kind::Xess, made.error())});
            }
            context_ = std::move(*made);
        }
        return {};
    }

    // The context for these values; nothing when it is there already. An initialised context is never initialised again: a
    // frame that uses it may be in flight.
    Result<void> prepare(Quality quality, Size render, Size output, bool masked) {
        if (initialized_ && quality == quality_ && output == output_ && masked == masked_) {
            return {};
        }
        if (initialized_) {
            release();
        }
        if (auto made = needContext(); !made) {
            return made;
        }
        XessInit init{output, setting(quality), XESS_INIT_FLAG_ENABLE_AUTOEXPOSURE}; // HDR, depth not inverted, motion of render size
        if (masked) {
            init.flags |= XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK;
        }
        if (const xess_result_t rc = sdk_.backend->init(context_->handle(), init); xessFailed(rc)) {
            release();
            return std::unexpected(Error{rhi::kExitDeviceLost, reason::failedToStart(Kind::Xess, xessResultText(rc))});
        }
        quality_ = quality;
        render_ = render;
        output_ = output;
        masked_ = masked;
        initialized_ = true;
        fresh_ = true;
        return {};
    }

    void release() {
        if (context_) {
            foreign_.defer([context = std::move(context_)]() mutable { context.reset(); });
            context_.reset();
        }
        initialized_ = false;
    }

    rhi::IForeignAccess& foreign_;
    Sdk sdk_;
    TestSigns signs_;
    std::shared_ptr<Context> context_; // without an initialisation it only answers for the render size
    Quality quality_{};
    Size render_, output_;
    bool masked_ = false, initialized_ = false;
    bool fresh_ = true; // no frame was recorded with the context
};

std::string versionText(const xess_version_t& v) {
    return std::format("{}.{}.{}", v.major, v.minor, v.patch);
}

Status probe(rhi::IDevice& device, const Options&) {
    Status s;
    const auto sdk = open(device);
    if (!sdk) {
        s.reason = sdk.error();
        return s;
    }
    // Only a context knows whether the GPU is supported. Nothing is recorded with it, so it can go at once.
    const auto context = Context::create(*sdk);
    if (!context) {
        s.reason = reason::failedToStart(Kind::Xess, context.error());
        return s;
    }
    xess_version_t version{}, xefx{};
    if (const xess_result_t rc = sdk->library->getVersion(&version); xessFailed(rc)) {
        s.reason = reason::failedToStart(Kind::Xess, "its version: " + xessResultText(rc));
        return s;
    }
    // The version of the DLL, which is not that of the SDK release: 3.0.2 comes with 2.0.2.
    s.provider = "XeSS " + versionText(version);
    // On an Intel GPU the SDK runs Intel's own library, else its shaders with DP4a. Not tested: there is no Intel GPU here, and
    // the SDK does not say whether that library uses XMX units (Arc) or not (Iris Xe).
    s.xmx = !xessFailed(sdk->library->getIntelXeFXVersion((*context)->handle(), &xefx)) && (xefx.major || xefx.minor || xefx.patch);
    s.provider += s.xmx ? " with Intel XeFX " + versionText(xefx) : " DP4a";
    s.available = true;
    return s;
}

Result<std::unique_ptr<IUpscaler>> create(rhi::IDevice& device, const Options& options) {
    auto sdk = open(device);
    if (!sdk) {
        return std::unexpected(Error{rhi::kExitUsage, sdk.error()});
    }
    auto context = Context::create(*sdk);
    if (!context) {
        return std::unexpected(Error{rhi::kExitUsage, reason::failedToStart(Kind::Xess, context.error())});
    }
    if (sdk->library->isOptimalDriver((*context)->handle()) == XESS_RESULT_WARNING_OLD_DRIVER) {
        ENG_LOG_WARN("XeSS: a newer driver may give better images or speed (on Vulkan the validation layer can cause this message "
                     "too)");
    }
    return std::make_unique<XessUpscaler>(device, std::move(*sdk), std::move(*context), options);
}

} // namespace

std::expected<const XessLibrary*, std::string> XessLibrary::load() {
    static std::mutex mutex;
    static std::map<std::filesystem::path, XessLibrary> loaded;
    const std::filesystem::path path = (g_directory.empty() ? executableDirectory() : g_directory) / kDll;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec)) {
        return std::unexpected(reason::dllMissing(kDll));
    }
    const std::scoped_lock lock(mutex);
    if (const auto it = loaded.find(path); it != loaded.end()) {
        return &it->second;
    }
    // The full path; imports only from that directory and the system's, never from the current directory.
    const HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) {
        return std::unexpected(reason::failedToStart(Kind::Xess, std::format("{}: Windows error {}", kDll, GetLastError())));
    }
    XessLibrary l;
    l.module_ = module;
    l.getVersion = ENG_XESS_FUNCTION(l, xessGetVersion);
    l.getIntelXeFXVersion = ENG_XESS_FUNCTION(l, xessGetIntelXeFXVersion);
    l.isOptimalDriver = ENG_XESS_FUNCTION(l, xessIsOptimalDriver);
    l.getOptimalInputResolution = ENG_XESS_FUNCTION(l, xessGetOptimalInputResolution);
    l.setVelocityScale = ENG_XESS_FUNCTION(l, xessSetVelocityScale);
    l.setLoggingCallback = ENG_XESS_FUNCTION(l, xessSetLoggingCallback);
    l.destroyContext = ENG_XESS_FUNCTION(l, xessDestroyContext);
    if (!l.getVersion || !l.getIntelXeFXVersion || !l.isOptimalDriver || !l.getOptimalInputResolution || !l.setVelocityScale ||
        !l.setLoggingCallback || !l.destroyContext) {
        FreeLibrary(module);
        return std::unexpected(reason::failedToStart(Kind::Xess, std::string(kDll) + " lacks a function"));
    }
    return &loaded.emplace(path, l).first->second;
}

void* XessLibrary::find(const char* name) const {
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(module_), name));
}

std::string xessResultText(xess_result_t result) {
    switch (result) {
    case XESS_RESULT_SUCCESS: return "success";
    case XESS_RESULT_ERROR_UNSUPPORTED_DEVICE: return "unsupported device";
    case XESS_RESULT_ERROR_UNSUPPORTED_DRIVER: return "unsupported driver";
    case XESS_RESULT_ERROR_UNINITIALIZED: return "not initialized";
    case XESS_RESULT_ERROR_INVALID_ARGUMENT: return "invalid argument";
    case XESS_RESULT_ERROR_DEVICE_OUT_OF_MEMORY: return "out of device memory";
    case XESS_RESULT_ERROR_DEVICE: return "device error";
    case XESS_RESULT_ERROR_NOT_IMPLEMENTED: return "not implemented";
    case XESS_RESULT_ERROR_INVALID_CONTEXT: return "invalid context";
    case XESS_RESULT_ERROR_OPERATION_IN_PROGRESS: return "operation in progress";
    case XESS_RESULT_ERROR_UNSUPPORTED: return "unsupported";
    case XESS_RESULT_ERROR_CANT_LOAD_LIBRARY: return "cannot load a library";
    case XESS_RESULT_ERROR_WRONG_CALL_ORDER: return "wrong call order";
    case XESS_RESULT_ERROR_UNKNOWN: return "unknown error";
    default: return std::format("result {}", static_cast<int>(result));
    }
}

void setXessDirectory(std::filesystem::path directory) {
    g_directory = std::move(directory);
}

Provider xessProvider() {
    return {.kind = Kind::Xess, .probe = probe, .create = create, .vulkanNeeds = xessVulkanNeeds};
}

} // namespace eng::upscale::detail

#else

namespace eng::upscale::detail {

void setXessDirectory(std::filesystem::path) {}

Provider xessProvider() {
    return {
        .kind = Kind::Xess,
        .probe =
            [](rhi::IDevice&, const Options&) {
                Status s;
                s.reason = reason::builtWithout(Kind::Xess);
                return s;
            },
        .create = [](rhi::IDevice&, const Options&) -> Result<std::unique_ptr<IUpscaler>> {
            return std::unexpected(Error{2, reason::builtWithout(Kind::Xess)});
        },
        .vulkanNeeds = xessVulkanNeeds,
    };
}

} // namespace eng::upscale::detail

#endif
