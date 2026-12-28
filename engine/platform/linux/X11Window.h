#pragma once
// The X11 window (plan F12 Task 5), xcb only.
#include "platform/Window.h"

#include <memory>
#include <string_view>

namespace eng::platform {

// Error{2} when there is no X server at DISPLAY.
rhi::Result<std::unique_ptr<Window>> createX11Window(const WindowDesc& desc);

// `Xft.dpi` / 96 of an X resource string (the RESOURCE_MANAGER property of the root window); 1.0 without a usable value.
float dpiScaleFromResources(std::string_view resources);

} // namespace eng::platform
