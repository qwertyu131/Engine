#pragma once
// CPU ray picking (plan F16 Task 5): the nearest triangle of a SceneInstance along a world-space ray.
//
// Appearance has no influence (plan decision D6; KHR_node_selectability: "regardless of the opacity, visibility, or
// appearance"): invisible nodes, transparent materials and back faces are hit. Only triangle topologies are; points and
// lines are not (D7). EXT_mesh_gpu_instancing draws are tested one by one and report their node.
//
// Two levels: a linear pass over the world boxes of the draws, then one BVH (binned SAH) per primitive in mesh space, built
// on the first ray that reaches the primitive. A skinned or morphed draw has a conservative box (each joint's rest
// vertices moved by the joint matrix, grown by the weighted morph deltas); only a ray through that box deforms the
// positions, refits a copy of the BVH and tests triangles.
#include "Scene.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace eng::scene {

struct Ray {
    Vec3 origin{0, 0, 0};
    Vec3 direction{0, 0, -1}; // any length
};

struct Hit {
    uint32_t node = 0;
    uint32_t primitive = 0; // of the node's mesh
    uint32_t triangle = 0;  // of the primitive (a strip has indices - 2 of them)
    double distance = 0.0;  // from the origin, world units
    Vec3 point{0, 0, 0};
};

class Picker {
public:
    explicit Picker(const asset::ModelData& model); // must outlive the picker
    ~Picker();
    Picker(const Picker&) = delete;
    Picker& operator=(const Picker&) = delete;

    // The nearest hit. Equal distances: the lowest node, then primitive, then triangle.
    //   scene        an instance of the model; always the same one
    //   poseVersion  world boxes and deformed vertices are reused while it is unchanged
    //   skipNode     skipNode[n] != 0: the ray passes through node n; may be empty
    // A ray or a world matrix that is not finite, a zero direction and a singular world matrix hit nothing, and so does a
    // triangle with a vertex that is not finite.
    std::optional<Hit> pick(const SceneInstance& scene, uint64_t poseVersion, const Ray& ray, std::span<const uint8_t> skipNode);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// The positions of `prim` after morphing and skinning, in mesh space: the position part of renderer/CpuDeform.h.
// joints: DrawNode::joints; weights: DrawNode::morphWeights.
void deformPositions(const asset::Primitive& prim, std::span<const Mat4> joints, std::span<const float> weights, std::vector<Vec3>& out);

} // namespace eng::scene
