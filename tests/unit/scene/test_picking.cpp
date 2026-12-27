// CPU picking (plan F16 Task 5): hand-made scenes and, against a test of every triangle, Sample-Assets models.
#include "SceneTestEnv.h"

#include "core/JobSystem.h"
#include "scene/Animation.h"
#include "scene/Picking.h"

#include <cmath>
#include <future>
#include <limits>
#include <random>

using namespace eng;
using namespace eng::scene;
using namespace eng::scene::test;

namespace {

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

asset::Primitive primitive(std::vector<Vec3> position, std::vector<uint32_t> indices,
                           asset::Topology topology = asset::Topology::TriangleList) {
    asset::Primitive p;
    p.topology = topology;
    p.vertexCount = static_cast<uint32_t>(position.size());
    p.position = std::move(position);
    p.indices = std::move(indices);
    return p;
}

// The rectangle [x0, x1] x [y0, y1] in the plane z, facing +Z.
asset::Primitive quad(float x0, float y0, float x1, float y1, float z = 0.0f) {
    return primitive({{x0, y0, z}, {x1, y0, z}, {x1, y1, z}, {x0, y1, z}}, {0, 1, 2, 0, 2, 3});
}

// The cube [-1, 1]^3.
asset::Primitive box() {
    std::vector<Vec3> v;
    for (int i = 0; i < 8; ++i) {
        v.push_back({(i & 1) ? 1.0f : -1.0f, (i & 2) ? 1.0f : -1.0f, (i & 4) ? 1.0f : -1.0f});
    }
    return primitive(v, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5});
}

// A scene whose node i draws the mesh i.
struct World {
    asset::ModelData model;
    SceneInstance scene;
    std::unique_ptr<Picker> picker;
    uint64_t version = 0;

    World& add(asset::Primitive p, Vec3 translation = {0, 0, 0}) {
        asset::Mesh& mesh = model.meshes.emplace_back();
        mesh.primitives.push_back(std::move(p));
        asset::Node& node = model.nodes.emplace_back();
        node.mesh = static_cast<int>(model.meshes.size()) - 1;
        node.translation = translation;
        return *this;
    }
    void start() {
        if (model.scenes.empty()) {
            asset::Scene& s = model.scenes.emplace_back();
            for (size_t n = 0; n < model.nodes.size(); ++n) {
                if (model.nodes[n].parent < 0) {
                    s.nodes.push_back(static_cast<int>(n));
                }
            }
            model.defaultScene = 0;
        }
        auto r = instantiate(model, -1);
        REQUIRE(r.has_value());
        scene = std::move(*r);
        picker = std::make_unique<Picker>(model);
    }
    std::optional<Hit> pick(Vec3 origin, Vec3 direction, std::span<const uint8_t> skip = {}) {
        if (!picker) {
            start();
        }
        return picker->pick(scene, version, {origin, direction}, skip);
    }
    int node(Vec3 origin, Vec3 direction, std::span<const uint8_t> skip = {}) {
        const std::optional<Hit> h = pick(origin, direction, skip);
        return h ? static_cast<int>(h->node) : -1;
    }
};

constexpr Vec3 kDown{0, 0, -1};

} // namespace

TEST_SUITE_BEGIN("scene.picking");

TEST_CASE("picking.static: the nearest of two boxes") {
    World w;
    w.add(box(), {0, 0, -10}).add(box(), {0, 0, -4});
    const std::optional<Hit> h = w.pick({0.25f, 0.5f, 0}, {0, 0, -7}); // not normalised
    REQUIRE(h);
    CHECK(h->node == 1);
    CHECK(h->primitive == 0);
    CHECK(h->distance == doctest::Approx(3.0));
    CHECK(h->point[0] == doctest::Approx(0.25));
    CHECK(h->point[1] == doctest::Approx(0.5));
    CHECK(h->point[2] == doctest::Approx(-3.0));
    CHECK(w.node({0, 0, -20}, {0, 0, 1}) == 0);
    CHECK(w.node({0, 5, 0}, kDown) == -1);
    CHECK(w.node({0, 0, 0}, {0, 0, 1}) == -1); // behind the origin
    const std::vector<uint8_t> skip{0, 1};
    CHECK(w.node({0, 0, 0}, kDown, skip) == 0);
    CHECK(w.node({0, 0, 0}, kDown, std::vector<uint8_t>{1, 1}) == -1);
}

TEST_CASE("picking.static: through a hole") {
    World w;
    asset::Primitive frame = primitive({}, {});
    const float sides[4][4] = {{-3, -3, 3, -1}, {-3, 1, 3, 3}, {-3, -1, -1, 1}, {1, -1, 3, 1}};
    for (const auto& s : sides) {
        const asset::Primitive q = quad(s[0], s[1], s[2], s[3]);
        for (const uint32_t i : q.indices) {
            frame.indices.push_back(frame.vertexCount + i);
        }
        frame.position.insert(frame.position.end(), q.position.begin(), q.position.end());
        frame.vertexCount += q.vertexCount;
    }
    w.add(frame).add(quad(-3, -3, 3, 3), {0, 0, -5});
    CHECK(w.node({0, 0, 9}, kDown) == 1);
    CHECK(w.node({2, 0, 9}, kDown) == 0);
    CHECK(w.node({0, -2, 9}, kDown) == 0);
}

TEST_CASE("picking.static: a back face is hit") {
    World w;
    w.add(quad(-1, -1, 1, 1));
    CHECK(w.node({0.5f, 0.25f, 3}, kDown) == 0);
    CHECK(w.node({0.5f, 0.25f, -3}, {0, 0, 1}) == 0);
}

TEST_CASE("picking.static: rays through edges and vertices") {
    constexpr int n = 8;
    std::vector<Vec3> v;
    std::vector<uint32_t> idx;
    for (int y = 0; y <= n; ++y) {
        for (int x = 0; x <= n; ++x) {
            v.push_back({x * 0.1f, y * 0.3f, 0.05f * static_cast<float>((x * 7 + y * 3) % 5)});
        }
    }
    for (uint32_t y = 0; y < n; ++y) {
        for (uint32_t x = 0; x < n; ++x) {
            const uint32_t a = y * (n + 1) + x, b = a + 1, c = a + n + 1, d = c + 1;
            idx.insert(idx.end(), {a, b, d, a, d, c});
        }
    }
    for (const bool turned : {false, true}) {
        CAPTURE(turned);
        World w;
        w.add(primitive(v, idx));
        if (turned) {
            w.model.nodes[0].rotation = {0.36f, 0.48f, 0.0f, 0.8f};
            w.model.nodes[0].scale = {3.0f, 0.7f, 1.3f};
        }
        w.start();
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> offset(-0.3f, 0.3f);
        size_t missed = 0, rays = 0;
        const auto at = [&](const Vec3& p) { return transformPoint(w.scene.draws[0].world, p); };
        const auto shoot = [&](const Vec3& p) {
            const Vec3 origin = turned ? at({p[0] + offset(rng), p[1] + offset(rng), 5.0f}) : Vec3{p[0], p[1], 5.0f};
            ++rays;
            missed += !w.pick(origin, turned ? sub(at(p), origin) : kDown);
        };
        for (uint32_t y = 1; y < n; ++y) {
            for (uint32_t x = 1; x < n; ++x) {
                const Vec3 a = v[y * (n + 1) + x], b = v[y * (n + 1) + x + 1], d = v[(y + 1) * (n + 1) + x + 1];
                shoot(a);
                for (const float t : {0.1f, 0.5f, 0.77f}) {
                    for (const Vec3& e : {b, d}) {
                        shoot({a[0] + t * (e[0] - a[0]), a[1] + t * (e[1] - a[1]), a[2] + t * (e[2] - a[2])});
                    }
                }
            }
        }
        CHECK(rays == 343);
        CHECK(missed == 0);
    }
}

TEST_CASE("picking.static: a triangle strip") {
    World w;
    // Three triangles; the last index repeats a vertex, so the fourth one is degenerate.
    w.add(primitive({{0, 0, 0}, {0, 1, 0}, {1, 0, 0}, {1, 1, 0}, {2, 0, 0}}, {0, 1, 2, 3, 4, 4}, asset::Topology::TriangleStrip));
    CHECK(w.pick({0.2f, 0.2f, 1}, kDown)->triangle == 0);
    CHECK(w.pick({0.8f, 0.8f, 1}, kDown)->triangle == 1);
    CHECK(w.pick({1.5f, 0.2f, 1}, kDown)->triangle == 2);
    CHECK(w.node({1.8f, 0.8f, 1}, kDown) == -1);
}

TEST_CASE("picking.static: negative and non-uniform scale") {
    World w;
    w.add(quad(0, 0, 1, 1), {0, 0, -2}).add(quad(0, 0, 1, 1), {0, 0, -3});
    w.model.nodes[0].scale = {-4.0f, 0.5f, 3.0f};
    w.model.nodes[1].scale = {100.0f, 100.0f, 1e-3f};
    CHECK(w.node({-3.5f, 0.25f, 0}, kDown) == 0);
    CHECK(w.pick({-3.5f, 0.25f, 0}, kDown)->distance == doctest::Approx(2.0)); // world units
    CHECK(w.node({0.5f, 0.25f, 0}, kDown) == 1);
    CHECK(w.node({-3.5f, 0.75f, 0}, kDown) == -1);
}

TEST_CASE("picking.static: instances report their node") {
    World w;
    w.add(quad(-1, -1, 1, 1)).add(quad(-1, -1, 1, 1), {0, 0, -9});
    for (const float x : {0.0f, 10.0f, 20.0f}) {
        w.model.nodes[0].instances.push_back({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, 0, 0, 1});
    }
    w.start();
    REQUIRE(w.scene.draws.size() == 4);
    CHECK(w.node({20.5f, 0, 5}, kDown) == 0);
    CHECK(w.node({15, 0, 5}, kDown) == -1);
}

TEST_CASE("picking.static: visibility has no influence") {
    World w;
    w.add(quad(-1, -1, 1, 1)).add(quad(-1, -1, 1, 1), {0, 0, -9});
    w.model.nodes[0].visible = false;
    w.start();
    REQUIRE_FALSE(w.scene.draws[0].nodeVisible);
    CHECK(w.node({0, 0, 5}, kDown) == 0);
}

TEST_CASE("picking.static: points and lines are not hit") {
    for (const asset::Topology t : {asset::Topology::PointList, asset::Topology::LineList, asset::Topology::LineStrip}) {
        World w;
        asset::Primitive p = quad(-1, -1, 1, 1);
        p.topology = t;
        w.add(p).add(quad(-1, -1, 1, 1), {0, 0, -1});
        CHECK(w.node({0, 0, 5}, kDown) == 1);
    }
}

TEST_CASE("picking.static: equal distances") {
    World w;
    w.add(quad(-1, -1, 1, 1)).add(quad(-1, -1, 1, 1));
    w.model.nodes[1].mesh = 0;
    w.model.meshes[0].primitives.push_back(quad(-1, -1, 1, 1));
    w.model.scenes.push_back({"", {1, 0}});
    w.model.defaultScene = 0;
    const std::optional<Hit> h = w.pick({0.5f, 0.25f, 5}, kDown);
    REQUIRE(h);
    CHECK(h->node == 0);
    CHECK(h->primitive == 0);
    CHECK(h->triangle == 0);
}

TEST_CASE("picking.static: values without a hit") {
    World w;
    asset::Primitive p = quad(-1, -1, 1, 1);
    p.position[3][0] = kNan; // the second triangle
    w.add(p).add(quad(-1, -1, 1, 1), {0, 0, -1}).add(quad(-1, -1, 1, 1), {0, 0, 1}).add(primitive({}, {})).add(quad(5, 5, 6, 6));
    w.model.nodes[2].scale = {1, 1, 0}; // singular
    w.model.nodes[4].translation = {kNan, 0, 0};
    CHECK(w.node({0.5f, -0.5f, 5}, kDown) == 0);
    CHECK(w.node({-0.5f, 0.5f, 5}, kDown) == 1);
    const float inf = std::numeric_limits<float>::infinity();
    CHECK_FALSE(w.pick({0, 0, 5}, {0, 0, 0}));
    CHECK_FALSE(w.pick({0, 0, 5}, {0, kNan, -1}));
    CHECK_FALSE(w.pick({0, 0, 5}, {0, 0, -inf}));
    CHECK_FALSE(w.pick({kNan, 0, 5}, kDown));
    CHECK_FALSE(w.pick({0, 0, inf}, kDown));
    CHECK(w.node({0.5f, -0.5f, 5}, {0, 0, -std::numeric_limits<float>::max()}) == 0);
    CHECK(w.node({0.5f, -0.5f, 5}, {0, 0, -std::numeric_limits<float>::denorm_min()}) == 0);
}

TEST_CASE("picking.static: a new pose is used with a new version only") {
    World w;
    w.add(quad(-1, -1, 1, 1));
    w.model.meshes[0].primitives[0].targets.resize(1);
    w.model.meshes[0].primitives[0].targets[0].position.assign(4, {10, 0, 0});
    w.start();
    CHECK(w.node({0, 0, 5}, kDown) == 0);
    CHECK(w.node({5, 0, 5}, kDown) == -1);
    Pose pose = restPose(w.model);
    pose.nodes[0].weights = {0.5f};
    updatePose(w.model, pose, w.scene);
    ++w.version;
    CHECK(w.node({0, 0, 5}, kDown) == -1);
    CHECK(w.node({5, 0, 5}, kDown) == 0);
    pose.nodes[0].weights = {1.0f};
    pose.nodes[0].translation = {0, 3, 0};
    updatePose(w.model, pose, w.scene);
    ++w.version;
    CHECK(w.node({5, 0, 5}, kDown) == -1);
    CHECK(w.node({10, 3, 5}, kDown) == 0);
}

TEST_CASE("picking.static: skin weights that do not sum to 1") {
    // The position is scaled by the weight sum, as in the shader; the box of the draw must have it.
    for (const float sum : {0.25f, 3.0f}) {
        CAPTURE(sum);
        World w;
        w.add(quad(1, 1, 2, 2));
        asset::Primitive& p = w.model.meshes[0].primitives[0];
        p.joints[0].assign(4, {0, 0, 0, 0});
        p.weights[0].assign(4, {sum, 0, 0, 0});
        w.model.nodes.emplace_back();
        w.model.skins.resize(1);
        w.model.skins[0].joints = {1};
        w.model.skins[0].inverseBindMatrices = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
        w.model.nodes[0].skin = 0;
        CHECK(w.node({1.5f * sum, 1.5f * sum, 5}, kDown) == 0);
        CHECK(w.node({1.5f, 1.5f, 5}, kDown) == -1);
    }
}

TEST_CASE("picking.brute_force: the same hits as a test of every triangle") {
    // An independent test: Moeller and Trumbore, world space, double.
    struct D3 {
        double x, y, z;
    };
    struct Triangle {
        D3 a, e1, e2;
        uint32_t node, primitive, triangle;
    };
    const auto minus = [](const D3& a, const D3& b) { return D3{a.x - b.x, a.y - b.y, a.z - b.z}; };
    const auto cross = [](const D3& a, const D3& b) { return D3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
    const auto dot = [](const D3& a, const D3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    struct Best {
        double t = kInf;
        const Triangle* triangle = nullptr;
    };

    for (const std::string name : {"Fox", "BrainStem", "AnimatedMorphCube", "Sponza"}) {
        CAPTURE(name);
        const asset::ModelData model = load(sampleFile(name));
        SceneInstance scene = std::move(*instantiate(model, -1));
        const ChannelTargets targets = channelTargets(model);
        Pose pose = restPose(model);
        applyAnimations(model, targets, defaultAnimationSet(model), 0.4, true, pose);
        updatePose(model, pose, scene);

        std::vector<Triangle> triangles;
        D3 lo{kInf, kInf, kInf}, hi{-kInf, -kInf, -kInf};
        for (const DrawNode& d : scene.draws) {
            const auto& primitives = model.meshes[static_cast<size_t>(d.mesh)].primitives;
            for (uint32_t p = 0; p < primitives.size(); ++p) {
                REQUIRE(primitives[p].topology == asset::Topology::TriangleList);
                std::vector<Vec3> local;
                deformPositions(primitives[p], d.joints, d.morphWeights, local);
                std::vector<D3> world;
                for (const Vec3& v : local) {
                    double w[3];
                    for (int r = 0; r < 3; ++r) {
                        w[r] = double(d.world.at(r, 0)) * v[0] + double(d.world.at(r, 1)) * v[1] + double(d.world.at(r, 2)) * v[2] + d.world.at(r, 3);
                    }
                    world.push_back({w[0], w[1], w[2]});
                    lo = {std::min(lo.x, w[0]), std::min(lo.y, w[1]), std::min(lo.z, w[2])};
                    hi = {std::max(hi.x, w[0]), std::max(hi.y, w[1]), std::max(hi.z, w[2])};
                }
                const std::vector<uint32_t>& idx = primitives[p].indices;
                for (uint32_t t = 0; t < idx.size() / 3; ++t) {
                    const D3 a = world[idx[3 * t]];
                    triangles.push_back({a, minus(world[idx[3 * t + 1]], a), minus(world[idx[3 * t + 2]], a), static_cast<uint32_t>(d.node), p, t});
                }
            }
        }
        const D3 size = minus(hi, lo);
        const double scale = std::sqrt(dot(size, size));

        // Half of the rays start outside of the box of the scene, half inside.
        constexpr size_t kRays = 2000;
        std::mt19937 rng(1);
        const auto uniform = [&](double a, double b) { return a + (b - a) * (rng() / 4294967296.0); };
        std::vector<Ray> rays;
        for (size_t i = 0; i < kRays; ++i) {
            const double m = i % 2 ? 0.0 : 1.0;
            const auto point = [&](double margin) {
                return Vec3{static_cast<float>(uniform(lo.x - margin * size.x, hi.x + margin * size.x)),
                            static_cast<float>(uniform(lo.y - margin * size.y, hi.y + margin * size.y)),
                            static_cast<float>(uniform(lo.z - margin * size.z, hi.z + margin * size.z))};
            };
            const Vec3 origin = point(m), target = point(0.0);
            rays.push_back({origin, sub(target, origin)});
        }

        const auto nearestOf = [&rays](size_t i, const Triangle* all, size_t count) {
            const D3 o{rays[i].origin[0], rays[i].origin[1], rays[i].origin[2]};
            D3 d{rays[i].direction[0], rays[i].direction[1], rays[i].direction[2]};
            const double length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            d = {d.x / length, d.y / length, d.z / length};
            Best best;
            for (size_t n = 0; n < count; ++n) {
                const Triangle& t = all[n];
                const double px = d.y * t.e2.z - d.z * t.e2.y, py = d.z * t.e2.x - d.x * t.e2.z, pz = d.x * t.e2.y - d.y * t.e2.x;
                const double det = t.e1.x * px + t.e1.y * py + t.e1.z * pz;
                const double sx = o.x - t.a.x, sy = o.y - t.a.y, sz = o.z - t.a.z;
                const double u = (sx * px + sy * py + sz * pz) / det;
                if (!(u >= 0.0 && u <= 1.0)) {
                    continue;
                }
                const double qx = sy * t.e1.z - sz * t.e1.y, qy = sz * t.e1.x - sx * t.e1.z, qz = sx * t.e1.y - sy * t.e1.x;
                const double v = (d.x * qx + d.y * qy + d.z * qz) / det;
                const double at = (t.e2.x * qx + t.e2.y * qy + t.e2.z * qz) / det;
                if (v >= 0.0 && u + v <= 1.0 && at >= 0.0 && at < best.t) {
                    best = {at, &t};
                }
            }
            return best;
        };
        const auto nearest = [&](size_t first, size_t last) {
            std::vector<Best> out;
            for (size_t i = first; i < last; ++i) {
                out.push_back(nearestOf(i, triangles.data(), triangles.size()));
            }
            return out;
        };
        constexpr size_t kThreads = 4;
        const std::launch policy = jobs::kThreads ? std::launch::async : std::launch::deferred; // deferred: in get()
        std::vector<std::future<std::vector<Best>>> parts;
        for (size_t i = 0; i < kThreads; ++i) {
            parts.push_back(std::async(policy, nearest, i * kRays / kThreads, (i + 1) * kRays / kThreads));
        }
        std::vector<Best> expected;
        for (auto& p : parts) {
            const std::vector<Best> b = p.get();
            expected.insert(expected.end(), b.begin(), b.end());
        }

        Picker picker(model);
        size_t hits = 0, different = 0, otherTriangle = 0;
        for (size_t i = 0; i < kRays; ++i) {
            const std::optional<Hit> h = picker.pick(scene, 1, rays[i], {});
            const Best& e = expected[i];
            hits += h.has_value();
            if (h.has_value() != (e.triangle != nullptr) || (h && std::abs(h->distance - e.t) > 1e-9 * scale)) {
                ++different;
                MESSAGE(std::string(name) << " ray " << i << ": " << (h ? h->distance : kInf) << ", expected " << e.t);
            } else if (h && (h->node != e.triangle->node || h->primitive != e.triangle->primitive || h->triangle != e.triangle->triangle)) {
                // Faces that coincide: the ray must hit the triangle of the picker too, at the same distance.
                ++otherTriangle;
                const auto own = std::find_if(triangles.begin(), triangles.end(), [&](const Triangle& t) {
                    return t.node == h->node && t.primitive == h->primitive && t.triangle == h->triangle;
                });
                REQUIRE(own != triangles.end());
                CHECK(std::abs(nearestOf(i, &*own, 1).t - e.t) <= 1e-9 * scale);
            }
        }
        MESSAGE(std::string(name) << ": " << triangles.size() << " triangles, " << hits << " of " << kRays << " rays hit, " << otherTriangle
                     << " on a coinciding face");
        CHECK(hits > kRays / 20);
        CHECK(different == 0);
    }
}

TEST_SUITE_END();
