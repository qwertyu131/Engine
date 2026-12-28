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
constexpr const char* kAndroidSurface = "VK_KHR_android_surface";

Error surfaceMissing(const char* extension) {
    return Error{kExitNoBackend, std::string("vulkan: the loader has no ") + extension + ": cannot present to this window"};
}

#if defined(VK_USE_PLATFORM_WIN32_KHR)
Result<VkSurfaceKHR> createWin32Surface(VkInstance instance, const SwapchainDesc& desc) {
    VkWin32SurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR};
    ci.hinstance = GetModuleHandleW(nullptr);
    ci.hwnd = static_cast<HWND>(desc.nativeWindow);
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateWin32SurfaceKHR(instance, &ci, nullptr, &surface); r != VK_SUCCESS) {
        return std::unexpected(
            Error{kExitDeviceLost, std::string("vulkan: vkCreateWin32SurfaceKHR failed: ") + vkResultString(r)});
    }
    return surface;
}
#endif

#if defined(VK_USE_PLATFORM_ANDROID_KHR)
Result<VkSurfaceKHR> createAndroidSurface(VkInstance instance, const SwapchainDesc& desc) {
    VkAndroidSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    ci.window = static_cast<ANativeWindow*>(desc.nativeWindow);
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateAndroidSurfaceKHR(instance, &ci, nullptr, &surface); r != VK_SUCCESS) {
        return std::unexpected(
            Error{kExitDeviceLost, std::string("vulkan: vkCreateAndroidSurfaceKHR failed: ") + vkResultString(r)});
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
    s.android = has(kAndroidSurface);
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
    if (s.android) {
        extensions.push_back(kAndroidSurface);
    }
}

Result<VkSurfaceKHR> createSurface([[maybe_unused]] VkInstance instance, const SurfaceSupport& s, const SwapchainDesc& desc) {
    WindowSystem system = desc.windowSystem;
#if defined(_WIN32)
    if (system == WindowSystem::Default) {
        system = WindowSystem::Win32;
    }
#elif defined(__ANDROID__)
    if (system == WindowSystem::Default) {
        system = WindowSystem::AndroidNative;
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
    case WindowSystem::AndroidNative: extension = kAndroidSurface; supported = s.android; break;
    case WindowSystem::MetalLayer: break;
    }
    if (!extension) {
        return std::unexpected(Error{kExitUsage, std::string("vulkan: no surface for a ") + toString(system) + " window"});
    }
    if (!s.surface || !supported) {
        return std::unexpected(surfaceMissing(extension));
    }
#if defined(VK_USE_PLATFORM_WIN32_KHR)
    if (system == WindowSystem::Win32) {
        return createWin32Surface(instance, desc);
    }
#endif
#if defined(VK_USE_PLATFORM_ANDROID_KHR)
    if (system == WindowSystem::AndroidNative) {
        return createAndroidSurface(instance, desc);
    }
#endif
    // The xcb and Wayland surfaces come with the Linux windows (plan F12 Task 7).
    return std::unexpected(Error{kExitNoBackend, std::string("vulkan: ") + toString(system) + " windows are not supported yet"});
}

VkExtent2D surfaceExtent(const VkSurfaceCapabilitiesKHR& caps, uint32_t wantedWidth, uint32_t wantedHeight, bool hostKnows) {
    if (caps.currentExtent.width != UINT32_MAX && !(hostKnows && wantedWidth > 0 && wantedHeight > 0)) {
        return caps.currentExtent;
    }
    return {std::clamp(wantedWidth, caps.minImageExtent.width, caps.maxImageExtent.width),
            std::clamp(wantedHeight, caps.minImageExtent.height, caps.maxImageExtent.height)};
}

VkCompositeAlphaFlagBitsKHR pickCompositeAlpha(VkCompositeAlphaFlagsKHR supported) {
    for (const VkCompositeAlphaFlagBitsKHR bit : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR}) {
        if (supported & bit) {
            return bit;
        }
    }
    return static_cast<VkCompositeAlphaFlagBitsKHR>(supported & (~supported + 1u)); // the specification: at least one bit
}

VkSurfaceTransformFlagBitsKHR pickPreTransform(const VkSurfaceCapabilitiesKHR& caps) {
    return (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0 ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR
                                                                                  : caps.currentTransform;
}

bool swapchainFits(const VkSurfaceCapabilitiesKHR& caps, VkExtent2D extent, VkSurfaceTransformFlagBitsKHR preTransform,
                   bool hostKnows) {
    const VkExtent2D now = surfaceExtent(caps, extent.width, extent.height, hostKnows);
    return caps.currentTransform != preTransform && pickPreTransform(caps) == preTransform && now.width == extent.width &&
           now.height == extent.height;
}

} // namespace eng::rhi::vk
