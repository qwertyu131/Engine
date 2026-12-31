#pragma once
// What the tests read from a live D3D12 device (plan F7 Task 3); `device` must be a D3D12 device. No D3D12 type appears
// in this header. The report of a destroyed device is in D3D12Teardown.h.
#include <cstddef>
#include <cstdint>

namespace eng::rhi {
class IDevice;
}

namespace eng::rhi::d3d12 {

size_t stagingAllocations(const IDevice& device); // upload-heap allocations the transfer batches hold
size_t uniqueSamplerTables(const IDevice& device); // live tables of the sampler heap (SamplerTableCache)
// How often a draw set the root arguments of a bind group so far (a draw after an equal one sets none).
uint64_t drawRootArgumentSets(const IDevice& device);

} // namespace eng::rhi::d3d12
