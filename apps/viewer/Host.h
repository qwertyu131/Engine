#pragma once
// What the viewer does differently on each operating system (plan F12 Task 9): HostWin32.cpp.
#include "Image.h"

#include <engine/Window.h>

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

namespace eng::viewer {

// main.cpp; the entry point (wmain) of the host file calls it with the command line in UTF-8 and returns its result.
int runViewer(const std::vector<std::string>& args);

std::tm localTime(std::time_t t);

// The frame counter that tests/viewer/run_viewer.py waits on from another process.
// Windows: the window property eng.Viewer.Frames.
void publishFrameCount(const platform::Window& window, uint64_t rendered);

// --- the window of --compare, which has no swapchain (Compare.cpp) ---

struct Pane {
    std::string title;
    const golden::Image* image = nullptr; // null or empty: black
};
// The panes side by side in equal columns, each under its title; an image is scaled to its column and keeps its shape.
void paintPanes(const platform::Window& window, const std::vector<Pane>& panes);

// The part of the desktop that a window can use, in pixels.
platform::Window::Size workArea();

} // namespace eng::viewer
