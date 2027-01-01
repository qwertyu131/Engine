// OpenGL ES on Android: EGL (plan F11 Task 9). The context outlives its windows: the system takes the window of an app away whenever
// the app is not on the screen, and gives a new one later. Without a window it is current without a surface, or on a 1 x 1 pbuffer
// where the driver has no EGL_KHR_surfaceless_context.
#include "GlesContext.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <android/native_window.h>

#include <cstdio>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace eng::rhi {

namespace gles {

// The error of an EGL call by its name. EGL_CONTEXT_LOST: the device is lost (exit 5), whatever the call was.
Error eglFailure(int exitCode, const char* call, EGLint code) {
    static constexpr const char* kNames[] = {
        "EGL_SUCCESS",       "EGL_NOT_INITIALIZED", "EGL_BAD_ACCESS",        "EGL_BAD_ALLOC",         "EGL_BAD_ATTRIBUTE",
        "EGL_BAD_CONFIG",    "EGL_BAD_CONTEXT",     "EGL_BAD_CURRENT_SURFACE", "EGL_BAD_DISPLAY",     "EGL_BAD_MATCH",
        "EGL_BAD_NATIVE_PIXMAP", "EGL_BAD_NATIVE_WINDOW", "EGL_BAD_PARAMETER", "EGL_BAD_SURFACE",     "EGL_CONTEXT_LOST"};
    const std::string name = code >= EGL_SUCCESS && code <= EGL_CONTEXT_LOST ? kNames[code - EGL_SUCCESS] : std::format("0x{:04x}", code);
    return Error{code == EGL_CONTEXT_LOST ? kExitDeviceLost : exitCode, std::format("gles: {} failed ({})", call, name)};
}

} // namespace gles

namespace {

constexpr unsigned kGlVersion = 0x1F02; // GL_VERSION
using GetString = const unsigned char* (*)(unsigned);

Error lastError(int exitCode, const char* call) { return gles::eglFailure(exitCode, call, eglGetError()); }

class EglContext final : public GlesContext {
public:
    ~EglContext() override {
        if (context_ != EGL_NO_CONTEXT) {
            if (eglGetCurrentContext() == context_) {
                eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            }
            eglDestroyContext(display_, context_);
        }
        dropSurface(surface_);
        dropSurface(pbuffer_);
        // Not eglTerminate: the display belongs to the process, another device may use it.
    }

    Result<void> init(const GlesContextDesc& desc) {
        display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        EGLint major = 0, minor = 0;
        if (display_ == EGL_NO_DISPLAY || !eglInitialize(display_, &major, &minor)) {
            return std::unexpected(lastError(kExitNoBackend, "eglInitialize"));
        }
        const char* const list = eglQueryString(display_, EGL_EXTENSIONS);
        const std::string extensions = " " + std::string(list ? list : "") + " ";
        const auto has = [&](const char* name) { return extensions.find(" " + std::string(name) + " ") != std::string::npos; };
        srgbWindows_ = has("EGL_KHR_gl_colorspace");
        // One config for every surface, so that the context fits each of them. The engine draws into its own targets: no depth here.
        const EGLint wanted[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
                                 EGL_RED_SIZE,        8,                  EGL_GREEN_SIZE,   8,
                                 EGL_BLUE_SIZE,       8,                  EGL_ALPHA_SIZE,   8,
                                 EGL_NONE};
        EGLint count = 0;
        if (!eglChooseConfig(display_, wanted, &config_, 1, &count)) {
            return std::unexpected(lastError(kExitNoBackend, "eglChooseConfig"));
        }
        if (count == 0) {
            return std::unexpected(Error{kExitNoBackend, "gles: no EGL config for OpenGL ES 3 with RGBA8 windows"});
        }
        eglBindAPI(EGL_OPENGL_ES_API);

        const bool egl15 = major > 1 || minor >= 5;
        const bool robust = has("EGL_EXT_create_context_robustness"); // a lost device is reported, not a crash
        for (const int version : {320, 310, 300}) {
            if (context_ != EGL_NO_CONTEXT || (desc.versionCap != 0 && version > desc.versionCap)) {
                continue;
            }
            std::vector<EGLint> attributes{EGL_CONTEXT_MAJOR_VERSION, version / 100, EGL_CONTEXT_MINOR_VERSION, version / 10 % 10};
            if (robust) {
                attributes.insert(attributes.end(),
                                  {EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY_EXT, EGL_LOSE_CONTEXT_ON_RESET_EXT});
            }
            if (desc.debug && egl15) {
                attributes.insert(attributes.end(), {EGL_CONTEXT_OPENGL_DEBUG, EGL_TRUE});
            } else if (desc.debug && has("EGL_KHR_create_context")) {
                attributes.insert(attributes.end(), {EGL_CONTEXT_FLAGS_KHR, EGL_CONTEXT_OPENGL_DEBUG_BIT_KHR});
            }
            attributes.push_back(EGL_NONE);
            context_ = eglCreateContext(display_, config_, EGL_NO_CONTEXT, attributes.data());
        }
        if (context_ == EGL_NO_CONTEXT) {
            return std::unexpected(lastError(kExitNoBackend, "eglCreateContext"));
        }
        if (!has("EGL_KHR_surfaceless_context")) {
            const EGLint size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
            pbuffer_ = eglCreatePbufferSurface(display_, config_, size);
            if (pbuffer_ == EGL_NO_SURFACE) {
                return std::unexpected(lastError(kExitNoBackend, "eglCreatePbufferSurface"));
            }
        }
        if (auto r = makeCurrent(desc.nativeWindow); !r) {
            return r;
        }
        const auto getString = reinterpret_cast<GetString>(proc("glGetString"));
        const auto* text = getString ? reinterpret_cast<const char*>(getString(kGlVersion)) : nullptr;
        int glMajor = 0, glMinor = 0;
        if (!text || std::sscanf(text, "OpenGL ES %d.%d", &glMajor, &glMinor) != 2 || glMajor < 3) {
            return std::unexpected(
                Error{kExitNoBackend, std::format("gles: the driver gave '{}', not OpenGL ES 3.0", text ? text : "")});
        }
        version_ = glMajor * 100 + glMinor * 10;
        if (desc.versionCap != 0 && version_ > desc.versionCap) {
            version_ = desc.versionCap;
        }
        if (desc.debug && !debugProcs(*this).messageCallback) {
            return std::unexpected(noDebugOutput());
        }
        return {};
    }

    int version() const override { return version_; }
    void* proc(const char* name) const override { return reinterpret_cast<void*>(eglGetProcAddress(name)); }

    Result<void> checkWindow(const SwapchainDesc& desc) const override {
        if (desc.windowSystem == WindowSystem::Default || desc.windowSystem == WindowSystem::AndroidNative) {
            return {};
        }
        return std::unexpected(Error{
            kExitUsage, std::format("gles: createSwapchain needs an ANativeWindow, got {}", toString(desc.windowSystem))});
    }

    Result<void> makeCurrent(void* nativeWindow) override {
        auto* const window = static_cast<ANativeWindow*>(nativeWindow);
        if (window != window_) {
            if (auto r = leaveWindow(); !r || !window) {
                return r;
            }
            return enterWindow(window);
        }
        const EGLSurface wanted = window ? surface_ : pbuffer_;
        if (eglGetCurrentContext() != context_ || eglGetCurrentSurface(EGL_DRAW) != wanted) {
            return use(wanted);
        }
        return {};
    }

    std::pair<uint32_t, uint32_t> fitWindow(uint32_t, uint32_t) override {
        // A surface keeps the size of the buffer that it has already taken from the window. After the window changed (a rotation), a
        // new surface has the new size at once, so no frame is stretched. Once per size: the driver may give another one.
        const std::pair size{ANativeWindow_getWidth(window_), ANativeWindow_getHeight(window_)};
        if (size != surfaceSize() && size != fitted_) {
            fitted_ = size;
            ANativeWindow* const window = window_;
            if (!leaveWindow() || !enterWindow(window)) {
                return {0, 0};
            }
        }
        const auto [width, height] = surfaceSize();
        return {static_cast<uint32_t>(width), static_cast<uint32_t>(height)};
    }

    Result<void> swap(bool vsync) override {
        if (vsync != vsync_) {
            eglSwapInterval(display_, vsync ? 1 : 0);
            vsync_ = vsync;
        }
        if (!eglSwapBuffers(display_, surface_)) {
            return std::unexpected(lastError(kExitDeviceLost, "eglSwapBuffers"));
        }
        return {};
    }

private:
    Result<void> use(EGLSurface surface) {
        if (!eglMakeCurrent(display_, surface, surface, context_)) {
            return std::unexpected(lastError(kExitDeviceLost, "eglMakeCurrent"));
        }
        return {};
    }

    // The context stays; its surface goes, so that the window can be destroyed or get another surface.
    Result<void> leaveWindow() {
        auto r = use(pbuffer_);
        dropSurface(surface_);
        window_ = nullptr;
        vsync_.reset();
        return r;
    }

    Result<void> enterWindow(ANativeWindow* window) {
        if (srgbWindows_) {
            const EGLint srgb[] = {EGL_GL_COLORSPACE_KHR, EGL_GL_COLORSPACE_SRGB_KHR, EGL_NONE};
            surface_ = eglCreateWindowSurface(display_, config_, window, srgb);
        }
        if (surface_ == EGL_NO_SURFACE) { // not every config has it: the copy to the window then writes sRGB itself
            surface_ = eglCreateWindowSurface(display_, config_, window, nullptr);
        }
        if (surface_ == EGL_NO_SURFACE) {
            return std::unexpected(lastError(kExitUsage, "eglCreateWindowSurface"));
        }
        window_ = window;
        return use(surface_);
    }

    std::pair<int32_t, int32_t> surfaceSize() const {
        EGLint width = 0, height = 0;
        eglQuerySurface(display_, surface_, EGL_WIDTH, &width);
        eglQuerySurface(display_, surface_, EGL_HEIGHT, &height);
        return {width, height};
    }

    void dropSurface(EGLSurface& surface) {
        if (surface != EGL_NO_SURFACE) {
            eglDestroySurface(display_, surface);
            surface = EGL_NO_SURFACE;
        }
    }

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLConfig config_ = nullptr;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface pbuffer_ = EGL_NO_SURFACE; // stays empty when the context can be current without a surface
    EGLSurface surface_ = EGL_NO_SURFACE;
    ANativeWindow* window_ = nullptr;
    std::pair<int32_t, int32_t> fitted_{-1, -1}; // the size that a new surface was made for
    bool srgbWindows_ = false;
    int version_ = 0;
    std::optional<bool> vsync_; // the interval belongs to the surface; empty = not set for this one
};

} // namespace

Result<std::unique_ptr<GlesContext>> GlesContext::create(const GlesContextDesc& desc) {
    auto c = std::make_unique<EglContext>();
    if (auto r = c->init(desc); !r) {
        return std::unexpected(r.error());
    }
    return c;
}

} // namespace eng::rhi
