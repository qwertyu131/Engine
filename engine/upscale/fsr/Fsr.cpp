// The AMD FSR SDK on D3D12 and Vulkan (plan F9 Task 5): FSR 3.1 by default, FSR 2.3 or the SDK's own choice by option. The
// DLLs are loaded at run time from the directory of the executable. A stub in a build without the SDK.
#include "FsrApi.h"
#include "upscale/Resolve.h"

#if ENG_UPSCALE_HAS_FSR

#include "core/Log.h"

#include <windows.h>

#include <dx12/ffx_api_dx12.h>

#include <algorithm>
#include <format>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace eng::upscale::detail {

namespace {

std::filesystem::path g_directory; // setFsrDirectory

std::string utf8(const wchar_t* text) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(std::max(n, 1)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), n, nullptr, nullptr);
    out.pop_back(); // the terminator
    return out;
}

std::mutex g_messageMutex;
std::set<std::string> g_messages; // logged since the last context was made

// The SDK gives no user pointer, so the messages of every context go to the log. Its debug checker repeats a message with every
// frame, e.g. the one about a low cameraNear, which a small glTF scene has: each is logged once after a context was made.
void logMessage(uint32_t type, const wchar_t* message) {
    const std::string text = message ? utf8(message) : std::string();
    {
        const std::scoped_lock lock(g_messageMutex);
        if (!g_messages.insert(text).second) {
            return;
        }
    }
    if (type == FFX_API_MESSAGE_TYPE_ERROR) {
        ENG_LOG_ERROR("FSR: {}", text);
    } else {
        ENG_LOG_WARN("FSR: {}", text);
    }
}

std::string resultText(ffxReturnCode_t code) {
    switch (code) {
    case FFX_API_RETURN_ERROR: return "error";
    case FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE: return "unknown description type";
    case FFX_API_RETURN_ERROR_RUNTIME_ERROR: return "runtime error";
    case FFX_API_RETURN_NO_PROVIDER: return "no provider";
    case FFX_API_RETURN_ERROR_MEMORY: return "out of memory";
    case FFX_API_RETURN_ERROR_PARAMETER: return "invalid parameter";
    case FFX_API_RETURN_PROVIDER_NO_SUPPORT_NEW_DESCTYPE: return "description type not supported by this version";
    default: return std::format("result {:#x}", code);
    }
}

std::filesystem::path executableDirectory() {
    std::wstring name(32768, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size())));
    return std::filesystem::path(name).parent_path();
}

// The functions of the loader DLL, or why there are none. A DLL stays loaded until the process ends: a deferred release may
// still need it.
std::expected<const FsrApi*, std::string> loadApi(bool vulkan) {
    static std::mutex mutex;
    static std::map<std::filesystem::path, FsrApi> loaded;
    const std::string loader = vulkan ? "amd_fidelityfx_loader_vk.dll" : "amd_fidelityfx_loader_dx12.dll";
    const std::filesystem::path directory = g_directory.empty() ? executableDirectory() : g_directory;
    // The loader looks for the DLL of the effect itself, but would only say "no provider".
    for (const std::string& dll : {loader, std::string(vulkan ? "amd_fidelityfx_upscaler_vk.dll" : "amd_fidelityfx_upscaler_dx12.dll")}) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(directory / dll, ec)) {
            return std::unexpected(reason::dllMissing(dll));
        }
    }
    const std::filesystem::path path = directory / loader;
    const std::scoped_lock lock(mutex);
    if (const auto it = loaded.find(path); it != loaded.end()) {
        return &it->second;
    }
    // The full path; imports only from that directory and the system's, never from the current directory.
    const HMODULE module = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) {
        return std::unexpected(reason::failedToStart(Kind::Fsr, std::format("{}: Windows error {}", loader, GetLastError())));
    }
    FsrApi api;
    const auto get = [&](auto& function, const char* name) {
        function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(reinterpret_cast<void*>(GetProcAddress(module, name)));
        return function != nullptr;
    };
    if (!get(api.createContext, "ffxCreateContext") || !get(api.destroyContext, "ffxDestroyContext") ||
        !get(api.configure, "ffxConfigure") || !get(api.query, "ffxQuery") || !get(api.dispatch, "ffxDispatch")) {
        FreeLibrary(module);
        return std::unexpected(reason::failedToStart(Kind::Fsr, loader + " lacks a function"));
    }
    return &loaded.emplace(path, api).first->second;
}

class D3D12Backend final : public FsrBackend {
public:
    explicit D3D12Backend(const rhi::NativeHandles& h) {
        desc_.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
        desc_.device = static_cast<ID3D12Device*>(h.d3d12Device);
        IUnknown* queue = nullptr; // ID3D12InfoQueue: only with the debug layer
        if (SUCCEEDED(desc_.device->QueryInterface(__uuidof(ID3D12InfoQueue), reinterpret_cast<void**>(&queue)))) {
            queue->Release();
            validation_ = true;
        }
    }
    ffxCreateContextDescHeader* contextDesc() override { return &desc_.header; }
    void* queryDevice() override { return desc_.device; }
    bool validation() const override { return validation_; }
    FfxApiResource resource(const rhi::ForeignTexture& t, uint32_t state) const override {
        return ffxApiGetResourceDX12(static_cast<ID3D12Resource*>(t.d3d12), state);
    }

private:
    ffxCreateBackendDX12Desc desc_{};
    bool validation_ = false;
};

struct Version {
    uint64_t id = 0;
    std::string name; // "3.1.6"
    std::array<uint32_t, 3> number{};
};

std::array<uint32_t, 3> parseVersion(std::string_view text) {
    std::array<uint32_t, 3> v{};
    size_t part = 0;
    for (const char c : text) {
        if (c == '.') {
            if (++part == v.size()) {
                break;
            }
        } else if (c >= '0' && c <= '9') {
            v[part] = v[part] * 10 + static_cast<uint32_t>(c - '0');
        } else {
            break;
        }
    }
    return v;
}

// One upscaler of the SDK. Everything the create call pointed to lives here until the destroy call.
class Context {
public:
    // `versionId` 0: the choice of the SDK.
    static std::expected<std::shared_ptr<Context>, std::string> create(const FsrApi& api, std::shared_ptr<FsrBackend> backend,
                                                                       uint64_t versionId, Size render, Size output,
                                                                       bool infiniteFar) {
        {
            const std::scoped_lock lock(g_messageMutex);
            g_messages.clear();
        }
        std::shared_ptr<Context> c(new Context(api, std::move(backend)));
        c->override_.header.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION;
        c->override_.header.pNext = c->backend_->contextDesc();
        c->override_.versionId = versionId;
        c->built_.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION;
        c->built_.header.pNext = versionId ? &c->override_.header : c->backend_->contextDesc();
        c->built_.version = FFX_UPSCALER_VERSION;
        ffxCreateContextDescUpscale& d = c->desc_;
        d.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
        d.header.pNext = &c->built_.header;
        d.flags = FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE | FFX_UPSCALE_ENABLE_AUTO_EXPOSURE; // depth is not inverted
        if (infiniteFar) {
            d.flags |= FFX_UPSCALE_ENABLE_DEPTH_INFINITE;
        }
        if (c->backend_->validation()) {
            d.flags |= FFX_UPSCALE_ENABLE_DEBUG_CHECKING;
        }
        d.maxRenderSize = {render.width, render.height};
        d.maxUpscaleSize = {output.width, output.height};
        d.fpMessage = logMessage;
        if (const ffxReturnCode_t rc = api.createContext(&c->context_, &d.header, nullptr); rc != FFX_API_RETURN_OK) {
            c->context_ = nullptr;
            return std::unexpected(resultText(rc));
        }
        return c;
    }
    ~Context() {
        if (context_) {
            if (const ffxReturnCode_t rc = api_.destroyContext(&context_, nullptr); rc != FFX_API_RETURN_OK) {
                ENG_LOG_ERROR("FSR: ffxDestroyContext: {}", resultText(rc));
            }
        }
    }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    ffxContext* handle() { return &context_; }

private:
    Context(const FsrApi& api, std::shared_ptr<FsrBackend> backend) : api_(api), backend_(std::move(backend)) {}

    const FsrApi& api_;
    std::shared_ptr<FsrBackend> backend_;
    ffxOverrideVersion override_{};
    ffxCreateContextDescUpscaleVersion built_{};
    ffxCreateContextDescUpscale desc_{};
    ffxContext context_ = nullptr;
};

// The SDK on one device, with the version that the options ask for.
struct Sdk {
    const FsrApi* api = nullptr;
    std::shared_ptr<FsrBackend> backend;
    uint64_t versionId = 0; // 0: the choice of the SDK
    Version version;        // the one that runs
};

std::expected<Sdk, std::string> open(rhi::IDevice& device, const Options& options) {
    if (std::string why = reason::unsupportedDevice(Kind::Fsr, device.caps()); !why.empty()) {
        return std::unexpected(std::move(why));
    }
    const auto failed = [](std::string_view what) { return std::unexpected(reason::failedToStart(Kind::Fsr, what)); };
    const bool vulkan = device.caps().backend == rhi::Backend::Vulkan;
    const auto api = loadApi(vulkan);
    if (!api) {
        return std::unexpected(api.error());
    }
    rhi::IForeignAccess* foreign = device.foreign();
    const rhi::NativeHandles handles = device.nativeHandles();
    if (!foreign || !(vulkan ? handles.vkDevice : handles.d3d12Device)) {
        return failed("the device has no native access");
    }
    if (vulkan) {
        if (const std::string missing = foreign->vulkanNeedsMissing(fsrVulkanNeeds()->name()); !missing.empty()) {
            // The advice of the first text would be wrong for a GPU that lacks something.
            return std::unexpected(missing == rhi::kVulkanNeedsNotRequested ? reason::vulkanNeedsMissing(Kind::Fsr)
                                                                            : reason::failedToStart(Kind::Fsr, missing));
        }
    }
    Sdk sdk;
    sdk.api = *api;
    sdk.backend = vulkan ? fsrVulkanBackend(handles) : std::make_unique<D3D12Backend>(handles);

    uint64_t count = 0;
    ffxQueryDescGetVersions query{};
    query.header.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS;
    query.createDescType = FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE;
    query.device = sdk.backend->queryDevice();
    query.outputCount = &count;
    // The count alone comes back as 0 (SDK 2.4.0), so ask with room for more versions than the SDK has.
    std::array<uint64_t, 32> ids{};
    std::array<const char*, 32> names{};
    count = ids.size();
    query.versionIds = ids.data();
    query.versionNames = names.data();
    if (const ffxReturnCode_t rc = sdk.api->query(nullptr, &query.header); rc != FFX_API_RETURN_OK) {
        return failed("the versions: " + resultText(rc));
    }
    std::vector<Version> versions;
    for (size_t i = 0; i < std::min<uint64_t>(count, ids.size()); ++i) {
        if (ids[i] && names[i]) {
            versions.push_back({ids[i], names[i], parseVersion(names[i])});
        }
    }

    if (options.fsrVersion == "Auto") {
        // Only a context knows the choice of the SDK. Nothing is recorded with it, so it can go at once.
        const auto probe = Context::create(*sdk.api, sdk.backend, 0, {64, 64}, {64, 64}, false);
        if (!probe) {
            return failed(probe.error());
        }
        ffxQueryGetProviderVersion provider{};
        provider.header.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION;
        const ffxReturnCode_t rc = sdk.api->query((*probe)->handle(), &provider.header);
        if (rc != FFX_API_RETURN_OK || !provider.versionName) {
            return failed("its version: " + resultText(rc));
        }
        sdk.version = {provider.versionId, provider.versionName, parseVersion(provider.versionName)};
        return sdk;
    }
    const bool analytic = options.fsrVersion == "Analytic";
    if (!analytic && options.fsrVersion != "2") {
        return failed(std::format("no version \"{}\": Analytic, Auto or 2", options.fsrVersion));
    }
    const std::array<uint32_t, 2> want = analytic ? std::array{3u, 1u} : std::array{2u, 3u};
    for (const Version& v : versions) {
        if (v.number[0] == want[0] && v.number[1] == want[1] && (!sdk.versionId || v.number > sdk.version.number)) {
            sdk.versionId = v.id;
            sdk.version = v;
        }
    }
    if (!sdk.versionId) {
        return failed(std::format("the SDK offers no FSR {}.{} on this GPU", want[0], want[1]));
    }
    return sdk;
}

std::optional<uint32_t> qualityMode(Quality q) {
    switch (q) {
    case Quality::UltraPerformance: return FFX_UPSCALE_QUALITY_MODE_ULTRA_PERFORMANCE;
    case Quality::Performance: return FFX_UPSCALE_QUALITY_MODE_PERFORMANCE;
    case Quality::Balanced: return FFX_UPSCALE_QUALITY_MODE_BALANCED;
    case Quality::Quality: return FFX_UPSCALE_QUALITY_MODE_QUALITY;
    case Quality::UltraQuality: return std::nullopt; // the SDK has no 1.3x mode, but takes any size up to 3.0x
    case Quality::Native: return FFX_UPSCALE_QUALITY_MODE_NATIVEAA;
    }
    return std::nullopt;
}

class FsrUpscaler final : public IUpscaler {
public:
    FsrUpscaler(rhi::IDevice& device, Sdk sdk, const Options& options)
        : foreign_(*device.foreign()), sdk_(std::move(sdk)), options_(options) {}
    ~FsrUpscaler() override { release(); }

    Kind kind() const override { return Kind::Fsr; }

    Result<Size> optimalRenderSize(Quality q, Size output) override {
        if (!output.width || !output.height) {
            return std::unexpected(Error{rhi::kExitUsage, "FSR: an output without a size"});
        }
        const std::optional<uint32_t> mode = qualityMode(q);
        if (!mode) {
            return renderSize(q, output);
        }
        Size size;
        ffxQueryDescUpscaleGetRenderResolutionFromQualityMode query{};
        query.header.type = FFX_API_QUERY_DESC_TYPE_UPSCALE_GETRENDERRESOLUTIONFROMQUALITYMODE;
        query.displayWidth = output.width;
        query.displayHeight = output.height;
        query.qualityMode = *mode;
        query.pOutRenderWidth = &size.width;
        query.pOutRenderHeight = &size.height;
        if (const ffxReturnCode_t rc = sdk_.api->query(nullptr, &query.header); rc != FFX_API_RETURN_OK) {
            return std::unexpected(failure("the render size", rc));
        }
        return Size{std::max(size.width, 1u), std::max(size.height, 1u)};
    }

    Result<void> configure(Quality q, Size output) override {
        const auto render = optimalRenderSize(q, output);
        if (!render) {
            return std::unexpected(render.error());
        }
        return prepare(*render, output, infiniteFar_);
    }

    Result<void> record(rhi::ICommandList& cmd, const Frame& f) override {
        if (!context_) {
            return std::unexpected(Error{rhi::kExitUsage, "FSR: record() before configure()"});
        }
        if (f.outputSize != output_ || f.render.width > render_.width || f.render.height > render_.height) {
            return std::unexpected(Error{rhi::kExitUsage, "FSR: a frame of another size than configure() got"});
        }
        // The kind of projection is a flag of the context, known only from the first frame on.
        if (auto done = prepare(render_, output_, f.infiniteFar); !done) {
            return done;
        }
        ffxDispatchDescUpscale d{};
        d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        // The guide of the SDK wants at most 0.9 in the mask. It goes through unchanged: ReactivePass (Taa.cpp) has that limit.
        const std::tuple<FfxApiResource*, rhi::TextureHandle, uint32_t> textures[] = {
            {&d.color, f.color, FFX_API_RESOURCE_STATE_COMPUTE_READ},
            {&d.depth, f.depth, FFX_API_RESOURCE_STATE_COMPUTE_READ},
            {&d.motionVectors, f.motion, FFX_API_RESOURCE_STATE_COMPUTE_READ},
            {&d.reactive, f.reactive, FFX_API_RESOURCE_STATE_COMPUTE_READ},
            {&d.output, f.output, FFX_API_RESOURCE_STATE_UNORDERED_ACCESS}};
        for (const auto& [resource, handle, state] : textures) {
            if (resource == &d.reactive && !handle) {
                continue;
            }
            const auto native = foreign_.texture(handle);
            if (!native) {
                return std::unexpected(native.error());
            }
            *resource = sdk_.backend->resource(*native, state);
        }
        d.jitterOffset = {f.jitterPixels[0] * options_.signs.jitter, f.jitterPixels[1] * options_.signs.jitter};
        // uv(current) - uv(previous) to pixels from the current to the previous frame.
        d.motionVectorScale = {-float(f.render.width) * options_.signs.motion, -float(f.render.height) * options_.signs.motion};
        d.renderSize = {f.render.width, f.render.height};
        d.upscaleSize = {f.outputSize.width, f.outputSize.height};
        d.enableSharpening = options_.sharpness > 0.0f;
        d.sharpness = std::clamp(options_.sharpness, 0.0f, 1.0f);
        d.frameTimeDelta = f.frameMs;
        d.preExposure = 1.0f; // our colour has none
        d.reset = f.reset || fresh_;
        d.cameraNear = f.znear;
        d.cameraFar = f.zfar;
        d.cameraFovAngleVertical = f.yfov;
        d.viewSpaceToMetersFactor = 1.0f; // glTF units are metres
        const auto done = foreign_.record(cmd, [&](const rhi::ForeignCommands& c) -> Result<void> {
            d.commandList = c.d3d12List ? c.d3d12List : c.vkCommandBuffer;
            if (const ffxReturnCode_t rc = sdk_.api->dispatch(context_->handle(), &d.header); rc != FFX_API_RETURN_OK) {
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
    static Error failure(std::string_view what, ffxReturnCode_t rc) {
        return Error{rhi::kExitDeviceLost, std::format("FSR: {}: {}", what, resultText(rc))};
    }

    // The context for these values; nothing when it is there already.
    Result<void> prepare(Size render, Size output, bool infiniteFar) {
        if (context_ && render == render_ && output == output_ && infiniteFar == infiniteFar_) {
            return {};
        }
        release();
        auto made = Context::create(*sdk_.api, sdk_.backend, sdk_.versionId, render, output, infiniteFar);
        if (!made) {
            return std::unexpected(Error{rhi::kExitDeviceLost, reason::failedToStart(Kind::Fsr, made.error())});
        }
        context_ = std::move(*made);
        render_ = render;
        output_ = output;
        infiniteFar_ = infiniteFar;
        fresh_ = true;
        return {};
    }

    void release() {
        if (context_) {
            foreign_.defer([context = std::move(context_)]() mutable { context.reset(); });
            context_.reset();
        }
    }

    rhi::IForeignAccess& foreign_;
    Sdk sdk_;
    Options options_;
    std::shared_ptr<Context> context_;
    Size render_, output_;
    bool infiniteFar_ = false;
    bool fresh_ = true; // no frame was recorded with the context
};

Status probe(rhi::IDevice& device, const Options& options) {
    Status s;
    const auto sdk = open(device, options);
    if (!sdk) {
        s.reason = sdk.error();
        return s;
    }
    s.available = true;
    s.provider = "FSR " + sdk->version.name;
    if (device.caps().backend == rhi::Backend::Vulkan) {
        // By the specification the shaders of the SDK give undefined values there (rhi/vulkan/VkValidation.cpp).
        s.provider += " (Vulkan: checked on NVIDIA only)";
    }
    s.machineLearning = sdk->version.number[0] >= 4;
    return s;
}

Result<std::unique_ptr<IUpscaler>> create(rhi::IDevice& device, const Options& options) {
    auto sdk = open(device, options);
    if (!sdk) {
        return std::unexpected(Error{rhi::kExitUsage, sdk.error()});
    }
    return std::make_unique<FsrUpscaler>(device, std::move(*sdk), options);
}

} // namespace

void setFsrDirectory(std::filesystem::path directory) {
    g_directory = std::move(directory);
}

Provider fsrProvider() {
    return {.kind = Kind::Fsr, .probe = probe, .create = create, .vulkanNeeds = fsrVulkanNeeds};
}

} // namespace eng::upscale::detail

#else

namespace eng::upscale::detail {

void setFsrDirectory(std::filesystem::path) {}

Provider fsrProvider() {
    return {
        .kind = Kind::Fsr,
        .probe =
            [](rhi::IDevice&, const Options&) {
                Status s;
                s.reason = reason::builtWithout(Kind::Fsr);
                return s;
            },
        .create = [](rhi::IDevice&, const Options&) -> Result<std::unique_ptr<IUpscaler>> {
            return std::unexpected(Error{2, reason::builtWithout(Kind::Fsr)});
        },
        .vulkanNeeds = fsrVulkanNeeds,
    };
}

} // namespace eng::upscale::detail

#endif
