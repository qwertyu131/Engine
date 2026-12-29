// Stub (plan F10 Task 2): the seam is in place, the device follows in plan F10 Task 7. Exit 3, so the tests of the backend
// are Skipped with this reason.
#include "GlesDevice.h"

namespace eng::rhi {

Result<std::unique_ptr<IDevice>> createGlesDevice(const DeviceDesc&) {
    return std::unexpected(Error{kExitNoBackend, "gles: the backend is not implemented yet (plan F10 Task 7)"});
}

} // namespace eng::rhi
