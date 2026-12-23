#pragma once
// Execution of a behaviour graph (plan F16 Task 3): events, flows, variables, delays and interpolations.
//
// The host drives the graph with tick(); no clock and no unseeded random number is read, so the same calls give the same
// results. Order inside a tick:
//   0. playing animations and property interpolations are applied for the tick's time;
//   1. the first tick only: every event/onStart node, in JSON order;
//   2. the host events of send(), in call order; then the hover target is found again, because a node can move under a
//      pointer at rest, and onHoverOut / onHoverIn run when it changed (Hover.h); then the select() gestures;
//   3. time-driven work due at or before the tick's time, by due time, then by creation: delays, the ends of
//      interpolations and animations. While such a flow runs, "now" is its due time, so one long tick and many short ones
//      run the same delays in the same order;
//   4. every event/onTick node, in JSON order; then work that became due meanwhile (a zero delay).
// Custom events are queued: their receivers run after the handlers of the current event (1, 2, 4) or after the current
// time-driven flow (3) ended.
#include "interactivity/Evaluator.h"
#include "interactivity/Graph.h"
#include "interactivity/Hover.h"

#include <array>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace eng::interactivity {

struct EventArg {
    std::string id;
    Value value;
};
struct CustomEvent {
    std::string id;
    std::vector<EventArg> args;
};
struct LogLine {
    int32_t severity = 0; // debug/log: the node's configuration; runtime messages: kLogWarning, kLogError
    std::string text;
};
inline constexpr int32_t kLogWarning = 1;
inline constexpr int32_t kLogError = 2;

// The defaults are the cvar defaults (Cvars.h). Reaching one of the first two stops the graph for good (plan decision D9);
// reaching one of the others activates the `err` flow of the operation.
struct RuntimeLimits {
    // Flow activations + value evaluations of one tick. A node with many inputs counts one more per 16 of them.
    uint64_t maxWorkPerTick = 5'000'000;
    // Custom events of one tick, from the host and from the graph. An event with many values counts one more per 16.
    uint32_t maxEventsPerTick = 100'000;
    uint32_t maxDelays = 65536;
    uint32_t maxAnimations = 1024;
    uint32_t maxVariableInterpolations = 4096;
    uint32_t maxPropertyInterpolations = 4096;
    uint64_t seed = 1; // math/random, flow/multiGate
};

// A template and the values of its parameters, in template order. A ref parameter stays a Ref, so a ref of another
// session is seen and does not resolve; it must never be turned into a local index.
struct BoundPointer {
    const PointerTemplate* pointer = nullptr;
    std::span<const Value> params;
};

class AnimationControl;

// What the Object Model asks the runtime (`/extensions/KHR_interactivity/limits`, `delays` and `events`).
struct RuntimeState {
    virtual ~RuntimeState() = default;
    virtual const RuntimeLimits& limits() const = 0;
    virtual bool isDelay(const Ref& ref) const = 0; // scheduled
    virtual bool isEvent(const Ref& ref) const = 0; // produced by an event operation of this runtime
};

// The identity of a mutable property: two pointers to the same property have the same key.
struct PropertyId {
    std::array<uint32_t, 3> key{};
    bool rotation = false; // a quaternion that is interpolated with slerp
};

// Object Model access. nullopt / false = the pointer does not resolve, or not to a property of that type (or, for set, not
// to a mutable one).
struct PropertyAccess {
    virtual ~PropertyAccess() = default;
    virtual std::optional<Value> get(const BoundPointer& pointer, Type expected) = 0;
    virtual bool set(const BoundPointer& pointer, const Value& value) = 0;
    virtual std::optional<Type> writableType(const BoundPointer& pointer) = 0; // nullopt also for a read-only property

    // Without these four, pointer/interpolate and animation/* activate `err`.
    // nullopt: does not resolve or is read-only.
    virtual std::optional<PropertyId> property([[maybe_unused]] const BoundPointer& pointer) { return std::nullopt; }
    // Called by the constructor of the runtime with itself and by its destructor with null; one runtime at a time.
    virtual void attach([[maybe_unused]] const RuntimeState* runtime) {}
    virtual AnimationControl* animations() { return nullptr; }
    // The parent of a glTF node; without it hover and select events do not bubble.
    virtual std::optional<uint32_t> parent([[maybe_unused]] uint32_t node) const { return std::nullopt; }
    // Work done so far beyond one unit per call; counted against RuntimeLimits::maxWorkPerTick.
    virtual uint64_t work() const { return 0; }
};

class Runtime final : private ValueSource, private RuntimeState {
public:
    // `access` must outlive the runtime. `sessionId` marks the refs of this runtime.
    Runtime(std::shared_ptr<const Graph> graph, PropertyAccess& access, const RuntimeLimits& limits, uint32_t sessionId);
    ~Runtime() override;
    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;

    // `seconds` is absolute; the first call is the start time. A time before the last one, or not finite, is ignored with
    // one warning.
    void tick(double seconds);

    // Host -> graph, delivered in the next tick in call order. An unknown event id is ignored; an argument with an unknown
    // id or another type too (its socket has the initial value).
    void send(const CustomEvent& event);

    // Pointer input, handled in the next tick. The ray stays until it is changed; nullopt: the pointer left.
    void setPointer(std::optional<PointerRay> pointer) { m_pointer = pointer; }
    void select(const PointerRay& pointer); // one select gesture
    void setHitTest(HitTest test) { m_hitTest = std::move(test); } // called inside tick(); unset: nothing is ever hit
    // Finds the hovered node also for a graph without event/onHoverIn and event/onHoverOut, which costs a hit test per tick.
    void setHoverReports(bool on) { m_hoverReports = on; }
    std::optional<uint32_t> hoveredNode() const { return m_hovered; } // of the last tick

    // Graph -> host: the event/send activations with an event id since the last call. At most maxEventsPerTick are kept.
    std::vector<CustomEvent> takeEvents();
    // debug/log and runtime messages since the last call. At most 1000 debug/log lines are kept, then one line with the
    // number of the others.
    std::vector<LogLine> takeLog();

    std::optional<Value> variable(std::string_view name) const; // the first variable with this name
    std::optional<Value> variable(uint32_t index) const;

    bool stopped() const { return m_stopped; }          // a work cap was reached (D9): tick() does nothing any more
    uint64_t workOfLastTick() const { return m_ticked; } // against maxWorkPerTick
    size_t scheduledWork() const { return m_due.size(); } // entries of the time queue, cancelled ones included

private:
    using NodeHandlers = std::map<uint32_t, std::vector<uint32_t>>; // glTF node -> graph nodes
    // One activation of an event with the values of its receivers.
    struct Occurrence {
        uint32_t event = 0;
        std::vector<Value> values;
    };
    // The internal state of a stateful node; which fields are used depends on the operation.
    struct NodeState {
        int32_t count = 0; // flow/for index, flow/doN currentCount, flow/multiGate lastIndex, flow/waitAll remainingInputs
        double a = std::numeric_limits<double>::quiet_NaN(); // event/onTick timeSinceStart, flow/throttle lastRemainingTime
        double b = std::numeric_limits<double>::quiet_NaN(); // event/onTick timeSinceLastTick, flow/throttle timestamp
        Ref ref;                                             // event reference, flow/setDelay lastDelay
        uint64_t inputs = 0;                                 // flow/waitAll: activated inputs
        std::vector<uint8_t> used;                           // flow/multiGate
        // The last activation. event/receive; event/onSelect and event/onHover*: the output values before `event`.
        std::shared_ptr<const Occurrence> event;
    };
    struct Frame {
        uint32_t node = 0;
        uint32_t socket = 0; // input flow, Graph::Flow::socket
        uint32_t next = 0;   // > 0: a continuation (flow/sequence: the next output; loops: after the body)
    };
    struct Easing { // cubic Bezier (0,0) p1 p2 (1,1)
        std::array<double, 2> p1{}, p2{};
        double operator()(double t) const;
    };
    struct Interpolation {
        double start = 0.0, duration = 0.0;
        Value from, to;
        Easing easing;
        bool slerp = false;
        uint32_t node = 0;
        uint64_t serial = 0;
        Value at(double now) const;
    };
    struct PropertyInterpolation {
        Interpolation value;
        const PointerTemplate* pointer = nullptr;
        std::vector<Value> params;
    };
    using PropertyKey = std::array<uint32_t, 3>; // PropertyId::key
    struct Due {
        enum class Kind : uint8_t { Delay, Variable, Property, Animation };
        double time = 0.0;
        uint64_t order = 0; // creation number
        Kind kind = Kind::Delay;
        uint32_t index = 0; // node / variable / animation
        uint64_t serial = 0;
        PropertyKey property{};
    };

    const RuntimeLimits& limits() const override { return m_limits; }
    bool isDelay(const Ref& ref) const override;
    bool isEvent(const Ref& ref) const override { return ref.kind == Ref::Kind::Event && ref.session == m_session; }

    Value read(uint32_t node, uint32_t output) override;
    const Value& refLiteral(uint32_t index) override { return m_refs[index]; }
    Value constant(const Constant& c) const;
    Value variableNow(size_t index) const;

    NodeState& state(uint32_t node) { return m_states[m_slots[node]]; }
    const Value& input(uint32_t node, uint32_t socket) { return m_evaluator.input(node, socket); }
    // Evaluates the pointer parameters of `node`, whose first one is input `first`, into `params`; nullopt when one is
    // negative or null.
    std::optional<BoundPointer> bind(const PointerTemplate& pointer, uint32_t node, uint32_t first, std::vector<Value>& params);

    uint64_t work() const { return m_work + m_evaluator.evaluations() + m_access.work() - m_workBefore; }
    void setNow(double now);
    bool spend(uint64_t units); // false: the graph is stopped
    void activate(uint32_t node, uint32_t flow); // pushes the target of an output flow
    void run();                                  // until no activation is left
    void execute(const Frame& frame);
    void multiGate(const Frame& frame);
    void setDelay(const Frame& frame);
    // The inputs value, duration, p1 and p2 of variable/interpolate and pointer/interpolate; nullopt when invalid.
    std::optional<Interpolation> interpolation(uint32_t node);
    void interpolateVariable(uint32_t node);
    void endInterpolation(size_t variable);
    void interpolateProperty(uint32_t node);
    void applyInterpolation(const PropertyInterpolation& ip, double now);
    void animate(uint32_t node);
    void logMessage(uint32_t node);
    void sendEvent(uint32_t node);

    Ref eventRef();
    void beginEvent();
    template <class Prepare> void deliver(const std::vector<uint32_t>& handlers, Prepare&& prepare);
    template <class Prepare> void dispatch(const std::vector<uint32_t>& handlers, Prepare&& prepare);
    void bubble(const NodeHandlers& handlers, uint32_t node, std::optional<uint32_t> other, std::vector<Value> outputs);
    void updateHover();
    void handleSelect(const PointerRay& pointer);
    bool enqueue(std::shared_ptr<const Occurrence> occurrence);
    void drain();

    void schedule(const Due& due);
    bool alive(const Due& due) const;
    void runDue(double until);

    void message(int32_t severity, std::string text) { m_log.push_back({severity, std::move(text)}); }
    void stop(std::string why);

    const std::shared_ptr<const Graph> m_graph;
    PropertyAccess& m_access;
    const RuntimeLimits m_limits;
    const uint32_t m_session;
    Rng m_rng;
    Evaluator m_evaluator;

    std::vector<PointerTemplate> m_refPointers; // Graph::refPointers; `access` may keep their addresses
    std::vector<Value> m_refs;                  // the same, resolved
    std::vector<uint32_t> m_slots;
    std::vector<NodeState> m_states;
    std::vector<uint32_t> m_onStart, m_onTick;
    std::vector<std::vector<uint32_t>> m_receivers;  // per event
    NodeHandlers m_onSelect, m_onHoverIn, m_onHoverOut;
    std::vector<std::vector<Value>> m_eventInitial;  // per event
    std::vector<Value> m_variables;
    std::vector<std::unique_ptr<Interpolation>> m_variableInterpolations; // per variable
    uint32_t m_activeVariableInterpolations = 0;
    std::map<PropertyKey, PropertyInterpolation> m_propertyInterpolations;
    std::vector<PropertyKey> m_newInterpolations; // started since the interpolations were applied; can name ended ones
    AnimationControl* const m_animations;         // of m_access, can be null

    std::set<std::pair<uint32_t, uint64_t>> m_delays; // scheduled: node, serial
    std::vector<Due> m_due;                           // heap; entries of cancelled work are skipped
    uint64_t m_serial = 0;

    std::vector<Frame> m_stack;
    std::vector<Value> m_in, m_getParams;
    std::deque<std::shared_ptr<const Occurrence>> m_queue;
    std::vector<std::shared_ptr<const Occurrence>> m_fromHost;
    std::vector<CustomEvent> m_sent;
    uint64_t m_sentCost = 0;
    bool m_sentFull = false;
    std::vector<LogLine> m_log;
    uint64_t m_logged = 0; // debug/log lines since takeLog, kept or not
    Ref m_current;         // the event whose handlers run
    bool m_stopImmediate = false, m_stopPropagation = false;

    HitTest m_hitTest;
    std::optional<PointerRay> m_pointer;
    std::vector<PointerRay> m_selects;
    std::optional<uint32_t> m_hovered;
    int32_t m_hoverController = 0; // of m_hovered
    bool m_hoverReports = false;

    bool m_started = false, m_stopped = false, m_timeWarning = false;
    double m_startTime = 0.0, m_lastTime = 0.0;
    double m_now = 0.0;
    uint64_t m_work = 0, m_workBefore = 0, m_eventCost = 0, m_ticked = 0;
};

// Sends every event of sent[i] whose id does not start with '_' to all sessions but i.
void forwardPublicEvents(std::span<Runtime* const> sessions, std::span<const std::vector<CustomEvent>> sent);

} // namespace eng::interactivity
