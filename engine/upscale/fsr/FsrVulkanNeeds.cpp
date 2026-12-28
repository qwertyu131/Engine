// What the AMD FSR SDK needs of a Vulkan device (plan F9 Task 5). A stub until then, and in a build without the SDK.
#include "FsrApi.h"

namespace eng::upscale::detail {

rhi::IVulkanNeeds* fsrVulkanNeeds() {
    return nullptr;
}

} // namespace eng::upscale::detail
