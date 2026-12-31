// Deformation paths and animated bounds (plan F4 Task 4). See Deform.h.
#include "Deform.h"

#include <algorithm>
#include <format>

namespace eng::renderer {

const char* toString(DeformPath p) {
    switch (p) {
    case DeformPath::Gpu: return "gpu";
    case DeformPath::T0Uniform: return "t0-uniform";
    case DeformPath::T0VertexAttrib: return "t0-vertex-attrib";
    case DeformPath::Cpu: return "cpu";
    }
    return "?";
}

bool hasNonPositionDeltas(const asset::Primitive& prim) {
    for (const asset::MorphTarget& t : prim.targets) {
        if (!t.normal.empty() || !t.tangent.empty() || !t.color0.empty() ||
            std::any_of(t.texCoord.begin(), t.texCoord.end(), [](const auto& d) { return !d.empty(); })) {
            return true;
        }
    }
    return false;
}

DeformPlan planDeform(const asset::Primitive& prim, uint32_t skinJointCount, int tier, uint32_t t0MaxJoints,
                      uint32_t t0MaxTargets, bool vertexStorage) {
    DeformPlan plan;
    if (tier >= 1 && vertexStorage) {
        return plan; // T1 / T2: storage buffers
    }
    const bool skinned = skinJointCount > 0 && !prim.joints[0].empty() && !prim.weights[0].empty();
    const bool morph = !prim.targets.empty();
    if (tier >= 1) { // plan F10 Task 13: these tiers have no uniform array and no morph attributes
        plan.skin = skinned ? DeformPath::Cpu : DeformPath::Gpu;
        plan.morph = morph ? DeformPath::Cpu : DeformPath::Gpu;
        if (skinned || morph) {
            plan.reason = "no vertex storage buffers";
        }
        return plan;
    }
    const bool eight = skinned && !prim.joints[1].empty() && !prim.weights[1].empty();
    std::string why;
    if (skinned) {
        if (skinJointCount > t0MaxJoints) {
            plan.skin = DeformPath::Cpu;
            why = std::format("{} joints > r.Skin.T0MaxJoints {}", skinJointCount, t0MaxJoints);
        } else if (eight && morph) {
            plan.skin = DeformPath::Cpu;
            why = "8 influences with morph targets (T0 SKIN1 MORPH1 has the attributes of 4)";
        } else {
            plan.skin = DeformPath::T0Uniform;
        }
    }
    if (morph) {
        if (prim.targets.size() > t0MaxTargets) {
            plan.morph = DeformPath::Cpu;
            why += std::format("{}{} targets > r.Morph.T0MaxTargets {}", why.empty() ? "" : "; ", prim.targets.size(),
                               t0MaxTargets);
        } else if (hasNonPositionDeltas(prim)) {
            plan.morph = DeformPath::Cpu;
            why += std::string(why.empty() ? "" : "; ") +
                   "NORMAL / TANGENT / TEXCOORD / COLOR deltas (T0 vertex attributes carry positions only)";
        } else {
            plan.morph = DeformPath::T0VertexAttrib;
        }
    }
    if (plan.skin == DeformPath::Cpu || plan.morph == DeformPath::Cpu) {
        // One CPU pass deforms the whole vertex (morph then skin): both paths of the primitive go to the CPU.
        if (skinned) {
            plan.skin = DeformPath::Cpu;
        }
        if (morph) {
            plan.morph = DeformPath::Cpu;
        }
        plan.reason = why;
    }
    return plan;
}

void Box::grow(const scene::Vec3& p) {
    for (int k = 0; k < 3; ++k) {
        min[k] = valid ? std::min(min[k], p[k]) : p[k];
        max[k] = valid ? std::max(max[k], p[k]) : p[k];
    }
    valid = true;
}

void Box::grow(const Box& b) {
    if (b.valid) {
        grow(b.min);
        grow(b.max);
    }
}

PrimitiveBounds makePrimitiveBounds(const asset::Primitive& prim, bool skinned) {
    PrimitiveBounds out;
    out.skinned = skinned && !prim.joints[0].empty() && !prim.weights[0].empty();
    for (const scene::Vec3& p : prim.position) {
        out.base.grow(p);
    }
    for (const asset::MorphTarget& t : prim.targets) {
        Box b;
        for (const scene::Vec3& d : t.position) {
            b.grow(d);
        }
        out.targets.push_back(b);
    }
    if (!out.skinned) {
        return out;
    }
    std::vector<int> slot; // joint -> index into out.joints (-1: none yet)
    for (uint32_t v = 0; v < prim.vertexCount && v < prim.position.size(); ++v) {
        float sum = 0.0f;
        for (int set = 0; set < 2; ++set) {
            if (prim.joints[set].empty() || prim.weights[set].empty()) {
                continue;
            }
            for (int k = 0; k < 4; ++k) {
                const float w = prim.weights[set][v][k];
                sum += w;
                if (w == 0.0f) {
                    continue;
                }
                const uint16_t j = prim.joints[set][v][k];
                if (slot.size() <= j) {
                    slot.resize(size_t(j) + 1, -1);
                }
                if (slot[j] < 0) {
                    slot[j] = static_cast<int>(out.joints.size());
                    out.joints.push_back({j, Box{}});
                }
                out.joints[slot[j]].box.grow(prim.position[v]);
            }
        }
        if (sum == 0.0f) {
            out.identity.grow(prim.position[v]); // the shader's identity skin matrix
        }
    }
    return out;
}

namespace {

// `box` grown by the weighted morph delta boxes (a negative weight swaps a target's min and max).
Box morphed(const Box& box, const std::vector<Box>& targets, std::span<const float> weights) {
    if (!box.valid) {
        return box;
    }
    Box out = box;
    for (size_t t = 0; t < targets.size() && t < weights.size(); ++t) {
        const Box& d = targets[t];
        const float w = weights[t];
        if (!d.valid || w == 0.0f) {
            continue;
        }
        for (int k = 0; k < 3; ++k) {
            out.min[k] += std::max(w, 0.0f) * d.min[k] + std::min(w, 0.0f) * d.max[k];
            out.max[k] += std::max(w, 0.0f) * d.max[k] + std::min(w, 0.0f) * d.min[k];
        }
    }
    return out;
}

void growTransformed(Box& out, const scene::Mat4& m, const Box& b) {
    if (!b.valid) {
        return;
    }
    for (int c = 0; c < 8; ++c) {
        const scene::Vec3 p{(c & 1) ? b.max[0] : b.min[0], (c & 2) ? b.max[1] : b.min[1], (c & 4) ? b.max[2] : b.min[2]};
        out.grow(scene::transformPoint(m, p));
    }
}

} // namespace

Box animatedBounds(const PrimitiveBounds& b, std::span<const scene::Mat4> joints, std::span<const float> weights) {
    if (!b.skinned) {
        return morphed(b.base, b.targets, weights);
    }
    Box out;
    for (const PrimitiveBounds::JointBox& jb : b.joints) {
        const size_t i = size_t(jb.joint) * 2;
        if (i < joints.size()) {
            growTransformed(out, joints[i], morphed(jb.box, b.targets, weights));
        }
    }
    out.grow(morphed(b.identity, b.targets, weights));
    return out;
}

} // namespace eng::renderer
