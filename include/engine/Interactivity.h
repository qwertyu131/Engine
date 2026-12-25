#pragma once
// Facade types of the glTF behaviour graphs (KHR_interactivity, KHR_node_hoverability, KHR_node_selectability; plan F16
// Task 6). The calls are at the end of Renderer.h.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace eng {

enum class GraphType : uint8_t { Bool, Int, Float, Float2, Float3, Float4, Float2x2, Float3x3, Float4x4, Ref };

// A reference to an object of the asset, a delay or an event. The host can store it, compare it and send it back to the
// scene it came from, nothing else. The default value is the null reference.
struct GraphRef {
    std::array<uint64_t, 3> opaque{};
    bool operator==(const GraphRef&) const = default;
};

// `type` says which member holds the value. Floats are double precision; float2..float4x4 use the first 2..16 elements of
// `f`, matrices column by column.
struct GraphValue {
    GraphType type = GraphType::Float;
    bool b = false;
    int32_t i = 0;
    std::array<double, 16> f{};
    GraphRef ref;
};

struct GraphEventArg {
    std::string id;
    GraphValue value;
};

// A custom event of a graph (`events` of KHR_interactivity) with an id.
struct GraphEvent {
    std::string id;
    std::vector<GraphEventArg> args;
};

// A debug/log line or a message of the engine about the graph (a work cap was reached, a time went backwards).
struct GraphLog {
    int32_t severity = 0; // debug/log: as in the graph; engine messages: 1 = warning, 2 = error
    std::string text;
};

// A ray in world space (glTF coordinates).
struct PickRay {
    std::array<float, 3> origin{0.0f, 0.0f, 0.0f};
    std::array<float, 3> direction{0.0f, 0.0f, -1.0f}; // any length except 0
};

struct PickHit {
    uint32_t node = 0; // glTF node index
    std::array<float, 3> point{};
    float distance = 0.0f; // from the origin of the ray, world units
};

} // namespace eng
