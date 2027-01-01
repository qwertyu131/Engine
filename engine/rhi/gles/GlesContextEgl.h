#pragma once
// The parts of GlesContextEgl.cpp that need no driver (plan F11 Tasks 9 and 10b). No EGL header here: eglContextAttempts() is
// tested on every platform.
#include "GlesContext.h"

#include <string>
#include <utility>
#include <vector>

namespace eng::rhi::gles {

// Values of EGL/egl.h and EGL/eglext.h; GlesContextEgl.cpp compares them.
namespace egl {
inline constexpr int kNone = 0x3038;
inline constexpr int kContextClientVersion = 0x3098; // EGL 1.4; EGL_CONTEXT_MAJOR_VERSION of EGL 1.5 is the same number
inline constexpr int kContextMinorVersion = 0x30FB;
inline constexpr int kContextFlags = 0x30FC;
inline constexpr int kContextFlagDebug = 0x0001;
inline constexpr int kContextDebug = 0x31B0;
inline constexpr int kResetStrategy = 0x3138;
inline constexpr int kLoseContextOnReset = 0x31BF;
} // namespace egl

// `extensions`: EGL_EXTENSIONS, the names with a space between them.
inline bool eglHasExtension(const std::string& extensions, const std::string& name) {
    return (" " + extensions + " ").find(" " + name + " ") != std::string::npos;
}

// The attribute lists for eglCreateContext, to be tried in this order: OpenGL ES 3.2, 3.1, 3.0, not above the cap. EGL 1.4 without
// EGL_KHR_create_context has neither a minor version nor a debug flag: the driver then chooses among the 3.x that it has,
// GL_VERSION says which, and GlesContext::version() stays at the cap. EGL_EXT_create_context_robustness needs only EGL 1.4.
inline std::vector<std::vector<int>> eglContextAttempts(const GlesContextDesc& desc, bool egl15, const std::string& extensions) {
    const bool robust = eglHasExtension(extensions, "EGL_EXT_create_context_robustness"); // a lost device is reported, not a crash
    std::vector<std::vector<int>> out;
    const auto finish = [&](std::vector<int> a) {
        if (robust) {
            a.insert(a.end(), {egl::kResetStrategy, egl::kLoseContextOnReset});
        }
        a.push_back(egl::kNone);
        out.push_back(std::move(a));
    };
    if (!egl15 && !eglHasExtension(extensions, "EGL_KHR_create_context")) {
        finish({egl::kContextClientVersion, 3});
        return out;
    }
    for (const int version : {320, 310, 300}) {
        if (desc.versionCap != 0 && version > desc.versionCap) {
            continue;
        }
        std::vector<int> a{egl::kContextClientVersion, version / 100, egl::kContextMinorVersion, version / 10 % 10};
        if (desc.debug) {
            a.insert(a.end(), {egl15 ? egl::kContextDebug : egl::kContextFlags, egl15 ? 1 : egl::kContextFlagDebug});
        }
        finish(std::move(a));
    }
    return out;
}

// The error of an EGL call by its name. EGL_CONTEXT_LOST: the device is lost (exit 5), whatever the call was.
Error eglFailure(int exitCode, const char* call, int code);

} // namespace eng::rhi::gles
