#pragma once
// Where the viewer's panel goes on a touch screen, and what a finger on it does (plan F11 Task 8). No ImGui and no Android
// here: tested on every platform (tests/unit/platform/test_touch_layout.cpp).
//
//   window of 600 dp and more in width   the panel at its right edge, over the whole height; the image has the rest
//   narrower                             the panel in the lower part, over the whole width; the image has the part above it
//   panel closed                         the image has the whole window
// So the panel never lies over the image (Renderer::setImageSize).
#include <engine/Window.h>

#include <cstdint>
#include <span>
#include <vector>

namespace eng::viewer {

struct Insets { // parts of the window under the system's bars and the camera cut-out, in pixels
    float left = 0, top = 0, right = 0, bottom = 0;
    // The height of the app's own buttons at the top right corner, below `top`: the panel begins under them.
    float buttons = 0;
    bool operator==(const Insets&) const = default;
};

struct TouchRect {
    float x = 0, y = 0, width = 0, height = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + width && py < y + height; }
};

struct TouchLayout {
    uint32_t imageWidth = 0, imageHeight = 0; // from the top left corner of the window
    TouchRect panel; // without the insets
    bool open = false;
    bool beside = false; // the panel is right of the image, not under it
};

inline constexpr float kWideDp = 600.0f;
// width, height: the window in pixels; dpiScale: pixels per dp.
TouchLayout touchLayout(uint32_t width, uint32_t height, float dpiScale, const Insets& insets, bool open);

// Shares the events of the window between the panel and the camera. A touch belongs, from its beginning to its end, to what is
// under its first finger. On the panel a finger that moves up or down scrolls (as the mouse wheel does), also when it began on a
// slider; one that moves sideways drags. An open list of the panel takes every touch.
struct TouchEvents {
    std::vector<platform::InputEvent> panel, image;
};
class TouchRouter {
public:
    // `events`: of platform::Window::takeEvents on a touch screen (platform/android/TouchInput.h). `listOpen`: an ImGui popup is
    // open. `wheelStep`: the pixels that ImGui scrolls for one notch.
    TouchEvents feed(std::span<const platform::InputEvent> events, const TouchLayout& layout, bool listOpen, float wheelStep);

private:
    enum class Owner : uint8_t { None, Image, Panel, Scroll };
    Owner owner_ = Owner::None;
    bool pressed_ = false; // Panel: the button is down and nobody knows yet whether the finger drags or scrolls
    float x_ = 0.0f, y_ = 0.0f;
};

} // namespace eng::viewer
