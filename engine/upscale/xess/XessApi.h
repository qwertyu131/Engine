#pragma once
// Internal to the XeSS adapter: the functions of libxess.dll (plan F9 Task 7).
#include "upscale/Upscaler.h"

namespace eng::upscale::detail {

rhi::IVulkanNeeds* xessVulkanNeeds(); // null without needs

} // namespace eng::upscale::detail
