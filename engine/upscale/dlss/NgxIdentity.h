#pragma once
// Internal to the DLSS adapter, only in a build with the SDK: the headers of NGX, and who we are for it (plan F9 Task 6).
#if defined(ENG_RHI_HAS_VULKAN)
#include <volk.h>
#endif
#include <d3d11.h>
#include <d3d12.h>

#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers.h>
#if defined(ENG_RHI_HAS_VULKAN)
#include <nvsdk_ngx_helpers_vk.h>
#endif

#include <string>

namespace eng::upscale::detail {

inline constexpr const char* kNgxProjectId = "8c1d7a52-4b0e-4f6b-9a37-2e5d1c9f0b64"; // made up once for this engine; never changes
inline constexpr const char* kNgxEngineVersion = "1.0";

// Made for one call: the pointers refer into this object. Creates the data directory <temp>/eng-ngx.
struct NgxIdentity {
    NgxIdentity();
    NgxIdentity(const NgxIdentity&) = delete;
    NgxIdentity& operator=(const NgxIdentity&) = delete;
    std::wstring dataPath, dllPath;
    const wchar_t* path = nullptr;
    NVSDK_NGX_FeatureCommonInfo common{};
    NVSDK_NGX_FeatureDiscoveryInfo discovery{};
};

} // namespace eng::upscale::detail
