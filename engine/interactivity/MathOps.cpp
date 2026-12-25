// The pure operations of KHR_interactivity (plan F16 Task 2): "Math Operations", "Reference Operations", "Type
// Conversion Operations". Values are double precision; matrices are column-major. Where C++ and the specification
// (= ECMAScript) differ, the difference is named at the operation.
#include "interactivity/Evaluator.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>

namespace eng::interactivity {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

// "Close to one" of the slerp, quatToAxisAngle and quatFromDirections steps: 1 - |cos| below it. The angle is then below
// 1.5e-5 rad, where a linear interpolation differs from the arc by less than 1e-10.
constexpr double kNearOne = 1e-10;
// Shorter vectors have no usable direction.
constexpr double kNearZero = 1e-12;

struct V3 {
    double x, y, z;
};
struct Q {
    double x, y, z, w;
};

V3 v3(const Value& v) {
    return {v.f[0], v.f[1], v.f[2]};
}
Q quat(const Value& v) {
    return {v.f[0], v.f[1], v.f[2], v.f[3]};
}
V3 operator+(V3 a, V3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
V3 operator*(V3 a, double s) {
    return {a.x * s, a.y * s, a.z * s};
}
double dot(V3 a, V3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
V3 cross(V3 a, V3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// IEEE 754 hypot: +inf when a component is infinite (also next to a NaN); no overflow for large components.
double length(const double* f, uint32_t n) {
    double largest = 0.0;
    bool nan = false;
    for (uint32_t i = 0; i < n; ++i) {
        if (std::isinf(f[i])) {
            return kInf;
        }
        nan = nan || std::isnan(f[i]);
        largest = std::max(largest, std::fabs(f[i])); // a NaN is not larger
    }
    if (nan) {
        return kNaN;
    }
    if (largest == 0.0) {
        return 0.0;
    }
    const int e = std::ilogb(largest);
    double sum = 0.0;
    for (uint32_t i = 0; i < n; ++i) {
        const double s = std::scalbn(f[i], -e); // a power of two: exact
        sum += s * s;
    }
    return std::scalbn(std::sqrt(sum), e);
}
double length(V3 a) {
    const double f[3] = {a.x, a.y, a.z};
    return length(f, 3);
}
V3 normalized(V3 a) {
    const double l = length(a);
    return {a.x / l, a.y / l, a.z / l};
}
// A unit vector perpendicular to a: the cross product with the axis a is least aligned to.
V3 perpendicular(V3 a) {
    const double x = std::fabs(a.x), y = std::fabs(a.y), z = std::fabs(a.z);
    const V3 axis = x <= y && x <= z ? V3{1, 0, 0} : y <= z ? V3{0, 1, 0} : V3{0, 0, 1};
    return normalized(cross(a, axis));
}

// acos of a dot product of unit vectors: the rounding error above 1 is dropped, a real excess stays NaN.
double acosUnit(double d) {
    return std::acos(std::fabs(d) > 1.0 && std::fabs(d) <= 1.0 + 1e-12 ? std::copysign(1.0, d) : d);
}

// math/min, math/max: NaN when an input is NaN, -0 < +0 (std::fmin / std::min do neither).
double minimum(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) {
        return kNaN;
    }
    return a == b ? (std::signbit(a) ? a : b) : (a < b ? a : b);
}
double maximum(double a, double b) {
    if (std::isnan(a) || std::isnan(b)) {
        return kNaN;
    }
    return a == b ? (std::signbit(a) ? b : a) : (a > b ? a : b);
}
double saturate(double a) {
    return minimum(maximum(a, 0.0), 1.0);
}

// ECMAScript `a ** b`: C++ gives 1 for pow(1, NaN), pow(1, inf) and pow(-1, inf).
double power(double a, double b) {
    if (std::isnan(b) || (std::fabs(a) == 1.0 && std::isinf(b))) {
        return kNaN;
    }
    return std::pow(a, b);
}

// ECMAScript ToInt32: modulo 2^32.
int32_t toInt32(double a) {
    if (!std::isfinite(a)) {
        return 0;
    }
    double m = std::fmod(std::trunc(a), 4294967296.0);
    if (m < 0.0) {
        m += 4294967296.0;
    }
    return static_cast<int32_t>(static_cast<uint32_t>(m));
}

double unary(OpCode op, double a) {
    using enum OpCode;
    switch (op) {
    case MathAbs: return std::fabs(a);
    case MathSign: return a > 0.0 ? 1.0 : a < 0.0 ? -1.0 : a; // +-0 and NaN unchanged
    case MathTrunc: return std::trunc(a);
    case MathFloor: return std::floor(a);
    case MathCeil: return std::ceil(a);
    case MathRound: return std::round(a); // halves away from zero; floor(a + 0.5) is wrong for 0.49999999999999994
    case MathFract: return a - std::floor(a);
    case MathNeg: return -a;
    case MathSaturate: return saturate(a);
    case MathRad: return a * std::numbers::pi / 180.0;
    case MathDeg: return a * 180.0 / std::numbers::pi;
    case MathSin: return std::sin(a);
    case MathCos: return std::cos(a);
    case MathTan: return std::tan(a);
    case MathAsin: return std::asin(a);
    case MathAcos: return std::acos(a);
    case MathAtan: return std::atan(a);
    case MathSinh: return std::sinh(a);
    case MathCosh: return std::cosh(a);
    case MathTanh: return std::tanh(a);
    case MathAsinh: return std::asinh(a);
    case MathAcosh: return std::acosh(a);
    case MathAtanh: return std::atanh(a);
    case MathExp: return std::exp(a);
    case MathLog: return std::log(a);
    case MathLog2: return std::log2(a);
    case MathLog10: return std::log10(a);
    case MathSqrt: return std::sqrt(a);
    case MathCbrt: return std::cbrt(a);
    default: return kNaN;
    }
}

double binary(OpCode op, double a, double b) {
    using enum OpCode;
    switch (op) {
    case MathAdd: return a + b;
    case MathSub: return a - b;
    case MathMul: return a * b;
    case MathDiv: return a / b;
    case MathRem: return std::fmod(a, b);
    case MathMin: return minimum(a, b);
    case MathMax: return maximum(a, b);
    case MathAtan2: return std::atan2(a, b);
    case MathPow: return power(a, b);
    default: return kNaN;
    }
}

double ternary(OpCode op, double a, double b, double c) {
    using enum OpCode;
    switch (op) {
    case MathClamp: return minimum(maximum(a, minimum(b, c)), maximum(b, c));
    case MathMix: return (1.0 - c) * a + c * b;
    case MathSmoothStep: {
        const double t = saturate((c - minimum(a, b)) / std::fabs(b - a));
        return t * t * (3.0 - 2.0 * t);
    }
    default: return kNaN;
    }
}

// Two's complement wrap-around: signed overflow is undefined in C++, unsigned is not.
int32_t wrap(uint32_t u) {
    return static_cast<int32_t>(u);
}

int32_t integerOp(OpCode op, Inputs in) {
    using enum OpCode;
    const int32_t a = in[0].i;
    const int32_t b = in.size() > 1 ? in[1].i : 0;
    const uint32_t ua = static_cast<uint32_t>(a);
    const uint32_t ub = static_cast<uint32_t>(b);
    switch (op) {
    case MathAbs: return a < 0 ? wrap(0u - ua) : a;
    case MathSign: return (a > 0) - (a < 0);
    case MathNeg: return wrap(0u - ua);
    case MathAdd: return wrap(ua + ub);
    case MathSub: return wrap(ua - ub);
    case MathMul: return wrap(ua * ub);
    case MathDiv: return b == 0 ? 0 : b == -1 ? wrap(0u - ua) : a / b; // INT_MIN / -1 traps
    case MathRem: return b == 0 || b == -1 ? 0 : a % b;
    case MathMin: return std::min(a, b);
    case MathMax: return std::max(a, b);
    case MathClamp: {
        const int32_t c = in[2].i;
        return std::min(std::max(a, std::min(b, c)), std::max(b, c));
    }
    case MathNot: return ~a;
    case MathAnd: return a & b;
    case MathOr: return a | b;
    case MathXor: return a ^ b;
    case MathAsr: return a >> (ub & 31u);
    case MathLsl: return wrap(ua << (ub & 31u));
    case MathClz: return std::countl_zero(ua);
    case MathCtz: return std::countr_zero(ua);
    case MathPopcnt: return std::popcount(ua);
    default: return 0;
    }
}

bool equal(const Value& a, const Value& b) {
    switch (a.type) {
    case Type::Bool: return a.b == b.b;
    case Type::Int: return a.i == b.i;
    case Type::Ref: return a.ref == b.ref;
    default: return std::equal(a.f.begin(), a.f.begin() + floatCount(a.type), b.f.begin()); // NaN != NaN, -0 == +0
    }
}

template <class T>
bool compare(OpCode op, T a, T b) {
    using enum OpCode;
    switch (op) {
    case MathLt: return a < b;
    case MathLe: return a <= b;
    case MathGt: return a > b;
    case MathGe: return a >= b;
    default: return false;
    }
}

// --- matrices: n x n, column-major -------------------------------------------------------------------------------

using Matrix = std::array<double, 16>;

// The determinant of the matrix without row r and column c.
double minorOf(const Matrix& m, uint32_t n, uint32_t r, uint32_t c) {
    std::array<double, 9> s{}; // column-major (n - 1) x (n - 1)
    uint32_t k = 0;
    for (uint32_t col = 0; col < n; ++col) {
        for (uint32_t row = 0; row < n; ++row) {
            if (col != c && row != r) {
                s[k++] = m[col * n + row];
            }
        }
    }
    switch (n) {
    case 2: return s[0];
    case 3: return s[0] * s[3] - s[2] * s[1];
    default:
        return s[0] * (s[4] * s[8] - s[7] * s[5]) - s[3] * (s[1] * s[8] - s[7] * s[2]) + s[6] * (s[1] * s[5] - s[4] * s[2]);
    }
}
double cofactor(const Matrix& m, uint32_t n, uint32_t r, uint32_t c) {
    const double d = minorOf(m, n, r, c);
    return (r + c) % 2 ? -d : d;
}
double determinant(const Matrix& m, uint32_t n) {
    double d = 0.0;
    for (uint32_t r = 0; r < n; ++r) {
        d += m[r] * cofactor(m, n, r, 0);
    }
    return d;
}

// The unit quaternion of a rotation matrix with columns s, t, r (Shepperd: divides by the largest component).
Q quatFromColumns(V3 s, V3 t, V3 r) {
    const double trace = s.x + t.y + r.z;
    Q q{};
    if (trace > 0.0) {
        const double k = std::sqrt(trace + 1.0) * 2.0;
        q = {(t.z - r.y) / k, (r.x - s.z) / k, (s.y - t.x) / k, 0.25 * k};
    } else if (s.x > t.y && s.x > r.z) {
        const double k = std::sqrt(1.0 + s.x - t.y - r.z) * 2.0;
        q = {0.25 * k, (s.y + t.x) / k, (r.x + s.z) / k, (t.z - r.y) / k};
    } else if (t.y > r.z) {
        const double k = std::sqrt(1.0 + t.y - s.x - r.z) * 2.0;
        q = {(s.y + t.x) / k, 0.25 * k, (t.z + r.y) / k, (r.x - s.z) / k};
    } else {
        const double k = std::sqrt(1.0 + r.z - s.x - t.y) * 2.0;
        q = {(r.x + s.z) / k, (t.z + r.y) / k, 0.25 * k, (s.y - t.x) / k};
    }
    const double f[4] = {q.x, q.y, q.z, q.w};
    const double l = length(f, 4);
    return {q.x / l, q.y / l, q.z / l, q.w / l};
}

Q quatMul(Q a, Q b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z,
            a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
Q axisAngle(V3 axis, double angle) {
    const double s = std::sin(0.5 * angle);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(0.5 * angle)};
}
V3 rotate(V3 a, Q q) {
    const V3 r{q.x, q.y, q.z};
    const V3 ra = cross(r, a);
    return a + (cross(r, ra) + ra * q.w) * 2.0;
}

// --- output helpers -----------------------------------------------------------------------------------------------

// As defaultValue(t), but in place and without the components, which the caller writes.
Value& reset(Value& v, Type t) {
    v.type = t;
    v.i = 0;
    v.b = false;
    v.ref = {};
    return v;
}
void setBool(Value& v, bool b) {
    reset(v, Type::Bool);
    v.b = b;
}
void setInt(Value& v, int32_t i) {
    reset(v, Type::Int);
    v.i = i;
}
void setFloat(Value& v, double f) {
    reset(v, Type::Float);
    v.f[0] = f;
}
void setV3(Value& v, V3 a) {
    reset(v, Type::Float3);
    v.f[0] = a.x, v.f[1] = a.y, v.f[2] = a.z;
}
void setQuat(Value& v, Q q) {
    reset(v, Type::Float4);
    v.f[0] = q.x, v.f[1] = q.y, v.f[2] = q.z, v.f[3] = q.w;
}

// (1 - c) * a + c * b, per component.
Value lerp(const Value& a, const Value& b, double c) {
    Value v = defaultValue(a.type);
    for (uint32_t i = 0; i < floatCount(a.type); ++i) {
        v.f[i] = (1.0 - c) * a.f[i] + c * b.f[i];
    }
    return v;
}

// math/slerp: the direction moves on the arc, the length linearly.
Value vectorSlerp(const Value& a, const Value& b, double c) {
    const uint32_t n = floatCount(a.type);
    const double la = length(a.f.data(), n);
    const double lb = length(b.f.data(), n);
    if (la < kNearZero || lb < kNearZero) {
        return lerp(a, b, c);
    }
    const double l = (1.0 - c) * la + c * lb;
    Value v = defaultValue(a.type);
    if (n == 2) {
        const double ax = a.f[0] / la, ay = a.f[1] / la, bx = b.f[0] / lb, by = b.f[1] / lb;
        double angle = acosUnit(ax * bx + ay * by);
        if (ax * by - ay * bx < 0.0) {
            angle = -angle;
        }
        const double cs = std::cos(c * angle), sn = std::sin(c * angle);
        v.f[0] = (ax * cs - ay * sn) * l;
        v.f[1] = (ax * sn + ay * cs) * l;
        return v;
    }
    const V3 an{a.f[0] / la, a.f[1] / la, a.f[2] / la};
    const V3 bn{b.f[0] / lb, b.f[1] / lb, b.f[2] / lb};
    const double d = dot(an, bn);
    if (1.0 - d < kNearOne) {
        return lerp(a, b, c);
    }
    const V3 axis = 1.0 + d < kNearOne ? perpendicular(an) : normalized(cross(an, bn));
    setV3(v, rotate(an, axisAngle(axis, c * acosUnit(d))) * l);
    return v;
}

void decompose(const Value& a, std::span<Value> out) {
    const Matrix& m = a.f;
    setV3(out[0], {m[12], m[13], m[14]});
    V3 x{m[0], m[1], m[2]}, y{m[4], m[5], m[6]}, z{m[8], m[9], m[10]};
    V3 s{length(x), length(y), length(z)};
    setQuat(out[1], {0, 0, 0, 1});
    const auto usable = [](double l) { return std::isfinite(l) && l != 0.0; };
    if (usable(s.x) && usable(s.y) && usable(s.z)) {
        x = {x.x / s.x, x.y / s.x, x.z / s.x};
        y = {y.x / s.y, y.y / s.y, y.z / s.y};
        z = {z.x / s.z, z.y / s.z, z.z / s.z};
        if (dot(x, cross(y, z)) < 0.0) { // a mirrored basis: the first option of the specification
            s.x = -s.x;
            x = x * -1.0;
        }
        setQuat(out[1], quatFromColumns(x, y, z));
    }
    setV3(out[2], s);
}

Q quatFromDirections(V3 a, V3 b) {
    const double c = dot(a, b);
    if (1.0 - c < 1e-15) {
        return {0, 0, 0, 1};
    }
    if (1.0 + c < 1e-15) {
        const V3 r = perpendicular(a);
        return {r.x, r.y, r.z, 0};
    }
    const V3 r = normalized(cross(a, b)) * std::sqrt(0.5 - 0.5 * c);
    return {r.x, r.y, r.z, std::sqrt(0.5 + 0.5 * c)};
}

Q quatFromUpForward(V3 up, V3 forward) {
    const V3 side = cross(up, forward);
    const V3 s = length(side) < 1e-9 ? perpendicular(forward) : normalized(side);
    return quatFromColumns(s, cross(forward, s), forward);
}

// Intrinsic Tait-Bryan angles: "yxz" is Y, then the rotated X, then the rotated Z = qy * qx * qz.
Q quatFromAngles(double x, double y, double z, AngleOrder order) {
    const Q qx = axisAngle({1, 0, 0}, x), qy = axisAngle({0, 1, 0}, y), qz = axisAngle({0, 0, 1}, z);
    switch (order) {
    case AngleOrder::XYZ: return quatMul(quatMul(qx, qy), qz);
    case AngleOrder::XZY: return quatMul(quatMul(qx, qz), qy);
    case AngleOrder::YZX: return quatMul(quatMul(qy, qz), qx);
    case AngleOrder::ZXY: return quatMul(quatMul(qz, qx), qy);
    case AngleOrder::ZYX: return quatMul(quatMul(qz, qy), qx);
    case AngleOrder::YXZ: break;
    }
    return quatMul(quatMul(qy, qx), qz);
}

Q quatSlerp(Q a, Q b, double c) {
    double d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < 0.0) {
        d = -d;
        b = {-b.x, -b.y, -b.z, -b.w};
    }
    double ka = 1.0 - c;
    double kb = c;
    if (!(std::fabs(1.0 - d) < kNearOne)) {
        const double angle = std::acos(d);
        ka = std::sin(angle * (1.0 - c)) / std::sin(angle);
        kb = std::sin(angle * c) / std::sin(angle);
    }
    return {a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb};
}

// OkLab constants of the specification text.
void rgbToOkLCh(Inputs in, std::span<Value> out) {
    const double r = in[0].f[0], g = in[1].f[0], b = in[2].f[0];
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double labA = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double labB = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    setFloat(out[0], 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s);
    setFloat(out[1], std::sqrt(labA * labA + labB * labB));
    setFloat(out[2], std::atan2(labB, labA));
}
void rgbFromOkLCh(Inputs in, std::span<Value> out) {
    const double l = in[0].f[0];
    const double a = in[1].f[0] * std::cos(in[2].f[0]);
    const double b = in[1].f[0] * std::sin(in[2].f[0]);
    const auto cube = [](double v) { return v * v * v; };
    const double lc = cube(l + 0.3963377774 * a + 0.2158037573 * b);
    const double mc = cube(l - 0.1055613458 * a - 0.0638541728 * b);
    const double sc = cube(l - 0.0894841775 * a - 1.2914855480 * b);
    setFloat(out[0], 4.0767416621 * lc - 3.3077115913 * mc + 0.2309699292 * sc);
    setFloat(out[1], -1.2684380046 * lc + 2.6097574011 * mc - 0.3413193965 * sc);
    setFloat(out[2], -0.0041960863 * lc - 0.7034186147 * mc + 1.7076147010 * sc);
}

} // namespace

void evalPure(OpCode op, std::span<const Value> in, std::span<Value> out) {
    std::vector<const Value*> pointers;
    for (const Value& v : in) {
        pointers.push_back(&v);
    }
    evalPure(op, Inputs(pointers), out);
}

void evalPure(OpCode op, Inputs in, std::span<Value> out) {
    using enum OpCode;
    switch (op) {
    case MathE: setFloat(out[0], std::numbers::e); break;
    case MathPi: setFloat(out[0], std::numbers::pi); break;
    case MathTau: setFloat(out[0], 2.0 * std::numbers::pi); break;
    case MathInf: setFloat(out[0], kInf); break;
    case MathNaN: setFloat(out[0], kNaN); break;

    // Component-wise, or an int.
    case MathAbs: case MathSign: case MathTrunc: case MathFloor: case MathCeil: case MathRound: case MathFract: case MathNeg:
    case MathSaturate: case MathRad: case MathDeg: case MathSin: case MathCos: case MathTan: case MathAsin: case MathAcos:
    case MathAtan: case MathSinh: case MathCosh: case MathTanh: case MathAsinh: case MathAcosh: case MathAtanh: case MathExp:
    case MathLog: case MathLog2: case MathLog10: case MathSqrt: case MathCbrt:
    case MathAdd: case MathSub: case MathMul: case MathDiv: case MathRem: case MathMin: case MathMax: case MathAtan2: case MathPow:
    case MathClamp: case MathMix: case MathSmoothStep: {
        if (in[0].type == Type::Int) {
            setInt(out[0], integerOp(op, in));
            break;
        }
        Value& v = reset(out[0], in[0].type);
        for (uint32_t i = 0; i < floatCount(v.type); ++i) {
            v.f[i] = in.size() == 1   ? unary(op, in[0].f[i])
                     : in.size() == 2 ? binary(op, in[0].f[i], in[1].f[i])
                                      : ternary(op, in[0].f[i], in[1].f[i], in[2].f[i]);
        }
        break;
    }

    case MathEq:
    case RefEq: setBool(out[0], equal(in[0], in[1])); break;
    case MathLt: case MathLe: case MathGt: case MathGe:
        setBool(out[0], in[0].type == Type::Int ? compare(op, in[0].i, in[1].i) : compare(op, in[0].f[0], in[1].f[0]));
        break;
    case MathIsNaN: setBool(out[0], std::isnan(in[0].f[0])); break;
    case MathIsInf: setBool(out[0], std::isinf(in[0].f[0])); break;
    case MathSelect: out[0] = in[0].b ? in[1] : in[2]; break;
    case MathSwitch: { // selection, default, then (case, value) pairs
        size_t chosen = 1;
        for (size_t i = 2; i + 1 < in.size(); i += 2) {
            if (in[i].i == in[0].i) {
                chosen = i + 1;
                break;
            }
        }
        out[0] = in[chosen];
        break;
    }

    case MathLength: setFloat(out[0], length(in[0].f.data(), floatCount(in[0].type))); break;
    case MathNormalize: {
        const uint32_t n = floatCount(in[0].type);
        const double l = length(in[0].f.data(), n);
        const bool valid = l > 0.0 && std::isfinite(l);
        Value v;
        v.type = in[0].type;
        for (uint32_t i = 0; i < n; ++i) {
            v.f[i] = valid ? in[0].f[i] / l : 0.0;
        }
        out[0] = v;
        setBool(out[1], valid);
        break;
    }
    case MathDot: {
        double d = in[0].f[0] * in[1].f[0];
        for (uint32_t i = 1; i < floatCount(in[0].type); ++i) {
            d += in[0].f[i] * in[1].f[i];
        }
        setFloat(out[0], d);
        break;
    }
    case MathCross: setV3(out[0], cross(v3(in[0]), v3(in[1]))); break;
    case MathRotate2D: {
        const double x = in[0].f[0], y = in[0].f[1], c = std::cos(in[1].f[0]), s = std::sin(in[1].f[0]);
        Value v = defaultValue(Type::Float2);
        v.f[0] = x * c - y * s;
        v.f[1] = x * s + y * c;
        out[0] = v;
        break;
    }
    case MathRotate3D: setV3(out[0], rotate(v3(in[0]), quat(in[1]))); break;
    case MathTransform: {
        const uint32_t n = floatCount(in[0].type);
        Value v = defaultValue(in[0].type);
        for (uint32_t r = 0; r < n; ++r) {
            double sum = in[1].f[r] * in[0].f[0];
            for (uint32_t c = 1; c < n; ++c) {
                sum += in[1].f[c * n + r] * in[0].f[c];
            }
            v.f[r] = sum;
        }
        out[0] = v;
        break;
    }
    case MathSlerp: out[0] = vectorSlerp(in[0], in[1], in[2].f[0]); break;

    case MathTranspose: {
        const uint32_t n = matrixSize(in[0].type);
        Value v = defaultValue(in[0].type);
        for (uint32_t c = 0; c < n; ++c) {
            for (uint32_t r = 0; r < n; ++r) {
                v.f[c * n + r] = in[0].f[r * n + c];
            }
        }
        out[0] = v;
        break;
    }
    case MathDeterminant: setFloat(out[0], determinant(in[0].f, matrixSize(in[0].type))); break;
    case MathInverse: {
        const uint32_t n = matrixSize(in[0].type);
        const double d = determinant(in[0].f, n);
        const bool valid = std::isfinite(d) && d != 0.0;
        Value v;
        v.type = in[0].type;
        for (uint32_t c = 0; valid && c < n; ++c) {
            for (uint32_t r = 0; r < n; ++r) {
                v.f[c * n + r] = cofactor(in[0].f, n, c, r) / d; // the transposed cofactors
            }
        }
        out[0] = v;
        setBool(out[1], valid);
        break;
    }
    case MathMatMul: {
        const uint32_t n = matrixSize(in[0].type);
        Value v = defaultValue(in[0].type);
        for (uint32_t c = 0; c < n; ++c) {
            for (uint32_t r = 0; r < n; ++r) {
                double sum = in[0].f[r] * in[1].f[c * n];
                for (uint32_t k = 1; k < n; ++k) {
                    sum += in[0].f[k * n + r] * in[1].f[c * n + k];
                }
                v.f[c * n + r] = sum;
            }
        }
        out[0] = v;
        break;
    }
    case MathMatCompose: {
        const V3 t = v3(in[0]);
        const Q q = quat(in[1]);
        const V3 s = v3(in[2]);
        Value v;
        v.type = Type::Float4x4;
        v.f = {s.x * (1.0 - 2.0 * (q.y * q.y + q.z * q.z)), s.x * (2.0 * (q.x * q.y + q.z * q.w)),
               s.x * (2.0 * (q.x * q.z - q.y * q.w)), 0.0,
               s.y * (2.0 * (q.x * q.y - q.z * q.w)), s.y * (1.0 - 2.0 * (q.x * q.x + q.z * q.z)),
               s.y * (2.0 * (q.y * q.z + q.x * q.w)), 0.0,
               s.z * (2.0 * (q.x * q.z + q.y * q.w)), s.z * (2.0 * (q.y * q.z - q.x * q.w)),
               s.z * (1.0 - 2.0 * (q.x * q.x + q.y * q.y)), 0.0,
               t.x, t.y, t.z, 1.0};
        out[0] = v;
        break;
    }
    case MathMatDecompose: decompose(in[0], out); break;

    case MathQuatConjugate: {
        const Q q = quat(in[0]);
        setQuat(out[0], {-q.x, -q.y, -q.z, q.w});
        break;
    }
    case MathQuatMul: setQuat(out[0], quatMul(quat(in[0]), quat(in[1]))); break;
    case MathQuatAngleBetween: {
        const Q a = quat(in[0]), b = quat(in[1]);
        setFloat(out[0], 2.0 * acosUnit(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w));
        break;
    }
    case MathQuatFromAxisAngle: setQuat(out[0], axisAngle(v3(in[0]), in[1].f[0])); break;
    case MathQuatToAxisAngle: {
        const Q q = quat(in[0]);
        if (std::fabs(1.0 - std::fabs(q.w)) < kNearOne) {
            setV3(out[0], {1, 0, 0});
            setFloat(out[1], 0.0);
        } else {
            const double s = std::sqrt(1.0 - q.w * q.w);
            setV3(out[0], {q.x / s, q.y / s, q.z / s});
            setFloat(out[1], 2.0 * std::acos(q.w));
        }
        break;
    }
    case MathQuatFromDirections: setQuat(out[0], quatFromDirections(v3(in[0]), v3(in[1]))); break;
    case MathQuatFromUpForward: setQuat(out[0], quatFromUpForward(v3(in[0]), v3(in[1]))); break;
    case MathQuatFromAngles:
        setQuat(out[0], quatFromAngles(in[0].f[0], in[1].f[0], in[2].f[0], static_cast<AngleOrder>(in[3].i)));
        break;
    case MathQuatSlerp: setQuat(out[0], quatSlerp(quat(in[0]), quat(in[1]), in[2].f[0])); break;

    // Component a / 0 is the first column's first row: the storage order.
    case MathCombine2: case MathCombine3: case MathCombine4: case MathCombine2x2: case MathCombine3x3: case MathCombine4x4: {
        Value v;
        v.type = op == MathCombine2     ? Type::Float2
                 : op == MathCombine3   ? Type::Float3
                 : op == MathCombine4   ? Type::Float4
                 : op == MathCombine2x2 ? Type::Float2x2
                 : op == MathCombine3x3 ? Type::Float3x3
                                        : Type::Float4x4;
        for (size_t i = 0; i < in.size(); ++i) {
            v.f[i] = in[i].f[0];
        }
        out[0] = v;
        break;
    }
    case MathExtract2: case MathExtract3: case MathExtract4: case MathExtract2x2: case MathExtract3x3: case MathExtract4x4:
        for (size_t i = 0; i < out.size(); ++i) {
            setFloat(out[i], in[0].f[i]);
        }
        break;

    case MathNot: case MathAnd: case MathOr: case MathXor:
        if (in[0].type == Type::Bool) {
            const bool a = in[0].b;
            const bool b = in.size() > 1 && in[1].b;
            setBool(out[0], op == MathNot ? !a : op == MathAnd ? a && b : op == MathOr ? a || b : a != b);
            break;
        }
        [[fallthrough]];
    case MathAsr: case MathLsl: case MathClz: case MathCtz: case MathPopcnt: setInt(out[0], integerOp(op, in)); break;

    case MathRgbToOkLCh: rgbToOkLCh(in, out); break;
    case MathRgbFromOkLCh: rgbFromOkLCh(in, out); break;

    case TypeBoolToInt: setInt(out[0], in[0].b ? 1 : 0); break;
    case TypeBoolToFloat: setFloat(out[0], in[0].b ? 1.0 : 0.0); break;
    case TypeIntToBool: setBool(out[0], in[0].i != 0); break;
    case TypeIntToFloat: setFloat(out[0], static_cast<double>(in[0].i)); break;
    case TypeFloatToBool: setBool(out[0], !std::isnan(in[0].f[0]) && in[0].f[0] != 0.0); break;
    case TypeFloatToInt: setInt(out[0], toInt32(in[0].f[0])); break;
    default: break; // math/random and the stateful operations: Evaluator
    }
}

} // namespace eng::interactivity
