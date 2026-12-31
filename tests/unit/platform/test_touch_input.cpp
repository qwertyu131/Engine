// Touch -> mouse events (plan F11 Task 7), on every platform: the code has no Android header.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "platform/android/TouchInput.h"

#include <doctest/doctest.h>

#include <cmath>
#include <format>
#include <string>
#include <vector>

using namespace eng::platform;

namespace {

// "move 10,20", "left down", "right up", "wheel 1.00", "leave", joined by "; ".
std::string text(const std::vector<InputEvent>& events) {
    std::string out;
    for (const InputEvent& e : events) {
        out += out.empty() ? "" : "; ";
        using T = InputEvent::Type;
        switch (e.type) {
        case T::MouseMove: out += std::format("move {},{}", e.x, e.y); break;
        case T::MouseButton: out += std::format("{} {}", e.button == 0 ? "left" : e.button == 1 ? "right" : "?", e.down ? "down" : "up"); break;
        case T::MouseWheel: out += std::format("wheel {:.2f}", e.y); break;
        case T::MouseLeave: out += "leave"; break;
        default: out += "?"; break;
        }
    }
    return out;
}

struct Fingers {
    TouchInput input{8.0f};
    double now = 100.0;
    std::string at(std::vector<Touch> touches, double after = 0.016) {
        now += after;
        return text(input.feed(touches, now));
    }
};

} // namespace

TEST_CASE("one finger: a tap is a click") {
    Fingers f;
    CHECK(f.at({{7, 100, 200}}) == "move 100,200");
    CHECK(f.at({{7, 104, 203}}) == ""); // a finger is never quite still
    CHECK(f.at({}) == "left down; left up; leave");
    CHECK(f.at({}) == "");
}

TEST_CASE("one finger: held still is no click") {
    Fingers f;
    CHECK(f.at({{0, 100, 200}}) == "move 100,200");
    CHECK(f.at({{0, 100, 200}}, 0.5) == "");
    CHECK(f.at({}) == "leave");
}

TEST_CASE("one finger: a drag starts where the finger went down") {
    Fingers f;
    CHECK(f.at({{0, 100, 200}}) == "move 100,200");
    CHECK(f.at({{0, 109, 200}}) == "left down; move 109,200");
    CHECK(f.at({{0, 100, 200}}) == "move 100,200"); // back at the start: still the drag
    CHECK(f.at({}) == "left up; leave");
}

TEST_CASE("two fingers: pan with the right button, pinch with the wheel") {
    Fingers f;
    CHECK(f.at({{0, 100, 100}}) == "move 100,100");
    CHECK(f.at({{0, 100, 100}, {1, 200, 100}}) == "move 150,100; right down");
    CHECK(f.at({{0, 110, 120}, {1, 210, 120}}) == "move 160,120");               // same distance: no wheel
    CHECK(f.at({{0, 105, 120}, {1, 215, 120}}) == "move 160,120; wheel 1.00");   // 100 -> 110 px
    CHECK(f.at({{1, 210, 120}, {0, 110, 120}}) == "move 160,120; wheel -1.00");  // and back, listed the other way round
    CHECK(f.at({{1, 210, 120}}) == "right up");
    CHECK(f.at({{1, 400, 400}}) == ""); // the finger that is left does not jump the camera
    CHECK(f.at({}) == "leave");
    CHECK(f.at({{0, 1, 2}}) == "move 1,2"); // and the next touch starts anew
}

TEST_CASE("two fingers: the wheel adds up to the whole pinch, however it is cut") {
    TouchInput input;
    std::vector<Touch> t{{0, 0, 0}, {1, 100, 0}};
    (void)input.feed(t, 0.0);
    float notches = 0.0f;
    for (float d = 101.0f; d <= 300.0f; d += 1.0f) {
        t[1].x = d;
        for (const InputEvent& e : input.feed(t, d)) {
            notches += e.type == InputEvent::Type::MouseWheel ? e.y : 0.0f;
        }
    }
    CHECK(notches == doctest::Approx(std::log(3.0) / std::log(1.1)).epsilon(1e-3));
    t[1].x = 0.0f; // on top of each other: finite
    for (const InputEvent& e : input.feed(t, 1000.0)) {
        CHECK(std::isfinite(e.y));
    }
}

TEST_CASE("the second finger releases the left button first") {
    Fingers f;
    (void)f.at({{0, 100, 100}});
    CHECK(f.at({{0, 150, 100}}) == "left down; move 150,100");
    CHECK(f.at({{0, 150, 100}, {1, 250, 100}}) == "left up; move 200,100; right down");
    CHECK(f.at({}) == "right up; leave");
}

TEST_CASE("three fingers, and a finger that was exchanged, end the gesture") {
    Fingers f;
    (void)f.at({{0, 0, 0}, {1, 100, 0}});
    CHECK(f.at({{0, 0, 0}, {1, 100, 0}, {2, 50, 50}}) == "right up");
    CHECK(f.at({{0, 0, 0}, {1, 120, 0}}) == "");
    CHECK(f.at({}) == "leave");
    (void)f.at({{0, 0, 0}});
    CHECK(f.at({{5, 300, 300}}) == ""); // no button was down
    CHECK(f.at({}) == "leave");
}

TEST_CASE("cancel releases what is held and is no click") {
    Fingers f;
    (void)f.at({{0, 0, 0}});
    CHECK(text(f.input.cancel()) == "leave");
    (void)f.at({{0, 0, 0}});
    (void)f.at({{0, 50, 0}});
    CHECK(text(f.input.cancel()) == "left up; leave");
    CHECK(text(f.input.cancel()) == "");
}
