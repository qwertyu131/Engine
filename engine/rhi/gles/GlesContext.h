#pragma once
// The OpenGL ES context of one device: the only platform-specific part of the backend (plan F10 Task 7). GlesContextWgl.cpp:
// Windows, the driver's ES profile. GlesContextWeb.cpp: WebGL2. Android adds GlesContextEgl.cpp (F11).
//
// A context belongs to the thread that made it.
#include "rhi/Types.h"

#include <memory>

namespace eng::rhi {

struct GlesContextDesc {
    int versionCap = 0;           // 0 = highest; 300, 310, 320 = not above it
    bool debug = true;            // a debug context. Error{4} where the platform should have GL_KHR_debug and does not
    void* nativeWindow = nullptr; // SwapchainDesc::nativeWindow of the first window; null = none yet
};

class GlesContext {
public:
    static Result<std::unique_ptr<GlesContext>> create(const GlesContextDesc& desc); // current when it returns
    virtual ~GlesContext() = default;
    // 300, 310, 320; never above the cap. The driver may give more than was asked for, so the backend keeps to this number.
    virtual int version() const = 0;
    virtual void* proc(const char* name) const = 0; // null = not there
    // null = no window (hidden window, pbuffer). Cheap when nothing changes: the backend calls it at every entry.
    virtual Result<void> makeCurrent(void* nativeWindow) = 0;
    virtual void swap(bool vsync) = 0; // the window that is current
};

} // namespace eng::rhi
