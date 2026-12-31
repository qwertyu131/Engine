#pragma once
// OpenGL ES backend: ES 3.0 / WebGL2 (tier 0) and ES 3.2 (tier 1), DeviceDesc::glesVersionCap.
#include "rhi/Rhi.h"

#include <memory>

namespace eng::rhi {

Result<std::unique_ptr<IDevice>> createGlesDevice(const DeviceDesc& desc);

} // namespace eng::rhi
