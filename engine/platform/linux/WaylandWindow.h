#pragma once
// The Wayland window (plan F12 Task 6).
#include "platform/Window.h"

#include <memory>

namespace eng::platform {

// Error{2} when there is no compositor at WAYLAND_DISPLAY, or when it lacks what a window needs.
rhi::Result<std::unique_ptr<Window>> createWaylandWindow(const WindowDesc& desc);

} // namespace eng::platform
