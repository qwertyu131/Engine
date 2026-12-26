#pragma once
// Shadow planning (plan F3 Task 7, normal mode): which shadow-atlas tiles the punctual lights get this frame and their
// light view-projections. Passes.cpp renders the casters of every tile into one D32 atlas (a depth-only pass) and the
// PBR shader reads it (shaders/pbr/lights.hlsli).
//
//   directional  cascaded shadow maps: r.Shadow.CascadeCount slices of the camera frustum between the near plane and
//                min(r.Shadow.Distance, camera far, the scene's farthest view depth), split with the practical scheme
//                (lambda 0.75 between logarithmic and uniform); each slice's bounding sphere gets an orthographic tile
//                (texel-snapped centre, depth range covering the whole scene so off-slice casters still cast);
//   spot         one perspective tile: the light's cone (2 x outer angle + 2 texels), near = far / 1000, far = range
//                or the farthest scene corner;
//   point        six 90-degree perspective tiles (+X, -X, +Y, -Y, +Z, -Z, widened by 2 texels so PCF stays inside the
//                face), gated by r.Shadow.PointLights. Plan F5 Task 5 (r.Shadow.MaxPointLights = N): only the N enabled
//                point lights with the largest intensity / max(distance to the camera, 0.1)^2 get tiles (ties: the
//                lower light index); the others light without a shadow. The tiles stay in light order.
// Tiles are square, r.Shadow.MapResolution texels, packed in a grid of ceil(sqrt(n)) columns; the atlas is at most
// min(8192, maxTexture2D) wide, smaller tiles when needed. At most kMaxShadowTiles (64) tiles: lights beyond that cast
// no shadow (warned once per renderer).
#include "Lights.h"
#include "RenderSettings.h"
#include "core/Result.h"
#include "rhi/Rhi.h"
#include "scene/Math.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace eng::renderer {

struct ShadowCamera {
    scene::Vec3 position{0, 0, 0};
    scene::Vec3 forward{0, 0, -1};
    scene::Vec3 up{0, 1, 0};
    float yfov = 0.785398163f;
    float aspect = 1.0f;
    float znear = 0.01f;
    float zfar = 100.0f;
};

struct ShadowTile {
    scene::Mat4 viewProj;               // world -> tile clip
    std::array<float, 4> rect{};        // atlas texel x, y, edge, cascade far view depth (directional)
    std::array<float, 4> params{};      // texel world size (perspective: per unit distance), perspective, near, far
    std::array<std::array<float, 4>, 6> planes{}; // frustum planes (a, b, c, d), inside: a x + b y + c z + d >= 0
};

struct ShadowPlan {
    std::vector<ShadowTile> tiles;
    std::vector<LightShadow> perLight; // per scene light (lights index)
    uint32_t tileSize = 0;
    uint32_t atlasSize = 0;            // square atlas edge; 0 = no tile
    bool truncated = false;            // some light got no tile (kMaxShadowTiles)
    // Plan F5 Task 5 (r.Shadow.MaxPointLights): enabled point lights that would cast with r.Shadow.PointLights, and
    // those kept by the budget (the renderer logs "r.Shadow.MaxPointLights <n>: <kept> of <candidates> ..." once when
    // it keeps fewer).
    uint32_t pointShadowCandidates = 0;
    uint32_t pointShadowLights = 0;
};

// Scene bounds: world AABB of every drawn primitive (valid = false: nothing to shadow).
struct ShadowSceneBounds {
    scene::Vec3 min{0, 0, 0}, max{0, 0, 0};
    bool valid = false;
};

ShadowPlan planShadows(const std::vector<SceneLight>& lights, const LightingSettings& settings,
                       const ShadowCamera& camera, const ShadowSceneBounds& bounds, uint32_t maxAtlasSize);

// True when the sphere (centre, radius) is not fully outside the tile's frustum.
bool sphereInTile(const ShadowTile& tile, const scene::Vec3& centre, float radius);

// Plan F4 Task 4: a shadow caster's world bounding sphere (from its animated bounds when it is skinned / morphed);
// valid = false: unbounded (always drawn).
struct CasterSphere {
    scene::Vec3 centre{0, 0, 0};
    float radius = 0.0f;
    bool valid = false;
};
// Indices of the casters drawn into `tile`: those whose sphere touches its frustum, and every invalid one.
std::vector<uint32_t> casterIndicesInTile(const ShadowTile& tile, std::span<const CasterSphere> casters);

// Plan F8 Task 8: the rigid opaque casters of a scene in one vertex and one index buffer (shaders/shadow/shadow_merged.hlsl),
// so that a tile takes a few index ranges instead of a draw per caster. The casters' world matrices are fixed when it is
// made: a caster that has moved since is not drawn from here.
struct MergeInput {
    std::span<const scene::Vec3> positions;
    std::span<const uint32_t> indices;
    scene::Mat4 world;
    scene::Vec3 centre{0, 0, 0}; // of its world bounds
};
struct MergedCasters {
    rhi::BufferHandle vertices, indices, matrices; // float3 position + uint caster; uint32; world matrix per caster
    std::vector<uint32_t> firstIndex, indexCount;  // per caster, in the order of the index buffer
    std::vector<scene::Mat4> worlds;               // per caster
    std::vector<uint32_t> source;                  // per caster: its position in `inputs`
    uint64_t bytes = 0;                            // of the three buffers
    void release(rhi::IDevice& device);
};
inline constexpr uint64_t kMaxMergedIndices = 4'000'000;
// Casters that are near each other get neighbouring places (Morton order), because a tile sees casters that are near each
// other. Null buffers when there are no inputs or more than kMaxMergedIndices indices or vertices.
Result<MergedCasters> mergeCasters(rhi::IDevice& device, std::span<const MergeInput> inputs);

struct IndexRange {
    uint32_t first = 0, count = 0;
    bool operator==(const IndexRange&) const = default;
};
// The index ranges that draw `casters` (ascending places in `m`). Neighbours join, also over a gap of at most kMaxGapIndices
// indices whose casters are all `drawable`: the caller promises that drawing one of those changes nothing.
inline constexpr uint32_t kMaxGapIndices = 6000;
std::vector<IndexRange> mergedRanges(const MergedCasters& m, std::span<const uint32_t> casters, const std::vector<bool>& drawable);

} // namespace eng::renderer
