#pragma once
// The Wayland window (plan F12 Task 6).
#include "platform/Window.h"

#include <memory>

namespace eng::platform {

// Error{2} when there is no compositor at WAYLAND_DISPLAY, or when it lacks what a window needs. `needTitleBar`: also when it
// draws no title bar (xdg-decoration); otherwise the window has none then, and the log says so (plan F12, D5).
rhi::Result<std::unique_ptr<Window>> createWaylandWindow(const WindowDesc& desc, bool needTitleBar = false);

} // namespace eng::platform
