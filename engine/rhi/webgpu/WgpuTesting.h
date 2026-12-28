#pragma once
// What the tests read from and do to a live WebGPU device (plan F10 Task 9); `device` must be a WebGPU device. No type of
// webgpu.h appears in this header.
#include "rhi/RhiTypes.h"

#include <cstddef>

namespace eng::rhi {
class IDevice;
}

namespace eng::rhi::webgpu {

struct ObjectCounts {
    size_t bindGroupLayouts = 0; // distinct layouts (they live as long as the device)
    size_t bindGroups = 0;       // API bind groups in the cache
};
ObjectCounts objectCounts(const IDevice& device);
void loseDevice(IDevice& device); // wgpuDeviceDestroy: every later call must report the lost device
// Faults that no driver of the gate gives on demand:
void failSurface(IDevice& device, SwapchainHandle swapchain, int times); // its next `times` textures are Outdated
void failWait(IDevice& device); // the next wait for a frame ends as after 30 s without an answer

} // namespace eng::rhi::webgpu
