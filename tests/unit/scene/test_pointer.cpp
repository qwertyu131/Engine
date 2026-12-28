// KHR_animation_pointer targets (plan F4 Task 5, engine/scene/Animation.h resolvePointer / channelTarget): every
// pointer form of the plan, RFC 6901 escapes (split at '/', then ~1 -> '/', ~0 -> '~'), out-of-range indices and wrong
// component counts (Unsupported: "cannot animate <pointer>", as Sample-Renderer's gltfAnimation.advance "Cannot
// animate"), every pointer of the Sample-Assets that use them resolved (plan F6 Task 9: no Off rule is left), and
// applyAnimations on
// pointer channels (materials, lights, cameras; a pointer to a node rotation is interpolated component-wise, as
// gltfInterpolator.interpolate only slerps channels whose target.path is "rotation").
#include "SceneTestEnv.h"

#include "scene/Animation.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstring>
#include <fstream>
#include <set>

using namespace eng;
using namespace eng::scene::test;
using Kind = scene::PointerTarget::Kind;
// Plan F6 Task 9: resolvePointer's Off rule is gone; no Off kind is left (Unsupported follows the last camera kind).
static_assert(static_cast<int>(Kind::Unsupported) == static_cast<int>(Kind::CameraZfar) + 1,
              "plan F6 Task 9: no Off kind (a pointer resolves to a kind or is Unsupported)");

namespace {

// Two nodes (node 1 has weights (0.25, 0.75)), one mesh with weights (0, 1), material 0 with a normal and an occlusion
// texture, material 1 without, light 0 point (range 5), light 1 spot (no range), camera 0 perspective (aspectRatio
// 1.5, zfar 100), camera 1 orthographic.
asset::ModelData model() {
    asset::ModelData m;
    m.nodes.resize(2);
    m.nodes[1].weights = {0.25f, 0.75f};
    m.meshes.resize(1);
    m.meshes[0].weights = {0.0f, 1.0f};
    m.materials.resize(2);
    m.materials[0].normal.image = 0;
    m.materials[0].normal.scale = 0.5f;
    m.materials[0].occlusion.image = 0;
    m.materials[0].occlusion.scale = 0.25f;
    m.lights.resize(2);
    m.lights[0].type = asset::Light::Type::Point;
    m.lights[0].range = 5.0f;
    m.lights[1].type = asset::Light::Type::Spot;
    m.cameras.resize(2);
    m.cameras[0].type = asset::Camera::Type::Perspective;
    m.cameras[0].yfov = 0.5f;
    m.cameras[0].aspectRatio = 1.5f;
    m.cameras[0].znear = 0.1f;
    m.cameras[0].zfar = 100.0f;
    m.cameras[1].type = asset::Camera::Type::Orthographic;
    m.cameras[1].xmag = 2.0f;
    m.cameras[1].ymag = 1.0f;
    m.cameras[1].znear = 0.01f;
    m.cameras[1].zfar = 50.0f;
    return m;
}

void expect(const asset::ModelData& m, std::string_view ptr, Kind kind, int index, uint32_t components) {
    const scene::PointerTarget t = scene::resolvePointer(m, ptr);
    CAPTURE(ptr);
    CAPTURE(t.reason);
    CHECK(t.kind == kind);
    CHECK(t.index == index);
    CHECK(t.components == components);
}

// Every member bit for bit. Not a memcmp of the struct: TextureTransform ends with 3 padding bytes, and a copy need not keep
// them (it does not in the WebAssembly build).
void checkSameFactors(const scene::MaterialFactors& a, const scene::MaterialFactors& b) {
    const auto same = [](const auto& x, const auto& y) { return std::memcmp(&x, &y, sizeof(x)) == 0; }; // no padding inside
    CHECK(same(a.baseColorFactor, b.baseColorFactor));
    CHECK(same(a.metallicFactor, b.metallicFactor));
    CHECK(same(a.roughnessFactor, b.roughnessFactor));
    CHECK(same(a.emissiveFactor, b.emissiveFactor));
    CHECK(same(a.alphaCutoff, b.alphaCutoff));
    CHECK(same(a.normalScale, b.normalScale));
    CHECK(same(a.occlusionStrength, b.occlusionStrength));
    CHECK(same(a.emissiveStrength, b.emissiveStrength));
    CHECK(same(a.ior, b.ior));
    CHECK(same(a.ext, b.ext));
    const auto sameTransforms = [&](const auto& x, const auto& y) {
        for (size_t i = 0; i < x.size(); ++i) {
            CAPTURE(i);
            CHECK(same(x[i].offset, y[i].offset));
            CHECK(same(x[i].rotation, y[i].rotation));
            CHECK(same(x[i].scale, y[i].scale));
            CHECK(x[i].texCoord == y[i].texCoord);
            CHECK(x[i].present == y[i].present);
        }
    };
    sameTransforms(a.uv, b.uv);
    sameTransforms(a.extUv, b.extUv);
}

void unsupported(const asset::ModelData& m, std::string_view ptr) {
    const scene::PointerTarget t = scene::resolvePointer(m, ptr);
    CAPTURE(ptr);
    CHECK(t.kind == Kind::Unsupported);
    CHECK(t.reason.find("cannot animate " + std::string(ptr)) != std::string::npos);
}

// A pointer channel of animation 0 on one sampler (keys 0, 1; `values` = 2 keys of `comps` floats).
void addPointerChannel(asset::ModelData& m, std::string pointer, std::vector<float> values, uint32_t comps) {
    if (m.animations.empty()) {
        m.animations.resize(1);
    }
    asset::Animation& a = m.animations[0];
    asset::AnimationSampler s;
    s.input = {0.0f, 1.0f};
    s.output = std::move(values);
    s.outputComponents = comps;
    a.samplers.push_back(std::move(s));
    asset::AnimationChannel c;
    c.sampler = static_cast<int>(a.samplers.size() - 1);
    c.path = asset::AnimationChannel::Path::Pointer;
    c.pointer = std::move(pointer);
    a.channels.push_back(std::move(c));
}

} // namespace

TEST_SUITE("scene.pointer") {

TEST_CASE("splitPointer: split at '/', then unescape each segment (~1 -> '/', then ~0 -> '~', RFC 6901)") {
    CHECK(scene::splitPointer("/nodes/0/translation") == std::vector<std::string>{"nodes", "0", "translation"});
    CHECK(scene::splitPointer("/a~1b/c~0d/~01") == std::vector<std::string>{"a/b", "c~d", "~1"});
    CHECK(scene::splitPointer("/") == std::vector<std::string>{""});
}

TEST_CASE("node and mesh forms") {
    const asset::ModelData m = model();
    expect(m, "/nodes/1/translation", Kind::NodeTranslation, 1, 3);
    expect(m, "/nodes/0/rotation", Kind::NodeRotation, 0, 4);
    expect(m, "/nodes/1/scale", Kind::NodeScale, 1, 3);
    expect(m, "/nodes/1/weights", Kind::NodeWeights, 1, 2);
    expect(m, "/meshes/0/weights", Kind::MeshWeights, 0, 2);
    unsupported(m, "/nodes/0/weights"); // no rest value (Sample-Renderer skips it)
    unsupported(m, "/nodes/0/matrix");
    unsupported(m, "/nodes/0/name");
}

TEST_CASE("material forms") {
    const asset::ModelData m = model();
    expect(m, "/materials/0/pbrMetallicRoughness/baseColorFactor", Kind::MaterialBaseColorFactor, 0, 4);
    expect(m, "/materials/1/pbrMetallicRoughness/metallicFactor", Kind::MaterialMetallicFactor, 1, 1);
    expect(m, "/materials/1/pbrMetallicRoughness/roughnessFactor", Kind::MaterialRoughnessFactor, 1, 1);
    expect(m, "/materials/0/emissiveFactor", Kind::MaterialEmissiveFactor, 0, 3);
    expect(m, "/materials/1/alphaCutoff", Kind::MaterialAlphaCutoff, 1, 1);
    expect(m, "/materials/0/normalTexture/scale", Kind::MaterialNormalScale, 0, 1);
    expect(m, "/materials/0/occlusionTexture/strength", Kind::MaterialOcclusionStrength, 0, 1);
    unsupported(m, "/materials/1/normalTexture/scale");       // material 1 has no normal texture
    unsupported(m, "/materials/1/occlusionTexture/strength"); // nor an occlusion texture
    unsupported(m, "/materials/0/pbrMetallicRoughness/baseColorTexture");
}

TEST_CASE("light forms") {
    const asset::ModelData m = model();
    expect(m, "/extensions/KHR_lights_punctual/lights/0/color", Kind::LightColor, 0, 3);
    expect(m, "/extensions/KHR_lights_punctual/lights/1/intensity", Kind::LightIntensity, 1, 1);
    expect(m, "/extensions/KHR_lights_punctual/lights/0/range", Kind::LightRange, 0, 1);
    expect(m, "/extensions/KHR_lights_punctual/lights/1/spot/innerConeAngle", Kind::LightSpotInner, 1, 1);
    expect(m, "/extensions/KHR_lights_punctual/lights/1/spot/outerConeAngle", Kind::LightSpotOuter, 1, 1);
    unsupported(m, "/extensions/KHR_lights_punctual/lights/1/range");             // no range: no rest value
    unsupported(m, "/extensions/KHR_lights_punctual/lights/0/spot/innerConeAngle"); // a point light
    unsupported(m, "/extensions/KHR_lights_punctual/lights/2/color");
}

TEST_CASE("camera forms") {
    const asset::ModelData m = model();
    expect(m, "/cameras/0/perspective/yfov", Kind::CameraYfov, 0, 1);
    expect(m, "/cameras/0/perspective/aspectRatio", Kind::CameraAspectRatio, 0, 1);
    expect(m, "/cameras/0/perspective/znear", Kind::CameraZnear, 0, 1);
    expect(m, "/cameras/0/perspective/zfar", Kind::CameraZfar, 0, 1);
    expect(m, "/cameras/1/orthographic/xmag", Kind::CameraXmag, 1, 1);
    expect(m, "/cameras/1/orthographic/ymag", Kind::CameraYmag, 1, 1);
    expect(m, "/cameras/1/orthographic/znear", Kind::CameraZnear, 1, 1);
    expect(m, "/cameras/1/orthographic/zfar", Kind::CameraZfar, 1, 1);
    unsupported(m, "/cameras/0/orthographic/xmag"); // camera 0 is perspective
    unsupported(m, "/cameras/1/perspective/yfov");
    asset::ModelData noAspect = model();
    noAspect.cameras[0].aspectRatio = 0.0f;
    noAspect.cameras[0].zfar = 0.0f;
    unsupported(noAspect, "/cameras/0/perspective/aspectRatio"); // absent in the file: no rest value
    unsupported(noAspect, "/cameras/0/perspective/zfar");
}

TEST_CASE("escapes, bad indices and paths are Unsupported") {
    const asset::ModelData m = model();
    unsupported(m, "/materials/0/pbrMetallicRoughness~1baseColorFactor"); // one segment "pbrMetallicRoughness/base..."
    unsupported(m, "/nodes~10/translation");
    unsupported(m, "/nodes/~01/translation");
    unsupported(m, "/nodes/2/translation");
    unsupported(m, "/nodes/-1/translation");
    unsupported(m, "/nodes/01/translation"); // RFC 6901 array index: no leading zero
    unsupported(m, "/nodes/99999999999999999999/translation");
    unsupported(m, "/materials/2/emissiveFactor");
    unsupported(m, "/meshes/1/weights");
    unsupported(m, "/cameras/2/perspective/yfov");
    unsupported(m, "/nodes/0/translation/0"); // an array element: not a property of the plan's list
    unsupported(m, "/animations/0/samplers");
    unsupported(m, "");
}

TEST_CASE("channelTarget: a pointer channel whose per-key component count differs from the property's is Unsupported") {
    asset::ModelData m = model();
    addPointerChannel(m, "/nodes/0/translation", {0.0f, 1.0f}, 1);                         // SCALAR, wants 3
    addPointerChannel(m, "/nodes/0/translation", {0.0f, 0.0f, 0.0f, 1.0f, 2.0f, 3.0f}, 3); // VEC3: fine
    addPointerChannel(m, "/nodes/1/weights", {0.0f, 1.0f, 0.5f, 0.5f}, 1);                // 2 keys x 2 weights: fine
    addPointerChannel(m, "/nodes/1/weights", {0.0f, 1.0f, 0.5f}, 1);                      // 3 values for 2 keys
    const asset::Animation& a = m.animations[0];
    const scene::PointerTarget t0 = scene::channelTarget(m, a, a.channels[0]);
    CHECK(t0.kind == Kind::Unsupported);
    CHECK(t0.reason.find("cannot animate /nodes/0/translation") != std::string::npos);
    CHECK(scene::channelTarget(m, a, a.channels[1]).kind == Kind::NodeTranslation);
    CHECK(scene::channelTarget(m, a, a.channels[2]).kind == Kind::NodeWeights);
    CHECK(scene::channelTarget(m, a, a.channels[3]).kind == Kind::Unsupported);
}

TEST_CASE("channelTarget: the glTF core paths map to the node / mesh kinds") {
    asset::ModelData m = model();
    m.nodes[0].mesh = 0;
    m.animations.resize(1);
    asset::Animation& a = m.animations[0];
    a.samplers.resize(1);
    a.samplers[0].input = {0.0f};
    a.samplers[0].output = {0.0f, 0.0f, 0.0f};
    using Path = asset::AnimationChannel::Path;
    const std::pair<Path, int> cases[] = {{Path::Translation, 1}, {Path::Rotation, 1}, {Path::Scale, 1},
                                          {Path::Weights, 1}, {Path::Weights, 0}};
    const Kind want[] = {Kind::NodeTranslation, Kind::NodeRotation, Kind::NodeScale, Kind::NodeWeights,
                         Kind::MeshWeights};
    for (size_t i = 0; i < 5; ++i) {
        asset::AnimationChannel c;
        c.sampler = 0;
        c.path = cases[i].first;
        c.node = cases[i].second;
        const scene::PointerTarget t = scene::channelTarget(m, a, c);
        CAPTURE(i);
        CHECK(t.kind == want[i]);
        CHECK(t.index == (want[i] == Kind::MeshWeights ? 0 : cases[i].second));
    }
    asset::AnimationChannel none; // neither a node nor a pointer
    none.sampler = 0;
    CHECK(scene::channelTarget(m, a, none).kind == Kind::Unsupported);
}

TEST_CASE("plan F6 Task 9: every pointer of AnimationPointerUVs, PotOfCoals, CubeVisibility, LightVisibility resolves") {
    // Plan F6 Task 2: the base texture slots' KHR_texture_transform pointers resolve (MaterialUv*); a material
    // extension's texture-transform pointer is Off with that extension. Plan F6 Task 3: node visibility resolves
    // (NodeVisible), so CubeVisibility / LightVisibility have no Off pointer left.
    const std::pair<const char*, std::set<std::string>> files[] = {
        // Plan F6 Task 5: clearcoat, sheen and specular resolve (MaterialExtValue / MaterialExtUv*); Task 6:
        // iridescence and anisotropy too.
        // Plan F6 Task 7: transmission and volume resolve too; Task 8: diffuse transmission (no Off pointer left).
        {"AnimationPointerUVs", {}},
        {"PotOfCoalsAnimationPointer", {}},
        {"CubeVisibility", {}},
        {"LightVisibility", {}},
    };
    // The files' JSON (AnimationPointerUVs requires KHR_materials_unlit, which the loader rejects before F6 Task 3): a
    // model with the files' node / material counts and their base textures (with or without KHR_texture_transform),
    // every channel pointer resolved against it.
    size_t uvResolved[4] = {0, 0, 0, 0};
    size_t visibleResolved[4] = {0, 0, 0, 0};
    size_t extResolved[4] = {0, 0, 0, 0}; // plan F6 Task 5
    for (size_t fi = 0; fi < std::size(files); ++fi) {
        const auto& [name, exts] = files[fi];
        std::ifstream in(sampleFile(name), std::ios::binary);
        const nlohmann::json j = nlohmann::json::parse(in);
        asset::ModelData m;
        m.nodes.resize(j.value("nodes", nlohmann::json::array()).size());
        const nlohmann::json mats = j.value("materials", nlohmann::json::array());
        m.materials.resize(mats.size());
        for (size_t i = 0; i < mats.size(); ++i) {
            const auto slot = [&](const nlohmann::json* info, asset::TextureRef& r) {
                if (info && info->is_object() && info->contains("index")) {
                    r.image = 0;
                    r.transform.present = info->contains("extensions") &&
                                          info->at("extensions").contains("KHR_texture_transform");
                }
            };
            const nlohmann::json& mj = mats[i];
            const nlohmann::json* pbr = mj.contains("pbrMetallicRoughness") ? &mj["pbrMetallicRoughness"] : nullptr;
            slot(pbr && pbr->contains("baseColorTexture") ? &(*pbr)["baseColorTexture"] : nullptr, m.materials[i].baseColor);
            slot(pbr && pbr->contains("metallicRoughnessTexture") ? &(*pbr)["metallicRoughnessTexture"] : nullptr,
                 m.materials[i].metallicRoughness);
            slot(mj.contains("normalTexture") ? &mj["normalTexture"] : nullptr, m.materials[i].normal);
            slot(mj.contains("occlusionTexture") ? &mj["occlusionTexture"] : nullptr, m.materials[i].occlusion);
            slot(mj.contains("emissiveTexture") ? &mj["emissiveTexture"] : nullptr, m.materials[i].emissive);
            // Plan F6 Task 5: the rendered extensions and their textures (the rest values of their pointers).
            const nlohmann::json ext = mj.value("extensions", nlohmann::json::object());
            const auto tex = [&](const nlohmann::json& e, const char* name, asset::TextureRef& r) {
                slot(e.contains(name) ? &e[name] : nullptr, r);
            };
            if (ext.contains("KHR_materials_clearcoat")) {
                const nlohmann::json& e = ext["KHR_materials_clearcoat"];
                asset::Clearcoat& c = m.materials[i].clearcoat.emplace();
                tex(e, "clearcoatTexture", c.texture);
                tex(e, "clearcoatRoughnessTexture", c.roughnessTexture);
                tex(e, "clearcoatNormalTexture", c.normalTexture);
            }
            if (ext.contains("KHR_materials_sheen")) {
                const nlohmann::json& e = ext["KHR_materials_sheen"];
                asset::Sheen& c = m.materials[i].sheen.emplace();
                tex(e, "sheenColorTexture", c.colorTexture);
                tex(e, "sheenRoughnessTexture", c.roughnessTexture);
            }
            if (ext.contains("KHR_materials_specular")) {
                const nlohmann::json& e = ext["KHR_materials_specular"];
                asset::Specular& c = m.materials[i].specular.emplace();
                tex(e, "specularTexture", c.texture);
                tex(e, "specularColorTexture", c.colorTexture);
            }
            if (ext.contains("KHR_materials_iridescence")) { // plan F6 Task 6
                const nlohmann::json& e = ext["KHR_materials_iridescence"];
                asset::Iridescence& c = m.materials[i].iridescence.emplace();
                tex(e, "iridescenceTexture", c.texture);
                tex(e, "iridescenceThicknessTexture", c.thicknessTexture);
            }
            if (ext.contains("KHR_materials_anisotropy")) {
                const nlohmann::json& e = ext["KHR_materials_anisotropy"];
                asset::Anisotropy& c = m.materials[i].anisotropy.emplace();
                tex(e, "anisotropyTexture", c.texture);
            }
            if (ext.contains("KHR_materials_transmission")) { // plan F6 Task 7
                const nlohmann::json& e = ext["KHR_materials_transmission"];
                asset::Transmission& c = m.materials[i].transmission.emplace();
                tex(e, "transmissionTexture", c.texture);
            }
            if (ext.contains("KHR_materials_volume")) {
                const nlohmann::json& e = ext["KHR_materials_volume"];
                asset::Volume& c = m.materials[i].volume.emplace();
                tex(e, "thicknessTexture", c.thicknessTexture);
            }
            if (ext.contains("KHR_materials_diffuse_transmission")) { // plan F6 Task 8
                const nlohmann::json& e = ext["KHR_materials_diffuse_transmission"];
                asset::DiffuseTransmission& c = m.materials[i].diffuseTransmission.emplace();
                tex(e, "diffuseTransmissionTexture", c.texture);
                tex(e, "diffuseTransmissionColorTexture", c.colorTexture);
            }
        }
        size_t pointers = 0;
        std::set<std::string> seen;
        for (const auto& a : j.at("animations")) {
            for (const auto& c : a.at("channels")) {
                const std::string ptr = c.at("target").at("extensions").at("KHR_animation_pointer").at("pointer");
                ++pointers;
                const scene::PointerTarget t = scene::resolvePointer(m, ptr);
                CAPTURE(name);
                CAPTURE(ptr);
                const bool baseUv = ptr.find("/extensions/KHR_texture_transform/") != std::string::npos &&
                                    ptr.find("/extensions/KHR_materials_") == std::string::npos;
                if (baseUv) {
                    CHECK((t.kind == Kind::MaterialUvOffset || t.kind == Kind::MaterialUvRotation ||
                           t.kind == Kind::MaterialUvScale));
                    CHECK(t.slot >= 0);
                    CHECK(t.components == (t.kind == Kind::MaterialUvRotation ? 1u : 2u));
                    ++uvResolved[fi];
                    continue;
                }
                if (ptr.find("/extensions/KHR_materials_clearcoat/") != std::string::npos ||
                    ptr.find("/extensions/KHR_materials_sheen/") != std::string::npos ||
                    ptr.find("/extensions/KHR_materials_specular/") != std::string::npos ||
                    ptr.find("/extensions/KHR_materials_iridescence/") != std::string::npos || // plan F6 Task 6
                    ptr.find("/extensions/KHR_materials_anisotropy/") != std::string::npos ||
                    ptr.find("/extensions/KHR_materials_transmission/") != std::string::npos || // plan F6 Task 7
                    ptr.find("/extensions/KHR_materials_volume/") != std::string::npos ||
                    ptr.find("/extensions/KHR_materials_diffuse_transmission/") != std::string::npos) { // plan F6 Task 8
                    // Plan F6 Task 5: rendered extensions resolve.
                    CHECK((t.kind == Kind::MaterialExtValue || t.kind == Kind::MaterialExtUvOffset ||
                           t.kind == Kind::MaterialExtUvRotation || t.kind == Kind::MaterialExtUvScale));
                    CHECK(t.slot >= 0);
                    ++extResolved[fi];
                    continue;
                }
                if (ptr.find("/extensions/KHR_node_visibility/visible") != std::string::npos) {
                    CHECK(t.kind == Kind::NodeVisible); // plan F6 Task 3
                    CHECK(t.components == 1u);
                    ++visibleResolved[fi];
                    continue;
                }
                // Plan F6 Task 9: no Off rule; these files have no other pointer form, and none is Unsupported.
                FAIL_CHECK("an unexpected pointer form: " << ptr << " -> " << t.reason);
                seen.insert(ptr);
            }
        }
        CAPTURE(name);
        CHECK(pointers > 0);
        CHECK(seen == exts);
    }
    CHECK(uvResolved[0] == 25); // AnimationPointerUVs: base colour 3, metallic-roughness 10, normal 3, occlusion 6, emissive 3
    CHECK(uvResolved[1] == 1);  // PotOfCoalsAnimationPointer: normalTexture rotation
    CHECK(visibleResolved[2] == 1); // CubeVisibility: /nodes/5/extensions/KHR_node_visibility/visible
    CHECK(visibleResolved[3] == 1); // LightVisibility: the same
    MESSAGE("AnimationPointerUVs clearcoat / sheen / specular pointers resolved: " << extResolved[0]);
    CHECK(extResolved[0] > 0);
    const asset::ModelData m = model();
    // Plan F6 Task 8: a known extension without the extension on the material is Unsupported (no rest value).
    const scene::PointerTarget mat =
        scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_diffuse_transmission/diffuseTransmissionFactor");
    CHECK(mat.kind == Kind::Unsupported);
    CHECK(mat.reason.find("no rest value") != std::string::npos);
    // Plan F6 Task 9: the forms that were Off are Unsupported with the F4 reason text "cannot animate <pointer>[: why]":
    // a KHR_materials_* extension the renderer has no animatable property for (unlit, or one outside the registry such
    // as KHR_materials_scatter), and a KHR_texture_transform outside the base and extension texture slots.
    for (const char* ptr : {"/materials/0/extensions/KHR_materials_unlit/anything",
                            "/materials/0/extensions/KHR_materials_scatter/scatterDistance",
                            "/materials/0/extensions/KHR_materials_scatter/tex/extensions/KHR_texture_transform/offset",
                            "/materials/0/someTexture/extensions/KHR_texture_transform/offset",
                            "/extensions/EXT_x/textures/0/extensions/KHR_texture_transform/scale"}) {
        CAPTURE(ptr);
        const scene::PointerTarget t = scene::resolvePointer(m, ptr);
        CHECK(t.kind == Kind::Unsupported);
        CHECK(t.reason.starts_with(std::string("cannot animate ") + ptr));
    }
}

TEST_CASE("plan F6 Task 5: clearcoat / sheen / specular pointers resolve; the rest value rules; restPose's ext values") {
    asset::ModelData m = model();
    asset::Material& mat = m.materials[0];
    using scene::PointerTarget;
    // Without the extension: no rest value.
    CHECK(scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_sheen/sheenRoughnessFactor").kind ==
          Kind::Unsupported);
    mat.sheen.emplace();
    mat.sheen->colorFactor = {0.25f, 0.5f, 0.75f};
    mat.sheen->roughnessFactor = 0.3f;
    mat.clearcoat.emplace();
    mat.clearcoat->factor = 0.6f;
    mat.specular.emplace();
    const PointerTarget sc = scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_sheen/sheenColorFactor");
    CHECK(sc.kind == Kind::MaterialExtValue);
    CHECK(sc.slot == scene::kExtSheenColor);
    CHECK(sc.components == 3u);
    CHECK(scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_specular/specularFactor").slot ==
          scene::kExtSpecularFactor);
    // clearcoatNormalTexture/scale needs the texture; a texture transform needs KHR_texture_transform.
    CHECK(scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_clearcoat/clearcoatNormalTexture/scale").kind ==
          Kind::Unsupported);
    mat.clearcoat->normalTexture.image = 0;
    mat.clearcoat->normalTexture.scale = 0.5f;
    const PointerTarget ns =
        scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_clearcoat/clearcoatNormalTexture/scale");
    CHECK(ns.kind == Kind::MaterialExtValue);
    CHECK(ns.slot == scene::kExtClearcoatNormalScale);
    const char* uvPtr =
        "/materials/0/extensions/KHR_materials_clearcoat/clearcoatNormalTexture/extensions/KHR_texture_transform/offset";
    CHECK(scene::resolvePointer(m, uvPtr).kind == Kind::Unsupported);
    mat.clearcoat->normalTexture.transform.present = true;
    const PointerTarget uv = scene::resolvePointer(m, uvPtr);
    CHECK(uv.kind == Kind::MaterialExtUvOffset);
    CHECK(uv.slot == 2);
    CHECK(scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_sheen/unknown").kind == Kind::Unsupported);
    const scene::Pose rest = scene::restPose(m);
    CHECK(rest.materials[0].ext[scene::kExtSheenColor + 1] == 0.5f);
    CHECK(rest.materials[0].ext[scene::kExtSheenRoughness] == 0.3f);
    CHECK(rest.materials[0].ext[scene::kExtClearcoatFactor] == 0.6f);
    CHECK(rest.materials[0].ext[scene::kExtClearcoatNormalScale] == 0.5f);
    CHECK(rest.materials[0].ext[scene::kExtSpecularFactor] == 1.0f);
    CHECK(rest.materials[0].ext[scene::kExtSpecularColor] == 1.0f);
    CHECK(rest.materials[0].extUv[2].present);
    // A posed sheen colour lands in ext.
    addPointerChannel(m, "/materials/0/extensions/KHR_materials_sheen/sheenColorFactor",
                      {0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f}, 3);
    scene::Pose p = scene::restPose(m);
    const uint32_t active[] = {static_cast<uint32_t>(m.animations.size() - 1)};
    scene::applyAnimations(m, active, 1.0, false, p);
    CHECK(p.materials[0].ext[scene::kExtSheenColor + 1] == doctest::Approx(1.0f));
}

TEST_CASE("plan F6 Task 6: iridescence / anisotropy pointers resolve; retroreflection is not animatable") {
    asset::ModelData m = model();
    asset::Material& mat = m.materials[0];
    using scene::PointerTarget;
    CHECK(scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_iridescence/iridescenceFactor").kind ==
          Kind::Unsupported); // no rest value without the extension
    mat.iridescence.emplace();
    mat.iridescence->ior = 1.8f;
    mat.iridescence->thicknessMax = 500.0f;
    mat.anisotropy.emplace();
    mat.anisotropy->strength = 0.4f;
    mat.anisotropy->rotation = 1.25f;
    mat.retroreflection.emplace();
    mat.retroreflection->retroreflectionFactor = 0.5f;
    const PointerTarget ior = scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_iridescence/iridescenceIor");
    CHECK(ior.kind == Kind::MaterialExtValue);
    CHECK(ior.slot == scene::kExtIridescenceIor);
    CHECK(scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_iridescence/iridescenceThicknessMaximum")
              .slot == scene::kExtIridescenceThicknessMax);
    const PointerTarget rot = scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_anisotropy/anisotropyRotation");
    CHECK(rot.kind == Kind::MaterialExtValue);
    CHECK(rot.slot == scene::kExtAnisotropyRotation);
    // An anisotropy texture transform needs the texture and its KHR_texture_transform.
    const char* uvPtr = "/materials/0/extensions/KHR_materials_anisotropy/anisotropyTexture/extensions/"
                        "KHR_texture_transform/rotation";
    CHECK(scene::resolvePointer(m, uvPtr).kind == Kind::Unsupported);
    mat.anisotropy->texture.image = 0;
    mat.anisotropy->texture.transform.present = true;
    const PointerTarget uv = scene::resolvePointer(m, uvPtr);
    CHECK(uv.kind == Kind::MaterialExtUvRotation);
    CHECK(uv.slot == 9);
    // KHR_materials_retroreflection: the README marks no property animatable (and Sample-Renderer has no
    // retroreflection): Unsupported "cannot animate", not Off.
    const PointerTarget retro =
        scene::resolvePointer(m, "/materials/0/extensions/KHR_materials_retroreflection/retroreflectionFactor");
    CHECK(retro.kind == Kind::Unsupported);
    const scene::Pose rest = scene::restPose(m);
    CHECK(rest.materials[0].ext[scene::kExtIridescenceIor] == 1.8f);
    CHECK(rest.materials[0].ext[scene::kExtIridescenceThicknessMin] == 100.0f);
    CHECK(rest.materials[0].ext[scene::kExtIridescenceThicknessMax] == 500.0f);
    CHECK(rest.materials[0].ext[scene::kExtAnisotropyStrength] == 0.4f);
    CHECK(rest.materials[0].ext[scene::kExtAnisotropyRotation] == 1.25f);
    CHECK(rest.materials[0].extUv[9].present);
}

TEST_CASE("plan F6 Task 3: emissive strength, ior and node visibility pointers") {
    asset::ModelData m = model();
    m.materials[0].hasEmissiveStrength = true;
    m.materials[0].emissiveStrength = 3.0f;
    m.materials[0].hasIor = true;
    m.materials[0].ior = 1.25f;
    m.nodes[1].visible = false;
    expect(m, "/materials/0/extensions/KHR_materials_emissive_strength/emissiveStrength", Kind::MaterialEmissiveStrength,
           0, 1);
    expect(m, "/materials/0/extensions/KHR_materials_ior/ior", Kind::MaterialIor, 0, 1);
    expect(m, "/nodes/1/extensions/KHR_node_visibility/visible", Kind::NodeVisible, 1, 1);
    expect(m, "/nodes/0/extensions/KHR_node_visibility/visible", Kind::NodeVisible, 0, 1); // default true is a rest value
    // Sample-Renderer's rest value is material.extensions?.<extension>?.<property>: without the extension, Unsupported.
    unsupported(m, "/materials/1/extensions/KHR_materials_emissive_strength/emissiveStrength");
    unsupported(m, "/materials/1/extensions/KHR_materials_ior/ior");
    unsupported(m, "/materials/0/extensions/KHR_materials_ior/dispersion");
    unsupported(m, "/nodes/2/extensions/KHR_node_visibility/visible");
    unsupported(m, "/nodes/0/extensions/KHR_node_visibility/hidden");
    // Rest pose and applyAnimations: STEP bools by the KHR_animation_pointer rule (0 -> false, any other -> true).
    addPointerChannel(m, "/materials/0/extensions/KHR_materials_emissive_strength/emissiveStrength", {1.0f, 5.0f}, 1);
    addPointerChannel(m, "/materials/0/extensions/KHR_materials_ior/ior", {1.0f, 2.0f}, 1);
    addPointerChannel(m, "/nodes/1/extensions/KHR_node_visibility/visible", {2.0f, 0.0f}, 1);
    m.animations[0].samplers.back().interpolation = asset::AnimationSampler::Interpolation::Step;
    scene::Pose rest = scene::restPose(m);
    REQUIRE(rest.visible.size() == 2);
    CHECK(rest.visible[0] == 1);
    CHECK(rest.visible[1] == 0);
    CHECK(rest.materials[0].emissiveStrength == 3.0f);
    CHECK(rest.materials[0].ior == 1.25f);
    CHECK(rest.materials[1].emissiveStrength == 1.0f);
    CHECK(rest.materials[1].ior == 1.5f);
    const uint32_t active[] = {0};
    scene::Pose p = scene::restPose(m);
    scene::applyAnimations(m, active, 0.5, true, p);
    CHECK(p.materials[0].emissiveStrength == doctest::Approx(3.0));
    CHECK(p.materials[0].ior == doctest::Approx(1.5));
    CHECK(p.visible[1] == 1); // STEP: key 0 (value 2: any non-zero value is true) until t = 1; the rest value is 0
    scene::Pose q = scene::restPose(m);
    scene::applyAnimations(m, active, 0.0, false, q);
    CHECK(q.visible[1] == 1);
    scene::Pose z = scene::restPose(m);
    z.visible[1] = 1;
    m.animations[0].samplers.back().output = {0.0f, 0.0f}; // value 0 -> false
    scene::applyAnimations(m, active, 0.5, false, z);
    CHECK(z.visible[1] == 0);
    m.animations[0].samplers.back().output = {2.0f, 0.0f};
    // Layers: a bool is assigned at weight >= 0.5, kept below it.
    const scene::ChannelTargets targets = scene::channelTargets(m);
    for (const auto& [weight, want] : {std::pair{0.25f, 0}, std::pair{0.5f, 1}, std::pair{1.0f, 1}}) {
        const scene::ResolvedLayer l = scene::resolveLayer(m, 0, 0.5, false, weight, {}, {});
        scene::Pose lp = scene::restPose(m);
        scene::applyLayers(m, targets, {&l, 1}, lp);
        CAPTURE(weight);
        CHECK(lp.visible[1] == want);
    }
}

TEST_CASE("applyAnimations: material, light and camera pointers; node rotation by pointer is component-wise") {
    asset::ModelData m = model();
    m.materials[0].baseColorFactor = {1.0f, 1.0f, 1.0f, 1.0f};
    addPointerChannel(m, "/materials/0/pbrMetallicRoughness/baseColorFactor",
                      {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f}, 4);
    addPointerChannel(m, "/materials/1/pbrMetallicRoughness/roughnessFactor", {0.0f, 1.0f}, 1);
    addPointerChannel(m, "/materials/0/emissiveFactor", {0.0f, 0.0f, 0.0f, 1.0f, 0.5f, 0.0f}, 3);
    addPointerChannel(m, "/extensions/KHR_lights_punctual/lights/0/intensity", {0.0f, 10.0f}, 1);
    addPointerChannel(m, "/extensions/KHR_lights_punctual/lights/1/color", {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 3);
    addPointerChannel(m, "/extensions/KHR_lights_punctual/lights/1/spot/outerConeAngle", {0.2f, 0.6f}, 1);
    addPointerChannel(m, "/cameras/0/perspective/yfov", {0.4f, 1.2f}, 1);
    addPointerChannel(m, "/cameras/1/orthographic/ymag", {1.0f, 3.0f}, 1);
    // 90 deg about Z (0, 0, 0.7071, 0.7071) -> 180 deg about Z (0, 0, 1, 0): slerp at 0.5 gives (0, 0, 0.924, 0.383);
    // the component-wise value is (0, 0, 0.854, 0.354) (not normalized), as Sample-Renderer for a "pointer" path.
    addPointerChannel(m, "/nodes/0/rotation", {0.0f, 0.0f, 0.70710678f, 0.70710678f, 0.0f, 0.0f, 1.0f, 0.0f}, 4);
    addPointerChannel(m, "/nodes/0/name", {0.0f, 1.0f}, 1); // Unsupported: ignored
    scene::Pose pose = scene::restPose(m);
    REQUIRE(pose.materials.size() == 2);
    REQUIRE(pose.lights.size() == 2);
    REQUIRE(pose.cameras.size() == 2);
    CHECK(pose.materials[0].normalScale == doctest::Approx(0.5));
    CHECK(pose.materials[0].occlusionStrength == doctest::Approx(0.25));
    const uint32_t active[] = {0};
    scene::applyAnimations(m, active, 0.5, true, pose);
    CHECK(pose.materials[0].baseColorFactor[0] == doctest::Approx(0.5));
    CHECK(pose.materials[0].baseColorFactor[1] == doctest::Approx(0.5));
    CHECK(pose.materials[0].baseColorFactor[3] == doctest::Approx(1.0));
    CHECK(pose.materials[1].roughnessFactor == doctest::Approx(0.5));
    CHECK(pose.materials[0].emissiveFactor[0] == doctest::Approx(0.5));
    CHECK(pose.materials[0].emissiveFactor[1] == doctest::Approx(0.25));
    CHECK(pose.lights[0].intensity == doctest::Approx(5.0));
    CHECK(pose.lights[1].color[0] == doctest::Approx(0.5));
    CHECK(pose.lights[1].color[2] == doctest::Approx(0.5));
    CHECK(pose.lights[1].outerConeAngle == doctest::Approx(0.4));
    CHECK(pose.cameras[0].yfov == doctest::Approx(0.8));
    CHECK(pose.cameras[1].ymag == doctest::Approx(2.0));
    CHECK(pose.nodes[0].rotation[2] == doctest::Approx(0.85355339));
    CHECK(pose.nodes[0].rotation[3] == doctest::Approx(0.35355339));
    // The rest pose is untouched by an empty set.
    scene::Pose rest = scene::restPose(m);
    scene::applyAnimations(m, {}, 0.5, true, rest);
    CHECK(rest.materials[0].baseColorFactor[1] == doctest::Approx(1.0));
    CHECK(rest.lights[0].intensity == doctest::Approx(1.0));
    CHECK(rest.cameras[0].yfov == doctest::Approx(0.5));
}

TEST_CASE("channelTargets: resolved once per asset; applyAnimations with the cache equals the per-frame resolve") {
    // Task 5 review: the renderer resolves the channel targets once (ModelRenderer::init) instead of re-splitting and
    // unescaping every pointer on every frame. The cache must give the same targets and the same pose, bit for bit.
    asset::ModelData m = model();
    addPointerChannel(m, "/materials/0/pbrMetallicRoughness/baseColorFactor",
                      {1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f}, 4);
    addPointerChannel(m, "/extensions/KHR_lights_punctual/lights/0/intensity", {0.0f, 10.0f}, 1);
    addPointerChannel(m, "/cameras/0/perspective/yfov", {0.4f, 1.2f}, 1);
    addPointerChannel(m, "/nodes/1/weights", {0.0f, 0.0f, 1.0f, 1.0f}, 2);
    addPointerChannel(m, "/nodes/0/rotation", {0.0f, 0.0f, 0.70710678f, 0.70710678f, 0.0f, 0.0f, 1.0f, 0.0f}, 4);
    addPointerChannel(m, "/nodes/0/name", {0.0f, 1.0f}, 1);                                        // Unsupported
    addPointerChannel(m, "/materials/0/extensions/KHR_materials_diffuse_transmission/diffuseTransmissionFactor", {0.0f, 1.0f},
                      1); // Unsupported (the test material has no diffuse transmission)
    const scene::ChannelTargets targets = scene::channelTargets(m);
    REQUIRE(targets.size() == m.animations.size());
    for (size_t a = 0; a < m.animations.size(); ++a) {
        REQUIRE(targets[a].size() == m.animations[a].channels.size());
        for (size_t c = 0; c < m.animations[a].channels.size(); ++c) {
            const scene::PointerTarget t = scene::channelTarget(m, m.animations[a], m.animations[a].channels[c]);
            CHECK(targets[a][c].kind == t.kind);
            CHECK(targets[a][c].index == t.index);
            CHECK(targets[a][c].components == t.components);
            CHECK(targets[a][c].reason == t.reason);
        }
    }
    const uint32_t active[] = {0};
    for (const double t : {0.0, 0.3, 0.5, 1.0, 1.7}) {
        scene::Pose a = scene::restPose(m), b = scene::restPose(m);
        scene::applyAnimations(m, active, t, true, a);
        scene::applyAnimations(m, targets, active, t, true, b);
        CAPTURE(t);
        REQUIRE(a.materials.size() == b.materials.size());
        for (size_t i = 0; i < a.materials.size(); ++i) {
            checkSameFactors(a.materials[i], b.materials[i]);
        }
        CHECK(a.lights[0].intensity == b.lights[0].intensity);
        CHECK(a.cameras[0].yfov == b.cameras[0].yfov);
        CHECK(a.nodes[0].rotation == b.nodes[0].rotation);
        CHECK(a.nodes[1].weights == b.nodes[1].weights);
    }
    // The cached overload reads the cache, not the pointer: a channel the cache marks Unsupported is skipped.
    scene::ChannelTargets skip = targets;
    skip[0][0] = scene::PointerTarget{};
    scene::Pose c = scene::restPose(m);
    scene::applyAnimations(m, skip, active, 0.5, true, c);
    CHECK(c.materials[0].baseColorFactor[1] == doctest::Approx(1.0)); // rest value, not the animated 0.5
    CHECK(c.lights[0].intensity == doctest::Approx(5.0));
}

} // TEST_SUITE
