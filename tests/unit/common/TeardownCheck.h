#pragma once
// The D3D12 live-object report of a whole test process (plan F7 Task 5). Implemented in TeardownCheck.cpp, a library of its
// own, so the facade tests keep including include/engine only.
#include <cstdint>
#include <string>

namespace eng::test {

struct LiveObjects {
    uint32_t count = 0; // over every D3D12 device destroyed in this process
    std::string first;  // text of the first of them
};
LiveObjects liveObjects(); // {} in a build without D3D12

} // namespace eng::test
