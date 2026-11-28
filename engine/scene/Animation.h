#pragma once
// Animation sampler and pose evaluator (plan F4 Task 2). Extracted from F3's Scene.cpp (interpolate / animate, the
// t = 0 pose), so there is one sampler. Semantics follow glTF-Sample-Renderer 1.1.0 by value
// (tools/refgen/node_modules/@khronosgroup/gltf-viewer/dist/gltf-viewer.js):
//   gltfAnimation.advance   maxTime = the largest last input key over the animation's channels;
//   gltfInterpolator.interpolate
//                           t = t % maxTime (JS remainder: keeps the sign; t == maxTime wraps to 0), then clamped to
//                           the channel's [input[0], input[last]]; next key = the first i with t <= input[i], clamped
//                           to [1, n - 1]; previous key = next key - 1; tn = (t - in[prev]) / (in[next] - in[prev])
//                           (so STEP at an exact key time returns the previous key); an output of exactly `stride`
//                           elements is returned as is (no interpolation);
//                           rotation LINEAR: both keys normalized, glMatrix slerp (shortest path), normalized;
//                           rotation CUBICSPLINE: the component-wise spline, normalized; STEP: the previous key;
//                           CUBICSPLINE tangents x keyDelta, element layout in-tangent, value, out-tangent;
//   gltfAnimation.advance   a `weights` channel animates node.weights when the node has them, else mesh.weights
//                           (shared by every node of that mesh); a property without a rest value is skipped;
//   glTF.computeDisjointAnimations / nonDisjointAnimations
//                           the default set: every animation none of whose channel properties (the strings
//                           /nodes/<n>/<path>, /meshes/<m>/weights or the KHR_animation_pointer pointer) is animated
//                           by an earlier member, in index order.
// Time arithmetic (wrap, clamp, key search) is in double; values are float as in F3 (the t = 0 pose stays bit-identical:
// tests/unit/scene/anim_guard_f3.json). Deviations, both for inputs Sample-Renderer turns into NaN: maxTime <= 0 gives
// t = 0, and a single-key CUBICSPLINE sampler returns its value.
#include "asset/ModelData.h"

#include <cstdint>
#include <span>
#include <vector>

namespace eng::scene {

// gltfAnimation.maxTime: the largest last input key over the channels' samplers (0 without keys).
double animationDuration(const asset::Animation& animation);

// The animations Sample-Viewer plays by default (gltf.js nonDisjointAnimations, as tools/refgen): index order, every
// animation that does not overlap an earlier one.
std::vector<uint32_t> defaultAnimationSet(const asset::ModelData& model);

// loop: t % maxTime with the JS sign rule (fmod); !loop: min(t, maxTime). maxTime <= 0 -> 0. The caller guarantees a
// finite t.
double wrapTime(double t, double maxTime, bool loop);

// gltfInterpolator.interpolate for one channel at an already wrapped t: writes `stride` floats to out (out.size() >=
// stride). `rotation` = a rotation channel (stride 4: slerp / normalize). An empty sampler writes zeros.
void sampleChannel(const asset::AnimationSampler& sampler, bool rotation, uint32_t stride, double t, std::span<float> out);

// Everything an animation can change (plan F4 Task 5 adds materials / lights / cameras).
struct Pose {
    std::vector<asset::Node> nodes;               // TRS / weights of every node
    std::vector<std::vector<float>> meshWeights;  // mesh.weights of every mesh
};
Pose restPose(const asset::ModelData& model);

// Applies the animations `active` (indices, in the given order: a later one overrides the same property) at `time`
// seconds onto `pose` (which holds the rest pose or a previous frame's values). Pointer channels and channels without a
// node are skipped here (Task 5 resolves pointers).
void applyAnimations(const asset::ModelData& model, std::span<const uint32_t> active, double time, bool loop,
                     Pose& pose);

} // namespace eng::scene
