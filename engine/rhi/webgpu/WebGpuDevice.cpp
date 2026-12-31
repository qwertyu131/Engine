// Stub (plan F10 Task 2): the seam is in place, the device follows in plan F10 Task 9. Exit 3, so the tests of the backend
// are Skipped with this reason.
#include "WebGpuDevice.h"

namespace eng::rhi {

Result<std::unique_ptr<IDevice>> createWebGpuDevice(const DeviceDesc&) {
    return std::unexpected(Error{kExitNoBackend, "webgpu: the backend is not implemented yet (plan F10 Task 9)"});
}

} // namespace eng::rhi
