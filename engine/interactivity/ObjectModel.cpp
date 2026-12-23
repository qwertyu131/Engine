#include "interactivity/ObjectModel.h"

#include "asset/Extensions.h"
#include "scene/Scene.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <span>
#include <string>

namespace eng::interactivity {

namespace {

using Kind = scene::PointerTarget::Kind;

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr size_t kMaxResolved = 65536; // cached pointers; a graph can make up any number of parameter values

// ActiveCamera values, Resolved::sub.
enum : uint32_t { kPosition, kRotation, kAspectRatio, kYfov, kPerspectiveZnear, kPerspectiveZfar, kXmag, kYmag, kOrthoZnear, kOrthoZfar };

Type floatType(uint32_t components) {
    constexpr Type types[] = {Type::Float, Type::Float2, Type::Float3, Type::Float4};
    return types[components - 1];
}

std::vector<uint32_t> morphTargets(const asset::ModelData& model) {
    std::vector<uint32_t> counts;
    for (const asset::Mesh& mesh : model.meshes) {
        size_t n = 0;
        for (const asset::Primitive& p : mesh.primitives) {
            n = std::max(n, p.targets.size());
        }
        counts.push_back(static_cast<uint32_t>(n));
    }
    return counts;
}

// A core `weights` channel animates the weights of its node (`/nodes/{}/weights`), not of the mesh: other nodes with the
// mesh keep theirs. scene::channelTargets follows glTF-Sample-Renderer and gives the mesh for a node without own weights.
scene::ChannelTargets nodeTargets(const asset::ModelData& model, const std::vector<uint32_t>& morphs) {
    scene::ChannelTargets targets = scene::channelTargets(model);
    for (size_t a = 0; a < targets.size(); ++a) {
        for (size_t c = 0; c < targets[a].size(); ++c) {
            const asset::AnimationChannel& channel = model.animations[a].channels[c];
            scene::PointerTarget& t = targets[a][c];
            if (channel.path != asset::AnimationChannel::Path::Weights || t.kind == Kind::NodeWeights || channel.node < 0 ||
                static_cast<size_t>(channel.node) >= model.nodes.size()) {
                continue;
            }
            const int mesh = model.nodes[static_cast<size_t>(channel.node)].mesh;
            const uint32_t count = mesh < 0 ? 0 : morphs[static_cast<size_t>(mesh)];
            const bool sampled = channel.sampler >= 0 && static_cast<size_t>(channel.sampler) < model.animations[a].samplers.size();
            if (count > 0 && sampled) {
                t = {};
                t.kind = Kind::NodeWeights;
                t.index = channel.node;
                t.components = count;
            }
        }
    }
    return targets;
}

std::optional<uint32_t> parseIndex(std::string_view s) {
    uint32_t i = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), i);
    const bool strict = !s.empty() && r.ec == std::errc{} && r.ptr == s.data() + s.size() && (s.size() == 1 || s[0] != '0');
    return strict ? std::optional(i) : std::nullopt;
}

std::string unescaped(std::string_view s) {
    std::vector<std::string> one = scene::splitPointer("/" + std::string(s));
    return one.empty() ? std::string() : one.front();
}

} // namespace

// One path segment: the escaped text of a literal, or a parameter value.
struct ObjectModel::Segment {
    std::string_view text;
    const Value* parameter = nullptr;
    bool operator==(std::string_view name) const { return !parameter && text == name; }
};

size_t ObjectModel::KeyHash::operator()(const Key& key) const {
    uint64_t h = 0xcbf29ce484222325u;
    for (const uint64_t k : key) {
        h = (h ^ k) * 0x100000001b3u;
        h ^= h >> 32;
    }
    return static_cast<size_t>(h);
}

ObjectModel::ObjectModel(const asset::ModelData& model, uint32_t sessionId)
    : m_model(model), m_session(sessionId), m_pose(scene::restPose(model)), m_morphTargets(morphTargets(model)),
      m_targets(nodeTargets(model, m_morphTargets)), m_animations(model, m_targets, m_pose, sessionId) {
    for (const asset::Node& n : model.nodes) {
        m_hoverable.push_back(n.hoverable ? 1 : 0);
        m_selectable.push_back(n.selectable ? 1 : 0);
    }
    for (const std::vector<scene::PointerTarget>& channels : m_targets) {
        for (const scene::PointerTarget& t : channels) {
            if (t.kind == Kind::NodeWeights) {
                ownWeights(static_cast<uint32_t>(t.index));
            }
        }
    }
}

void ObjectModel::attach(const RuntimeState* runtime) {
    m_runtime = runtime;
    m_resolved.clear(); // the templates belonged to the last runtime
    m_animations.stopAll();
}

// --- resolution -----------------------------------------------------------------------------------------------------

std::optional<uint32_t> ObjectModel::objectIndex(const Segment& segment, Ref::Kind kind, size_t count) const {
    uint32_t i = 0;
    if (!segment.parameter) {
        const std::optional<uint32_t> literal = parseIndex(segment.text);
        if (!literal) {
            return std::nullopt;
        }
        i = *literal;
    } else if (segment.parameter->type == Type::Ref) {
        const Ref& r = segment.parameter->ref;
        if (kind == Ref::Kind::Null || r.kind != kind || r.session != m_session) {
            return std::nullopt;
        }
        i = r.index;
    } else if (segment.parameter->type == Type::Int && segment.parameter->i >= 0) {
        i = static_cast<uint32_t>(segment.parameter->i);
    } else {
        return std::nullopt;
    }
    return i < count ? std::optional(i) : std::nullopt;
}

ObjectModel::Resolved ObjectModel::reference(Ref::Kind kind, int index, uint32_t sub) const {
    Resolved r;
    if (index >= 0) {
        r.property = Property::Constant;
        r.type = Type::Ref;
        r.constant = defaultValue(Type::Ref);
        r.constant.ref = {kind, m_session, static_cast<uint32_t>(index), sub, 0};
    }
    return r;
}

const ObjectModel::Resolved& ObjectModel::resolve(const BoundPointer& pointer) {
    m_key.assign(1, reinterpret_cast<uintptr_t>(pointer.pointer));
    for (const Value& v : pointer.params) {
        if (v.type == Type::Ref) {
            m_key.push_back((static_cast<uint64_t>(v.ref.kind) << 32) | v.ref.session);
            m_key.push_back((static_cast<uint64_t>(v.ref.sub) << 32) | v.ref.index);
            m_key.push_back(v.ref.serial);
        } else {
            m_key.push_back(static_cast<uint32_t>(v.i));
        }
    }
    if (const auto it = m_resolved.find(m_key); it != m_resolved.end()) {
        return it->second;
    }
    m_work += 8; // string work, once per pointer and parameter values
    std::vector<Segment> path;
    for (const PointerTemplate::Segment& s : pointer.pointer->segments) {
        path.push_back({s.literal, s.parameter < 0 ? nullptr : &pointer.params[static_cast<size_t>(s.parameter)]});
    }
    if (m_resolved.size() >= kMaxResolved) {
        m_resolved.clear();
    }
    return m_resolved.emplace(m_key, resolveSegments(path)).first->second;
}

ObjectModel::Resolved ObjectModel::resolveSegments(std::span<const Segment> s) const {
    const auto constantInt = [](size_t n) {
        Resolved r;
        r.property = Property::Constant;
        r.type = Type::Int;
        r.constant = defaultValue(Type::Int);
        r.constant.i = static_cast<int32_t>(n);
        return r;
    };
    if (s.empty()) {
        return {};
    }
    if (s.size() == 1) {
        if (s[0] == "scene") {
            Resolved r = reference(Ref::Kind::Scene, m_model.defaultScene);
            r.property = r.property == Property::None ? Property::None : Property::Scene;
            return r;
        }
        const std::pair<std::string_view, size_t> lengths[] = {
            {"animations.length", m_model.animations.size()}, {"cameras.length", m_model.cameras.size()},
            {"materials.length", m_model.materials.size()},   {"meshes.length", m_model.meshes.size()},
            {"nodes.length", m_model.nodes.size()},           {"scenes.length", m_model.scenes.size()},
            {"skins.length", m_model.skins.size()},
        };
        for (const auto& [name, count] : lengths) {
            if (s[0] == name) {
                return constantInt(count);
            }
        }
        return {};
    }
    if (s[0] == "extensions") {
        if (s[1] == "KHR_interactivity") {
            return resolveInteractivity(s.subspan(2));
        }
        if (s[1] != "KHR_lights_punctual" || s.size() < 3) {
            return {};
        }
        if (s.size() == 3) {
            return s[2] == "lights.length" ? constantInt(m_model.lights.size()) : Resolved{};
        }
        const std::optional<uint32_t> light =
            s[2] == "lights" ? objectIndex(s[3], Ref::Kind::Light, m_model.lights.size()) : std::nullopt;
        if (!light) {
            return {};
        }
        if (s.size() == 4) {
            return reference(Ref::Kind::Light, static_cast<int>(*light));
        }
        if (s.size() == 5 && s[4] == "range") {
            return {Property::LightRange, Type::Float, true, *light, 0, {}, {}};
        }
        return resolveProperty(s, 3, *light);
    }

    const std::tuple<std::string_view, Ref::Kind, size_t> arrays[] = {
        {"nodes", Ref::Kind::Node, m_model.nodes.size()},           {"meshes", Ref::Kind::Mesh, m_model.meshes.size()},
        {"materials", Ref::Kind::Material, m_model.materials.size()}, {"cameras", Ref::Kind::Camera, m_model.cameras.size()},
        {"scenes", Ref::Kind::Scene, m_model.scenes.size()},        {"skins", Ref::Kind::Skin, m_model.skins.size()},
        {"animations", Ref::Kind::Animation, m_model.animations.size()},
    };
    const auto array = std::find_if(std::begin(arrays), std::end(arrays), [&](const auto& a) { return s[0] == std::get<0>(a); });
    if (array == std::end(arrays)) {
        return {};
    }
    const Ref::Kind kind = std::get<1>(*array);
    const std::optional<uint32_t> index = objectIndex(s[1], kind, std::get<2>(*array));
    if (!index) {
        return {};
    }
    const uint32_t i = *index;
    if (s.size() == 2) {
        return reference(kind, static_cast<int>(i));
    }
    // An array of nodes: `<name>.length` and `<name>/[]`. A list position cannot be a reference.
    const auto list = [&](std::string_view name, const std::vector<int>& nodes) -> std::optional<Resolved> {
        if (s.size() == 3 && !s[2].parameter && s[2].text.ends_with(".length") &&
            s[2].text.substr(0, s[2].text.size() - 7) == name) {
            return constantInt(nodes.size());
        }
        if (s.size() == 4 && s[2] == name) {
            const std::optional<uint32_t> at = objectIndex(s[3], Ref::Kind::Null, nodes.size());
            return at ? reference(Ref::Kind::Node, nodes[*at]) : Resolved{};
        }
        return std::nullopt;
    };
    switch (kind) {
    case Ref::Kind::Node:
        if (const std::optional<Resolved> r = list("children", m_model.nodes[i].children)) {
            return *r;
        }
        if (s.size() == 3 && s[2] == "weights.length") {
            const int mesh = m_model.nodes[i].mesh;
            return mesh < 0 ? Resolved{} : constantInt(m_morphTargets[static_cast<size_t>(mesh)]);
        }
        return resolveNode(s, i);
    case Ref::Kind::Mesh:
        if (s.size() == 3 && s[2] == "primitives.length") {
            return constantInt(m_model.meshes[i].primitives.size());
        }
        return resolveMesh(s, i);
    case Ref::Kind::Material:
        if (s.size() == 3 && s[2] == "doubleSided") {
            Resolved r{Property::Constant, Type::Bool, false, i, 0, {}, defaultValue(Type::Bool)};
            r.constant.b = m_model.materials[i].doubleSided;
            return r;
        }
        return resolveProperty(s, 1, i);
    case Ref::Kind::Camera:
        if (s.size() == 4 && s[2] == "perspective" && m_model.cameras[i].type == asset::Camera::Type::Perspective) {
            if (s[3] == "aspectRatio") {
                return {Property::CameraAspectRatio, Type::Float, true, i, 0, {}, {}};
            }
            if (s[3] == "zfar") {
                return {Property::CameraZfar, Type::Float, true, i, 0, {}, {}};
            }
        }
        return resolveProperty(s, 1, i);
    case Ref::Kind::Scene: return list("nodes", m_model.scenes[i].nodes).value_or(Resolved{});
    case Ref::Kind::Skin:
        if (s.size() == 3 && s[2] == "skeleton") {
            return reference(Ref::Kind::Node, m_model.skins[i].skeleton);
        }
        return list("joints", m_model.skins[i].joints).value_or(Resolved{});
    case Ref::Kind::Animation: return resolveAnimation(s, i);
    default: return {};
    }
}

ObjectModel::Resolved ObjectModel::resolveNode(std::span<const Segment> s, uint32_t node) const {
    const asset::Node& n = m_model.nodes[node];
    const auto property = [&](Property p, Type type, bool writable, uint32_t sub = 0) {
        return Resolved{p, type, writable, node, sub, {}, {}};
    };
    if (s.size() == 3) {
        if (s[2] == "camera") {
            return reference(Ref::Kind::Camera, n.camera);
        }
        if (s[2] == "mesh") {
            return reference(Ref::Kind::Mesh, n.mesh);
        }
        if (s[2] == "skin") {
            return reference(Ref::Kind::Skin, n.skin);
        }
        if (s[2] == "parent") {
            return reference(Ref::Kind::Node, n.parent);
        }
        if (s[2] == "matrix") {
            return property(Property::NodeMatrix, Type::Float4x4, false);
        }
        if (s[2] == "globalMatrix") {
            return property(Property::NodeGlobalMatrix, Type::Float4x4, false);
        }
        if (n.hasMatrix) {
            // The decomposition of a matrix is ambiguous for rotation and scale, but not for the translation.
            return s[2] == "translation" ? property(Property::NodeMatrixTranslation, Type::Float3, true) : Resolved{};
        }
    }
    if (s.size() == 4 && s[2] == "weights" && n.mesh >= 0) {
        const std::optional<uint32_t> at = objectIndex(s[3], Ref::Kind::Null, m_morphTargets[static_cast<size_t>(n.mesh)]);
        return at ? property(Property::NodeWeight, Type::Float, true, *at) : Resolved{};
    }
    if (s.size() == 5 && s[2] == "extensions") {
        if (s[3] == "KHR_lights_punctual" && s[4] == "light") {
            return reference(Ref::Kind::Light, n.light);
        }
        if (s[3] == "KHR_node_hoverability" && s[4] == "hoverable") {
            return property(Property::NodeHoverable, Type::Bool, true);
        }
        if (s[3] == "KHR_node_selectability" && s[4] == "selectable") {
            return property(Property::NodeSelectable, Type::Bool, true);
        }
        if (s[3] == "KHR_node_visibility" && s[4] == "visible") {
            return property(Property::NodeVisible, Type::Bool, true);
        }
    }
    return resolveProperty(s, 1, node);
}

ObjectModel::Resolved ObjectModel::resolveMesh(std::span<const Segment> s, uint32_t mesh) const {
    // Not /meshes/{}/weights, which animations know: the Object Model has no such pointer.
    if (s.size() < 4 || s[2] != "primitives") {
        return {};
    }
    const std::vector<asset::Primitive>& primitives = m_model.meshes[mesh].primitives;
    uint32_t p = 0;
    if (s[3].parameter && s[3].parameter->type == Type::Ref) {
        const Ref& r = s[3].parameter->ref;
        if (r.kind != Ref::Kind::Primitive || r.session != m_session || r.index != mesh || r.sub >= primitives.size()) {
            return {};
        }
        p = r.sub;
    } else {
        const std::optional<uint32_t> at = objectIndex(s[3], Ref::Kind::Null, primitives.size());
        if (!at) {
            return {};
        }
        p = *at;
    }
    if (s.size() == 4) {
        return reference(Ref::Kind::Primitive, static_cast<int>(mesh), p);
    }
    return s.size() == 5 && s[4] == "material" ? reference(Ref::Kind::Material, primitives[p].material) : Resolved{};
}

ObjectModel::Resolved ObjectModel::resolveAnimation(std::span<const Segment> s, uint32_t animation) const {
    if (s.size() != 5 || s[2] != "extensions" || s[3] != "KHR_interactivity") {
        return {};
    }
    const std::tuple<std::string_view, Property, Type> table[] = {
        {"isPlaying", Property::IsPlaying, Type::Bool}, {"minTime", Property::MinTime, Type::Float},
        {"maxTime", Property::MaxTime, Type::Float},    {"playhead", Property::Playhead, Type::Float},
        {"virtualPlayhead", Property::VirtualPlayhead, Type::Float},
    };
    for (const auto& [name, property, type] : table) {
        if (s[4] == name) {
            return {property, type, false, animation, 0, {}, {}};
        }
    }
    return {};
}

ObjectModel::Resolved ObjectModel::resolveInteractivity(std::span<const Segment> s) const {
    if (s.size() == 2 && s[0] == "limits") {
        constexpr std::string_view names[] = {"maxActiveAnimations", "maxActiveDelays", "maxActivePropertyInterpolations",
                                              "maxActiveVariableInterpolations"};
        for (uint32_t i = 0; i < std::size(names); ++i) {
            if (s[1] == names[i]) {
                return {Property::Limit, Type::Int, false, 0, i, {}, {}};
            }
        }
        return {};
    }
    if (s.size() == 2 && (s[0] == "delays" || s[0] == "events") && s[1].parameter && s[1].parameter->type == Type::Ref) {
        return {s[0] == "delays" ? Property::Delay : Property::Event, Type::Ref, false, 0, 0, {}, *s[1].parameter};
    }
    if (s.size() >= 2 && s[0] == "activeCamera") {
        const std::tuple<std::string_view, std::string_view, uint32_t, Type> table[] = {
            {"position", "", kPosition, Type::Float3},
            {"rotation", "", kRotation, Type::Float4},
            {"perspective", "aspectRatio", kAspectRatio, Type::Float},
            {"perspective", "yfov", kYfov, Type::Float},
            {"perspective", "znear", kPerspectiveZnear, Type::Float},
            {"perspective", "zfar", kPerspectiveZfar, Type::Float},
            {"orthographic", "xmag", kXmag, Type::Float},
            {"orthographic", "ymag", kYmag, Type::Float},
            {"orthographic", "znear", kOrthoZnear, Type::Float},
            {"orthographic", "zfar", kOrthoZfar, Type::Float},
        };
        for (const auto& [first, second, value, type] : table) {
            if (s[1] == first && (second.empty() ? s.size() == 2 : s.size() == 3 && s[2] == second)) {
                return {Property::ActiveCamera, type, false, 0, value, {}, {}};
            }
        }
        return {};
    }
    if (s.size() >= 2 && s[0] == "asset") {
        if (s.size() == 2 && (s[1] == "majorVersion" || s[1] == "minorVersion")) { // glTF 2.0
            Resolved r{Property::Constant, Type::Int, false, 0, 0, {}, defaultValue(Type::Int)};
            r.constant.i = s[1] == "majorVersion" ? 2 : 0;
            return r;
        }
        if (s.size() == 4 && s[1] == "extensions" && !s[2].parameter && s[3] == "enabled") {
            const std::string name = unescaped(s[2].text);
            const std::vector<std::string>& used = m_model.extensionsUsed;
            // Task 6 changes the extension table, which still lists these three as a later phase.
            const bool own = name == "KHR_interactivity" || name == "KHR_node_selectability" || name == "KHR_node_hoverability";
            const bool supported = own || asset::extensionInfo(name).status == asset::ExtensionInfo::Status::Supported;
            if (supported && std::find(used.begin(), used.end(), name) != used.end()) {
                Resolved r{Property::Constant, Type::Bool, false, 0, 0, {}, defaultValue(Type::Bool)};
                r.constant.b = true;
                return r;
            }
        }
    }
    return {};
}

// A mutable property that animations know: s[object] names the array element `index`.
ObjectModel::Resolved ObjectModel::resolveProperty(std::span<const Segment> s, size_t object, uint32_t index) const {
    std::string text;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i == object) {
            text += "/" + std::to_string(index);
        } else if (s[i].parameter) {
            return {}; // no property has another index here
        } else {
            text += "/" + std::string(s[i].text);
        }
    }
    Resolved r;
    r.target = scene::resolvePointer(m_model, text);
    switch (r.target.kind) {
    case Kind::Unsupported:
    case Kind::NodeWeights: // float[], which graphs do not have
    case Kind::MeshWeights:
    case Kind::NodeVisible: return {}; // resolveNode
    default: break;
    }
    r.property = Property::PoseValue;
    r.type = floatType(r.target.components);
    r.writable = true;
    r.index = index;
    return r;
}

// --- access ---------------------------------------------------------------------------------------------------------

std::optional<Value> ObjectModel::get(const BoundPointer& pointer, Type expected) {
    const Resolved& r = resolve(pointer);
    if (r.property == Property::Scene && expected == Type::Int) {
        // The Object Model says ref, but the Khronos test asset pointer/CoreReadOnlyPointers_GetTests reads an int and
        // expects the index of the scene.
        Value v = defaultValue(Type::Int);
        v.i = static_cast<int32_t>(r.constant.ref.index);
        return v;
    }
    if (r.property == Property::None || r.type != expected) {
        return std::nullopt;
    }
    if (r.property == Property::Delay) {
        return m_runtime && m_runtime->isDelay(r.constant.ref) ? std::optional(r.constant) : std::nullopt;
    }
    if (r.property == Property::Event) {
        return m_runtime && m_runtime->isEvent(r.constant.ref) ? std::optional(r.constant) : std::nullopt;
    }
    const Value v = read(r);
    if (r.writable && !m_written.empty()) {
        const auto written = m_written.find(identity(r).key);
        // The pose holds infinity as 0 in these two.
        const bool zeroIsInfinite = r.property == Property::LightRange || r.property == Property::CameraZfar;
        const auto stored = [&](double x) {
            const auto f = static_cast<float>(x);
            return zeroIsInfinite && std::isinf(f) ? 0.0f : f;
        };
        const auto same = [&](double x, double y) { return stored(x) == stored(y); };
        if (written != m_written.end() &&
            std::equal(v.f.begin(), v.f.begin() + floatCount(r.type), written->second.f.begin(), same)) {
            return written->second;
        }
    }
    return v;
}

Value ObjectModel::read(const Resolved& r) {
    const auto number = [](double f) {
        Value v = defaultValue(Type::Float);
        v.f[0] = f;
        return v;
    };
    const auto boolean = [](bool b) {
        Value v = defaultValue(Type::Bool);
        v.b = b;
        return v;
    };
    const auto numbers = [&](const auto& from, size_t first = 0) {
        Value v = defaultValue(r.type);
        for (size_t c = 0; c < floatCount(r.type); ++c) {
            v.f[c] = static_cast<double>(from[first + c]);
        }
        return v;
    };
    if (r.property != Property::Constant && r.property != Property::Scene) {
        m_animations.updateStarted();
    }
    switch (r.property) {
    case Property::PoseValue: return numbers(scene::poseValues(m_pose, r.target));
    case Property::NodeMatrixTranslation: return numbers(m_pose.nodes[r.index].matrix, 12);
    case Property::NodeWeight: {
        const asset::Node& n = m_pose.nodes[r.index];
        const std::vector<float>& w = n.weights.empty() ? m_pose.meshWeights[static_cast<size_t>(n.mesh)] : n.weights;
        return number(r.sub < w.size() ? static_cast<double>(w[r.sub]) : 0.0);
    }
    case Property::NodeHoverable: return boolean(m_hoverable[r.index] != 0);
    case Property::NodeSelectable: return boolean(m_selectable[r.index] != 0);
    case Property::NodeVisible: return boolean(m_pose.visible[r.index] != 0);
    case Property::NodeMatrix: return numbers(scene::localMatrix(m_pose.nodes[r.index]).m);
    case Property::NodeGlobalMatrix: return numbers(worldMatrix(r.index).m);
    case Property::LightRange: { // 0 = infinite, as in asset::Light
        const float range = m_pose.lights[r.index].range;
        return number(range == 0.0f ? kInf : static_cast<double>(range));
    }
    case Property::CameraZfar: { // 0 = infinite, as in asset::Camera
        const float zfar = m_pose.cameras[r.index].zfar;
        return number(zfar == 0.0f ? kInf : static_cast<double>(zfar));
    }
    case Property::CameraAspectRatio: { // 0 = the viewport's, as in asset::Camera
        const float aspect = m_pose.cameras[r.index].aspectRatio;
        const bool viewport = m_camera.valid && !m_camera.orthographic;
        return number(aspect != 0.0f ? static_cast<double>(aspect) : viewport ? m_camera.aspectRatio : kNan);
    }
    case Property::ActiveCamera: {
        const ActiveCamera& c = m_camera;
        if (!c.valid) {
            return defaultValue(r.type);
        }
        const double perspective = c.orthographic ? kNan : 1.0, orthographic = c.orthographic ? 1.0 : kNan;
        switch (r.sub) {
        case kPosition: return numbers(c.position);
        case kRotation: return numbers(c.rotation);
        case kAspectRatio: return number(perspective * c.aspectRatio);
        case kYfov: return number(perspective * c.yfov);
        case kPerspectiveZnear: return number(perspective * c.znear);
        case kPerspectiveZfar: return number(perspective * c.zfar);
        case kXmag: return number(orthographic * c.xmag);
        case kYmag: return number(orthographic * c.ymag);
        case kOrthoZnear: return number(orthographic * c.znear);
        default: return number(orthographic * c.zfar);
        }
    }
    case Property::Limit: {
        const RuntimeLimits l = m_runtime ? m_runtime->limits() : RuntimeLimits{};
        const uint32_t limits[] = {l.maxAnimations, l.maxDelays, l.maxPropertyInterpolations, l.maxVariableInterpolations};
        Value v = defaultValue(Type::Int);
        v.i = static_cast<int32_t>(std::min<uint32_t>(limits[r.sub], INT32_MAX));
        return v;
    }
    case Property::IsPlaying: return boolean(m_animations.playing(r.index));
    case Property::MinTime: return number(m_animations.minTime(r.index));
    case Property::MaxTime: return number(m_animations.maxTime(r.index));
    case Property::Playhead: return number(m_animations.playhead(r.index));
    case Property::VirtualPlayhead: return number(m_animations.virtualPlayhead(r.index));
    default: return r.constant;
    }
}

bool ObjectModel::set(const BoundPointer& pointer, const Value& value) {
    const Resolved& r = resolve(pointer);
    if (r.property == Property::None || !r.writable || r.type != value.type) {
        return false;
    }
    m_animations.updateStarted(); // or it would overwrite this value later in the tick
    const auto assign = [&](auto& to, auto v) {
        const auto converted = static_cast<std::remove_reference_t<decltype(to)>>(v);
        if (to != converted) { // also true for a NaN
            to = converted;
            ++m_version;
        }
    };
    const auto number = static_cast<float>(value.f[0]);
    switch (r.property) {
    case Property::PoseValue: {
        const std::span<float> to = scene::poseValues(m_pose, r.target);
        for (size_t c = 0; c < to.size(); ++c) {
            assign(to[c], value.f[c]);
        }
        break;
    }
    case Property::NodeMatrixTranslation:
        for (size_t c = 0; c < 3; ++c) {
            assign(m_pose.nodes[r.index].matrix[12 + c], value.f[c]);
        }
        break;
    case Property::NodeWeight:
        ownWeights(r.index);
        assign(m_pose.nodes[r.index].weights[r.sub], value.f[0]);
        break;
    case Property::NodeHoverable:
    case Property::NodeSelectable: {
        const bool hover = r.property == Property::NodeHoverable;
        uint8_t& own = (hover ? m_hoverable : m_selectable)[r.index];
        if ((own != 0) != value.b) {
            own = value.b ? 1 : 0;
            m_skipped[static_cast<size_t>(hover ? HitFilter::Hover : HitFilter::Select)].valid = false;
        }
        break;
    }
    case Property::NodeVisible: assign(m_pose.visible[r.index], value.b ? 1 : 0); break;
    case Property::LightRange: assign(m_pose.lights[r.index].range, std::isinf(number) ? 0.0f : number); break;
    case Property::CameraZfar: assign(m_pose.cameras[r.index].zfar, std::isinf(number) ? 0.0f : number); break;
    case Property::CameraAspectRatio: assign(m_pose.cameras[r.index].aspectRatio, number); break;
    default: return false;
    }
    if (value.type != Type::Bool) {
        if (m_written.size() >= kMaxResolved) {
            m_written.clear(); // costs precision only
        }
        m_written.insert_or_assign(identity(r).key, value);
    }
    return true;
}

std::optional<Type> ObjectModel::writableType(const BoundPointer& pointer) {
    const Resolved& r = resolve(pointer);
    return r.property != Property::None && r.writable ? std::optional(r.type) : std::nullopt;
}

std::optional<PropertyId> ObjectModel::property(const BoundPointer& pointer) {
    const Resolved& r = resolve(pointer);
    if (r.property == Property::None || !r.writable) {
        return std::nullopt;
    }
    return identity(r);
}

PropertyId ObjectModel::identity(const Resolved& r) {
    const uint32_t kind = r.property == Property::PoseValue ? static_cast<uint32_t>(r.target.kind) : 0u;
    const uint32_t sub = r.property == Property::PoseValue ? static_cast<uint32_t>(r.target.slot) : r.sub;
    return PropertyId{{(static_cast<uint32_t>(r.property) << 8) | kind, r.index, sub},
                      r.property == Property::PoseValue && r.target.kind == Kind::NodeRotation};
}

// Gives a node its own copy of the weights it uses, so that a write does not change the other nodes with the mesh.
void ObjectModel::ownWeights(uint32_t node) {
    asset::Node& n = m_pose.nodes[node];
    if (n.mesh < 0) {
        return;
    }
    const auto mesh = static_cast<size_t>(n.mesh);
    if (n.weights.empty()) {
        n.weights = m_pose.meshWeights[mesh];
    }
    n.weights.resize(std::max<size_t>(n.weights.size(), m_morphTargets[mesh]), 0.0f);
}

bool ObjectModel::inherited(const std::vector<uint8_t>& own, uint32_t node) const {
    for (int n = static_cast<int>(node); n >= 0; n = m_model.nodes[static_cast<size_t>(n)].parent) {
        if (!own[static_cast<size_t>(n)]) {
            return false;
        }
    }
    return true;
}

std::span<const uint8_t> ObjectModel::skipped(HitFilter filter) {
    const std::vector<uint8_t>& own = filter == HitFilter::Hover ? m_hoverable : m_selectable;
    Skipped& s = m_skipped[static_cast<size_t>(filter)];
    if (s.valid) {
        return s.nodes;
    }
    s.valid = true;
    s.nodes.clear();
    if (std::find(own.begin(), own.end(), uint8_t{0}) == own.end()) {
        return s.nodes;
    }
    constexpr uint8_t kUnknown = 2;
    s.nodes.resize(own.size(), kUnknown);
    std::vector<size_t> chain;
    for (size_t node = 0; node < own.size(); ++node) {
        int n = static_cast<int>(node); // the lowest known ancestor
        for (chain.clear(); n >= 0 && s.nodes[static_cast<size_t>(n)] == kUnknown; n = m_model.nodes[static_cast<size_t>(n)].parent) {
            chain.push_back(static_cast<size_t>(n));
        }
        bool skip = n >= 0 && s.nodes[static_cast<size_t>(n)] != 0;
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
            skip = skip || !own[*it];
            s.nodes[*it] = skip ? 1 : 0;
        }
    }
    return s.nodes;
}

std::optional<uint32_t> ObjectModel::parent(uint32_t node) const {
    const int p = node < m_model.nodes.size() ? m_model.nodes[node].parent : -1;
    return p >= 0 ? std::optional(static_cast<uint32_t>(p)) : std::nullopt;
}

const std::vector<scene::Mat4>& ObjectModel::worldMatrices() {
    if (m_worldVersion != poseVersion()) {
        m_world = scene::worldMatrices(m_pose.nodes);
        m_worldVersion = poseVersion();
    }
    return m_world;
}

// One node, without the whole hierarchy; the same products as scene::worldMatrices.
scene::Mat4 ObjectModel::worldMatrix(uint32_t node) {
    if (m_worldVersion == poseVersion()) {
        return m_world[node];
    }
    std::vector<int> chain;
    for (int n = static_cast<int>(node); n >= 0; n = m_model.nodes[static_cast<size_t>(n)].parent) {
        chain.push_back(n);
    }
    m_work += chain.size() / 4;
    scene::Mat4 world;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        world = world * scene::localMatrix(m_pose.nodes[static_cast<size_t>(*it)]);
    }
    return world;
}

// --- write set ------------------------------------------------------------------------------------------------------

WriteSet writeSet(const Graph& graph, const asset::ModelData& model) {
    WriteSet w;
    w.nodes.resize(model.nodes.size());
    w.meshWeights.resize(model.meshes.size());
    w.materials.resize(model.materials.size());
    w.lights.resize(model.lights.size());
    w.cameras.resize(model.cameras.size());
    const auto weights = [&](size_t node) {
        if (model.nodes[node].mesh >= 0) {
            w.meshWeights[static_cast<size_t>(model.nodes[node].mesh)] = 1;
        }
    };
    bool animations = false;
    for (const Graph::Node& n : graph.nodes) {
        animations = animations || n.op == OpCode::AnimationStart;
        if ((n.op != OpCode::PointerSet && n.op != OpCode::PointerInterpolate) || n.index < 0) {
            continue;
        }
        const std::vector<PointerTemplate::Segment>& s = graph.pointers[static_cast<size_t>(n.index)].segments;
        const auto is = [&](size_t i, std::string_view name) { return i < s.size() && s[i].parameter < 0 && s[i].literal == name; };
        // Marks the objects that segment `i` can name.
        const auto mark = [&](size_t i, size_t count, auto&& one) {
            if (i >= s.size()) {
                return;
            }
            if (s[i].parameter >= 0) {
                for (size_t o = 0; o < count; ++o) {
                    one(o);
                }
            } else if (const std::optional<uint32_t> o = parseIndex(s[i].literal); o && *o < count) {
                one(*o);
            }
        };
        if (is(0, "nodes")) {
            if (is(2, "translation") || is(2, "rotation") || is(2, "scale")) {
                mark(1, w.nodes.size(), [&](size_t o) { w.nodes[o] = 1; });
            } else if (is(2, "weights")) {
                mark(1, w.nodes.size(), weights);
            }
            w.visibility = w.visibility || is(3, "KHR_node_visibility");
        } else if (is(0, "materials")) {
            mark(1, w.materials.size(), [&](size_t o) { w.materials[o] = 1; });
        } else if (is(0, "cameras")) {
            mark(1, w.cameras.size(), [&](size_t o) { w.cameras[o] = 1; });
        } else if (is(0, "extensions") && is(1, "KHR_lights_punctual") && is(2, "lights")) {
            mark(3, w.lights.size(), [&](size_t o) { w.lights[o] = 1; });
        }
    }
    if (!animations) {
        return w;
    }
    for (const std::vector<scene::PointerTarget>& channels : nodeTargets(model, morphTargets(model))) {
        for (const scene::PointerTarget& t : channels) {
            const auto i = static_cast<size_t>(t.index);
            if (t.kind <= Kind::NodeScale) {
                w.nodes[i] = 1;
            } else if (t.kind == Kind::NodeWeights) {
                weights(i);
            } else if (t.kind == Kind::NodeVisible) {
                w.visibility = true;
            } else if (t.kind == Kind::MeshWeights) {
                w.meshWeights[i] = 1;
            } else if (t.kind <= Kind::MaterialUvScale) {
                w.materials[i] = 1;
            } else if (t.kind <= Kind::LightSpotOuter) {
                w.lights[i] = 1;
            } else if (t.kind <= Kind::CameraZfar) {
                w.cameras[i] = 1;
            }
        }
    }
    return w;
}

} // namespace eng::interactivity
