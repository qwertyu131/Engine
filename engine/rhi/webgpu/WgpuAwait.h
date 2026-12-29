#pragma once
// The one place of the backend that waits (plan F10 Task 9). Natively wgpuInstanceWaitAny with a timeout; in the browser the
// same call, suspended by JSPI: legal only below main or an export of JSPI_EXPORTS, never inside a callback that JavaScript
// calls (tools/webtest/await_probe).
#include <engine/rhi/Types.h>

#include <webgpu/webgpu.h>

#include <memory>
#include <string_view>

namespace eng::rhi::webgpu {

// Error{5} when the future does not complete within 30 s. The callback of the future (WGPUCallbackMode_WaitAnyOnly) has run
// when this returns without an error. `queue`: browsers look for finished GPU work at each submit and otherwise rarely
// (Firefox: every 100 ms), so with a queue the wait submits nothing every millisecond.
Result<void> await(WGPUInstance instance, WGPUFuture future, std::string_view what, WGPUQueue queue = nullptr);

// State shared by a caller and a callback, which may run after the caller gave up: share() is the userdata, taken back by
// the callback (it runs exactly once).
template <class T>
void* share(const std::shared_ptr<T>& p) {
    return new std::shared_ptr<T>(p);
}
template <class T>
std::shared_ptr<T> takeShared(void* userdata) {
    const std::unique_ptr<std::shared_ptr<T>> p(static_cast<std::shared_ptr<T>*>(userdata));
    return *p;
}

} // namespace eng::rhi::webgpu
