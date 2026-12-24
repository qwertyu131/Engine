#include "GraphValues.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace eng::renderer {

using interactivity::Ref;
using interactivity::Type;
using interactivity::Value;

// GraphType has the order of interactivity::Type, without Custom.
static_assert(static_cast<int>(GraphType::Bool) == static_cast<int>(Type::Bool));
static_assert(static_cast<int>(GraphType::Float) == static_cast<int>(Type::Float));
static_assert(static_cast<int>(GraphType::Float4x4) == static_cast<int>(Type::Float4x4));
static_assert(static_cast<int>(GraphType::Ref) == static_cast<int>(Type::Ref));

GraphValue toFacade(const Value& v) {
    GraphValue out;
    out.type = static_cast<GraphType>(v.type); // no value of a graph has the type Custom
    out.b = v.b;
    out.i = v.i;
    out.f = v.f;
    if (v.type == Type::Ref) {
        out.ref.opaque = {static_cast<uint64_t>(v.ref.kind) | uint64_t{v.ref.session} << 32,
                          uint64_t{v.ref.index} | uint64_t{v.ref.sub} << 32, v.ref.serial};
    }
    return out;
}

Value fromFacade(const GraphValue& v) {
    Value out;
    if (v.type > GraphType::Ref) {
        out.type = Type::Ref;
        return out;
    }
    out.type = static_cast<Type>(v.type);
    out.b = v.b;
    out.i = v.i;
    out.f = v.f;
    const auto [a, b, serial] = v.ref.opaque;
    const auto kind = static_cast<uint32_t>(a);
    if (v.type == GraphType::Ref && kind <= static_cast<uint32_t>(Ref::Kind::Event)) {
        out.ref = {static_cast<Ref::Kind>(kind), static_cast<uint32_t>(a >> 32), static_cast<uint32_t>(b),
                   static_cast<uint32_t>(b >> 32), serial};
    }
    return out;
}

GraphEvent toFacade(const interactivity::CustomEvent& e) {
    GraphEvent out{e.id, {}};
    out.args.reserve(e.args.size());
    for (const interactivity::EventArg& a : e.args) {
        out.args.push_back({a.id, toFacade(a.value)});
    }
    return out;
}

Result<interactivity::CustomEvent> eventFor(const interactivity::Graph& graph, const GraphEvent& e) {
    const auto it = std::find_if(graph.events.begin(), graph.events.end(),
                                 [&](const interactivity::Graph::Event& g) { return g.id && *g.id == e.id; });
    if (it == graph.events.end()) {
        return std::unexpected(Error{2, std::format("the graph has no event '{}'", e.id)});
    }
    interactivity::CustomEvent out{e.id, {}};
    for (const GraphEventArg& a : e.args) {
        const auto value = std::find_if(it->values.begin(), it->values.end(),
                                        [&](const interactivity::Graph::EventValue& v) { return v.id == a.id; });
        if (value == it->values.end()) {
            return std::unexpected(Error{2, std::format("the event '{}' has no value '{}'", e.id, a.id)});
        }
        const Value v = fromFacade(a.value);
        if (value->type.type != v.type) {
            return std::unexpected(Error{2, std::format("value '{}' of the event '{}' is a {}, not a {}", a.id, e.id,
                                                        interactivity::typeName(value->type.type), interactivity::typeName(v.type))});
        }
        out.args.push_back({a.id, v});
    }
    return out;
}

interactivity::ActiveCamera activeCamera(const Camera& camera, double targetAspect) {
    interactivity::ActiveCamera out;
    using V = std::array<double, 3>;
    const auto cross = [](const V& a, const V& b) {
        return V{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    };
    const auto normalize = [](V& v) {
        const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (!(l > 0.0) || !std::isfinite(l)) {
            return false;
        }
        for (double& c : v) {
            c /= l;
        }
        return true;
    };
    V z; // the camera looks along its -Z axis
    for (size_t k = 0; k < 3; ++k) {
        out.position[k] = camera.position[k];
        z[k] = static_cast<double>(camera.position[k]) - camera.target[k];
    }
    if (!normalize(z)) {
        return out;
    }
    V x = cross(V{camera.up[0], camera.up[1], camera.up[2]}, z);
    if (!normalize(x)) { // looking along `up`: as scene::lookAt
        x = cross(V{0.0, 0.0, 1.0}, z);
        if (!normalize(x)) {
            return out;
        }
    }
    const V y = cross(z, x);
    // Rotation matrix (columns x, y, z) -> quaternion, the numerically largest component first.
    const std::array<double, 4> squares{1.0 + x[0] - y[1] - z[2], 1.0 - x[0] + y[1] - z[2], 1.0 - x[0] - y[1] + z[2],
                                        1.0 + x[0] + y[1] + z[2]}; // 4 q[i]^2
    const auto big = static_cast<size_t>(std::max_element(squares.begin(), squares.end()) - squares.begin());
    const double r = std::sqrt(squares[big]);
    const double s = 0.5 / r;
    std::array<double, 4>& q = out.rotation;
    q[big] = 0.5 * r;
    if (big == 3) {
        q[0] = (y[2] - z[1]) * s;
        q[1] = (z[0] - x[2]) * s;
        q[2] = (x[1] - y[0]) * s;
    } else if (big == 0) {
        q[1] = (y[0] + x[1]) * s;
        q[2] = (z[0] + x[2]) * s;
        q[3] = (y[2] - z[1]) * s;
    } else if (big == 1) {
        q[0] = (y[0] + x[1]) * s;
        q[2] = (z[1] + y[2]) * s;
        q[3] = (z[0] - x[2]) * s;
    } else {
        q[0] = (z[0] + x[2]) * s;
        q[1] = (z[1] + y[2]) * s;
        q[3] = (x[1] - y[0]) * s;
    }
    out.orthographic = camera.projection == Camera::Projection::Orthographic;
    if (out.orthographic) {
        out.xmag = camera.xmag;
        out.ymag = camera.ymag;
    } else {
        out.aspectRatio = camera.aspectRatio > 0.0f ? camera.aspectRatio : targetAspect;
        out.yfov = camera.yfov;
    }
    out.znear = camera.znear;
    out.zfar = camera.zfar > 0.0f || out.orthographic ? camera.zfar : std::numeric_limits<double>::infinity();
    out.valid = true;
    return out;
}

} // namespace eng::renderer
