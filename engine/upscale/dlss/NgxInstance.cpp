// NGX, one instance per device (plan F9 Task 6). Without the SDK only the count is left.
#include "NgxInstance.h"

#if ENG_UPSCALE_HAS_DLSS

#include "NgxIdentity.h"
#include "core/Log.h"

#include <dxgi1_4.h>
#include <winver.h>
#include <wrl/client.h>

#include <algorithm>
#include <format>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#pragma comment(lib, "version.lib") // GetFileVersionInfo
#pragma comment(lib, "dxgi.lib")

#endif

namespace eng::upscale::detail {

#if ENG_UPSCALE_HAS_DLSS

using Microsoft::WRL::ComPtr;

namespace {

uint32_t g_live = 0; // with ngxMutex()

struct Known {
    void* device = nullptr;
    std::weak_ptr<NgxInstance> instance;
};
std::vector<Known>& known() { // with ngxMutex()
    static std::vector<Known> list;
    return list;
}

// On D3D11 Shutdown1() of one device unloads nvngx_dlss.dll for every device of the process (measured with 310.9.16 and driver
// 621.40; nvsdk_ngx.h says that the others stay), and the next evaluation on another device crashes. So a D3D11 device whose
// last owner is gone waits here, with NGX still started on it, until no D3D11 device uses NGX any more.
uint32_t g_live11 = 0;                          // with ngxMutex()
std::vector<ComPtr<ID3D11Device>>& waiting11() { // with ngxMutex()
    static std::vector<ComPtr<ID3D11Device>> list;
    return list;
}

NVSDK_NGX_Result shutdown11(ID3D11Device* device) {
    waiting11().emplace_back(device);
    if (--g_live11 != 0) {
        return NVSDK_NGX_Result_Success;
    }
    NVSDK_NGX_Result result = NVSDK_NGX_Result_Success;
    for (const ComPtr<ID3D11Device>& d : std::exchange(waiting11(), {})) {
        if (const NVSDK_NGX_Result r = NVSDK_NGX_D3D11_Shutdown1(d.Get()); NVSDK_NGX_FAILED(r)) {
            result = r;
        }
    }
    return result;
}

void* nativeDevice(const rhi::NativeHandles& n) {
    switch (n.backend) {
    case rhi::Backend::Vulkan: return n.vkDevice;
    case rhi::Backend::D3D11: return n.d3d11Device;
    case rhi::Backend::D3D12: return n.d3d12Device;
    default: return nullptr;
    }
}

void NVSDK_CONV onNgxMessage(const char* message, NVSDK_NGX_Logging_Level, NVSDK_NGX_Feature) { // any thread
    std::string_view text = message ? message : "";
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
        text.remove_suffix(1);
    }
    if (!text.empty()) {
        ENG_LOG_DEBUG("ngx: {}", text);
    }
}

ComPtr<IDXGIAdapter> adapterOf(const rhi::NativeHandles& n) {
    ComPtr<IDXGIAdapter> adapter;
    if (n.backend == rhi::Backend::D3D11) {
        ComPtr<IDXGIDevice> dxgi;
        if (SUCCEEDED(static_cast<ID3D11Device*>(n.d3d11Device)->QueryInterface(IID_PPV_ARGS(&dxgi)))) {
            dxgi->GetAdapter(&adapter);
        }
    } else if (n.backend == rhi::Backend::D3D12) {
        ComPtr<IDXGIFactory4> factory;
        if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
            factory->EnumAdapterByLuid(static_cast<ID3D12Device*>(n.d3d12Device)->GetAdapterLuid(), IID_PPV_ARGS(&adapter));
        }
    }
    return adapter;
}

} // namespace

std::filesystem::path& ngxDllDirectory() {
    static std::filesystem::path directory = [] {
        std::wstring name(32768, L'\0');
        name.resize(GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size())));
        return std::filesystem::path(name).parent_path();
    }();
    return directory;
}

std::string ngxDllVersion() {
    const std::wstring file = (ngxDllDirectory() / kNgxDll).wstring();
    std::vector<std::byte> data(GetFileVersionInfoSizeW(file.c_str(), nullptr));
    VS_FIXEDFILEINFO* info = nullptr;
    UINT size = 0;
    if (data.empty() || !GetFileVersionInfoW(file.c_str(), 0, static_cast<DWORD>(data.size()), data.data()) ||
        !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &size) || size < sizeof(*info)) {
        return {};
    }
    return std::format("{}.{}.{}", HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS), HIWORD(info->dwFileVersionLS));
}

std::mutex& ngxMutex() {
    static std::mutex mutex;
    return mutex;
}

std::string ngxError(uint32_t result) {
    std::string text;
    if (const wchar_t* wide = GetNGXResultAsString(static_cast<NVSDK_NGX_Result>(result))) {
        for (; *wide; ++wide) { // ASCII
            text += static_cast<char>(*wide);
        }
    }
    return std::format("{} (0x{:08X})", text, result);
}

NgxIdentity::NgxIdentity() {
    std::error_code ignored; // NGX reports a path that it cannot write to
    dataPath = (std::filesystem::temp_directory_path(ignored) / "eng-ngx").wstring();
    std::filesystem::create_directories(dataPath, ignored);
    dllPath = ngxDllDirectory().wstring();
    path = dllPath.c_str();
    common.PathListInfo = {&path, 1};
    common.LoggingInfo.LoggingCallback = onNgxMessage;
    common.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_ON;
    common.LoggingInfo.DisableOtherLoggingSinks = true;
    discovery.SDKVersion = NVSDK_NGX_Version_API;
    discovery.FeatureID = NVSDK_NGX_Feature_SuperSampling;
    discovery.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
    discovery.Identifier.v.ProjectDesc = {kNgxProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kNgxEngineVersion};
    discovery.ApplicationDataPath = dataPath.c_str();
    discovery.FeatureInfo = &common;
}

NgxRequirements ngxRequirements(rhi::IDevice& device) {
    // NGX answers only until it is shut down for the first time in the process, then with FAIL_NotImplemented (measured with
    // 310.9.16 and driver 621.40), so the first answer for an adapter is kept.
    struct Answer {
        rhi::Backend backend;
        std::string adapter;
        NgxRequirements result;
    };
    static std::vector<Answer> answers; // with ngxMutex()
    const rhi::NativeHandles n = device.nativeHandles();
    const std::string adapter = device.caps().adapterName;
    const NgxIdentity id;
    NVSDK_NGX_FeatureRequirement needs{};
    NVSDK_NGX_Result r = NVSDK_NGX_Result_FAIL_NotImplemented;
    const std::scoped_lock lock(ngxMutex());
    for (const Answer& a : answers) {
        if (a.backend == n.backend && a.adapter == adapter) {
            return a.result;
        }
    }
    if (n.backend == rhi::Backend::D3D11) {
        r = NVSDK_NGX_D3D11_GetFeatureRequirements(adapterOf(n).Get(), &id.discovery, &needs);
    } else if (n.backend == rhi::Backend::D3D12) {
        r = NVSDK_NGX_D3D12_GetFeatureRequirements(adapterOf(n).Get(), &id.discovery, &needs);
    }
#if defined(ENG_RHI_HAS_VULKAN)
    else if (n.backend == rhi::Backend::Vulkan) {
        r = NVSDK_NGX_VULKAN_GetFeatureRequirements(static_cast<VkInstance>(n.vkInstance),
                                                    static_cast<VkPhysicalDevice>(n.vkPhysicalDevice), &id.discovery, &needs);
    }
#endif
    NgxRequirements out;
    if (NVSDK_NGX_FAILED(r)) {
        out.text = ngxError(r);
        return out;
    }
    const uint32_t why = needs.FeatureSupported;
    out.supported = why == NVSDK_NGX_FeatureSupportResult_Supported;
    out.wrongGpu = (why & NVSDK_NGX_FeatureSupportResult_AdapterUnsupported) != 0;
    out.oldDriver = (why & NVSDK_NGX_FeatureSupportResult_DriverVersionUnsupported) != 0;
    if (why & NVSDK_NGX_FeatureSupportResult_OSVersionBelowMinimumSupported) {
        needs.MinOSVersion[sizeof(needs.MinOSVersion) - 1] = '\0';
        out.text = std::format("it needs Windows {} or newer", needs.MinOSVersion);
    } else if (!out.supported) {
        out.text = std::format("feature support result {}", why);
    }
    answers.push_back({n.backend, adapter, out});
    return out;
}

Result<std::shared_ptr<NgxInstance>> NgxInstance::acquire(rhi::IDevice& device) {
    const rhi::NativeHandles n = device.nativeHandles();
    const NgxIdentity id;
    const std::scoped_lock lock(ngxMutex());
    std::erase_if(known(), [](const Known& k) { return k.instance.expired(); });
    for (const Known& k : known()) {
        if (k.device == nativeDevice(n)) {
            if (auto shared = k.instance.lock()) {
                return shared;
            }
        }
    }
    std::shared_ptr<NgxInstance> instance(new NgxInstance(n));
    NVSDK_NGX_Result r = NVSDK_NGX_Result_FAIL_NotImplemented;
    if (n.backend == rhi::Backend::D3D11) {
        auto* const d3d11 = static_cast<ID3D11Device*>(n.d3d11Device);
        r = std::erase_if(waiting11(), [&](const ComPtr<ID3D11Device>& d) { return d.Get() == d3d11; }) != 0
                ? NVSDK_NGX_Result_Success // still started
                : NVSDK_NGX_D3D11_Init_with_ProjectID(kNgxProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kNgxEngineVersion,
                                                      id.dataPath.c_str(), d3d11, &id.common);
        g_live11 += NVSDK_NGX_SUCCEED(r) ? 1 : 0;
    } else if (n.backend == rhi::Backend::D3D12) {
        r = NVSDK_NGX_D3D12_Init_with_ProjectID(kNgxProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kNgxEngineVersion, id.dataPath.c_str(),
                                                static_cast<ID3D12Device*>(n.d3d12Device), &id.common);
    }
#if defined(ENG_RHI_HAS_VULKAN)
    else if (n.backend == rhi::Backend::Vulkan) {
        r = NVSDK_NGX_VULKAN_Init_with_ProjectID(kNgxProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, kNgxEngineVersion, id.dataPath.c_str(),
                                                 static_cast<VkInstance>(n.vkInstance), static_cast<VkPhysicalDevice>(n.vkPhysicalDevice),
                                                 static_cast<VkDevice>(n.vkDevice), vkGetInstanceProcAddr, vkGetDeviceProcAddr, &id.common);
    }
#endif
    if (NVSDK_NGX_FAILED(r)) {
        return std::unexpected(Error{3, ngxError(r)});
    }
    instance->started_ = true;
    ++g_live;
    known().push_back({nativeDevice(n), instance});
    return instance;
}

NgxInstance::~NgxInstance() {
    if (!started_) { // acquire() failed; it holds the mutex
        return;
    }
    const std::scoped_lock lock(ngxMutex());
    NVSDK_NGX_Result r = NVSDK_NGX_Result_FAIL_NotImplemented;
    if (native_.backend == rhi::Backend::D3D11) {
        r = shutdown11(static_cast<ID3D11Device*>(native_.d3d11Device));
    } else if (native_.backend == rhi::Backend::D3D12) {
        r = NVSDK_NGX_D3D12_Shutdown1(static_cast<ID3D12Device*>(native_.d3d12Device));
    }
#if defined(ENG_RHI_HAS_VULKAN)
    else if (native_.backend == rhi::Backend::Vulkan) {
        r = NVSDK_NGX_VULKAN_Shutdown1(static_cast<VkDevice>(native_.vkDevice));
    }
#endif
    if (NVSDK_NGX_FAILED(r)) {
        ENG_LOG_WARN("ngx: shutdown: {}", ngxError(r));
    }
    --g_live;
}

uint32_t NgxInstance::capabilities(NVSDK_NGX_Parameter** out) {
    switch (native_.backend) {
    case rhi::Backend::D3D11: return NVSDK_NGX_D3D11_GetCapabilityParameters(out);
    case rhi::Backend::D3D12: return NVSDK_NGX_D3D12_GetCapabilityParameters(out);
#if defined(ENG_RHI_HAS_VULKAN)
    case rhi::Backend::Vulkan: return NVSDK_NGX_VULKAN_GetCapabilityParameters(out);
#endif
    default: return static_cast<uint32_t>(NVSDK_NGX_Result_FAIL_NotImplemented);
    }
}

uint32_t NgxInstance::allocate(NVSDK_NGX_Parameter** out) {
    switch (native_.backend) {
    case rhi::Backend::D3D11: return NVSDK_NGX_D3D11_AllocateParameters(out);
    case rhi::Backend::D3D12: return NVSDK_NGX_D3D12_AllocateParameters(out);
#if defined(ENG_RHI_HAS_VULKAN)
    case rhi::Backend::Vulkan: return NVSDK_NGX_VULKAN_AllocateParameters(out);
#endif
    default: return static_cast<uint32_t>(NVSDK_NGX_Result_FAIL_NotImplemented);
    }
}

void NgxInstance::destroy(NVSDK_NGX_Parameter* parameters) {
    if (!parameters) {
        return;
    }
    switch (native_.backend) {
    case rhi::Backend::D3D11: NVSDK_NGX_D3D11_DestroyParameters(parameters); break;
    case rhi::Backend::D3D12: NVSDK_NGX_D3D12_DestroyParameters(parameters); break;
#if defined(ENG_RHI_HAS_VULKAN)
    case rhi::Backend::Vulkan: NVSDK_NGX_VULKAN_DestroyParameters(parameters); break;
#endif
    default: break;
    }
}

void NgxInstance::release(NVSDK_NGX_Handle* feature) {
    if (!feature) {
        return;
    }
    NVSDK_NGX_Result r = NVSDK_NGX_Result_Success;
    switch (native_.backend) {
    case rhi::Backend::D3D11: r = NVSDK_NGX_D3D11_ReleaseFeature(feature); break;
    case rhi::Backend::D3D12: r = NVSDK_NGX_D3D12_ReleaseFeature(feature); break;
#if defined(ENG_RHI_HAS_VULKAN)
    case rhi::Backend::Vulkan: r = NVSDK_NGX_VULKAN_ReleaseFeature(feature); break;
#endif
    default: break;
    }
    if (NVSDK_NGX_FAILED(r)) {
        ENG_LOG_WARN("ngx: release of a feature: {}", ngxError(r));
    }
}

uint32_t liveNgxInstances() {
    const std::scoped_lock lock(ngxMutex());
    return g_live;
}

#else

uint32_t liveNgxInstances() {
    return 0;
}

#endif

} // namespace eng::upscale::detail
