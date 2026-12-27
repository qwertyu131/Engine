#pragma once
// WebGPU backend (tier 1): webgpu.h in the browser and natively.
#include "rhi/Rhi.h"

#include <memory>

namespace eng::rhi {

Result<std::unique_ptr<IDevice>> createWebGpuDevice(const DeviceDesc& desc);

} // namespace eng::rhi
