// apps/viewer/TouchLayout (plan F11 Task 8): where the panel goes, and whose a touch is.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "TouchLayout.h"
#include "platform/android/TouchInput.h"

using namespace eng::viewer;
using eng::platform::InputEvent;
using eng::platform::Touch;
using T = InputEvent::Type;

namespace {

bool inside(const TouchLayout& l, float width, float height) {
    return l.panel.x >= 0 && l.panel.y >= 0 && l.panel.width > 0 && l.panel.height > 0 && l.panel.x + l.panel.width <= width &&
           l.panel.y + l.panel.height <= height;
}

bool overlaps(const TouchLayout& l) { return l.panel.x < float(l.imageWidth) && l.panel.y < float(l.imageHeight); }

struct Point {
    float x, y;
};

// What TouchInput makes of one finger that goes down, along `points` and up.
std::vector<InputEvent> finger(std::initializer_list<Point> points) {
    eng::platform::TouchInput input(8.0f);
    std::vector<InputEvent> all;
    double t = 0.0;
    for (const auto& [x, y] : points) {
        const Touch touch{1, x, y};
        for (const InputEvent& e : input.feed({&touch, 1}, t)) {
            all.push_back(e);
        }
        t += 0.02;
    }
    for (const InputEvent& e : input.feed({}, t)) {
        all.push_back(e);
    }
    return all;
}

size_t count(const std::vector<InputEvent>& events, T type) {
    size_t n = 0;
    for (const InputEvent& e : events) {
        n += e.type == type ? 1 : 0;
    }
    return n;
}

} // namespace

TEST_CASE("the panel lies beside the image from 600 dp on, else under it, and never over it") {
    struct Window {
        uint32_t width, height;
        float scale;
        bool beside;
    };
    for (const Window w : {Window{320, 640, 1.0f, false}, Window{640, 320, 1.0f, true}, Window{1080, 2400, 2.625f, false},
                           Window{2400, 1080, 2.625f, true}, Window{1600, 2560, 2.0f, true}, Window{2560, 1600, 2.0f, true},
                           Window{599, 900, 1.0f, false}, Window{600, 900, 1.0f, true}, Window{800, 1000, 2.0f, false}}) {
        for (const Insets insets : {Insets{}, Insets{30, 50, 40, 60, 90}}) {
            CAPTURE(w.width);
            CAPTURE(w.height);
            const TouchLayout l = touchLayout(w.width, w.height, w.scale, insets, true);
            CHECK(l.open);
            CHECK(l.beside == w.beside);
            CHECK(inside(l, float(w.width) - insets.right, float(w.height) - insets.bottom));
            CHECK_FALSE(overlaps(l));
            CHECK(l.imageWidth * l.imageHeight >= w.width * w.height * 0.3);
            if (l.beside) {
                CHECK(l.imageHeight == w.height);
                CHECK(l.panel.width >= 319.0f * w.scale);
                CHECK(l.panel.y == insets.top + insets.buttons);
            } else {
                CHECK(l.imageWidth == w.width);
            }
        }
    }
    const TouchLayout closed = touchLayout(1600, 2560, 2.0f, {}, false);
    CHECK_FALSE(closed.open);
    CHECK(closed.imageWidth == 1600);
    CHECK(closed.imageHeight == 2560);
}

TEST_CASE("a tap and a sideways drag reach the panel as the mouse does") {
    const TouchLayout l = touchLayout(1000, 800, 1.0f, {}, true); // panel from x = 600
    TouchRouter router;
    const TouchEvents tap = router.feed(finger({{700, 400}}), l, false, 80.0f);
    CHECK(tap.image.empty());
    REQUIRE(tap.panel.size() == 4); // move, press, release, leave
    CHECK((tap.panel[1].type == T::MouseButton));
    CHECK(tap.panel[1].down);
    CHECK((tap.panel[2].type == T::MouseButton));
    CHECK_FALSE(tap.panel[2].down);
    CHECK((tap.panel[3].type == T::MouseLeave));

    const TouchEvents drag = router.feed(finger({{700, 400}, {720, 405}, {760, 460}}), l, false, 80.0f);
    CHECK(drag.image.empty());
    CHECK(count(drag.panel, T::MouseWheel) == 0);
    REQUIRE(count(drag.panel, T::MouseButton) == 2);
    CHECK(drag.panel[1].down); // before the pointer moves: at the place where the finger went down
    CHECK(drag.panel[2].x == 720);
}

TEST_CASE("up and down scrolls, and presses nothing") {
    const TouchLayout l = touchLayout(1000, 800, 1.0f, {}, true);
    TouchRouter router;
    const TouchEvents e = router.feed(finger({{700, 400}, {702, 380}, {760, 340}}), l, false, 80.0f);
    CHECK(e.image.empty());
    CHECK(count(e.panel, T::MouseButton) == 0);
    float notches = 0.0f;
    for (const InputEvent& i : e.panel) {
        notches += i.type == T::MouseWheel ? i.y : 0.0f;
    }
    CHECK(notches == doctest::Approx(-60.0f / 80.0f)); // the finger moves up, the contents too
    CHECK(count(e.panel, T::MouseMove) == 1);
}

TEST_CASE("a touch stays with what it began on") {
    const TouchLayout l = touchLayout(1000, 800, 1.0f, {}, true);
    TouchRouter router;
    const std::vector<InputEvent> out = finger({{300, 400}, {500, 400}, {800, 400}}); // from the image over the panel
    const TouchEvents image = router.feed(out, l, false, 80.0f);
    CHECK(image.panel.empty());
    CHECK(image.image.size() == out.size());
    // Not split by the frames that the events come in.
    TouchEvents one;
    for (const InputEvent& e : finger({{700, 400}, {500, 402}, {300, 404}})) {
        const TouchEvents part = router.feed({&e, 1}, l, false, 80.0f);
        CHECK(part.image.empty());
        one.panel.insert(one.panel.end(), part.panel.begin(), part.panel.end());
    }
    CHECK(count(one.panel, T::MouseButton) == 2);
    CHECK(count(one.panel, T::MouseMove) == 3);
    // An open list closes when the image is tapped; the camera does not see that.
    CHECK(router.feed(finger({{100, 100}}), l, true, 80.0f).image.empty());
    CHECK(router.feed(finger({{100, 100}}), l, false, 80.0f).panel.empty());
}

TEST_CASE("two fingers on the panel do nothing, on the image they are the camera's") {
    const TouchLayout l = touchLayout(1000, 800, 1.0f, {}, true);
    for (const float x : {100.0f, 700.0f}) {
        eng::platform::TouchInput input(8.0f);
        TouchRouter router;
        std::vector<InputEvent> all;
        for (int i = 0; i < 4; ++i) {
            const Touch touches[2] = {{1, x, 300.0f}, {2, x, 400.0f + 20.0f * float(i)}};
            const auto e = input.feed(touches, 0.02 * i);
            all.insert(all.end(), e.begin(), e.end());
        }
        const TouchEvents e = router.feed(all, l, false, 80.0f);
        CHECK(count(e.panel, T::MouseWheel) + count(e.panel, T::MouseButton) == 0);
        CHECK(count(e.image, T::MouseWheel) == (x < 600 ? 3 : 0));
    }
}
