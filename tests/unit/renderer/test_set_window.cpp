// Renderer::setWindow without a window (plan F11 Task 3). With one: the Android app in the emulator
// (scripts/ci/android_app.py), which loses its window with every HOME press.
#include "FacadeTestUtil.h"

TEST_SUITE("renderer.set_window") {

TEST_CASE("setWindow is Error{2} offscreen and after finish(), and changes nothing") {
    auto r = eng::Renderer::create(facade_test::g_desc);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    eng::Renderer& renderer = **r;
    REQUIRE(renderer.renderFrame().has_value());

    const eng::NativeWindow window{reinterpret_cast<void*>(0x1234)}; // never used
    for (const eng::NativeWindow& w : {window, eng::NativeWindow{}}) {
        const auto refused = renderer.setWindow(w, 64, 64);
        REQUIRE_FALSE(refused.has_value());
        CHECK(refused.error().exitCode == 2);
        CHECK(refused.error().message == "setWindow: the renderer was created without a window");
    }
    REQUIRE(renderer.renderFrame().has_value());
    const auto image = renderer.readback();
    REQUIRE(image.has_value());
    CHECK(image->width == facade_test::g_desc.width);

    REQUIRE(renderer.finish().has_value());
    const auto late = renderer.setWindow(window, 64, 64);
    REQUIRE_FALSE(late.has_value());
    CHECK(late.error().exitCode == 2);
}

} // TEST_SUITE
