// Scene instance (plan F3 Task 4). See Scene.h; the formulas follow glTF-Sample-Renderer v1.1.0 (d59d1d6):
// scene.js applyTransformHierarchy, skin.js computeJoints, node.js getWeights, gltf_utils.js getSceneExtents. The pose
// comes from Animation.h (plan F4 Task 2: F3's interpolate / animate moved there unchanged in behaviour).
#include "Scene.h"

#include "Animation.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace eng::scene {

namespace {

Mat4 localOf(const asset::Node& n) {
    if (n.hasMatrix) {
        Mat4 m;
        for (size_t i = 0; i < 16; ++i) {
            m.m[i] = n.matrix[i];
        }
        return m;
    }
    return trs({n.translation[0], n.translation[1], n.translation[2]},
               {n.rotation[0], n.rotation[1], n.rotation[2], n.rotation[3]}, {n.scale[0], n.scale[1], n.scale[2]});
}

} // namespace

// World transforms of every hierarchy (scene.js applyTransformHierarchy), iteratively (deep chains).
std::vector<Mat4> worldMatrices(const std::vector<asset::Node>& nodes) {
    std::vector<Mat4> world(nodes.size(), Mat4{});
    for (size_t r = 0; r < nodes.size(); ++r) {
        if (nodes[r].parent >= 0) {
            continue;
        }
        std::vector<std::pair<int, Mat4>> stack{{static_cast<int>(r), Mat4{}}};
        while (!stack.empty()) {
            auto [n, parent] = stack.back();
            stack.pop_back();
            world[n] = parent * localOf(nodes[n]);
            for (const int c : nodes[n].children) {
                stack.emplace_back(c, world[n]);
            }
        }
    }
    return world;
}

namespace {

// Plan F6 Task 3, KHR_node_visibility (README at da88a3b): "a node is visible if and only if its own `visible` property
// is `true` and all its parents are visible". Top-down over every hierarchy, iteratively (deep chains). `own` = the
// pose's per-node values (empty: every node visible).
std::vector<uint8_t> effectiveVisibility(const std::vector<asset::Node>& nodes, const std::vector<uint8_t>& own) {
    std::vector<uint8_t> out(nodes.size(), 1);
    std::vector<int> stack;
    for (size_t r = 0; r < nodes.size(); ++r) {
        if (nodes[r].parent < 0) {
            stack.push_back(static_cast<int>(r));
        }
    }
    while (!stack.empty()) {
        const int n = stack.back();
        stack.pop_back();
        const bool parent = nodes[n].parent < 0 || out[static_cast<size_t>(nodes[n].parent)] != 0;
        out[n] = parent && (static_cast<size_t>(n) >= own.size() || own[n] != 0) ? 1 : 0;
        for (const int c : nodes[n].children) {
            stack.push_back(c);
        }
    }
    return out;
}

} // namespace

void updatePose(const asset::ModelData& model, const Pose& pose, SceneInstance& s) {
    s.world = worldMatrices(pose.nodes);
    const std::vector<uint8_t> visible = effectiveVisibility(pose.nodes, pose.visible);
    for (DrawNode& d : s.draws) {
        const int n = d.node;
        const asset::Node& node = pose.nodes[n];
        const asset::Mesh& mesh = model.meshes[d.mesh];
        d.nodeVisible = visible[static_cast<size_t>(n)] != 0;
        d.world = s.world[n];
        // Plan F6 Task 3, EXT_mesh_gpu_instancing: world = node world x the instance's local TRS.
        if (d.instance >= 0 && static_cast<size_t>(d.instance) < model.nodes[n].instances.size()) {
            Mat4 inst;
            for (size_t k = 0; k < 16; ++k) {
                inst.m[k] = model.nodes[n].instances[static_cast<size_t>(d.instance)][k];
            }
            d.world = s.world[n] * inst;
        }
        // Review Focus 3: a singular world matrix (scale 0) is not drawn and uploads no NaN / Inf.
        d.visible = std::abs(determinant3(d.world)) >= kSingularDeterminant;
        d.normalMatrix = d.visible ? transpose(inverse(d.world)) : Mat4{};
        d.negativeScale = d.visible && determinant3(d.world) < 0.0f;
        d.joints.clear();
        if (node.skin >= 0) {
            const asset::Skin& skin = model.skins[node.skin];
            const Mat4 invMesh = inverse(d.world);
            for (size_t j = 0; j < skin.joints.size(); ++j) {
                if (!d.visible) {
                    d.joints.push_back(Mat4{});
                    d.joints.push_back(Mat4{});
                    continue;
                }
                Mat4 ibm;
                for (size_t k = 0; k < 16; ++k) {
                    ibm.m[k] = skin.inverseBindMatrices[j][k];
                }
                const Mat4 jm = invMesh * s.world[skin.joints[j]] * ibm;
                d.joints.push_back(jm);
                d.joints.push_back(transpose(inverse(jm)));
            }
        }
        size_t targets = 0;
        for (const asset::Primitive& p : mesh.primitives) {
            targets = std::max(targets, p.targets.size());
        }
        const std::vector<float>& w = !node.weights.empty() ? node.weights : pose.meshWeights[d.mesh];
        d.morphWeights.assign(targets, 0.0f);
        for (size_t t = 0; t < targets && t < w.size(); ++t) {
            d.morphWeights[t] = w[t];
        }
    }
    for (LightNode& l : s.lights) {
        l.world = s.world[l.node];
        l.visible = visible[static_cast<size_t>(l.node)] != 0; // plan F6 Task 3
    }
}

Result<SceneInstance> instantiate(const asset::ModelData& model, int sceneIndex) {
    SceneInstance s;
    const int idx = sceneIndex >= 0 ? sceneIndex : (model.defaultScene >= 0 ? model.defaultScene : 0);
    if (!model.scenes.empty() && (idx < 0 || static_cast<size_t>(idx) >= model.scenes.size())) {
        return std::unexpected(Error{2, std::format("scene {} does not exist ({} scenes)", idx, model.scenes.size())});
    }
    if (model.scenes.empty() && sceneIndex > 0) {
        return std::unexpected(Error{2, std::format("scene {} does not exist (the model has no scenes)", sceneIndex)});
    }
    s.sceneIndex = idx;
    // Rest pose (the fit camera's extents: refgen calls resetView before the first frame animates), then the pose at
    // t = 0 that every frame draws (Sample-Viewer advances the played animations at elapsedSec() = 0): updatePose below.
    const std::vector<Mat4> rest = worldMatrices(model.nodes);
    // Animation.h (plan F4 Task 2): the default played set at t = 0.
    Pose pose = restPose(model);
    applyAnimations(model, defaultAnimationSet(model), 0.0, true, pose);
    if (model.scenes.empty()) {
        updatePose(model, pose, s);
        return s;
    }
    Vec3 lo{std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity(),
            std::numeric_limits<float>::infinity()};
    Vec3 hi{-lo[0], -lo[1], -lo[2]};
    // Depth-first over the scene's roots, in order.
    std::vector<int> stack(model.scenes[idx].nodes.rbegin(), model.scenes[idx].nodes.rend());
    while (!stack.empty()) {
        const int n = stack.back();
        stack.pop_back();
        const asset::Node& node = model.nodes[n];
        for (auto it = node.children.rbegin(); it != node.children.rend(); ++it) {
            stack.push_back(*it);
        }
        if (node.mesh < 0) {
            continue;
        }
        const asset::Mesh& mesh = model.meshes[node.mesh];
        // Plan F6 Task 3, EXT_mesh_gpu_instancing: one draw per instance (instance order); its rest world matrix for
        // the extents is the node's x the instance's TRS.
        const size_t instances = std::max<size_t>(1, node.instances.size());
        for (size_t inst = 0; inst < instances; ++inst) {
            DrawNode d;
            d.node = n;
            d.mesh = node.mesh;
            Mat4 restWorld = rest[n];
            if (!node.instances.empty()) {
                d.instance = static_cast<int>(inst);
                Mat4 im;
                for (size_t k = 0; k < 16; ++k) {
                    im.m[k] = node.instances[inst][k];
                }
                restWorld = rest[n] * im;
            }
            // Extents (gltf_utils.js getExtentsFromAccessor): accessor box -> world -> re-box -> centre +- radius.
            for (const asset::Primitive& p : mesh.primitives) {
                // The accessor's JSON min / max as Sample-Renderer reads them; the decoded bounds when the file has none.
                const asset::Bounds& pb = p.accessorBounds.valid ? p.accessorBounds : p.bounds;
                if (!pb.valid) {
                    continue;
                }
                Vec3 bmin{std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity(),
                          std::numeric_limits<float>::infinity()};
                Vec3 bmax{-bmin[0], -bmin[1], -bmin[2]};
                for (int corner = 0; corner < 8; ++corner) {
                    const Vec3 c{(corner & 4) ? pb.max[0] : pb.min[0], (corner & 2) ? pb.max[1] : pb.min[1],
                                 (corner & 1) ? pb.max[2] : pb.min[2]};
                    const Vec3 wc = transformPoint(restWorld, c);
                    for (int k = 0; k < 3; ++k) {
                        bmin[k] = std::min(bmin[k], wc[k]);
                        bmax[k] = std::max(bmax[k], wc[k]);
                    }
                }
                const Vec3 centre{(bmin[0] + bmax[0]) * 0.5f, (bmin[1] + bmax[1]) * 0.5f, (bmin[2] + bmax[2]) * 0.5f};
                const Vec3 half = sub(bmax, centre);
                const float radius = std::sqrt(dot(half, half));
                for (int k = 0; k < 3; ++k) {
                    lo[k] = std::min(lo[k], centre[k] - radius);
                    hi[k] = std::max(hi[k], centre[k] + radius);
                }
            }
            s.draws.push_back(std::move(d));
        }
    }
    // Lights (renderer.js getVisibleLights, iterative post-order: a deep hierarchy must not overflow the stack).
    {
        struct Item {
            int node;
            bool expanded;
        };
        std::vector<Item> work;
        for (auto it = model.scenes[idx].nodes.rbegin(); it != model.scenes[idx].nodes.rend(); ++it) {
            work.push_back({*it, false});
        }
        while (!work.empty()) {
            const Item item = work.back();
            work.pop_back();
            const asset::Node& node = model.nodes[item.node];
            if (!item.expanded) {
                work.push_back({item.node, true}); // its own light after every child's
                for (auto it = node.children.rbegin(); it != node.children.rend(); ++it) {
                    work.push_back({*it, false});
                }
                continue;
            }
            if (node.light >= 0 && static_cast<size_t>(node.light) < model.lights.size()) {
                s.lights.push_back({item.node, node.light, Mat4{}});
            }
        }
    }
    if (std::isfinite(lo[0]) && std::isfinite(lo[1]) && std::isfinite(lo[2]) && std::isfinite(hi[0]) &&
        std::isfinite(hi[1]) && std::isfinite(hi[2])) {
        s.extentMin = lo;
        s.extentMax = hi;
        s.extentsValid = true;
    }
    updatePose(model, pose, s);
    return s;
}

} // namespace eng::scene
