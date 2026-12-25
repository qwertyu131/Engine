#pragma once
// The glTF Asset Object Model of one session (plan F16 Task 4): the pointers of the pointer/* operations against the
// asset and a pose of its own. Mutable properties go through scene::resolvePointer and scene::poseValues, as animation
// channels do; this class adds the read-only pointers, single morph weights, the bool properties and the defaults of
// optional values.
//
// A value of a bad range (metallic 2) is stored as it is and is not an error; the renderer clamps it as it does for
// animations.
//
// The pose and the asset hold floats, graphs doubles. get() returns the double that set() got last, as long as the pose
// still holds its float; else (a value of the asset or of an animation) the float. The test asset pointer/set_and_get
// needs it: it sets 1.2 and compares the result of pointer/get with math/eq.
#include "asset/ModelData.h"
#include "interactivity/AnimationControl.h"
#include "interactivity/Hover.h"
#include "interactivity/Runtime.h"
#include "scene/Animation.h"
#include "scene/Math.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace eng::interactivity {

// What the user looks through (glTF coordinates). Not valid: all activeCamera properties are NaN.
struct ActiveCamera {
    bool valid = false;
    std::array<double, 3> position{};
    std::array<double, 4> rotation{0.0, 0.0, 0.0, 1.0};
    bool orthographic = false;
    double aspectRatio = 0.0, yfov = 0.0; // perspective
    double xmag = 0.0, ymag = 0.0;        // orthographic
    double znear = 0.0, zfar = 0.0;       // zfar: infinity for an infinite projection
};

class ObjectModel final : public PropertyAccess {
public:
    // `model` must outlive this object. A ref resolves only when it has this session id.
    ObjectModel(const asset::ModelData& model, uint32_t sessionId);
    ObjectModel(const ObjectModel&) = delete;
    ObjectModel& operator=(const ObjectModel&) = delete;

    const scene::Pose& pose() const { return m_pose; }
    uint64_t poseVersion() const { return m_version + m_animations.changes(); } // changes when a value of pose() changes

    void setActiveCamera(const ActiveCamera& camera) { m_camera = camera; }
    bool hoverable(uint32_t node) const { return inherited(m_hoverable, node); }   // own value and all ancestors'
    bool selectable(uint32_t node) const { return inherited(m_selectable, node); } // the same
    // By node: 1 when a hover or select ray passes through it, because it or an ancestor has the value false. Empty when no
    // node has.
    std::span<const uint8_t> skipped(HitFilter filter);
    const std::vector<scene::Mat4>& worldMatrices(); // of the current pose, computed on demand

    // PropertyAccess. Resolutions are cached by the address of the template and the parameters, so a template must not
    // change or be replaced by another one at its address while a runtime is attached.
    std::optional<Value> get(const BoundPointer& pointer, Type expected) override;
    bool set(const BoundPointer& pointer, const Value& value) override;
    std::optional<Type> writableType(const BoundPointer& pointer) override;
    std::optional<PropertyId> property(const BoundPointer& pointer) override;
    void attach(const RuntimeState* runtime) override;
    AnimationControl* animations() override { return &m_animations; }
    std::optional<uint32_t> parent(uint32_t node) const override;
    uint64_t work() const override { return m_work + m_animations.work(); }

private:
    enum class Property : uint8_t {
        None, // does not resolve
        Constant, // `constant`: the topology of the asset does not change
        Scene,    // `constant`, or its index as an int
        PoseValue, // `target`
        // index = node
        NodeMatrixTranslation, NodeWeight /* sub = target */, NodeHoverable, NodeSelectable, NodeVisible, NodeMatrix, NodeGlobalMatrix,
        LightRange, CameraAspectRatio, CameraZfar,
        ActiveCamera, // sub = ActiveCameraValue
        Limit,        // sub = 0 animations, 1 delays, 2 properties, 3 variables
        Delay, Event, // `constant` = the ref
        // index = animation
        IsPlaying, MinTime, MaxTime, Playhead, VirtualPlayhead,
    };
    struct Resolved {
        Property property = Property::None;
        Type type = Type::Float;
        bool writable = false;
        uint32_t index = 0, sub = 0;
        scene::PointerTarget target;
        Value constant;
        std::optional<Value>* written = nullptr; // writable: its entry of m_written
    };
    struct Segment;
    using Key = std::vector<uint64_t>; // template address, parameters
    struct KeyHash {
        size_t operator()(const Key& key) const;
    };

    const Resolved& resolve(const BoundPointer& pointer);
    Resolved resolveSegments(std::span<const Segment> path) const;
    Resolved resolveNode(std::span<const Segment> path, uint32_t node) const;
    Resolved resolveMesh(std::span<const Segment> path, uint32_t mesh) const;
    Resolved resolveAnimation(std::span<const Segment> path, uint32_t animation) const;
    Resolved resolveInteractivity(std::span<const Segment> path) const;
    Resolved resolveProperty(std::span<const Segment> path, size_t object, uint32_t index) const;
    std::optional<uint32_t> objectIndex(const Segment& segment, Ref::Kind kind, size_t count) const;
    Resolved reference(Ref::Kind kind, int index, uint32_t sub = 0) const; // None for index -1

    Value read(const Resolved& r);
    static PropertyId identity(const Resolved& r);
    void ownWeights(uint32_t node);
    bool inherited(const std::vector<uint8_t>& own, uint32_t node) const;
    scene::Mat4 worldMatrix(uint32_t node);

    const asset::ModelData& m_model;
    const uint32_t m_session;
    scene::Pose m_pose;
    std::vector<uint32_t> m_morphTargets; // per mesh
    const scene::ChannelTargets m_targets;
    AnimationControl m_animations;
    std::vector<uint8_t> m_hoverable, m_selectable; // own values per node
    struct Skipped {
        bool valid = false;
        std::vector<uint8_t> nodes;
    };
    std::array<Skipped, 2> m_skipped; // per HitFilter
    ActiveCamera m_camera;
    const RuntimeState* m_runtime = nullptr;

    std::unordered_map<Key, Resolved, KeyHash> m_resolved;
    Key m_key;
    // PropertyId::key -> the last value of set(). m_resolved points into it, so it is cleared only together with m_resolved.
    std::map<std::array<uint32_t, 3>, std::optional<Value>> m_written;
    uint64_t m_version = 0, m_work = 0;
    std::vector<scene::Mat4> m_world;
    uint64_t m_worldVersion = UINT64_MAX;
};

// What the graph can write, for the renderer's dynamic buffers (Task 6). Conservative: a template parameter covers every
// object of its kind, an animation/start node every animation. Sizes: the counts of the asset.
struct WriteSet {
    std::vector<uint8_t> nodes;       // own translation / rotation / scale
    std::vector<uint8_t> meshWeights; // meshes: the weights of one of the nodes that draw it, or its own
    std::vector<uint8_t> materials, lights, cameras;
    bool visibility = false; // KHR_node_visibility of any node
};
WriteSet writeSet(const Graph& graph, const asset::ModelData& model);

} // namespace eng::interactivity
