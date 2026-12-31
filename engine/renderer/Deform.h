#pragma once
// Deformation paths and animated bounds (plan F4 Task 4).
//
// planDeform picks, per primitive, how its skin and morph targets are drawn on the device's tier (spec 6.2, K-C):
//   T1 / T2   Gpu / Gpu: joints and morph deltas / weights in storage buffers (shaders/common/skin.hlsli, morph.hlsli);
//   T0 skin   joints <= r.Skin.T0MaxJoints and (influences <= 4 or no morph) -> T0Uniform (the Skin cbuffer array of
//             T0_MAX_JOINTS pairs; JOINTS_1 / WEIGHTS_1 are vertex attributes only when the primitive has no morph:
//             T0 SKIN1 MORPH1 already uses the 16 attributes of FL10_0), else Cpu;
//   T0 morph  targets <= r.Morph.T0MaxTargets and position-only deltas -> T0VertexAttrib (MORPH_POSITION0..7), else Cpu;
//   T1 / T2 without vertex storage buffers (plan F10 Task 13, DeviceLimits.h) -> Cpu;
//   either Cpu -> both Cpu for that primitive (CpuDeform.h: morph then skin, as the shader; drawn with SKIN0 MORPH0).
//
// Animated bounds: per primitive, the mesh-space box of the vertices each joint influences (weight > 0; the vertices
// whose weights sum to 0 use the identity matrix, as the shader), grown by the morph targets' position-delta boxes with
// the current weights (sum over targets of max(w, 0) * max + min(w, 0) * min for the upper side, and the swapped terms
// for the lower side). The current box is the union over joints of J_i * box_i (8 corners); morph-only primitives grow
// their base box the same way. The caller transforms it by the node's world matrix (Passes.cpp: shadow-tile culling,
// light selection, the blend sort centre and the shadow scene box).
#include "asset/ModelData.h"
#include "scene/Math.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace eng::renderer {

enum class DeformPath : uint8_t { Gpu, T0Uniform, T0VertexAttrib, Cpu };
const char* toString(DeformPath p); // "gpu" | "t0-uniform" | "t0-vertex-attrib" | "cpu"

struct DeformPlan {
    DeformPath skin = DeformPath::Gpu, morph = DeformPath::Gpu;
    std::string reason; // why a path is Cpu (empty otherwise)
    // Plan F5 Task 3: where the plan applies, for the resolver's F4 detail strings ("mesh <m> primitive <p> (skin <s>,
    // <n> joints): <reason>", "mesh <m> primitive <p> (<n> targets): <reason>"). Set by the caller (Passes.cpp).
    bool skinned = false, morphed = false;
    uint32_t mesh = 0, primitive = 0;
    int skinIndex = -1;
    uint32_t joints = 0, targets = 0;
};

// skinJointCount = the joint count of the node's skin (0: no skin, or the primitive has no JOINTS_0 / WEIGHTS_0).
DeformPlan planDeform(const asset::Primitive& prim, uint32_t skinJointCount, int tier, uint32_t t0MaxJoints,
                      uint32_t t0MaxTargets, bool vertexStorage = true);

// True when a target has any delta other than POSITION (NORMAL / TANGENT / TEXCOORD_n / COLOR_0).
bool hasNonPositionDeltas(const asset::Primitive& prim);

struct Box {
    scene::Vec3 min{0, 0, 0}, max{0, 0, 0};
    bool valid = false;
    void grow(const scene::Vec3& p);
    void grow(const Box& b);
};

struct PrimitiveBounds {
    bool skinned = false;
    struct JointBox {
        uint32_t joint = 0;
        Box box;
    };
    std::vector<JointBox> joints; // skinned: per influencing joint
    Box identity;                 // skinned: vertices whose weights sum to 0 (identity skin matrix)
    Box base;                     // every vertex (unskinned primitives)
    std::vector<Box> targets;     // per morph target: the box of its position deltas (invalid without POSITION deltas)
};

PrimitiveBounds makePrimitiveBounds(const asset::Primitive& prim, bool skinned);

// The mesh-space box of the deformed primitive. joints: SceneInstance layout ([2 j] joint matrix; ignored when the
// primitive is not skinned); weights: the node's morph weights.
Box animatedBounds(const PrimitiveBounds& b, std::span<const scene::Mat4> joints, std::span<const float> weights);

} // namespace eng::renderer
