#pragma once
// Fingers -> the mouse events of platform::InputEvent (plan F11 Task 7), so that everything above the window (camera, debug UI,
// picking) works on a touch screen as it does with a mouse. No Android header: tested on every platform.
//
//   one finger    moved: left button drag; lifted soon and without moving: a click; held still: nothing
//   two fingers   moved: right button drag at the middle of them (pan); spread or pinched: the wheel, one notch per factor 1.1
//   a third finger, or one of two lifted: the gesture is over, and what the fingers do until all are up counts for nothing
//   all lifted    MouseLeave: there is no pointer over the window
#include <engine/Window.h>

#include <cstdint>
#include <span>
#include <vector>

namespace eng::platform {

struct Touch {
    int32_t id = 0; // the same finger keeps its id from down to up
    float x = 0.0f, y = 0.0f; // client pixels
};

class TouchInput {
public:
    static constexpr double kTapSeconds = 0.3;
    static constexpr float kNotch = 1.1f; // MouseWheel: a pinch by this factor is one notch

    // slop: how far a finger may move, in pixels, and still tap.
    explicit TouchInput(float slop = 16.0f) : slop_(slop) {}

    // The fingers that are on the screen now (all of them, in any order) -> the events since the last call.
    std::vector<InputEvent> feed(std::span<const Touch> touches, double timeSeconds);
    // The system took the gesture away: held buttons are released, no click.
    std::vector<InputEvent> cancel();

private:
    enum class Mode : uint8_t { None, Pressed, Drag, Two, Ignore }; // Pressed: one finger that may still become a tap

    void release(std::vector<InputEvent>& out);

    float slop_;
    Mode mode_ = Mode::None;
    Touch first_;            // where the finger went down
    double firstTime_ = 0.0;
    int32_t second_ = 0;     // Two: the ids are first_.id and second_
    float distance_ = 0.0f;  // Two: between the fingers at the last event
};

} // namespace eng::platform
