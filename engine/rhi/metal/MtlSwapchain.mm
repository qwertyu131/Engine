// Metal swapchain (plan F13 Task 7): the CAMetalLayer of the host's window.
//   - the image is the layer's next drawable; it is held from acquireNextImage to present();
//   - no drawable (a hidden window, or the GPU still has all of them after a second) is "no image": a null handle, and
//     present() only submits the frame; the answer stays the same for that frame, without another wait;
//   - present: presentDrawable, then commit. The command buffer keeps the drawable until it was shown.
#include "MtlCommon.h"

#include "core/Assert.h"
#include "core/Log.h"

#include <algorithm>
#include <format>

namespace eng::rhi::metal {

namespace {

std::unexpected<Error> usage(std::string message) {
    return std::unexpected(Error{kExitUsage, "metal: " + std::move(message)});
}

} // namespace

void MetalDevice::releaseImage(Swapchain& sc) {
    if (sc.image) {
        textures_.remove(sc.image.id);
        sc.image = {};
    }
    sc.drawable = nil;
}

Result<SwapchainHandle> MetalDevice::createSwapchain(const SwapchainDesc& desc) {
    @autoreleasepool {
        if (desc.windowSystem != WindowSystem::Default && desc.windowSystem != WindowSystem::MetalLayer) {
            return usage(std::format("createSwapchain needs a CAMetalLayer, got {}", toString(desc.windowSystem)));
        }
        if (!desc.nativeWindow) {
            return usage("createSwapchain without a native window (CAMetalLayer*)");
        }
        const id object = (__bridge id)desc.nativeWindow;
        if (![object isKindOfClass:[CAMetalLayer class]]) { // an NSView or NSWindow, for example
            return usage(std::format("createSwapchain needs a CAMetalLayer, got an object of the class {}",
                                     NSStringFromClass([object class]).UTF8String));
        }
        if (desc.format != Format::BGRA8_UNORM && desc.format != Format::BGRA8_SRGB) {
            return usage(std::format("swapchain format {} not supported (BGRA8 UNORM or SRGB)", toString(desc.format)));
        }
        Swapchain sc;
        sc.desc = desc;
        sc.layer = object;
        sc.desc.imageCount = std::clamp(desc.imageCount, 2u, 3u); // what a layer takes
        CAMetalLayer* layer = sc.layer;
        layer.device = device_;
        layer.pixelFormat = pixelFormat(desc.format);
        // Always off, though the system can then compress less: any back buffer may be read back (IDevice::readback, a
        // screenshot), SwapchainDesc does not say whether that will happen, and a drawable that is acquired cannot change.
        layer.framebufferOnly = NO;
        layer.maximumDrawableCount = sc.desc.imageCount;
        layer.allowsNextDrawableTimeout = YES; // else nextDrawable could wait for ever
        // Without a colour space the pixels are values of the display: too saturated on a wide-gamut one.
        CGColorSpaceRef srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        layer.colorspace = srgb;
        CGColorSpaceRelease(srgb);
#if TARGET_OS_OSX
        layer.displaySyncEnabled = desc.vsync;
#endif
        if (desc.width == 0 || desc.height == 0) {
            sc.desc.width = sc.desc.height = 0; // minimised: no image until a resize
        } else {
            layer.drawableSize = CGSizeMake(desc.width, desc.height);
        }
        ENG_LOG_INFO("metal: swapchain {}x{}, {} drawables, {}, vsync {}", sc.desc.width, sc.desc.height, sc.desc.imageCount,
                     toString(desc.format), desc.vsync ? "on" : "off");
        return SwapchainHandle{swapchains_.add(std::move(sc))};
    }
}

Result<TextureHandle> MetalDevice::acquireNextImage(SwapchainHandle handle) {
    @autoreleasepool { // nextDrawable gives an autoreleased object: held longer, it would be missing in the layer
        ENG_ASSERT_MSG(recording_, "acquireNextImage outside beginFrame / present");
        Swapchain* sc = swapchains_.get(handle.id);
        if (!sc) {
            return usage("acquireNextImage with an invalid swapchain");
        }
        if (sc->image || sc->noImageFrame == frameNumber_ || sc->desc.width == 0) {
            return sc->image;
        }
        sc->drawable = [sc->layer nextDrawable];
        if (!sc->drawable) {
            sc->noImageFrame = frameNumber_;
            return TextureHandle{};
        }
        Texture t;
        t.texture = sc->drawable.texture;
        t.swapchainImage = true;
        t.desc.width = sc->desc.width;
        t.desc.height = sc->desc.height;
        t.desc.format = sc->desc.format;
        t.desc.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
        t.desc.debugName = "swapchain image";
        sc->image = TextureHandle{textures_.add(std::move(t))};
        return sc->image;
    }
}

Result<void> MetalDevice::resizeSwapchain(SwapchainHandle handle, uint32_t width, uint32_t height) {
    @autoreleasepool {
        ENG_ASSERT_MSG(!recording_, "resizeSwapchain inside a frame");
        Swapchain* sc = swapchains_.get(handle.id);
        if (!sc) {
            return usage("resizeSwapchain with an invalid swapchain");
        }
        if (width == 0 || height == 0 || (sc->desc.width == width && sc->desc.height == height)) {
            return {}; // minimised: nothing to do, rendering skips
        }
        releaseImage(*sc);
        sc->desc.width = width;
        sc->desc.height = height;
        sc->layer.drawableSize = CGSizeMake(width, height);
        return {};
    }
}

Result<void> MetalDevice::setSwapchainVsync(SwapchainHandle handle, bool vsync) {
    @autoreleasepool {
        Swapchain* sc = swapchains_.get(handle.id);
        if (!sc) {
            return usage("setSwapchainVsync with an invalid swapchain");
        }
        sc->desc.vsync = vsync;
#if TARGET_OS_OSX // iOS always waits for the display
        sc->layer.displaySyncEnabled = vsync;
#endif
        return {};
    }
}

Result<void> MetalDevice::present(SwapchainHandle handle) {
    @autoreleasepool {
        if (!recording_) {
            return usage("present without beginFrame");
        }
        Swapchain* sc = swapchains_.get(handle.id);
        if (!sc) {
            return usage("present with an invalid swapchain");
        }
        ENG_ASSERT_MSG(!list_.inRenderPass(), "present inside a render pass");
        submitFrame(sc->drawable);
        releaseImage(*sc);
        if (deviceLost_) {
            return std::unexpected(deviceLost());
        }
        if (auto r = finishCompletedUploads(); !r) {
            return r;
        }
        if (validationErrors_ > 0) {
            return std::unexpected(validationError());
        }
        return {};
    }
}

} // namespace eng::rhi::metal
