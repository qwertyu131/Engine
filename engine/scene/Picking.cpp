// See Picking.h. Mesh-space work is done in double: a hit distance is compared across draws with different scales.
#include "Picking.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <utility>

namespace eng::scene {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
using Vec3d = std::array<double, 3>;

bool finite(const Vec3& v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

struct Box {
    Vec3 lo{std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()};
    Vec3 hi{-lo[0], -lo[1], -lo[2]};
    bool valid() const { return lo[0] <= hi[0]; }
    void grow(const Vec3& p) {
        if (!finite(p)) {
            return; // a triangle with such a vertex is never hit
        }
        for (size_t k = 0; k < 3; ++k) {
            lo[k] = p[k] < lo[k] ? p[k] : lo[k];
            hi[k] = p[k] > hi[k] ? p[k] : hi[k];
        }
    }
    void grow(const Box& b) {
        for (size_t k = 0; k < 3; ++k) {
            lo[k] = b.lo[k] < lo[k] ? b.lo[k] : lo[k];
            hi[k] = b.hi[k] > hi[k] ? b.hi[k] : hi[k];
        }
    }
    float area() const { // half of it; 0 for an empty box
        const float x = hi[0] - lo[0], y = hi[1] - lo[1], z = hi[2] - lo[2];
        return valid() ? x * y + y * z + z * x : 0.0f;
    }
};

// A ray in some space. `t` is the world distance in every space.
struct LocalRay {
    Vec3d origin{}, direction{}, inverse{};
    // Watertight test (Woop, Benthin, Wald 2013): z = the axis of the largest direction component, sheared to (0, 0, 1).
    size_t kx = 0, ky = 1, kz = 2;
    double sx = 0, sy = 0, sz = 0;

    LocalRay(const Vec3d& o, const Vec3d& d) : origin(o), direction(d) {
        for (size_t k = 0; k < 3; ++k) {
            inverse[k] = 1.0 / d[k];
            kz = std::fabs(d[k]) > std::fabs(d[kz]) ? k : kz;
        }
        kx = (kz + 1) % 3;
        ky = (kz + 2) % 3;
        sx = d[kx] / d[kz];
        sy = d[ky] / d[kz];
        sz = 1.0 / d[kz];
    }

    // Where the ray enters the box, or infinity when it misses it or enters after `limit`. `pad` widens the box, so that
    // rounding does not lose a triangle that lies in one of its sides.
    double enter(const Box& b, double pad, double limit) const {
        double t0 = 0.0, t1 = limit;
        for (size_t k = 0; k < 3; ++k) {
            const double lo = static_cast<double>(b.lo[k]) - pad - origin[k], hi = static_cast<double>(b.hi[k]) + pad - origin[k];
            if (direction[k] == 0.0) {
                if (lo > 0.0 || hi < 0.0) {
                    return kInf;
                }
                continue;
            }
            const double a = lo * inverse[k], c = hi * inverse[k];
            t0 = std::max(t0, std::min(a, c));
            t1 = std::min(t1, std::max(a, c));
        }
        return t0 <= t1 ? t0 : kInf;
    }

    // The distance of a triangle, or infinity. Two triangles evaluate a shared edge with exactly opposite results and a
    // zero counts as inside, so a ray through the edge hits at least one of them.
    double triangle(const Vec3& a, const Vec3& b, const Vec3& c) const {
        const auto shear = [&](const Vec3& p) {
            const double z = static_cast<double>(p[kz]) - origin[kz];
            return Vec3d{static_cast<double>(p[kx]) - origin[kx] - sx * z, static_cast<double>(p[ky]) - origin[ky] - sy * z, sz * z};
        };
        const Vec3d A = shear(a), B = shear(b), C = shear(c);
        // The products are rounded before the difference, so that swapped ends give the exact negative: a fused
        // multiply-add in one expression would not.
        const auto edge = [](const Vec3d& p, const Vec3d& q) {
            const double pq = p[0] * q[1];
            const double qp = p[1] * q[0];
            return pq - qp;
        };
        const double u = edge(C, B), v = edge(A, C), w = edge(B, A);
        if ((u < 0.0 || v < 0.0 || w < 0.0) && (u > 0.0 || v > 0.0 || w > 0.0)) {
            return kInf;
        }
        const double t = (u * A[2] + v * B[2] + w * C[2]) / (u + v + w); // NaN: seen from the edge, or not finite
        return t >= 0.0 && t < kInf ? t : kInf;
    }
};

struct Triangles {
    explicit Triangles(const asset::Primitive& p) : prim(&p), strip(p.topology == asset::Topology::TriangleStrip) {}
    const asset::Primitive* prim;
    bool strip;
    static bool pickable(const asset::Primitive& p) {
        return p.topology == asset::Topology::TriangleList || p.topology == asset::Topology::TriangleStrip;
    }
    size_t count() const { return strip ? (prim->indices.size() < 3 ? 0 : prim->indices.size() - 2) : prim->indices.size() / 3; }
    std::array<uint32_t, 3> operator[](size_t t) const {
        const size_t i = strip ? t : 3 * t;
        return {prim->indices[i], prim->indices[i + 1], prim->indices[i + 2]};
    }
};

struct Bvh {
    struct Node {
        Box box;
        uint32_t first = 0; // leaf: position in `order`; else the left child (the right one follows it)
        uint32_t count = 0; // triangles; 0 = inner node
    };
    std::vector<Node> nodes; // children after their parent
    std::vector<uint32_t> order;
};

Bvh build(const Triangles& triangles, const std::vector<Vec3>& position) {
    constexpr uint32_t kLeaf = 4;
    constexpr size_t kBins = 16;
    struct Item {
        Box box;
        Vec3 centre{};
        uint32_t triangle = 0;
    };
    std::vector<Item> items;
    items.reserve(triangles.count());
    for (size_t t = 0; t < triangles.count(); ++t) {
        const std::array<uint32_t, 3> v = triangles[t];
        if (!finite(position[v[0]]) || !finite(position[v[1]]) || !finite(position[v[2]])) {
            continue;
        }
        Item& i = items.emplace_back();
        for (const uint32_t n : v) {
            i.box.grow(position[n]);
        }
        for (size_t k = 0; k < 3; ++k) {
            i.centre[k] = 0.5f * i.box.lo[k] + 0.5f * i.box.hi[k];
        }
        i.triangle = static_cast<uint32_t>(t);
    }
    Bvh bvh;
    if (items.empty()) {
        return bvh;
    }
    bvh.nodes.push_back({{}, 0, static_cast<uint32_t>(items.size())});
    std::vector<uint32_t> open{0};
    while (!open.empty()) {
        const uint32_t at = open.back();
        open.pop_back();
        const uint32_t first = bvh.nodes[at].first, count = bvh.nodes[at].count;
        Box box, centres;
        for (uint32_t i = first; i < first + count; ++i) {
            box.grow(items[i].box);
            centres.grow(items[i].centre);
        }
        bvh.nodes[at].box = box;
        if (count <= kLeaf) {
            continue;
        }
        const Vec3 extent = sub(centres.hi, centres.lo);
        const size_t axis = extent[0] >= extent[1] && extent[0] >= extent[2] ? 0 : extent[1] >= extent[2] ? 1 : 2;
        const auto begin = items.begin() + first, end = begin + count;
        auto middle = begin;
        if (extent[axis] > 0.0f && std::isfinite(extent[axis])) {
            const auto bin = [&](const Item& i) {
                const float x = (i.centre[axis] - centres.lo[axis]) / extent[axis];
                return std::min(static_cast<size_t>(x * static_cast<float>(kBins)), kBins - 1);
            };
            std::array<Box, kBins> boxes;
            std::array<uint32_t, kBins> counts{};
            for (auto i = begin; i != end; ++i) {
                const size_t b = bin(*i);
                boxes[b].grow(i->box);
                ++counts[b];
            }
            std::array<float, kBins> cost{}; // of a split before bin b
            Box side;
            uint32_t n = 0;
            for (size_t b = 1; b < kBins; ++b) {
                side.grow(boxes[b - 1]);
                n += counts[b - 1];
                cost[b] = side.area() * static_cast<float>(n);
            }
            side = {};
            n = 0;
            for (size_t b = kBins - 1; b > 0; --b) {
                side.grow(boxes[b]);
                n += counts[b];
                cost[b] += side.area() * static_cast<float>(n);
            }
            const size_t split = static_cast<size_t>(std::min_element(cost.begin() + 1, cost.end()) - cost.begin());
            middle = std::partition(begin, end, [&](const Item& i) { return bin(i) < split; });
        }
        if (middle == begin || middle == end) { // equal centres, or a flat cost
            middle = begin + count / 2;
            std::nth_element(begin, middle, end, [&](const Item& a, const Item& b) { return a.centre[axis] < b.centre[axis]; });
        }
        const auto left = static_cast<uint32_t>(middle - begin);
        const auto child = static_cast<uint32_t>(bvh.nodes.size());
        bvh.nodes[at].first = child;
        bvh.nodes[at].count = 0;
        bvh.nodes.push_back({{}, first, left});
        bvh.nodes.push_back({{}, first + left, count - left});
        open.push_back(child);
        open.push_back(child + 1);
    }
    bvh.order.reserve(items.size());
    for (const Item& i : items) {
        bvh.order.push_back(i.triangle);
    }
    return bvh;
}

void refit(Bvh& bvh, const Triangles& triangles, const std::vector<Vec3>& position) {
    for (size_t n = bvh.nodes.size(); n-- > 0;) {
        Bvh::Node& node = bvh.nodes[n];
        node.box = {};
        if (node.count == 0) {
            node.box.grow(bvh.nodes[node.first].box);
            node.box.grow(bvh.nodes[node.first + 1].box);
            continue;
        }
        for (uint32_t i = node.first; i < node.first + node.count; ++i) {
            for (const uint32_t v : triangles[bvh.order[i]]) {
                node.box.grow(position[v]);
            }
        }
    }
}

// What deforms a primitive can reach (see deformedBox).
struct DeformBounds {
    struct JointBox {
        uint32_t joint = 0;
        Box box;
    };
    std::vector<JointBox> joints;
    Box still;                // every vertex of an unskinned primitive; else those without weights
    std::vector<Box> targets; // position deltas
    float minWeight = 1.0f, maxWeight = 1.0f; // of the weight sums: the file need not normalise them
    bool bounded = true; // false (a negative or non-finite weight): the joint boxes say nothing
};

DeformBounds deformBounds(const asset::Primitive& p, bool skinned) {
    DeformBounds b;
    for (const asset::MorphTarget& t : p.targets) {
        Box& box = b.targets.emplace_back();
        for (const Vec3& d : t.position) {
            box.grow(d);
        }
    }
    std::vector<int> slots; // joint -> index in b.joints
    for (uint32_t v = 0; v < p.vertexCount; ++v) {
        float sum = 0.0f;
        for (size_t set = 0; skinned && set < 2; ++set) {
            if (p.joints[set].empty() || p.weights[set].empty()) {
                continue;
            }
            for (size_t k = 0; k < 4; ++k) {
                const float w = p.weights[set][v][k];
                const size_t j = p.joints[set][v][k];
                sum += w;
                b.bounded = b.bounded && w >= 0.0f && std::isfinite(w);
                if (w == 0.0f) {
                    continue;
                }
                if (slots.size() <= j) {
                    slots.resize(j + 1, -1);
                }
                if (slots[j] < 0) {
                    slots[j] = static_cast<int>(b.joints.size());
                    b.joints.push_back({static_cast<uint32_t>(j), {}});
                }
                b.joints[static_cast<size_t>(slots[j])].box.grow(p.position[v]);
            }
        }
        if (sum == 0.0f) {
            b.still.grow(p.position[v]);
        } else {
            b.minWeight = std::min(b.minWeight, sum);
            b.maxWeight = std::max(b.maxWeight, sum);
        }
    }
    return b;
}

// The point `p` moved by the affine matrix `m`.
Vec3 moved(const Mat4& m, const Vec3& p) {
    Vec3 o;
    for (int r = 0; r < 3; ++r) {
        o[static_cast<size_t>(r)] = m.at(r, 0) * p[0] + m.at(r, 1) * p[1] + m.at(r, 2) * p[2] + m.at(r, 3);
    }
    return o;
}

Vec3 corner(const Box& b, int c) {
    return {(c & 1) ? b.hi[0] : b.lo[0], (c & 2) ? b.hi[1] : b.lo[1], (c & 4) ? b.hi[2] : b.lo[2]};
}

Box deformedBox(const DeformBounds& b, std::span<const Mat4> joints, std::span<const float> weights) {
    const auto morphed = [&](Box box) {
        for (size_t t = 0; box.valid() && t < b.targets.size() && t < weights.size(); ++t) {
            const float w = weights[t];
            if (w == 0.0f || !b.targets[t].valid()) {
                continue;
            }
            for (size_t k = 0; k < 3; ++k) { // a vertex can have no delta: 0 is included
                box.lo[k] += std::min({w * b.targets[t].lo[k], w * b.targets[t].hi[k], 0.0f});
                box.hi[k] += std::max({w * b.targets[t].lo[k], w * b.targets[t].hi[k], 0.0f});
            }
        }
        return box;
    };
    Box out;
    for (const DeformBounds::JointBox& j : b.joints) {
        const Box box = morphed(j.box);
        if (!box.valid() || 2 * size_t{j.joint} >= joints.size()) {
            continue;
        }
        for (int c = 0; c < 8; ++c) {
            const Vec3 p = moved(joints[2 * size_t{j.joint}], corner(box, c));
            for (const float s : {b.minWeight, b.maxWeight}) {
                out.grow(Vec3{s * p[0], s * p[1], s * p[2]});
            }
        }
    }
    out.grow(morphed(b.still));
    return out;
}

double magnitude(const Box& b) {
    double m = 0.0;
    for (size_t k = 0; k < 3; ++k) {
        m = std::max({m, std::fabs(static_cast<double>(b.lo[k])), std::fabs(static_cast<double>(b.hi[k]))});
    }
    return m;
}

double magnitude(const Vec3d& v) {
    return std::max({std::fabs(v[0]), std::fabs(v[1]), std::fabs(v[2])});
}

constexpr double kPad = 1e-9; // of the coordinates' size; far above double rounding

// The inverse of an affine matrix, row major; false when it is singular or not finite.
bool invert(const Mat4& m, std::array<double, 12>& out) {
    const auto a = [&](int r, int c) { return static_cast<double>(m.at(r, c)); };
    const auto cofactor = [&](int r, int c) {
        const int r1 = (r + 1) % 3, r2 = (r + 2) % 3, c1 = (c + 1) % 3, c2 = (c + 2) % 3;
        return a(r1, c1) * a(r2, c2) - a(r1, c2) * a(r2, c1);
    };
    const double det = a(0, 0) * cofactor(0, 0) + a(0, 1) * cofactor(0, 1) + a(0, 2) * cofactor(0, 2);
    if (det == 0.0 || !std::isfinite(det)) {
        return false;
    }
    bool ok = true;
    for (int r = 0; r < 3; ++r) {
        double t = 0.0;
        for (int c = 0; c < 3; ++c) {
            const double v = cofactor(c, r) / det;
            out[static_cast<size_t>(4 * r + c)] = v;
            t -= v * a(c, 3);
            ok = ok && std::isfinite(v);
        }
        out[static_cast<size_t>(4 * r + 3)] = t;
        ok = ok && std::isfinite(t);
    }
    return ok;
}

} // namespace

struct Picker::Impl {
    // One primitive of a mesh, shared by the nodes that draw it.
    struct Shape {
        bool built = false;
        Bvh bvh;
        Box box; // of the rest positions
        std::optional<DeformBounds> skinned, morphed;
    };
    // One primitive of a draw at the current pose.
    struct Item {
        uint32_t draw = 0, primitive = 0;
        bool deformed = false;
        Box box; // world
    };
    struct Deformed {
        uint64_t version = 0;
        bool valid = false;
        std::vector<Vec3> position;
        Bvh bvh;
    };

    const asset::ModelData& model;
    std::vector<std::vector<Shape>> shapes; // mesh, primitive
    bool posed = false;
    uint64_t version = 0;
    std::vector<Item> items;
    std::vector<std::array<double, 12>> inverses; // per draw
    std::map<std::pair<uint32_t, uint32_t>, Deformed> deformed; // draw, primitive
    std::vector<std::pair<double, uint32_t>> candidates;
    std::vector<uint32_t> stack;

    explicit Impl(const asset::ModelData& m) : model(m) {
        for (const asset::Mesh& mesh : m.meshes) {
            std::vector<Shape>& s = shapes.emplace_back(mesh.primitives.size());
            for (size_t p = 0; p < s.size(); ++p) {
                for (const Vec3& v : mesh.primitives[p].position) {
                    s[p].box.grow(v);
                }
            }
        }
    }

    void pose(const SceneInstance& scene, uint64_t poseVersion) {
        if (posed && version == poseVersion && inverses.size() == scene.draws.size()) {
            return;
        }
        posed = true;
        version = poseVersion;
        items.clear();
        inverses.resize(scene.draws.size());
        for (uint32_t d = 0; d < scene.draws.size(); ++d) {
            const DrawNode& draw = scene.draws[d];
            if (!draw.visible || !invert(draw.world, inverses[d])) { // DrawNode::visible: the matrix is singular
                continue;
            }
            const std::vector<asset::Primitive>& primitives = model.meshes[static_cast<size_t>(draw.mesh)].primitives;
            for (uint32_t p = 0; p < primitives.size(); ++p) {
                const asset::Primitive& prim = primitives[p];
                if (!Triangles::pickable(prim)) {
                    continue;
                }
                Shape& shape = shapes[static_cast<size_t>(draw.mesh)][p];
                const bool skinned = !draw.joints.empty() && !prim.joints[0].empty() && !prim.weights[0].empty();
                bool morphed = false;
                for (size_t t = 0; t < prim.targets.size() && t < draw.morphWeights.size(); ++t) {
                    morphed = morphed || draw.morphWeights[t] != 0.0f;
                }
                Item item{d, p, skinned || morphed, {}};
                Box box = shape.box;
                bool bounded = true;
                if (item.deformed) {
                    std::optional<DeformBounds>& b = skinned ? shape.skinned : shape.morphed;
                    if (!b) {
                        b = deformBounds(prim, skinned);
                    }
                    box = deformedBox(*b, draw.joints, draw.morphWeights);
                    bounded = b->bounded;
                }
                if (!bounded) {
                    constexpr float big = std::numeric_limits<float>::max();
                    item.box = {{-big, -big, -big}, {big, big, big}};
                } else if (box.valid()) {
                    for (int c = 0; c < 8; ++c) {
                        item.box.grow(moved(draw.world, corner(box, c)));
                    }
                    const float pad = static_cast<float>(magnitude(item.box) * 1e-5); // float matrices and deforms
                    for (size_t k = 0; k < 3; ++k) {
                        item.box.lo[k] -= pad;
                        item.box.hi[k] += pad;
                    }
                }
                if (item.box.valid()) {
                    items.push_back(item);
                }
            }
        }
    }

    // The BVH and the positions to test.
    std::pair<const Bvh*, const std::vector<Vec3>*> geometry(const DrawNode& draw, const Item& item) {
        const asset::Primitive& prim = model.meshes[static_cast<size_t>(draw.mesh)].primitives[item.primitive];
        Shape& shape = shapes[static_cast<size_t>(draw.mesh)][item.primitive];
        if (!shape.built) {
            shape.bvh = build(Triangles(prim), prim.position);
            shape.built = true;
        }
        if (!item.deformed) {
            return {&shape.bvh, &prim.position};
        }
        Deformed& d = deformed[{item.draw, item.primitive}];
        if (!d.valid || d.version != version) {
            deformPositions(prim, draw.joints, draw.morphWeights, d.position);
            if (!d.valid) {
                d.bvh = shape.bvh;
            }
            refit(d.bvh, Triangles(prim), d.position);
            d.valid = true;
            d.version = version;
        }
        return {&d.bvh, &d.position};
    }
};

Picker::Picker(const asset::ModelData& model) : m_impl(std::make_unique<Impl>(model)) {}
Picker::~Picker() = default;

std::optional<Hit> Picker::pick(const SceneInstance& scene, uint64_t poseVersion, const Ray& ray, std::span<const uint8_t> skipNode) {
    const Vec3d origin{ray.origin[0], ray.origin[1], ray.origin[2]};
    Vec3d direction{ray.direction[0], ray.direction[1], ray.direction[2]};
    const double length = std::hypot(direction[0], direction[1], direction[2]);
    if (!finite(ray.origin) || !(length > 0.0) || !std::isfinite(length)) {
        return std::nullopt;
    }
    for (double& d : direction) {
        d /= length;
    }
    const LocalRay world(origin, direction);
    Impl& m = *m_impl;
    m.pose(scene, poseVersion);
    m.candidates.clear();
    for (uint32_t i = 0; i < m.items.size(); ++i) {
        const auto node = static_cast<size_t>(scene.draws[m.items[i].draw].node);
        if (node < skipNode.size() && skipNode[node]) {
            continue;
        }
        const double pad = kPad * (magnitude(m.items[i].box) + magnitude(origin));
        if (const double t = world.enter(m.items[i].box, pad, kInf); t < kInf) {
            m.candidates.emplace_back(t, i);
        }
    }
    std::sort(m.candidates.begin(), m.candidates.end());

    Hit best;
    best.distance = kInf;
    for (const auto& [enter, i] : m.candidates) {
        if (enter > best.distance) {
            break;
        }
        const Impl::Item& item = m.items[i];
        const DrawNode& draw = scene.draws[item.draw];
        const std::array<double, 12>& inv = m.inverses[item.draw];
        Vec3d o{}, d{};
        for (size_t r = 0; r < 3; ++r) {
            o[r] = inv[4 * r] * origin[0] + inv[4 * r + 1] * origin[1] + inv[4 * r + 2] * origin[2] + inv[4 * r + 3];
            d[r] = inv[4 * r] * direction[0] + inv[4 * r + 1] * direction[1] + inv[4 * r + 2] * direction[2];
        }
        const LocalRay local(o, d); // not normalised, so that t stays the world distance
        const auto [bvh, position] = m.geometry(draw, item);
        if (bvh->nodes.empty()) {
            continue;
        }
        const Triangles triangles(m.model.meshes[static_cast<size_t>(draw.mesh)].primitives[item.primitive]);
        const double pad = kPad * (magnitude(bvh->nodes[0].box) + magnitude(o));
        m.stack.assign(1, 0);
        while (!m.stack.empty()) {
            const Bvh::Node& n = bvh->nodes[m.stack.back()];
            m.stack.pop_back();
            if (!n.box.valid() || !(local.enter(n.box, pad, best.distance) < kInf)) {
                continue;
            }
            if (n.count == 0) {
                // The child on the ray's side of the longer axis last, so that it is visited first.
                const Bvh::Node &left = bvh->nodes[n.first], &right = bvh->nodes[n.first + 1];
                double ahead = 0.0;
                for (size_t k = 0; k < 3; ++k) {
                    ahead += d[k] * (static_cast<double>(right.box.lo[k]) + right.box.hi[k] - left.box.lo[k] - left.box.hi[k]);
                }
                m.stack.push_back(ahead >= 0.0 ? n.first + 1 : n.first);
                m.stack.push_back(ahead >= 0.0 ? n.first : n.first + 1);
                continue;
            }
            for (uint32_t k = n.first; k < n.first + n.count; ++k) {
                const uint32_t triangle = bvh->order[k];
                const std::array<uint32_t, 3> v = triangles[triangle];
                const double t = local.triangle((*position)[v[0]], (*position)[v[1]], (*position)[v[2]]);
                const auto node = static_cast<uint32_t>(draw.node);
                if (t < best.distance || (t == best.distance && t < kInf &&
                                          std::array{node, item.primitive, triangle} < std::array{best.node, best.primitive, best.triangle})) {
                    best.node = node;
                    best.primitive = item.primitive;
                    best.triangle = triangle;
                    best.distance = t;
                }
            }
        }
    }
    if (best.distance == kInf) {
        return std::nullopt;
    }
    for (size_t k = 0; k < 3; ++k) {
        best.point[k] = static_cast<float>(origin[k] + direction[k] * best.distance);
    }
    return best;
}

void deformPositions(const asset::Primitive& prim, std::span<const Mat4> joints, std::span<const float> weights, std::vector<Vec3>& out) {
    out = prim.position;
    for (size_t t = 0; t < prim.targets.size() && t < weights.size(); ++t) {
        const std::vector<Vec3>& delta = prim.targets[t].position;
        const float w = weights[t];
        if (w == 0.0f || delta.empty()) {
            continue;
        }
        for (size_t v = 0; v < out.size(); ++v) {
            for (size_t k = 0; k < 3; ++k) {
                out[v][k] += w * delta[v][k];
            }
        }
    }
    if (joints.empty() || prim.joints[0].empty() || prim.weights[0].empty()) {
        return;
    }
    for (size_t v = 0; v < out.size(); ++v) {
        float sum = 0.0f;
        Vec3 p{0, 0, 0};
        for (size_t set = 0; set < 2; ++set) {
            if (prim.joints[set].empty() || prim.weights[set].empty()) {
                continue;
            }
            for (size_t k = 0; k < 4; ++k) {
                const float w = prim.weights[set][v][k];
                const size_t j = 2 * size_t{prim.joints[set][v][k]};
                sum += w;
                if (w == 0.0f || j >= joints.size()) {
                    continue;
                }
                const Vec3 m = moved(joints[j], out[v]);
                p[0] += w * m[0], p[1] += w * m[1], p[2] += w * m[2];
            }
        }
        if (sum != 0.0f) { // else the identity, as in the shader
            out[v] = p;
        }
    }
}

} // namespace eng::scene
