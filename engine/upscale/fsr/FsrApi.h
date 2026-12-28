#pragma once
// Internal to the FSR adapter: the functions of the FSR loader DLL (plan F9 Task 5).
#include "upscale/Upscaler.h"

namespace eng::upscale::detail {

rhi::IVulkanNeeds* fsrVulkanNeeds(); // null without needs

} // namespace eng::upscale::detail
