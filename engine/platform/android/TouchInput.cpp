#include "platform/android/TouchInput.h"

#include <algorithm>
#include <cmath>

namespace eng::platform {

namespace {

InputEvent moveTo(float x, float y) {
    InputEvent e;
    e.type = InputEvent::Type::MouseMove;
    e.x = x;
    e.y = y;
    return e;
}

InputEvent button(int which, bool down) {
    InputEvent e;
    e.type = InputEvent::Type::MouseButton;
    e.button = which;
    e.down = down;
    return e;
}

InputEvent simple(InputEvent::Type type) {
    InputEvent e;
    e.type = type;
    return e;
}

// Fingers this close count as this far apart: a wheel step has an end.
float fingerDistance(const Touch& a, const Touch& b) {
    return std::max(1.0f, std::hypot(a.x - b.x, a.y - b.y));
}

} // namespace

void TouchInput::release(std::vector<InputEvent>& out) {
    if (mode_ == Mode::Drag) {
        out.push_back(button(0, false));
    } else if (mode_ == Mode::Two) {
        out.push_back(button(1, false));
    }
}

std::vector<InputEvent> TouchInput::feed(std::span<const Touch> touches, double timeSeconds) {
    std::vector<InputEvent> out;
    if (touches.empty()) {
        if (mode_ == Mode::None) {
            return out;
        }
        release(out);
        if (mode_ == Mode::Pressed && timeSeconds - firstTime_ <= kTapSeconds) {
            out.push_back(button(0, true));
            out.push_back(button(0, false));
        }
        mode_ = Mode::None;
        out.push_back(simple(InputEvent::Type::MouseLeave));
        return out;
    }
    const auto find = [&](int32_t id) -> const Touch* {
        const auto it = std::find_if(touches.begin(), touches.end(), [&](const Touch& t) { return t.id == id; });
        return it == touches.end() ? nullptr : &*it;
    };
    if (mode_ == Mode::Ignore) {
        return out;
    }
    if (mode_ == Mode::None && touches.size() == 1) {
        mode_ = Mode::Pressed;
        first_ = touches[0];
        firstTime_ = timeSeconds;
        out.push_back(moveTo(first_.x, first_.y));
        return out;
    }
    if (touches.size() == 2 && mode_ != Mode::Two) { // the second finger, or two at once
        release(out);
        mode_ = Mode::Two;
        first_ = touches[0];
        second_ = touches[1].id;
        distance_ = fingerDistance(touches[0], touches[1]);
        out.push_back(moveTo((touches[0].x + touches[1].x) * 0.5f, (touches[0].y + touches[1].y) * 0.5f));
        out.push_back(button(1, true));
        return out;
    }
    const Touch* a = find(first_.id);
    const Touch* b = mode_ == Mode::Two ? find(second_) : nullptr;
    const size_t wanted = mode_ == Mode::Two ? 2 : 1;
    if (touches.size() != wanted || !a || (wanted == 2 && !b)) { // another finger, or not the same ones
        release(out);
        mode_ = Mode::Ignore;
        return out;
    }
    if (mode_ == Mode::Two) {
        out.push_back(moveTo((a->x + b->x) * 0.5f, (a->y + b->y) * 0.5f));
        const float now = fingerDistance(*a, *b);
        if (now != distance_) {
            InputEvent wheel = simple(InputEvent::Type::MouseWheel);
            wheel.y = std::log(now / distance_) / std::log(kNotch);
            out.push_back(wheel);
            distance_ = now;
        }
        return out;
    }
    if (mode_ == Mode::Pressed) {
        if (std::hypot(a->x - first_.x, a->y - first_.y) <= slop_) {
            return out;
        }
        mode_ = Mode::Drag; // the pointer still is where the finger went down: the drag misses nothing
        out.push_back(button(0, true));
    }
    out.push_back(moveTo(a->x, a->y));
    return out;
}

std::vector<InputEvent> TouchInput::cancel() {
    std::vector<InputEvent> out;
    if (mode_ != Mode::None) {
        release(out);
        out.push_back(simple(InputEvent::Type::MouseLeave));
        mode_ = Mode::None;
    }
    return out;
}

} // namespace eng::platform
