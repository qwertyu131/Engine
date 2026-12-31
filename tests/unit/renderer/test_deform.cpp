// Deformation paths, the CPU deformer and animated bounds (plan F4 Task 4); CPU only (part of renderer_animation_tests,
// suite renderer.deform). Expected values are hand values from the shader formulas (skin.hlsli, morph.hlsli), the
// planDeform rules of the plan, and, for the bounds, the CPU deformer's own vertices.
#include "renderer/CpuDeform.h"
#include "renderer/Deform.h"
#include "renderer/Shadows.h"

#include "asset/GltfLoader.h"
#include "scene/Animation.h"
#include "scene/Scene.h"

#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <vector>

#include "FacadeTestUtil.h"

using namespace eng;
using namespace eng::renderer;

namespace {

asset::Primitive onePoint(scene::Vec3 p) {
    asset::Primitive prim;
    prim.vertexCount = 1;
    prim.position = {p};
    prim.normal = {{0.0f, 0.0f, 1.0f}};
    prim.indices = {0, 0, 0};
    return prim;
}

scene::Mat4 translation(float x, float y, float z) {
    scene::Mat4 m;
    m.at(0, 3) = x;
    m.at(1, 3) = y;
    m.at(2, 3) = z;
    return m;
}

asset::Primitive skinnedQuad(bool eight) {
    asset::Primitive p;
    p.vertexCount = 4;
    p.position = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0}};
    p.indices = {0, 1, 2, 2, 1, 3};
    p.joints[0].assign(4, {0, 1, 2, 3});
    p.weights[0].assign(4, {1, 0, 0, 0});
    if (eight) {
        p.joints[1].assign(4, {4, 5, 6, 7});
        p.weights[1].assign(4, {0, 0, 0, 0});
    }
    return p;
}

void addTargets(asset::Primitive& p, size_t n, bool normals) {
    for (size_t t = 0; t < n; ++t) {
        asset::MorphTarget mt;
        mt.position.assign(p.vertexCount, {0.1f, 0.0f, 0.0f});
        if (normals) {
            mt.normal.assign(p.vertexCount, {0.0f, 0.1f, 0.0f});
        }
        p.targets.push_back(mt);
    }
}

} // namespace

TEST_SUITE("renderer.deform") {

TEST_CASE("deformCpu: 8 influences, a JOINTS_1 weight 0.5 on a joint translated by (2, 0, 0) moves the vertex by "
          "(1, 0, 0)") {
    asset::Primitive p = onePoint({0.25f, 0.5f, 0.0f});
    p.joints[0] = {{0, 1, 2, 3}};
    p.weights[0] = {{0.125f, 0.125f, 0.125f, 0.125f}};
    p.joints[1] = {{4, 5, 6, 7}};
    p.weights[1] = {{0.5f, 0.0f, 0.0f, 0.0f}};
    std::vector<scene::Mat4> joints(16); // 8 joints x (matrix, normal matrix), identity
    joints[2 * 4] = translation(2.0f, 0.0f, 0.0f);
    std::vector<PbrVertex> out(1);
    deformCpu(p, joints, {}, out);
    CHECK(out[0].position[0] == doctest::Approx(1.25f));
    CHECK(out[0].position[1] == doctest::Approx(0.5f));
    CHECK(out[0].position[2] == doctest::Approx(0.0f));
    // Weights summing to 0: the identity (skin.hlsli), whatever the joints.
    p.weights[0] = {{0, 0, 0, 0}};
    p.weights[1] = {{0, 0, 0, 0}};
    deformCpu(p, joints, {}, out);
    CHECK(out[0].position[0] == doctest::Approx(0.25f));
}

TEST_CASE("deformCpu: morph position / TEXCOORD / COLOR deltas at w = 0.5 apply half, then the skin") {
    asset::Primitive p = onePoint({0.0f, 0.0f, 0.0f});
    p.texCoord[0] = {{0.25f, 0.5f}};
    p.texCoord[1] = {{0.0f, 0.0f}};
    p.color0 = {{1.0f, 1.0f, 1.0f, 1.0f}};
    asset::MorphTarget t;
    t.position = {{2.0f, 0.0f, 0.0f}};
    t.texCoord[0] = {{0.5f, 0.0f}};
    t.texCoord[1] = {{0.0f, 1.0f}};
    t.color0 = {{-1.0f, 0.0f, -1.0f, 0.0f}};
    p.targets = {t};
    const float w[] = {0.5f};
    std::vector<PbrVertex> out(1);
    deformCpu(p, {}, w, out);
    CHECK(out[0].position[0] == doctest::Approx(1.0f));
    CHECK(out[0].uv0[0] == doctest::Approx(0.5f));
    CHECK(out[0].uv0[1] == doctest::Approx(0.5f));
    CHECK(out[0].uv1[1] == doctest::Approx(0.5f));
    CHECK(out[0].color[0] == doctest::Approx(0.5f));
    CHECK(out[0].color[1] == doctest::Approx(1.0f));
    CHECK(out[0].color[2] == doctest::Approx(0.5f));
    CHECK(out[0].color[3] == doctest::Approx(1.0f));
    // Morph first, then skin: the morphed position (1, 0, 0) translated by the joint (0, 3, 0).
    p.joints[0] = {{0, 0, 0, 0}};
    p.weights[0] = {{1.0f, 0.0f, 0.0f, 0.0f}};
    const std::vector<scene::Mat4> joints{translation(0.0f, 3.0f, 0.0f), scene::Mat4{}};
    deformCpu(p, joints, w, out);
    CHECK(out[0].position[0] == doctest::Approx(1.0f));
    CHECK(out[0].position[1] == doctest::Approx(3.0f));
}

TEST_CASE("deformCpu: COLOR_0 is clamped to [0, 1] after all targets, not between them") {
    asset::Primitive p = onePoint({0.0f, 0.0f, 0.0f});
    p.color0 = {{0.5f, 0.5f, 0.5f, 1.0f}};
    asset::MorphTarget up, down;
    up.color0 = {{1.0f, 1.0f, -1.0f, 0.5f}};
    down.color0 = {{0.0f, -1.0f, 0.0f, 0.0f}};
    p.targets = {up, down};
    const float w[] = {1.0f, 1.0f};
    std::vector<PbrVertex> out(1);
    deformCpu(p, {}, w, out);
    CHECK(out[0].color[0] == 1.0f);                   // 1.5
    CHECK(out[0].color[1] == doctest::Approx(0.5f)); // 0.5 + 1 - 1: 1.5 on the way
    CHECK(out[0].color[2] == 0.0f);                   // -0.5
    CHECK(out[0].color[3] == 1.0f);                   // 1.5
}

TEST_CASE("planDeform: one row per rule") {
    struct Row {
        const char* name;
        asset::Primitive prim;
        uint32_t joints;
        int tier;
        uint32_t maxJoints, maxTargets;
        DeformPath skin, morph;
    };
    asset::Primitive skin4 = skinnedQuad(false), skin8 = skinnedQuad(true);
    asset::Primitive morph8 = skinnedQuad(false), morph9 = skinnedQuad(false), morphNormals = skinnedQuad(false);
    morph8.joints[0].clear();
    morph8.weights[0].clear();
    morph9 = morph8;
    morphNormals = morph8;
    addTargets(morph8, 8, false);
    addTargets(morph9, 9, false);
    addTargets(morphNormals, 1, true);
    asset::Primitive skin8Morph = skin8, skin4Morph9 = skin4, skin4Morph1 = skin4;
    addTargets(skin8Morph, 1, false);
    addTargets(skin4Morph9, 9, false);
    addTargets(skin4Morph1, 1, false);
    const Row rows[] = {
        {"T2: GPU", skin8Morph, 100, 2, 64, 8, DeformPath::Gpu, DeformPath::Gpu},
        {"T1: GPU", skin4Morph9, 100, 1, 64, 8, DeformPath::Gpu, DeformPath::Gpu},
        {"T0 skin 64 joints, 4 influences: uniform", skin4, 64, 0, 64, 8, DeformPath::T0Uniform, DeformPath::Gpu},
        {"T0 skin 65 joints: CPU", skin4, 65, 0, 64, 8, DeformPath::Cpu, DeformPath::Gpu},
        {"T0 skin 18 joints, r.Skin.T0MaxJoints 16: CPU", skin4, 18, 0, 16, 8, DeformPath::Cpu, DeformPath::Gpu},
        {"T0 skin 8 influences, no morph: uniform", skin8, 8, 0, 64, 8, DeformPath::T0Uniform, DeformPath::Gpu},
        {"T0 skin 8 influences + morph: both CPU", skin8Morph, 8, 0, 64, 8, DeformPath::Cpu, DeformPath::Cpu},
        {"T0 skin 4 influences + 1 position target: uniform + vertex attributes", skin4Morph1, 8, 0, 64, 8,
         DeformPath::T0Uniform, DeformPath::T0VertexAttrib},
        {"T0 morph 8 position targets: vertex attributes", morph8, 0, 0, 64, 8, DeformPath::Gpu,
         DeformPath::T0VertexAttrib},
        {"T0 morph 9 targets: CPU", morph9, 0, 0, 64, 8, DeformPath::Gpu, DeformPath::Cpu},
        {"T0 morph 8 targets, r.Morph.T0MaxTargets 1: CPU", morph8, 0, 0, 64, 1, DeformPath::Gpu, DeformPath::Cpu},
        {"T0 morph with NORMAL deltas: CPU", morphNormals, 0, 0, 64, 8, DeformPath::Gpu, DeformPath::Cpu},
        {"T0 skin uniform-eligible + morph CPU: both CPU", skin4Morph9, 8, 0, 64, 8, DeformPath::Cpu, DeformPath::Cpu},
        {"T0 skinned primitive on a node without a skin: no skin path", skin4, 0, 0, 64, 8, DeformPath::Gpu,
         DeformPath::Gpu},
    };
    for (const Row& r : rows) {
        CAPTURE(std::string(r.name));
        const DeformPlan plan = planDeform(r.prim, r.joints, r.tier, r.maxJoints, r.maxTargets);
        CHECK(toString(plan.skin) == std::string(toString(r.skin)));
        CHECK(toString(plan.morph) == std::string(toString(r.morph)));
        CHECK(plan.reason.empty() == (r.skin != DeformPath::Cpu && r.morph != DeformPath::Cpu));
    }
    CHECK(planDeform(skin4, 65, 0, 64, 8).reason.find("65 joints > r.Skin.T0MaxJoints 64") != std::string::npos);
    CHECK(planDeform(morph9, 0, 0, 64, 8).reason.find("9 targets > r.Morph.T0MaxTargets 8") != std::string::npos);
}

TEST_CASE("animated bounds: RiggedFigure, CesiumMan, MorphStressTest at 10 times: every CPU-deformed vertex is inside") {
    for (const char* name : {"RiggedFigure", "CesiumMan", "MorphStressTest"}) {
        CAPTURE(std::string(name));
        auto model = asset::loadGltf(facade_test::sample(name), asset::LoadOptions{}, nullptr);
        REQUIRE_MESSAGE(model.has_value(), (model ? std::string() : model.error().message));
        auto inst = scene::instantiate(*model, -1);
        REQUIRE(inst.has_value());
        const std::vector<uint32_t> set = scene::defaultAnimationSet(*model);
        REQUIRE_FALSE(set.empty());
        double duration = 0.0;
        for (const uint32_t a : set) {
            duration = std::max(duration, scene::animationDuration(model->animations[a]));
        }
        size_t checked = 0;
        for (int k = 0; k < 10; ++k) {
            const double t = duration * (k + 0.5) / 10.0;
            scene::Pose pose = scene::restPose(*model);
            scene::applyAnimations(*model, set, t, true, pose);
            scene::updatePose(*model, pose, *inst);
            for (const scene::DrawNode& d : inst->draws) {
                for (const asset::Primitive& p : model->meshes[d.mesh].primitives) {
                    if (p.vertexCount == 0) {
                        continue;
                    }
                    const PrimitiveBounds pb = makePrimitiveBounds(p, !d.joints.empty());
                    const Box box = animatedBounds(pb, d.joints, d.morphWeights);
                    REQUIRE(box.valid);
                    std::vector<PbrVertex> v(p.vertexCount);
                    deformCpu(p, d.joints, d.morphWeights, v);
                    const float eps = 1e-4f * (1.0f + std::max({std::abs(box.min[0]), std::abs(box.max[0]),
                                                                std::abs(box.min[1]), std::abs(box.max[1]),
                                                                std::abs(box.min[2]), std::abs(box.max[2])}));
                    size_t outside = 0;
                    for (const PbrVertex& q : v) {
                        for (int c = 0; c < 3; ++c) {
                            outside += (q.position[c] < box.min[c] - eps || q.position[c] > box.max[c] + eps) ? 1 : 0;
                        }
                    }
                    CAPTURE(t);
                    CHECK(outside == 0);
                    checked += v.size();
                }
            }
        }
        MESSAGE(std::string(name) << ": " << checked << " deformed vertices checked");
        CHECK(checked > 0);
    }
}

TEST_CASE("shadow-tile culling helper: a caster whose animated bounds leave the tile is not drawn in it") {
    // One directional light straight down -Z, a scene box around the origin: one tile covering it.
    std::vector<SceneLight> lights(1);
    lights[0].type = asset::Light::Type::Directional;
    lights[0].direction = {0.0f, 0.0f, -1.0f};
    LightingSettings ls;
    ls.punctual = true;
    ls.shadows = true;
    ls.maxLights = 8;
    ls.cascadeCount = 1;
    ls.shadowResolution = 256;
    ls.shadowDistance = 100.0f;
    ShadowCamera cam;
    cam.position = {0.0f, 0.0f, 5.0f};
    cam.forward = {0.0f, 0.0f, -1.0f};
    cam.zfar = 20.0f;
    ShadowSceneBounds bounds;
    bounds.min = {-1.0f, -1.0f, -1.0f};
    bounds.max = {1.0f, 1.0f, 1.0f};
    bounds.valid = true;
    const ShadowPlan plan = planShadows(lights, ls, cam, bounds, 4096);
    REQUIRE(plan.tiles.size() == 1);
    std::vector<CasterSphere> casters{{{0.0f, 0.0f, 0.0f}, 0.5f, true}, {{0.5f, 0.0f, 0.0f}, 0.25f, true},
                                      {{0.0f, 0.0f, 0.0f}, 0.0f, false}};
    CHECK(casterIndicesInTile(plan.tiles[0], casters).size() == 3);
    casters[1].centre = {50.0f, 0.0f, 0.0f}; // the skinned caster's animated bounds moved far out of the tile
    const std::vector<uint32_t> in = casterIndicesInTile(plan.tiles[0], casters);
    CHECK(in == std::vector<uint32_t>{0, 2}); // its draw is culled; an invalid (unbounded) caster is always drawn
}

TEST_CASE("planDeform without vertex storage buffers (plan F10 Task 13): the CPU path at T1, T0 unchanged") {
    asset::Primitive p = onePoint({0.0f, 0.0f, 0.0f});
    p.joints[0] = {{0, 1, 2, 3}};
    p.weights[0] = {{1.0f, 0.0f, 0.0f, 0.0f}};
    const DeformPlan skin = planDeform(p, 4, 1, 64, 8, false);
    CHECK((skin.skin == DeformPath::Cpu));
    CHECK((skin.morph == DeformPath::Gpu));
    CHECK(skin.reason == "no vertex storage buffers");
    p.targets.resize(1);
    p.targets[0].position = {{1.0f, 0.0f, 0.0f}};
    CHECK((planDeform(p, 0, 1, 64, 8, false).morph == DeformPath::Cpu));
    CHECK((planDeform(p, 4, 1, 64, 8, true).skin == DeformPath::Gpu));
    CHECK((planDeform(p, 4, 0, 64, 8, false).skin == DeformPath::T0Uniform));
    CHECK(planDeform(asset::Primitive{}, 0, 1, 64, 8, false).reason.empty());
}

} // TEST_SUITE
