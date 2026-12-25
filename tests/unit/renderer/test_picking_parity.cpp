// The picker deforms positions itself, because engine/scene does not use the renderer (plan F16 Task 5): the result must be
// what the CPU deformer, and so the shaders, compute. No GPU; part of renderer_animation_tests, suite
// renderer.picking_parity.
#include "renderer/CpuDeform.h"

#include "asset/GltfLoader.h"
#include "scene/Animation.h"
#include "scene/Picking.h"
#include "scene/Scene.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

using namespace eng;

namespace {

// The largest distance between the two results, relative to the size of the deformed primitive.
double difference(const asset::Primitive& prim, std::span<const scene::Mat4> joints, std::span<const float> weights) {
    std::vector<renderer::PbrVertex> expected(prim.vertexCount);
    renderer::deformCpu(prim, joints, weights, expected);
    std::vector<scene::Vec3> actual;
    scene::deformPositions(prim, joints, weights, actual);
    REQUIRE(actual.size() == expected.size());
    double size = 0.0, worst = 0.0;
    for (size_t v = 0; v < actual.size(); ++v) {
        for (size_t k = 0; k < 3; ++k) {
            size = std::max(size, std::abs(double(expected[v].position[k]) - expected[0].position[k]));
            worst = std::max(worst, std::abs(double(actual[v][k]) - expected[v].position[k]));
        }
    }
    return worst / std::max(size, 1e-30);
}

} // namespace

TEST_SUITE_BEGIN("renderer.picking_parity");

TEST_CASE("picking.parity: animated models") {
    for (const char* name : {"Fox", "BrainStem", "AnimatedMorphCube", "MorphStressTest", "CesiumMan"}) {
        CAPTURE(name);
        const std::filesystem::path dir = std::filesystem::path(ENG_TEST_SAMPLE_MODELS) / name / "glTF";
        const auto model = asset::loadGltf(dir / (std::string(name) + ".gltf"), {}, nullptr);
        REQUIRE(model.has_value());
        auto instance = scene::instantiate(*model, -1);
        REQUIRE(instance.has_value());
        size_t deformed = 0;
        for (const double time : {0.0, 0.3, 1.1}) {
            scene::Pose pose = scene::restPose(*model);
            scene::applyAnimations(*model, scene::defaultAnimationSet(*model), time, true, pose);
            scene::updatePose(*model, pose, *instance);
            for (const scene::DrawNode& d : instance->draws) {
                for (const asset::Primitive& p : model->meshes[static_cast<size_t>(d.mesh)].primitives) {
                    CHECK(difference(p, d.joints, d.morphWeights) <= 1e-5);
                    deformed += !d.joints.empty() || !p.targets.empty();
                }
            }
        }
        CHECK(deformed >= 3);
    }
}

TEST_CASE("picking.parity: eight influences, sums other than 1 and vertices without weights") {
    asset::Primitive p;
    p.vertexCount = 4;
    p.position = {{0, 0, 0}, {1, 2, 0}, {3, 1, 5}, {1, 1, 1}};
    p.indices = {0, 1, 2, 2, 1, 3};
    p.joints[0].assign(4, {0, 1, 2, 3});
    p.joints[1].assign(4, {4, 5, 0, 1});
    p.weights[0] = {{0.5f, 0.25f, 0, 0}, {0.1f, 0.2f, 0.3f, 0.1f}, {0, 0, 0, 0}, {2, 0, 0, 1}};
    p.weights[1] = {{0.25f, 0, 0, 0}, {0.1f, 0.05f, 0.1f, 0.05f}, {0, 0, 0, 0}, {0, 0, 0.5f, 0}};
    p.targets.resize(2);
    p.targets[0].position = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 1}};
    p.targets[1].normal.assign(4, {0, 0, 1}); // no POSITION
    std::vector<scene::Mat4> joints(12);
    for (size_t j = 0; j < 6; ++j) {
        const float s = 1.0f + 0.25f * static_cast<float>(j);
        joints[2 * j] = scene::trs({s, -s, 0.5f * s}, {0.36f, 0.48f, 0.0f, 0.8f}, {s, 1.0f, 2.0f});
    }
    const std::vector<float> weights{0.75f, 1.0f};
    CHECK(difference(p, joints, weights) <= 1e-5);
    CHECK(difference(p, joints, {}) <= 1e-5);
    CHECK(difference(p, {}, weights) <= 1e-5);
}

TEST_SUITE_END();
