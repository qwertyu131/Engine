// What NVIDIA DLSS needs of a Vulkan device (plan F9 Task 6). A stub until then, and in a build without the SDK.
#include "NgxInstance.h"

namespace eng::upscale::detail {

rhi::IVulkanNeeds* dlssVulkanNeeds() {
    return nullptr;
}

} // namespace eng::upscale::detail
