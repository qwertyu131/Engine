// OpenGL ES on Windows: WGL_EXT_create_context_es2_profile of the display driver (plan F10 Task 7; the probe is tools/glprobe).
// One window that is never shown per context; the window of a swapchain gets the same pixel format.
#include "GlesContext.h"

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace eng::rhi {

namespace {

constexpr int kMajorVersion = 0x2091, kMinorVersion = 0x2092, kContextFlags = 0x2094, kProfileMask = 0x9126, kDebugBit = 0x1,
              kEs2ProfileBit = 0x4, kResetStrategy = 0x8256, kLoseContextOnReset = 0x8252;
constexpr unsigned kGlVersion = 0x1F02, kGlExtensions = 0x1F03, kGlNumExtensions = 0x821D; // GL_VERSION, ...

using CreateContextAttribs = HGLRC(WINAPI*)(HDC, HGLRC, const int*);
using GetExtensionsString = const char*(WINAPI*)(HDC);
using SwapInterval = BOOL(WINAPI*)(int);
using GetString = const unsigned char*(WINAPI*)(unsigned);
using GetStringi = const unsigned char*(WINAPI*)(unsigned, unsigned);
using GetIntegerv = void(WINAPI*)(unsigned, int*);

void* wglProc(const char* name) {
    void* p = reinterpret_cast<void*>(wglGetProcAddress(name));
    if (const auto v = reinterpret_cast<intptr_t>(p); v >= -1 && v <= 3) { // some drivers return 1, 2, 3 or -1 for "not found"
        // OpenGL 1.1 functions are exports of the DLL.
        p = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"opengl32.dll"), name));
    }
    return p;
}

Error lastError(int exitCode, const char* what) {
    return Error{exitCode, std::format("gles: {} failed (GetLastError 0x{:08x})", what, GetLastError())};
}

Result<void> setPixelFormat(HDC dc) {
    PIXELFORMATDESCRIPTOR format{};
    format.nSize = sizeof(format);
    format.nVersion = 1;
    format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    format.iPixelType = PFD_TYPE_RGBA;
    format.cColorBits = 32;
    if (GetPixelFormat(dc) == 0 && !SetPixelFormat(dc, ChoosePixelFormat(dc, &format), &format)) { // once per window
        return std::unexpected(lastError(kExitNoBackend, "SetPixelFormat"));
    }
    return {};
}

class WglContext final : public GlesContext {
public:
    ~WglContext() override {
        if (context_) {
            if (wglGetCurrentContext() == context_) {
                wglMakeCurrent(nullptr, nullptr);
            }
            wglDeleteContext(context_);
        }
        leaveWindow();
        if (hiddenDc_) {
            ReleaseDC(hidden_, hiddenDc_);
        }
        if (hidden_) {
            DestroyWindow(hidden_);
        }
    }

    Result<void> init(const GlesContextDesc& desc) {
        hidden_ = CreateWindowExW(0, L"STATIC", L"engine gles", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, GetModuleHandleW(nullptr),
                                  nullptr);
        hiddenDc_ = hidden_ ? GetDC(hidden_) : nullptr;
        if (!hiddenDc_) {
            return std::unexpected(lastError(kExitNoBackend, "CreateWindow"));
        }
        if (auto r = setPixelFormat(hiddenDc_); !r) {
            return r;
        }
        // The functions that make an ES context are found through any context of the driver.
        const HGLRC desktop = wglCreateContext(hiddenDc_);
        if (!desktop || !wglMakeCurrent(hiddenDc_, desktop)) {
            const Error e = lastError(kExitNoBackend, "wglCreateContext");
            if (desktop) {
                wglDeleteContext(desktop);
            }
            return std::unexpected(e);
        }
        const auto extensionsOf = reinterpret_cast<GetExtensionsString>(wglProc("wglGetExtensionsStringARB"));
        const auto create = reinterpret_cast<CreateContextAttribs>(wglProc("wglCreateContextAttribsARB"));
        const std::string extensions = " " + std::string(extensionsOf ? extensionsOf(hiddenDc_) : "") + " ";
        const auto has = [&](const char* name) { return extensions.find(" " + std::string(name) + " ") != std::string::npos; };
        const bool profile = create && has("WGL_EXT_create_context_es2_profile");
        const bool robust = has("WGL_ARB_create_context_robustness"); // a lost device is reported, not a crash
        for (const int version : {320, 310, 300}) {
            if (!profile || context_ || (desc.versionCap != 0 && version > desc.versionCap)) {
                continue;
            }
            std::vector<int> attributes{kMajorVersion, version / 100, kMinorVersion, version / 10 % 10,
                                        kProfileMask,  kEs2ProfileBit, kContextFlags, desc.debug ? kDebugBit : 0};
            if (robust) {
                attributes.insert(attributes.end(), {kResetStrategy, kLoseContextOnReset});
            }
            attributes.push_back(0);
            context_ = create(hiddenDc_, nullptr, attributes.data());
        }
        const Error none = profile ? lastError(kExitNoBackend, "wglCreateContextAttribsARB")
                                   : Error{kExitNoBackend, "gles: the driver has no WGL_EXT_create_context_es2_profile"};
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(desktop);
        if (!context_) {
            return std::unexpected(none);
        }
        if (auto r = makeCurrent(desc.nativeWindow); !r) {
            return r;
        }
        const auto getString = reinterpret_cast<GetString>(proc("glGetString"));
        const auto* text = getString ? reinterpret_cast<const char*>(getString(kGlVersion)) : nullptr;
        int major = 0, minor = 0;
        if (!text || sscanf_s(text, "OpenGL ES %d.%d", &major, &minor) != 2 || major < 3) {
            return std::unexpected(
                Error{kExitNoBackend, std::format("gles: the driver gave '{}', not OpenGL ES 3.0", text ? text : "")});
        }
        version_ = major * 100 + minor * 10;
        if (desc.versionCap != 0 && version_ > desc.versionCap) {
            version_ = desc.versionCap;
        }
        if (desc.debug && !hasDebugOutput()) {
            return std::unexpected(Error{kExitValidation, "validation layer not available: GL_KHR_debug"});
        }
        swapInterval_ = reinterpret_cast<SwapInterval>(proc("wglSwapIntervalEXT"));
        return {};
    }

    int version() const override { return version_; }
    void* proc(const char* name) const override { return wglProc(name); }

    Result<void> checkWindow(const SwapchainDesc& desc) const override {
        if (desc.windowSystem == WindowSystem::Default || desc.windowSystem == WindowSystem::Win32) {
            return {};
        }
        return std::unexpected(Error{
            kExitUsage, std::format("gles: createSwapchain needs a Win32 window, got {}", toString(desc.windowSystem))});
    }

    Result<void> makeCurrent(void* nativeWindow) override {
        const HWND window = static_cast<HWND>(nativeWindow);
        if (window != window_) {
            const HDC dc = window ? GetDC(window) : nullptr;
            if (window && !dc) {
                return std::unexpected(Error{kExitUsage, "gles: the native window is not a window"});
            }
            if (auto r = window ? setPixelFormat(dc) : Result<void>(); !r) {
                ReleaseDC(window, dc);
                return r;
            }
            leaveWindow();
            window_ = window;
            windowDc_ = dc;
        }
        const HDC dc = window ? windowDc_ : hiddenDc_;
        if (wglGetCurrentContext() != context_ || wglGetCurrentDC() != dc) {
            if (!wglMakeCurrent(dc, context_)) {
                return std::unexpected(lastError(kExitDeviceLost, "wglMakeCurrent"));
            }
        }
        return {};
    }

    std::pair<uint32_t, uint32_t> fitWindow(uint32_t, uint32_t) override {
        RECT r{};
        GetClientRect(window_, &r);
        return {static_cast<uint32_t>(r.right), static_cast<uint32_t>(r.bottom)};
    }

    Result<void> swap(bool vsync) override {
        if (swapInterval_ && vsync != vsync_) {
            swapInterval_(vsync ? 1 : 0);
            vsync_ = vsync;
        }
        if (!SwapBuffers(wglGetCurrentDC())) {
            return std::unexpected(lastError(kExitDeviceLost, "SwapBuffers"));
        }
        return {};
    }

private:
    // The name in the list and the function: some drivers return a function for any name. loadProcs asks for the same.
    bool hasDebugOutput() const {
        const auto getInteger = reinterpret_cast<GetIntegerv>(proc("glGetIntegerv"));
        const auto getName = reinterpret_cast<GetStringi>(proc("glGetStringi"));
        int count = 0;
        if (getInteger && getName && proc("glDebugMessageCallbackKHR")) {
            getInteger(kGlNumExtensions, &count);
        }
        for (int i = 0; i < count; ++i) {
            const auto* name = reinterpret_cast<const char*>(getName(kGlExtensions, static_cast<unsigned>(i)));
            if (name && std::string_view(name) == "GL_KHR_debug") {
                return true;
            }
        }
        return false;
    }

    void leaveWindow() {
        if (windowDc_) {
            if (wglGetCurrentDC() == windowDc_) {
                wglMakeCurrent(nullptr, nullptr);
            }
            ReleaseDC(window_, windowDc_);
        }
        window_ = nullptr;
        windowDc_ = nullptr;
        vsync_.reset();
    }

    HWND hidden_ = nullptr, window_ = nullptr;
    HDC hiddenDc_ = nullptr, windowDc_ = nullptr;
    HGLRC context_ = nullptr;
    int version_ = 0;
    SwapInterval swapInterval_ = nullptr;
    std::optional<bool> vsync_; // the interval belongs to the window; empty = not set for this one
};

} // namespace

Result<std::unique_ptr<GlesContext>> GlesContext::create(const GlesContextDesc& desc) {
    auto c = std::make_unique<WglContext>();
    if (auto r = c->init(desc); !r) {
        return std::unexpected(r.error());
    }
    return c;
}

} // namespace eng::rhi
