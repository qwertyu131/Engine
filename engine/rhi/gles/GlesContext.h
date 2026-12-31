#pragma once
// The OpenGL ES context of one device: the only platform-specific part of the backend (plan F10 Task 7). GlesContextWgl.cpp:
// Windows, the driver's ES profile. GlesContextWeb.cpp: WebGL2. Android adds GlesContextEgl.cpp (F11).
//
// A context belongs to the thread that made it.
#include "rhi/Types.h"

#include <cstdint>
#include <memory>
#include <utility>

namespace eng::rhi {

struct GlesContextDesc {
    int versionCap = 0;           // 0 = highest; 300, 310, 320 = not above it
    bool debug = true;            // a debug context. noDebugOutput() where the platform should have it and does not
    void* nativeWindow = nullptr; // SwapchainDesc::nativeWindow of the first window; null = none yet
};

class GlesContext {
public:
    static Result<std::unique_ptr<GlesContext>> create(const GlesContextDesc& desc); // current when it returns
    virtual ~GlesContext() = default;
    // 300, 310, 320; never above the cap. The driver may give more than was asked for, so the backend keeps to this number.
    virtual int version() const = 0;
    virtual void* proc(const char* name) const = 0; // null = not there
    // Error{2}: `desc.windowSystem` is not one of this platform.
    virtual Result<void> checkWindow(const SwapchainDesc& desc) const = 0;
    // null = no window (hidden window, pbuffer). Cheap when nothing changes: the backend calls it at every entry. A window that
    // was current is let go, so that it can be destroyed.
    virtual Result<void> makeCurrent(void* nativeWindow) = 0;
    // For the window that is current. Gives its framebuffer this size where the program decides that (a canvas), and returns the
    // size that it has: a window of the desktop can have another one than the swapchain, or 0 x 0 when it is minimised.
    virtual std::pair<uint32_t, uint32_t> fitWindow(uint32_t width, uint32_t height) = 0;
    virtual Result<void> swap(bool vsync) = 0; // the window that is current
    // After glLinkProgram and before the first question about the program: a platform where the answer would hold up more than
    // the caller waits here in its own way.
    virtual void waitForLink() {}
};

// The debug output of the context that is current: the functions of GL_KHR_debug, or those of the core of OpenGL ES 3.2, which a
// driver may have without the name of the extension. A platform that has to have debug output (GlesContextDesc::debug) asks this.
struct GlesDebugProcs {
    void* messageCallback = nullptr; // null = no debug output
    void* objectLabel = nullptr;
};
GlesDebugProcs debugProcs(const GlesContext& context); // GlesProcs.cpp
Error noDebugOutput();                                 // Error{4} for a platform that has to have it and got no callback

} // namespace eng::rhi
