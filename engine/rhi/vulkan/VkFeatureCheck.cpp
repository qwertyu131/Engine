#include "VkFeatureCheck.h"

#include <format>

namespace eng::rhi::vk {

std::string missingRequiredFeature(const PhysicalDeviceSupport& s) {
    if (!s.graphicsQueue) {
        return "graphics queue";
    }
    if (s.apiMajor < 1 || (s.apiMajor == 1 && s.apiMinor < 1)) {
        return std::format("Vulkan 1.1 (device has {}.{}.{})", s.apiMajor, s.apiMinor, s.apiPatch);
    }
    return {};
}

RenderingPath renderingPath(const PhysicalDeviceSupport& s) {
    const bool v13 = s.apiMajor > 1 || s.apiMinor >= 3;
    const bool dynamic = v13 ? s.dynamicRenderingFeature : s.apiMinor == 2 && s.khrDynamicRenderingExtension;
    return dynamic ? RenderingPath::Dynamic : RenderingPath::RenderPass;
}

Error missingFeatureError(std::string_view deviceName, std::string_view missing) {
    return Error{kExitNoBackend, std::format("vulkan: device '{}' lacks required feature: {}", deviceName, missing)};
}

} // namespace eng::rhi::vk
