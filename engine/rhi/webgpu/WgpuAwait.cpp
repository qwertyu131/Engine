#include "WgpuAwait.h"

#include <chrono>
#include <string>

namespace eng::rhi::webgpu {

Result<void> await(WGPUInstance instance, WGPUFuture future, std::string_view what, WGPUQueue queue) {
    using namespace std::chrono;
    constexpr nanoseconds kTimeout = 30s;
#if defined(__EMSCRIPTEN__)
    const nanoseconds slice = queue ? nanoseconds(1ms) : kTimeout; // the resolution of the timeout is 1 ms
#else
    const nanoseconds slice = kTimeout;
#endif
    const auto end = steady_clock::now() + kTimeout;
    WGPUFutureWaitInfo info{future, false};
    for (;;) {
        const WGPUWaitStatus status = wgpuInstanceWaitAny(instance, 1, &info, static_cast<uint64_t>(slice.count()));
        if (status == WGPUWaitStatus_Success) {
            return {};
        }
        if (status != WGPUWaitStatus_TimedOut || steady_clock::now() >= end) {
            return std::unexpected(Error{kExitDeviceLost, "webgpu: " + std::string(what) + ": " +
                                                              (status == WGPUWaitStatus_TimedOut
                                                                   ? "no answer within 30 s"
                                                                   : "wait failed, status " + std::to_string(int(status)))});
        }
        if (queue) {
            wgpuQueueSubmit(queue, 0, nullptr);
        }
    }
}

} // namespace eng::rhi::webgpu
