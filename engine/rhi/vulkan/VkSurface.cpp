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

Error surfaceMissing(const char* extension) {
    return Error{kExitNoBackend, std::string("vulkan: the loader has no ") + extension + ": cannot present to this window"};
}

#if defined(VK_USE_PLATFORM_WIN32_KHR)
Result<VkSurfaceKHR> createWin32Surface(VkInstance instance, const SwapchainDesc& desc,
                                        const std::function<Error(const char* what, VkResult r)>& vkError) {
    VkWin32SurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    ci.hinstance = GetModuleHandleW(nullptr);
    ci.hwnd = static_cast<HWND>(desc.nativeWindow);
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateWin32SurfaceKHR(instance, &ci, nullptr, &surface); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkCreateWin32SurfaceKHR", r));
    }
    return surface;
}
#endif

#if defined(VK_USE_PLATFORM_XCB_KHR)
Result<VkSurfaceKHR> createXcbSurface(VkInstance instance, const SwapchainDesc& desc,
                                      const std::function<Error(const char* what, VkResult r)>& vkError) {
    VkXcbSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_XCB_SURFACE_CREATE_INFO_KHR};
    ci.connection = static_cast<xcb_connection_t*>(desc.nativeDisplay);
    ci.window = static_cast<xcb_window_t>(reinterpret_cast<uintptr_t>(desc.nativeWindow));
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateXcbSurfaceKHR(instance, &ci, nullptr, &surface); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkCreateXcbSurfaceKHR", r));
    }
    return surface;
}
#endif

#if defined(VK_USE_PLATFORM_WAYLAND_KHR)
Result<VkSurfaceKHR> createWaylandSurface(VkInstance instance, const SwapchainDesc& desc,
                                          const std::function<Error(const char* what, VkResult r)>& vkError) {
    VkWaylandSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR};
    ci.display = static_cast<wl_display*>(desc.nativeDisplay);
    ci.surface = static_cast<wl_surface*>(desc.nativeWindow);
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateWaylandSurfaceKHR(instance, &ci, nullptr, &surface); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkCreateWaylandSurfaceKHR", r));
    }
    return surface;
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

Result<VkSurfaceKHR> createSurface([[maybe_unused]] VkInstance instance, const SurfaceSupport& s, const SwapchainDesc& desc,
                                   [[maybe_unused]] const std::function<Error(const char* what, VkResult r)>& vkError) {
    WindowSystem system = desc.windowSystem;
#if defined(_WIN32)
    if (system == WindowSystem::Default) {
        system = WindowSystem::Win32;
    }
#endif
    const char* extension = nullptr;
    bool supported = false;
    switch (system) {
    case WindowSystem::Default:
        return std::unexpected(Error{kExitUsage, "vulkan: SwapchainDesc::windowSystem must be xcb or wayland"});
    case WindowSystem::Win32: extension = kWin32Surface; supported = s.win32; break;
    case WindowSystem::Xcb: extension = kXcbSurface; supported = s.xcb; break;
    case WindowSystem::Wayland: extension = kWaylandSurface; supported = s.wayland; break;
    case WindowSystem::MetalLayer: break;
    }
    if (!extension) {
        return std::unexpected(Error{kExitUsage, std::string("vulkan: no surface for a ") + toString(system) + " window"});
    }
    if (!s.surface || !supported) {
        return std::unexpected(surfaceMissing(extension));
    }
    if (system != WindowSystem::Win32 && !desc.nativeDisplay) {
        return std::unexpected(Error{kExitUsage, std::string("vulkan: a ") + toString(system) +
                                                     " window needs SwapchainDesc::nativeDisplay"});
    }
#if defined(VK_USE_PLATFORM_WIN32_KHR)
    if (system == WindowSystem::Win32) {
        return createWin32Surface(instance, desc, vkError);
    }
#endif
#if defined(VK_USE_PLATFORM_XCB_KHR)
    if (system == WindowSystem::Xcb) {
        return createXcbSurface(instance, desc, vkError);
    }
#endif
#if defined(VK_USE_PLATFORM_WAYLAND_KHR)
    if (system == WindowSystem::Wayland) {
        return createWaylandSurface(instance, desc, vkError);
    }
#endif
    return std::unexpected(Error{kExitNoBackend, std::string("vulkan: this build has no surface for a ") + toString(system) +
                                                     " window"});
}

VkExtent2D surfaceExtent(const VkSurfaceCapabilitiesKHR& caps, uint32_t wantedWidth, uint32_t wantedHeight) {
    if (caps.currentExtent.width != UINT32_MAX) {
        return caps.currentExtent;
    }
    return {std::clamp(wantedWidth, caps.minImageExtent.width, caps.maxImageExtent.width),
            std::clamp(wantedHeight, caps.minImageExtent.height, caps.maxImageExtent.height)};
}

} // namespace eng::rhi::vk
