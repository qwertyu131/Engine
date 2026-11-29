// Animation sampler and pose evaluator (plan F4 Task 2). See Animation.h; the rules are glTF-Sample-Renderer 1.1.0's
// (@khronosgroup/gltf-viewer 1.1.0 dist/gltf-viewer.js), each cited where it is ported.
#include "Animation.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>

namespace eng::scene {

namespace {

using Path = asset::AnimationChannel::Path;
using Interp = asset::AnimationSampler::Interpolation;

void normalize4(std::span<float> q) {
    const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (l > 0.0f) {
        for (size_t i = 0; i < 4; ++i) {
            q[i] /= l;
        }
    }
}

// gltf.js computeDisjointAnimations getAnimationProperty: the property string a channel animates.
std::string propertyOf(const asset::ModelData& model, const asset::AnimationChannel& c) {
    const std::string node = c.node >= 0 ? std::to_string(c.node) : std::string("undefined");
    switch (c.path) {
    case Path::Translation: return "/nodes/" + node + "/translation";
    case Path::Rotation: return "/nodes/" + node + "/rotation";
    case Path::Scale: return "/nodes/" + node + "/scale";
    case Path::Weights: {
        const bool valid = c.node >= 0 && static_cast<size_t>(c.node) < model.nodes.size();
        if (valid && !model.nodes[c.node].weights.empty()) {
            return "/nodes/" + node + "/weights";
        }
        const int mesh = valid ? model.nodes[c.node].mesh : -1;
        return "/meshes/" + (mesh >= 0 ? std::to_string(mesh) : std::string("undefined")) + "/weights";
    }
    case Path::Pointer: return c.pointer;
    }
    return {};
}

} // namespace

double animationDuration(const asset::Animation& anim) {
    // gltfAnimation.advance: maxTime = max over the channels of the sampler's last input key.
    double maxTime = 0.0;
    for (const asset::AnimationChannel& c : anim.channels) {
        if (c.sampler >= 0 && static_cast<size_t>(c.sampler) < anim.samplers.size() &&
            !anim.samplers[c.sampler].input.empty()) {
            maxTime = std::max(maxTime, double(anim.samplers[c.sampler].input.back()));
        }
    }
    return maxTime;
}

std::vector<uint32_t> defaultAnimationSet(const asset::ModelData& model) {
    // glTF.nonDisjointAnimations as refgen / the Sample-Viewer app call it: animation i joins the set unless one of its
    // channel properties equals a property of a member already in the set. The union of the members' properties is
    // one hash set, so the check is linear in the channel count (Review Focus 1: no hang on hostile channel counts).
    std::unordered_set<std::string> taken;
    std::vector<uint32_t> set;
    std::vector<std::string> props;
    for (size_t i = 0; i < model.animations.size(); ++i) {
        props.clear();
        bool disjoint = true;
        for (const asset::AnimationChannel& c : model.animations[i].channels) {
            props.push_back(propertyOf(model, c));
            if (taken.contains(props.back())) {
                disjoint = false;
                break;
            }
        }
        if (disjoint) {
            taken.insert(props.begin(), props.end());
            set.push_back(static_cast<uint32_t>(i));
        }
    }
    return set;
}

double wrapTime(double t, double maxTime, bool loop) {
    if (!(maxTime > 0.0)) {
        return 0.0; // Sample-Renderer: t % 0 = NaN; here the constant first value (Animation.h)
    }
    // gltfInterpolator.interpolate: t = t % maxTime (JS remainder = fmod: keeps the sign, maxTime % maxTime = 0).
    return loop ? std::fmod(t, maxTime) : std::min(t, maxTime);
}

void sampleChannel(const asset::AnimationSampler& smp, bool rotation, uint32_t stride, double t, std::span<float> r) {
    const std::vector<float>& in = smp.input;
    const std::vector<float>& out = smp.output;
    std::fill(r.begin(), r.begin() + stride, 0.0f);
    if (in.empty() || stride == 0) {
        return;
    }
    const bool cubic = smp.interpolation == Interp::CubicSpline;
    const size_t keySize = size_t(stride) * (cubic ? 3 : 1);
    const auto value = [&](size_t key, size_t i) { // the key's value element (cubic: the middle of a, v, b)
        const size_t idx = key * keySize + (cubic ? stride : 0) + i;
        return idx < out.size() ? out[idx] : 0.0f;
    };
    const auto at = [&](size_t idx) { return idx < out.size() ? out[idx] : 0.0f; };
    // gltfInterpolator.interpolate: "no interpolation for single keyFrame animations".
    if (out.size() == stride) {
        std::copy_n(out.begin(), stride, r.begin());
        return;
    }
    if (in.size() == 1) { // a single CUBICSPLINE key (a, v, b): its value (Sample-Renderer divides 0 by 0 here)
        for (uint32_t i = 0; i < stride; ++i) {
            r[i] = value(0, i);
        }
        return;
    }
    // Clamped to [input[0], input[last]]; next key = first i with t <= input[i], clamped to [1, n - 1].
    t = std::clamp(t, double(in.front()), double(in.back()));
    size_t nextKey = in.size() - 1;
    for (size_t i = 0; i < in.size(); ++i) {
        if (t <= double(in[i])) {
            nextKey = std::clamp<size_t>(i, 1, in.size() - 1);
            break;
        }
    }
    const size_t prevKey = nextKey - 1;
    const float keyDelta = in[nextKey] - in[prevKey];
    const float tn = keyDelta != 0.0f ? float((t - double(in[prevKey])) / double(keyDelta)) : 0.0f;
    if (smp.interpolation == Interp::Step) {
        for (uint32_t i = 0; i < stride; ++i) {
            r[i] = value(prevKey, i);
        }
        return;
    }
    if (cubic) {
        // gltfInterpolator.cubicSpline: layout in-tangent (A), value (V), out-tangent (B); tangents x keyDelta.
        const float tSq = tn * tn, tCub = tSq * tn;
        const size_t pi = prevKey * keySize, ni = nextKey * keySize;
        for (uint32_t i = 0; i < stride; ++i) {
            const float v0 = at(pi + stride + i);
            const float a = keyDelta * at(ni + i);
            const float b = keyDelta * at(pi + 2 * stride + i);
            const float v1 = at(ni + stride + i);
            r[i] = (2 * tCub - 3 * tSq + 1) * v0 + (tCub - 2 * tSq + tn) * b + (-2 * tCub + 3 * tSq) * v1 +
                   (tCub - tSq) * a;
        }
        if (rotation && stride == 4) {
            normalize4(r); // "GLTF requires cubic spline interpolation for quaternions": normalize(result)
        }
        return;
    }
    if (rotation && stride == 4) {
        // gltfInterpolator.slerpQuat: normalized q0, q1, glMatrix slerp (shortest path), normalized.
        float q0[4], q1[4];
        for (int i = 0; i < 4; ++i) {
            q0[i] = value(prevKey, i);
            q1[i] = value(nextKey, i);
        }
        normalize4(q0);
        normalize4(q1);
        float cosom = q0[0] * q1[0] + q0[1] * q1[1] + q0[2] * q1[2] + q0[3] * q1[3];
        if (cosom < 0.0f) {
            cosom = -cosom;
            for (float& v : q1) {
                v = -v;
            }
        }
        float s0 = 1.0f - tn, s1 = tn;
        if (1.0f - cosom > 0.000001f) {
            const float omega = std::acos(cosom), sinom = std::sin(omega);
            s0 = std::sin((1.0f - tn) * omega) / sinom;
            s1 = std::sin(tn * omega) / sinom;
        }
        for (int i = 0; i < 4; ++i) {
            r[i] = s0 * q0[i] + s1 * q1[i];
        }
        normalize4(r);
        return;
    }
    // gltfInterpolator.linear
    for (uint32_t i = 0; i < stride; ++i) {
        r[i] = value(prevKey, i) * (1 - tn) + value(nextKey, i) * tn;
    }
}

Pose restPose(const asset::ModelData& model) {
    Pose p;
    p.nodes = model.nodes;
    p.meshWeights.resize(model.meshes.size());
    for (size_t m = 0; m < model.meshes.size(); ++m) {
        p.meshWeights[m] = model.meshes[m].weights;
    }
    return p;
}

void applyAnimations(const asset::ModelData& model, std::span<const uint32_t> active, double time, bool loop,
                     Pose& pose) {
    float v[4];
    for (const uint32_t a : active) {
        if (a >= model.animations.size()) {
            continue;
        }
        const asset::Animation& anim = model.animations[a];
        const double t = wrapTime(time, animationDuration(anim), loop);
        for (const asset::AnimationChannel& c : anim.channels) {
            if (c.path == Path::Pointer || c.node < 0 || static_cast<size_t>(c.node) >= pose.nodes.size() ||
                c.sampler < 0 || static_cast<size_t>(c.sampler) >= anim.samplers.size()) {
                continue;
            }
            const asset::AnimationSampler& smp = anim.samplers[c.sampler];
            asset::Node& node = pose.nodes[c.node];
            switch (c.path) {
            case Path::Translation:
                sampleChannel(smp, false, 3, t, v);
                node.translation = {v[0], v[1], v[2]};
                break;
            case Path::Rotation:
                sampleChannel(smp, true, 4, t, v);
                node.rotation = {v[0], v[1], v[2], v[3]};
                break;
            case Path::Scale:
                sampleChannel(smp, false, 3, t, v);
                node.scale = {v[0], v[1], v[2]};
                break;
            case Path::Weights: {
                // gltfAnimation.advance: node.weights when the node has them, else its mesh's (shared); the stride is
                // the rest value's length, and a property without one is skipped.
                const asset::Node& rest = model.nodes[c.node];
                std::vector<float>* w = nullptr;
                if (!rest.weights.empty()) {
                    w = &node.weights;
                } else if (rest.mesh >= 0 && static_cast<size_t>(rest.mesh) < pose.meshWeights.size()) {
                    w = &pose.meshWeights[rest.mesh];
                }
                if (w && !w->empty()) {
                    sampleChannel(smp, false, static_cast<uint32_t>(w->size()), t, *w);
                }
                break;
            }
            case Path::Pointer: break;
            }
        }
    }
}

} // namespace eng::scene
