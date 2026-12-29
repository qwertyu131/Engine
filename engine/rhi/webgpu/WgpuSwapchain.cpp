// WebGPU swapchain (plan F10 Task 10): wgpuSurfaceConfigure on a window (native) or a canvas (browser).
//   - The surface has the format that it prefers (a canvas often BGRA8), always UNORM; an sRGB swapchain writes it through an
//     sRGB view. A swapchain of the same channel order is drawn to directly, another one through a blit at present().
//   - A browser always gets the blit. It takes the canvas texture away as soon as the program waits for anything (JSPI returns
//     to the event loop): a pipeline that is made during the frame, or the submitAndWait and readback of a screenshot, would
//     leave an image that nothing can be drawn to. So present() asks for the texture and submits without a wait in between.
//   - A browser shows the canvas after the frame callback returns; there is no wgpuSurfacePresent and only vsync.
#include "WgpuCommon.h"

#include "core/Assert.h"
#include "core/Log.h"

#include <format>

#if !defined(__EMSCRIPTEN__)
#include <windows.h>
#endif

namespace eng::rhi::webgpu {

namespace {

#if defined(__EMSCRIPTEN__)
constexpr bool kBrowser = true;
#else
constexpr bool kBrowser = false;
#endif

struct Order {
    WGPUTextureFormat unorm = WGPUTextureFormat_Undefined, srgb = WGPUTextureFormat_Undefined;
};
constexpr Order kRgba{WGPUTextureFormat_RGBA8Unorm, WGPUTextureFormat_RGBA8UnormSrgb};
constexpr Order kBgra{WGPUTextureFormat_BGRA8Unorm, WGPUTextureFormat_BGRA8UnormSrgb};

} // namespace

Result<SwapchainHandle> WebGpuDevice::createSwapchain(const SwapchainDesc& desc) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    const auto fail = [](const std::string& what) {
        return std::unexpected(Error{kExitUsage, "webgpu: createSwapchain " + what});
    };
    const bool win32 = !kBrowser && desc.windowSystem == WindowSystem::Win32;
    if (desc.windowSystem != WindowSystem::Default && !win32) {
        return fail(std::format("needs a {}, got {}", kBrowser ? "canvas" : "Win32 window", toString(desc.windowSystem)));
    }
    if (!desc.nativeWindow) {
        return fail("without a native window");
    }
    const bool srgb = desc.format == Format::RGBA8_SRGB || desc.format == Format::BGRA8_SRGB;
    if (!srgb && desc.format != Format::RGBA8_UNORM && desc.format != Format::BGRA8_UNORM) {
        return fail(std::format("format {} not supported (RGBA8 / BGRA8 UNORM or SRGB)", toString(desc.format)));
    }
    Swapchain sc;
    sc.desc = desc;
    WGPUSurfaceDescriptor sd = WGPU_SURFACE_DESCRIPTOR_INIT;
#if defined(__EMSCRIPTEN__)
    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector source = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    source.selector = view(static_cast<const char*>(desc.nativeWindow));
#else
    WGPUSurfaceSourceWindowsHWND source = WGPU_SURFACE_SOURCE_WINDOWS_HWND_INIT;
    source.hinstance = GetModuleHandleW(nullptr);
    source.hwnd = desc.nativeWindow;
#endif
    sd.nextInChain = &source.chain;
    WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
    WGPUStatus status = WGPUStatus_Error;
    const auto made = scoped("createSwapchain", [&] {
        sc.surface = SurfaceRef(wgpuInstanceCreateSurface(instance_.get(), &sd));
        if (sc.surface) {
            status = wgpuSurfaceGetCapabilities(sc.surface.get(), adapter_.get(), &caps);
        }
    });
    if (!made) {
        return std::unexpected(made.error());
    }
    if (status != WGPUStatus_Success || caps.formatCount == 0) {
        return std::unexpected(Error{kExitNoBackend, "webgpu: the adapter cannot present to this window"});
    }
    const Order order = caps.formats[0] == kRgba.unorm || caps.formats[0] == kRgba.srgb ? kRgba : kBgra;
    sc.surfaceFormat = order.unorm;
    sc.viewFormat = srgb ? order.srgb : order.unorm;
    sc.direct = !kBrowser && sc.viewFormat == toWgpuTexture(desc.format);
    sc.copySrc = (caps.usages & WGPUTextureUsage_CopySrc) != 0;
    for (size_t i = 0; i < caps.presentModeCount; ++i) {
        sc.immediate = sc.immediate || caps.presentModes[i] == WGPUPresentMode_Immediate;
        sc.mailbox = sc.mailbox || caps.presentModes[i] == WGPUPresentMode_Mailbox;
    }
    wgpuSurfaceCapabilitiesFreeMembers(caps);
    sc.desc.width = sc.desc.height = 0;
    if (desc.width > 0 && desc.height > 0) {
        if (auto r = configure(sc, desc.width, desc.height); !r) {
            destroySwapchain(sc);
            return std::unexpected(r.error());
        }
    }
    ENG_LOG_INFO("webgpu: swapchain {}x{}, {}, surface {}, {}", sc.desc.width, sc.desc.height, toString(desc.format),
                 order.unorm == kRgba.unorm ? "RGBA8" : "BGRA8", sc.direct ? "direct" : "through a blit");
    return SwapchainHandle{swapchains_.add(std::move(sc))};
}

void WebGpuDevice::dropImage(Swapchain& sc) {
    sc.source.reset();
    sc.acquired = false;
    if (sc.image) {
        const auto t = textures_.remove(std::exchange(sc.image, {}).id);
        if (t && !sc.direct) { // the other one belongs to the surface, and no shader reads it
            forgetGroups(t->id);
            wgpuTextureDestroy(t->texture.get());
        }
    }
}

Result<void> WebGpuDevice::configureSurface(Swapchain& sc, uint32_t width, uint32_t height) {
    WGPUSurfaceConfiguration c = WGPU_SURFACE_CONFIGURATION_INIT;
    c.device = device_.get();
    c.format = sc.surfaceFormat;
    c.usage = WGPUTextureUsage_RenderAttachment | (sc.direct && sc.copySrc ? WGPUTextureUsage_CopySrc : WGPUTextureUsage_None);
    c.width = width;
    c.height = height;
    if (sc.viewFormat != sc.surfaceFormat) {
        c.viewFormatCount = 1;
        c.viewFormats = &sc.viewFormat;
    }
    c.alphaMode = WGPUCompositeAlphaMode_Opaque;
    c.presentMode = sc.desc.vsync || kBrowser ? WGPUPresentMode_Fifo
                    : sc.immediate            ? WGPUPresentMode_Immediate
                    : sc.mailbox              ? WGPUPresentMode_Mailbox
                                              : WGPUPresentMode_Fifo;
    return scoped("configure the swapchain", [&] { wgpuSurfaceConfigure(sc.surface.get(), &c); });
}

Result<void> WebGpuDevice::configure(Swapchain& sc, uint32_t width, uint32_t height) {
    dropImage(sc);
    if (auto r = configureSurface(sc, width, height); !r) {
        return r;
    }
    sc.desc.width = width;
    sc.desc.height = height;
    if (!sc.direct) {
        TextureDesc td;
        td.width = width;
        td.height = height;
        td.format = sc.desc.format;
        td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc | TextureUsage::Sampled;
        td.debugName = "swapchain image";
        auto image = createTexture(td, {});
        if (!image) {
            return std::unexpected(image.error());
        }
        sc.image = *image;
        sc.source = levelSource(textures_.get(image->id)->sampled.get());
    }
    return {};
}

Result<TextureRef> WebGpuDevice::surfaceTexture(Swapchain& sc) {
    const auto none = [&] { // this frame is not shown; a surface that stays like that must not be silent
        if (!std::exchange(sc.noTexture, true)) {
            ENG_LOG_WARN("webgpu: the surface has no texture: frames are not shown");
        }
        return TextureRef();
    };
    for (int attempt = 0; attempt < 2; ++attempt) {
        WGPUSurfaceTexture st = WGPU_SURFACE_TEXTURE_INIT;
        if (sc.failTextures > 0) {
            --sc.failTextures;
            st.status = WGPUSurfaceGetCurrentTextureStatus_Outdated;
        } else {
            wgpuSurfaceGetCurrentTexture(sc.surface.get(), &st);
        }
        TextureRef texture(st.texture);
        switch (st.status) {
        case WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal:
        case WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal:
            sc.noTexture = false;
            return texture;
        case WGPUSurfaceGetCurrentTextureStatus_Timeout: return none();
        case WGPUSurfaceGetCurrentTextureStatus_Outdated:
        case WGPUSurfaceGetCurrentTextureStatus_Lost: // the window changed: once more with a new configuration
            if (attempt == 0) { // the surface alone: an image of ours has the frame that present() shows
                if (auto r = configureSurface(sc, sc.desc.width, sc.desc.height); !r) {
                    return std::unexpected(r.error());
                }
            }
            break;
        default:
            if (lost()) {
                return std::unexpected(lostError());
            }
            return std::unexpected(Error{kExitDeviceLost, "webgpu: the surface has no texture for this frame"});
        }
    }
    return none();
}

Result<TextureHandle> WebGpuDevice::acquireNextImage(SwapchainHandle handle) {
    ENG_ASSERT_MSG(recording_, "acquireNextImage outside beginFrame / present");
    if (lost()) {
        return std::unexpected(lostError());
    }
    Swapchain* sc = swapchains_.tryGet(handle.id);
    if (!sc) {
        return std::unexpected(Error{kExitUsage, "webgpu: acquireNextImage with an invalid swapchain"});
    }
    if (sc->desc.width == 0) {
        return TextureHandle{};
    }
    if (sc->direct && !sc->acquired) {
        auto texture = surfaceTexture(*sc);
        if (!texture) {
            return std::unexpected(texture.error());
        }
        if (!*texture) {
            return TextureHandle{}; // nothing to draw into: skip this frame
        }
        Texture t;
        t.id = nextId_++;
        t.texture = std::move(*texture);
        t.desc.width = sc->desc.width;
        t.desc.height = sc->desc.height;
        t.desc.format = sc->desc.format;
        t.desc.usage = TextureUsage::RenderTarget | (sc->copySrc ? TextureUsage::CopySrc : TextureUsage::None);
        t.desc.debugName = "swapchain image";
        t.format = sc->viewFormat;
        t.levels.resize(1);
        sc->image = TextureHandle{textures_.add(std::move(t))};
    }
    sc->acquired = true;
    return sc->image;
}

Result<void> WebGpuDevice::resizeSwapchain(SwapchainHandle handle, uint32_t width, uint32_t height) {
    ENG_ASSERT_MSG(!recording_, "resizeSwapchain inside a frame");
    if (lost()) {
        return std::unexpected(lostError());
    }
    Swapchain* sc = swapchains_.tryGet(handle.id);
    if (!sc) {
        return std::unexpected(Error{kExitUsage, "webgpu: resizeSwapchain with an invalid swapchain"});
    }
    if (width == 0 || height == 0 || (sc->desc.width == width && sc->desc.height == height)) {
        return {}; // minimised: nothing to do, rendering skips
    }
    return configure(*sc, width, height);
}

Result<void> WebGpuDevice::setSwapchainVsync(SwapchainHandle handle, bool vsync) {
    ENG_ASSERT_MSG(!recording_, "setSwapchainVsync inside a frame");
    if (lost()) {
        return std::unexpected(lostError());
    }
    Swapchain* sc = swapchains_.tryGet(handle.id);
    if (!sc) {
        return std::unexpected(Error{kExitUsage, "webgpu: setSwapchainVsync with an invalid swapchain"});
    }
    if (std::exchange(sc->desc.vsync, vsync) == vsync || kBrowser || sc->desc.width == 0) {
        return {};
    }
    return configure(*sc, sc->desc.width, sc->desc.height);
}

Result<void> WebGpuDevice::present(SwapchainHandle handle) {
    if (!recording_) {
        return std::unexpected(Error{kExitUsage, "webgpu: present without beginFrame"});
    }
    Swapchain* sc = swapchains_.tryGet(handle.id);
    if (!sc) {
        return std::unexpected(Error{kExitUsage, "webgpu: present with an invalid swapchain"});
    }
    if (lost()) {
        return dropFrame();
    }
    bool show = sc->acquired;
    if (show && !sc->direct) {
        const auto texture = surfaceTexture(*sc);
        if (!texture) {
            submitFrame();
            return std::unexpected(texture.error());
        }
        show = bool(*texture);
        if (show) {
            WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
            vd.format = sc->viewFormat;
            const TextureViewRef target(wgpuTextureCreateView(texture->get(), &vd));
            drawLevel(encoder_.get(), sc->source, target.get(), sc->viewFormat);
        }
    }
    submitFrame();
#if !defined(__EMSCRIPTEN__)
    if (show && wgpuSurfacePresent(sc->surface.get()) != WGPUStatus_Success) {
        reportValidation("present failed");
    }
#endif
    sc->acquired = false;
    if (sc->direct) {
        dropImage(*sc); // the texture of the surface is gone
    }
    return status(); // the errors of this frame come with a later call: nothing waits here
}

void WebGpuDevice::destroySwapchain(Swapchain& sc) {
    dropImage(sc);
    if (sc.desc.width > 0) {
        wgpuSurfaceUnconfigure(sc.surface.get());
    }
    sc.surface.reset();
}

} // namespace eng::rhi::webgpu
