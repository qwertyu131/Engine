#if defined(_WIN32)
#include <windows.h> // GetModuleHandleW, HWND
#endif

#include "VkSurface.h"

#include "VkCommon.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace eng::rhi::vk {

namespace {

// Names instead of the headers' macros: those exist only with the platform's VK_USE_PLATFORM_* define.
constexpr const char* kWin32Surface = "VK_KHR_win32_surface";
constexpr const char* kXcbSurface = "VK_KHR_xcb_surface";
constexpr const char* kWaylandSurface = "VK_KHR_wayland_surface";

#if defined(VK_USE_PLATFORM_WIN32_KHR)
Error surfaceError(const char* what, VkResult r) {
    return Error{kExitDeviceLost, std::string("vulkan: ") + what + " failed: " + vkResultString(r)};
}
#endif

} // namespace

SurfaceSupport querySurfaceSupport(std::span<const VkExtensionProperties> available) {
    auto has = [&](const char* name) {
        return std::any_of(available.begin(), available.end(),
                           [&](const VkExtensionProperties& p) { return std::strcmp(p.extensionName, name) == 0; });
    };
    SurfaceSupport s;
    s.surface = has(VK_KHR_SURFACE_EXTENSION_NAME);
    s.win32 = has(kWin32Surface);
    s.xcb = has(kXcbSurface);
    s.wayland = has(kWaylandSurface);
    return s;
}

void appendSurfaceExtensions(const SurfaceSupport& s, std::vector<const char*>& extensions) {
    if (!s.any()) {
        return;
    }
    extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
    if (s.win32) {
        extensions.push_back(kWin32Surface);
    }
    if (s.xcb) {
        extensions.push_back(kXcbSurface);
    }
    if (s.wayland) {
        extensions.push_back(kWaylandSurface);
    }
}

Result<VkSurfaceKHR> createSurface(VkInstance instance, const SurfaceSupport& s, const SwapchainDesc& desc) {
#if defined(VK_USE_PLATFORM_WIN32_KHR)
    (void)s;
    VkWin32SurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    ci.hinstance = GetModuleHandleW(nullptr);
    ci.hwnd = static_cast<HWND>(desc.nativeWindow);
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateWin32SurfaceKHR(instance, &ci, nullptr, &surface); r != VK_SUCCESS) {
        return std::unexpected(surfaceError("vkCreateWin32SurfaceKHR", r));
    }
    return surface;
#else
    (void)instance;
    (void)s;
    (void)desc;
    return std::unexpected(Error{kExitNoBackend, "vulkan: no window surface support on this platform yet"});
#endif
}

VkExtent2D surfaceExtent(const VkSurfaceCapabilitiesKHR& caps, uint32_t wantedWidth, uint32_t wantedHeight) {
    if (caps.currentExtent.width != UINT32_MAX) {
        return caps.currentExtent;
    }
    return {std::clamp(wantedWidth, caps.minImageExtent.width, caps.maxImageExtent.width),
            std::clamp(wantedHeight, caps.minImageExtent.height, caps.maxImageExtent.height)};
}

} // namespace eng::rhi::vk
