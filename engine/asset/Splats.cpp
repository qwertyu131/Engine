// KHR_gaussian_splatting (plan F6b Task 1): a splat primitive -> SplatCloud (ModelData.h). README = the ratified
// extensions/2.0/Khronos/KHR_gaussian_splatting/README.md at KhronosGroup/glTF da88a3b.
//
// Structure (checkSplats, before anything of the primitive is read): a broken README MUST rule is exit 2,
// "<mesh i primitive j>: KHR_gaussian_splatting: <reason>". An unknown kernel, projection, sorting method or colour
// space string is the default with a warning, as Sample-Viewer does.
// Values (convertSplats): clamped, or the splat is dropped (opacity 0, everything else 0); one warning per primitive and
// kind with the count, so no NaN, negative scale or unbounded number reaches the renderer or the sort.
#include "Internal.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string_view>

namespace eng::asset::detail {

namespace {

constexpr std::string_view kExt = "KHR_gaussian_splatting";
constexpr std::string_view kPrefix = "KHR_gaussian_splatting:";
constexpr double kMaxMagnitude = 1e15;  // positions and scales: their squares stay far inside float32
constexpr float kMaxSh = 65504.0f;      // the half-float range (the GPU copy is packed halves)

std::string shName(int degree, int coefficient) {
    return std::format("SH_DEGREE_{}_COEF_{}", degree, coefficient);
}

std::optional<size_t> attribute(const fastgltf::Primitive& in, std::string_view semantic) {
    const auto it = std::find_if(in.attributes.begin(), in.attributes.end(),
                                 [&](const fastgltf::Attribute& a) { return std::string_view(a.name) == semantic; });
    return it == in.attributes.end() ? std::nullopt : std::optional<size_t>(it->accessorIndex);
}

std::optional<size_t> splatAttribute(const fastgltf::Primitive& in, std::string_view name) {
    return attribute(in, std::string(kPrefix) + std::string(name));
}

int coefficientsPresent(const fastgltf::Primitive& in, int degree) {
    int n = 0;
    for (int k = 0; k < 2 * degree + 1; ++k) {
        n += splatAttribute(in, shName(degree, k)) ? 1 : 0;
    }
    return n;
}

int shDegree(const fastgltf::Primitive& in) {
    int d = 0;
    while (d < 3 && coefficientsPresent(in, d + 1) > 0) {
        ++d;
    }
    return d;
}

// The README attribute table: accessor type and the component types allowed for each attribute.
bool allowedType(std::string_view name, const fastgltf::Accessor& a) {
    using C = fastgltf::ComponentType;
    using T = fastgltf::AccessorType;
    const C c = a.componentType;
    if (name == "ROTATION") {
        return a.type == T::Vec4 && (c == C::Float || ((c == C::Byte || c == C::Short) && a.normalized));
    }
    if (name == "SCALE") {
        return a.type == T::Vec3 && (c == C::Float || c == C::UnsignedByte || c == C::UnsignedShort);
    }
    if (name == "OPACITY") {
        return a.type == T::Scalar && (c == C::Float || ((c == C::UnsignedByte || c == C::UnsignedShort) && a.normalized));
    }
    return a.type == T::Vec3 && c == C::Float; // SH_DEGREE_l_COEF_n
}

// The string property `key`: missing or unknown -> `used` (unknown with a warning), not a string -> error.
Result<std::string> stringOf(const Context& c, const nlohmann::json& ext, const char* key, bool required,
                             std::initializer_list<std::string_view> known, std::string_view used, const std::string& what) {
    const auto it = ext.find(key);
    if (it == ext.end()) {
        if (required) {
            return std::unexpected(fail(std::format("{}: {}: {} is missing", what, kExt, key)));
        }
        return std::string(used);
    }
    if (!it->is_string()) {
        return std::unexpected(fail(std::format("{}: {}: {} is not a string", what, kExt, key)));
    }
    const std::string v = it->get<std::string>();
    if (std::find(known.begin(), known.end(), v) == known.end()) {
        c.warn(std::format("{}: {}: unknown {} \"{}\": {} is used", what, kExt, key, v, used));
        return std::string(used);
    }
    return v;
}

Result<std::string> colorSpaceOf(const Context& c, const nlohmann::json& ext, const std::string& what) {
    return stringOf(c, ext, "colorSpace", true, {"srgb_rec709_display", "lin_rec709_display"}, "lin_rec709_display", what);
}

// Counts the splats of each kind of bad value.
struct Findings {
    uint32_t nonFinite = 0, scaleNegative = 0, scaleHuge = 0, positionHuge = 0, opacityRange = 0, rotationNotUnit = 0,
             rotationZero = 0, shHuge = 0;
};

} // namespace

const nlohmann::json* splatExtension(const Context& c, size_t mesh, size_t primitive) {
    const auto member = [](const nlohmann::json* j, std::string_view key) -> const nlohmann::json* {
        if (!j || !j->is_object()) {
            return nullptr;
        }
        const auto it = j->find(key);
        return it == j->end() ? nullptr : &*it;
    };
    const auto element = [](const nlohmann::json* j, size_t i) -> const nlohmann::json* {
        return j && j->is_array() && i < j->size() ? &(*j)[i] : nullptr;
    };
    const nlohmann::json* m = element(member(&c.json, "meshes"), mesh);
    return member(member(element(member(m, "primitives"), primitive), "extensions"), kExt);
}

Result<bool> checkSplats(const Context& c, const fastgltf::Primitive& in, const nlohmann::json& ext, const std::string& what) {
    const auto error = [&](const std::string& reason) {
        return std::unexpected(fail(std::format("{}: {}: {}", what, kExt, reason)));
    };
    if (!ext.is_object()) {
        return error("not an object");
    }
    for (const auto& r : {stringOf(c, ext, "kernel", true, {"ellipse"}, "ellipse", what), colorSpaceOf(c, ext, what),
                          stringOf(c, ext, "projection", false, {"perspective"}, "perspective", what),
                          stringOf(c, ext, "sortingMethod", false, {"cameraDistance"}, "cameraDistance", what)}) {
        if (!r) {
            return std::unexpected(r.error());
        }
    }
    if (in.type != fastgltf::PrimitiveType::Points) {
        return error("mode is not POINTS");
    }
    std::vector<std::string> names{"ROTATION", "SCALE", "OPACITY", shName(0, 0)};
    std::optional<std::string> missing;
    if (!attribute(in, "POSITION")) {
        missing = "POSITION";
    }
    for (const std::string& n : names) {
        if (!missing && !splatAttribute(in, n)) {
            missing = std::string(kPrefix) + n;
        }
    }
    if (missing) {
        // A compression extension keeps the data elsewhere: none is ratified, so the primitive cannot be decoded.
        const auto nested = ext.find("extensions");
        if (nested != ext.end() && nested->is_object() && !nested->empty()) {
            c.warn(std::format("{}: splat data needs {}, primitive skipped", what, nested->begin().key()));
            return false;
        }
        return error(std::format("attribute {} is missing", *missing));
    }
    bool lower = true; // every coefficient of the previous degree is there
    for (int d = 1; d <= 3; ++d) {
        const int n = coefficientsPresent(in, d);
        if (n != 0 && n != 2 * d + 1) {
            return error(std::format("SH degree {} has {} of {} coefficients", d, n, 2 * d + 1));
        }
        if (n != 0 && !lower) {
            return error(std::format("SH degree {} needs degree {}", d, d - 1));
        }
        lower = n != 0;
        for (int k = 0; k < n; ++k) {
            names.push_back(shName(d, k));
        }
    }
    const auto& accessors = c.asset.accessors;
    const size_t position = *attribute(in, "POSITION");
    if (position >= accessors.size()) {
        return error(std::format("attribute POSITION: accessor {} does not exist", position));
    }
    for (const std::string& n : names) {
        const size_t a = *splatAttribute(in, n);
        if (a >= accessors.size()) {
            return error(std::format("attribute {}{}: accessor {} does not exist", kPrefix, n, a));
        }
        if (!allowedType(n, accessors[a])) {
            return error(std::format("attribute {}{}: accessor type, component type or normalized is not one the "
                                     "extension allows",
                                     kPrefix, n));
        }
        if (accessors[a].count != accessors[position].count) {
            return error(std::format("attribute {}{} has {} elements, POSITION {}", kPrefix, n, accessors[a].count,
                                     accessors[position].count));
        }
    }
    return true;
}

Result<void> convertSplats(const Context& c, const fastgltf::Primitive& in, const nlohmann::json* ext, Primitive& out,
                           const std::string& what) {
    const auto cloud = std::make_shared<SplatCloud>();
    SplatCloud& s = *cloud;
    s.colorSpace = ext->at("colorSpace") == "srgb_rec709_display" ? SplatColorSpace::SrgbRec709Display
                                                                  : SplatColorSpace::LinRec709Display;
    s.shDegree = shDegree(in);

    // Splat i is vertex index[i] (0..n-1 without an index list). The cap comes before any splat array.
    const std::vector<uint32_t>& index = out.indices;
    size_t count = index.size();
    if (count > c.options.maxSplats) {
        c.warn(std::format("{}: {} splats exceed r.Asset.MaxSplats ({}): the first {} are used", what, count,
                           c.options.maxSplats, c.options.maxSplats));
        count = c.options.maxSplats;
    }
    s.count = static_cast<uint32_t>(count);
    const auto read = [&](std::string_view name) {
        uint32_t components = 0;
        return readFloats(c, *splatAttribute(in, name), components); // types and counts: checkSplats
    };
    std::vector<uint8_t> dropped(count, 0);
    const auto checkRow = [&](const std::vector<float>& v, size_t components) {
        for (size_t i = 0; i < count; ++i) {
            const float* e = &v[size_t{index[i]} * components];
            dropped[i] |= std::all_of(e, e + components, [](float x) { return std::isfinite(x); }) ? 0 : 1;
        }
    };

    // SH first: the largest array, one accessor in memory at a time.
    Findings found;
    const size_t coefficients = static_cast<size_t>(s.shDegree + 1) * static_cast<size_t>(s.shDegree + 1);
    s.sh.resize(count * coefficients);
    std::vector<uint8_t> shHuge(count, 0);
    for (int d = 0, k = 0; d <= s.shDegree; ++d) {
        for (int n = 0; n < 2 * d + 1; ++n, ++k) {
            const auto v = read(shName(d, n));
            if (!v) {
                return std::unexpected(v.error());
            }
            checkRow(*v, 3);
            for (size_t i = 0; i < count; ++i) {
                Vec3& dst = s.sh[i * coefficients + static_cast<size_t>(k)];
                for (size_t ch = 0; ch < 3; ++ch) {
                    const float x = (*v)[size_t{index[i]} * 3 + ch];
                    dst[ch] = std::clamp(x, -kMaxSh, kMaxSh);
                    shHuge[i] |= std::abs(x) > kMaxSh ? 1 : 0;
                }
            }
        }
    }
    const auto rotation = read("ROTATION");
    const auto scale = read("SCALE");
    const auto opacity = read("OPACITY");
    for (const auto* r : {&rotation, &scale, &opacity}) {
        if (!*r) {
            return std::unexpected(r->error());
        }
    }
    checkRow(*rotation, 4);
    checkRow(*scale, 3);
    checkRow(*opacity, 1);
    for (size_t i = 0; i < count; ++i) {
        const Vec3& p = out.position[index[i]];
        dropped[i] |= std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]) ? 0 : 1;
    }

    const bool snorm8 = c.asset.accessors[*splatAttribute(in, "ROTATION")].componentType == fastgltf::ComponentType::Byte;
    const double unitTolerance = snorm8 ? 4e-2 : 1e-2;
    s.position.resize(count);
    s.covariance.resize(count);
    s.opacity.resize(count);
    s.importance.resize(count);
    out.bounds = Bounds{};
    for (size_t i = 0; i < count; ++i) {
        if (dropped[i]) {
            ++found.nonFinite;
            std::fill_n(s.sh.begin() + static_cast<std::ptrdiff_t>(i * coefficients), coefficients, Vec3{});
            continue; // the arrays are zero-initialized
        }
        found.shHuge += shHuge[i];
        const size_t v = index[i];
        bool huge = false;
        for (size_t k = 0; k < 3; ++k) {
            const float x = out.position[v][k];
            huge = huge || std::abs(x) > kMaxMagnitude;
            s.position[i][k] = std::clamp(x, -float(kMaxMagnitude), float(kMaxMagnitude));
        }
        found.positionHuge += huge ? 1 : 0;
        if (!out.bounds.valid) {
            out.bounds = {s.position[i], s.position[i], true};
        }
        for (size_t k = 0; k < 3; ++k) {
            out.bounds.min[k] = std::min(out.bounds.min[k], s.position[i][k]);
            out.bounds.max[k] = std::max(out.bounds.max[k], s.position[i][k]);
        }
        std::array<double, 3> size{};
        bool negative = false;
        huge = false;
        for (size_t k = 0; k < 3; ++k) {
            size[k] = (*scale)[v * 3 + k];
            negative = negative || size[k] < 0.0;
            huge = huge || size[k] > kMaxMagnitude;
            size[k] = std::clamp(size[k], 0.0, kMaxMagnitude);
        }
        found.scaleNegative += negative ? 1 : 0;
        found.scaleHuge += huge ? 1 : 0;
        const float alpha = (*opacity)[v];
        found.opacityRange += alpha < 0.0f || alpha > 1.0f ? 1 : 0;
        s.opacity[i] = std::clamp(alpha, 0.0f, 1.0f);

        // The README's quaternions are unit length; within the tolerance they are normalized without a warning.
        std::array<double, 4> q{};
        std::copy_n(rotation->begin() + static_cast<std::ptrdiff_t>(v * 4), 4, q.begin());
        const double length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        if (length < 1e-6) {
            ++found.rotationZero;
            q = {0.0, 0.0, 0.0, 1.0};
        } else {
            found.rotationNotUnit += std::abs(length - 1.0) > unitTolerance ? 1 : 0;
            for (double& x : q) {
                x /= length;
            }
        }
        // README "Splat Reconstruction": C = R * diag(scale); C * C^T in local space.
        const auto [x, y, z, w] = q;
        const double m[3][3] = {
            {size[0] * (1 - 2 * (y * y + z * z)), size[1] * 2 * (x * y - w * z), size[2] * 2 * (x * z + w * y)},
            {size[0] * 2 * (x * y + w * z), size[1] * (1 - 2 * (x * x + z * z)), size[2] * 2 * (y * z - w * x)},
            {size[0] * 2 * (x * z - w * y), size[1] * 2 * (y * z + w * x), size[2] * (1 - 2 * (x * x + y * y))}};
        const auto row = [&](int a, int b) {
            return static_cast<float>(m[a][0] * m[b][0] + m[a][1] * m[b][1] + m[a][2] * m[b][2]);
        };
        s.covariance[i] = {row(0, 0), row(0, 1), row(0, 2), row(1, 1), row(1, 2), row(2, 2)};
        s.importance[i] = static_cast<float>(double(s.opacity[i]) *
                                             (size[0] * size[1] + size[1] * size[2] + size[2] * size[0]));
    }

    const auto report = [&](uint32_t n, const char* text) {
        if (n != 0) {
            c.warn(std::format("{}: {}: {} splats with {}", what, kExt, n, text));
        }
    };
    report(found.nonFinite, "a non-finite value: dropped");
    report(found.positionHuge, "a position above 1e+15: clamped");
    report(found.scaleNegative, "a negative scale: 0 is used");
    report(found.scaleHuge, "a scale above 1e+15: clamped");
    report(found.rotationNotUnit, "a rotation that is not a unit quaternion: normalized");
    report(found.rotationZero, "a zero rotation: the identity is used");
    report(found.opacityRange, "an opacity outside [0, 1]: clamped");
    report(found.shHuge, "an SH coefficient above 65504: clamped");

    // The extension defines no vertex animation of splats.
    if (!out.targets.empty()) {
        c.warn(std::format("{}: {}: morph targets are ignored", what, kExt));
        out.targets.clear();
    }
    if (!out.joints[0].empty() || !out.joints[1].empty() || !out.weights[0].empty() || !out.weights[1].empty()) {
        c.warn(std::format("{}: {}: JOINTS / WEIGHTS are ignored", what, kExt));
        out.joints = {};
        out.weights = {};
    }
    out.splats = cloud;
    return {};
}

} // namespace eng::asset::detail
