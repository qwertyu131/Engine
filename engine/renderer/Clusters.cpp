// Clustered lighting (plan F8 Task 8). See Clusters.h.
#include "Clusters.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace eng::renderer {

namespace {

constexpr uint32_t kCells = kClusterX * kClusterY * kClusterZ;
constexpr float kDepthSlack = 1e-3f; // relative: the shader's depth and logarithm are rounded differently

float at(const std::array<float, 16>& m, int r, int c) { return m[static_cast<size_t>(c * 4 + r)]; }

// The depths that the slices are spread over. A camera whose near plane is at (or behind) the eye, or very close to it, would
// spend most slices on nothing; closer points belong to slice 0, farther ones to the last.
std::pair<float, float> sliceRange(const ClusterView& v) {
    const float zfar = std::isfinite(v.zfar) && v.zfar > 0.0f ? v.zfar : 1e4f;
    return {std::clamp(v.znear, zfar * 1e-3f, zfar * 0.5f), zfar};
}

struct Slab { // of view depth
    float near, far;
};

struct Tiles { // [x0, x1) x [y0, y1)
    uint32_t x0 = 0, x1 = 0, y0 = 0, y1 = 0;
};

// The tiles of the part of a sphere (`centre` in view space, z towards the viewer) inside a slab. A box around that part is
// projected: with w > 0 the extremes of a projected box are at its corners.
Tiles tilesOf(const ClusterView& v, const std::array<float, 3>& centre, float radius, const Slab& slab) {
    const float depth = -centre[2];
    const float d0 = std::max(slab.near, depth - radius), d1 = std::min(slab.far, depth + radius);
    if (d0 > d1) {
        return {};
    }
    const float away = std::max({d0 - depth, depth - d1, 0.0f});
    const float r = std::sqrt(std::max(0.0f, radius * radius - away * away));
    float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f};
    for (int c = 0; c < 8; ++c) {
        const float x = centre[0] + (c & 1 ? r : -r), y = centre[1] + (c & 2 ? r : -r), z = -(c & 4 ? d1 : d0);
        const float w = at(v.proj, 3, 2) * z + at(v.proj, 3, 3);
        if (!(w > 0.0f)) { // at the eye plane
            return {0, kClusterX, 0, kClusterY};
        }
        for (int k = 0; k < 2; ++k) {
            const float ndc = (at(v.proj, k, 0) * x + at(v.proj, k, 1) * y + at(v.proj, k, 2) * z + at(v.proj, k, 3)) / w;
            lo[k] = std::min(lo[k], ndc);
            hi[k] = std::max(hi[k], ndc);
        }
    }
    // One pixel more on each side: the jitter of a frame is at most half a pixel.
    const float mx = 2.0f / float(std::max(1u, v.renderSize.width)), my = 2.0f / float(std::max(1u, v.renderSize.height));
    const auto range = [](float from, float to, uint32_t n) {
        const float a = std::floor(std::clamp(from, 0.0f, 1.0f) * float(n)), b = std::floor(std::clamp(to, 0.0f, 1.0f) * float(n));
        return std::pair{static_cast<uint32_t>(a), std::min(n, static_cast<uint32_t>(b) + 1u)};
    };
    if (hi[0] + mx < -1.0f || lo[0] - mx > 1.0f || hi[1] + my < -1.0f || lo[1] - my > 1.0f) {
        return {};
    }
    const auto [x0, x1] = range((lo[0] - mx) * 0.5f + 0.5f, (hi[0] + mx) * 0.5f + 0.5f, kClusterX);
    const auto [y0, y1] = range(0.5f - (hi[1] + my) * 0.5f, 0.5f - (lo[1] - my) * 0.5f, kClusterY);
    return {std::min(x0, kClusterX - 1), x1, std::min(y0, kClusterY - 1), y1};
}

// A sphere around a cell, in world space.
std::pair<scene::Vec3, float> cellSphere(const ClusterView& v, uint32_t cell, const std::vector<Slab>& slabs) {
    const uint32_t x = cell % kClusterX, y = cell / kClusterX % kClusterY, z = cell / (kClusterX * kClusterY);
    std::array<scene::Vec3, 8> corners{};
    scene::Vec3 centre{0, 0, 0};
    for (uint32_t c = 0; c < 8; ++c) {
        const float nx = float(x + (c & 1)) / float(kClusterX) * 2.0f - 1.0f;
        const float ny = 1.0f - float(y + (c >> 1 & 1)) / float(kClusterY) * 2.0f;
        const float vz = -(c & 4 ? slabs[z].far : slabs[z].near);
        const float w = at(v.proj, 3, 2) * vz + at(v.proj, 3, 3);
        const float p[3] = {(nx * w - at(v.proj, 0, 2) * vz - at(v.proj, 0, 3)) / at(v.proj, 0, 0) - at(v.view, 0, 3),
                            (ny * w - at(v.proj, 1, 2) * vz - at(v.proj, 1, 3)) / at(v.proj, 1, 1) - at(v.view, 1, 3),
                            vz - at(v.view, 2, 3)};
        for (int k = 0; k < 3; ++k) { // the view matrix is rigid: its inverse rotation is its transpose
            corners[c][k] = at(v.view, 0, k) * p[0] + at(v.view, 1, k) * p[1] + at(v.view, 2, k) * p[2];
            centre[k] += corners[c][k] / 8.0f;
        }
    }
    float radius = 0.0f;
    for (const scene::Vec3& c : corners) {
        const scene::Vec3 d = scene::sub(c, centre);
        radius = std::max(radius, std::sqrt(scene::dot(d, d)));
    }
    return {centre, radius};
}

} // namespace

ClusterSlices clusterSlices(const ClusterView& view) {
    const auto [zn, zf] = sliceRange(view);
    ClusterSlices s;
    s.scale = float(kClusterZ) / std::log(zf / zn);
    s.bias = -std::log(zn) * s.scale;
    return s;
}

void buildClusters(const ClusterView& v, std::span<const SceneLight> lights, uint32_t perCell, ClusterGrid& out) {
    out.cells.assign(kCells, {0u, 0u});
    out.indices.clear();
    out.droppedLights = 0;
    // World coordinates far from the origin are coarse, in the shader too.
    const float slack = 4e-6f * (std::abs(at(v.view, 0, 3)) + std::abs(at(v.view, 1, 3)) + std::abs(at(v.view, 2, 3)));
    const auto [zn, zf] = sliceRange(v);
    std::vector<Slab> slabs(kClusterZ);
    for (uint32_t z = 0; z < kClusterZ; ++z) {
        const float a = zn * std::pow(zf / zn, float(z) / float(kClusterZ)), b = zn * std::pow(zf / zn, float(z + 1) / float(kClusterZ));
        slabs[z] = {a * (1.0f - kDepthSlack) - slack, b * (1.0f + kDepthSlack) + slack};
    }
    slabs.front().near = std::min(slabs.front().near, v.znear * (1.0f - kDepthSlack));

    std::vector<std::array<uint32_t, 2>> pairs; // cell, light; the lights ascend
    for (uint32_t i = 0; i < lights.size(); ++i) {
        const SceneLight& l = lights[i];
        if (!l.enabled || !l.visible) {
            continue;
        }
        if (l.type == asset::Light::Type::Directional || !(l.range > 0.0f)) {
            for (uint32_t c = 0; c < kCells; ++c) {
                pairs.push_back({c, i});
            }
            continue;
        }
        std::array<float, 3> centre{};
        for (int k = 0; k < 3; ++k) {
            centre[static_cast<size_t>(k)] = at(v.view, k, 0) * l.position[0] + at(v.view, k, 1) * l.position[1] +
                                             at(v.view, k, 2) * l.position[2] + at(v.view, k, 3);
        }
        const float radius = l.range * (1.0f + kDepthSlack) + slack;
        for (uint32_t z = 0; z < kClusterZ; ++z) {
            Slab slab = slabs[z];
            if (z + 1 == kClusterZ) {
                slab.far = std::max(slab.far, radius - centre[2]);
            }
            const Tiles t = tilesOf(v, centre, radius, slab);
            for (uint32_t y = t.y0; y < t.y1; ++y) {
                for (uint32_t x = t.x0; x < t.x1; ++x) {
                    pairs.push_back({x + kClusterX * (y + kClusterY * z), i});
                }
            }
        }
    }
    std::vector<uint32_t> counts(kCells, 0u), starts(kCells + 1, 0u);
    for (const auto& p : pairs) {
        ++counts[p[0]];
    }
    std::partial_sum(counts.begin(), counts.end(), starts.begin() + 1);
    std::vector<uint32_t> sorted(pairs.size()), next(starts.begin(), starts.end() - 1);
    for (const auto& p : pairs) {
        sorted[next[p[0]]++] = p[1];
    }
    std::vector<char> dropped(lights.size(), 0);
    std::vector<std::pair<float, uint32_t>> ranked;
    out.indices.reserve(sorted.size());
    for (uint32_t c = 0; c < kCells; ++c) {
        const std::span<uint32_t> cell(sorted.data() + starts[c], counts[c]);
        size_t kept = cell.size();
        if (kept > perCell) {
            const auto [centre, radius] = cellSphere(v, c, slabs);
            ranked.clear();
            for (const uint32_t i : cell) {
                ranked.emplace_back(lightScore(lights[i], centre, radius), i);
            }
            std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            kept = perCell;
            for (size_t k = 0; k < ranked.size(); ++k) {
                cell[k] = ranked[k].second;
                if (k >= kept) {
                    dropped[ranked[k].second] = 1;
                }
            }
            std::sort(cell.begin(), cell.begin() + static_cast<std::ptrdiff_t>(kept));
        }
        out.cells[c] = {static_cast<uint32_t>(out.indices.size()), static_cast<uint32_t>(kept)};
        out.indices.insert(out.indices.end(), cell.begin(), cell.begin() + static_cast<std::ptrdiff_t>(kept));
    }
    out.droppedLights = static_cast<uint32_t>(std::count(dropped.begin(), dropped.end(), 1));
}

} // namespace eng::renderer
