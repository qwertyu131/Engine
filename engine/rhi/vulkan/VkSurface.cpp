#if defined(_WIN32)
#include <windows.h> // GetModuleHandleW, HWND
#endif

#include "VkSurface.h"

#include "VkCommon.h"

#include "core/Log.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>

#if defined(VK_USE_PLATFORM_WAYLAND_KHR)
#include <dlfcn.h>
#include <poll.h>
#include <wayland-client.h>
#endif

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

#if defined(VK_USE_PLATFORM_ANDROID_KHR)
Result<VkSurfaceKHR> createAndroidSurface(VkInstance instance, const SwapchainDesc& desc,
                                          const std::function<Error(const char* what, VkResult r)>& vkError) {
    VkAndroidSurfaceCreateInfoKHR ci{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    ci.window = static_cast<ANativeWindow*>(desc.nativeWindow);
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    if (const VkResult r = vkCreateAndroidSurfaceKHR(instance, &ci, nullptr, &surface); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkCreateAndroidSurfaceKHR", r));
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

// The functions of the libwayland-client that made the window's connection. Opened, not linked: programs without a window
// (headless) do not need the library.
struct WaylandClient {
    void* library = dlopen("libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL);
    bool complete = library != nullptr;

    template <class T>
    T* find(const char* name) {
        void* const p = library ? dlsym(library, name) : nullptr;
        complete = complete && p;
        return reinterpret_cast<T*>(p);
    }

#define ENG_WAYLAND_CLIENT(name) decltype(::wl_##name)* name = find<decltype(::wl_##name)>("wl_" #name)
    ENG_WAYLAND_CLIENT(display_create_queue);
    ENG_WAYLAND_CLIENT(event_queue_destroy);
    ENG_WAYLAND_CLIENT(display_prepare_read_queue);
    ENG_WAYLAND_CLIENT(display_cancel_read);
    ENG_WAYLAND_CLIENT(display_read_events);
    ENG_WAYLAND_CLIENT(display_dispatch_queue_pending);
    ENG_WAYLAND_CLIENT(display_flush);
    ENG_WAYLAND_CLIENT(display_get_fd);
    ENG_WAYLAND_CLIENT(proxy_create_wrapper);
    ENG_WAYLAND_CLIENT(proxy_wrapper_destroy);
    ENG_WAYLAND_CLIENT(proxy_set_queue);
    ENG_WAYLAND_CLIENT(proxy_get_version);
    ENG_WAYLAND_CLIENT(proxy_marshal_flags);
    ENG_WAYLAND_CLIENT(proxy_add_listener);
    ENG_WAYLAND_CLIENT(proxy_destroy);
    ENG_WAYLAND_CLIENT(callback_interface);
#undef ENG_WAYLAND_CLIENT
};

// wl_surface.frame. The request belongs to the next commit of the surface, which is the driver's in vkQueuePresentKHR. An event
// queue of its own: neither the window nor the driver handles the answer.
class WaylandFrameSignal final : public FrameSignal {
public:
    WaylandFrameSignal(const WaylandClient& client, wl_display* display, void* surface)
        : wl_(client), display_(display), queue_(wl_.display_create_queue(display)),
          surface_(static_cast<wl_proxy*>(wl_.proxy_create_wrapper(surface))) {
        wl_.proxy_set_queue(surface_, queue_);
    }
    ~WaylandFrameSignal() override {
        forget();
        wl_.proxy_wrapper_destroy(surface_);
        wl_.event_queue_destroy(queue_);
    }

    void request() override {
        forget();
        callback_ = wl_.proxy_marshal_flags(surface_, WL_SURFACE_FRAME, wl_.callback_interface,
                                            wl_.proxy_get_version(surface_), 0, nullptr);
        static const wl_callback_listener kDone = {
            .done = [](void* self, wl_callback*, uint32_t) { static_cast<WaylandFrameSignal*>(self)->forget(); }};
        // The C interface of every listener: a table of functions.
        wl_.proxy_add_listener(callback_, reinterpret_cast<void (**)()>(const_cast<wl_callback_listener*>(&kDone)), this);
    }

    bool wait(uint32_t timeoutMs) override {
        using Clock = std::chrono::steady_clock;
        const auto end = Clock::now() + std::chrono::milliseconds(timeoutMs);
        for (bool last = false; callback_ && !last;) {
            if (wl_.display_prepare_read_queue(display_, queue_) == 0) {
                // From here on every path reads or cancels: other threads wait for this one otherwise.
                wl_.display_flush(display_);
                const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now()).count();
                last = left <= 0;
                pollfd fd{wl_.display_get_fd(display_), POLLIN, 0};
                if (::poll(&fd, 1, last ? 0 : static_cast<int>(left)) <= 0) {
                    wl_.display_cancel_read(display_);
                } else if (wl_.display_read_events(display_) < 0) {
                    forget(); // the connection is lost: the driver's call says so
                }
            }
            if (wl_.display_dispatch_queue_pending(display_, queue_) < 0) {
                forget();
            }
        }
        return !callback_;
    }

    void forget() override {
        if (callback_) {
            wl_.proxy_destroy(callback_);
            callback_ = nullptr;
        }
    }

private:
    const WaylandClient& wl_;
    wl_display* const display_;
    wl_event_queue* const queue_;
    wl_proxy* const surface_; // a wrapper: the window's own proxy stays on the window's queue
    wl_proxy* callback_ = nullptr;
};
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

Result<VkSurfaceKHR> createSurface([[maybe_unused]] VkInstance instance, const SurfaceSupport& s, const SwapchainDesc& desc,
                                   [[maybe_unused]] const std::function<Error(const char* what, VkResult r)>& vkError) {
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
    if (system != WindowSystem::Win32 && system != WindowSystem::AndroidNative && !desc.nativeDisplay) {
        return std::unexpected(Error{kExitUsage, std::string("vulkan: a ") + toString(system) +
                                                     " window needs SwapchainDesc::nativeDisplay"});
    }
#if defined(VK_USE_PLATFORM_WIN32_KHR)
    if (system == WindowSystem::Win32) {
        return createWin32Surface(instance, desc, vkError);
    }
#endif
#if defined(VK_USE_PLATFORM_ANDROID_KHR)
    if (system == WindowSystem::AndroidNative) {
        return createAndroidSurface(instance, desc, vkError);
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

std::unique_ptr<FrameSignal> createFrameSignal([[maybe_unused]] const SwapchainDesc& desc) {
#if defined(VK_USE_PLATFORM_WAYLAND_KHR)
    if (desc.windowSystem == WindowSystem::Wayland) {
        static const WaylandClient client;
        if (client.complete) {
            return std::make_unique<WaylandFrameSignal>(client, static_cast<wl_display*>(desc.nativeDisplay),
                                                        desc.nativeWindow);
        }
        ENG_LOG_WARN("vulkan: cannot open libwayland-client.so.0; presenting to a hidden window may wait for it");
    }
#endif
    return nullptr;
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
