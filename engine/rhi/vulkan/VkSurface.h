#pragma once
// Window surfaces of the Vulkan backend (plan F12 Task 4): one place that knows the window systems. VkSwapchain.cpp works on
// the VkSurfaceKHR and is the same on every platform.
#include "rhi/Rhi.h"

#include <volk.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace eng::rhi::vk {

// The instance extensions that createSwapchain needs on this platform, for error texts.
#if defined(_WIN32)
inline constexpr const char* kSurfaceExtensionNames = "VK_KHR_surface / VK_KHR_win32_surface";
#else
inline constexpr const char* kSurfaceExtensionNames = "VK_KHR_surface / VK_KHR_xcb_surface / VK_KHR_wayland_surface";
#endif

// Which surface extensions the loader has; VulkanDevice enables all of them (appendSurfaceExtensions).
struct SurfaceSupport {
    bool surface = false;
    bool win32 = false;
    bool xcb = false;
    bool wayland = false;

    // A window of some system can be presented to.
    bool any() const { return surface && (win32 || xcb || wayland); }
};
SurfaceSupport querySurfaceSupport(std::span<const VkExtensionProperties> available);

// VK_KHR_surface, then each window system that is there; nothing when !s.any().
void appendSurfaceExtensions(const SurfaceSupport& s, std::vector<const char*>& extensions);

// Looks at desc.windowSystem before any Vulkan call: Error{2} when it names no window system of Vulkan on this platform,
// Error{3} with the extension name when the loader lacks it. `vkError` makes the error of a failed Vulkan call
// (VulkanDevice::vkError: device loss, validation messages).
Result<VkSurfaceKHR> createSurface(VkInstance instance, const SurfaceSupport& s, const SwapchainDesc& desc,
                                   const std::function<Error(const char* what, VkResult r)>& vkError);

// The size of the swapchain images: currentExtent, or the wanted size clamped to the surface's limits when the surface has no
// size of its own (currentExtent 0xFFFFFFFF, Wayland).
VkExtent2D surfaceExtent(const VkSurfaceCapabilitiesKHR& caps, uint32_t wantedWidth, uint32_t wantedHeight);

// The window system's word that it took the last presented frame (plan F12 Task 7). A Wayland compositor gives none for a hidden
// window. A FIFO present may then wait for ever inside the driver: Mesa's does on a compositor without wp_fifo_v1. So the
// swapchain asks for the same word and presents the next frame only after it.
class FrameSignal {
public:
    virtual ~FrameSignal() = default;
    virtual void request() = 0;                // for the frame of the next present
    virtual bool wait(uint32_t timeoutMs) = 0; // true: no request is open
    virtual void forget() = 0;                 // the open request, if any
};
// Null when no present can wait like that. It uses the connection of the window: destroy it first.
std::unique_ptr<FrameSignal> createFrameSignal(const SwapchainDesc& desc);

} // namespace eng::rhi::vk
