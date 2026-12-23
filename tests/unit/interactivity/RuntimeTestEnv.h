#pragma once
// Small behaviour graphs for the runtime tests (plan F16 Tasks 3 and 4): a builder and a player that records debug/log.
#include "InteractivityTestEnv.h"

#include "interactivity/Runtime.h"

#include <cmath>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace eng::interactivity::test {

inline Value intValue(int32_t i) {
    Value v = defaultValue(Type::Int);
    v.i = i;
    return v;
}
inline Value boolValue(bool b) {
    Value v = defaultValue(Type::Bool);
    v.b = b;
    return v;
}
inline Value floats(Type t, std::initializer_list<double> f) {
    Value v = defaultValue(t);
    std::copy(f.begin(), f.end(), v.f.begin());
    return v;
}
inline Value floatValue(double f) {
    return floats(Type::Float, {f});
}
inline Value refValue(Ref::Kind kind, uint32_t session, uint32_t index, uint32_t sub = 0) {
    Value v = defaultValue(Type::Ref);
    v.ref.kind = kind;
    v.ref.session = session;
    v.ref.index = index;
    v.ref.sub = sub;
    return v;
}

// The JSON of a graph, node by node. Flows go to later nodes, so connect() adds them after both nodes exist.
class Builder {
public:
    using json = nlohmann::json;

    // An inline value; `lit(Type::Float)` is the type default (NaN).
    static json lit(Type t, json array = nullptr) {
        json v = {{"type", static_cast<int>(t)}};
        if (!array.is_null()) {
            v["value"] = std::move(array);
        }
        return v;
    }
    static json lit(int32_t i) { return lit(Type::Int, json::array({i})); }
    static json lit(double f) { return lit(Type::Float, json::array({f})); }
    static json lit(bool b) { return lit(Type::Bool, json::array({b})); }
    static json from(size_t node, const char* socket = "value") { return {{"node", node}, {"socket", socket}}; }

    size_t node(const std::string& op, json values = json::object(), json config = json::object()) {
        const auto [it, inserted] = m_ops.emplace(op, m_ops.size());
        if (inserted) {
            m_declarations.push_back({{"op", op}});
            const bool select = op == "event/onSelect";
            if (select || op.starts_with("event/onHover")) { // the declaration of an extension's operation has its sockets
                const auto type = [](Type t) { return json{{"type", static_cast<int>(t)}}; };
                json& d = m_declarations.back();
                d["extension"] = select ? "KHR_node_selectability" : "KHR_node_hoverability";
                json& out = d["outputValueSockets"];
                out = {{select ? "selectedNode" : "hoveredNode", type(Type::Ref)},
                       {"controllerIndex", type(Type::Int)},
                       {"event", type(Type::Ref)}};
                if (select) {
                    out["selectionPoint"] = out["selectionRayOrigin"] = type(Type::Float3);
                }
            }
        }
        json n = {{"declaration", it->second}};
        if (!values.empty()) {
            n["values"] = std::move(values);
        }
        for (auto& [id, value] : config.items()) {
            n["configuration"][id]["value"] = value.is_array() ? value : json::array({value});
        }
        m_nodes.push_back(std::move(n));
        return m_nodes.size() - 1;
    }
    Builder& connect(size_t node, const std::string& out, size_t target, const std::string& in = "in") {
        m_nodes[node]["flows"][out] = {{"node", target}, {"socket", in}};
        return *this;
    }
    // debug/log of `text`, activated by `out` of `node`. Values are written as {id}.
    size_t log(size_t node, const std::string& out, const std::string& text, json values = json::object()) {
        const size_t n = this->node("debug/log", std::move(values), {{"severity", 0}, {"message", text}});
        connect(node, out, n);
        return n;
    }
    int variable(Type t, json array = nullptr, const char* name = nullptr) {
        json v = lit(t, std::move(array));
        if (name) {
            v["name"] = name;
        }
        m_variables.push_back(std::move(v));
        return static_cast<int>(m_variables.size()) - 1;
    }
    int event(const char* id = nullptr, json values = json::object()) {
        json e = json::object();
        if (id) {
            e["id"] = id;
        }
        if (!values.empty()) {
            e["values"] = std::move(values);
        }
        m_events.push_back(std::move(e));
        return static_cast<int>(m_events.size()) - 1;
    }
    size_t get(int variable) { return node("variable/get", json::object(), {{"variable", variable}}); }
    size_t set(int variable, json value) {
        return node("variable/set", {{std::to_string(variable), std::move(value)}}, {{"variables", variable}});
    }
    size_t receive(int event) { return node("event/receive", json::object(), {{"event", event}}); }
    size_t send(int event, json values = json::object()) { return node("event/send", std::move(values), {{"event", event}}); }

    json graph() const {
        json types = json::array();
        for (uint32_t i = 0; i < kTypeCount; ++i) {
            types.push_back({{"signature", typeName(static_cast<Type>(i))}});
        }
        json g = {{"types", types}, {"declarations", m_declarations}, {"nodes", m_nodes}};
        if (!m_variables.empty()) {
            g["variables"] = m_variables;
        }
        if (!m_events.empty()) {
            g["events"] = m_events;
        }
        return g;
    }
    std::shared_ptr<const Graph> build() const {
        const ParseResult r = parseGraph(graph());
        REQUIRE_MESSAGE(r.graph != nullptr, joined(r.problems));
        return r.graph;
    }

private:
    std::map<std::string, size_t> m_ops;
    json m_declarations = json::array(), m_nodes = json::array(), m_variables = json::array(), m_events = json::array();
};

// The text of a bound pointer, parameters filled in ("/nodes/3/scale").
inline std::string pointerText(const BoundPointer& p) {
    std::string s;
    for (const PointerTemplate::Segment& seg : p.pointer->segments) {
        s += "/";
        if (seg.parameter < 0) {
            s += seg.literal;
        } else {
            const Value& v = p.params[static_cast<size_t>(seg.parameter)];
            s += v.type == Type::Ref ? "<" + std::to_string(v.ref.index) + ">" : std::to_string(v.i);
        }
    }
    return s;
}

// Properties by pointer text; set() works for the ones that exist with the same type.
struct MapAccess : PropertyAccess {
    std::map<std::string, Value> values;
    std::optional<Value> get(const BoundPointer& p, Type expected) override {
        const auto it = values.find(pointerText(p));
        return it != values.end() && it->second.type == expected ? std::optional(it->second) : std::nullopt;
    }
    bool set(const BoundPointer& p, const Value& v) override {
        const auto it = values.find(pointerText(p));
        if (it == values.end() || it->second.type != v.type) {
            return false;
        }
        it->second = v;
        return true;
    }
    std::optional<Type> writableType(const BoundPointer& p) override {
        const auto it = values.find(pointerText(p));
        return it != values.end() ? std::optional(it->second.type) : std::nullopt;
    }
};

// A running graph. The log is the trace of a test.
struct Player {
    MapAccess access;
    Runtime runtime;

    explicit Player(const Builder& b, const RuntimeLimits& limits = {}) : Player(b.build(), limits) {}
    explicit Player(std::shared_ptr<const Graph> g, const RuntimeLimits& limits = {})
        : runtime(std::move(g), access, limits, 1) {}

    // Ticks at each time; returns the log texts.
    std::vector<std::string> at(std::initializer_list<double> times) {
        for (const double t : times) {
            runtime.tick(t);
        }
        return texts();
    }
    std::vector<std::string> texts() {
        std::vector<std::string> out;
        for (LogLine& l : runtime.takeLog()) {
            out.push_back(std::move(l.text));
        }
        return out;
    }
    void send(const char* id, std::vector<EventArg> args = {}) { runtime.send({id, std::move(args)}); }
};

using Trace = std::vector<std::string>;

} // namespace eng::interactivity::test
