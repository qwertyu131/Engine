// Renderer::setWindow (plan F11 Task 3): without a window everywhere, with two of them on Windows. On Android the app does it in
// the emulator (scripts/ci/android_app.py), which loses its window with every HOME press.
#include "FacadeTestUtil.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace {

// Never shown: the frames are read back from the swapchain.
struct TestWindow {
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"set_window test", WS_POPUP, 0, 0, kWidth, kHeight,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    TestWindow() { REQUIRE(hwnd != nullptr); }
    ~TestWindow() { DestroyWindow(hwnd); }
    TestWindow(const TestWindow&) = delete;
    TestWindow& operator=(const TestWindow&) = delete;

    eng::NativeWindow native() const { return {hwnd}; }

    static constexpr int kWidth = 160, kHeight = 120;
};

eng::Image captured(facade_test::Fixture& f) {
    f.r->requestCapture();
    const auto drawn = f.r->renderFrame();
    REQUIRE_MESSAGE(drawn.has_value(), (drawn ? std::string() : drawn.error().message));
    auto image = f.r->readback();
    REQUIRE_MESSAGE(image.has_value(), (image ? std::string() : image.error().message));
    return std::move(*image);
}

} // namespace
#endif

TEST_SUITE("renderer.set_window") {

#if defined(_WIN32)
TEST_CASE("setWindow: nothing is drawn without a window, and another one shows the same model") {
    using facade_test::Fixture;
    constexpr uint32_t w = TestWindow::kWidth, h = TestWindow::kHeight;
    auto window = std::make_unique<TestWindow>();
    eng::RendererDesc d = facade_test::g_desc;
    d.width = w;
    d.height = h;
    d.shaderDir = facade_test::u8(ENG_TEST_SHADER_LIB_DIR);
    d.assetDir = facade_test::u8(ENG_TEST_ASSET_DIR);
    d.window = window->native();
    auto r = eng::Renderer::create(d);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    Fixture f{std::move(*r), {}, {}, {}};
    auto asset = f.r->loadAsset(facade_test::sample("BoxTextured"));
    REQUIRE_MESSAGE(asset.has_value(), (asset ? std::string() : asset.error().message));
    auto scene = f.r->instantiate(*asset);
    REQUIRE_MESSAGE(scene.has_value(), (scene ? std::string() : scene.error().message));
    f.r->setCamera(f.r->fitCamera(*scene, float(w) / float(h)));

    const eng::Image first = captured(f);
    REQUIRE(first.width == w);
    REQUIRE(first.height == h);
    // The model is in the picture: its middle is not the corner's background.
    const size_t middle = (size_t(h / 2) * w + w / 2) * 4;
    REQUIRE_FALSE(std::equal(first.rgba8.begin(), first.rgba8.begin() + 3, first.rgba8.begin() + ptrdiff_t(middle)));

    // No window: the frame succeeds, and there is no picture.
    REQUIRE(f.r->setWindow({}, 0, 0).has_value());
    window.reset(); // no longer in use
    f.r->requestCapture();
    REQUIRE(f.r->renderFrame().has_value());
    const auto none = f.r->readback();
    REQUIRE_FALSE(none.has_value());
    CHECK(none.error().exitCode == 2);

    // Another window, with nothing loaded again.
    window = std::make_unique<TestWindow>();
    REQUIRE(f.r->setWindow(window->native(), w, h).has_value());
    CHECK(captured(f).rgba8 == first.rgba8);

    for (int round = 0; round < 20; ++round) {
        CAPTURE(round);
        auto next = std::make_unique<TestWindow>();
        if (round % 2 == 0) { // every other round: from window to window, without a time between them
            REQUIRE(f.r->setWindow({}, 0, 0).has_value());
            REQUIRE(f.r->renderFrame().has_value());
        }
        const uint32_t width = round % 4 == 1 ? w / 2 : w;
        const auto changed = f.r->setWindow(next->native(), width, h);
        REQUIRE_MESSAGE(changed.has_value(), (changed ? std::string() : changed.error().message));
        window = std::move(next); // destroys the old one
        const auto drawn = f.r->renderFrame();
        REQUIRE_MESSAGE(drawn.has_value(), (drawn ? std::string() : drawn.error().message));
        CHECK(f.r->validationErrorCount() == 0);
    }
    CHECK(captured(f).rgba8 == first.rgba8);
    facade_test::done(f);
}
#endif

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
