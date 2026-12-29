// Vulkan swapchains in the windows of Linux (plan F12 Task 7), without a shader. Suite rhi.swapchain_linux.x11 needs an X
// server, .wayland a compositor (CI: Xvfb, weston). Suite .hidden is on TestCompositor.h, a compositor that shows no window
// unless the test asks for it; it needs no display.
#include "../platform/TestCompositor.h"
#include "../platform/X11TestClient.h"

#include "platform/Window.h"
#include "rhi/Rhi.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include <unistd.h>

using namespace eng::rhi;
using eng::platform::Window;
using eng::platform::WindowDesc;
using eng::platform::test::TestCompositor;
using Clock = std::chrono::steady_clock;
using std::chrono::seconds;

namespace {

template <class T>
T must(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    if constexpr (!std::is_void_v<T>) {
        return std::move(*r);
    }
}

// A window, a device and a swapchain in it; destroyed in the other order.
struct Fixture {
    explicit Fixture(WindowSystem system, bool vsync = true) {
        WindowDesc wd;
        wd.title = "eng swapchain test";
        wd.width = 320;
        wd.height = 240;
        wd.system = system;
        window = must(Window::create(wd));
        REQUIRE((window->windowSystem() == system));
        dev = must(createDevice(DeviceDesc{}));
        std::printf("RHI backend: vulkan (adapter '%s', API %s)\n", dev->caps().adapterName.c_str(),
                    dev->caps().apiVersion.c_str());
        std::fflush(stdout); // before a test that could hang
        SwapchainDesc sd;
        sd.nativeWindow = window->nativeHandle();
        sd.nativeDisplay = window->nativeDisplay();
        sd.windowSystem = system;
        sd.width = window->size().width;
        sd.height = window->size().height;
        sd.vsync = vsync;
        swapchain = must(dev->createSwapchain(sd));
    }
    ~Fixture() {
        if (swapchain) {
            dev->destroy(swapchain);
        }
    }

    // Clears the back buffer, reads it back and presents it. An empty image: there was no back buffer.
    Image frame() {
        window->pollEvents();
        ICommandList& cmd = dev->beginFrame();
        const TextureHandle back = must(dev->acquireNextImage(swapchain));
        if (!back) {
            must(dev->present(swapchain));
            return {};
        }
        const TextureBarrier toTarget{back, ResourceState::Undefined, ResourceState::RenderTarget};
        cmd.barrier({&toTarget, 1});
        RenderPassDesc pass;
        pass.colors.push_back({back, LoadOp::Clear, StoreOp::Store, {0.25f, 0.5f, 0.75f, 1.0f}});
        cmd.beginRenderPass(pass);
        cmd.endRenderPass();
        const TextureBarrier toCopy{back, ResourceState::RenderTarget, ResourceState::CopySrc};
        cmd.barrier({&toCopy, 1});
        must(dev->submitAndWait());
        Image image = must(dev->readback(back));

        ICommandList& last = dev->beginFrame();
        CHECK((must(dev->acquireNextImage(swapchain)) == back)); // still the same one
        const TextureBarrier toPresent{back, ResourceState::CopySrc, ResourceState::Present};
        last.barrier({&toPresent, 1});
        must(dev->present(swapchain));
        return image;
    }

    // The next frame with a back buffer, and its pixels. A visible window has one at once or after a rebuild.
    void checkFrame(uint32_t width, uint32_t height) {
        const auto end = Clock::now() + seconds(10);
        Image image = frame();
        while (image.width == 0 && Clock::now() < end) {
            image = frame();
        }
        REQUIRE(image.width == width);
        REQUIRE(image.height == height);
        const uint8_t* centre = &image.rgba8[(size_t{height / 2} * width + width / 2) * 4];
        const int srgb[] = {137, 188, 225, 255}; // 0.25, 0.5, 0.75 through the sRGB curve, x 255; alpha has no curve
        for (int i = 0; i < 4; ++i) {
            CAPTURE(i);
            CHECK(std::abs(centre[i] - srgb[i]) <= 1);
        }
    }

    // As checkFrame does, but the window is not shown: how many of `count` frames had a back buffer. None may wait for ever.
    int drawHidden(int count) {
        int drawn = 0;
        for (int i = 0; i < count; ++i) {
            CAPTURE(i);
            const auto start = Clock::now();
            const Image image = frame();
            CHECK(Clock::now() - start < seconds(5)); // a wait has a limit of 0.1 s; the rest is a loaded machine
            drawn += image.width != 0;
        }
        return drawn;
    }

    std::unique_ptr<Window> window;
    std::unique_ptr<IDevice> dev;
    SwapchainHandle swapchain;
};

void drawAndResize(WindowSystem system) {
    Fixture f(system);
    for (int i = 0; i < 3; ++i) {
        CAPTURE(i);
        f.checkFrame(320, 240);
    }
    f.window->setClientSize(200, 100);
    REQUIRE(f.window->size() == Window::Size{200, 100});
    must(f.dev->resizeSwapchain(f.swapchain, 200, 100));
    for (int i = 0; i < 3; ++i) {
        CAPTURE(i);
        f.checkFrame(200, 100);
    }
    must(f.dev->setSwapchainVsync(f.swapchain, false));
    f.checkFrame(200, 100);
    f.dev->destroy(std::exchange(f.swapchain, {}));
    f.window->pollEvents();
    CHECK_FALSE(f.window->shouldClose()); // the display server accepted everything
    CHECK(f.dev->validationErrorCount() == 0);
}

int attached(const std::vector<std::string>& requests) { // frames that reached the compositor
    return static_cast<int>(std::count_if(requests.begin(), requests.end(),
                                          [](const std::string& r) { return r.starts_with("wl_surface.attach(object"); }));
}

} // namespace

TEST_SUITE("rhi.swapchain_linux.x11") {
TEST_CASE("X11: draw, present, resize") { drawAndResize(WindowSystem::Xcb); }

// There is no time limit in the swapchain on X11: the server has to complete the presents of a window that nobody sees.
TEST_CASE("X11, hidden window: every frame has a back buffer, and no call waits for ever") {
    alarm(60); // a call that hangs ends the process here, so that the other tests still run
    for (const bool vsync : {true, false}) {
        CAPTURE(vsync);
        Fixture f(WindowSystem::Xcb, vsync);
        f.checkFrame(320, 240);
        eng::platform::test::X11TestClient client; // the window does not know that it is hidden, as when it is on another desktop
        const auto id = static_cast<xcb_window_t>(reinterpret_cast<uintptr_t>(f.window->nativeHandle()));
        xcb_unmap_window(client.conn, id);
        client.sync();
        CHECK(f.drawHidden(12) == 12); // more than there are images
        xcb_map_window(client.conn, id);
        client.sync();
        f.checkFrame(320, 240);
        CHECK(f.dev->validationErrorCount() == 0);
    }
    alarm(0);
}
}

TEST_SUITE("rhi.swapchain_linux.wayland") {
TEST_CASE("Wayland: draw, present, resize") { drawAndResize(WindowSystem::Wayland); }
}

TEST_SUITE("rhi.swapchain_linux.hidden") {

TEST_CASE("Wayland, vsync, hidden window: no back buffer, and no call waits for ever") {
    TestCompositor server;
    Fixture f(WindowSystem::Wayland);
    server.requests();
    // The compositor answers no frame. The first is presented, the second waits for the answer to it, more are not drawn.
    CHECK(f.drawHidden(6) == 2);
    CHECK(attached(server.requests()) == 1);

    server.run([&] { server.showFrames(); });
    f.checkFrame(320, 240); // the second frame came out first
    CHECK(attached(server.requests()) == 1);

    // Hidden again, with a frame that waits. The images of the new size do not wait for the old ones.
    must(f.dev->resizeSwapchain(f.swapchain, 200, 100));
    f.checkFrame(200, 100);
    CHECK(attached(server.requests()) == 1);
    CHECK(f.drawHidden(3) == 1);
    f.dev->destroy(std::exchange(f.swapchain, {})); // with a frame that waits
    CHECK(f.dev->validationErrorCount() == 0);
    f.window->pollEvents();
    CHECK_FALSE(f.window->shouldClose());
}

TEST_CASE("Wayland, no vsync, a compositor that keeps every buffer: no back buffer, and no call waits for ever") {
    TestCompositor::Options options;
    options.releaseBuffers = false;
    TestCompositor server(options);
    Fixture f(WindowSystem::Wayland, false);
    const int drawn = f.drawHidden(12); // the driver chooses how many images there are
    CHECK(drawn >= 3);
    CHECK(drawn < 12);
    f.dev->destroy(std::exchange(f.swapchain, {}));
    CHECK(f.dev->validationErrorCount() == 0);
}

TEST_CASE("Wayland: the compositor goes away") {
    TestCompositor server;
    Fixture f(WindowSystem::Wayland);
    f.checkFrame(320, 240);
    server.stop();
    for (int i = 0; i < 4 && !f.window->shouldClose(); ++i) { // each call returns: an image, none or an error is all the same
        f.window->pollEvents();
        f.dev->beginFrame();
        (void)f.dev->acquireNextImage(f.swapchain);
        (void)f.dev->present(f.swapchain);
    }
    f.window->pollEvents();
    CHECK(f.window->shouldClose());
}

} // TEST_SUITE
