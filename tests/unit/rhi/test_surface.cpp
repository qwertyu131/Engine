// Window surfaces of the Vulkan backend (plan F12 Task 4): the functions that need no window, no device and no loader.
#if defined(ENG_RHI_HAS_VULKAN)

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define VK_USE_PLATFORM_WIN32_KHR // volk.h declares vkCreateWin32SurfaceKHR only with it
#endif

#include "RhiTestEnv.h"
#include "rhi/vulkan/VkSurface.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace eng::rhi;
using namespace eng::rhi::vk;

namespace {

VkSurfaceCapabilitiesKHR caps(VkExtent2D current, VkExtent2D min = {1, 1}, VkExtent2D max = {16384, 16384}) {
    VkSurfaceCapabilitiesKHR c{};
    c.currentExtent = current;
    c.minImageExtent = min;
    c.maxImageExtent = max;
    return c;
}

std::vector<VkExtensionProperties> loaderWith(const std::vector<std::string>& names) {
    std::vector<VkExtensionProperties> out;
    for (const std::string& n : names) {
        VkExtensionProperties p{};
        std::memcpy(p.extensionName, n.c_str(), n.size() + 1);
        out.push_back(p);
    }
    return out;
}

std::vector<std::string> enabled(const SurfaceSupport& s) {
    std::vector<const char*> names;
    appendSurfaceExtensions(s, names);
    return {names.begin(), names.end()};
}

// For the calls that createSurface refuses before it reaches Vulkan.
Error noVulkanCall(const char* what, VkResult) {
    FAIL_CHECK("a Vulkan call was made: ", what);
    return {};
}

} // namespace

TEST_SUITE("rhi.surface") {

TEST_CASE("surfaceExtent: the surface's own size wins") {
    const VkExtent2D e = surfaceExtent(caps({800, 600}), 1, 1);
    CHECK(e.width == 800);
    CHECK(e.height == 600);
    // A minimised window on Windows: 0 x 0 stays 0 x 0 (no swapchain images).
    CHECK(surfaceExtent(caps({0, 0}), 1280, 720).width == 0);
}

TEST_CASE("surfaceExtent: a surface without a size (Wayland) takes the wanted size, clamped") {
    constexpr VkExtent2D none{0xFFFFFFFF, 0xFFFFFFFF};
    const VkExtent2D e = surfaceExtent(caps(none, {1, 1}, {4096, 4096}), 1280, 720);
    CHECK(e.width == 1280);
    CHECK(e.height == 720);
    CHECK(surfaceExtent(caps(none, {1, 1}, {1024, 1024}), 1280, 720).width == 1024);
    CHECK(surfaceExtent(caps(none, {1, 1}, {1024, 1024}), 1280, 720).height == 720);
    CHECK(surfaceExtent(caps(none, {64, 32}, {1024, 1024}), 0, 0).width == 64);
    CHECK(surfaceExtent(caps(none, {64, 32}, {1024, 1024}), 0, 0).height == 32);
}

// Plan F11 Task 3. A window on Windows and Linux can always be opaque; Android's surface has only INHERIT.
TEST_CASE("pickCompositeAlpha: opaque, else as the window system does it, else the first there is") {
    constexpr VkCompositeAlphaFlagsKHR opaque = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, inherit = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR,
                                       pre = VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR, post = VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR;
    CHECK(pickCompositeAlpha(opaque) == VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR);
    CHECK(pickCompositeAlpha(opaque | inherit | pre) == VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR);
    CHECK(pickCompositeAlpha(inherit) == VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR);
    CHECK(pickCompositeAlpha(inherit | pre) == VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR);
    CHECK(pickCompositeAlpha(pre | post) == VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR);
}

// Decision D6 = A: a turned phone's image is turned by the system.
TEST_CASE("pickPreTransform: the image as it is, when the surface takes it") {
    VkSurfaceCapabilitiesKHR c = caps({1080, 2400});
    c.currentTransform = VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR;
    c.supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR | VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR;
    CHECK(pickPreTransform(c) == VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR);
    c.supportedTransforms = VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR;
    CHECK(pickPreTransform(c) == VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR);
}

// Such a surface answers every present with VK_SUBOPTIMAL_KHR: building the swapchain again would change nothing.
TEST_CASE("swapchainFits: suboptimal only because the system turns the image") {
    VkSurfaceCapabilitiesKHR c = caps({1080, 2400});
    c.supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR | VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR;
    c.currentTransform = VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR;
    CHECK(swapchainFits(c, {1080, 2400}, VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR));
    CHECK_FALSE(swapchainFits(c, {2400, 1080}, VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR)); // the window turned: another size
    c.currentTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;                         // suboptimal for another reason
    CHECK_FALSE(swapchainFits(c, {1080, 2400}, VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR));
}

// Android answers with the size of the last presented image until the next present: after a turn that is the old size, while the
// window already knows the new one.
TEST_CASE("surfaceExtent: on Android the host's size wins") {
    CHECK(surfaceExtent(caps({640, 320}, {1, 1}, {4096, 4096}), 320, 640, true).height == 640);
    CHECK(surfaceExtent(caps({640, 320}, {1, 1}, {4096, 4096}), 9000, 640, true).width == 4096);
    CHECK(surfaceExtent(caps({640, 320}, {1, 1}, {4096, 4096}), 0, 0, true).width == 640); // the host does not know it
    VkSurfaceCapabilitiesKHR c = caps({640, 320});
    c.supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    c.currentTransform = VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR;
    CHECK(swapchainFits(c, {320, 640}, VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR, true));
}

TEST_CASE("querySurfaceSupport: what the loader offers") {
    const SurfaceSupport none = querySurfaceSupport({});
    CHECK_FALSE(none.surface);
    CHECK_FALSE(none.any());

    const auto linuxLoader = loaderWith({"VK_KHR_wayland_surface", "VK_EXT_debug_utils", "VK_KHR_xcb_surface", "VK_KHR_surface"});
    const SurfaceSupport s = querySurfaceSupport(linuxLoader);
    CHECK(s.surface);
    CHECK(s.xcb);
    CHECK(s.wayland);
    CHECK_FALSE(s.win32);
    CHECK(s.any());

    // A window system without VK_KHR_surface, and VK_KHR_surface without a window system, are both of no use.
    CHECK_FALSE(querySurfaceSupport(loaderWith({"VK_KHR_xcb_surface"})).any());
    CHECK_FALSE(querySurfaceSupport(loaderWith({"VK_KHR_surface"})).any());
}

TEST_CASE("appendSurfaceExtensions: VK_KHR_surface first, then what is there") {
    CHECK(enabled(querySurfaceSupport(loaderWith({"VK_KHR_win32_surface", "VK_KHR_surface"}))) ==
          std::vector<std::string>{"VK_KHR_surface", "VK_KHR_win32_surface"});
    CHECK(enabled(querySurfaceSupport(loaderWith({"VK_KHR_wayland_surface", "VK_KHR_xcb_surface", "VK_KHR_surface"}))) ==
          std::vector<std::string>{"VK_KHR_surface", "VK_KHR_xcb_surface", "VK_KHR_wayland_surface"});
    CHECK(enabled(querySurfaceSupport(loaderWith({"VK_KHR_android_surface", "VK_KHR_surface"}))) ==
          std::vector<std::string>{"VK_KHR_surface", "VK_KHR_android_surface"});
    CHECK(enabled(querySurfaceSupport(loaderWith({"VK_KHR_surface"}))).empty());
    CHECK(enabled(querySurfaceSupport(loaderWith({"VK_KHR_win32_surface"}))).empty());
}

TEST_CASE("createSurface: a window system that the loader lacks is Error{3} with the extension's name") {
    SwapchainDesc d;
    d.nativeWindow = reinterpret_cast<void*>(0x1234); // never used: refused before any Vulkan call
    d.nativeDisplay = reinterpret_cast<void*>(0x1234);
    struct Case {
        WindowSystem system;
        const char* extension;
    };
    for (const Case& c : {Case{WindowSystem::Win32, "VK_KHR_win32_surface"}, Case{WindowSystem::Xcb, "VK_KHR_xcb_surface"},
                          Case{WindowSystem::Wayland, "VK_KHR_wayland_surface"},
                          Case{WindowSystem::AndroidNative, "VK_KHR_android_surface"}}) {
        CAPTURE(c.extension);
        d.windowSystem = c.system;
        const auto r = createSurface(VK_NULL_HANDLE, querySurfaceSupport(loaderWith({"VK_KHR_surface"})), d, noVulkanCall);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 3);
        CHECK(r.error().message.find(c.extension) != std::string::npos);
    }
}

TEST_CASE("createSurface: xcb and Wayland need nativeDisplay too") { // the windows themselves: test_swapchain_linux.cpp
    const SurfaceSupport all{.surface = true, .win32 = true, .xcb = true, .wayland = true};
    SwapchainDesc d;
    d.nativeWindow = reinterpret_cast<void*>(0x1234);
    for (const WindowSystem system : {WindowSystem::Xcb, WindowSystem::Wayland}) {
        d.windowSystem = system;
        d.nativeDisplay = nullptr;
        const auto r = createSurface(VK_NULL_HANDLE, all, d, noVulkanCall);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
        CHECK(r.error().message ==
              std::string("vulkan: a ") + toString(system) + " window needs SwapchainDesc::nativeDisplay");
#ifdef _WIN32
        // A loader that has the extension on a platform whose build does not.
        d.nativeDisplay = d.nativeWindow;
        const auto other = createSurface(VK_NULL_HANDLE, all, d, noVulkanCall);
        REQUIRE_FALSE(other.has_value());
        CHECK(other.error().exitCode == 3);
        CHECK(other.error().message == std::string("vulkan: this build has no surface for a ") + toString(system) + " window");
#endif
    }
}

TEST_CASE("createSurface: a window system that Vulkan has no surface for, and Default") {
    const SurfaceSupport none;
    SwapchainDesc d;
    d.nativeWindow = reinterpret_cast<void*>(0x1234);
    d.windowSystem = WindowSystem::MetalLayer;
    const auto metal = createSurface(VK_NULL_HANDLE, none, d, noVulkanCall);
    REQUIRE_FALSE(metal.has_value());
    CHECK(metal.error().exitCode == 2);
    CHECK(metal.error().message == "vulkan: no surface for a metal-layer window");

    d.windowSystem = WindowSystem::Default;
    const auto r = createSurface(VK_NULL_HANDLE, none, d, noVulkanCall);
    REQUIRE_FALSE(r.has_value());
#ifdef _WIN32
    CHECK(r.error().exitCode == 3); // Default is Win32
    CHECK(r.error().message.find("VK_KHR_win32_surface") != std::string::npos);
#elif defined(__ANDROID__)
    CHECK(r.error().exitCode == 3); // Default is AndroidNative
    CHECK(r.error().message.find("VK_KHR_android_surface") != std::string::npos);
#else
    CHECK(r.error().exitCode == 2);
    CHECK(r.error().message == "vulkan: SwapchainDesc::windowSystem must be xcb or wayland");
#endif
}

} // TEST_SUITE

TEST_SUITE("rhi.vulkan") {

TEST_CASE("createSwapchain looks at SwapchainDesc::windowSystem") {
    auto dev = createDevice(eng::rhi::test::currentBackend().desc);
    REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
    SwapchainDesc d;
    d.nativeWindow = d.nativeDisplay = reinterpret_cast<void*>(0x1234); // never used
#if defined(_WIN32) || defined(__ANDROID__) // Default has a window system there, which would use the handle
    d.windowSystem = WindowSystem::Wayland;
    const int exitCode = 3;
    const std::string text = "VK_KHR_wayland_surface";
#else
    d.windowSystem = WindowSystem::Default;
    const int exitCode = 2;
    const std::string text = "SwapchainDesc::windowSystem must be xcb or wayland";
#endif
    const auto sc = (*dev)->createSwapchain(d);
    REQUIRE_FALSE(sc.has_value());
    CHECK(sc.error().exitCode == exitCode);
    CHECK_MESSAGE(sc.error().message.find(text) != std::string::npos, sc.error().message);
    CHECK((*dev)->validationErrorCount() == 0);
}

#ifdef _WIN32
TEST_CASE("createSwapchain: a failed vkCreateWin32SurfaceKHR is a Vulkan error like any other") {
    auto dev = createDevice(eng::rhi::test::currentBackend().desc);
    REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
    SwapchainDesc d;
    d.nativeWindow = reinterpret_cast<void*>(0x1234); // the replaced function does not look at it
    struct Restore {
        PFN_vkCreateWin32SurfaceKHR real = vkCreateWin32SurfaceKHR;
        ~Restore() { vkCreateWin32SurfaceKHR = real; }
    } restore;
    REQUIRE(restore.real != nullptr);

    // The driver or a layer rejects the call without a message to the debug callback: exit 4 all the same.
    vkCreateWin32SurfaceKHR = [](VkInstance, const VkWin32SurfaceCreateInfoKHR*, const VkAllocationCallbacks*,
                                 VkSurfaceKHR*) -> VkResult { return VK_ERROR_VALIDATION_FAILED_EXT; };
    const auto rejected = (*dev)->createSwapchain(d);
    REQUIRE_FALSE(rejected.has_value());
    CHECK(rejected.error().exitCode == 4);
    CHECK_MESSAGE(rejected.error().message.starts_with(
                      "vulkan: vkCreateWin32SurfaceKHR failed (VK_ERROR_VALIDATION_FAILED_EXT); "),
                  rejected.error().message);

    vkCreateWin32SurfaceKHR = [](VkInstance, const VkWin32SurfaceCreateInfoKHR*, const VkAllocationCallbacks*,
                                 VkSurfaceKHR*) -> VkResult { return VK_ERROR_DEVICE_LOST; };
    const auto lost = (*dev)->createSwapchain(d);
    REQUIRE_FALSE(lost.has_value());
    CHECK(lost.error().exitCode == 5);
    CHECK(lost.error().message == "vulkan: vkCreateWin32SurfaceKHR failed: VK_ERROR_DEVICE_LOST");
    const auto after = (*dev)->submitAndWait(); // the device knows it
    REQUIRE_FALSE(after.has_value());
    CHECK(after.error().message == "vulkan: device lost");
}
#endif

} // TEST_SUITE

#endif // ENG_RHI_HAS_VULKAN
