// Values of the pure operations (plan F16 Task 2). The expected values come from the text of KHR_interactivity and from
// exact arithmetic, not from the implementation.
#include "interactivity/Evaluator.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <ostream>
#include <set>
#include <string>
#include <vector>

using namespace eng::interactivity;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = std::numbers::pi;
constexpr double kHalf = 0.70710678118654752440; // sqrt(1/2)
constexpr int32_t kMin = std::numeric_limits<int32_t>::min();
constexpr int32_t kMax = std::numeric_limits<int32_t>::max();

Value V(Type t, std::initializer_list<double> f) {
    Value v = defaultValue(t);
    REQUIRE(f.size() == floatCount(t));
    std::copy(f.begin(), f.end(), v.f.begin());
    return v;
}
Value F(double f) { return V(Type::Float, {f}); }
Value F2(double a, double b) { return V(Type::Float2, {a, b}); }
Value F3(double a, double b, double c) { return V(Type::Float3, {a, b, c}); }
Value F4(double a, double b, double c, double d) { return V(Type::Float4, {a, b, c, d}); }
Value M2(std::initializer_list<double> f) { return V(Type::Float2x2, f); }
Value M3(std::initializer_list<double> f) { return V(Type::Float3x3, f); }
Value M4(std::initializer_list<double> f) { return V(Type::Float4x4, f); }
Value I(int32_t i) {
    Value v = defaultValue(Type::Int);
    v.i = i;
    return v;
}
Value B(bool b) {
    Value v = defaultValue(Type::Bool);
    v.b = b;
    return v;
}
Value R(uint32_t index) {
    Value v = defaultValue(Type::Ref);
    v.ref.kind = Ref::Kind::Node;
    v.ref.index = index;
    return v;
}

std::string text(const Value& v) {
    std::string s(typeName(v.type));
    s += "(";
    for (uint32_t i = 0; i < floatCount(v.type); ++i) {
        char buffer[40];
        std::snprintf(buffer, sizeof buffer, "%s%.17g", i ? ", " : "", v.f[i]);
        s += buffer;
    }
    if (v.type == Type::Int) {
        s += std::to_string(v.i);
    } else if (v.type == Type::Bool) {
        s += v.b ? "true" : "false";
    } else if (v.type == Type::Ref) {
        s += std::to_string(v.ref.index);
    }
    return s + ")";
}

// Tolerance 0 is bit-exact for numbers: -0 and +0 differ. NaN matches NaN.
bool same(double a, double b, double tolerance) {
    if (std::isnan(a) || std::isnan(b)) {
        return std::isnan(a) && std::isnan(b);
    }
    if (tolerance == 0.0 || std::isinf(a) || std::isinf(b)) {
        return a == b && std::signbit(a) == std::signbit(b);
    }
    return std::fabs(a - b) <= tolerance;
}
bool same(const Value& a, const Value& b, double tolerance) {
    if (a.type != b.type || a.i != b.i || a.b != b.b || !(a.ref == b.ref)) {
        return false;
    }
    for (uint32_t i = 0; i < floatCount(a.type); ++i) {
        if (!same(a.f[i], b.f[i], tolerance)) {
            return false;
        }
    }
    return true;
}

struct Row {
    const char* op;
    std::vector<Value> in;
    std::vector<Value> out;
    double tolerance = 0.0;
};

std::vector<Value> evaluate(OpCode op, const std::vector<Value>& in, size_t outputs) {
    std::vector<Value> out(outputs, I(0x5EED)); // must be overwritten
    evalPure(op, in, out);
    return out;
}

const std::vector<Row>& rows() {
    constexpr double e = 1e-14;
    const Value identity3 = M3({1, 0, 0, 0, 1, 0, 0, 0, 1});
    static const std::vector<Row> table = {
        {"math/E", {}, {F(2.718281828459045)}},
        {"math/Pi", {}, {F(3.141592653589793)}},
        {"math/Tau", {}, {F(6.283185307179586)}},
        {"math/Inf", {}, {F(kInf)}},
        {"math/NaN", {}, {F(kNaN)}},

        {"math/abs", {F3(-1.5, -0.0, -kInf)}, {F3(1.5, 0.0, kInf)}},
        {"math/abs", {I(-7)}, {I(7)}},
        {"math/abs", {I(kMin)}, {I(kMin)}},
        {"math/sign", {F4(-2, 3, -0.0, 0.0)}, {F4(-1, 1, -0.0, 0.0)}},
        {"math/sign", {F3(kNaN, kInf, -kInf)}, {F3(kNaN, 1, -1)}},
        {"math/sign", {I(-9)}, {I(-1)}},
        {"math/sign", {I(0)}, {I(0)}},
        {"math/trunc", {F4(1.7, -1.7, -0.5, kInf)}, {F4(1, -1, -0.0, kInf)}},
        {"math/floor", {F4(1.7, -1.2, -0.0, -kInf)}, {F4(1, -2, -0.0, -kInf)}},
        {"math/ceil", {F4(1.2, -1.7, -0.5, kNaN)}, {F4(2, -1, -0.0, kNaN)}},
        {"math/round", {F4(0.5, -0.5, 2.5, -2.5)}, {F4(1, -1, 3, -3)}},
        {"math/round", {F4(-0.3, 0.49999999999999994, 4503599627370497.0, kInf)}, {F4(-0.0, 0.0, 4503599627370497.0, kInf)}},
        {"math/fract", {F4(1.25, -1.25, 3, kInf)}, {F4(0.25, 0.75, 0, kNaN)}},
        {"math/neg", {F3(0.0, -2, kInf)}, {F3(-0.0, 2, -kInf)}},
        {"math/neg", {I(kMin)}, {I(kMin)}},
        {"math/neg", {I(5)}, {I(-5)}},
        {"math/add", {F2(1.5, kInf), F2(2, -kInf)}, {F2(3.5, kNaN)}},
        {"math/add", {I(kMax), I(1)}, {I(kMin)}},
        {"math/sub", {F(1), F(2.5)}, {F(-1.5)}},
        {"math/sub", {I(kMin), I(1)}, {I(kMax)}},
        {"math/mul", {F2(2, 0), F2(-3, kInf)}, {F2(-6, kNaN)}},
        {"math/mul", {I(65536), I(65536)}, {I(0)}},
        {"math/mul", {I(kMin), I(-1)}, {I(kMin)}},
        {"math/mul", {M2({1, 2, 3, 4}), M2({5, 6, 7, 8})}, {M2({5, 12, 21, 32})}}, // per element
        {"math/div", {F4(1, -1, 0, 3), F4(0, 0, 0, 2)}, {F4(kInf, -kInf, kNaN, 1.5)}},
        {"math/div", {I(-7), I(2)}, {I(-3)}},
        {"math/div", {I(7), I(0)}, {I(0)}},
        {"math/div", {I(kMin), I(-1)}, {I(kMin)}},
        {"math/rem", {F4(5.5, -5.5, 5, 1), F4(2, 2, kInf, 0)}, {F4(1.5, -1.5, 5, kNaN)}},
        {"math/rem", {I(-7), I(3)}, {I(-1)}},
        {"math/rem", {I(7), I(0)}, {I(0)}},
        {"math/rem", {I(kMin), I(-1)}, {I(0)}},
        {"math/min", {F4(-0.0, 0.0, kNaN, 1), F4(0.0, -0.0, 1, kNaN)}, {F4(-0.0, -0.0, kNaN, kNaN)}},
        {"math/min", {I(-3), I(2)}, {I(-3)}},
        {"math/max", {F4(-0.0, 0.0, kNaN, 1), F4(0.0, -0.0, 1, kNaN)}, {F4(0.0, 0.0, kNaN, kNaN)}},
        {"math/max", {I(-3), I(2)}, {I(2)}},
        {"math/clamp", {F4(5, -5, 1, kNaN), F4(0, 0, 3, 0), F4(2, 2, 0, 1)}, {F4(2, 0, 1, kNaN)}}, // b > c is allowed
        {"math/clamp", {I(9), I(5), I(-5)}, {I(5)}},
        {"math/saturate", {F4(-1, 0.25, 7, kNaN)}, {F4(0, 0.25, 1, kNaN)}},
        {"math/mix", {F3(2, 2, 2), F3(6, 6, 6), F3(0.25, 0, 1)}, {F3(3, 2, 6)}},
        {"math/mix", {F(2), F(6), F(1.5)}, {F(8)}}, // extrapolates
        {"math/smoothStep", {F4(0, 0, 0, 4), F4(4, 4, 4, 0), F4(2, 1, 9, 1)}, {F4(0.5, 0.15625, 1, 0.15625)}},
        {"math/smoothStep", {F(1), F(1), F(1)}, {F(kNaN)}},
        {"math/smoothStep", {F2(1, 1), F2(1, 1), F2(2, 0)}, {F2(1, 0)}},

        {"math/eq", {F2(1, -0.0), F2(1, 0.0)}, {B(true)}},
        {"math/eq", {F2(1, kNaN), F2(1, kNaN)}, {B(false)}},
        {"math/eq", {M4({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16}),
                     M4({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17})}, {B(false)}},
        {"math/eq", {I(4), I(4)}, {B(true)}},
        {"math/eq", {B(true), B(false)}, {B(false)}},
        {"math/lt", {F(1), F(2)}, {B(true)}},
        {"math/lt", {F(kNaN), F(2)}, {B(false)}},
        {"math/lt", {I(kMin), I(kMax)}, {B(true)}},
        {"math/le", {F(2), F(2)}, {B(true)}},
        {"math/le", {I(3), I(2)}, {B(false)}},
        {"math/gt", {F(1), F(2)}, {B(false)}},
        {"math/gt", {I(1), I(-2)}, {B(true)}},
        {"math/ge", {F(-0.0), F(0)}, {B(true)}},
        {"math/ge", {F(kNaN), F(kNaN)}, {B(false)}},
        {"math/ge", {I(2), I(2)}, {B(true)}},
        {"math/isNaN", {F(kNaN)}, {B(true)}},
        {"math/isNaN", {F(kInf)}, {B(false)}},
        {"math/isInf", {F(-kInf)}, {B(true)}},
        {"math/isInf", {F(kNaN)}, {B(false)}},
        {"math/select", {B(true), R(3), R(4)}, {R(3)}},
        {"math/select", {B(false), F2(1, 2), F2(3, 4)}, {F2(3, 4)}},
        // selection, default, then (case, value) pairs
        {"math/switch", {I(-2), F(0), I(7), F(70), I(-2), F(20)}, {F(20)}},
        {"math/switch", {I(1), F(0), I(7), F(70), I(-2), F(20)}, {F(0)}},
        {"math/switch", {I(1), B(true)}, {B(true)}},

        {"math/rad", {F(180)}, {F(kPi)}, e},
        {"math/deg", {F(kPi / 2)}, {F(90)}, 1e-13},
        {"math/sin", {F3(kPi / 6, 0, kInf)}, {F3(0.5, 0, kNaN)}, e},
        {"math/cos", {F3(kPi / 3, 0, kInf)}, {F3(0.5, 1, kNaN)}, e},
        {"math/tan", {F3(kPi / 4, 0, kInf)}, {F3(1, 0, kNaN)}, e},
        {"math/asin", {F3(1, 0.5, 1.5)}, {F3(kPi / 2, kPi / 6, kNaN)}, e},
        {"math/acos", {F3(-1, 0.5, 1.5)}, {F3(kPi, kPi / 3, kNaN)}, e},
        {"math/atan", {F3(1, kInf, -kInf)}, {F3(kPi / 4, kPi / 2, -kPi / 2)}, e},
        {"math/atan2", {F4(1, 0.0, -0.0, kInf), F4(-1, -1, -1, kInf)}, {F4(3 * kPi / 4, kPi, -kPi, kPi / 4)}, e}, // a = y
        {"math/sinh", {F2(std::numbers::ln2, -kInf)}, {F2(0.75, -kInf)}, e},
        {"math/cosh", {F2(std::numbers::ln2, -kInf)}, {F2(1.25, kInf)}, e},
        {"math/tanh", {F3(std::numbers::ln2, kInf, -kInf)}, {F3(0.6, 1, -1)}, e},
        {"math/asinh", {F2(0.75, -kInf)}, {F2(std::numbers::ln2, -kInf)}, e},
        {"math/acosh", {F3(1.25, 1, 0.5)}, {F3(std::numbers::ln2, 0, kNaN)}, e},
        {"math/atanh", {F4(0.6, 1, -1, 2)}, {F4(std::numbers::ln2, kInf, -kInf, kNaN)}, e},
        {"math/exp", {F3(1, kInf, -kInf)}, {F3(2.718281828459045, kInf, 0)}, e},
        {"math/log", {F4(2.718281828459045, 0, -0.0, -1)}, {F4(1, -kInf, -kInf, kNaN)}, e},
        {"math/log2", {F3(8, 0.25, 0)}, {F3(3, -2, -kInf)}},
        {"math/log10", {F3(1000, 1, -1)}, {F3(3, 0, kNaN)}, e},
        {"math/sqrt", {F4(9, -0.0, -1, kInf)}, {F4(3, -0.0, kNaN, kInf)}},
        {"math/cbrt", {F3(-27, 8, -kInf)}, {F3(-3, 2, -kInf)}, e},
        {"math/pow", {F4(2, -2, -8, 0), F4(10, 3, 0.5, -1)}, {F4(1024, -8, kNaN, kInf)}},
        {"math/pow", {F4(1, 1, -1, -1), F4(kNaN, kInf, kInf, -kInf)}, {F4(kNaN, kNaN, kNaN, kNaN)}}, // C++: 1
        {"math/pow", {F4(kNaN, kNaN, 1, 0.5), F4(0, 1, 5, kInf)}, {F4(1, kNaN, 1, 0)}},

        // Signed zeros, exactly.
        {"math/sin", {F2(-0.0, 0.0)}, {F2(-0.0, 0.0)}},
        {"math/tan", {F2(-0.0, 0.0)}, {F2(-0.0, 0.0)}},
        {"math/asin", {F2(-0.0, 0.0)}, {F2(-0.0, 0.0)}},
        {"math/atan", {F2(-0.0, 0.0)}, {F2(-0.0, 0.0)}},
        {"math/sinh", {F2(-0.0, 0.0)}, {F2(-0.0, 0.0)}},
        {"math/tanh", {F2(-0.0, 0.0)}, {F2(-0.0, 0.0)}},
        {"math/asinh", {F2(-0.0, 0.0)}, {F2(-0.0, 0.0)}},
        {"math/atanh", {F2(-0.0, 0.0)}, {F2(-0.0, 0.0)}},
        {"math/cbrt", {F2(-0.0, 0.0)}, {F2(-0.0, 0.0)}},

        {"math/length", {F2(3, 4)}, {F(5)}, e},
        {"math/length", {F3(kNaN, -kInf, 0)}, {F(kInf)}}, // infinity wins over NaN
        {"math/length", {F3(kNaN, 1, 0)}, {F(kNaN)}},
        {"math/length", {F4(-0.0, -0.0, -0.0, -0.0)}, {F(0.0)}},
        {"math/length", {F2(3e200, 4e200)}, {F(5e200)}, 1e186},    // no overflow
        {"math/length", {F2(3e-200, 4e-200)}, {F(5e-200)}, 1e-214}, // no underflow
        {"math/normalize", {F2(3, -4)}, {F2(0.6, -0.8), B(true)}, e},
        {"math/normalize", {F3(0, 0, -0.0)}, {F3(0, 0, 0), B(false)}},
        {"math/normalize", {F4(kInf, 1, 0, 0)}, {F4(0, 0, 0, 0), B(false)}},
        {"math/normalize", {F2(kNaN, 1)}, {F2(0, 0), B(false)}},
        {"math/dot", {F3(1, 2, 3), F3(4, -5, 6)}, {F(12)}},
        {"math/cross", {F3(1, 0, 0), F3(0, 1, 0)}, {F3(0, 0, 1)}},
        {"math/cross", {F3(1, 2, 3), F3(4, 5, 6)}, {F3(-3, 6, -3)}},
        {"math/rotate2D", {F2(2, 1), F(kPi / 2)}, {F2(-1, 2)}, e}, // counter-clockwise
        {"math/rotate3D", {F3(1, 2, 3), F4(0, 0, kHalf, kHalf)}, {F3(-2, 1, 3)}, e},
        {"math/transform", {F2(1, 2), M2({1, 2, 3, 4})}, {F2(7, 10)}}, // columns (1,2), (3,4)
        {"math/transform", {F3(1, 2, 3), M3({1, 0, 0, 0, 2, 0, 5, 6, 3})}, {F3(16, 22, 9)}},
        {"math/transform", {F4(1, 2, 3, 1), M4({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 20, 30, 1})}, {F4(11, 22, 33, 1)}},
        {"math/slerp", {F2(1, 0), F2(0, 3), F(0.5)}, {F2(2 * kHalf, 2 * kHalf)}, e},
        {"math/slerp", {F2(0, 1), F2(1, 0), F(1.0 / 3)}, {F2(0.5, 0.86602540378443864676)}, e},
        {"math/slerp", {F2(0, 0), F2(4, 0), F(0.25)}, {F2(1, 0)}, e},
        {"math/slerp", {F3(0, 0, 1), F3(3, 0, 0), F(0.5)}, {F3(2 * kHalf, 0, 2 * kHalf)}, e},
        {"math/slerp", {F3(0, 2, 0), F3(0, 4, 0), F(0.5)}, {F3(0, 3, 0)}, e},
        {"math/slerp", {F3(0, 2, 0), F3(0, -4, 0), F(1)}, {F3(0, -4, 0)}, e},

        {"math/transpose", {M2({1, 2, 3, 4})}, {M2({1, 3, 2, 4})}},
        {"math/transpose", {M3({1, 2, 3, 4, 5, 6, 7, 8, 9})}, {M3({1, 4, 7, 2, 5, 8, 3, 6, 9})}},
        {"math/determinant", {M2({1, 2, 3, 4})}, {F(-2)}},
        {"math/determinant", {M3({2, 0, 1, 1, 3, 0, 0, 1, 4})}, {F(25)}},
        {"math/determinant", {M4({2, 0, 0, 0, 0, 0, 3, 0, 0, 4, 0, 0, 7, 8, 9, 5})}, {F(-120)}},
        {"math/inverse", {M2({1, 2, 3, 4})}, {M2({-2, 1, 1.5, -0.5}), B(true)}},
        {"math/inverse", {M3({2, 0, 0, 0, 4, 0, 6, 8, 1})}, {M3({0.5, 0, 0, 0, 0.25, 0, -3, -2, 1}), B(true)}, e},
        {"math/inverse", {M4({2, 0, 0, 0, 0, 4, 0, 0, 0, 0, 1, 0, 2, 4, 6, 1})},
         {M4({0.5, 0, 0, 0, 0, 0.25, 0, 0, 0, 0, 1, 0, -1, -1, -6, 1}), B(true)}, e},
        {"math/inverse", {M2({1, 2, 2, 4})}, {M2({0, 0, 0, 0}), B(false)}},
        {"math/inverse", {M2({kNaN, 2, 2, 4})}, {M2({0, 0, 0, 0}), B(false)}},
        {"math/inverse", {M2({kInf, 0, 0, 1})}, {M2({0, 0, 0, 0}), B(false)}},
        {"math/matMul", {M2({1, 2, 3, 4}), M2({5, 6, 7, 8})}, {M2({23, 34, 31, 46})}},
        {"math/matMul", {M3({1, 2, 3, 4, 5, 6, 7, 8, 9}), identity3}, {M3({1, 2, 3, 4, 5, 6, 7, 8, 9})}},
        {"math/matCompose", {F3(1, 2, 3), F4(0, 0, kHalf, kHalf), F3(2, 3, 4)},
         {M4({0, 2, 0, 0, -3, 0, 0, 0, 0, 0, 4, 0, 1, 2, 3, 1})}, e},
        {"math/matDecompose", {M4({0, 2, 0, 0, -3, 0, 0, 0, 0, 0, 4, 0, 1, 2, 3, 1})},
         {F3(1, 2, 3), F4(0, 0, kHalf, kHalf), F3(2, 3, 4)}, e},
        {"math/matDecompose", {M4({-2, 0, 0, 0, 0, 3, 0, 0, 0, 0, 4, 0, 0, 0, 0, 1})}, // mirrored
         {F3(0, 0, 0), F4(0, 0, 0, 1), F3(-2, 3, 4)}, e},
        {"math/matDecompose", {M4({0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 4, 0, 5, 6, 7, 1})}, // a zero column
         {F3(5, 6, 7), F4(0, 0, 0, 1), F3(0, 3, 4)}, e},

        {"math/quatConjugate", {F4(1, -2, 3, 4)}, {F4(-1, 2, -3, 4)}},
        {"math/quatMul", {F4(1, 0, 0, 0), F4(0, 1, 0, 0)}, {F4(0, 0, 1, 0)}}, // i j = k
        {"math/quatMul", {F4(1, 2, 3, 4), F4(5, 6, 7, 8)}, {F4(24, 48, 48, -6)}},
        {"math/quatAngleBetween", {F4(0, 0, 0, 1), F4(0, 0, kHalf, kHalf)}, {F(kPi / 2)}, e},
        {"math/quatAngleBetween", {F4(0.6, 0, 0, 0.8), F4(0.6, 0, 0, 0.8)}, {F(0)}, 1e-7},
        {"math/quatFromAxisAngle", {F3(0, 1, 0), F(kPi / 2)}, {F4(0, kHalf, 0, kHalf)}, e},
        {"math/quatToAxisAngle", {F4(0, 0, -kHalf, kHalf)}, {F3(0, 0, -1), F(kPi / 2)}, e},
        {"math/quatToAxisAngle", {F4(0, 0, 0, -1)}, {F3(1, 0, 0), F(0)}},
        {"math/quatFromDirections", {F3(1, 0, 0), F3(0, 1, 0)}, {F4(0, 0, kHalf, kHalf)}, e},
        {"math/quatFromDirections", {F3(0, 0, 1), F3(0, 0, 1)}, {F4(0, 0, 0, 1)}},
        {"math/quatFromUpForward", {F3(0, 1, 0), F3(0, 0, 1)}, {F4(0, 0, 0, 1)}, e},
        {"math/quatFromUpForward", {F3(0, 1, 0), F3(1, 0, 0)}, {F4(0, kHalf, 0, kHalf)}, e}, // +Z to +X
        {"math/quatFromAngles", {F(kPi / 2), F(0), F(0), I(static_cast<int32_t>(AngleOrder::YXZ))}, {F4(kHalf, 0, 0, kHalf)}, e},
        // 90 degrees about X, then about the rotated Y (now +Z): qx * qy.
        {"math/quatFromAngles", {F(kPi / 2), F(kPi / 2), F(0), I(static_cast<int32_t>(AngleOrder::XYZ))}, {F4(0.5, 0.5, 0.5, 0.5)}, e},
        {"math/quatFromAngles", {F(kPi / 2), F(kPi / 2), F(0), I(static_cast<int32_t>(AngleOrder::YXZ))}, {F4(0.5, 0.5, -0.5, 0.5)}, e},
        {"math/quatSlerp", {F4(0, 0, 0, 1), F4(0, 0, kHalf, kHalf), F(1.0 / 3)},
         {F4(0, 0, 0.25881904510252076235, 0.96592582628906828675)}, e}, // 30 degrees
        {"math/quatSlerp", {F4(0, 0, 0, 1), F4(0, 0, -kHalf, -kHalf), F(1)}, {F4(0, 0, kHalf, kHalf)}, e}, // the shorter arc
        {"math/quatSlerp", {F4(0, 0, 0, 1), F4(0, 0, 0, 1), F(0.5)}, {F4(0, 0, 0, 1)}, e},

        {"math/combine2", {F(1), F(2)}, {F2(1, 2)}},
        {"math/combine3", {F(1), F(2), F(3)}, {F3(1, 2, 3)}},
        {"math/combine4", {F(1), F(2), F(3), F(4)}, {F4(1, 2, 3, 4)}},
        {"math/combine2x2", {F(1), F(2), F(3), F(4)}, {M2({1, 2, 3, 4})}},
        {"math/combine3x3", {F(1), F(2), F(3), F(4), F(5), F(6), F(7), F(8), F(9)}, {M3({1, 2, 3, 4, 5, 6, 7, 8, 9})}},
        {"math/combine4x4",
         {F(1), F(2), F(3), F(4), F(5), F(6), F(7), F(8), F(9), F(10), F(11), F(12), F(13), F(14), F(15), F(16)},
         {M4({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16})}},
        {"math/extract2", {F2(1, 2)}, {F(1), F(2)}},
        {"math/extract3", {F3(1, 2, 3)}, {F(1), F(2), F(3)}},
        {"math/extract4", {F4(1, 2, 3, 4)}, {F(1), F(2), F(3), F(4)}},
        {"math/extract2x2", {M2({1, 2, 3, 4})}, {F(1), F(2), F(3), F(4)}},
        {"math/extract3x3", {M3({1, 2, 3, 4, 5, 6, 7, 8, 9})}, {F(1), F(2), F(3), F(4), F(5), F(6), F(7), F(8), F(9)}},
        {"math/extract4x4",
         {M4({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16})},
         {F(1), F(2), F(3), F(4), F(5), F(6), F(7), F(8), F(9), F(10), F(11), F(12), F(13), F(14), F(15), F(16)}},

        {"math/not", {I(0)}, {I(-1)}},
        {"math/not", {B(true)}, {B(false)}},
        {"math/and", {I(12), I(10)}, {I(8)}},
        {"math/and", {B(true), B(false)}, {B(false)}},
        {"math/or", {I(12), I(10)}, {I(14)}},
        {"math/or", {B(true), B(false)}, {B(true)}},
        {"math/xor", {I(12), I(10)}, {I(6)}},
        {"math/xor", {B(true), B(true)}, {B(false)}},
        {"math/asr", {I(-8), I(1)}, {I(-4)}},
        {"math/asr", {I(-8), I(33)}, {I(-4)}}, // the low 5 bits
        {"math/asr", {I(-8), I(-1)}, {I(-1)}},
        {"math/lsl", {I(1), I(31)}, {I(kMin)}},
        {"math/lsl", {I(3), I(32)}, {I(3)}},
        {"math/clz", {I(1)}, {I(31)}},
        {"math/clz", {I(0)}, {I(32)}},
        {"math/clz", {I(-1)}, {I(0)}},
        {"math/ctz", {I(8)}, {I(3)}},
        {"math/ctz", {I(0)}, {I(32)}},
        {"math/popcnt", {I(-1)}, {I(32)}},
        {"math/popcnt", {I(kMin)}, {I(1)}},

        // sRGB red is oklch(62.796% 0.25768 29.234deg).
        {"math/rgbToOkLCh", {F(1), F(0), F(0)}, {F(0.6279553606), F(0.2576833077), F(0.5102275526)}, 1e-6},
        {"math/rgbToOkLCh", {F(-1), F(0), F(0)}, {F(-0.6279553606), F(0.2576833077), F(0.5102275526 - kPi)}, 1e-6}, // cbrt of negatives
        {"math/rgbToOkLCh", {F(kNaN), F(0), F(0)}, {F(kNaN), F(kNaN), F(kNaN)}},
        {"math/rgbFromOkLCh", {F(0.6279553606), F(0.2576833077), F(0.5102275526)}, {F(1), F(0), F(0)}, 1e-5},
        {"math/rgbFromOkLCh", {F(1), F(0), F(0)}, {F(1), F(1), F(1)}, 1e-6},

        {"ref/eq", {R(1), R(1)}, {B(true)}},
        {"ref/eq", {R(1), R(2)}, {B(false)}},
        {"ref/eq", {defaultValue(Type::Ref), defaultValue(Type::Ref)}, {B(true)}},

        {"type/boolToInt", {B(true)}, {I(1)}},
        {"type/boolToFloat", {B(true)}, {F(1)}},
        {"type/boolToFloat", {B(false)}, {F(0)}},
        {"type/intToBool", {I(-1)}, {B(true)}},
        {"type/intToBool", {I(0)}, {B(false)}},
        {"type/intToFloat", {I(kMin)}, {F(-2147483648.0)}},
        {"type/floatToBool", {F(0.1)}, {B(true)}},
        {"type/floatToBool", {F(-0.0)}, {B(false)}},
        {"type/floatToBool", {F(kNaN)}, {B(false)}},
        {"type/floatToInt", {F(1e20)}, {I(1661992960)}},
        {"type/floatToInt", {F(-1.9)}, {I(-1)}},
        {"type/floatToInt", {F(2147483648.0)}, {I(kMin)}},
        {"type/floatToInt", {F(-2147483649.0)}, {I(kMax)}},
        {"type/floatToInt", {F(4294967296.0)}, {I(0)}},
        {"type/floatToInt", {F(kNaN)}, {I(0)}},
        {"type/floatToInt", {F(-kInf)}, {I(0)}},
    };
    return table;
}

} // namespace

TEST_SUITE("interactivity.math") {

TEST_CASE("math.coverage: every math, type and ref operation has a row") {
    std::set<std::string> expected, tested;
    for (const OpDef& op : operationTable()) {
        if (isPure(op.code)) {
            expected.emplace(op.name);
        }
    }
    for (const Row& r : rows()) {
        tested.emplace(r.op);
    }
    tested.emplace("math/random"); // needs an Rng, not evalPure: test_evaluator.cpp value.random
    CHECK(expected.size() == 109); // 102 math, 6 type, 1 ref
    CHECK(tested == expected);
}

TEST_CASE("math.values") {
    for (const Row& r : rows()) {
        const OpDef* op = findOperation(r.op, {});
        REQUIRE_MESSAGE(op != nullptr, r.op);
        std::string call = r.op;
        for (const Value& v : r.in) {
            call += " " + text(v);
        }
        CAPTURE(call);
        REQUIRE(r.out.size() == op->outputs.size());
        const std::vector<Value> out = evaluate(op->code, r.in, r.out.size());
        for (size_t i = 0; i < out.size(); ++i) {
            CHECK_MESSAGE(same(out[i], r.out[i], r.tolerance), "output " << i << ": " << text(out[i]) << ", expected " << text(r.out[i]));
        }
    }
}

TEST_CASE("math.values: random inputs keep the identities of quaternions and matrices") {
    Rng rng(7);
    const auto real = [&] { return rng.next01() * 4.0 - 2.0; };
    for (int n = 0; n < 200; ++n) {
        const Value q = evaluate(OpCode::MathNormalize, {F4(real(), real(), real(), real())}, 2)[0];
        const Value v = F3(real(), real(), real());
        const Value t = F3(real(), real(), real());
        const Value s = F3(0.5 + rng.next01(), 0.5 + rng.next01(), 0.5 + rng.next01());
        const Value m = evaluate(OpCode::MathMatCompose, {t, q, s}, 1)[0];
        // matDecompose is the inverse of matCompose; q and -q are the same rotation.
        const std::vector<Value> trs = evaluate(OpCode::MathMatDecompose, {m}, 3);
        CHECK(same(trs[0], t, 1e-12));
        CHECK(same(trs[2], s, 1e-12));
        const Value minus = evaluate(OpCode::MathNeg, {q}, 1)[0];
        CHECK((same(trs[1], q, 1e-12) || same(trs[1], minus, 1e-12)));
        // inverse(m) * m = 1
        const Value inverse = evaluate(OpCode::MathInverse, {m}, 2)[0];
        CHECK(same(evaluate(OpCode::MathMatMul, {inverse, m}, 1)[0], M4({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}), 1e-11));
        // rotate3D agrees with the matrix of the same quaternion.
        const Value rotation = evaluate(OpCode::MathMatCompose, {F3(0, 0, 0), q, F3(1, 1, 1)}, 1)[0];
        const Value byMatrix = evaluate(OpCode::MathTransform, {F4(v.f[0], v.f[1], v.f[2], 0), rotation}, 1)[0];
        const Value byQuaternion = evaluate(OpCode::MathRotate3D, {v, q}, 1)[0];
        CHECK(same(byQuaternion, F3(byMatrix.f[0], byMatrix.f[1], byMatrix.f[2]), 1e-12));
        // quatFromDirections takes a to b, for the nearly opposite and nearly equal ones too.
        const Value a = evaluate(OpCode::MathNormalize, {v}, 2)[0];
        const double offset = n % 4 == 0 ? 1.0 : n % 4 == 1 ? 1e-3 : n % 4 == 2 ? 1e-6 : 1e-9;
        const double side = n % 8 < 4 ? 1.0 : -1.0;
        const Value b = evaluate(OpCode::MathNormalize,
                                 {F3(side * a.f[0] + offset * real(), side * a.f[1] + offset * real(), side * a.f[2] + offset * real())}, 2)[0];
        const Value turn = evaluate(OpCode::MathQuatFromDirections, {a, b}, 1)[0];
        CHECK(same(evaluate(OpCode::MathLength, {turn}, 1)[0], F(1), 1e-12));
        CHECK(same(evaluate(OpCode::MathRotate3D, {a, turn}, 1)[0], b, 1e-7));
        // slerp ends at its inputs.
        CHECK(same(evaluate(OpCode::MathSlerp, {v, t, F(1)}, 1)[0], t, 1e-7));
        CHECK(same(evaluate(OpCode::MathSlerp, {v, t, F(0)}, 1)[0], v, 1e-12));
        // axis and angle there and back.
        const std::vector<Value> axisAngle = evaluate(OpCode::MathQuatToAxisAngle, {q}, 2);
        CHECK(same(evaluate(OpCode::MathQuatFromAxisAngle, axisAngle, 1)[0], q, 1e-7));
    }
}

TEST_CASE("math.values: quatFromUpForward with colinear directions") {
    // The side axis is implementation-defined; forward is not.
    for (const Value& forward : {F3(0, 0, 1), F3(0, 1, 0), F3(1, 0, 0), F3(0, 0, -1), F3(0.6, 0, -0.8)}) {
        for (const double sign : {1.0, -1.0}) {
            const Value up = F3(sign * forward.f[0], sign * forward.f[1], sign * forward.f[2]);
            CAPTURE(text(up));
            CAPTURE(text(forward));
            const Value q = evaluate(OpCode::MathQuatFromUpForward, {up, forward}, 1)[0];
            CHECK(same(evaluate(OpCode::MathLength, {q}, 1)[0], F(1), 1e-12));
            CHECK(same(evaluate(OpCode::MathRotate3D, {F3(0, 0, 1), q}, 1)[0], forward, 1e-12));
        }
    }
}

TEST_CASE("math.overloads: component-wise operations equal the scalar form in every component") {
    // Bit-exact, so a vectorised loop that changes a NaN or a signed zero fails.
    const double samples[] = {0.0, -0.0, 1.0, -1.0, 0.5, -2.75, 3.25, 1e300, kInf, -kInf, kNaN, 0.1, 7.0, -0.3, 2.5, 1e-310};
    size_t tested = 0;
    for (const OpDef& op : operationTable()) {
        if (op.code < OpCode::MathAbs || op.code > OpCode::MathPow || op.outputs[0].types == typeBit(Type::Bool) ||
            op.code == OpCode::MathSelect || op.code == OpCode::MathSwitch || op.code == OpCode::MathRandom) {
            continue;
        }
        CAPTURE(op.name);
        ++tested;
        uint32_t overloads = 0;
        for (uint32_t n = 0; n < overloadCount(op); ++n) {
            const Type t = overloadType(op.outputs[0], n);
            if (floatCount(t) < 2) {
                continue;
            }
            ++overloads;
            CAPTURE(typeName(t));
            for (size_t shift = 0; shift < 16; ++shift) {
                std::vector<Value> in(op.inputs.size(), defaultValue(t));
                for (size_t k = 0; k < in.size(); ++k) {
                    for (uint32_t c = 0; c < floatCount(t); ++c) {
                        in[k].f[c] = samples[(c + shift * (k + 1) + k) % 16];
                    }
                }
                const Value whole = evaluate(op.code, in, 1)[0];
                REQUIRE(whole.type == t);
                for (uint32_t c = 0; c < floatCount(t); ++c) {
                    std::vector<Value> scalar;
                    for (const Value& v : in) {
                        scalar.push_back(F(v.f[c]));
                    }
                    const Value one = evaluate(op.code, scalar, 1)[0];
                    CHECK_MESSAGE(same(one.f[0], whole.f[c], 0.0), "component " << c << ": " << one.f[0] << ", " << whole.f[c]);
                }
            }
        }
        CHECK(overloads == (op.code <= OpCode::MathMix ? 6 : 3)); // floatN | floatNxN; from math/smoothStep on floatN only
    }
    CHECK(tested == 41); // 19 arithmetic, 22 angle / trigonometry / exponential
}

} // TEST_SUITE
