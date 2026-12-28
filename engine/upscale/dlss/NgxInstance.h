#pragma once
// Internal to the DLSS adapter: NGX, NVIDIA's runtime, one instance per device (plan F9 Task 6).
#include "upscale/Upscaler.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

struct NVSDK_NGX_Parameter;
struct NVSDK_NGX_Handle;

namespace eng::upscale::detail {

rhi::IVulkanNeeds* dlssVulkanNeeds(); // null without needs
uint32_t liveNgxInstances();         // devices on which NGX has an owner

#if ENG_UPSCALE_HAS_DLSS

inline constexpr const char* kNgxDll = "nvngx_dlss.dll";
inline constexpr const char* kDlssNeeds = "DLSS"; // IVulkanNeeds::name

// Where the DLL must be: the directory of the executable, unless a test changed it.
std::filesystem::path& ngxDllDirectory();
std::string ngxDllVersion(); // from its version resource, e.g. "310.9.16"; empty when it cannot be read

// Every call into NGX is made with this mutex held: NGX is not thread safe.
std::mutex& ngxMutex();

std::string ngxError(uint32_t result); // the text of the SDK for an NVSDK_NGX_Result

// What the adapter alone says, before NGX is started. A function that fails gives supported = false with its text.
struct NgxRequirements {
    bool supported = false, wrongGpu = false, oldDriver = false;
    std::string text; // why not, in other cases
};
NgxRequirements ngxRequirements(rhi::IDevice& device);

// NGX on one device, shared by the upscalers of that device. The last owner shuts it down; an upscaler gives up its share in
// rhi::IForeignAccess::defer(), after its features are released.
class NgxInstance {
public:
    static Result<std::shared_ptr<NgxInstance>> acquire(rhi::IDevice& device); // Error{3}, the message is the text of the SDK
    ~NgxInstance();
    NgxInstance(const NgxInstance&) = delete;
    NgxInstance& operator=(const NgxInstance&) = delete;

    // The rest: with ngxMutex() held. The results are NVSDK_NGX_Result.
    uint32_t capabilities(NVSDK_NGX_Parameter** out);
    uint32_t allocate(NVSDK_NGX_Parameter** out);
    void destroy(NVSDK_NGX_Parameter* parameters);
    void release(NVSDK_NGX_Handle* feature);

private:
    explicit NgxInstance(const rhi::NativeHandles& native) : native_(native) {}
    rhi::NativeHandles native_;
    bool started_ = false;
};

#endif // ENG_UPSCALE_HAS_DLSS

} // namespace eng::upscale::detail
