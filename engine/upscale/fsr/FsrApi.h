#pragma once
// Internal to the FSR adapter (plan F9 Task 5): the functions of the FSR loader DLL and what differs between D3D12 and Vulkan.
#include "upscale/Upscaler.h"

#include <filesystem>
#include <memory>
#include <string>

namespace eng::upscale::detail {

// Null in a build without the SDK.
rhi::IVulkanNeeds* fsrVulkanNeeds();
// What FSR cannot do without on Vulkan: empty when the GPU has both, else the name of the first one it lacks.
std::string fsrVulkanLack(bool computeDerivativeGroupLinear, bool shaderInt16);
// Only for tests: the directory of the DLLs. Empty: that of the executable.
void setFsrDirectory(std::filesystem::path directory);

} // namespace eng::upscale::detail

#if ENG_UPSCALE_HAS_FSR // private to engine_upscale

#include <ffx_upscale.h>

namespace eng::upscale::detail {

struct FsrApi {
    PfnFfxCreateContext createContext = nullptr;
    PfnFfxDestroyContext destroyContext = nullptr;
    PfnFfxConfigure configure = nullptr;
    PfnFfxQuery query = nullptr;
    PfnFfxDispatch dispatch = nullptr;
};

// The SDK's headers for D3D12 and Vulkan declare the same type names differently, so each has a source file of its own:
// Fsr.cpp and FsrVulkanNeeds.cpp. The object must live as long as every context made with it.
class FsrBackend {
public:
    virtual ~FsrBackend() = default;
    virtual ffxCreateContextDescHeader* contextDesc() = 0; // the end of the chain for ffxCreateContext
    virtual void* queryDevice() = 0;                       // ffxQueryDescGetVersions::device
    virtual bool validation() const = 0;                   // the device was created with the debug or validation layer
    virtual FfxApiResource resource(const rhi::ForeignTexture& texture, uint32_t state) const = 0;
};
std::unique_ptr<FsrBackend> fsrVulkanBackend(const rhi::NativeHandles& handles);

} // namespace eng::upscale::detail

#endif
