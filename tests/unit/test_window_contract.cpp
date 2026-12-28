// The window-handle contract of the facade (plan F12 Task 1): which API a native window handle belongs to, with an optional
// display handle, and the enumerator values that the phases F10, F12 and F13 rely on. No GPU; registered on every platform.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <engine/Renderer.h>
#include <engine/Window.h>

#include <string>

namespace {

// A host's own Window: the three handle functions are what nativeWindowOf reads.
class FakeWindow final : public eng::platform::Window {
public:
    void* nativeHandle() const override { return reinterpret_cast<void*>(0x10); }
    void* nativeDisplay() const override { return reinterpret_cast<void*>(0x20); }
    eng::rhi::WindowSystem windowSystem() const override { return eng::rhi::WindowSystem::Xcb; }
    void pollEvents() override {}
    void waitEvents(uint32_t) override {}
    Size size() const override { return {}; }
    Position position() const override { return {}; }
    bool minimized() const override { return false; }
    bool shouldClose() const override { return false; }
    float dpiScale() const override { return 1.0f; }
    std::vector<eng::platform::InputEvent> takeEvents() override { return {}; }
    std::vector<std::string> takeDroppedFiles() override { return {}; }
    void setClientSize(uint32_t, uint32_t) override {}
    void minimize() override {}
    void restore() override {}
};

} // namespace

TEST_CASE("NativeWindow: aggregate use from 1.3 keeps its meaning") {
    eng::NativeWindow w{reinterpret_cast<void*>(0x1234)};
    CHECK(w.handle == reinterpret_cast<void*>(0x1234));
    CHECK(w.display == nullptr);
    CHECK((w.system == eng::rhi::WindowSystem::Default));
}

TEST_CASE("WindowSystem and Backend numbers are fixed") {
    CHECK(int(eng::rhi::WindowSystem::Default) == 0);
    CHECK(int(eng::rhi::WindowSystem::Win32) == 1);
    CHECK(int(eng::rhi::WindowSystem::Xcb) == 2);
    CHECK(int(eng::rhi::WindowSystem::Wayland) == 3);
    CHECK(int(eng::rhi::WindowSystem::MetalLayer) == 4);
    CHECK(int(eng::rhi::WindowSystem::AndroidNative) == 5);
    CHECK(int(eng::rhi::Backend::D3D12) == 2);
}

TEST_CASE("toString(WindowSystem)") {
    using eng::rhi::WindowSystem;
    CHECK(std::string(toString(WindowSystem::Default)) == "default");
    CHECK(std::string(toString(WindowSystem::Win32)) == "win32");
    CHECK(std::string(toString(WindowSystem::Xcb)) == "xcb");
    CHECK(std::string(toString(WindowSystem::Wayland)) == "wayland");
    CHECK(std::string(toString(WindowSystem::MetalLayer)) == "metal-layer");
    CHECK(std::string(toString(WindowSystem::AndroidNative)) == "android");
    CHECK(std::string(toString(static_cast<WindowSystem>(200))) == "unknown");
}

TEST_CASE("nativeWindowOf copies handle, display and window system") {
    const eng::NativeWindow w = eng::nativeWindowOf(FakeWindow{});
    CHECK(w.handle == reinterpret_cast<void*>(0x10));
    CHECK(w.display == reinterpret_cast<void*>(0x20));
    CHECK((w.system == eng::rhi::WindowSystem::Xcb));
}

#if defined(_WIN32)
TEST_CASE("Win32: a window reports its system; another system is Error{2}") {
    using eng::rhi::WindowSystem;
    eng::platform::WindowDesc desc;
    desc.width = desc.height = 64;
    for (const WindowSystem other : {WindowSystem::Xcb, WindowSystem::Wayland, WindowSystem::MetalLayer}) {
        desc.system = other;
        auto none = eng::platform::Window::create(desc);
        REQUIRE_FALSE(none.has_value());
        CHECK(none.error().exitCode == 2);
        CHECK(none.error().message ==
              std::string("window: the window system must be win32 on Windows, got ") + toString(other));
    }
    desc.system = WindowSystem::Win32;
    auto window = eng::platform::Window::create(desc);
    REQUIRE_MESSAGE(window.has_value(), (window ? std::string() : window.error().message));
    const eng::NativeWindow w = eng::nativeWindowOf(**window);
    CHECK(w.handle != nullptr);
    CHECK(w.handle == (*window)->nativeHandle());
    CHECK(w.display == nullptr);
    CHECK((w.system == WindowSystem::Win32));
}
#endif
