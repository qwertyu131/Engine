#pragma once
// Values of a behaviour graph (plan F16 Task 1; KHR_interactivity "Value Socket Types").
//
// `float` types are double precision (plan decision D5). Matrices are column-major: f[column * N + row].
#include <array>
#include <cstdint>
#include <limits>
#include <string_view>

namespace eng::interactivity {

// The order matters: an operation with several overloads pairs the n-th type of one socket with the n-th type of the
// others (Operations.h), e.g. math/transform float2 / float2x2.
enum class Type : uint8_t { Bool, Int, Float, Float2, Float3, Float4, Float2x2, Float3x3, Float4x4, Ref, Custom };
inline constexpr uint32_t kTypeCount = 11;

constexpr uint16_t typeBit(Type t) {
    return static_cast<uint16_t>(1u << static_cast<uint32_t>(t));
}

// The JSON type signature ("float2x2").
constexpr std::string_view typeName(Type t) {
    constexpr std::array<std::string_view, kTypeCount> names{"bool",     "int",      "float",    "float2", "float3", "float4",
                                                             "float2x2", "float3x3", "float4x4", "ref",    "custom"};
    return names[static_cast<size_t>(t)];
}

// Components of a float type; 0 for the others.
constexpr uint32_t floatCount(Type t) {
    constexpr std::array<uint8_t, kTypeCount> n{0, 0, 1, 2, 3, 4, 4, 9, 16, 0, 0};
    return n[static_cast<size_t>(t)];
}

// Rows of a square matrix type; 0 for the others.
constexpr uint32_t matrixSize(Type t) {
    return t == Type::Float2x2 ? 2u : t == Type::Float3x3 ? 3u : t == Type::Float4x4 ? 4u : 0u;
}

// A reference to a glTF object, a delay or an event. Opaque to graphs; two refs are equal when all fields are.
struct Ref {
    enum class Kind : uint8_t { Null, Node, Mesh, Primitive, Material, Camera, Scene, Skin, Light, Animation, Delay, Event };
    Kind kind = Kind::Null;
    uint32_t session = 0;
    uint32_t index = 0;
    uint32_t sub = 0;
    uint64_t serial = 0;
    bool operator==(const Ref&) const = default;
};

struct Value {
    Type type = Type::Float;
    int32_t i = 0;
    bool b = false;
    Ref ref;
    std::array<double, 16> f{}; // floatCount(type) used
};

// The type-default value: false, 0, NaN in every component, null ref.
inline Value defaultValue(Type t) {
    Value v;
    v.type = t;
    for (uint32_t c = 0; c < floatCount(t); ++c) {
        v.f[c] = std::numeric_limits<double>::quiet_NaN();
    }
    return v;
}

} // namespace eng::interactivity
