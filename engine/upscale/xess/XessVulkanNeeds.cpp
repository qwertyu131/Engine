// What Intel XeSS needs of a Vulkan device (plan F9 Task 7). A stub until then, and in a build without the SDK.
#include "XessApi.h"

namespace eng::upscale::detail {

rhi::IVulkanNeeds* xessVulkanNeeds() {
    return nullptr;
}

} // namespace eng::upscale::detail
