#pragma once
// What the viewer does differently on each operating system (plan F12 Task 9): HostWin32.cpp, HostPosix.cpp (Linux)
// and HostCocoa.mm (macOS, plan F13 Task 9).
#include "Image.h"

#include <engine/Window.h>

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace eng::viewer {

// main.cpp; the entry point (wmain, main) of the host file calls it with the command line in UTF-8 and returns its result.
int runViewer(const std::vector<std::string>& args);

std::tm localTime(std::time_t t);

#if defined(_WIN32)
inline constexpr const char* kConfigPlatform = "Windows"; // ConfigPaths::platform: Config/Windows/Windows*.ini
inline constexpr rhi::WindowSystem kPaneWindowSystem = rhi::WindowSystem::Win32;
#elif defined(__APPLE__)
inline constexpr const char* kConfigPlatform = "Mac";
inline constexpr rhi::WindowSystem kPaneWindowSystem = rhi::WindowSystem::MetalLayer;
#else
inline constexpr const char* kConfigPlatform = "Linux";
inline constexpr rhi::WindowSystem kPaneWindowSystem = rhi::WindowSystem::Xcb; // on a Wayland desktop: XWayland
#endif

// The frame counter that tests/viewer/run_viewer.py waits on from another process.
// Windows: the window property eng.Viewer.Frames. X11: the property _ENG_VIEWER_FRAMES (CARDINAL). Wayland, macOS: nothing.
void publishFrameCount(const platform::Window& window, uint64_t rendered);

// --- the window of --compare, which has no swapchain (Compare.cpp) ---

struct Pane {
    std::string title;
    const golden::Image* image = nullptr; // null or empty: black
    std::string note;                     // a second line of the title
};
// The panes side by side in equal columns, each under its title; an image is scaled to its column and keeps its shape. `wide`
// is a line of the whole width under the titles; empty: none. The window must be one of kPaneWindowSystem.
void paintPanes(const platform::Window& window, const std::vector<Pane>& panes, const std::string& wide);

// The part of the desktop that a window can use, in pixels.
platform::Window::Size workArea();

} // namespace eng::viewer
