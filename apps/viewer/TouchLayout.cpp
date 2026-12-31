#include "TouchLayout.h"

#include <algorithm>
#include <cmath>

namespace eng::viewer {

using platform::InputEvent;

TouchLayout touchLayout(uint32_t width, uint32_t height, float dpiScale, const Insets& insets, bool open) {
    TouchLayout l;
    l.imageWidth = width;
    l.imageHeight = height;
    if (!open || width == 0 || height == 0) {
        return l;
    }
    l.open = true;
    const float w = float(width), h = float(height);
    l.beside = w >= kWideDp * dpiScale;
    if (l.beside) {
        const float panel = std::clamp(w * 0.4f, 320.0f * dpiScale, 400.0f * dpiScale);
        l.imageWidth = std::max(1u, static_cast<uint32_t>(w - panel - insets.right));
        l.panel = {float(l.imageWidth), insets.top + insets.buttons, w - insets.right - float(l.imageWidth), 0.0f};
        l.panel.height = std::max(1.0f, h - insets.bottom - l.panel.y);
    } else {
        l.imageHeight = std::max(1u, static_cast<uint32_t>(h * 0.45f));
        l.panel = {insets.left, float(l.imageHeight), std::max(1.0f, w - insets.left - insets.right), 0.0f};
        l.panel.height = std::max(1.0f, h - insets.bottom - l.panel.y);
    }
    return l;
}

TouchEvents TouchRouter::feed(std::span<const InputEvent> events, const TouchLayout& layout, bool listOpen, float wheelStep) {
    using T = InputEvent::Type;
    TouchEvents out;
    for (const InputEvent& e : events) {
        if (e.type == T::Focus) {
            out.panel.push_back(e);
            continue;
        }
        if (e.type == T::MouseLeave) { // every finger is up
            (owner_ == Owner::Image ? out.image : out.panel).push_back(e);
            owner_ = Owner::None;
            pressed_ = false;
            continue;
        }
        if (owner_ == Owner::None && e.type == T::MouseMove) {
            owner_ = listOpen || (layout.open && layout.panel.contains(e.x, e.y)) ? Owner::Panel : Owner::Image;
            x_ = e.x;
            y_ = e.y;
        }
        if (owner_ == Owner::Image) {
            out.image.push_back(e);
            continue;
        }
        if (owner_ == Owner::None || (e.type == T::MouseButton && e.button != 0) || e.type == T::MouseWheel) {
            continue; // two fingers have no meaning on the panel
        }
        if (e.type == T::MouseButton && e.down) {
            pressed_ = true;
        } else if (e.type == T::MouseButton) {
            if (owner_ == Owner::Panel) {
                if (pressed_) { // a tap
                    InputEvent down = e;
                    down.down = true;
                    out.panel.push_back(down);
                }
                out.panel.push_back(e);
            }
            pressed_ = false;
        } else if (e.type == T::MouseMove) {
            const float dx = e.x - x_, dy = e.y - y_;
            if (pressed_) {
                pressed_ = false;
                if (std::abs(dy) > std::abs(dx)) {
                    owner_ = Owner::Scroll;
                } else {
                    InputEvent down;
                    down.type = T::MouseButton;
                    down.down = true;
                    out.panel.push_back(down);
                }
            }
            if (owner_ == Owner::Scroll) { // the pointer stays where the finger went down, on what is to scroll
                InputEvent wheel;
                wheel.type = T::MouseWheel;
                wheel.y = dy / std::max(1.0f, wheelStep);
                out.panel.push_back(wheel);
            } else {
                out.panel.push_back(e);
            }
            x_ = e.x;
            y_ = e.y;
        }
    }
    return out;
}

} // namespace eng::viewer
