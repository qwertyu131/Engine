// The glTF Asset Object Model of a session (plan F16 Task 4).
#include "RuntimeTestEnv.h"

#include "interactivity/ObjectModel.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <list>
#include <set>
#include <sstream>

using namespace eng::interactivity;
using namespace eng::interactivity::test;
namespace asset = eng::asset;
using B = Builder;

namespace {

constexpr uint32_t kSession = 1;
constexpr double kInf = std::numeric_limits<double>::infinity();

constexpr const char* kSpecPointers =
#include "object_model_pointers.inl"
    ;

double single(double f) { // what a float property holds
    return static_cast<double>(static_cast<float>(f));
}

// Nodes: 0 (root, TRS, camera 1) -> 1 (mesh 0, skin 0, camera 0, light 0), 2 (matrix, mesh 0); 3 (root, mesh 1, no morph
// targets). Every material property has a value of its own.
asset::ModelData testModel() {
    asset::ModelData m;
    m.extensionsUsed = {"KHR_interactivity", "KHR_lights_punctual", "KHR_node_hoverability", "EXT_not_supported"};
    m.nodes.resize(4);
    m.nodes[0].children = {1, 2};
    m.nodes[0].camera = 1;
    m.nodes[0].translation = {1, 2, 3};
    m.nodes[0].scale = {2, 2, 2};
    m.nodes[1].parent = m.nodes[2].parent = 0;
    m.nodes[1].mesh = m.nodes[2].mesh = 0;
    m.nodes[1].skin = m.nodes[1].camera = m.nodes[1].light = 0;
    m.nodes[1].translation = {4, 5, 6};
    m.nodes[1].rotation = {0, 0, 1, 0};
    m.nodes[2].hasMatrix = true;
    m.nodes[2].matrix = {1, 0, 0, 0, 0, 3, 0, 0, 0, 0, 1, 0, 7, 8, 9, 1};
    m.nodes[3].mesh = 1;
    m.scenes = {{"s", {0, 3}}, {"t", {}}};
    m.defaultScene = 0;
    m.meshes.resize(2);
    m.meshes[0].primitives.resize(2);
    m.meshes[0].primitives[0].targets.resize(2);
    m.meshes[0].primitives[1].targets.resize(2);
    m.meshes[0].primitives[1].material = 1;
    m.meshes[0].weights = {0.25f, 0.5f};
    m.meshes[1].primitives.resize(1);
    m.skins.resize(1);
    m.skins[0].joints = {2, 1};
    m.skins[0].skeleton = 0;
    m.cameras.resize(2);
    m.cameras[0].yfov = 0.75f;
    m.cameras[0].znear = 0.125f; // no aspectRatio, no zfar
    m.cameras[1].type = asset::Camera::Type::Orthographic;
    m.cameras[1].xmag = 3;
    m.cameras[1].ymag = 4;
    m.cameras[1].znear = 0.5f;
    m.cameras[1].zfar = 50;
    m.lights.resize(2);
    m.lights[0].type = asset::Light::Type::Spot;
    m.lights[0].color = {0.25f, 0.5f, 0.75f};
    m.lights[0].intensity = 10; // no range
    m.lights[0].innerConeAngle = 0.25f;
    m.lights[0].outerConeAngle = 0.5f;
    m.animations.resize(1);
    m.animations[0].samplers.resize(2);
    m.animations[0].samplers[0].input = {0.5f, 2.0f};
    m.animations[0].samplers[0].output = {0, 0, 0, 1, 1, 1};
    m.animations[0].samplers[1].input = {0.25f, 9.0f}; // no channel uses it
    m.animations[0].channels.push_back({0, 3, asset::AnimationChannel::Path::Translation, ""});

    m.materials.resize(2);
    asset::Material& x = m.materials[0];
    float next = 0.0f;
    const auto texture = [&] { // valid, with KHR_texture_transform
        asset::TextureRef t;
        t.image = 0;
        next += 1.0f;
        t.scale = next + 0.5f;
        t.transform = {{next, next + 0.125f}, next + 0.25f, {next + 0.375f, next + 0.625f}, -1, true};
        return t;
    };
    x.doubleSided = true;
    x.baseColorFactor = {0.125f, 0.25f, 0.375f, 0.5f};
    x.metallicFactor = 0.625f;
    x.roughnessFactor = 0.75f;
    x.emissiveFactor = {0.875f, 0.5f, 0.25f};
    x.alphaCutoff = 0.375f;
    x.baseColor = texture();         // 1
    x.metallicRoughness = texture(); // 2
    x.normal = texture();            // 3
    x.occlusion = texture();         // 4
    x.emissive = texture();          // 5
    x.hasEmissiveStrength = x.hasIor = x.hasDispersion = true;
    x.emissiveStrength = 11;
    x.ior = 1.25f;
    x.dispersion = 12;
    x.clearcoat = asset::Clearcoat{0.1f, 0.2f, texture(), texture(), texture()}; // 6, 7, 8 (normal)
    x.sheen = asset::Sheen{{0.1f, 0.2f, 0.3f}, 0.4f, texture(), texture()};      // 9, 10
    x.specular = asset::Specular{0.6f, {0.7f, 0.8f, 0.9f}, texture(), texture()}; // 11, 12 (colour)
    x.iridescence = asset::Iridescence{0.3f, 1.5f, 200, 300, texture(), texture()}; // 13, 14 (thickness)
    x.anisotropy = asset::Anisotropy{0.35f, 0.45f, texture()};                       // 15
    x.transmission = asset::Transmission{0.55f, texture()};                          // 16
    x.volume = asset::Volume{0.65f, texture(), 13, {0.15f, 0.25f, 0.35f}};           // 17
    x.extensionsJson = R"({"KHR_materials_dispersion":{}})";
    return m;
}

// An ObjectModel with the pointers of a test. The templates stay at their addresses (ObjectModel.h).
struct Pointers {
    ObjectModel model;
    std::list<PointerTemplate> templates;

    explicit Pointers(const asset::ModelData& m, uint32_t session = kSession) : model(m, session) {}

    struct Bound {
        PointerTemplate* pointer;
        std::vector<Value> params;
        operator BoundPointer() const { return {pointer, params}; }
    };
    Bound operator()(const std::string& text, std::vector<Value> params = {}) {
        const auto p = parsePointerTemplate(text);
        REQUIRE_MESSAGE(p.has_value(), text);
        templates.push_back(*p);
        REQUIRE(params.size() == p->parameters.size());
        return {&templates.back(), std::move(params)};
    }
    std::optional<Value> get(const std::string& text, Type t, std::vector<Value> params = {}) {
        return model.get((*this)(text, std::move(params)), t);
    }
    bool set(const std::string& text, const Value& v, std::vector<Value> params = {}) {
        return model.set((*this)(text, std::move(params)), v);
    }
};

bool same(const Value& a, const Value& b) {
    if (a.type != b.type || a.b != b.b || a.i != b.i || a.ref != b.ref) {
        return false;
    }
    for (uint32_t c = 0; c < floatCount(a.type); ++c) {
        if (a.f[c] != b.f[c] && !(std::isnan(a.f[c]) && std::isnan(b.f[c]))) {
            return false;
        }
    }
    return true;
}

Value matrix(std::initializer_list<double> f) {
    return floats(Type::Float4x4, f);
}
Value ref(Ref::Kind kind, uint32_t index, uint32_t sub = 0) {
    return refValue(kind, kSession, index, sub);
}

struct Row {
    std::string pointer; // as in the specification
    std::vector<uint32_t> at; // for its {} and []
    Value expected;
    bool writable = false;
};

std::vector<Row> rows() {
    using K = Ref::Kind;
    const auto f = [](double v) { return floatValue(single(v)); };
    const auto f3 = [](double a, double b, double c) { return floats(Type::Float3, {single(a), single(b), single(c)}); };
    std::vector<Row> r{
        {"/cameras/{}/orthographic/xmag", {1}, f(3), true},
        {"/cameras/{}/orthographic/ymag", {1}, f(4), true},
        {"/cameras/{}/orthographic/zfar", {1}, f(50), true},
        {"/cameras/{}/orthographic/znear", {1}, f(0.5), true},
        {"/cameras/{}/perspective/aspectRatio", {0}, f(1.5), true}, // of the active camera
        {"/cameras/{}/perspective/yfov", {0}, f(0.75), true},
        {"/cameras/{}/perspective/zfar", {0}, f(kInf), true}, // absent
        {"/cameras/{}/perspective/znear", {0}, f(0.125), true},
        {"/materials/{}/alphaCutoff", {0}, f(0.375), true},
        {"/materials/{}/emissiveFactor", {0}, f3(0.875, 0.5, 0.25), true},
        {"/materials/{}/normalTexture/scale", {0}, f(3.5), true},
        {"/materials/{}/occlusionTexture/strength", {0}, f(4.5), true},
        {"/materials/{}/pbrMetallicRoughness/baseColorFactor", {0}, floats(Type::Float4, {0.125, 0.25, 0.375, 0.5}), true},
        {"/materials/{}/pbrMetallicRoughness/metallicFactor", {0}, f(0.625), true},
        {"/materials/{}/pbrMetallicRoughness/roughnessFactor", {0}, f(0.75), true},
        {"/nodes/{}/rotation", {1}, floats(Type::Float4, {0, 0, 1, 0}), true},
        {"/nodes/{}/scale", {0}, f3(2, 2, 2), true},
        {"/nodes/{}/translation", {1}, f3(4, 5, 6), true},
        {"/nodes/{}/weights/[]", {1, 1}, f(0.5), true},

        {"/animations.length", {}, intValue(1)},
        {"/animations/{}", {0}, ref(K::Animation, 0)},
        {"/cameras.length", {}, intValue(2)},
        {"/cameras/{}", {1}, ref(K::Camera, 1)},
        {"/materials.length", {}, intValue(2)},
        {"/materials/{}", {1}, ref(K::Material, 1)},
        {"/materials/{}/doubleSided", {0}, boolValue(true)},
        {"/meshes.length", {}, intValue(2)},
        {"/meshes/{}", {1}, ref(K::Mesh, 1)},
        {"/meshes/{}/primitives.length", {0}, intValue(2)},
        {"/meshes/{}/primitives/{}", {0, 1}, ref(K::Primitive, 0, 1)},
        {"/meshes/{}/primitives/{}/material", {0, 1}, ref(K::Material, 1)},
        {"/nodes.length", {}, intValue(4)},
        {"/nodes/{}", {3}, ref(K::Node, 3)},
        {"/nodes/{}/camera", {0}, ref(K::Camera, 1)},
        {"/nodes/{}/children.length", {0}, intValue(2)},
        {"/nodes/{}/children/[]", {0, 1}, ref(K::Node, 2)},
        {"/nodes/{}/globalMatrix", {2}, matrix({2, 0, 0, 0, 0, 6, 0, 0, 0, 0, 2, 0, 15, 18, 21, 1})},
        {"/nodes/{}/matrix", {1}, matrix({-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 4, 5, 6, 1})},
        {"/nodes/{}/mesh", {3}, ref(K::Mesh, 1)},
        {"/nodes/{}/parent", {1}, ref(K::Node, 0)},
        {"/nodes/{}/skin", {1}, ref(K::Skin, 0)},
        {"/nodes/{}/weights.length", {2}, intValue(2)},
        {"/scene", {}, ref(K::Scene, 0)},
        {"/scenes.length", {}, intValue(2)},
        {"/scenes/{}", {1}, ref(K::Scene, 1)},
        {"/scenes/{}/nodes.length", {0}, intValue(2)},
        {"/scenes/{}/nodes/[]", {0, 1}, ref(K::Node, 3)},
        {"/skins.length", {}, intValue(1)},
        {"/skins/{}", {0}, ref(K::Skin, 0)},
        {"/skins/{}/joints.length", {0}, intValue(2)},
        {"/skins/{}/joints/[]", {0, 0}, ref(K::Node, 2)},
        {"/skins/{}/skeleton", {0}, ref(K::Node, 0)},

        {"/extensions/KHR_lights_punctual/lights/{}/color", {0}, f3(0.25, 0.5, 0.75), true},
        {"/extensions/KHR_lights_punctual/lights/{}/intensity", {0}, f(10), true},
        {"/extensions/KHR_lights_punctual/lights/{}/range", {0}, f(kInf), true}, // absent
        {"/extensions/KHR_lights_punctual/lights/{}/spot/innerConeAngle", {0}, f(0.25), true},
        {"/extensions/KHR_lights_punctual/lights/{}/spot/outerConeAngle", {0}, f(0.5), true},
        {"/extensions/KHR_lights_punctual/lights.length", {}, intValue(2)},
        {"/extensions/KHR_lights_punctual/lights/{}", {1}, ref(K::Light, 1)},
        {"/nodes/{}/extensions/KHR_lights_punctual/light", {1}, ref(K::Light, 0)},
        {"/nodes/{}/extensions/KHR_node_hoverability/hoverable", {1}, boolValue(true), true},
        {"/nodes/{}/extensions/KHR_node_selectability/selectable", {1}, boolValue(true), true},
        {"/nodes/{}/extensions/KHR_node_visibility/visible", {1}, boolValue(true), true},

        {"/extensions/KHR_interactivity/asset/majorVersion", {}, intValue(2)},
        {"/extensions/KHR_interactivity/asset/minorVersion", {}, intValue(0)},
        {"/extensions/KHR_interactivity/asset/extensions/<EXTENSION_NAME>/enabled", {}, boolValue(true)},
        {"/extensions/KHR_interactivity/limits/maxActiveAnimations", {}, intValue(1024)},
        {"/extensions/KHR_interactivity/limits/maxActiveDelays", {}, intValue(65536)},
        {"/extensions/KHR_interactivity/limits/maxActivePropertyInterpolations", {}, intValue(4096)},
        {"/extensions/KHR_interactivity/limits/maxActiveVariableInterpolations", {}, intValue(4096)},
        {"/extensions/KHR_interactivity/activeCamera/rotation", {}, floats(Type::Float4, {0, 1, 0, 0})},
        {"/extensions/KHR_interactivity/activeCamera/position", {}, floats(Type::Float3, {0.1, 0.2, 0.3})},
        {"/extensions/KHR_interactivity/activeCamera/perspective/aspectRatio", {}, floatValue(1.5)},
        {"/extensions/KHR_interactivity/activeCamera/perspective/yfov", {}, floatValue(0.7)},
        {"/extensions/KHR_interactivity/activeCamera/perspective/znear", {}, floatValue(0.01)},
        {"/extensions/KHR_interactivity/activeCamera/perspective/zfar", {}, floatValue(kInf)},
        {"/extensions/KHR_interactivity/activeCamera/orthographic/xmag", {}, defaultValue(Type::Float)},
        {"/extensions/KHR_interactivity/activeCamera/orthographic/ymag", {}, defaultValue(Type::Float)},
        {"/extensions/KHR_interactivity/activeCamera/orthographic/znear", {}, defaultValue(Type::Float)},
        {"/extensions/KHR_interactivity/activeCamera/orthographic/zfar", {}, defaultValue(Type::Float)},
    };
    for (const char* at : {"[]", "{}"}) {
        const std::string a = std::string("/animations/") + at + "/extensions/KHR_interactivity/";
        r.push_back({a + "isPlaying", {0}, boolValue(false)});
        r.push_back({a + "minTime", {0}, f(0.5)});
        r.push_back({a + "maxTime", {0}, f(2)});
        r.push_back({a + "playhead", {0}, f(0)});
        r.push_back({a + "virtualPlayhead", {0}, f(0)});
    }
    const std::string m = "/materials/{}/extensions/KHR_materials_";
    const std::pair<const char*, Value> factors[] = {
        {"anisotropy/anisotropyRotation", f(0.45f)},
        {"anisotropy/anisotropyStrength", f(0.35f)},
        {"clearcoat/clearcoatFactor", f(0.1f)},
        {"clearcoat/clearcoatNormalTexture/scale", f(8.5)},
        {"clearcoat/clearcoatRoughnessFactor", f(0.2f)},
        {"dispersion/dispersion", f(12)},
        {"emissive_strength/emissiveStrength", f(11)},
        {"ior/ior", f(1.25)},
        {"iridescence/iridescenceFactor", f(0.3f)},
        {"iridescence/iridescenceIor", f(1.5)},
        {"iridescence/iridescenceThicknessMaximum", f(300)},
        {"iridescence/iridescenceThicknessMinimum", f(200)},
        {"sheen/sheenColorFactor", f3(0.1f, 0.2f, 0.3f)},
        {"sheen/sheenRoughnessFactor", f(0.4f)},
        {"specular/specularColorFactor", f3(0.7f, 0.8f, 0.9f)},
        {"specular/specularFactor", f(0.6f)},
        {"transmission/transmissionFactor", f(0.55f)},
        {"volume/attenuationColor", f3(0.15f, 0.25f, 0.35f)},
        {"volume/attenuationDistance", f(13)},
        {"volume/thicknessFactor", f(0.65f)},
    };
    for (const auto& [name, value] : factors) {
        r.push_back({m + name, {0}, value, true});
    }
    // The texture number of testModel gives the values of its transform.
    const std::pair<std::string, int> textures[] = {
        {"/materials/{}/pbrMetallicRoughness/baseColorTexture", 1},
        {"/materials/{}/pbrMetallicRoughness/metallicRoughnessTexture", 2},
        {"/materials/{}/normalTexture", 3},
        {"/materials/{}/occlusionTexture", 4},
        {"/materials/{}/emissiveTexture", 5},
        {m + "clearcoat/clearcoatTexture", 6},
        {m + "clearcoat/clearcoatRoughnessTexture", 7},
        {m + "clearcoat/clearcoatNormalTexture", 8},
        {m + "sheen/sheenColorTexture", 9},
        {m + "sheen/sheenRoughnessTexture", 10},
        {m + "specular/specularTexture", 11},
        {m + "specular/specularColorTexture", 12},
        {m + "iridescence/iridescenceTexture", 13},
        {m + "iridescence/iridescenceThicknessTexture", 14},
        {m + "anisotropy/anisotropyTexture", 15},
        {m + "transmission/transmissionTexture", 16},
        {m + "volume/thicknessTexture", 17},
    };
    for (const auto& [name, n] : textures) {
        const std::string t = name + "/extensions/KHR_texture_transform/";
        r.push_back({t + "offset", {0}, floats(Type::Float2, {double(n), n + 0.125}), true});
        r.push_back({t + "rotation", {0}, f(n + 0.25), true});
        r.push_back({t + "scale", {0}, floats(Type::Float2, {n + 0.375, n + 0.625}), true});
    }
    return r;
}

ActiveCamera testCamera() {
    ActiveCamera c;
    c.valid = true;
    c.position = {0.1, 0.2, 0.3};
    c.rotation = {0, 1, 0, 0};
    c.aspectRatio = 1.5;
    c.yfov = 0.7;
    c.xmag = c.ymag = 1;
    c.znear = 0.01;
    c.zfar = kInf;
    return c;
}

Ref::Kind kindOf(const std::string& array) {
    static const std::map<std::string, Ref::Kind> kinds{
        {"nodes", Ref::Kind::Node},       {"meshes", Ref::Kind::Mesh},   {"primitives", Ref::Kind::Primitive},
        {"materials", Ref::Kind::Material}, {"cameras", Ref::Kind::Camera}, {"scenes", Ref::Kind::Scene},
        {"skins", Ref::Kind::Skin},       {"lights", Ref::Kind::Light},  {"animations", Ref::Kind::Animation}};
    return kinds.at(array);
}

struct Bindable {
    std::string text;
    std::vector<Value> params;
};
// The pointer of a row as a template: literal indices, int parameters or (for {}) ref parameters.
enum class How { Literal, Int, Reference };
Bindable bindable(const Row& row, How how) {
    Bindable b;
    std::istringstream in(row.pointer.substr(1));
    std::string segment, before;
    for (size_t i = 0; std::getline(in, segment, '/'); before = segment) {
        if (segment == "<EXTENSION_NAME>") {
            segment = "KHR_node_hoverability";
        }
        if (segment != "{}" && segment != "[]") {
            b.text += "/" + segment;
            continue;
        }
        const uint32_t at = row.at.at(i++);
        const std::string name = "p" + std::to_string(i);
        if (how == How::Literal) {
            b.text += "/" + std::to_string(at);
        } else if (how == How::Int || segment == "[]") {
            b.text += "/[" + name + "]";
            b.params.push_back(intValue(static_cast<int32_t>(at)));
        } else {
            b.text += "/{" + name + "}";
            const bool primitive = before == "primitives";
            b.params.push_back(primitive ? ref(Ref::Kind::Primitive, row.at[0], at) : ref(kindOf(before), at));
        }
    }
    return b;
}

} // namespace

TEST_SUITE("interactivity.object_model") {

TEST_CASE("object_model.pointers: type, access and value of every pointer of the specifications") {
    const asset::ModelData data = testModel();
    const std::vector<Row> table = rows();

    // The table has every pointer of the specifications, and no other.
    std::map<std::string, std::string> spec;
    std::istringstream lines(kSpecPointers);
    for (std::string line; std::getline(lines, line);) {
        if (!line.empty()) {
            const size_t space = line.find(' ');
            spec[line.substr(0, space)] = line.substr(space + 1);
        }
    }
    CHECK(spec.size() == 164);
    const std::set<std::string> own{"/nodes/{}/weights", "/extensions/KHR_interactivity/delays/{}",
                                    "/extensions/KHR_interactivity/events/{}"}; // tests of their own below
    std::set<std::string> covered = own;
    for (const Row& row : table) {
        CAPTURE(row.pointer);
        REQUIRE(spec.contains(row.pointer));
        CHECK(spec[row.pointer] == typeName(row.expected.type));
        CHECK(covered.insert(row.pointer).second);
    }
    for (const auto& [pointer, type] : spec) {
        CHECK_MESSAGE(covered.contains(pointer), pointer);
    }

    for (const How how : {How::Literal, How::Int, How::Reference}) {
        Pointers p(data);
        p.model.setActiveCamera(testCamera());
        for (const Row& row : table) {
            CAPTURE(row.pointer);
            const Bindable b = bindable(row, how);
            const auto pointer = p(b.text, b.params);
            const std::optional<Value> v = p.model.get(pointer, row.expected.type);
            REQUIRE(v.has_value());
            CHECK_MESSAGE(same(*v, row.expected), "first components " << v->f[0] << " " << v->f[1] << ", int " << v->i);
            CHECK((p.model.writableType(pointer) == (row.writable ? std::optional(row.expected.type) : std::nullopt)));
            for (uint32_t t = 0; t < kTypeCount; ++t) { // no other type, but see /scene in ObjectModel::get
                const auto type = static_cast<Type>(t);
                if (type != row.expected.type && !(row.pointer == "/scene" && type == Type::Int)) {
                    CHECK_FALSE(p.model.get(pointer, type).has_value());
                    CHECK_FALSE(p.model.set(pointer, defaultValue(type)));
                }
            }
            Value other = row.expected; // write another value and read it back
            other.b = other.type == Type::Bool && !other.b;
            for (uint32_t c = 0; c < floatCount(other.type); ++c) {
                other.f[c] = 0.5 + c;
            }
            CHECK(p.model.set(pointer, other) == row.writable);
            const std::optional<Value> after = p.model.get(pointer, row.expected.type);
            REQUIRE(after.has_value());
            CHECK(same(*after, row.writable ? other : row.expected));
            if (row.writable) { // the value of another row can depend on it
                CHECK(p.model.set(pointer, row.expected));
            }
        }
    }
}

TEST_CASE("object_model.undefined: pointers that do not resolve") {
    const asset::ModelData data = testModel();
    Pointers p(data);
    const std::pair<const char*, Type> none[] = {
        {"", Type::Ref},
        {"/", Type::Ref},
        {"/nodes", Type::Ref},
        {"/nodes/4", Type::Ref},
        {"/nodes/01/scale", Type::Float3},
        {"/nodes/-1/scale", Type::Float3},
        {"/nodes/99999999999/scale", Type::Float3},
        {"/nodes/1/scale/0", Type::Float},
        {"/nodes/1/weights", Type::Float2}, // float[]
        {"/nodes/1/weights/2", Type::Float},
        {"/nodes/0/weights/0", Type::Float},   // no mesh
        {"/nodes/0/weights.length", Type::Int}, // no mesh
        {"/nodes/3/weights/0", Type::Float},   // no morph targets
        {"/meshes/0/weights", Type::Float2},
        {"/meshes/0/weights/0", Type::Float},
        {"/meshes/0/weights.length", Type::Int},
        {"/nodes/2/rotation", Type::Float4}, // a node with a matrix
        {"/nodes/2/scale", Type::Float3},
        {"/nodes/0/parent", Type::Ref}, // a root
        {"/nodes/0/mesh", Type::Ref},
        {"/nodes/0/skin", Type::Ref},
        {"/nodes/2/camera", Type::Ref},
        {"/nodes/0/children/2", Type::Ref},
        {"/meshes/0/primitives/0/material", Type::Ref}, // the default material
        {"/meshes/0/primitives/2", Type::Ref},
        {"/cameras/0/orthographic/xmag", Type::Float},
        {"/cameras/1/perspective/yfov", Type::Float},
        {"/cameras/1/perspective/zfar", Type::Float},
        {"/extensions/KHR_lights_punctual/lights/1/spot/innerConeAngle", Type::Float}, // a point light
        {"/materials/1/normalTexture/scale", Type::Float},
        {"/materials/1/extensions/KHR_materials_ior/ior", Type::Float},
        {"/extensions/KHR_interactivity/asset/extensions/EXT_not_supported/enabled", Type::Bool},
        {"/extensions/KHR_interactivity/asset/extensions/KHR_node_visibility/enabled", Type::Bool}, // not used
        {"/extensions/KHR_interactivity/delays/0", Type::Ref},
        {"/nodes/0/extras/a", Type::Int},
    };
    for (const auto& [text, type] : none) {
        CAPTURE(text);
        CHECK_FALSE(p.get(text, type).has_value());
        CHECK_FALSE(p.set(text, defaultValue(type)));
        const auto bound = p(text);
        CHECK_FALSE(p.model.writableType(bound).has_value());
        CHECK_FALSE(p.model.property(bound).has_value());
    }
    // A list position is not a reference, not even one of the right index.
    CHECK_FALSE(p.get("/nodes/0/children/{i}", Type::Ref, {ref(Ref::Kind::Node, 0)}).has_value());
    CHECK_FALSE(p.get("/nodes/1/weights/{i}", Type::Float, {ref(Ref::Kind::Node, 0)}).has_value());
    // A number in the place of a name.
    CHECK_FALSE(p.get("/nodes/0/[i]", Type::Float3, {intValue(0)}).has_value());

    // Without a default scene there is no /scene.
    asset::ModelData noScene = data;
    noScene.defaultScene = -1;
    Pointers q(noScene);
    CHECK_FALSE(q.get("/scene", Type::Ref).has_value());
    CHECK(p.get("/scene", Type::Int)->i == 0); // ObjectModel::get
}

TEST_CASE("object_model.foreign_ref: a ref of another session or kind does not resolve") {
    const asset::ModelData data = testModel();
    Pointers p(data);
    const Value translation = floats(Type::Float3, {1, 1, 1});
    for (const Value& bad : {refValue(Ref::Kind::Node, 2, 1), ref(Ref::Kind::Mesh, 1), ref(Ref::Kind::Node, 4), refValue(Ref::Kind::Null, 0, 0)}) {
        CHECK_FALSE(p.get("/nodes/{n}/translation", Type::Float3, {bad}).has_value());
        CHECK_FALSE(p.set("/nodes/{n}/translation", translation, {bad}));
    }
    CHECK(p.get("/nodes/{n}/translation", Type::Float3, {ref(Ref::Kind::Node, 1)}).has_value());
    CHECK_FALSE(p.get("/meshes/1/primitives/{p}", Type::Ref, {ref(Ref::Kind::Primitive, 0, 0)}).has_value()); // of mesh 0
    CHECK_FALSE(p.get("/meshes/0/primitives/{p}", Type::Ref, {refValue(Ref::Kind::Primitive, 2, 0, 0)}).has_value());
}

TEST_CASE("object_model.double: the pose holds a float, pointer/get returns the double that was set") {
    // The Khronos test asset pointer/set_and_get compares 1.2, 2.2 and 2.3 with math/eq after a pointer/set (ObjectModel.h).
    asset::ModelData data = testModel();
    data.materials[0].alphaCutoff = 0.1f;
    Pointers p(data);
    const auto alpha = [&](const char* pointer) { return p.get(pointer, Type::Float)->f[0]; };
    CHECK(alpha("/materials/0/alphaCutoff") == single(0.1)); // a value of the asset
    REQUIRE(p.set("/materials/0/alphaCutoff", floatValue(0.7)));
    CHECK(p.model.pose().materials[0].alphaCutoff == 0.7f);
    CHECK(alpha("/materials/0/alphaCutoff") == 0.7);
    CHECK(p.get("/materials/[m]/alphaCutoff", Type::Float, {intValue(0)})->f[0] == 0.7); // the property, not the pointer
    // Another writer of the pose: its float.
    REQUIRE(p.set("/nodes/3/translation", floats(Type::Float3, {0.1, 0.2, 0.3})));
    AnimationControl& animations = *p.model.animations();
    animations.start(0, 1.1, 2.0, 1.0, 0, 1);
    animations.update();
    const std::optional<Value> moved = p.get("/nodes/3/translation", Type::Float3);
    REQUIRE(moved.has_value());
    CHECK(moved->f[0] == static_cast<double>(p.model.pose().nodes[3].translation[0]));
    CHECK(moved->f[0] == doctest::Approx(0.4));
    // 0 is "infinite" in the pose, so the asset's 0 reads as infinity; a 0 that the graph wrote reads as 0.
    const char* const range = "/extensions/KHR_lights_punctual/lights/0/range";
    CHECK(p.get(range, Type::Float)->f[0] == kInf);
    REQUIRE(p.set(range, floatValue(0.0)));
    CHECK(p.get(range, Type::Float)->f[0] == 0.0);
    REQUIRE(p.set(range, floatValue(kInf)));
    CHECK(p.get(range, Type::Float)->f[0] == kInf);
    // Out of range is not an error.
    REQUIRE(p.set("/materials/0/pbrMetallicRoughness/metallicFactor", floatValue(2.0)));
    CHECK(p.get("/materials/0/pbrMetallicRoughness/metallicFactor", Type::Float)->f[0] == 2.0);
}

TEST_CASE("object_model.pose: what a write changes") {
    const asset::ModelData data = testModel();
    Pointers p(data);
    const uint64_t before = p.model.poseVersion();
    CHECK(p.get("/nodes/1/translation", Type::Float3).has_value());
    CHECK(p.model.poseVersion() == before);
    // The translation of a node with a matrix is the last column of the matrix.
    CHECK(same(*p.get("/nodes/2/translation", Type::Float3), floats(Type::Float3, {7, 8, 9})));
    REQUIRE(p.set("/nodes/2/translation", floats(Type::Float3, {1, 0, -1})));
    CHECK(p.model.poseVersion() != before);
    CHECK(p.model.pose().nodes[2].matrix[12] == 1.0f);
    CHECK(p.model.pose().nodes[2].matrix[14] == -1.0f);
    CHECK(p.get("/nodes/2/globalMatrix", Type::Float4x4)->f[12] == 3.0); // 1 + 2 * 1
    CHECK(p.model.worldMatrices()[2].m[12] == 3.0f);
    REQUIRE(p.set("/nodes/0/translation", floats(Type::Float3, {0, 0, 0})));
    CHECK(p.model.worldMatrices()[2].m[12] == 2.0f);
    // A weight belongs to the node: the other node with the mesh keeps its values.
    REQUIRE(p.set("/nodes/1/weights/0", floatValue(1.0)));
    CHECK(p.get("/nodes/1/weights/0", Type::Float)->f[0] == 1.0);
    CHECK(p.get("/nodes/1/weights/1", Type::Float)->f[0] == 0.5);
    CHECK(p.get("/nodes/2/weights/0", Type::Float)->f[0] == 0.25);
    // Infinity is "no range" and "no far plane".
    REQUIRE(p.set("/extensions/KHR_lights_punctual/lights/0/range", floatValue(3.0)));
    CHECK(p.model.pose().lights[0].range == 3.0f);
    REQUIRE(p.set("/extensions/KHR_lights_punctual/lights/0/range", floatValue(kInf)));
    CHECK(p.model.pose().lights[0].range == 0.0f);
    REQUIRE(p.set("/cameras/0/perspective/aspectRatio", floatValue(2.0)));
    CHECK(p.model.pose().cameras[0].aspectRatio == 2.0f);
    // The same value again is no change.
    const uint64_t now = p.model.poseVersion();
    REQUIRE(p.set("/cameras/0/perspective/aspectRatio", floatValue(2.0)));
    CHECK(p.model.poseVersion() == now);
    // Without an active camera its values are NaN, and so is the aspect ratio that comes from it.
    Pointers q(data);
    CHECK(std::isnan(q.get("/extensions/KHR_interactivity/activeCamera/position", Type::Float3)->f[2]));
    CHECK(std::isnan(q.get("/cameras/0/perspective/aspectRatio", Type::Float)->f[0]));
    ActiveCamera ortho = testCamera();
    ortho.orthographic = true;
    q.model.setActiveCamera(ortho);
    CHECK(q.get("/extensions/KHR_interactivity/activeCamera/orthographic/xmag", Type::Float)->f[0] == 1.0);
    CHECK(std::isnan(q.get("/extensions/KHR_interactivity/activeCamera/perspective/znear", Type::Float)->f[0]));
}

TEST_CASE("object_model.inheritance: hoverable and selectable") {
    asset::ModelData data = testModel();
    data.nodes[1].hoverable = false;
    data.nodes[0].selectable = false;
    Pointers p(data);
    CHECK(p.model.hoverable(0));
    CHECK_FALSE(p.model.hoverable(1)); // own value
    CHECK(p.model.hoverable(2));
    for (const uint32_t n : {0u, 1u, 2u}) {
        CHECK_FALSE(p.model.selectable(n)); // the parent's value
    }
    CHECK(p.model.selectable(3));
    // The property is the own value.
    CHECK(p.get("/nodes/1/extensions/KHR_node_selectability/selectable", Type::Bool)->b);
    REQUIRE(p.set("/nodes/0/extensions/KHR_node_selectability/selectable", boolValue(true)));
    CHECK(p.model.selectable(1));
    REQUIRE(p.set("/nodes/0/extensions/KHR_node_hoverability/hoverable", boolValue(false)));
    CHECK_FALSE(p.model.hoverable(2));
    REQUIRE(p.set("/nodes/0/extensions/KHR_node_visibility/visible", boolValue(false)));
    CHECK(p.model.pose().visible[0] == 0);
    CHECK(p.model.pose().visible[1] == 1);
}

TEST_CASE("object_model.runtime: delay and event references, limits") {
    const asset::ModelData data = testModel();
    Builder b;
    const int t = static_cast<int>(Type::Ref);
    const size_t start = b.node("event/onStart");
    const size_t delay = b.node("flow/setDelay", {{"duration", B::lit(1.0)}});
    const size_t tick = b.node("event/onTick");
    b.connect(start, "out", delay);
    const auto valid = [&](const char* pointer, nlohmann::json r) {
        return b.node("pointer/get", {{"r", std::move(r)}}, {{"pointer", pointer}, {"type", t}});
    };
    const char* const delays = "/extensions/KHR_interactivity/delays/{r}";
    const char* const events = "/extensions/KHR_interactivity/events/{r}";
    const size_t a = valid(delays, B::from(delay, "lastDelay")), c = valid(events, B::from(tick, "event"));
    const size_t d = valid(delays, B::from(tick, "event")), e = valid(events, B::from(delay, "lastDelay"));
    const size_t limit = b.node("pointer/get", {}, {{"pointer", "/extensions/KHR_interactivity/limits/maxActiveDelays"}, {"type", static_cast<int>(Type::Int)}});
    b.log(tick, "out", "{a} {c} {d} {e} {l}",
          {{"a", B::from(a, "isValid")}, {"c", B::from(c, "isValid")}, {"d", B::from(d, "isValid")}, {"e", B::from(e, "isValid")}, {"l", B::from(limit)}});
    ObjectModel model(data, kSession);
    RuntimeLimits limits;
    limits.maxDelays = 5;
    Runtime runtime(b.build(), model, limits, kSession);
    Trace trace;
    for (const double time : {0.0, 0.5, 1.0}) {
        runtime.tick(time);
        for (const LogLine& l : runtime.takeLog()) {
            trace.push_back(l.text);
        }
    }
    CHECK(trace == Trace{"true true false false 5", "true true false false 5", "false true false false 5"});
}

TEST_CASE("object_model.interpolate: easing, slerp, replacement") {
    const asset::ModelData data = testModel();
    Builder b;
    const int f3 = static_cast<int>(Type::Float3), f4 = static_cast<int>(Type::Float4);
    const nlohmann::json p1 = B::lit(Type::Float2, {0, 0}), p2 = B::lit(Type::Float2, {1, 1});
    const size_t start = b.node("event/onStart");
    const size_t set = b.receive(b.event("set")), again = b.receive(b.event("again")), zero = b.receive(b.event("zero"));
    const auto interpolate = [&](const char* pointer, int type, nlohmann::json value, double duration, nlohmann::json more = nlohmann::json::object()) {
        nlohmann::json values = {{"value", std::move(value)}, {"duration", B::lit(duration)}, {"p1", p1}, {"p2", p2}};
        values.update(more);
        const size_t n = b.node("pointer/interpolate", values, {{"pointer", pointer}, {"type", type}});
        b.log(n, "err", "err");
        return n;
    };
    const size_t seq = b.node("flow/sequence");
    b.connect(start, "out", seq);
    const double h = std::sqrt(0.5);
    const size_t rotation = interpolate("/nodes/0/rotation", f4, B::lit(Type::Float4, {0, h, 0, h}), 2.0);
    const size_t move = interpolate("/nodes/0/translation", f3, B::lit(Type::Float3, {3, 2, 3}), 1.0);
    const size_t readOnly = interpolate("/nodes/0/matrix", static_cast<int>(Type::Float4x4), B::lit(Type::Float4x4), 1.0);
    const size_t wrongType = interpolate("/nodes/0/scale", f4, B::lit(Type::Float4), 1.0);
    b.connect(seq, "0", rotation).connect(seq, "1", move).connect(seq, "2", readOnly).connect(seq, "3", wrongType);
    b.log(move, "done", "moved");
    b.log(rotation, "done", "rotated");
    // The same property through a parameter: it replaces the first one.
    const size_t replace = interpolate("/nodes/[n]/translation", f3, B::lit(Type::Float3, {0, 0, 0}), 1.0, {{"n", B::lit(0)}});
    b.connect(again, "out", replace);
    b.log(replace, "done", "replaced");
    const size_t write = b.node("pointer/set", {{"value", B::lit(Type::Float3, {9, 9, 9})}}, {{"pointer", "/nodes/0/translation"}, {"type", f3}});
    b.connect(set, "out", write);
    const size_t now = interpolate("/nodes/0/translation", f3, B::lit(Type::Float3, {5, 5, 5}), 0.0);
    b.connect(zero, "out", now);
    b.log(now, "done", "now");
    ObjectModel model(data, kSession);
    Runtime runtime(b.build(), model, RuntimeLimits{}, kSession);
    const auto at = [&](double time) {
        runtime.tick(time);
        Trace t;
        for (const LogLine& l : runtime.takeLog()) {
            t.push_back(l.text);
        }
        return t;
    };
    const auto x = [&] { return model.pose().nodes[0].translation[0]; };
    CHECK(at(0.0) == Trace{"err", "err"});
    CHECK(at(0.5).empty());
    CHECK(x() == doctest::Approx(2.0));
    CHECK(model.pose().nodes[0].rotation[1] == doctest::Approx(std::sin(3.14159265358979323846 / 16)).epsilon(1e-6)); // slerp
    runtime.send({"again", {}});
    CHECK(at(0.5).empty());
    CHECK(at(1.0).empty()); // "moved" does not run
    CHECK(x() == doctest::Approx(1.0));
    CHECK(at(1.5) == Trace{"replaced"});
    CHECK(x() == 0.0f);
    CHECK(at(2.0) == Trace{"rotated"});
    CHECK(model.pose().nodes[0].rotation[1] == static_cast<float>(h));
    runtime.send({"again", {}});
    CHECK(at(2.0).empty());
    runtime.send({"set", {}}); // pointer/set ends the interpolation
    CHECK(at(2.5).empty());
    CHECK(at(9.0).empty());
    CHECK(x() == 9.0f);
    runtime.send({"zero", {}});
    CHECK(at(9.0) == Trace{"now"});
    CHECK(x() == 5.0f);
}

TEST_CASE("object_model.interpolate: a replacement does not count against the limit") {
    const asset::ModelData data = testModel();
    Builder b;
    const nlohmann::json p1 = B::lit(Type::Float2, {0, 0}), p2 = B::lit(Type::Float2, {1, 1});
    const size_t again = b.receive(b.event("again")), other = b.receive(b.event("other"));
    const auto interpolate = [&](const char* pointer, const char* name) {
        const size_t n = b.node("pointer/interpolate", {{"value", B::lit(Type::Float3, {0, 0, 0})}, {"duration", B::lit(1.0)}, {"p1", p1}, {"p2", p2}},
                                {{"pointer", pointer}, {"type", static_cast<int>(Type::Float3)}});
        b.log(n, "out", std::string(name) + " out");
        b.log(n, "err", std::string(name) + " err");
        return n;
    };
    b.connect(again, "out", interpolate("/nodes/0/translation", "translation"));
    b.connect(other, "out", interpolate("/nodes/0/scale", "scale"));
    ObjectModel model(data, kSession);
    RuntimeLimits limits;
    limits.maxPropertyInterpolations = 1;
    Runtime runtime(b.build(), model, limits, kSession);
    Trace t;
    for (const char* id : {"again", "again", "other"}) {
        runtime.send({id, {}});
        runtime.tick(0.0);
        for (const LogLine& l : runtime.takeLog()) {
            t.push_back(l.text);
        }
    }
    CHECK(t == Trace{"translation out", "translation out", "scale err"});
}

TEST_CASE("object_model.write_set: the objects a graph can change") {
    const asset::ModelData data = testModel();
    using Marks = std::vector<uint8_t>;
    const auto of = [&](const char* op, const char* pointer, Type type, nlohmann::json more = nlohmann::json::object()) {
        Builder b;
        nlohmann::json values = {{"value", B::lit(type)}};
        values.update(more);
        b.node(op, values, {{"pointer", pointer}, {"type", static_cast<int>(type)}});
        return writeSet(*b.build(), data);
    };
    const nlohmann::json reference = {{"n", B::lit(Type::Ref)}}, index = {{"n", B::lit(0)}};
    WriteSet w = of("pointer/set", "/nodes/1/translation", Type::Float3);
    CHECK(w.nodes == Marks{0, 1, 0, 0});
    CHECK(w.meshWeights == Marks{0, 0});
    CHECK(w.materials == Marks{0, 0});
    CHECK(w.lights == Marks{0, 0});
    CHECK(w.cameras == Marks{0, 0});
    CHECK_FALSE(w.visibility);
    w = of("pointer/set", "/nodes/{n}/scale", Type::Float3, reference);
    CHECK(w.nodes == Marks{1, 1, 1, 1});
    w = of("pointer/set", "/nodes/9/scale", Type::Float3);
    CHECK(w.nodes == Marks{0, 0, 0, 0});
    w = of("pointer/set", "/nodes/2/weights/[n]", Type::Float, index);
    CHECK(w.nodes == Marks{0, 0, 0, 0});
    CHECK(w.meshWeights == Marks{1, 0});
    w = of("pointer/set", "/nodes/1/extensions/KHR_node_visibility/visible", Type::Bool);
    CHECK(w.visibility);
    CHECK(w.nodes == Marks{0, 0, 0, 0});
    w = of("pointer/set", "/materials/1/extensions/KHR_materials_ior/ior", Type::Float);
    CHECK(w.materials == Marks{0, 1});
    w = of("pointer/set", "/cameras/[n]/perspective/yfov", Type::Float, index);
    CHECK(w.cameras == Marks{1, 1});
    w = of("pointer/set", "/extensions/KHR_lights_punctual/lights/1/color", Type::Float3);
    CHECK(w.lights == Marks{0, 1});
    w = of("pointer/interpolate", "/nodes/0/rotation", Type::Float4,
           {{"duration", B::lit(1.0)}, {"p1", B::lit(Type::Float2)}, {"p2", B::lit(Type::Float2)}});
    CHECK(w.nodes == Marks{1, 0, 0, 0});
    // animation/start: the targets of all animations.
    Builder b;
    b.node("pointer/get", {}, {{"pointer", "/nodes/0/scale"}, {"type", static_cast<int>(Type::Float3)}}); // a read
    CHECK(writeSet(*b.build(), data).nodes == Marks{0, 0, 0, 0});
    b.node("animation/start", {{"animation", B::lit(Type::Ref)}, {"startTime", B::lit(0.0)}, {"endTime", B::lit(1.0)}, {"speed", B::lit(1.0)}});
    CHECK(writeSet(*b.build(), data).nodes == Marks{0, 0, 0, 1});
}

} // TEST_SUITE
