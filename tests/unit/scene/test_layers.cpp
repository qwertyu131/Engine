// Animation layers with bone-subtree masks (plan F4 Task 7 Part A, engine/scene/Animation.h resolveLayer / applyLayers).
// tests/assets/f04/layered_rig.gltf (scripts/make_f04_assets.py): a skinned chain root -> hips -> {leg_L, leg_R},
// hips -> spine -> {arm_L, arm_R}; animation 0 "walk" moves legs and arms about X, animation 1 "attack" turns the arms
// -90 deg about X and the legs 45 deg about Z. The expected values come from applyAnimations of one animation alone
// (the Task 2 sampler) and from this file's own double-precision slerp, never from applyLayers itself.
#include "SceneTestEnv.h"

#include "scene/Animation.h"

#include <array>
#include <cmath>
#include <cstring>
#include <string>

using namespace eng;
using namespace eng::scene::test;

namespace {

asset::ModelData rig() {
    return load(u8path(ENG_TEST_F04_ASSETS) / "layered_rig.gltf");
}

uint32_t nodeIndex(const asset::ModelData& m, std::string_view name) {
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        if (m.nodes[i].name == name) {
            return static_cast<uint32_t>(i);
        }
    }
    FAIL("no node " << std::string(name));
    return 0;
}

constexpr uint32_t kWalk = 0, kAttack = 1;

scene::Pose single(const asset::ModelData& m, uint32_t animation, double t) {
    scene::Pose p = scene::restPose(m);
    const uint32_t a[] = {animation};
    scene::applyAnimations(m, a, t, true, p);
    return p;
}

scene::Pose layered(const asset::ModelData& m, const std::vector<scene::ResolvedLayer>& layers) {
    scene::Pose p = scene::restPose(m);
    scene::applyLayers(m, layers, p);
    return p;
}

scene::ResolvedLayer layer(const asset::ModelData& m, uint32_t animation, double t, float weight,
                           std::vector<uint32_t> roots = {}, std::vector<uint32_t> exclude = {}) {
    return scene::resolveLayer(m, animation, t, true, weight, roots, exclude);
}

void checkNear(const asset::Vec4& a, const asset::Vec4& b, double eps) {
    for (int i = 0; i < 4; ++i) {
        CAPTURE(i);
        CHECK(std::abs(double(a[i]) - double(b[i])) <= eps);
    }
}

// Independent shortest-path normalized slerp (double precision).
asset::Vec4 slerpRef(const asset::Vec4& a, const asset::Vec4& b, double t) {
    std::array<double, 4> q0{a[0], a[1], a[2], a[3]}, q1{b[0], b[1], b[2], b[3]};
    double d = 0.0;
    for (int i = 0; i < 4; ++i) {
        d += q0[i] * q1[i];
    }
    if (d < 0.0) {
        d = -d;
        for (double& v : q1) {
            v = -v;
        }
    }
    double s0 = 1.0 - t, s1 = t;
    if (1.0 - d > 1e-9) {
        const double om = std::acos(std::min(1.0, d));
        s0 = std::sin((1.0 - t) * om) / std::sin(om);
        s1 = std::sin(t * om) / std::sin(om);
    }
    std::array<double, 4> r{};
    double len = 0.0;
    for (int i = 0; i < 4; ++i) {
        r[i] = s0 * q0[i] + s1 * q1[i];
        len += r[i] * r[i];
    }
    len = std::sqrt(len);
    return {float(r[0] / len), float(r[1] / len), float(r[2] / len), float(r[3] / len)};
}

bool sameNodes(const scene::Pose& a, const scene::Pose& b) {
    if (a.nodes.size() != b.nodes.size()) {
        return false;
    }
    for (size_t i = 0; i < a.nodes.size(); ++i) {
        const asset::Node& x = a.nodes[i];
        const asset::Node& y = b.nodes[i];
        if (std::memcmp(x.translation.data(), y.translation.data(), sizeof(x.translation)) != 0 ||
            std::memcmp(x.rotation.data(), y.rotation.data(), sizeof(x.rotation)) != 0 ||
            std::memcmp(x.scale.data(), y.scale.data(), sizeof(x.scale)) != 0 || x.weights != y.weights) {
            return false;
        }
    }
    return true;
}

} // namespace

TEST_SUITE("scene.layers") {

TEST_CASE("walk full body + attack masked to spine at t = 0.25: legs = walk alone, arms = attack alone (1e-6)") {
    const asset::ModelData m = rig();
    const uint32_t spine = nodeIndex(m, "spine");
    const scene::Pose walk = single(m, kWalk, 0.25), attack = single(m, kAttack, 0.25);
    const scene::Pose p = layered(m, {layer(m, kWalk, 0.25, 1.0f), layer(m, kAttack, 0.25, 1.0f, {spine})});
    for (const char* leg : {"leg_L", "leg_R"}) {
        CAPTURE(leg);
        checkNear(p.nodes[nodeIndex(m, leg)].rotation, walk.nodes[nodeIndex(m, leg)].rotation, 1e-6);
    }
    for (const char* arm : {"arm_L", "arm_R"}) {
        CAPTURE(arm);
        checkNear(p.nodes[nodeIndex(m, arm)].rotation, attack.nodes[nodeIndex(m, arm)].rotation, 1e-6);
    }
    // The two animations really differ there (the test would pass trivially otherwise).
    CHECK(std::abs(walk.nodes[nodeIndex(m, "arm_L")].rotation[0] - attack.nodes[nodeIndex(m, "arm_L")].rotation[0]) >
          0.1f);
    CHECK(std::abs(walk.nodes[nodeIndex(m, "leg_L")].rotation[2] - attack.nodes[nodeIndex(m, "leg_L")].rotation[2]) >
          0.1f);
}

TEST_CASE("attack weight 0.5: arms = slerp(walk, attack, 0.5) (1e-5); weight 0 = walk alone, bit for bit") {
    const asset::ModelData m = rig();
    const uint32_t spine = nodeIndex(m, "spine");
    const scene::Pose walk = single(m, kWalk, 0.25), attack = single(m, kAttack, 0.25);
    const scene::Pose half = layered(m, {layer(m, kWalk, 0.25, 1.0f), layer(m, kAttack, 0.25, 0.5f, {spine})});
    for (const char* arm : {"arm_L", "arm_R"}) {
        CAPTURE(arm);
        const uint32_t n = nodeIndex(m, arm);
        checkNear(half.nodes[n].rotation, slerpRef(walk.nodes[n].rotation, attack.nodes[n].rotation, 0.5), 1e-5);
    }
    checkNear(half.nodes[nodeIndex(m, "leg_L")].rotation, walk.nodes[nodeIndex(m, "leg_L")].rotation, 1e-6);
    const scene::Pose zero = layered(m, {layer(m, kWalk, 0.25, 1.0f), layer(m, kAttack, 0.25, 0.0f, {spine})});
    CHECK(sameNodes(zero, walk));
    // A full-body weight-1 layer alone is the animation alone, bit for bit.
    CHECK(sameNodes(layered(m, {layer(m, kWalk, 0.25, 1.0f)}), walk));
}

TEST_CASE("maskExclude {arm_R}: arm_R keeps walk's value, arm_L takes attack's") {
    const asset::ModelData m = rig();
    const uint32_t spine = nodeIndex(m, "spine"), armR = nodeIndex(m, "arm_R"), armL = nodeIndex(m, "arm_L");
    const scene::Pose walk = single(m, kWalk, 0.25), attack = single(m, kAttack, 0.25);
    const scene::Pose p = layered(m, {layer(m, kWalk, 0.25, 1.0f), layer(m, kAttack, 0.25, 1.0f, {spine}, {armR})});
    checkNear(p.nodes[armR].rotation, walk.nodes[armR].rotation, 1e-6);
    checkNear(p.nodes[armL].rotation, attack.nodes[armL].rotation, 1e-6);
    const scene::ResolvedLayer r = layer(m, kAttack, 0.25, 1.0f, {spine}, {armR});
    REQUIRE(r.mask.size() == m.nodes.size());
    CHECK(r.mask[spine] == 1);
    CHECK(r.mask[armL] == 1);
    CHECK(r.mask[armR] == 0);
    CHECK(r.mask[nodeIndex(m, "hips")] == 0);
    CHECK_FALSE(r.fullBody);
}

TEST_CASE("a masked node the layer's animation does not touch keeps the lower layer's value") {
    asset::ModelData m = rig();
    const uint32_t spine = nodeIndex(m, "spine");
    // attack also turns the spine (its arm_L sampler retargeted): the lower layer then sets spine to a non-rest value.
    asset::Animation& attack = m.animations[kAttack];
    asset::AnimationChannel c = attack.channels.front();
    c.node = static_cast<int>(spine);
    c.path = asset::AnimationChannel::Path::Rotation;
    attack.channels.push_back(c);
    const scene::Pose attackAlone = single(m, kAttack, 0.25);
    REQUIRE(std::abs(attackAlone.nodes[spine].rotation[0]) > 0.1f);
    // Upper layer: walk masked to spine. walk does not animate spine itself: spine keeps attack's value, the arms
    // (inside the mask, animated by walk) take walk's.
    const scene::Pose walk = single(m, kWalk, 0.25);
    const scene::Pose p = layered(m, {layer(m, kAttack, 0.25, 1.0f), layer(m, kWalk, 0.25, 1.0f, {spine})});
    checkNear(p.nodes[spine].rotation, attackAlone.nodes[spine].rotation, 1e-6);
    checkNear(p.nodes[nodeIndex(m, "arm_L")].rotation, walk.nodes[nodeIndex(m, "arm_L")].rotation, 1e-6);
    checkNear(p.nodes[nodeIndex(m, "leg_L")].rotation, attackAlone.nodes[nodeIndex(m, "leg_L")].rotation, 1e-6);
}

TEST_CASE("a material pointer channel is ignored by a masked layer and applied by an unmasked one") {
    const asset::ModelData m = load(u8path(ENG_TEST_F04_ASSETS) / "pointer_material.gltf");
    REQUIRE(m.animations.size() == 1);
    const uint32_t quad[] = {0};
    const scene::ResolvedLayer masked = scene::resolveLayer(m, 0, 1.0, true, 1.0f, quad, {});
    const scene::ResolvedLayer full = scene::resolveLayer(m, 0, 1.0, true, 1.0f, {}, {});
    const scene::Pose rest = scene::restPose(m);
    const scene::Pose a = layered(m, {masked});
    const scene::Pose b = layered(m, {full});
    checkNear(a.materials[0].baseColorFactor, rest.materials[0].baseColorFactor, 0.0); // white, untouched
    checkNear(b.materials[0].baseColorFactor, asset::Vec4{0.0f, 1.0f, 0.0f, 1.0f}, 1e-6); // green at t = 1
    // Weight 0.5 on the full-body layer: half way from white to green.
    const scene::Pose h = layered(m, {scene::resolveLayer(m, 0, 1.0, true, 0.5f, {}, {})});
    checkNear(h.materials[0].baseColorFactor, asset::Vec4{0.5f, 1.0f, 0.5f, 1.0f}, 1e-6);
}

TEST_CASE("a light pointer channel is masked by the node that references the light") {
    const asset::ModelData m = load(u8path(ENG_TEST_F04_ASSETS) / "pointer_light.gltf");
    uint32_t lightNode = 0;
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        if (m.nodes[i].light == 0) {
            lightNode = static_cast<uint32_t>(i);
        }
    }
    REQUIRE(m.nodes[lightNode].light == 0);
    const uint32_t onLight[] = {lightNode}, onQuad[] = {0};
    REQUIRE(lightNode != 0);
    const scene::Pose rest = scene::restPose(m);
    const scene::Pose in = layered(m, {scene::resolveLayer(m, 0, 1.0, true, 1.0f, onLight, {})});
    const scene::Pose out = layered(m, {scene::resolveLayer(m, 0, 1.0, true, 1.0f, onQuad, {})});
    CHECK(in.lights[0].intensity == doctest::Approx(10.0f));
    CHECK(out.lights[0].intensity == rest.lights[0].intensity);
}

TEST_CASE("layer time: loop wraps the layer's own clip time, no loop clamps it") {
    const asset::ModelData m = rig();
    const uint32_t legL = nodeIndex(m, "leg_L");
    // attack lasts 0.5 s: t = 0.75 loops to 0.25 (legs at 45 deg about Z); clamped it is the last key (rest).
    const scene::Pose looped = layered(m, {scene::resolveLayer(m, kAttack, 0.75, true, 1.0f, {}, {})});
    const scene::Pose clamped = layered(m, {scene::resolveLayer(m, kAttack, 0.75, false, 1.0f, {}, {})});
    checkNear(looped.nodes[legL].rotation, single(m, kAttack, 0.25).nodes[legL].rotation, 1e-6);
    checkNear(clamped.nodes[legL].rotation, asset::Vec4{0.0f, 0.0f, 0.0f, 1.0f}, 1e-6);
}

} // TEST_SUITE
