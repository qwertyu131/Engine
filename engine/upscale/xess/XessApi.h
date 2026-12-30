#pragma once
// Internal to the XeSS adapter (plan F9 Task 7): the functions of libxess.dll and what differs between D3D12 and Vulkan.
#include "upscale/Upscaler.h"

#include <filesystem>
#include <memory>
#include <string>

namespace eng::upscale::detail {

// Null in a build without the SDK.
rhi::IVulkanNeeds* xessVulkanNeeds();
// What XeSS cannot do without on Vulkan (developer guide, "Initialization Vulkan specific"): empty when the GPU has both, else
// the name of the first one it lacks. The SDK itself would only say "unsupported driver".
std::string xessVulkanLack(bool mutableDescriptorType, bool storageImageWriteWithoutFormat);
// Only for tests: the directory of libxess.dll. Empty: that of the executable.
void setXessDirectory(std::filesystem::path directory);

} // namespace eng::upscale::detail

#if ENG_UPSCALE_HAS_XESS // private to engine_upscale

#include <xess/xess.h>

#include <expected>

namespace eng::upscale::detail {

// libxess.dll, or the reason why it cannot be used. It stays loaded until the process ends: a deferred release may still need
// it. The SDK is not thread safe; every call for a device comes from the thread of that device.
class XessLibrary {
public:
    static std::expected<const XessLibrary*, std::string> load();
    // The function of that name, or null.
    template <class F>
    F get(const char* name) const {
        return reinterpret_cast<F>(find(name));
    }

    decltype(&xessGetVersion) getVersion = nullptr;
    decltype(&xessGetIntelXeFXVersion) getIntelXeFXVersion = nullptr;
    decltype(&xessIsOptimalDriver) isOptimalDriver = nullptr;
    decltype(&xessGetOptimalInputResolution) getOptimalInputResolution = nullptr;
    decltype(&xessSetVelocityScale) setVelocityScale = nullptr;
    decltype(&xessSetLoggingCallback) setLoggingCallback = nullptr;
    decltype(&xessDestroyContext) destroyContext = nullptr;

private:
    void* find(const char* name) const;
    void* module_ = nullptr;
};
#define ENG_XESS_FUNCTION(library, name) (library).get<decltype(&name)>(#name)

std::string xessResultText(xess_result_t result);
// The warnings of the SDK are positive.
constexpr bool xessFailed(xess_result_t result) {
    return result < 0;
}

struct XessInit {
    Size output;
    xess_quality_settings_t quality = XESS_QUALITY_SETTING_BALANCED;
    uint32_t flags = 0;
};
struct XessExecute {
    rhi::ForeignTexture color, depth, motion, output;
    rhi::ForeignTexture mask; // only with XESS_INIT_FLAG_RESPONSIVE_PIXEL_MASK
    std::array<float, 2> jitter{};
    Size render;
    bool reset = false;
};

// Xess.cpp has the one for D3D12, XessVulkanNeeds.cpp the one for Vulkan.
class XessBackend {
public:
    virtual ~XessBackend() = default;
    virtual xess_result_t create(xess_context_handle_t& context) const = 0;
    virtual xess_result_t init(xess_context_handle_t context, const XessInit& init) const = 0;
    virtual xess_result_t execute(xess_context_handle_t context, const rhi::ForeignCommands& commands,
                                  const XessExecute& execute) const = 0;
};
// Null: the DLL lacks a function.
std::shared_ptr<const XessBackend> xessVulkanBackend(const XessLibrary& library, const rhi::NativeHandles& handles);

template <class Params>
void xessFillCommon(Params& p, const XessExecute& e) {
    p.jitterOffsetX = e.jitter[0];
    p.jitterOffsetY = e.jitter[1];
    p.exposureScale = 1.0f; // with auto exposure not used
    p.resetHistory = e.reset ? 1 : 0;
    p.inputWidth = e.render.width;
    p.inputHeight = e.render.height;
}

} // namespace eng::upscale::detail

#endif
