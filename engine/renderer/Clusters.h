#pragma once
// Clustered lighting (plan F8 Task 8): the camera's frustum cut into kClusterX x kClusterY screen tiles and kClusterZ depth
// slices, each cell with the list of the lights that can reach it. The pixel shader (shaders/pbr/lights.hlsli) finds its cell
// from its position and its view depth and loops over that list only. Built on the CPU every frame. T1 / T2 only: T0 has no
// storage buffers.
#include "FrameGraph.h"
#include "Lights.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace eng::renderer {

inline constexpr uint32_t kClusterX = 16, kClusterY = 9, kClusterZ = 24, kMaxClusteredLights = 1024;

struct ClusterView { // the camera without jitter: the grid does not change with it
    std::array<float, 16> view{}, proj{}; // column-major; clip z in [0, 1], y up
    float znear = 0.01f, zfar = 100.0f;
    FgSize renderSize;
};

// The cells in x + kClusterX * (y + kClusterY * z) order, y = 0 the top row, z = 0 at the camera.
struct ClusterGrid {
    std::vector<std::array<uint32_t, 2>> cells; // offset, count
    std::vector<uint32_t> indices;              // light indices, ascending inside a cell
    uint32_t droppedLights = 0;                 // lights that some cell left out, because it had more than perCell
    bool operator==(const ClusterGrid&) const = default;
};

// Conservative: a light is in every cell that its sphere (position, range) touches; the cone of a spot is not looked at.
// Directional lights and those without a range are in all cells, disabled and hidden ones in none. A cell with more than
// `perCell` lights keeps the strongest at its centre (lightScore, as selectLights).
void buildClusters(const ClusterView& view, std::span<const SceneLight> lights, uint32_t perCell, ClusterGrid& out);

// The slice of a view depth is floor(log(depth) * scale + bias), clamped to the grid.
struct ClusterSlices {
    float scale = 0.0f, bias = 0.0f;
};
ClusterSlices clusterSlices(const ClusterView& view);

} // namespace eng::renderer
