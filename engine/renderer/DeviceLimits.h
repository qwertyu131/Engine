#pragma once
// What the renderer's storage-buffer paths need from a device (plan F10 Task 13, section 1.3). A tier 1 device does not have
// all of it: GLES 3.2 promises no storage buffer in the vertex stage and 4 in a compute shader. The passes (Passes.cpp,
// Splats.cpp) and the capability rows (CapabilityTable.cpp) ask here, so a row and the draws it describes agree.
//
// Each function gives an empty text when the device has it, else what is missing.
#include <engine/rhi/DeviceCaps.h>

#include <cstdint>
#include <format>
#include <string>

namespace eng::renderer {

inline constexpr uint32_t kSplatComputeBuffers = 7;  // shaders/splat/prepare.hlsl; sort_scatter.hlsl has 5
inline constexpr uint32_t kClusterFragmentBuffers = 3; // shaders/pbr at T1 / T2: lights, cells, light indices

// Joints, morph deltas, instances and merged shadow casters.
inline std::string lacksVertexStorage(const rhi::DeviceCaps& c) {
    return c.tier >= 1 && c.storageBuffers && c.vertexStorageBuffers ? std::string() : "no vertex storage buffers";
}

// The GPU sort of KHR_gaussian_splatting, and its draw, which reads the views in the vertex stage.
inline std::string lacksSplatCompute(const rhi::DeviceCaps& c) {
    if (c.tier == 0 || !c.computeShaders) {
        return "no compute shaders";
    }
    if (c.maxStorageBuffers.compute < kSplatComputeBuffers) {
        return std::format("{} storage buffers per compute stage, {} needed", c.maxStorageBuffers.compute, kSplatComputeBuffers);
    }
    return lacksVertexStorage(c);
}

inline std::string lacksClusterStorage(const rhi::DeviceCaps& c) {
    // An OpenGL ES 3.2 driver with too few of them is a tier 0 device (engine/rhi/gles) that still has its counts.
    const bool counted = c.tier > 0 ? c.storageBuffers : c.maxStorageBuffers != rhi::StorageLimits{};
    if (counted && c.maxStorageBuffers.fragment < kClusterFragmentBuffers) {
        return std::format("{} storage buffers per fragment stage, {} needed", c.maxStorageBuffers.fragment,
                           kClusterFragmentBuffers);
    }
    if (c.tier == 0 || !c.storageBuffers) {
        return "no storage buffers";
    }
    return {};
}

} // namespace eng::renderer
