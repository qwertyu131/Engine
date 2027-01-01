// Metal swapchains (plan F13 Task 7) on a CAMetalLayer without a window. Suite rhi.metal.swapchain, a process of its own
// (ctest unit.rhi.metal_swapchain): an assertion of the validation layer ends the process. A layer in a window is in
// tests/unit/platform/test_cocoa_window.mm.
#include "RhiTestEnv.h"

#include <doctest/doctest.h>

#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <string>
#include <vector>

using namespace eng;
using namespace eng::rhi;
using namespace eng::rhi::test;

// A layer that can be without a free drawable. Holding all drawables does not do it: with two of two held, the layer of a
// macos-15 runner gave a third one (run 52575167536).
@interface TestLayer : CAMetalLayer
@property BOOL busy;
@property int calls; // of nextDrawable
@end
@implementation TestLayer
- (id<CAMetalDrawable>)nextDrawable {
    ++self.calls;
    return self.busy ? nil : [super nextDrawable];
}
@end

namespace {

template <class T>
T must(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}
void must(Result<void> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
}

std::unique_ptr<IDevice> device() {
    return must(createDevice(currentBackend().desc));
}

SwapchainDesc descOf(CAMetalLayer* layer, uint32_t width, uint32_t height) {
    SwapchainDesc sd;
    sd.nativeWindow = (__bridge void*)layer;
    sd.windowSystem = WindowSystem::MetalLayer;
    sd.width = width;
    sd.height = height;
    sd.format = Format::BGRA8_UNORM;
    return sd;
}

// Acquires in the open frame and clears; a null handle when there is no image.
TextureHandle clearBackBuffer(IDevice& d, ICommandList& cmd, SwapchainHandle sc) {
    const TextureHandle back = must(d.acquireNextImage(sc));
    if (back) {
        const TextureBarrier toTarget{back, ResourceState::Undefined, ResourceState::RenderTarget};
        cmd.barrier({&toTarget, 1});
        RenderPassDesc pass;
        pass.colors.push_back({back, LoadOp::Clear, StoreOp::Store, {0.25f, 0.5f, 0.75f, 1.0f}});
        cmd.beginRenderPass(pass);
        cmd.endRenderPass();
    }
    return back;
}

// One frame that is read back before it is presented, as Renderer::renderFrame does for a screenshot.
Image capturedFrame(IDevice& d, SwapchainHandle sc) {
    const TextureHandle back = clearBackBuffer(d, d.beginFrame(), sc);
    REQUIRE(back);
    must(d.submitAndWait());
    Image image = must(d.readback(back));
    d.beginFrame();
    CHECK(must(d.acquireNextImage(sc)) == back); // the same image until present()
    must(d.present(sc));
    return image;
}

void checkColor(const Image& image, uint32_t width, uint32_t height, const std::array<int, 4>& want) {
    CHECK(image.width == width);
    CHECK(image.height == height);
    REQUIRE(image.rgba8.size() == size_t(width) * height * 4);
    size_t wrong = 0;
    for (size_t i = 0; i < image.rgba8.size(); ++i) {
        wrong += std::abs(int(image.rgba8[i]) - want[i % 4]) > 1;
    }
    CAPTURE(int(image.rgba8[0]));
    CAPTURE(int(image.rgba8[1]));
    CAPTURE(int(image.rgba8[2]));
    CHECK(wrong == 0);
}

int exitOf(const Result<SwapchainHandle>& r) {
    return r ? 0 : r.error().exitCode;
}

} // namespace

TEST_SUITE("rhi.metal.swapchain") {

TEST_CASE("clear, readback, present, resize") {
    std::array<int, 4> want{};
    Format format = Format::Unknown;
    SUBCASE("BGRA8_UNORM") {
        format = Format::BGRA8_UNORM;
        want = {64, 128, 191, 255};
    }
    SUBCASE("BGRA8_SRGB") {
        format = Format::BGRA8_SRGB;
        want = {137, 188, 225, 255};
    }
    auto dev = device();
    CAMetalLayer* layer = [CAMetalLayer layer];
    SwapchainDesc sd = descOf(layer, 64, 48);
    sd.format = format;
    const SwapchainHandle sc = must(dev->createSwapchain(sd));
    checkColor(capturedFrame(*dev, sc), 64, 48, want);
    must(dev->resizeSwapchain(sc, 200, 100));
    checkColor(capturedFrame(*dev, sc), 200, 100, want);
    must(dev->resizeSwapchain(sc, 0, 0)); // minimised: nothing changes
    checkColor(capturedFrame(*dev, sc), 200, 100, want);
    must(dev->submitAndWait());
    CHECK(dev->validationErrorCount() == 0);
    dev->destroy(sc);
}

// Plan F13 Task 10: the sizes that an iPad gives a window at run time: rotation, a third of the width (Split View), back.
TEST_CASE("landscape, portrait, a third of the width: every frame has the new size") {
    auto dev = device();
    CAMetalLayer* layer = [CAMetalLayer layer];
    const SwapchainHandle sc = must(dev->createSwapchain(descOf(layer, 1366, 1024)));
    using Size = std::array<uint32_t, 2>;
    for (const Size& size : {Size{1366, 1024}, Size{1024, 1366}, Size{455, 1024}, Size{1366, 1024}}) {
        const uint32_t width = size[0], height = size[1];
        CAPTURE(width);
        CAPTURE(height);
        must(dev->resizeSwapchain(sc, width, height));
        for (int i = 0; i < 3; ++i) { // frames of the old size are still in flight
            CHECK(clearBackBuffer(*dev, dev->beginFrame(), sc));
            must(dev->present(sc));
        }
        CHECK(layer.drawableSize.width == width);
        CHECK(layer.drawableSize.height == height);
        checkColor(capturedFrame(*dev, sc), width, height, {64, 128, 191, 255});
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("12 frames, 2 in flight, every one with an image") {
    auto dev = device();
    CAMetalLayer* layer = [CAMetalLayer layer];
    const SwapchainHandle sc = must(dev->createSwapchain(descOf(layer, 64, 48)));
    int images = 0;
    std::vector<double> times; // gpuFrameMs() after each frame that has ended
    for (int i = 0; i < 12; ++i) {
        ICommandList& cl = dev->beginFrame();
        if (i >= 2) {
            times.push_back(dev->gpuFrameMs());
        }
        images += clearBackBuffer(*dev, cl, sc) ? 1 : 0;
        must(dev->present(sc));
    }
    CHECK(images == 12);
    must(dev->submitAndWait());
    times.push_back(dev->gpuFrameMs());
    // The paravirtual device gives the time 0 to some of such small frames: in 17 of 40 repetitions of this case (run
    // 53049363886). So every time is at least 0, and some frame has a longer one.
    std::string text;
    for (const double ms : times) {
        text += std::format("{:.4f} ", ms);
        CHECK(ms >= 0.0);
    }
    MESSAGE("gpuFrameMs of the frames: ", text);
    CHECK(*std::ranges::max_element(times) > 0.0);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("size 0: no image until a resize, frames still end") {
    auto dev = device();
    CAMetalLayer* layer = [CAMetalLayer layer];
    const SwapchainHandle sc = must(dev->createSwapchain(descOf(layer, 0, 0)));
    for (int i = 0; i < 3; ++i) {
        CHECK_FALSE(clearBackBuffer(*dev, dev->beginFrame(), sc));
        must(dev->present(sc));
    }
    must(dev->resizeSwapchain(sc, 32, 16));
    checkColor(capturedFrame(*dev, sc), 32, 16, {64, 128, 191, 255});
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("no free drawable: a null handle, and the next frame has one again") {
    auto dev = device();
    TestLayer* layer = [TestLayer layer];
    const SwapchainHandle sc = must(dev->createSwapchain(descOf(layer, 64, 48)));
    for (int i = 0; i < 3; ++i) {
        layer.busy = YES;
        layer.calls = 0;
        CHECK_FALSE(clearBackBuffer(*dev, dev->beginFrame(), sc));
        layer.busy = NO;
        CHECK_FALSE(must(dev->acquireNextImage(sc))); // the same answer in this frame, without a second wait
        CHECK(layer.calls == 1);
        must(dev->present(sc));
    }
    checkColor(capturedFrame(*dev, sc), 64, 48, {64, 128, 191, 255});
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("the layer's properties: vsync, image count, readable drawables") {
    auto dev = device();
    CAMetalLayer* layer = [CAMetalLayer layer];
    SwapchainDesc sd = descOf(layer, 64, 48);
    sd.vsync = false;
    sd.imageCount = 1;
    const SwapchainHandle sc = must(dev->createSwapchain(sd));
    CHECK(bool(layer.device != nil));
    CHECK_FALSE(layer.framebufferOnly);
    CHECK_FALSE(layer.displaySyncEnabled);
    CHECK(layer.maximumDrawableCount == 2);
    must(dev->setSwapchainVsync(sc, true));
    CHECK(layer.displaySyncEnabled);
    dev->destroy(sc);
    sd.imageCount = 8;
    static_cast<void>(must(dev->createSwapchain(sd)));
    CHECK(layer.maximumDrawableCount == 3);
}

TEST_CASE("destroy and resize while an image is acquired") {
    auto dev = device();
    CAMetalLayer* layer = [CAMetalLayer layer];
    const SwapchainHandle sc = must(dev->createSwapchain(descOf(layer, 64, 48)));
    REQUIRE(clearBackBuffer(*dev, dev->beginFrame(), sc));
    must(dev->submitAndWait());
    must(dev->resizeSwapchain(sc, 32, 32)); // drops the image
    checkColor(capturedFrame(*dev, sc), 32, 32, {64, 128, 191, 255});
    REQUIRE(clearBackBuffer(*dev, dev->beginFrame(), sc));
    must(dev->submitAndWait());
    dev->destroy(sc);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("wrong arguments are Error{2}") {
    auto dev = device();
    CAMetalLayer* layer = [CAMetalLayer layer];
    SwapchainDesc sd = descOf(layer, 64, 48);
    SUBCASE("no layer") {
        sd.nativeWindow = nullptr;
        CHECK(exitOf(dev->createSwapchain(sd)) == 2);
    }
    SUBCASE("an object that is no CAMetalLayer") {
        CALayer* plain = [CALayer layer];
        sd.nativeWindow = (__bridge void*)plain;
        CHECK(exitOf(dev->createSwapchain(sd)) == 2);
    }
    SUBCASE("another window system") {
        sd.windowSystem = WindowSystem::Xcb;
        const auto r = dev->createSwapchain(sd);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
        CHECK(r.error().message == "metal: createSwapchain needs a CAMetalLayer, got xcb");
    }
    SUBCASE("the default window system is the layer") {
        sd.windowSystem = WindowSystem::Default;
        CHECK(exitOf(dev->createSwapchain(sd)) == 0);
    }
    SUBCASE("a format that no layer has") {
        sd.format = Format::RGBA8_UNORM;
        CHECK(exitOf(dev->createSwapchain(sd)) == 2);
    }
    SUBCASE("present without a frame") {
        const SwapchainHandle sc = must(dev->createSwapchain(sd));
        const auto r = dev->present(sc);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
    }
    CHECK(dev->validationErrorCount() == 0);
}

} // TEST_SUITE
