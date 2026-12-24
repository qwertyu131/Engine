#pragma once
// KHR_gaussian_splatting math (plan F6b Task 3): no RHI. The reference implementation of shaders/splat/splat_common.hlsli
// and the whole T0 path. scripts/f06b_splat_model.py is the independent model the tests compare with.
//
// Projection (README "Splat Projection"): Sigma' = J * W * Sigma * W^T * J^T with W = view * world (upper 3 x 3) and J the
// Jacobian of the perspective projection at the splat centre, in pixels, plus the 0.3 px^2 low-pass on the diagonal. An
// orthographic camera, which the README leaves undefined, uses its constant Jacobian, the view axis as SH direction and
// the view depth as sort distance.
#include "asset/ModelData.h"
#include "scene/Math.h"

#include <cstdint>
#include <span>
#include <vector>

namespace eng::renderer {

inline constexpr float kSplatLowPass = 0.3f;         // px^2 on the diagonal of Sigma'
inline constexpr float kSplatCutoff = 3.0f;          // sigma: quad half size and pixel cutoff
inline constexpr uint32_t kSplatNoKey = 0xFFFFFFFFu; // a non-finite distance: sorted last, always culled

struct SplatView {   // 48 bytes; per-instance vertex data on the CPU path, a storage buffer on the GPU path
    float center[3]; // NDC xy, depth z
    float opacity;   // 0 = culled
    float axes[4];   // the two ellipse axes for 1 sigma, NDC units (major xy, minor xy)
    float color[4];  // splat colour space, >= 0; w unused
};
static_assert(sizeof(SplatView) == 48);

struct SplatCamera {
    scene::Mat4 view, proj;
    scene::Vec3 position{0, 0, 0};
    float width = 1, height = 1, znear = 0.01f;
    bool orthographic = false;
};

// The sort key: 0x7FFFFFFF - asuint(d2) with d2 = the squared camera distance in float32, computed in a fixed order
// without contraction, so an ascending sort draws back to front. d2 below the smallest normal float counts as 0 (GPUs
// flush denormals); a non-finite d2 gives kSplatNoKey. The GPU computes the same bits.
uint32_t splatKey(const scene::Mat4& world, const asset::Vec3& position, const scene::Vec3& camera);

// What splatKey gets for `camera`: a perspective camera's own world matrix and position; an orthographic one a matrix
// whose first row is the view depth (the others 0) and the origin, so the key orders by view depth.
struct SplatKeyFrame {
    scene::Mat4 world;
    scene::Vec3 camera;
};
SplatKeyFrame splatKeyFrame(const scene::Mat4& world, const SplatCamera& camera);

// The per-instance part of splatView.
struct SplatInstance {
    scene::Mat4 world;
    float viewWorld[9];  // upper 3 x 3 of view * world, row-major
    float shRotation[9]; // world direction -> SH frame: the inverse of the world matrix's normalized columns, row-major
    float determinant;   // of the normalized columns (+1: a rotation with positive scale)
    bool drawable;       // false: a zero-length or non-finite column
};
SplatInstance splatInstance(const scene::Mat4& world, const SplatCamera& camera);

SplatView splatView(const asset::SplatCloud& cloud, uint32_t index, const SplatInstance& instance,
                    const SplatCamera& camera, int shDegree);
SplatView splatView(const asset::SplatCloud& cloud, uint32_t index, const scene::Mat4& world, const SplatCamera& camera,
                    int shDegree);

// order[i] = the index of the i-th key in ascending order, equal keys by index (stable LSD radix, 4 x 8 bit).
void sortByKey(std::span<const uint32_t> keys, std::span<uint32_t> order);

// Budget: per-instance quotas floor(budget * count / total), the remainder one by one from instance 0; an instance's
// quota keeps the highest importance (ties: lower index). Result: (instance, splat) in instance then file order.
struct SplatRef {
    uint32_t instance, splat;
};
std::vector<SplatRef> selectSplats(std::span<const asset::SplatCloud* const> instances, uint32_t budget);

} // namespace eng::renderer
