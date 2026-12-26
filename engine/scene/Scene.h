#pragma once
// Scene instance (plan F3 Task 4): the node hierarchy of one glTF scene in its rest pose, world transforms, the draw
// list input (mesh nodes), skins and morph weights at t = 0. Animation playback is F4.
//
// Conventions follow glTF-Sample-Renderer v1.1.0 (d59d1d6), as the reference mode needs them:
//   world        GltfScene.applyTransformHierarchy (scene.js): world = parent world * local (TRS or matrix);
//   joints       Skin.computeJoints (skin.js): joint matrix = inverse(world(mesh node)) * world(joint) *
//                inverseBindMatrix, joint normal matrix = transpose(inverse(joint matrix)); the shader then applies
//                the mesh node's world matrix (primitive.vert: u_ModelMatrix * skinMatrix). The loader gives identity
//                inverse bind matrices when a skin has none (glTF 2.0 §3.7.3.2); Sample-Renderer 1.1.0 instead
//                skips the parent-inverse product in that case (a quirk not reproduced; logged as a difference);
//   morph        Node.getWeights (node.js): node.weights, else mesh.weights, else zeros;
//   extents      getSceneExtents / getExtentsFromAccessor (gltf_utils.js): per mesh primitive, the POSITION
//                accessor min / max box transformed by the node's world matrix, re-boxed, then replaced by the cube
//                centre +- |half diagonal| (a bounding sphere's box); skinning and morphing are ignored.
//   animation  plan F3 Task 6 (refgen, settings.json "animation"): every animation not overlapping an earlier one
//              (gltf.js nonDisjointAnimations) sampled at t = 0 (interpolator.js interpolate: t clamped to the first
//              key) gives the drawn pose: world, joints and morph weights; the extents (fit camera) use the rest pose.
//              The sampler is engine/scene/Animation.h (plan F4 Task 2); playback at other times is F4 Task 3.
// Every node is reached once (the loader rejects cycles and multi-parent nodes).
#include "Math.h"
#include "asset/ModelData.h"
#include "core/Result.h"

#include <vector>

namespace eng::scene {

struct DrawNode {
    int node = -1;
    int mesh = -1;
    Mat4 world;
    Mat4 normalMatrix;        // transpose(inverse(world))
    bool negativeScale = false; // det(world) < 0: the triangle winding flips (glTF 2.0 §3.7.4)
    // [2 * j] joint matrix, [2 * j + 1] joint normal matrix (the shader's jointMatrices layout); empty = no skin.
    std::vector<Mat4> joints;
    std::vector<float> morphWeights; // one per morph target of the mesh (zeros when the file has none)
    // Plan F4 Task 3 (Review Focus 3): false when |det(world)| < 1e-20 (e.g. an animated scale of 0). The draw is
    // skipped, and its normal matrix / joints are identity, so no NaN / Inf reaches the GPU.
    bool visible = true;
    // Plan F6 Task 3, KHR_node_visibility (README at da88a3b: "a node is visible if and only if its own `visible`
    // property is `true` and all its parents are visible"): false when the node or an ancestor is not visible at the
    // current pose (scene::Pose::visible). The draw is skipped (main pass, shadow casters, light selection bounds);
    // unlike `visible` above, its buffers stay valid (a pointer animation can show it again on any frame).
    bool nodeVisible = true;
    // Plan F6 Task 3, EXT_mesh_gpu_instancing: the instance of the node this draw is (index into asset::Node::instances;
    // -1 = a node without instancing). world = the node's world matrix x the instance's local TRS. Each instance is
    // its own draw here; the renderer joins them again (renderer/InstanceBatches.h).
    int instance = -1;
};

// A KHR_lights_punctual light placed by a node of the scene (plan F3 Task 7), world matrix at t = 0.
struct LightNode {
    int node = -1;
    int light = -1; // index into ModelData::lights
    Mat4 world;
    // Plan F6 Task 3, KHR_node_visibility (README at da88a3b): "When a node is not visible, all its visual features
    // including but not limited to meshes, light sources (e.g., attached with `KHR_lights_punctual`), ... are not
    // rendered." False when the light's node or an ancestor is not visible at the current pose.
    bool visible = true;
};

struct SceneInstance {
    int sceneIndex = 0;
    std::vector<Mat4> world;     // every node of the model at t = 0 (nodes outside the scene: their own hierarchy)
    std::vector<DrawNode> draws; // mesh nodes of the scene, in depth-first scene order (plan F6 Task 3: one per
                                 // EXT_mesh_gpu_instancing instance, in instance order)
    // Light nodes of the scene in glTF-Sample-Renderer renderer.js getVisibleLights order: for each node of a list,
    // the lights of its children (recursively) first, then its own (post-order).
    std::vector<LightNode> lights;
    Vec3 extentMin{0, 0, 0}, extentMax{0, 0, 0};
    bool extentsValid = false; // false: no mesh with POSITION bounds (empty scene)
};

// Plan F4 Task 3: recomputes, from `pose` (Animation.h), the world matrix of every node and of every draw (world,
// normalMatrix, negativeScale, joints, morphWeights, visible; plan F6 Task 3: nodeVisible and the instance TRS) and the
// lights' world matrices (plan F6 Task 3: and visible). The draw / light lists
// and the extents (rest pose: the fit camera) stay as instantiate made them. instantiate uses it for the t = 0 pose,
// so a static frame and an animated one share one code path.
inline constexpr float kSingularDeterminant = 1e-20f; // |det(world)| below it: the draw is not visible
struct Pose; // Animation.h
void updatePose(const asset::ModelData& model, const Pose& pose, SceneInstance& scene);

// sceneIndex -1 = gltf.scene ?? 0. Error{2} for a scene index that does not exist (a model without scenes has
// none: scene 0 of an empty scene list is an empty instance).
Result<SceneInstance> instantiate(const asset::ModelData& model, int sceneIndex);

// Sample-Renderer UserCamera.resetView (user_camera.js, v1.1.0): looks down -Z at the extents' centre from the
// distance that fits max(width, height) of the extents into yfov (and xfov = yfov * aspect), near / far from
// fitCameraPlanesToExtents (MaxNearFarRatio 10000). A degenerate scene (no extents, a single point) still gives a
// finite camera (Review Focus 5, Task 5 tests it).
struct FitCamera {
    Vec3 position{0, 0, 1};
    Vec3 target{0, 0, 0};
    Vec3 up{0, 1, 0};
    float yfov = 0.785398163f; // 45 deg
    float znear = 0.01f;
    float zfar = 100.0f;
};
FitCamera fitCamera(const SceneInstance& scene, float aspect, float yfov = 0.785398163f);

// The local transform of a node: its matrix, else its TRS.
Mat4 localMatrix(const asset::Node& node);

// World matrices of every node (scene.js applyTransformHierarchy: world = parent world * local, TRS or matrix),
// iterative (deep chains). The nodes must form a forest (the loader checks it).
std::vector<Mat4> worldMatrices(const std::vector<asset::Node>& nodes);

} // namespace eng::scene
