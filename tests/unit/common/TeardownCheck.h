#pragma once
// What a test process does around its devices: the D3D12 live-object report (plan F7 Task 5) and the Metal validation (F13 Task 8). Implemented in TeardownCheck.cpp, a library of its
// own, so the facade tests keep including include/engine only.
#include <cstdint>
#include <string>

namespace eng::test {

struct LiveObjects {
    uint32_t count = 0; // over every D3D12 device destroyed in this process
    std::string first;  // text of the first of them
};
LiveObjects liveObjects(); // {} in a build without D3D12

// Before the first device of the process: turns on the Metal API validation (apps/common/MetalValidation.h). Nothing in a build
// without Metal.
void prepareDevice();

} // namespace eng::test
