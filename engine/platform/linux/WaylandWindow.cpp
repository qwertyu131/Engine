#include "platform/linux/WaylandWindow.h"

namespace eng::platform {

rhi::Result<std::unique_ptr<Window>> createWaylandWindow(const WindowDesc&) { // follows in plan F12 Task 6
    return std::unexpected(rhi::Error{rhi::kExitUsage, "window: the Wayland window is not built"});
}

} // namespace eng::platform
