#pragma once
// Internal to the DLSS adapter: NGX, one instance per device (plan F9 Task 6).
#include "upscale/Upscaler.h"

namespace eng::upscale::detail {

rhi::IVulkanNeeds* dlssVulkanNeeds(); // null without needs
uint32_t liveNgxInstances();         // devices for which NGX was started and not shut down yet

} // namespace eng::upscale::detail
