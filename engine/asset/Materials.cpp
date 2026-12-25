// Material extensions, KHR_texture_transform, KHR_materials_variants, KHR_node_visibility and EXT_mesh_gpu_instancing
// (plan F6 Task 2): fastgltf v1.0.1's parse -> ModelData. fastgltf parses every extension here except
// KHR_materials_retroreflection, which is read from the material's raw "extensions" JSON.
//
// Hostile data (plan F6 Review Focus 1; fixtures tests/assets/f06/bad, scripts/make_f06_assets.py): a value the pinned
// glTF-Validator (2.0.0-dev.3.10) reports as an error is exit 2 here (the F3 parity rule): a factor outside its schema
// range (VALUE_NOT_IN_RANGE), ior in (0, 1), attenuationDistance <= 0, an index out of range (UNRESOLVED_REFERENCE), a
// variant mapped twice in one primitive (KHR_MATERIALS_VARIANTS_NON_UNIQUE_VARIANT). Values of extensions the validator
// does not check (KHR_materials_retroreflection, EXT_mesh_gpu_instancing: UNSUPPORTED_EXTENSION) and values it accepts
// are warnings with a safe value. Schema ranges: the extension schemas at KhronosGroup/glTF da88a3b.
#include "Internal.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <set>

namespace eng::asset {

std::vector<MaterialTextureSlot> extensionTextureSlots(const Material& m) {
    std::vector<MaterialTextureSlot> out;
    const auto add = [&](const TextureRef& t, bool srgb, const char* name) { out.push_back({&t, srgb, name}); };
    if (m.clearcoat) {
        add(m.clearcoat->texture, false, "KHR_materials_clearcoat.clearcoatTexture");
        add(m.clearcoat->roughnessTexture, false, "KHR_materials_clearcoat.clearcoatRoughnessTexture");
        add(m.clearcoat->normalTexture, false, "KHR_materials_clearcoat.clearcoatNormalTexture");
    }
    if (m.sheen) {
        add(m.sheen->colorTexture, true, "KHR_materials_sheen.sheenColorTexture");
        add(m.sheen->roughnessTexture, false, "KHR_materials_sheen.sheenRoughnessTexture");
    }
    if (m.specular) {
        add(m.specular->texture, false, "KHR_materials_specular.specularTexture");
        add(m.specular->colorTexture, true, "KHR_materials_specular.specularColorTexture");
    }
    if (m.iridescence) {
        add(m.iridescence->texture, false, "KHR_materials_iridescence.iridescenceTexture");
        add(m.iridescence->thicknessTexture, false, "KHR_materials_iridescence.iridescenceThicknessTexture");
    }
    if (m.anisotropy) {
        add(m.anisotropy->texture, false, "KHR_materials_anisotropy.anisotropyTexture");
    }
    if (m.transmission) {
        add(m.transmission->texture, false, "KHR_materials_transmission.transmissionTexture");
    }
    if (m.volume) {
        add(m.volume->thicknessTexture, false, "KHR_materials_volume.thicknessTexture");
    }
    if (m.diffuseTransmission) {
        add(m.diffuseTransmission->texture, false, "KHR_materials_diffuse_transmission.diffuseTransmissionTexture");
        add(m.diffuseTransmission->colorTexture, true, "KHR_materials_diffuse_transmission.diffuseTransmissionColorTexture");
    }
    if (m.retroreflection) {
        add(m.retroreflection->retroreflectionTexture, false, "KHR_materials_retroreflection.retroreflectionTexture");
    }
    return out;
}

namespace detail {

namespace {

constexpr float kInf = std::numeric_limits<float>::infinity();

// Range checks of one material extension: the first violation is kept as the exit-2 error.
struct Checker {
    std::string where; // "material <i>"
    Result<void> err;

    void fail(std::string m) {
        if (err) {
            err = std::unexpected(detail::fail(std::format("{}: {}", where, m)));
        }
    }
    static std::string bound(float v) { return std::isinf(v) ? "inf" : std::format("{}", v); }
    void range(std::string_view ext, std::string_view name, float v, float lo, float hi) {
        if (!(std::isfinite(v) && v >= lo && v <= hi)) {
            fail(std::format("{}.{} {} outside [{}, {}{}", ext, name, v, bound(lo), bound(hi), std::isinf(hi) ? ")" : "]"));
        }
    }
    void range3(std::string_view ext, std::string_view name, const fastgltf::math::nvec3& v, float lo, float hi) {
        for (size_t i = 0; i < 3; ++i) {
            range(ext, std::format("{}[{}]", name, i), v[i], lo, hi);
        }
    }
};

Vec3 vec3(const fastgltf::math::nvec3& v) {
    return {v[0], v[1], v[2]};
}

} // namespace

void applyTextureTransform(const Context& c, const fastgltf::TextureInfo& t, const std::string& what, TextureRef& r) {
    if (!t.transform) {
        return;
    }
    const fastgltf::TextureTransform& x = *t.transform;
    TextureTransform o;
    o.present = true;
    o.offset = {x.uvOffset[0], x.uvOffset[1]};
    o.scale = {x.uvScale[0], x.uvScale[1]};
    o.rotation = x.rotation;
    // JSON has no NaN / Infinity and fastgltf refuses an out-of-range number, so these stay finite; kept defensive.
    if (!std::isfinite(o.offset[0]) || !std::isfinite(o.offset[1]) || !std::isfinite(o.scale[0]) ||
        !std::isfinite(o.scale[1]) || !std::isfinite(o.rotation)) {
        c.warn(std::format("{}: KHR_texture_transform has a non-finite value: identity used", what));
        o = TextureTransform{};
        o.present = true;
    }
    if (o.scale[0] == 0.0f || o.scale[1] == 0.0f) {
        c.warn(std::format("{}: KHR_texture_transform scale ({}, {}) has a 0 component: the texture is sampled along "
                           "a constant coordinate",
                           what, o.scale[0], o.scale[1]));
    }
    // A huge angle keeps its value modulo 2 pi (cos / sin of the reduced angle; the matrix stays finite either way).
    constexpr double kTwoPi = 2.0 * std::numbers::pi;
    if (std::abs(o.rotation) > 1.0e6f) {
        const float reduced = static_cast<float>(std::remainder(static_cast<double>(o.rotation), kTwoPi));
        c.warn(std::format("{}: KHR_texture_transform rotation {} reduced to {} (modulo 2 pi)", what, o.rotation, reduced));
        o.rotation = reduced;
    }
    if (x.texCoordIndex) {
        o.texCoord = static_cast<int>(*x.texCoordIndex);
        r.texCoord = static_cast<uint32_t>(*x.texCoordIndex);
    }
    r.transform = o;
}

namespace {

// A textureInfo from raw JSON (an extension fastgltf does not parse). Malformed -> warning, no texture (the validator
// does not check these extensions).
TextureRef rawTextureRef(const Context& c, const nlohmann::json& j, const std::string& what) {
    if (!j.is_object() || !j.contains("index") || !j["index"].is_number_unsigned()) {
        c.warn(std::format("{}: not a textureInfo with an unsigned 'index': ignored", what));
        return {};
    }
    fastgltf::TextureInfo t{};
    t.textureIndex = j["index"].get<size_t>();
    t.texCoordIndex = 0;
    if (j.contains("texCoord")) {
        if (!j["texCoord"].is_number_unsigned()) {
            c.warn(std::format("{}: texCoord is not an unsigned integer: ignored", what));
            return {};
        }
        t.texCoordIndex = j["texCoord"].get<size_t>();
    }
    if (const auto e = j.find("extensions"); e != j.end() && e->is_object()) {
        if (const auto tt = e->find("KHR_texture_transform"); tt != e->end() && tt->is_object()) {
            fastgltf::TextureTransform x{};
            x.rotation = 0.0f;
            const auto num = [&](const nlohmann::json& v, float& out) {
                if (v.is_number()) {
                    out = v.get<float>();
                }
            };
            if (tt->contains("rotation")) {
                num((*tt)["rotation"], x.rotation);
            }
            for (const char* key : {"offset", "scale"}) {
                if (tt->contains(key) && (*tt)[key].is_array() && (*tt)[key].size() == 2) {
                    auto& v = std::string_view(key) == "offset" ? x.uvOffset : x.uvScale;
                    num((*tt)[key][0], v[0]);
                    num((*tt)[key][1], v[1]);
                }
            }
            if (tt->contains("texCoord") && (*tt)["texCoord"].is_number_unsigned()) {
                x.texCoordIndex = (*tt)["texCoord"].get<size_t>();
            }
            t.transform = x;
        }
    }
    if (t.textureIndex >= c.asset.textures.size()) {
        c.warn(std::format("{}: texture {} does not exist: ignored", what, t.textureIndex));
        return {};
    }
    Result<void> err;
    TextureRef r = textureRef(c, t, 1.0f, what, err);
    if (!err) {
        c.warn(std::format("{}: ignored", err.error().message));
        return {};
    }
    return r;
}

} // namespace

Result<void> convertMaterialExtensions(const Context& c, size_t index, const fastgltf::Material& s,
                                       const nlohmann::json* ext, Material& o) {
    Checker k{std::format("material {}", index), {}};
    Result<void> err;
    const auto tex = [&](const auto& info, std::string_view name, float scale = 1.0f) -> TextureRef {
        if (!info) {
            return {};
        }
        return textureRef(c, *info, scale, std::format("material {} {}", index, name), err);
    };
    const auto has = [&](const char* name) { return ext && ext->is_object() && ext->contains(name); };

    o.unlit = s.unlit;
    if (has("KHR_materials_emissive_strength")) {
        k.range("KHR_materials_emissive_strength", "emissiveStrength", s.emissiveStrength, 0.0f, kInf);
    }
    o.emissiveStrength = s.emissiveStrength;
    o.hasEmissiveStrength = has("KHR_materials_emissive_strength"); // plan F6 Task 3: the pointer's rest value
    o.hasIor = has("KHR_materials_ior");
    o.ior = s.ior;
    if (o.hasIor && !(std::isfinite(s.ior) && (s.ior == 0.0f || s.ior >= 1.0f))) {
        k.fail(std::format("KHR_materials_ior.ior {} is neither 0 nor >= 1", s.ior));
    }
    o.hasDispersion = has("KHR_materials_dispersion"); // plan F6 Task 4
    if (has("KHR_materials_dispersion")) {
        k.range("KHR_materials_dispersion", "dispersion", s.dispersion, 0.0f, kInf);
    }
    o.dispersion = s.dispersion;

    if (s.clearcoat) {
        const auto& x = *s.clearcoat;
        k.range("KHR_materials_clearcoat", "clearcoatFactor", x.clearcoatFactor, 0.0f, 1.0f);
        k.range("KHR_materials_clearcoat", "clearcoatRoughnessFactor", x.clearcoatRoughnessFactor, 0.0f, 1.0f);
        Clearcoat v;
        v.factor = x.clearcoatFactor;
        v.roughnessFactor = x.clearcoatRoughnessFactor;
        v.texture = tex(x.clearcoatTexture, "KHR_materials_clearcoat.clearcoatTexture");
        v.roughnessTexture = tex(x.clearcoatRoughnessTexture, "KHR_materials_clearcoat.clearcoatRoughnessTexture");
        if (x.clearcoatNormalTexture) {
            v.normalTexture = tex(x.clearcoatNormalTexture, "KHR_materials_clearcoat.clearcoatNormalTexture",
                                  x.clearcoatNormalTexture->scale);
        }
        o.clearcoat = v;
    }
    if (s.sheen) {
        const auto& x = *s.sheen;
        k.range3("KHR_materials_sheen", "sheenColorFactor", x.sheenColorFactor, 0.0f, 1.0f);
        k.range("KHR_materials_sheen", "sheenRoughnessFactor", x.sheenRoughnessFactor, 0.0f, 1.0f);
        Sheen v;
        v.colorFactor = vec3(x.sheenColorFactor);
        v.roughnessFactor = x.sheenRoughnessFactor;
        v.colorTexture = tex(x.sheenColorTexture, "KHR_materials_sheen.sheenColorTexture");
        v.roughnessTexture = tex(x.sheenRoughnessTexture, "KHR_materials_sheen.sheenRoughnessTexture");
        o.sheen = v;
    }
    if (s.specular) {
        const auto& x = *s.specular;
        k.range("KHR_materials_specular", "specularFactor", x.specularFactor, 0.0f, 1.0f);
        k.range3("KHR_materials_specular", "specularColorFactor", x.specularColorFactor, 0.0f, kInf);
        Specular v;
        v.factor = x.specularFactor;
        v.colorFactor = vec3(x.specularColorFactor);
        v.texture = tex(x.specularTexture, "KHR_materials_specular.specularTexture");
        v.colorTexture = tex(x.specularColorTexture, "KHR_materials_specular.specularColorTexture");
        o.specular = v;
    }
    if (s.iridescence) {
        const auto& x = *s.iridescence;
        constexpr std::string_view e = "KHR_materials_iridescence";
        k.range(e, "iridescenceFactor", x.iridescenceFactor, 0.0f, 1.0f);
        k.range(e, "iridescenceIor", x.iridescenceIor, 1.0f, kInf);
        k.range(e, "iridescenceThicknessMinimum", x.iridescenceThicknessMinimum, 0.0f, kInf);
        k.range(e, "iridescenceThicknessMaximum", x.iridescenceThicknessMaximum, 0.0f, kInf);
        if (x.iridescenceThicknessMinimum > x.iridescenceThicknessMaximum) {
            // Valid per schema (the validator gives only an info): Sample-Viewer's mix(min, max, texture.g) runs
            // backwards, which stays finite. Kept as written, as Sample-Viewer.
            c.warn(std::format("material {}: KHR_materials_iridescence.iridescenceThicknessMinimum {} > "
                               "iridescenceThicknessMaximum {}: the thickness texture maps backwards",
                               index, x.iridescenceThicknessMinimum, x.iridescenceThicknessMaximum));
        }
        Iridescence v;
        v.factor = x.iridescenceFactor;
        v.ior = x.iridescenceIor;
        v.thicknessMin = x.iridescenceThicknessMinimum;
        v.thicknessMax = x.iridescenceThicknessMaximum;
        v.texture = tex(x.iridescenceTexture, "KHR_materials_iridescence.iridescenceTexture");
        v.thicknessTexture = tex(x.iridescenceThicknessTexture, "KHR_materials_iridescence.iridescenceThicknessTexture");
        o.iridescence = v;
    }
    if (s.anisotropy) {
        const auto& x = *s.anisotropy;
        k.range("KHR_materials_anisotropy", "anisotropyStrength", x.anisotropyStrength, 0.0f, 1.0f);
        Anisotropy v;
        v.strength = x.anisotropyStrength;
        v.rotation = x.anisotropyRotation;
        v.texture = tex(x.anisotropyTexture, "KHR_materials_anisotropy.anisotropyTexture");
        o.anisotropy = v;
    }
    if (s.transmission) {
        const auto& x = *s.transmission;
        k.range("KHR_materials_transmission", "transmissionFactor", x.transmissionFactor, 0.0f, 1.0f);
        Transmission v;
        v.factor = x.transmissionFactor;
        v.texture = tex(x.transmissionTexture, "KHR_materials_transmission.transmissionTexture");
        o.transmission = v;
    }
    if (s.volume) {
        const auto& x = *s.volume;
        k.range("KHR_materials_volume", "thicknessFactor", x.thicknessFactor, 0.0f, kInf);
        k.range3("KHR_materials_volume", "attenuationColor", x.attenuationColor, 0.0f, 1.0f);
        if (!(x.attenuationDistance > 0.0f)) { // +inf (absent) passes; NaN fails
            k.fail(std::format("KHR_materials_volume.attenuationDistance {} must be > 0", x.attenuationDistance));
        }
        Volume v;
        v.thicknessFactor = x.thicknessFactor;
        v.attenuationDistance = x.attenuationDistance;
        v.attenuationColor = vec3(x.attenuationColor);
        v.thicknessTexture = tex(x.thicknessTexture, "KHR_materials_volume.thicknessTexture");
        o.volume = v;
    }
    if (s.diffuseTransmission) {
        const auto& x = *s.diffuseTransmission;
        constexpr std::string_view e = "KHR_materials_diffuse_transmission";
        k.range(e, "diffuseTransmissionFactor", x.diffuseTransmissionFactor, 0.0f, 1.0f);
        k.range3(e, "diffuseTransmissionColorFactor", x.diffuseTransmissionColorFactor, 0.0f, 1.0f);
        DiffuseTransmission v;
        v.factor = x.diffuseTransmissionFactor;
        v.colorFactor = vec3(x.diffuseTransmissionColorFactor);
        v.texture = tex(x.diffuseTransmissionTexture, "KHR_materials_diffuse_transmission.diffuseTransmissionTexture");
        v.colorTexture =
            tex(x.diffuseTransmissionColorTexture, "KHR_materials_diffuse_transmission.diffuseTransmissionColorTexture");
        o.diffuseTransmission = v;
    }
    // KHR_materials_retroreflection: not parsed by fastgltf v1.0.1; read from the raw JSON. The pinned validator does
    // not check it (UNSUPPORTED_EXTENSION), so a bad value is a warning with a clamp.
    if (has("KHR_materials_retroreflection")) {
        const nlohmann::json& j = (*ext)["KHR_materials_retroreflection"];
        const std::string what = std::format("material {} KHR_materials_retroreflection", index);
        Retroreflection v;
        if (!j.is_object()) {
            c.warn(what + ": not an object: ignored");
        } else {
            if (const auto f = j.find("retroreflectionFactor"); f != j.end()) {
                if (!f->is_number()) {
                    c.warn(what + ".retroreflectionFactor is not a number: default 0 used");
                } else {
                    const double d = f->get<double>();
                    const float clamped = static_cast<float>(std::clamp(std::isfinite(d) ? d : 0.0, 0.0, 1.0));
                    if (!(d >= 0.0 && d <= 1.0)) {
                        c.warn(std::format("{}.retroreflectionFactor {} outside [0, 1]: clamped to {}", what, d, clamped));
                    }
                    v.retroreflectionFactor = clamped;
                }
            }
            if (const auto t = j.find("retroreflectionTexture"); t != j.end()) {
                v.retroreflectionTexture = rawTextureRef(c, *t, what + ".retroreflectionTexture");
            }
            o.retroreflection = v;
        }
    }
    if (!err) {
        return err;
    }
    return k.err;
}

Result<void> convertPrimitiveVariants(const Context& c, size_t mesh, size_t prim, const fastgltf::Primitive& in,
                                      size_t materialCount, Primitive& out) {
    const std::string where = std::format("mesh {} primitive {}", mesh, prim);
    if (in.mappings.empty()) {
        return {};
    }
    out.variantMaterials.assign(in.mappings.size(), -1);
    for (size_t v = 0; v < in.mappings.size(); ++v) {
        if (in.mappings[v]) {
            if (*in.mappings[v] >= materialCount) {
                return std::unexpected(fail(std::format("{}: KHR_materials_variants mapping material {} does not exist",
                                                        where, *in.mappings[v])));
            }
            out.variantMaterials[v] = static_cast<int>(*in.mappings[v]);
        }
    }
    // fastgltf keeps the last mapping of a variant named twice; the validator refuses it
    // (KHR_MATERIALS_VARIANTS_NON_UNIQUE_VARIANT), so the raw JSON is checked here.
    const nlohmann::json* meshes = nullptr;
    if (const auto it = c.json.find("meshes"); it != c.json.end() && it->is_array()) {
        meshes = &*it;
    }
    if (meshes && mesh < meshes->size()) {
        const nlohmann::json& m = (*meshes)[mesh];
        const auto ps = m.find("primitives");
        if (ps != m.end() && ps->is_array() && prim < ps->size()) {
            const nlohmann::json& p = (*ps)[prim];
            const auto e = p.find("extensions");
            if (e != p.end() && e->is_object()) {
                const auto mv = e->find("KHR_materials_variants");
                if (mv != e->end() && mv->is_object() && mv->contains("mappings") && (*mv)["mappings"].is_array()) {
                    std::set<uint64_t> seen;
                    for (const auto& mapping : (*mv)["mappings"]) {
                        if (!mapping.is_object() || !mapping.contains("variants") || !mapping["variants"].is_array()) {
                            continue;
                        }
                        for (const auto& v : mapping["variants"]) {
                            if (v.is_number_unsigned() && !seen.insert(v.get<uint64_t>()).second) {
                                return std::unexpected(fail(std::format(
                                    "{}: KHR_materials_variants variant {} is mapped twice", where, v.get<uint64_t>())));
                            }
                        }
                    }
                }
            }
        }
    }
    return {};
}

const nlohmann::json* nodeExtensionValue(const nlohmann::json& node, const char* extension, const char* key) {
    if (!node.is_object()) {
        return nullptr;
    }
    const auto ext = node.find("extensions");
    if (ext == node.end() || !ext->is_object()) {
        return nullptr;
    }
    const auto object = ext->find(extension);
    if (object == ext->end() || !object->is_object()) {
        return nullptr;
    }
    const auto v = object->find(key);
    return v == object->end() ? nullptr : &*v;
}

Result<void> convertNodeExtensions(const Context& c, size_t index, const fastgltf::Node& s, Node& o) {
    // KHR_node_visibility: fastgltf's value; from the raw JSON instead when a node of the file has a non-boolean
    // `visible` (the loader warned and parsed without the extension): a boolean is used, anything else is true.
    o.visible = s.visible;
    if (const auto jn = c.json.find("nodes"); jn != c.json.end() && jn->is_array() && index < jn->size()) {
        if (const nlohmann::json* v = nodeExtensionValue((*jn)[index], "KHR_node_visibility", "visible")) {
            o.visible = v->is_boolean() ? v->get<bool>() : true;
        }
        // Plan F16 Task 1: the same rule; loadGltf warned about a non-boolean.
        const auto flag = [&](const char* extension, const char* key) {
            const nlohmann::json* v = nodeExtensionValue((*jn)[index], extension, key);
            return v && v->is_boolean() ? v->get<bool>() : true;
        };
        o.hoverable = flag("KHR_node_hoverability", "hoverable");
        o.selectable = flag("KHR_node_selectability", "selectable");
    }
    if (s.instancingAttributes.empty()) {
        return {};
    }
    const std::string what = std::format("node {} EXT_mesh_gpu_instancing", index);
    // The pinned validator does not check EXT_mesh_gpu_instancing (UNSUPPORTED_EXTENSION): a malformed attribute is a
    // warning and the node draws without instancing; an index out of range is still exit 2 (never an out-of-range read).
    std::vector<float> trs[3];
    const char* names[3] = {"TRANSLATION", "ROTATION", "SCALE"};
    const uint32_t comps[3] = {3, 4, 3};
    std::vector<size_t> counts;
    std::vector<std::string> countText;
    for (int a = 0; a < 3; ++a) {
        const auto it = std::find_if(s.instancingAttributes.begin(), s.instancingAttributes.end(),
                                     [&](const fastgltf::Attribute& x) { return x.name == names[a]; });
        if (it == s.instancingAttributes.end()) {
            continue;
        }
        if (it->accessorIndex >= c.asset.accessors.size()) {
            return std::unexpected(fail(std::format("{}: {} accessor {} does not exist", what, names[a], it->accessorIndex)));
        }
        uint32_t components = 0;
        auto f = readFloats(c, it->accessorIndex, components);
        if (!f) {
            return std::unexpected(f.error());
        }
        if (components != comps[a]) {
            c.warn(std::format("{}: {} has {} components, expected {}: drawn without instancing", what, names[a],
                               components, comps[a]));
            return {};
        }
        if (!std::all_of(f->begin(), f->end(), [](float v) { return std::isfinite(v); })) {
            c.warn(std::format("{}: {} has a non-finite value: drawn without instancing", what, names[a]));
            return {};
        }
        trs[a] = std::move(*f);
        counts.push_back(trs[a].size() / comps[a]);
        countText.push_back(std::to_string(counts.back()));
    }
    if (counts.empty()) {
        return {};
    }
    size_t n = *std::min_element(counts.begin(), counts.end());
    if (*std::max_element(counts.begin(), counts.end()) != n) {
        std::string list;
        for (size_t i = 0; i < countText.size(); ++i) {
            list += (i ? ", " : "") + countText[i];
        }
        c.warn(std::format("{}: EXT_mesh_gpu_instancing attributes have different counts ({}): the first {} instances "
                           "are used",
                           std::format("node {}", index), list, n));
    }
    if (n > c.options.maxInstances) {
        c.warn(std::format("{}: {} instances exceed r.Asset.MaxInstances ({}): the first {} are used", what, n,
                           c.options.maxInstances, c.options.maxInstances));
        n = c.options.maxInstances;
    }
    o.instances.resize(n);
    for (size_t i = 0; i < n; ++i) {
        float t[3] = {0, 0, 0}, q[4] = {0, 0, 0, 1}, sc[3] = {1, 1, 1};
        if (!trs[0].empty()) {
            std::copy_n(trs[0].begin() + static_cast<ptrdiff_t>(i * 3), 3, t);
        }
        if (!trs[1].empty()) {
            std::copy_n(trs[1].begin() + static_cast<ptrdiff_t>(i * 4), 4, q);
            const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            if (len > 0.0f) {
                for (float& v : q) {
                    v /= len;
                }
            } else {
                q[0] = q[1] = q[2] = 0.0f, q[3] = 1.0f;
            }
        }
        if (!trs[2].empty()) {
            std::copy_n(trs[2].begin() + static_cast<ptrdiff_t>(i * 3), 3, sc);
        }
        // Column-major T * R * S (glTF node TRS order).
        const float x = q[0], y = q[1], z = q[2], w = q[3];
        const float r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w),     2 * (x * z - y * w),
                            2 * (x * y - z * w),     1 - 2 * (x * x + z * z), 2 * (y * z + x * w),
                            2 * (x * z + y * w),     2 * (y * z - x * w),     1 - 2 * (x * x + y * y)};
        Mat4& m = o.instances[i];
        for (int col = 0; col < 3; ++col) {
            for (int row = 0; row < 3; ++row) {
                m[col * 4 + row] = r[col * 3 + row] * sc[col];
            }
            m[col * 4 + 3] = 0.0f;
        }
        m[12] = t[0], m[13] = t[1], m[14] = t[2], m[15] = 1.0f;
    }
    return {};
}

} // namespace detail

} // namespace eng::asset
