#include "MtlCommon.h"

namespace eng::rhi {

Result<std::unique_ptr<IDevice>> createMetalDevice(const DeviceDesc&) {
    return std::unexpected(Error{kExitNoBackend, "metal: the backend is not implemented yet (plan F13 Task 5)"});
}

} // namespace eng::rhi
