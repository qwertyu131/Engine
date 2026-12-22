#pragma once
// What the debug layer reported when the last D3D12 device of an adapter was destroyed (plan F7 Task 2). The live-object
// report exists only after ~D3D12Device released everything, when no IDevice is left to return an error: tests read it
// here. No D3D12 type appears in this header.
#include <cstdint>
#include <string>

namespace eng::rhi::d3d12 {

struct TeardownReport {
    uint32_t teardowns = 0;   // devices destroyed with a live-object report since the process started
    uint32_t liveObjects = 0; // live objects other than the device in the last report (each is logged as an error)
    std::string first;        // text of the first of them
};
TeardownReport lastTeardown();

} // namespace eng::rhi::d3d12
