// Window::create on Linux (plan F12 Task 5): which window system. WindowDesc::system, then the environment variable
// ENG_WINDOW_SYSTEM (x11 | wayland), then automatic: Wayland when WAYLAND_DISPLAY is set and it works, else X11. A compositor
// that draws no title bars is left for X11 (XWayland) too, when DISPLAY is set. A choice that was asked for and fails is an
// error; the automatic one says in the log why it left Wayland.
#include "platform/linux/WaylandWindow.h"
#include "platform/linux/X11Window.h"

#include "core/Log.h"

#include <cstdlib>
#include <string>
#include <string_view>

namespace eng::platform {

namespace {

const char* variable(const char* name) { // null for an empty one too
    const char* value = std::getenv(name);
    return value && *value ? value : nullptr;
}

} // namespace

rhi::Result<std::unique_ptr<Window>> Window::create(const WindowDesc& desc) {
    using rhi::WindowSystem;
    if (desc.markedMouseOnly) {
        return std::unexpected(rhi::Error{rhi::kExitUsage, "window: markedMouseOnly is Win32 only"});
    }
    WindowSystem system = desc.system.value_or(WindowSystem::Default);
    if (system == WindowSystem::Default) {
        if (const char* chosen = variable("ENG_WINDOW_SYSTEM")) {
            const std::string_view name = chosen;
            if (name != "x11" && name != "wayland") {
                return std::unexpected(rhi::Error{
                    rhi::kExitUsage, "window: ENG_WINDOW_SYSTEM must be x11 or wayland, got '" + std::string(name) + "'"});
            }
            system = name == "x11" ? WindowSystem::Xcb : WindowSystem::Wayland;
        }
    }
    switch (system) {
    case WindowSystem::Default: break;
    case WindowSystem::Xcb: return createX11Window(desc);
    case WindowSystem::Wayland: return createWaylandWindow(desc);
    default:
        return std::unexpected(rhi::Error{
            rhi::kExitUsage, std::string("window: the window system must be xcb or wayland on Linux, got ") + toString(system)});
    }
    if (!variable("WAYLAND_DISPLAY")) {
        return createX11Window(desc);
    }
    const bool haveX11 = variable("DISPLAY") != nullptr;
    auto window = createWaylandWindow(desc, /*needTitleBar=*/haveX11);
    if (window) {
        return window;
    }
    std::string_view reason = window.error().message;
    constexpr std::string_view kPrefix = "window: ";
    if (reason.starts_with(kPrefix)) {
        reason.remove_prefix(kPrefix.size());
    }
    if (!haveX11) {
        return std::unexpected(rhi::Error{rhi::kExitUsage, "window: wayland unavailable (" + std::string(reason) +
                                                               "), and there is no x11: DISPLAY is not set"});
    }
    ENG_LOG_INFO("window: wayland unavailable ({}), using x11", reason);
    return createX11Window(desc);
}

} // namespace eng::platform
