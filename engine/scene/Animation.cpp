// Animation sampler and pose evaluator (plan F4 Task 2). See Animation.h; the rules are glTF-Sample-Renderer 1.1.0's
// (@khronosgroup/gltf-viewer 1.1.0 dist/gltf-viewer.js), each cited where it is ported.
#include "Animation.h"

#include <algorithm>
#include <iterator>
#include <limits>
#include <charconv>
#include <cmath>
#include <optional>
#include <format>
#include <string>
#include <unordered_set>

namespace eng::scene {

namespace {

using Path = asset::AnimationChannel::Path;
using Interp = asset::AnimationSampler::Interpolation;

void normalize4(std::span<float> q) {
    const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (l > 0.0f) {
        for (size_t i = 0; i < 4; ++i) {
            q[i] /= l;
        }
    }
}

// gltfInterpolator.slerpQuat: normalized q0, q1, glMatrix slerp (shortest path), normalized. q0 / q1 are modified.
void slerpQuat(float q0[4], float q1[4], float tn, std::span<float> r) {
    normalize4({q0, 4});
    normalize4({q1, 4});
    float cosom = q0[0] * q1[0] + q0[1] * q1[1] + q0[2] * q1[2] + q0[3] * q1[3];
    if (cosom < 0.0f) {
        cosom = -cosom;
        for (int i = 0; i < 4; ++i) {
            q1[i] = -q1[i];
        }
    }
    float s0 = 1.0f - tn, s1 = tn;
    if (1.0f - cosom > 0.000001f) {
        const float omega = std::acos(cosom), sinom = std::sin(omega);
        s0 = std::sin((1.0f - tn) * omega) / sinom;
        s1 = std::sin(tn * omega) / sinom;
    }
    for (int i = 0; i < 4; ++i) {
        r[i] = s0 * q0[i] + s1 * q1[i];
    }
    normalize4(r);
}

// gltf.js computeDisjointAnimations getAnimationProperty: the property string a channel animates.
std::string propertyOf(const asset::ModelData& model, const asset::AnimationChannel& c) {
    const std::string node = c.node >= 0 ? std::to_string(c.node) : std::string("undefined");
    switch (c.path) {
    case Path::Translation: return "/nodes/" + node + "/translation";
    case Path::Rotation: return "/nodes/" + node + "/rotation";
    case Path::Scale: return "/nodes/" + node + "/scale";
    case Path::Weights: {
        const bool valid = c.node >= 0 && static_cast<size_t>(c.node) < model.nodes.size();
        if (valid && !model.nodes[c.node].weights.empty()) {
            return "/nodes/" + node + "/weights";
        }
        const int mesh = valid ? model.nodes[c.node].mesh : -1;
        return "/meshes/" + (mesh >= 0 ? std::to_string(mesh) : std::string("undefined")) + "/weights";
    }
    case Path::Pointer: return c.pointer;
    }
    return {};
}

} // namespace

double animationDuration(const asset::Animation& anim) {
    // gltfAnimation.advance: maxTime = max over the channels of the sampler's last input key.
    double maxTime = 0.0;
    for (const asset::AnimationChannel& c : anim.channels) {
        if (c.sampler >= 0 && static_cast<size_t>(c.sampler) < anim.samplers.size() &&
            !anim.samplers[c.sampler].input.empty()) {
            maxTime = std::max(maxTime, double(anim.samplers[c.sampler].input.back()));
        }
    }
    return maxTime;
}

std::vector<uint32_t> defaultAnimationSet(const asset::ModelData& model) {
    // glTF.nonDisjointAnimations as refgen / the Sample-Viewer app call it: animation i joins the set unless one of its
    // channel properties equals a property of a member already in the set. The union of the members' properties is
    // one hash set, so the check is linear in the channel count (Review Focus 1: no hang on hostile channel counts).
    std::unordered_set<std::string> taken;
    std::vector<uint32_t> set;
    std::vector<std::string> props;
    for (size_t i = 0; i < model.animations.size(); ++i) {
        props.clear();
        bool disjoint = true;
        for (const asset::AnimationChannel& c : model.animations[i].channels) {
            props.push_back(propertyOf(model, c));
            if (taken.contains(props.back())) {
                disjoint = false;
                break;
            }
        }
        if (disjoint) {
            taken.insert(props.begin(), props.end());
            set.push_back(static_cast<uint32_t>(i));
        }
    }
    return set;
}

double wrapTime(double t, double maxTime, bool loop) {
    if (!(maxTime > 0.0)) {
        return 0.0; // Sample-Renderer: t % 0 = NaN; here the constant first value (Animation.h)
    }
    // gltfInterpolator.interpolate: t = t % maxTime (JS remainder = fmod: keeps the sign, maxTime % maxTime = 0).
    return loop ? std::fmod(t, maxTime) : std::min(t, maxTime);
}

void sampleChannel(const asset::AnimationSampler& smp, bool rotation, uint32_t stride, double t, std::span<float> r) {
    const std::vector<float>& in = smp.input;
    const std::vector<float>& out = smp.output;
    std::fill(r.begin(), r.begin() + stride, 0.0f);
    if (in.empty() || stride == 0) {
        return;
    }
    const bool cubic = smp.interpolation == Interp::CubicSpline;
    const size_t keySize = size_t(stride) * (cubic ? 3 : 1);
    const auto value = [&](size_t key, size_t i) { // the key's value element (cubic: the middle of a, v, b)
        const size_t idx = key * keySize + (cubic ? stride : 0) + i;
        return idx < out.size() ? out[idx] : 0.0f;
    };
    const auto at = [&](size_t idx) { return idx < out.size() ? out[idx] : 0.0f; };
    // gltfInterpolator.interpolate: "no interpolation for single keyFrame animations".
    if (out.size() == stride) {
        std::copy_n(out.begin(), stride, r.begin());
        return;
    }
    if (in.size() == 1) { // a single CUBICSPLINE key (a, v, b): its value (Sample-Renderer divides 0 by 0 here)
        for (uint32_t i = 0; i < stride; ++i) {
            r[i] = value(0, i);
        }
        return;
    }
    // Clamped to [input[0], input[last]]; next key = first i with t <= input[i], clamped to [1, n - 1].
    t = std::clamp(t, double(in.front()), double(in.back()));
    size_t nextKey = in.size() - 1;
    for (size_t i = 0; i < in.size(); ++i) {
        if (t <= double(in[i])) {
            nextKey = std::clamp<size_t>(i, 1, in.size() - 1);
            break;
        }
    }
    const size_t prevKey = nextKey - 1;
    const float keyDelta = in[nextKey] - in[prevKey];
    const float tn = keyDelta != 0.0f ? float((t - double(in[prevKey])) / double(keyDelta)) : 0.0f;
    if (smp.interpolation == Interp::Step) {
        for (uint32_t i = 0; i < stride; ++i) {
            r[i] = value(prevKey, i);
        }
        return;
    }
    if (cubic) {
        // gltfInterpolator.cubicSpline: layout in-tangent (A), value (V), out-tangent (B); tangents x keyDelta.
        const float tSq = tn * tn, tCub = tSq * tn;
        const size_t pi = prevKey * keySize, ni = nextKey * keySize;
        for (uint32_t i = 0; i < stride; ++i) {
            const float v0 = at(pi + stride + i);
            const float a = keyDelta * at(ni + i);
            const float b = keyDelta * at(pi + 2 * stride + i);
            const float v1 = at(ni + stride + i);
            r[i] = (2 * tCub - 3 * tSq + 1) * v0 + (tCub - 2 * tSq + tn) * b + (-2 * tCub + 3 * tSq) * v1 +
                   (tCub - tSq) * a;
        }
        if (rotation && stride == 4) {
            normalize4(r); // "GLTF requires cubic spline interpolation for quaternions": normalize(result)
        }
        return;
    }
    if (rotation && stride == 4) {
        float q0[4], q1[4];
        for (int i = 0; i < 4; ++i) {
            q0[i] = value(prevKey, i);
            q1[i] = value(nextKey, i);
        }
        slerpQuat(q0, q1, tn, r);
        return;
    }
    // gltfInterpolator.linear
    for (uint32_t i = 0; i < stride; ++i) {
        r[i] = value(prevKey, i) * (1 - tn) + value(nextKey, i) * tn;
    }
}

// --- KHR_animation_pointer (plan F4 Task 5) --------------------------------------------------------------------------

std::vector<std::string> splitPointer(std::string_view ptr) {
    std::vector<std::string> out;
    if (ptr.empty()) {
        return out;
    }
    size_t pos = ptr.front() == '/' ? 1 : 0;
    while (true) {
        const size_t end = ptr.find('/', pos);
        const std::string_view raw = ptr.substr(pos, end == std::string_view::npos ? std::string_view::npos : end - pos);
        std::string seg;
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '~' && i + 1 < raw.size() && (raw[i + 1] == '0' || raw[i + 1] == '1')) {
                seg.push_back(raw[i + 1] == '1' ? '/' : '~'); // one pass: "~01" -> "~1", never '/'
                ++i;
            } else {
                seg.push_back(raw[i]);
            }
        }
        out.push_back(std::move(seg));
        if (end == std::string_view::npos) {
            break;
        }
        pos = end + 1;
    }
    return out;
}

namespace {

using Kind = PointerTarget::Kind;

// An RFC 6901 array index: "0" or digits without a leading zero, below `count`.
int arrayIndex(const std::string& s, size_t count) {
    if (s.empty() || (s.size() > 1 && s[0] == '0')) {
        return -1;
    }
    uint64_t v = 0;
    const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (ec != std::errc() || p != s.data() + s.size() || v >= count) {
        return -1;
    }
    return static_cast<int>(v);
}

PointerTarget unsupported(std::string_view ptr, std::string_view why = {}) {
    PointerTarget t;
    t.kind = Kind::Unsupported;
    t.reason = why.empty() ? std::format("cannot animate {}", ptr) : std::format("cannot animate {}: {}", ptr, why);
    return t;
}

PointerTarget target(Kind kind, int index, uint32_t components) {
    PointerTarget t;
    t.kind = kind;
    t.index = index;
    t.components = components;
    return t;
}

PointerTarget nodePointer(const asset::ModelData& m, std::string_view ptr, const std::vector<std::string>& s) {
    const int n = arrayIndex(s[1], m.nodes.size());
    if (n < 0) {
        return unsupported(ptr, "no such node");
    }
    if (s[2] == "translation") {
        return target(Kind::NodeTranslation, n, 3);
    }
    if (s[2] == "rotation") {
        return target(Kind::NodeRotation, n, 4);
    }
    if (s[2] == "scale") {
        return target(Kind::NodeScale, n, 3);
    }
    if (s[2] == "weights") {
        if (m.nodes[n].weights.empty()) {
            return unsupported(ptr, "the node has no weights (no rest value)");
        }
        return target(Kind::NodeWeights, n, static_cast<uint32_t>(m.nodes[n].weights.size()));
    }
    return unsupported(ptr);
}

PointerTarget materialPointer(const asset::ModelData& m, std::string_view ptr, const std::vector<std::string>& s) {
    const int i = arrayIndex(s[1], m.materials.size());
    if (i < 0) {
        return unsupported(ptr, "no such material");
    }
    const asset::Material& mat = m.materials[i];
    if (s.size() == 4 && s[2] == "pbrMetallicRoughness") {
        if (s[3] == "baseColorFactor") {
            return target(Kind::MaterialBaseColorFactor, i, 4);
        }
        if (s[3] == "metallicFactor") {
            return target(Kind::MaterialMetallicFactor, i, 1);
        }
        if (s[3] == "roughnessFactor") {
            return target(Kind::MaterialRoughnessFactor, i, 1);
        }
    }
    if (s.size() == 3 && s[2] == "emissiveFactor") {
        return target(Kind::MaterialEmissiveFactor, i, 3);
    }
    if (s.size() == 3 && s[2] == "alphaCutoff") {
        return target(Kind::MaterialAlphaCutoff, i, 1);
    }
    if (s.size() == 4 && s[2] == "normalTexture" && s[3] == "scale") {
        return mat.normal.valid() ? target(Kind::MaterialNormalScale, i, 1)
                                  : unsupported(ptr, "the material has no normalTexture");
    }
    if (s.size() == 4 && s[2] == "occlusionTexture" && s[3] == "strength") {
        return mat.occlusion.valid() ? target(Kind::MaterialOcclusionStrength, i, 1)
                                     : unsupported(ptr, "the material has no occlusionTexture");
    }
    return unsupported(ptr);
}

// Plan F6 Task 2: KHR_texture_transform of a base texture slot. `tex` = the textureInfo segment index in s; s[tex + 1..]
// = extensions / KHR_texture_transform / <property>. nullopt when the pointer is not of this form.
std::optional<PointerTarget> uvPointer(const asset::ModelData& m, std::string_view ptr, const std::vector<std::string>& s) {
    if (s.size() < 6 || s[0] != "materials") {
        return std::nullopt;
    }
    const int i = arrayIndex(s[1], m.materials.size());
    size_t tex = 0;
    if (s.size() == 7 && s[2] == "pbrMetallicRoughness" && (s[3] == "baseColorTexture" || s[3] == "metallicRoughnessTexture")) {
        tex = 3;
    } else if (s.size() == 6 && (s[2] == "normalTexture" || s[2] == "occlusionTexture" || s[2] == "emissiveTexture")) {
        tex = 2;
    } else {
        return std::nullopt;
    }
    if (s[tex + 1] != "extensions" || s[tex + 2] != "KHR_texture_transform" || i < 0) {
        return std::nullopt;
    }
    const asset::Material& mat = m.materials[i];
    const std::string& name = s[tex];
    const int slot = name == "baseColorTexture"           ? kUvSlotBaseColor
                     : name == "metallicRoughnessTexture" ? kUvSlotMetallicRoughness
                     : name == "normalTexture"            ? kUvSlotNormal
                     : name == "occlusionTexture"         ? kUvSlotOcclusion
                                                          : kUvSlotEmissive;
    const asset::TextureRef* refs[kUvSlots] = {&mat.baseColor, &mat.metallicRoughness, &mat.normal, &mat.occlusion,
                                               &mat.emissive};
    if (!refs[slot]->valid() || !refs[slot]->transform.present) {
        return unsupported(ptr, "the texture has no KHR_texture_transform (no rest value)");
    }
    const std::string& prop = s[tex + 3];
    PointerTarget t;
    if (prop == "offset") {
        t = target(Kind::MaterialUvOffset, i, 2);
    } else if (prop == "rotation") {
        t = target(Kind::MaterialUvRotation, i, 1);
    } else if (prop == "scale") {
        t = target(Kind::MaterialUvScale, i, 2);
    } else {
        return unsupported(ptr);
    }
    t.slot = slot;
    return t;
}

// Plan F6 Task 5: the material-extension pointer targets that render (Animation.h). An extension's texture transforms
// render with the extension: kExtTextureSlots maps a textureInfo name to its slot (MaterialFactors::extUv).
struct ExtTextureSlot {
    std::string_view extension, texture;
    int slot;
};
constexpr ExtTextureSlot kExtTextureSlots[] = {
    {"KHR_materials_clearcoat", "clearcoatTexture", 0},
    {"KHR_materials_clearcoat", "clearcoatRoughnessTexture", 1},
    {"KHR_materials_clearcoat", "clearcoatNormalTexture", 2},
    {"KHR_materials_sheen", "sheenColorTexture", 3},
    {"KHR_materials_sheen", "sheenRoughnessTexture", 4},
    {"KHR_materials_specular", "specularTexture", 5},
    {"KHR_materials_specular", "specularColorTexture", 6},
    // Plan F6 Task 6.
    {"KHR_materials_iridescence", "iridescenceTexture", 7},
    {"KHR_materials_iridescence", "iridescenceThicknessTexture", 8},
    {"KHR_materials_anisotropy", "anisotropyTexture", 9},
    // Plan F6 Task 7.
    {"KHR_materials_transmission", "transmissionTexture", 10},
    {"KHR_materials_volume", "thicknessTexture", 11},
    // Plan F6 Task 8.
    {"KHR_materials_diffuse_transmission", "diffuseTransmissionTexture", 12},
    {"KHR_materials_diffuse_transmission", "diffuseTransmissionColorTexture", 13},
};

bool hasExtension(const asset::Material& mat, std::string_view ext) {
    return (ext == "KHR_materials_clearcoat" && mat.clearcoat) || (ext == "KHR_materials_sheen" && mat.sheen) ||
           (ext == "KHR_materials_specular" && mat.specular) ||
           (ext == "KHR_materials_iridescence" && mat.iridescence) || (ext == "KHR_materials_anisotropy" && mat.anisotropy) ||
           (ext == "KHR_materials_transmission" && mat.transmission) || (ext == "KHR_materials_volume" && mat.volume) ||
           (ext == "KHR_materials_dispersion" && mat.hasDispersion) || // plan F6 Task 7
           (ext == "KHR_materials_diffuse_transmission" && mat.diffuseTransmission); // plan F6 Task 8
}

std::optional<PointerTarget> extPointer(const asset::ModelData& m, std::string_view ptr,
                                        const std::vector<std::string>& s) {
    if (s.size() < 5 || s[0] != "materials" || s[2] != "extensions") {
        return std::nullopt;
    }
    // Plan F6 Task 6: KHR_materials_retroreflection renders, but its README (KhronosGroup/glTF da88a3b) marks no
    // property animatable and Sample-Renderer 1.1.0 has no retroreflection (its advance() warns "Cannot animate").
    if (s[3] == "KHR_materials_retroreflection") {
        return unsupported(ptr, "KHR_materials_retroreflection has no animatable property");
    }
    bool known = false;
    for (const ExtPointerProperty& p : extPointerProperties()) {
        known = known || p.extension == s[3];
    }
    if (!known) {
        return std::nullopt; // not a rendered extension with animatable properties: Unsupported (resolvePointer)
    }
    const int i = arrayIndex(s[1], m.materials.size());
    if (i < 0) {
        return unsupported(ptr, "no such material");
    }
    const asset::Material& mat = m.materials[i];
    if (!hasExtension(mat, s[3])) {
        return unsupported(ptr, std::format("the material has no {} (no rest value)", s[3]));
    }
    // A numeric property: /materials/{m}/extensions/<ext>/<property> or .../<texture>/<property>.
    for (const ExtPointerProperty& p : extPointerProperties()) {
        if (p.extension != s[3]) {
            continue;
        }
        if (p.texture.empty() && s.size() == 5 && s[4] == p.property) {
            PointerTarget t = target(Kind::MaterialExtValue, i, p.components);
            t.slot = p.offset;
            return t;
        }
        if (!p.texture.empty() && s.size() == 6 && s[4] == p.texture && s[5] == p.property) {
            for (const ExtTextureSlot& ts : kExtTextureSlots) {
                if (ts.extension == s[3] && ts.texture == p.texture && !extTextureRef(mat, ts.slot).valid()) {
                    return unsupported(ptr, std::format("the material has no {}", p.texture));
                }
            }
            PointerTarget t = target(Kind::MaterialExtValue, i, p.components);
            t.slot = p.offset;
            return t;
        }
    }
    // A texture transform: /materials/{m}/extensions/<ext>/<texture>/extensions/KHR_texture_transform/<property>.
    if (s.size() == 8 && s[5] == "extensions" && s[6] == "KHR_texture_transform") {
        for (const ExtTextureSlot& ts : kExtTextureSlots) {
            if (ts.extension != s[3] || ts.texture != s[4]) {
                continue;
            }
            const asset::TextureRef& ref = extTextureRef(mat, ts.slot);
            if (!ref.valid() || !ref.transform.present) {
                return unsupported(ptr, "the texture has no KHR_texture_transform (no rest value)");
            }
            PointerTarget t;
            if (s[7] == "offset") {
                t = target(Kind::MaterialExtUvOffset, i, 2);
            } else if (s[7] == "rotation") {
                t = target(Kind::MaterialExtUvRotation, i, 1);
            } else if (s[7] == "scale") {
                t = target(Kind::MaterialExtUvScale, i, 2);
            } else {
                return unsupported(ptr);
            }
            t.slot = ts.slot;
            return t;
        }
    }
    return unsupported(ptr);
}

// Plan F6 Task 3: /materials/{m}/extensions/KHR_materials_emissive_strength|KHR_materials_ior/<property> and
// /nodes/{n}/extensions/KHR_node_visibility/<property>. nullopt when the pointer is not of these forms (the other
// KHR_materials_* pointers then go to extPointer).
std::optional<PointerTarget> task3Pointer(const asset::ModelData& m, std::string_view ptr,
                                          const std::vector<std::string>& s) {
    if (s.size() < 4 || s[2] != "extensions") {
        return std::nullopt;
    }
    if (s[0] == "materials" && (s[3] == "KHR_materials_emissive_strength" || s[3] == "KHR_materials_ior")) {
        const int i = arrayIndex(s[1], m.materials.size());
        if (i < 0) {
            return unsupported(ptr, "no such material");
        }
        const asset::Material& mat = m.materials[i];
        const bool es = s[3] == "KHR_materials_emissive_strength";
        // Sample-Renderer's rest value: material.extensions?.<extension>?.<property> (undefined without the extension).
        if (!(es ? mat.hasEmissiveStrength : mat.hasIor)) {
            return unsupported(ptr, std::format("the material has no {} (no rest value)", s[3]));
        }
        if (s.size() == 5 && es && s[4] == "emissiveStrength") {
            return target(Kind::MaterialEmissiveStrength, i, 1);
        }
        if (s.size() == 5 && !es && s[4] == "ior") {
            return target(Kind::MaterialIor, i, 1);
        }
        return unsupported(ptr);
    }
    if (s[0] == "nodes" && s[3] == "KHR_node_visibility") {
        const int n = arrayIndex(s[1], m.nodes.size());
        if (n < 0) {
            return unsupported(ptr, "no such node");
        }
        // Every node has the rest value: visible defaults to true (README at da88a3b).
        if (s.size() == 5 && s[4] == "visible") {
            return target(Kind::NodeVisible, n, 1);
        }
        return unsupported(ptr);
    }
    return std::nullopt;
}

PointerTarget lightPointer(const asset::ModelData& m, std::string_view ptr, const std::vector<std::string>& s) {
    const int i = arrayIndex(s[3], m.lights.size());
    if (i < 0) {
        return unsupported(ptr, "no such light");
    }
    const asset::Light& l = m.lights[i];
    if (s.size() == 5) {
        if (s[4] == "color") {
            return target(Kind::LightColor, i, 3);
        }
        if (s[4] == "intensity") {
            return target(Kind::LightIntensity, i, 1);
        }
        if (s[4] == "range") {
            return l.range > 0.0f ? target(Kind::LightRange, i, 1)
                                  : unsupported(ptr, "the light has no range (no rest value)");
        }
    }
    if (s.size() == 6 && s[4] == "spot" && (s[5] == "innerConeAngle" || s[5] == "outerConeAngle")) {
        if (l.type != asset::Light::Type::Spot) {
            return unsupported(ptr, "not a spot light");
        }
        return target(s[5] == "innerConeAngle" ? Kind::LightSpotInner : Kind::LightSpotOuter, i, 1);
    }
    return unsupported(ptr);
}

PointerTarget cameraPointer(const asset::ModelData& m, std::string_view ptr, const std::vector<std::string>& s) {
    const int i = arrayIndex(s[1], m.cameras.size());
    if (i < 0) {
        return unsupported(ptr, "no such camera");
    }
    const asset::Camera& c = m.cameras[i];
    const bool persp = c.type == asset::Camera::Type::Perspective;
    if (s[2] == "perspective") {
        if (!persp) {
            return unsupported(ptr, "an orthographic camera");
        }
        if (s[3] == "yfov") {
            return target(Kind::CameraYfov, i, 1);
        }
        if (s[3] == "znear") {
            return target(Kind::CameraZnear, i, 1);
        }
        if (s[3] == "aspectRatio") {
            return c.aspectRatio > 0.0f ? target(Kind::CameraAspectRatio, i, 1)
                                        : unsupported(ptr, "no aspectRatio (no rest value)");
        }
        if (s[3] == "zfar") {
            return c.zfar > 0.0f ? target(Kind::CameraZfar, i, 1) : unsupported(ptr, "no zfar (no rest value)");
        }
    }
    if (s[2] == "orthographic") {
        if (persp) {
            return unsupported(ptr, "a perspective camera");
        }
        if (s[3] == "xmag") {
            return target(Kind::CameraXmag, i, 1);
        }
        if (s[3] == "ymag") {
            return target(Kind::CameraYmag, i, 1);
        }
        if (s[3] == "znear") {
            return target(Kind::CameraZnear, i, 1);
        }
        if (s[3] == "zfar") {
            return target(Kind::CameraZfar, i, 1);
        }
    }
    return unsupported(ptr);
}

} // namespace

PointerTarget resolvePointer(const asset::ModelData& m, std::string_view ptr) {
    const std::vector<std::string> s = splitPointer(ptr);
    // Plan F6 Task 2: KHR_texture_transform of the base texture slots renders.
    if (auto uv = uvPointer(m, ptr, s)) {
        return *uv;
    }
    // Plan F6 Task 3: emissive strength, ior and node visibility render.
    if (auto t3 = task3Pointer(m, ptr, s)) {
        return *t3;
    }
    // Plan F6 Task 5: clearcoat, sheen, specular (their properties and texture transforms) render.
    if (auto x = extPointer(m, ptr, s)) {
        return *x;
    }
    // Plan F6 Task 9: the F4 Off rules are gone (every extension F4 deferred renders now). A KHR_materials_* extension
    // without animatable properties in the renderer (KHR_materials_unlit, or one outside the registry such as
    // KHR_materials_scatter) and a KHR_texture_transform outside the base and extension texture slots are Unsupported
    // with the F4 reason text "cannot animate <pointer>" (Sample-Renderer: console.warn "Cannot animate").
    if (s.size() >= 4 && s[0] == "materials" && s[2] == "extensions" && s[3].starts_with("KHR_materials_") &&
        arrayIndex(s[1], m.materials.size()) >= 0) {
        return unsupported(ptr);
    }
    for (size_t i = 0; i + 1 < s.size(); ++i) {
        if (s[i] == "extensions" && s[i + 1] == "KHR_texture_transform") {
            return unsupported(ptr);
        }
    }
    if (s.size() == 3 && s[0] == "nodes") {
        return nodePointer(m, ptr, s);
    }
    if (s.size() == 3 && s[0] == "meshes" && s[2] == "weights") {
        const int i = arrayIndex(s[1], m.meshes.size());
        if (i < 0) {
            return unsupported(ptr, "no such mesh");
        }
        if (m.meshes[i].weights.empty()) {
            return unsupported(ptr, "the mesh has no weights (no rest value)");
        }
        return target(Kind::MeshWeights, i, static_cast<uint32_t>(m.meshes[i].weights.size()));
    }
    if (s.size() >= 3 && s[0] == "materials") {
        return materialPointer(m, ptr, s);
    }
    if (s.size() >= 5 && s[0] == "extensions" && s[1] == "KHR_lights_punctual" && s[2] == "lights") {
        return lightPointer(m, ptr, s);
    }
    if (s.size() == 4 && s[0] == "cameras") {
        return cameraPointer(m, ptr, s);
    }
    return unsupported(ptr);
}

PointerTarget channelTarget(const asset::ModelData& m, const asset::Animation& a, const asset::AnimationChannel& c) {
    const std::string_view what = c.path == Path::Pointer ? std::string_view(c.pointer) : std::string_view("channel");
    if (c.sampler < 0 || static_cast<size_t>(c.sampler) >= a.samplers.size()) {
        return unsupported(what, "no sampler");
    }
    if (c.path == Path::Pointer) {
        PointerTarget t = resolvePointer(m, c.pointer);
        if (t.kind == Kind::Unsupported) {
            return t;
        }
        const asset::AnimationSampler& smp = a.samplers[c.sampler];
        const size_t groups = smp.input.size() * (smp.interpolation == Interp::CubicSpline ? 3u : 1u);
        if (groups == 0 || smp.output.size() != groups * t.components) {
            return unsupported(c.pointer, std::format("{} values for {} keys, the property has {} component(s)",
                                                      smp.output.size(), smp.input.size(), t.components));
        }
        return t;
    }
    if (c.node < 0 || static_cast<size_t>(c.node) >= m.nodes.size()) {
        return unsupported(what, "no target node");
    }
    switch (c.path) {
    case Path::Translation:
        return target(Kind::NodeTranslation, c.node, 3);
    case Path::Rotation:
        return target(Kind::NodeRotation, c.node, 4);
    case Path::Scale:
        return target(Kind::NodeScale, c.node, 3);
    case Path::Weights: {
        // gltfAnimation.advance: node.weights when the node has them, else its mesh's (shared by every node of it); a
        // property without a rest value is skipped.
        const asset::Node& n = m.nodes[c.node];
        if (!n.weights.empty()) {
            return target(Kind::NodeWeights, c.node, static_cast<uint32_t>(n.weights.size()));
        }
        if (n.mesh >= 0 && static_cast<size_t>(n.mesh) < m.meshes.size() && !m.meshes[n.mesh].weights.empty()) {
            return target(Kind::MeshWeights, n.mesh, static_cast<uint32_t>(m.meshes[n.mesh].weights.size()));
        }
        return unsupported(std::format("/nodes/{}/weights", c.node), "no rest value");
    }
    case Path::Pointer:
        break;
    }
    return unsupported(what);
}

std::span<const ExtPointerProperty> extPointerProperties() {
    // Plan F6 Task 5. Ranges and defaults: the extension schemas at KhronosGroup/glTF da88a3b (factors [0, 1], colours
    // [0, 1] (specularColorFactor >= 0, no maximum), normal scale any number).
    constexpr float kInf = std::numeric_limits<float>::infinity();
    static constexpr ExtPointerProperty kProps[] = {
        {"KHR_materials_clearcoat", "", "clearcoatFactor", kExtClearcoatFactor, 1, 0.0f, 1.0f, 0.0f},
        {"KHR_materials_clearcoat", "", "clearcoatRoughnessFactor", kExtClearcoatRoughness, 1, 0.0f, 1.0f, 0.0f},
        {"KHR_materials_clearcoat", "clearcoatNormalTexture", "scale", kExtClearcoatNormalScale, 1, -kInf, kInf, 1.0f},
        {"KHR_materials_sheen", "", "sheenColorFactor", kExtSheenColor, 3, 0.0f, 1.0f, 0.0f},
        {"KHR_materials_sheen", "", "sheenRoughnessFactor", kExtSheenRoughness, 1, 0.0f, 1.0f, 0.0f},
        {"KHR_materials_specular", "", "specularFactor", kExtSpecularFactor, 1, 0.0f, 1.0f, 1.0f},
        {"KHR_materials_specular", "", "specularColorFactor", kExtSpecularColor, 3, 0.0f, kInf, 1.0f},
        // Plan F6 Task 6 (schemas at da88a3b: iridescenceFactor [0, 1] default 0; iridescenceIor >= 1 default 1.3;
        // thickness minimum / maximum >= 0, defaults 100 / 400 nm; anisotropyStrength [0, 1] default 0;
        // anisotropyRotation any number, default 0).
        {"KHR_materials_iridescence", "", "iridescenceFactor", kExtIridescenceFactor, 1, 0.0f, 1.0f, 0.0f},
        // Task 6 review: iridescenceIor and the thicknesses have a finite maximum (kMaxIridescence*, Animation.h).
        {"KHR_materials_iridescence", "", "iridescenceIor", kExtIridescenceIor, 1, 1.0f, kMaxIridescenceIor, 1.3f},
        {"KHR_materials_iridescence", "", "iridescenceThicknessMinimum", kExtIridescenceThicknessMin, 1, 0.0f,
         kMaxIridescenceThickness, 100.0f},
        {"KHR_materials_iridescence", "", "iridescenceThicknessMaximum", kExtIridescenceThicknessMax, 1, 0.0f,
         kMaxIridescenceThickness, 400.0f},
        {"KHR_materials_anisotropy", "", "anisotropyStrength", kExtAnisotropyStrength, 1, 0.0f, 1.0f, 0.0f},
        {"KHR_materials_anisotropy", "", "anisotropyRotation", kExtAnisotropyRotation, 1, -kInf, kInf, 0.0f},
        // Plan F6 Task 7 (schemas at da88a3b: transmissionFactor [0, 1] default 0; dispersion >= 0 default 0;
        // thicknessFactor >= 0 default 0; attenuationDistance > 0 (exclusive) default +inf, the posed minimum is the
        // smallest normal float (volume.hlsli clamps Beer's exponent, so any positive distance is finite); attenuationColor
        // [0, 1] default 1; dispersion and thickness also have the finite bounds of Animation.h).
        {"KHR_materials_transmission", "", "transmissionFactor", kExtTransmissionFactor, 1, 0.0f, 1.0f, 0.0f},
        {"KHR_materials_dispersion", "", "dispersion", kExtDispersion, 1, 0.0f, kMaxDispersion, 0.0f},
        {"KHR_materials_volume", "", "thicknessFactor", kExtThicknessFactor, 1, 0.0f, kMaxThickness, 0.0f},
        {"KHR_materials_volume", "", "attenuationDistance", kExtAttenuationDistance, 1,
         std::numeric_limits<float>::min(), kInf, kInf},
        {"KHR_materials_volume", "", "attenuationColor", kExtAttenuationColor, 3, 0.0f, 1.0f, 1.0f},
        // Plan F6 Task 8 (schema at da88a3b: diffuseTransmissionFactor [0, 1] default 0, diffuseTransmissionColorFactor
        // [0, 1] default 1).
        {"KHR_materials_diffuse_transmission", "", "diffuseTransmissionFactor", kExtDiffuseTransmissionFactor, 1, 0.0f,
         1.0f, 0.0f},
        {"KHR_materials_diffuse_transmission", "", "diffuseTransmissionColorFactor", kExtDiffuseTransmissionColor, 3,
         0.0f, 1.0f, 1.0f},
    };
    static_assert(std::size(kProps) == kExtPointerPropertyCount, "update kExtPointerPropertyCount (Animation.h)");
    return kProps;
}

const asset::TextureRef& extTextureRef(const asset::Material& m, int slot) {
    static const asset::TextureRef none;
    switch (slot) {
    case 0: return m.clearcoat ? m.clearcoat->texture : none;
    case 1: return m.clearcoat ? m.clearcoat->roughnessTexture : none;
    case 2: return m.clearcoat ? m.clearcoat->normalTexture : none;
    case 3: return m.sheen ? m.sheen->colorTexture : none;
    case 4: return m.sheen ? m.sheen->roughnessTexture : none;
    case 5: return m.specular ? m.specular->texture : none;
    case 6: return m.specular ? m.specular->colorTexture : none;
    case 7: return m.iridescence ? m.iridescence->texture : none;
    case 8: return m.iridescence ? m.iridescence->thicknessTexture : none;
    case 9: return m.anisotropy ? m.anisotropy->texture : none;
    case 10: return m.transmission ? m.transmission->texture : none;
    case 11: return m.volume ? m.volume->thicknessTexture : none;
    case 12: return m.diffuseTransmission ? m.diffuseTransmission->texture : none;
    case 13: return m.diffuseTransmission ? m.diffuseTransmission->colorTexture : none;
    case 14: return m.retroreflection ? m.retroreflection->retroreflectionTexture : none; // plan F6 Task 6
    default: return none;
    }
}

Pose restPose(const asset::ModelData& model) {
    Pose p;
    p.nodes = model.nodes;
    p.meshWeights.resize(model.meshes.size());
    for (size_t m = 0; m < model.meshes.size(); ++m) {
        p.meshWeights[m] = model.meshes[m].weights;
    }
    p.materials.resize(model.materials.size());
    for (size_t i = 0; i < model.materials.size(); ++i) {
        const asset::Material& src = model.materials[i];
        MaterialFactors& f = p.materials[i];
        f.baseColorFactor = src.baseColorFactor;
        f.metallicFactor = src.metallicFactor;
        f.roughnessFactor = src.roughnessFactor;
        f.emissiveFactor = src.emissiveFactor;
        f.alphaCutoff = src.alphaCutoff;
        f.normalScale = src.normal.valid() ? src.normal.scale : 1.0f;
        f.occlusionStrength = src.occlusion.valid() ? src.occlusion.scale : 1.0f;
        f.uv = {src.baseColor.transform, src.metallicRoughness.transform, src.normal.transform, src.occlusion.transform,
                src.emissive.transform};
        f.emissiveStrength = src.emissiveStrength; // plan F6 Task 3 (1 / 1.5 without the extensions)
        f.ior = src.hasIor ? src.ior : 1.5f;
        // Plan F6 Task 5: the extension values (the extension defaults without it) and texture transforms.
        const asset::Clearcoat cc = src.clearcoat.value_or(asset::Clearcoat{});
        const asset::Sheen sh = src.sheen.value_or(asset::Sheen{});
        const asset::Specular sp = src.specular.value_or(asset::Specular{});
        f.ext[kExtClearcoatFactor] = cc.factor;
        f.ext[kExtClearcoatRoughness] = cc.roughnessFactor;
        f.ext[kExtClearcoatNormalScale] = cc.normalTexture.valid() ? cc.normalTexture.scale : 1.0f;
        for (int k = 0; k < 3; ++k) {
            f.ext[kExtSheenColor + k] = sh.colorFactor[k];
            f.ext[kExtSpecularColor + k] = sp.colorFactor[k];
        }
        f.ext[kExtSheenRoughness] = sh.roughnessFactor;
        f.ext[kExtSpecularFactor] = sp.factor;
        // Plan F6 Task 6.
        const asset::Iridescence ir = src.iridescence.value_or(asset::Iridescence{});
        const asset::Anisotropy an = src.anisotropy.value_or(asset::Anisotropy{});
        f.ext[kExtIridescenceFactor] = ir.factor;
        f.ext[kExtIridescenceIor] = ir.ior;
        f.ext[kExtIridescenceThicknessMin] = ir.thicknessMin;
        f.ext[kExtIridescenceThicknessMax] = ir.thicknessMax;
        f.ext[kExtAnisotropyStrength] = an.strength;
        f.ext[kExtAnisotropyRotation] = an.rotation;
        // Plan F6 Task 7.
        const asset::Volume vo = src.volume.value_or(asset::Volume{});
        f.ext[kExtTransmissionFactor] = src.transmission ? src.transmission->factor : 0.0f;
        f.ext[kExtDispersion] = src.dispersion;
        f.ext[kExtThicknessFactor] = vo.thicknessFactor;
        f.ext[kExtAttenuationDistance] = vo.attenuationDistance;
        for (int k = 0; k < 3; ++k) {
            f.ext[kExtAttenuationColor + k] = vo.attenuationColor[k];
        }
        // Plan F6 Task 8.
        const asset::DiffuseTransmission dt = src.diffuseTransmission.value_or(asset::DiffuseTransmission{});
        f.ext[kExtDiffuseTransmissionFactor] = dt.factor;
        for (int k = 0; k < 3; ++k) {
            f.ext[kExtDiffuseTransmissionColor + k] = dt.colorFactor[k];
        }
        for (int slot = 0; slot < kExtUvSlots; ++slot) {
            f.extUv[static_cast<size_t>(slot)] = extTextureRef(src, slot).transform;
        }
    }
    p.visible.resize(model.nodes.size());
    for (size_t n = 0; n < model.nodes.size(); ++n) {
        p.visible[n] = model.nodes[n].visible ? 1 : 0;
    }
    p.lights = model.lights;
    p.cameras = model.cameras;
    return p;
}

namespace {

// One resolved (non-Off, non-Unsupported) channel at the wrapped time `t`.
void applyChannel(const asset::Animation& anim, const asset::AnimationChannel& c, const PointerTarget& tg, double t,
                  Pose& pose) {
    float v[4];
    const asset::AnimationSampler& smp = anim.samplers[c.sampler];
    const auto idx = static_cast<size_t>(tg.index);
    if (tg.kind == Kind::NodeWeights || tg.kind == Kind::MeshWeights) {
        // gltfAnimation.advance: the stride is the rest value's length.
        std::vector<float>& w = tg.kind == Kind::NodeWeights ? pose.nodes[idx].weights : pose.meshWeights[idx];
        if (!w.empty()) {
            sampleChannel(smp, false, static_cast<uint32_t>(w.size()), t, w);
        }
        return;
    }
    // gltfInterpolator.interpolate: slerp / normalize only when target.path is "rotation", not for a pointer.
    sampleChannel(smp, c.path == Path::Rotation, tg.components, t, v);
    switch (tg.kind) {
    case Kind::NodeTranslation: pose.nodes[idx].translation = {v[0], v[1], v[2]}; break;
    case Kind::NodeRotation: pose.nodes[idx].rotation = {v[0], v[1], v[2], v[3]}; break;
    case Kind::NodeScale: pose.nodes[idx].scale = {v[0], v[1], v[2]}; break;
    case Kind::MaterialBaseColorFactor: pose.materials[idx].baseColorFactor = {v[0], v[1], v[2], v[3]}; break;
    case Kind::MaterialMetallicFactor: pose.materials[idx].metallicFactor = v[0]; break;
    case Kind::MaterialRoughnessFactor: pose.materials[idx].roughnessFactor = v[0]; break;
    case Kind::MaterialEmissiveFactor: pose.materials[idx].emissiveFactor = {v[0], v[1], v[2]}; break;
    case Kind::MaterialAlphaCutoff: pose.materials[idx].alphaCutoff = v[0]; break;
    case Kind::MaterialNormalScale: pose.materials[idx].normalScale = v[0]; break;
    case Kind::MaterialOcclusionStrength: pose.materials[idx].occlusionStrength = v[0]; break;
    case Kind::MaterialEmissiveStrength: pose.materials[idx].emissiveStrength = v[0]; break;
    case Kind::MaterialIor: pose.materials[idx].ior = v[0]; break;
    // KHR_animation_pointer bool rule: 0 -> false, any other value -> true (Animation.h).
    case Kind::NodeVisible: pose.visible[idx] = v[0] != 0.0f ? 1 : 0; break;
    case Kind::MaterialExtValue: // plan F6 Task 5
        for (uint32_t k = 0; k < tg.components; ++k) {
            pose.materials[idx].ext[static_cast<size_t>(tg.slot) + k] = v[k];
        }
        break;
    case Kind::MaterialExtUvOffset: pose.materials[idx].extUv[static_cast<size_t>(tg.slot)].offset = {v[0], v[1]}; break;
    case Kind::MaterialExtUvRotation: pose.materials[idx].extUv[static_cast<size_t>(tg.slot)].rotation = v[0]; break;
    case Kind::MaterialExtUvScale: pose.materials[idx].extUv[static_cast<size_t>(tg.slot)].scale = {v[0], v[1]}; break;
    case Kind::MaterialUvOffset: pose.materials[idx].uv[static_cast<size_t>(tg.slot)].offset = {v[0], v[1]}; break;
    case Kind::MaterialUvRotation: pose.materials[idx].uv[static_cast<size_t>(tg.slot)].rotation = v[0]; break;
    case Kind::MaterialUvScale: pose.materials[idx].uv[static_cast<size_t>(tg.slot)].scale = {v[0], v[1]}; break;
    case Kind::LightColor: pose.lights[idx].color = {v[0], v[1], v[2]}; break;
    case Kind::LightIntensity: pose.lights[idx].intensity = v[0]; break;
    case Kind::LightRange: pose.lights[idx].range = v[0]; break;
    case Kind::LightSpotInner: pose.lights[idx].innerConeAngle = v[0]; break;
    case Kind::LightSpotOuter: pose.lights[idx].outerConeAngle = v[0]; break;
    case Kind::CameraYfov: pose.cameras[idx].yfov = v[0]; break;
    case Kind::CameraAspectRatio: pose.cameras[idx].aspectRatio = v[0]; break;
    case Kind::CameraXmag: pose.cameras[idx].xmag = v[0]; break;
    case Kind::CameraYmag: pose.cameras[idx].ymag = v[0]; break;
    case Kind::CameraZnear: pose.cameras[idx].znear = v[0]; break;
    case Kind::CameraZfar: pose.cameras[idx].zfar = v[0]; break;
    default: break;
    }
}

} // namespace

ChannelTargets channelTargets(const asset::ModelData& model) {
    ChannelTargets out(model.animations.size());
    for (size_t a = 0; a < model.animations.size(); ++a) {
        const asset::Animation& anim = model.animations[a];
        out[a].reserve(anim.channels.size());
        for (const asset::AnimationChannel& c : anim.channels) {
            out[a].push_back(channelTarget(model, anim, c));
        }
    }
    return out;
}

void applyAnimations(const asset::ModelData& model, std::span<const uint32_t> active, double time, bool loop,
                     Pose& pose) {
    for (const uint32_t a : active) {
        if (a >= model.animations.size()) {
            continue;
        }
        const asset::Animation& anim = model.animations[a];
        const double t = wrapTime(time, animationDuration(anim), loop);
        for (const asset::AnimationChannel& c : anim.channels) {
            const PointerTarget tg = channelTarget(model, anim, c);
            if (tg.kind != Kind::Unsupported) {
                applyChannel(anim, c, tg, t, pose);
            }
        }
    }
}

void applyAnimations(const asset::ModelData& model, const ChannelTargets& targets, std::span<const uint32_t> active,
                     double time, bool loop, Pose& pose) {
    for (const uint32_t a : active) {
        if (a < model.animations.size()) {
            applyAnimationAt(model, targets, a, wrapTime(time, animationDuration(model.animations[a]), loop), pose);
        }
    }
}

void applyAnimationAt(const asset::ModelData& model, const ChannelTargets& targets, uint32_t animation, double effectiveTime,
                      Pose& pose) {
    if (animation >= model.animations.size() || animation >= targets.size()) {
        return;
    }
    const asset::Animation& anim = model.animations[animation];
    for (size_t i = 0; i < anim.channels.size() && i < targets[animation].size(); ++i) {
        const PointerTarget& tg = targets[animation][i];
        if (tg.kind != Kind::Unsupported) {
            applyChannel(anim, anim.channels[i], tg, effectiveTime, pose);
        }
    }
}

} // namespace eng::scene


namespace eng::scene {

// --- animation layers (plan F4 Task 7) --------------------------------------------------------------------------------

ResolvedLayer resolveLayer(const asset::ModelData& model, uint32_t animation, double time, bool loop, float weight,
                           std::span<const uint32_t> maskRoots, std::span<const uint32_t> maskExclude) {
    ResolvedLayer l;
    l.animation = animation;
    l.time = time;
    l.loop = loop;
    l.weight = weight;
    l.fullBody = maskRoots.empty();
    const size_t n = model.nodes.size();
    l.mask.assign(n, l.fullBody ? 1 : 0);
    // Sets the subtree of `root` to `value`, iteratively (deep chains; the loader rejects cycles).
    std::vector<uint32_t> stack;
    const auto mark = [&](uint32_t root, uint8_t value) {
        if (root >= n) {
            return;
        }
        stack.assign(1, root);
        while (!stack.empty()) {
            const uint32_t v = stack.back();
            stack.pop_back();
            l.mask[v] = value;
            for (const int c : model.nodes[v].children) {
                if (c >= 0 && static_cast<size_t>(c) < n) {
                    stack.push_back(static_cast<uint32_t>(c));
                }
            }
        }
    };
    for (const uint32_t r : maskRoots) {
        mark(r, 1);
    }
    for (const uint32_t e : maskExclude) {
        mark(e, 0);
    }
    return l;
}

std::span<float> poseValues(Pose& pose, const PointerTarget& tg) {
    const auto i = static_cast<size_t>(tg.index);
    switch (tg.kind) {
    case Kind::NodeTranslation: return pose.nodes[i].translation;
    case Kind::NodeRotation: return pose.nodes[i].rotation;
    case Kind::NodeScale: return pose.nodes[i].scale;
    case Kind::NodeWeights: return pose.nodes[i].weights;
    case Kind::MeshWeights: return pose.meshWeights[i];
    case Kind::MaterialBaseColorFactor: return pose.materials[i].baseColorFactor;
    case Kind::MaterialMetallicFactor: return {&pose.materials[i].metallicFactor, 1};
    case Kind::MaterialRoughnessFactor: return {&pose.materials[i].roughnessFactor, 1};
    case Kind::MaterialEmissiveFactor: return pose.materials[i].emissiveFactor;
    case Kind::MaterialAlphaCutoff: return {&pose.materials[i].alphaCutoff, 1};
    case Kind::MaterialNormalScale: return {&pose.materials[i].normalScale, 1};
    case Kind::MaterialOcclusionStrength: return {&pose.materials[i].occlusionStrength, 1};
    case Kind::MaterialEmissiveStrength: return {&pose.materials[i].emissiveStrength, 1};
    case Kind::MaterialIor: return {&pose.materials[i].ior, 1};
    case Kind::MaterialExtValue: // plan F6 Task 5
        return std::span<float>(pose.materials[i].ext).subspan(static_cast<size_t>(tg.slot), tg.components);
    case Kind::MaterialExtUvOffset: return pose.materials[i].extUv[static_cast<size_t>(tg.slot)].offset;
    case Kind::MaterialExtUvRotation: return {&pose.materials[i].extUv[static_cast<size_t>(tg.slot)].rotation, 1};
    case Kind::MaterialExtUvScale: return pose.materials[i].extUv[static_cast<size_t>(tg.slot)].scale;
    case Kind::MaterialUvOffset: return pose.materials[i].uv[static_cast<size_t>(tg.slot)].offset;
    case Kind::MaterialUvRotation: return {&pose.materials[i].uv[static_cast<size_t>(tg.slot)].rotation, 1};
    case Kind::MaterialUvScale: return pose.materials[i].uv[static_cast<size_t>(tg.slot)].scale;
    case Kind::LightColor: return pose.lights[i].color;
    case Kind::LightIntensity: return {&pose.lights[i].intensity, 1};
    case Kind::LightRange: return {&pose.lights[i].range, 1};
    case Kind::LightSpotInner: return {&pose.lights[i].innerConeAngle, 1};
    case Kind::LightSpotOuter: return {&pose.lights[i].outerConeAngle, 1};
    case Kind::CameraYfov: return {&pose.cameras[i].yfov, 1};
    case Kind::CameraAspectRatio: return {&pose.cameras[i].aspectRatio, 1};
    case Kind::CameraXmag: return {&pose.cameras[i].xmag, 1};
    case Kind::CameraYmag: return {&pose.cameras[i].ymag, 1};
    case Kind::CameraZnear: return {&pose.cameras[i].znear, 1};
    case Kind::CameraZfar: return {&pose.cameras[i].zfar, 1};
    default: return {};
    }
}

namespace {

// The node whose mask bit decides whether a layer applies a channel (Animation.h applyLayers); -1 = none.
int ownerNode(const asset::AnimationChannel& c, const PointerTarget& tg, const std::vector<int>& lightNode,
              const std::vector<int>& cameraNode) {
    const auto i = static_cast<size_t>(tg.index);
    switch (tg.kind) {
    case Kind::NodeTranslation:
    case Kind::NodeRotation:
    case Kind::NodeScale:
    case Kind::NodeWeights:
    case Kind::NodeVisible: return tg.index;
    case Kind::MeshWeights: return c.path == Path::Pointer ? -1 : c.node; // a core weights channel: its node
    case Kind::LightColor:
    case Kind::LightIntensity:
    case Kind::LightRange:
    case Kind::LightSpotInner:
    case Kind::LightSpotOuter: return i < lightNode.size() ? lightNode[i] : -1;
    case Kind::CameraYfov:
    case Kind::CameraAspectRatio:
    case Kind::CameraXmag:
    case Kind::CameraYmag:
    case Kind::CameraZnear:
    case Kind::CameraZfar: return i < cameraNode.size() ? cameraNode[i] : -1;
    default: return -1;
    }
}

// One resolved channel of a layer with 0 < weight < 1: sampled as applyChannel does, then blended into the pose
// (rotation: shortest-path normalized slerp from the current value; everything else: lerp).
void blendChannel(const asset::Animation& anim, const asset::AnimationChannel& c, const PointerTarget& tg, double t,
                  float weight, Pose& pose, std::vector<float>& scratch) {
    if (tg.kind == Kind::NodeVisible) {
        // A bool cannot be interpolated (Animation.h applyLayers): assigned at weight >= 0.5, kept below.
        if (weight >= 0.5f) {
            applyChannel(anim, c, tg, t, pose);
        }
        return;
    }
    const std::span<float> cur = poseValues(pose, tg);
    if (cur.empty()) {
        return;
    }
    const asset::AnimationSampler& smp = anim.samplers[c.sampler];
    const bool weights = tg.kind == Kind::NodeWeights || tg.kind == Kind::MeshWeights;
    const auto stride = static_cast<uint32_t>(weights ? cur.size() : tg.components);
    if (stride == 0 || stride > cur.size()) {
        return;
    }
    scratch.assign(std::max<size_t>(stride, 4), 0.0f);
    sampleChannel(smp, c.path == Path::Rotation, stride, t, scratch);
    if (tg.kind == Kind::NodeRotation && stride == 4) {
        float q0[4] = {cur[0], cur[1], cur[2], cur[3]};
        float q1[4] = {scratch[0], scratch[1], scratch[2], scratch[3]};
        slerpQuat(q0, q1, weight, cur);
        return;
    }
    for (uint32_t k = 0; k < stride; ++k) {
        cur[k] = cur[k] + (scratch[k] - cur[k]) * weight;
    }
}

} // namespace

void applyLayers(const asset::ModelData& model, const ChannelTargets& targets, std::span<const ResolvedLayer> layers,
                 Pose& pose) {
    // gltfCamera.initGl / the light node: the first node (index order) that references a camera / light.
    std::vector<int> lightNode(model.lights.size(), -1), cameraNode(model.cameras.size(), -1);
    for (size_t n = 0; n < model.nodes.size(); ++n) {
        const asset::Node& node = model.nodes[n];
        if (node.light >= 0 && static_cast<size_t>(node.light) < lightNode.size() && lightNode[node.light] < 0) {
            lightNode[node.light] = static_cast<int>(n);
        }
        if (node.camera >= 0 && static_cast<size_t>(node.camera) < cameraNode.size() && cameraNode[node.camera] < 0) {
            cameraNode[node.camera] = static_cast<int>(n);
        }
    }
    std::vector<float> scratch;
    for (const ResolvedLayer& layer : layers) {
        if (!(layer.weight > 0.0f) || layer.animation >= model.animations.size() ||
            layer.animation >= targets.size()) {
            continue; // weight 0 changes nothing
        }
        const asset::Animation& anim = model.animations[layer.animation];
        const double t = wrapTime(layer.time, animationDuration(anim), layer.loop);
        const std::vector<PointerTarget>& tgs = targets[layer.animation];
        for (size_t i = 0; i < anim.channels.size() && i < tgs.size(); ++i) {
            const PointerTarget& tg = tgs[i];
            if (tg.kind == Kind::Unsupported) {
                continue;
            }
            const asset::AnimationChannel& c = anim.channels[i];
            const int owner = ownerNode(c, tg, lightNode, cameraNode);
            const bool inside = owner >= 0 ? static_cast<size_t>(owner) < layer.mask.size() && layer.mask[owner] != 0
                                           : layer.fullBody;
            if (!inside) {
                continue;
            }
            if (layer.weight >= 1.0f) {
                applyChannel(anim, c, tg, t, pose); // weight 1: the sampled value exactly
            } else {
                blendChannel(anim, c, tg, t, layer.weight, pose, scratch);
            }
        }
    }
}

void applyLayers(const asset::ModelData& model, std::span<const ResolvedLayer> layers, Pose& pose) {
    applyLayers(model, channelTargets(model), layers, pose);
}

} // namespace eng::scene
