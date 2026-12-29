#pragma once
// Internal to the DLSS adapter: NGX, NVIDIA's runtime, one instance per device (plan F9 Task 6).
#include "upscale/Upscaler.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct NVSDK_NGX_Parameter;
struct NVSDK_NGX_Handle;

namespace eng::upscale::detail {

rhi::IVulkanNeeds* dlssVulkanNeeds(); // null without needs
uint32_t liveNgxInstances();         // devices on which NGX has an owner
uint32_t ngxCalls();                 // how often NGX was started or asked about the GPU in this process; for tests

#if ENG_UPSCALE_HAS_DLSS

inline constexpr const char* kNgxDll = "nvngx_dlss.dll";
inline constexpr const char* kDlssNeeds = "DLSS"; // IVulkanNeeds::name

// Where the DLL must be: the directory of the executable, unless a test changed it.
std::filesystem::path& ngxDllDirectory();
std::string ngxDllVersion(); // from its version resource, e.g. "310.9.16"; empty when it cannot be read

// Every call into NGX is made with this mutex held: NGX is not thread safe.
std::mutex& ngxMutex();

std::string ngxError(uint32_t result); // the text of the SDK for an NVSDK_NGX_Result

// What NGX says about the adapter before it is started. Once NGX was shut down on a graphics API, the call fails for that API
// until the process ends, with FAIL_NotImplemented (measured with 310.9.16 and driver 621.40): then there is no answer.
struct NgxRequirements {
    bool answered = false; // false: the call failed, and only `text` is set
    bool supported = false, wrongGpu = false, oldDriver = false;
    std::string text; // why not, in other cases
};
NgxRequirements ngxRequirements(rhi::IDevice& device);

// What the started NGX says about DLSS (NVSDK_NGX_Parameter_SuperSampling_*).
struct NgxCapabilities {
    bool oldDriver = false;
    uint32_t driverMajor = 0, driverMinor = 0; // the oldest driver that works
    bool available = false;
    uint32_t result = 0; // NVSDK_NGX_Result, why it is not available
};

#if defined(ENG_RHI_HAS_VULKAN)
// The extensions that NGX asks for, by its own answer (DlssVulkanNeeds.cpp has them as a list). For a test: this asks NGX.
Result<std::vector<std::string>> ngxInstanceExtensions();
Result<std::vector<std::string>> ngxDeviceExtensions(void* instance, void* physicalDevice);
#endif

// Why DLSS is off, from the PCI vendor and the answers of NGX; empty when it is on. Each question is asked at most once, and
// not at all when the reason is already clear: asking NGX can make the driver contact NVIDIA. Pure otherwise, so a test can
// give the answers of GPUs and drivers that are not in the machine.
struct NgxQuestions {
    std::function<NgxRequirements()> requirements;
    std::function<Result<NgxCapabilities>()> start; // starts NGX; an error has the text of the SDK
};
std::string ngxOffReason(uint32_t vendorId, const NgxQuestions& ask);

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
