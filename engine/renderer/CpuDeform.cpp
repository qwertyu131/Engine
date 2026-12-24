// CPU deformer (plan F4 Task 4). See CpuDeform.h.
#include "CpuDeform.h"

#include <algorithm>

namespace eng::renderer {

void baseVertices(const asset::Primitive& p, std::span<PbrVertex> v, const asset::Material* material) {
    const std::vector<asset::Vec4>& tangent = asset::tangentsFor(p, material);
    const UvStreams streams = uvStreams(material);
    const std::vector<asset::Vec2>&uv0 = p.texCoord[streams.set[0]], &uv1 = p.texCoord[streams.set[1]];
    for (uint32_t i = 0; i < p.vertexCount && i < v.size(); ++i) {
        PbrVertex& o = v[i];
        o = PbrVertex{};
        std::copy(p.position[i].begin(), p.position[i].end(), o.position);
        if (!p.normal.empty()) {
            std::copy(p.normal[i].begin(), p.normal[i].end(), o.normal);
        } else {
            o.normal[2] = 1.0f; // lines / points without NORMAL
        }
        if (!tangent.empty()) {
            std::copy(tangent[i].begin(), tangent[i].end(), o.tangent);
        } else {
            o.tangent[0] = 1.0f, o.tangent[3] = 1.0f;
        }
        if (!uv0.empty()) {
            o.uv0[0] = uv0[i][0], o.uv0[1] = uv0[i][1];
        }
        if (!uv1.empty()) {
            o.uv1[0] = uv1[i][0], o.uv1[1] = uv1[i][1];
        }
        if (!p.color0.empty()) {
            std::copy(p.color0[i].begin(), p.color0[i].end(), o.color);
        } else {
            o.color[0] = o.color[1] = o.color[2] = o.color[3] = 1.0f;
        }
    }
}

namespace {

// m * (x, y, z, w) (column-major Mat4, as the shader's mul(matrix, vector)).
void apply(const scene::Mat4& m, const float in[3], float w, float out[3]) {
    float r[3];
    for (int row = 0; row < 3; ++row) {
        r[row] = m.at(row, 0) * in[0] + m.at(row, 1) * in[1] + m.at(row, 2) * in[2] + m.at(row, 3) * w;
    }
    std::copy(r, r + 3, out);
}

} // namespace

void deformCpu(const asset::Primitive& p, std::span<const scene::Mat4> joints, std::span<const float> weights,
               std::span<PbrVertex> out, const asset::Material* material) {
    baseVertices(p, out, material);
    const uint32_t n = std::min<uint32_t>(p.vertexCount, static_cast<uint32_t>(out.size()));
    const UvStreams streams = uvStreams(material);
    // Morph (morph.hlsli morphDelta, then pbr.hlsl VSMain: position / normal / tangent; TEXCOORD / COLOR deltas).
    for (size_t t = 0; t < p.targets.size() && t < weights.size(); ++t) {
        const float w = weights[t];
        if (w == 0.0f) {
            continue;
        }
        const asset::MorphTarget& mt = p.targets[t];
        const std::vector<asset::Vec2>&duv0 = mt.texCoord[streams.set[0]], &duv1 = mt.texCoord[streams.set[1]];
        for (uint32_t i = 0; i < n; ++i) {
            PbrVertex& o = out[i];
            for (int k = 0; k < 3; ++k) {
                if (!mt.position.empty()) {
                    o.position[k] += w * mt.position[i][k];
                }
                if (!mt.normal.empty()) {
                    o.normal[k] += w * mt.normal[i][k];
                }
                if (!mt.tangent.empty()) {
                    o.tangent[k] += w * mt.tangent[i][k];
                }
            }
            for (int k = 0; k < 2; ++k) {
                if (!duv0.empty()) {
                    o.uv0[k] += w * duv0[i][k];
                }
                if (!duv1.empty()) {
                    o.uv1[k] += w * duv1[i][k];
                }
            }
            if (!mt.color0.empty()) {
                for (int k = 0; k < 4; ++k) {
                    o.color[k] += w * mt.color0[i][k];
                }
            }
        }
    }
    if (!p.targets.empty()) { // morph.hlsli morphColor: COLOR_0 is clamped after morphing
        for (uint32_t i = 0; i < n; ++i) {
            for (float& c : out[i].color) {
                c = std::clamp(c, 0.0f, 1.0f);
            }
        }
    }
    // Skin (skin.hlsli skinMatrix over 8 influences; identity when the weights sum to 0).
    if (joints.empty() || p.joints[0].empty() || p.weights[0].empty()) {
        return;
    }
    const size_t jointCount = joints.size() / 2;
    for (uint32_t i = 0; i < n; ++i) {
        scene::Mat4 s, sn;
        s.m.fill(0.0f);
        sn.m.fill(0.0f);
        float sum = 0.0f;
        for (int set = 0; set < 2; ++set) {
            if (p.joints[set].empty() || p.weights[set].empty()) {
                continue;
            }
            for (int k = 0; k < 4; ++k) {
                const float w = p.weights[set][i][k];
                const size_t j = p.joints[set][i][k];
                sum += w;
                if (j >= jointCount) {
                    continue; // the loader rejects JOINTS >= the joint count; never read past the array
                }
                for (size_t e = 0; e < 16; ++e) {
                    s.m[e] += w * joints[2 * j].m[e];
                    sn.m[e] += w * joints[2 * j + 1].m[e];
                }
            }
        }
        if (sum == 0.0f) {
            continue; // identity
        }
        PbrVertex& o = out[i];
        apply(s, o.position, 1.0f, o.position);
        apply(sn, o.normal, 0.0f, o.normal);
        apply(s, o.tangent, 0.0f, o.tangent);
    }
}

} // namespace eng::renderer
