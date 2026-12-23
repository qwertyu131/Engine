#include "interactivity/Runtime.h"

#include "interactivity/AnimationControl.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace eng::interactivity {

namespace {

constexpr size_t kMaxLogLines = 1000;
constexpr size_t kMaxLogBytes = 4096; // of one debug/log line

bool stateful(OpCode op) {
    switch (op) {
    case OpCode::FlowFor:
    case OpCode::FlowDoN:
    case OpCode::FlowMultiGate:
    case OpCode::FlowWaitAll:
    case OpCode::FlowThrottle:
    case OpCode::FlowSetDelay:
    case OpCode::EventOnStart:
    case OpCode::EventOnTick:
    case OpCode::EventOnSelect:
    case OpCode::EventOnHoverIn:
    case OpCode::EventOnHoverOut:
    case OpCode::EventReceive: return true;
    default: return false;
    }
}

// Operations that only choose the next flow: no value differs after them, except those of math/random.
bool onlyRoutes(OpCode op) {
    return op == OpCode::FlowSequence || op == OpCode::FlowBranch || op == OpCode::FlowSwitch || op == OpCode::FlowWhile;
}

Value boolValue(bool b) {
    Value v = defaultValue(Type::Bool);
    v.b = b;
    return v;
}
Value intValue(int32_t i) {
    Value v = defaultValue(Type::Int);
    v.i = i;
    return v;
}
Value floatValue(double f) {
    Value v = defaultValue(Type::Float);
    v.f[0] = f;
    return v;
}
Value refValue(const Ref& r) {
    Value v = defaultValue(Type::Ref);
    v.ref = r;
    return v;
}

// An event or a node with many values counts more than one unit, so the caps also bound the values that are copied.
uint32_t cost(size_t values) {
    return 1 + static_cast<uint32_t>(values / 16);
}

bool validDuration(double d) {
    return std::isfinite(d) && d >= 0.0;
}

std::string text(double f) {
    return std::isnan(f) ? "nan" : std::format("{}", f); // no sign on a NaN
}

std::string text(const Value& v) {
    static constexpr const char* kinds[] = {"null",  "node", "mesh",  "primitive", "material", "camera",
                                            "scene", "skin", "light", "animation", "delay",    "event"};
    switch (v.type) {
    case Type::Bool: return v.b ? "true" : "false";
    case Type::Int: return std::to_string(v.i);
    case Type::Float: return text(v.f[0]);
    case Type::Custom: return "custom";
    case Type::Ref: {
        const std::string kind = kinds[static_cast<size_t>(v.ref.kind)];
        switch (v.ref.kind) {
        case Ref::Kind::Null: return kind;
        case Ref::Kind::Delay:
        case Ref::Kind::Event: return std::format("{} {}", kind, v.ref.serial);
        case Ref::Kind::Primitive: return std::format("{} {}/{}", kind, v.ref.index, v.ref.sub);
        default: return std::format("{} {}", kind, v.ref.index);
        }
    }
    default: break;
    }
    std::string s = "[";
    for (uint32_t c = 0; c < floatCount(v.type); ++c) {
        s += (c ? ", " : "") + text(v.f[c]);
    }
    return s + "]";
}

// The pointer of a ref literal as a template without parameters: brackets have no meaning in it.
PointerTemplate literalPointer(const std::string& pointer) {
    PointerTemplate t;
    t.text = pointer;
    for (size_t at = 0; at < pointer.size();) {
        const size_t end = std::min(pointer.find('/', at + 1), pointer.size());
        t.segments.push_back({pointer.substr(at + 1, end - at - 1), -1});
        at = end;
    }
    return t;
}

// std::push_heap order: the earliest work, then the oldest, on top.
constexpr auto later = [](const auto& a, const auto& b) {
    return a.time != b.time ? a.time > b.time : a.order > b.order;
};

} // namespace

double Runtime::Easing::operator()(double t) const {
    const auto curve = [](double a, double b, double u) {
        return ((3.0 * a - 3.0 * b + 1.0) * u + (3.0 * b - 6.0 * a)) * u * u + 3.0 * a * u;
    };
    const auto slope = [](double a, double b, double u) {
        return (3.0 * (3.0 * a - 3.0 * b + 1.0) * u + 2.0 * (3.0 * b - 6.0 * a)) * u + 3.0 * a;
    };
    // x(u) = t. x does not decrease on [0, 1] because both x coordinates are in [0, 1], so [lo, hi] always has a root;
    // Newton steps that leave it are replaced by its middle.
    double lo = 0.0, hi = 1.0, u = t;
    for (int i = 0; i < 100; ++i) {
        const double x = curve(p1[0], p2[0], u) - t;
        if (x == 0.0) {
            break;
        }
        (x < 0.0 ? lo : hi) = u;
        double next = u - x / slope(p1[0], p2[0], u);
        if (!(next > lo && next < hi)) {
            next = 0.5 * (lo + hi);
        }
        if (std::abs(next - u) < 1e-15) {
            break;
        }
        u = next;
    }
    return curve(p1[1], p2[1], u);
}

Value Runtime::Interpolation::at(double now) const {
    const double t = (now - start) / duration;
    if (duration == 0.0 || t <= 0.0) {
        return from; // the target is set when the interpolation ends
    }
    if (t >= 1.0) {
        return to;
    }
    const double q = easing(t);
    Value v = from;
    if (slerp) {
        const Value in[] = {from, to, floatValue(q)};
        evalPure(OpCode::MathQuatSlerp, in, {&v, 1});
        return v;
    }
    for (uint32_t c = 0; c < floatCount(v.type); ++c) {
        v.f[c] = (1.0 - q) * from.f[c] + q * to.f[c];
    }
    return v;
}

Runtime::Runtime(std::shared_ptr<const Graph> graph, PropertyAccess& access, const RuntimeLimits& limits, uint32_t sessionId)
    : m_graph(std::move(graph)), m_access(access), m_limits(limits), m_session(sessionId), m_rng(limits.seed),
      m_evaluator(*m_graph, *this, m_rng), m_animations(access.animations()) {
    m_access.attach(this);
    m_refPointers.reserve(m_graph->refPointers.size());
    for (const std::string& pointer : m_graph->refPointers) {
        m_refPointers.push_back(literalPointer(pointer));
        const std::optional<Value> v = m_access.get({&m_refPointers.back(), {}}, Type::Ref);
        m_refs.push_back(v && v->type == Type::Ref ? *v : defaultValue(Type::Ref));
    }
    for (const Graph::Variable& v : m_graph->variables) {
        m_variables.push_back(constant(v.initial));
    }
    m_variableInterpolations.resize(m_variables.size());
    for (const Graph::Event& e : m_graph->events) {
        std::vector<Value>& values = m_eventInitial.emplace_back();
        for (const Graph::EventValue& v : e.values) {
            values.push_back(constant(v.initial));
        }
    }
    m_receivers.resize(m_graph->events.size());
    m_slots.resize(m_graph->nodes.size());
    for (uint32_t n = 0; n < m_graph->nodes.size(); ++n) {
        const Graph::Node& node = m_graph->nodes[n];
        if (!stateful(node.op)) {
            continue;
        }
        m_slots[n] = static_cast<uint32_t>(m_states.size());
        NodeState& s = m_states.emplace_back();
        switch (node.op) {
        case OpCode::FlowFor:
        case OpCode::FlowWaitAll: s.count = node.value; break;
        case OpCode::FlowMultiGate:
            s.count = -1;
            s.used.resize(node.flowCount);
            break;
        case OpCode::EventOnStart: m_onStart.push_back(n); break;
        case OpCode::EventOnTick: m_onTick.push_back(n); break;
        case OpCode::EventReceive: m_receivers[static_cast<size_t>(node.index)].push_back(n); break;
        // An index the asset does not have is never hit; -1 is the default configuration, which never runs.
        case OpCode::EventOnSelect:
        case OpCode::EventOnHoverIn:
        case OpCode::EventOnHoverOut:
            if (node.index >= 0) {
                NodeHandlers& handlers = node.op == OpCode::EventOnSelect    ? m_onSelect
                                         : node.op == OpCode::EventOnHoverIn ? m_onHoverIn
                                                                             : m_onHoverOut;
                handlers[static_cast<uint32_t>(node.index)].push_back(n);
            }
            break;
        default: break;
        }
    }
}

Runtime::~Runtime() {
    m_access.attach(nullptr);
}

bool Runtime::isDelay(const Ref& ref) const {
    return ref.kind == Ref::Kind::Delay && ref.session == m_session && m_delays.contains({ref.index, ref.serial});
}

// --- values ---------------------------------------------------------------------------------------------------------

Value Runtime::constant(const Constant& c) const {
    return c.refPointer < 0 ? c.value : m_refs[static_cast<size_t>(c.refPointer)];
}

Value Runtime::variableNow(size_t index) const {
    const std::unique_ptr<Interpolation>& ip = m_variableInterpolations[index];
    return ip ? ip->at(m_now) : m_variables[index];
}

std::optional<BoundPointer> Runtime::bind(const PointerTemplate& pointer, uint32_t node, uint32_t first,
                                          std::vector<Value>& params) {
    params.clear();
    for (uint32_t i = 0; i < pointer.parameters.size(); ++i) {
        params.push_back(input(node, first + i));
    }
    for (const Value& v : params) {
        if (v.type == Type::Ref ? v.ref.kind == Ref::Kind::Null : v.i < 0) {
            return std::nullopt;
        }
    }
    return BoundPointer{&pointer, params};
}

Value Runtime::read(uint32_t node, uint32_t output) {
    const Graph::Node& n = m_graph->nodes[node];
    const Type type = m_graph->outputs[n.firstOutput + output].type.type;
    switch (n.op) {
    case OpCode::VariableGet: return variableNow(static_cast<size_t>(n.index));
    case OpCode::PointerGet: {
        const Type expected = m_graph->outputs[n.firstOutput].type.type;
        const std::optional<BoundPointer> p = bind(m_graph->pointers[static_cast<size_t>(n.index)], node, 0, m_getParams);
        const std::optional<Value> v = p ? m_access.get(*p, expected) : std::nullopt;
        if (output == 1) {
            return boolValue(v.has_value());
        }
        return v ? *v : defaultValue(expected);
    }
    case OpCode::FlowFor:
    case OpCode::FlowDoN:
    case OpCode::FlowMultiGate:
    case OpCode::FlowWaitAll: return intValue(state(node).count);
    case OpCode::FlowThrottle: return floatValue(state(node).a);
    case OpCode::FlowSetDelay:
    case OpCode::EventOnStart: return refValue(state(node).ref);
    case OpCode::EventOnTick:
        return output == 0 ? floatValue(state(node).a) : output == 1 ? floatValue(state(node).b) : refValue(state(node).ref);
    case OpCode::EventReceive: {
        const NodeState& s = state(node);
        if (output == 0) {
            return refValue(s.ref);
        }
        return (s.event ? s.event->values : m_eventInitial[static_cast<size_t>(n.index)])[output - 1];
    }
    case OpCode::EventOnSelect:
    case OpCode::EventOnHoverIn:
    case OpCode::EventOnHoverOut: { // the event reference is the last output
        const NodeState& s = state(node);
        if (output + 1 == n.outputCount) {
            return refValue(s.ref);
        }
        if (s.event) {
            return s.event->values[output];
        }
        return type == Type::Int ? intValue(-1) : defaultValue(type); // the controller index, null, NaN
    }
    default: return defaultValue(type); // an operation of an unknown extension
    }
}

std::optional<Value> Runtime::variable(std::string_view name) const {
    for (uint32_t i = 0; i < m_graph->variables.size(); ++i) {
        if (m_graph->variables[i].name == name) {
            return variableNow(i);
        }
    }
    return std::nullopt;
}

std::optional<Value> Runtime::variable(uint32_t index) const {
    return index < m_variables.size() ? std::optional(variableNow(index)) : std::nullopt;
}

// --- flows ----------------------------------------------------------------------------------------------------------

void Runtime::activate(uint32_t node, uint32_t flow) {
    const Graph::Flow& f = m_graph->flows[m_graph->nodes[node].firstFlow + flow];
    if (f.node != Graph::kNoNode) {
        m_stack.push_back({f.node, f.socket, 0});
    }
}

bool Runtime::spend(uint64_t units) {
    if (!m_stopped && work() >= m_limits.maxWorkPerTick) {
        stop(std::format("one tick needs more than {} activations and evaluations (r.Interactivity.MaxWorkPerTick)",
                         m_limits.maxWorkPerTick));
    }
    m_work += m_stopped ? 0 : units;
    return !m_stopped;
}

void Runtime::run() {
    bool changed = true; // the caller can have changed anything
    while (!m_stack.empty()) {
        const Frame frame = m_stack.back();
        m_stack.pop_back();
        const Graph::Node& n = m_graph->nodes[frame.node];
        const size_t scanned = n.inputCount + n.intCount + (n.op == OpCode::FlowMultiGate ? n.flowCount : 0);
        if (!spend(cost(scanned))) {
            return; // stop() emptied the stack
        }
        if (changed) {
            m_evaluator.invalidate();
        } else {
            m_evaluator.nextActivation();
        }
        changed = !onlyRoutes(n.op);
        execute(frame);
    }
}

void Runtime::execute(const Frame& frame) {
    const uint32_t node = frame.node;
    const Graph::Node& n = m_graph->nodes[node];
    switch (n.op) {
    case OpCode::FlowSequence:
        // The continuation first: it runs when the stack is back at this level, i.e. after the output flow ended.
        if (frame.next + 1 < n.flowCount) {
            m_stack.push_back({node, frame.socket, frame.next + 1});
        }
        if (frame.next < n.flowCount) {
            activate(node, frame.next);
        }
        break;
    case OpCode::FlowBranch: activate(node, input(node, 0).b ? 0 : 1); break;
    case OpCode::FlowSwitch: {
        const std::span<const int32_t> cases(m_graph->ints.data() + n.firstInt, n.intCount);
        const auto it = std::find(cases.begin(), cases.end(), input(node, 0).i);
        activate(node, it == cases.end() ? 0 : 1 + static_cast<uint32_t>(it - cases.begin()));
        break;
    }
    case OpCode::FlowWhile:
        if (input(node, 0).b) {
            m_stack.push_back(frame);
            activate(node, 0);
        } else {
            activate(node, 1);
        }
        break;
    case OpCode::FlowFor: {
        NodeState& s = state(node);
        // The body can enter this node again and leave any index, so the increment wraps.
        s.count = frame.next ? static_cast<int32_t>(static_cast<uint32_t>(s.count) + 1u) : input(node, 0).i;
        m_evaluator.invalidate(); // the end index can depend on the index
        if (s.count < input(node, 1).i) {
            m_stack.push_back({node, frame.socket, 1});
            activate(node, 0);
        } else {
            activate(node, 1);
        }
        break;
    }
    case OpCode::FlowDoN: {
        NodeState& s = state(node);
        if (frame.socket == 1) {
            s.count = 0;
        } else if (s.count < input(node, 0).i) {
            ++s.count;
            activate(node, 0);
        }
        break;
    }
    case OpCode::FlowMultiGate: multiGate(frame); break;
    case OpCode::FlowWaitAll: {
        NodeState& s = state(node);
        if (frame.socket == 0) {
            s.count = n.value;
            s.inputs = 0;
            break;
        }
        const uint64_t bit = uint64_t{1} << (frame.socket - 1);
        s.count -= (s.inputs & bit) ? 0 : 1;
        s.inputs |= bit;
        activate(node, s.count == 0 ? 1 : 0);
        break;
    }
    case OpCode::FlowThrottle: {
        NodeState& s = state(node);
        if (frame.socket == 1) {
            s.a = std::numeric_limits<double>::quiet_NaN();
            break;
        }
        const double duration = input(node, 0).f[0];
        if (!validDuration(duration)) {
            activate(node, 1);
            break;
        }
        // "Now" can go back inside a tick, from the tick's time to the due time of a delay.
        const double elapsed = std::max(m_now - s.b, 0.0);
        if (!std::isnan(s.a) && duration > elapsed) {
            s.a = duration - elapsed;
            break;
        }
        s.a = 0.0;
        s.b = m_now;
        activate(node, 0);
        break;
    }
    case OpCode::FlowSetDelay: setDelay(frame); break;
    case OpCode::FlowCancelDelay: {
        const Ref r = input(node, 0).ref;
        if (isDelay(r)) {
            m_delays.erase({r.index, r.serial});
        }
        activate(node, 0);
        break;
    }
    case OpCode::VariableSet: {
        m_in.clear();
        for (uint32_t i = 0; i < n.intCount; ++i) {
            m_in.push_back(input(node, i));
        }
        for (uint32_t i = 0; i < n.intCount; ++i) {
            const auto v = static_cast<size_t>(m_graph->ints[n.firstInt + i]);
            endInterpolation(v);
            m_variables[v] = m_in[i];
        }
        activate(node, 0);
        break;
    }
    case OpCode::VariableInterpolate: interpolateVariable(node); break;
    case OpCode::PointerSet: {
        const Value v = input(node, 0);
        const std::optional<BoundPointer> p = bind(m_graph->pointers[static_cast<size_t>(n.index)], node, 1, m_in);
        const bool written = p && m_access.set(*p, v);
        if (written && !m_propertyInterpolations.empty()) {
            if (const std::optional<PropertyId> id = m_access.property(*p)) {
                m_propertyInterpolations.erase(id->key);
            }
        }
        activate(node, written ? 0 : 1);
        break;
    }
    case OpCode::PointerInterpolate: interpolateProperty(node); break;
    case OpCode::AnimationStart:
    case OpCode::AnimationStop:
    case OpCode::AnimationStopAt: animate(node); break;
    case OpCode::EventStopPropagation: {
        const bool immediate = input(node, 0).b;
        const Ref r = input(node, 1).ref;
        if (r.kind == Ref::Kind::Event && r == m_current) {
            m_stopPropagation = true;
            m_stopImmediate = m_stopImmediate || immediate;
        }
        activate(node, 0);
        break;
    }
    case OpCode::EventSend: sendEvent(node); break;
    case OpCode::DebugLog:
        logMessage(node);
        activate(node, 0);
        break;
    default: break; // an operation of an unknown extension ends the flow; pure operations have no input flow
    }
}

void Runtime::multiGate(const Frame& frame) {
    const Graph::Node& n = m_graph->nodes[frame.node];
    NodeState& s = state(frame.node);
    if (frame.socket == 1) {
        s.count = -1;
        std::fill(s.used.begin(), s.used.end(), uint8_t{0});
        return;
    }
    auto open = static_cast<uint32_t>(std::count(s.used.begin(), s.used.end(), uint8_t{0}));
    if (open == 0) {
        if (!n.isLoop || n.flowCount == 0) {
            return;
        }
        std::fill(s.used.begin(), s.used.end(), uint8_t{0});
        open = n.flowCount;
    }
    uint32_t skip = n.isRandom ? m_rng.below(open) : 0;
    uint32_t i = 0;
    while (s.used[i] || skip > 0) {
        skip -= s.used[i] ? 0 : 1;
        ++i;
    }
    s.used[i] = 1;
    s.count = static_cast<int32_t>(i);
    activate(frame.node, i);
}

void Runtime::setDelay(const Frame& frame) {
    const uint32_t node = frame.node;
    if (frame.socket == 1) {
        state(node).ref = {};
        m_delays.erase(m_delays.lower_bound({node, 0}), m_delays.lower_bound({node + 1, 0}));
        return;
    }
    const double duration = input(node, 0).f[0];
    const double due = m_now + duration;
    if (!validDuration(duration) || !std::isfinite(due) || m_delays.size() >= m_limits.maxDelays) {
        activate(node, 1);
        return;
    }
    const uint64_t serial = ++m_serial;
    state(node).ref = {Ref::Kind::Delay, m_session, node, 0, serial};
    m_delays.insert({node, serial});
    schedule({due, serial, Due::Kind::Delay, node, serial, {}});
    activate(node, 0);
}

std::optional<Runtime::Interpolation> Runtime::interpolation(uint32_t node) {
    Interpolation ip;
    ip.to = input(node, 0);
    ip.duration = input(node, 1).f[0];
    const std::array<double, 16> p1 = input(node, 2).f, p2 = input(node, 3).f;
    const auto validPoint = [](const std::array<double, 16>& p) {
        return std::isfinite(p[0]) && std::isfinite(p[1]) && p[0] >= 0.0 && p[0] <= 1.0;
    };
    if (!validDuration(ip.duration) || !std::isfinite(m_now + ip.duration) || !validPoint(p1) || !validPoint(p2)) {
        return std::nullopt;
    }
    ip.start = m_now;
    ip.easing = {{p1[0], p1[1]}, {p2[0], p2[1]}};
    ip.node = node;
    return ip;
}

void Runtime::interpolateVariable(uint32_t node) {
    std::optional<Interpolation> ip = interpolation(node);
    if (!ip || m_activeVariableInterpolations >= m_limits.maxVariableInterpolations) {
        activate(node, 1);
        return;
    }
    const auto v = static_cast<size_t>(m_graph->nodes[node].index);
    ip->from = variableNow(v);
    ip->slerp = m_graph->nodes[node].useSlerp;
    ip->serial = ++m_serial;
    endInterpolation(v);
    schedule({ip->start + ip->duration, ip->serial, Due::Kind::Variable, static_cast<uint32_t>(v), ip->serial, {}});
    m_variableInterpolations[v] = std::make_unique<Interpolation>(*ip);
    ++m_activeVariableInterpolations;
    activate(node, 0);
}

void Runtime::endInterpolation(size_t variable) {
    if (m_variableInterpolations[variable]) {
        m_variableInterpolations[variable].reset();
        --m_activeVariableInterpolations;
    }
}

void Runtime::interpolateProperty(uint32_t node) {
    const PointerTemplate& pointer = m_graph->pointers[static_cast<size_t>(m_graph->nodes[node].index)];
    std::optional<Interpolation> ip = interpolation(node);
    const std::optional<BoundPointer> p = bind(pointer, node, 4, m_in);
    const std::optional<PropertyId> id = p ? m_access.property(*p) : std::nullopt;
    const std::optional<Value> from =
        id && ip && m_access.writableType(*p) == ip->to.type ? m_access.get(*p, ip->to.type) : std::nullopt;
    if (!from || (m_propertyInterpolations.size() >= m_limits.maxPropertyInterpolations &&
                  !m_propertyInterpolations.contains(id->key))) { // replacing one adds none
        activate(node, 1);
        return;
    }
    ip->from = *from;
    ip->slerp = id->rotation;
    ip->serial = ++m_serial;
    schedule({ip->start + ip->duration, ip->serial, Due::Kind::Property, node, ip->serial, id->key});
    m_propertyInterpolations[id->key] = {*ip, &pointer, m_in};
    // The list can name interpolations that ended or were replaced; keep it proportional to the running ones.
    if (m_newInterpolations.size() > 2 * m_propertyInterpolations.size() + 64) {
        std::sort(m_newInterpolations.begin(), m_newInterpolations.end());
        m_newInterpolations.erase(std::unique(m_newInterpolations.begin(), m_newInterpolations.end()), m_newInterpolations.end());
        std::erase_if(m_newInterpolations, [&](const PropertyKey& key) { return !m_propertyInterpolations.contains(key); });
    }
    m_newInterpolations.push_back(id->key);
    activate(node, 0);
}

void Runtime::applyInterpolation(const PropertyInterpolation& ip, double now) {
    if (now > ip.value.start) {
        m_access.set({ip.pointer, ip.params}, ip.value.at(now));
    }
}

void Runtime::animate(uint32_t node) {
    const OpCode op = m_graph->nodes[node].op;
    const Ref animation = input(node, 0).ref;
    if (!m_animations || !m_animations->isAnimation(animation)) {
        activate(node, 1);
        return;
    }
    if (op == OpCode::AnimationStop) {
        m_animations->stop(animation.index);
        activate(node, 0);
        return;
    }
    const double time = input(node, 1).f[0]; // the start time or the stop time
    const uint64_t serial = ++m_serial;
    std::optional<double> due;
    if (op == OpCode::AnimationStopAt) {
        if (std::isnan(time)) {
            activate(node, 1);
            return;
        }
        due = m_animations->stopAt(animation.index, time, node, serial);
    } else {
        const double end = input(node, 2).f[0], speed = input(node, 3).f[0];
        if (!std::isfinite(time) || std::isnan(end) || !std::isfinite(speed) || speed <= 0.0 ||
            m_animations->active() >= m_limits.maxAnimations || !m_animations->playable(animation.index)) {
            activate(node, 1);
            return;
        }
        due = m_animations->start(animation.index, time, end, speed, node, serial);
    }
    if (due && std::isfinite(*due)) { // infinite: loops until it is stopped
        schedule({*due, serial, Due::Kind::Animation, animation.index, serial, {}});
    }
    activate(node, 0);
}

void Runtime::logMessage(uint32_t node) {
    const Graph::Node& n = m_graph->nodes[node];
    // Evaluated even when the line is dropped: the random numbers must not depend on the host reading the log.
    m_in.clear();
    for (uint32_t i = 0; i < n.inputCount; ++i) {
        m_in.push_back(input(node, i));
    }
    if (++m_logged > kMaxLogLines) {
        return;
    }
    std::string s;
    if (n.index >= 0) {
        for (const Graph::MessagePart& part : m_graph->messages[static_cast<size_t>(n.index)]) {
            s += part.text;
            if (part.parameter >= 0) {
                s += text(m_in[static_cast<size_t>(part.parameter)]);
            }
            if (s.size() > kMaxLogBytes) {
                size_t end = kMaxLogBytes;
                while (end > 0 && (static_cast<uint8_t>(s[end]) & 0xC0) == 0x80) {
                    --end; // not inside a UTF-8 sequence
                }
                s.resize(end);
                s += "...";
                break;
            }
        }
    }
    message(n.value, std::move(s));
}

// --- events ---------------------------------------------------------------------------------------------------------

Ref Runtime::eventRef() {
    return {Ref::Kind::Event, m_session, 0, 0, ++m_serial};
}

void Runtime::beginEvent() {
    m_current = eventRef();
    m_stopImmediate = m_stopPropagation = false;
}

template <class Prepare>
void Runtime::deliver(const std::vector<uint32_t>& handlers, Prepare&& prepare) {
    // All handlers have the outputs of this event before the first one runs: a flow can read those of a later handler.
    for (const uint32_t node : handlers) {
        if (!spend(1)) {
            break;
        }
        NodeState& s = state(node);
        s.ref = m_current;
        prepare(s);
    }
    for (const uint32_t node : handlers) {
        if (m_stopImmediate || m_stopped) {
            break;
        }
        activate(node, 0);
        run();
    }
}

template <class Prepare>
void Runtime::dispatch(const std::vector<uint32_t>& handlers, Prepare&& prepare) {
    beginEvent();
    deliver(handlers, prepare);
    m_current = {};
}

// One event occurrence that starts at the glTF node `node` (Hover.h). The handlers of an ancestor get the outputs when the
// event reaches it.
void Runtime::bubble(const NodeHandlers& handlers, uint32_t node, std::optional<uint32_t> other, std::vector<Value> outputs) {
    if (m_stopped || handlers.empty()) {
        return;
    }
    const std::vector<uint32_t> path = eventPath(node, other, [&](uint32_t n) { return m_access.parent(n); });
    if (!spend(cost(path.size()))) {
        return;
    }
    const auto occurrence = std::make_shared<const Occurrence>(Occurrence{0, std::move(outputs)});
    beginEvent();
    for (const uint32_t n : path) {
        if (const auto it = handlers.find(n); it != handlers.end()) {
            deliver(it->second, [&](NodeState& s) { s.event = occurrence; });
        }
        if (m_stopPropagation || m_stopped) {
            break;
        }
    }
    m_current = {};
    drain();
}

void Runtime::updateHover() {
    if (!m_hoverReports && m_onHoverIn.empty() && m_onHoverOut.empty()) {
        m_hovered.reset();
        return;
    }
    const std::optional<scene::Hit> hit = m_pointer && m_hitTest ? m_hitTest(m_pointer->ray, HitFilter::Hover) : std::nullopt;
    const std::optional<uint32_t> old = m_hovered;
    const int32_t oldController = m_hoverController;
    m_hovered = hit ? std::optional(hit->node) : std::nullopt;
    m_hoverController = m_pointer ? m_pointer->controller : oldController;
    // Another controller: its target has nothing in common with the one of the old controller.
    const bool same = m_hoverController == oldController;
    if (m_hovered == old && same) {
        return;
    }
    const auto outputs = [&](uint32_t node, int32_t controller) {
        return std::vector<Value>{refValue({Ref::Kind::Node, m_session, node, 0, 0}), intValue(controller)};
    };
    const std::optional<uint32_t> now = m_hovered;
    if (old) {
        bubble(m_onHoverOut, *old, same ? now : std::nullopt, outputs(*old, oldController));
    }
    if (now) {
        bubble(m_onHoverIn, *now, same ? old : std::nullopt, outputs(*now, m_hoverController));
    }
}

void Runtime::select(const PointerRay& pointer) {
    if (!m_stopped && !m_onSelect.empty()) {
        m_selects.push_back(pointer);
    }
}

void Runtime::handleSelect(const PointerRay& pointer) {
    const std::optional<scene::Hit> hit = m_hitTest ? m_hitTest(pointer.ray, HitFilter::Select) : std::nullopt;
    if (!hit) {
        return;
    }
    const auto vector = [](const scene::Vec3& v) {
        Value value = defaultValue(Type::Float3);
        std::copy(v.begin(), v.end(), value.f.begin());
        return value;
    };
    bubble(m_onSelect, hit->node, std::nullopt,
           {refValue({Ref::Kind::Node, m_session, hit->node, 0, 0}), intValue(pointer.controller), vector(hit->point), vector(pointer.ray.origin)});
}

bool Runtime::enqueue(std::shared_ptr<const Occurrence> occurrence) {
    m_eventCost += cost(occurrence->values.size());
    if (m_eventCost > m_limits.maxEventsPerTick) {
        stop(std::format("more than {} custom events in one tick (r.Interactivity.MaxEventsPerTick)", m_limits.maxEventsPerTick));
        return false;
    }
    m_queue.push_back(std::move(occurrence));
    return true;
}

void Runtime::drain() {
    while (!m_queue.empty()) {
        const std::shared_ptr<const Occurrence> occurrence = std::move(m_queue.front());
        m_queue.pop_front();
        dispatch(m_receivers[occurrence->event], [&](NodeState& s) { s.event = occurrence; });
    }
}

void Runtime::sendEvent(uint32_t node) {
    const Graph::Node& n = m_graph->nodes[node];
    const Graph::Event& event = m_graph->events[static_cast<size_t>(n.index)];
    auto occurrence = std::make_shared<Occurrence>();
    occurrence->event = static_cast<uint32_t>(n.index);
    for (uint32_t i = 0; i < event.values.size(); ++i) {
        occurrence->values.push_back(input(node, i));
    }
    if (!enqueue(occurrence)) {
        return;
    }
    if (event.id) {
        const uint32_t c = cost(occurrence->values.size());
        if (m_sentCost + c <= m_limits.maxEventsPerTick) {
            m_sentCost += c;
            CustomEvent& out = m_sent.emplace_back(CustomEvent{*event.id, {}});
            for (size_t i = 0; i < event.values.size(); ++i) {
                out.args.push_back({event.values[i].id, occurrence->values[i]});
            }
        } else if (!m_sentFull) {
            m_sentFull = true;
            message(kLogWarning, "KHR_interactivity: events for the host are dropped, because it does not take them");
        }
    }
    activate(node, 0);
}

void Runtime::send(const CustomEvent& event) {
    if (m_stopped) {
        return;
    }
    const auto& events = m_graph->events;
    const auto it = std::find_if(events.begin(), events.end(), [&](const Graph::Event& e) { return e.id == event.id; });
    if (it == events.end()) {
        return;
    }
    auto occurrence = std::make_shared<Occurrence>();
    occurrence->event = static_cast<uint32_t>(it - events.begin());
    occurrence->values = m_eventInitial[occurrence->event];
    for (size_t i = 0; i < it->values.size(); ++i) {
        for (const EventArg& arg : event.args) {
            if (arg.id == it->values[i].id && arg.value.type == it->values[i].type.type) {
                occurrence->values[i] = arg.value;
            }
        }
    }
    m_fromHost.push_back(std::move(occurrence));
}

std::vector<CustomEvent> Runtime::takeEvents() {
    m_sentCost = 0;
    m_sentFull = false;
    return std::exchange(m_sent, {});
}

std::vector<LogLine> Runtime::takeLog() {
    if (m_logged > kMaxLogLines) {
        message(kLogWarning, std::format("{} more debug/log lines", m_logged - kMaxLogLines));
    }
    m_logged = 0;
    return std::exchange(m_log, {});
}

// --- time -----------------------------------------------------------------------------------------------------------

void Runtime::setNow(double now) {
    m_now = now;
    if (m_animations) {
        m_animations->setTime(now);
    }
}

void Runtime::schedule(const Due& due) {
    const size_t live = m_delays.size() + m_activeVariableInterpolations + m_propertyInterpolations.size() +
                        (m_animations ? m_animations->active() : 0);
    if (m_due.size() > 2 * live + 1024) {
        std::erase_if(m_due, [&](const Due& d) { return !alive(d); });
        std::make_heap(m_due.begin(), m_due.end(), later);
    }
    m_due.push_back(due);
    std::push_heap(m_due.begin(), m_due.end(), later);
}

bool Runtime::alive(const Due& due) const {
    switch (due.kind) {
    case Due::Kind::Delay: return m_delays.contains({due.index, due.serial});
    case Due::Kind::Variable:
        return m_variableInterpolations[due.index] && m_variableInterpolations[due.index]->serial == due.serial;
    case Due::Kind::Property: {
        const auto it = m_propertyInterpolations.find(due.property);
        return it != m_propertyInterpolations.end() && it->second.value.serial == due.serial;
    }
    case Due::Kind::Animation: return m_animations->serial(due.index) == due.serial;
    }
    return false;
}

void Runtime::runDue(double until) {
    while (!m_due.empty() && m_due.front().time <= until) {
        std::pop_heap(m_due.begin(), m_due.end(), later);
        const Due due = m_due.back();
        m_due.pop_back();
        if (!alive(due)) {
            continue;
        }
        setNow(due.time);
        uint32_t node = due.index;
        switch (due.kind) {
        case Due::Kind::Delay: m_delays.erase({due.index, due.serial}); break;
        case Due::Kind::Variable:
            node = m_variableInterpolations[due.index]->node;
            m_variables[due.index] = m_variableInterpolations[due.index]->to;
            endInterpolation(due.index);
            break;
        case Due::Kind::Property: {
            const auto it = m_propertyInterpolations.find(due.property);
            m_access.set({it->second.pointer, it->second.params}, it->second.value.to);
            m_propertyInterpolations.erase(it); // `node` started it
            break;
        }
        case Due::Kind::Animation: node = m_animations->finish(due.index); break;
        }
        activate(node, 2); // `done` of every operation that schedules work
        run();
        drain();
    }
    setNow(until);
}

void Runtime::tick(double seconds) {
    if (m_stopped) {
        return;
    }
    if (!std::isfinite(seconds) || (m_started && seconds < m_lastTime)) {
        if (!std::exchange(m_timeWarning, true)) {
            message(kLogWarning, "KHR_interactivity: a tick is ignored, because its time is not finite or before the last one");
        }
        return;
    }
    m_work = m_eventCost = 0;
    m_workBefore = m_evaluator.evaluations() + m_access.work();
    setNow(seconds);
    if (m_animations) {
        m_animations->update();
    }
    m_newInterpolations.clear();
    for (const auto& [key, ip] : m_propertyInterpolations) {
        applyInterpolation(ip, seconds);
    }
    const bool first = !std::exchange(m_started, true);
    if (first) {
        m_startTime = m_lastTime = seconds;
        dispatch(m_onStart, [](NodeState&) {});
        drain();
    }
    for (std::shared_ptr<const Occurrence>& occurrence : std::exchange(m_fromHost, {})) {
        if (m_stopped || !enqueue(std::move(occurrence))) {
            break;
        }
        drain();
    }
    if (!m_stopped) {
        updateHover();
    }
    for (const PointerRay& pointer : std::exchange(m_selects, {})) {
        if (m_stopped) {
            break;
        }
        handleSelect(pointer);
    }
    runDue(seconds);
    dispatch(m_onTick, [&](NodeState& s) {
        s.a = seconds - m_startTime;
        s.b = first ? std::numeric_limits<double>::quiet_NaN() : seconds - m_lastTime;
    });
    drain();
    runDue(seconds);
    // What started at the due time of a delay has already run for a part of this tick.
    if (m_animations) {
        m_animations->updateStarted();
    }
    for (const PropertyKey& key : m_newInterpolations) {
        if (const auto it = m_propertyInterpolations.find(key); it != m_propertyInterpolations.end()) {
            applyInterpolation(it->second, seconds);
        }
    }
    m_lastTime = seconds;
    m_ticked = work();
}

void Runtime::stop(std::string why) {
    message(kLogError, "KHR_interactivity: the behaviour graph is stopped: " + std::move(why));
    for (size_t v = 0; v < m_variables.size(); ++v) {
        m_variables[v] = variableNow(v);
        endInterpolation(v);
    }
    m_stopped = true;
    m_stack.clear();
    m_queue.clear();
    m_fromHost.clear();
    m_delays.clear();
    m_due.clear();
    m_propertyInterpolations.clear();
    if (m_animations) {
        m_animations->stopAll();
    }
}

void forwardPublicEvents(std::span<Runtime* const> sessions, std::span<const std::vector<CustomEvent>> sent) {
    for (size_t from = 0; from < sent.size(); ++from) {
        for (const CustomEvent& e : sent[from]) {
            for (size_t to = 0; to < sessions.size(); ++to) {
                if (to != from && !e.id.starts_with('_')) {
                    sessions[to]->send(e);
                }
            }
        }
    }
}

} // namespace eng::interactivity
