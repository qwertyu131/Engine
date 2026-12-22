// Graph validation and compilation (plan F16 Task 1). The checks follow the normative text of KHR_interactivity
// ("JSON Syntax" and the configuration paragraphs of each operation); the informative "Validation" section adds the
// structural asserts (non-empty arrays / objects, property types).
//
// Value sockets reference lower node indices only and flows target higher ones only, so one forward pass resolves every
// socket type and no cycle search is needed. Flows are compiled in a second pass, when all targets are known.
#include "interactivity/Graph.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <iterator>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace eng::interactivity {

namespace {

using nlohmann::json;

// A JSON path as a chain of stack objects: the text is built only for a problem.
struct Path {
    const Path* parent = nullptr;
    std::string_view key;
    int64_t index = -1; // >= 0: an array element

    std::string str() const {
        std::string s = parent ? parent->str() : std::string();
        if (index >= 0) {
            return s + std::format("[{}]", index);
        }
        if (!s.empty() && !key.empty()) {
            s += '.';
        }
        return s.append(key);
    }
    Path at(std::string_view k) const { return {this, k, -1}; }
    Path at(size_t i) const { return {this, {}, static_cast<int64_t>(i)}; }
};

// "JSON index": an integral number in [0, 2147483647]; 1.0 is one, 0.5 and "0" are not.
std::optional<uint32_t> jsonIndex(const json& j) {
    if (!j.is_number()) {
        return std::nullopt;
    }
    const double d = j.get<double>();
    if (!(d >= 0.0 && d <= 2147483647.0) || std::floor(d) != d) {
        return std::nullopt;
    }
    return static_cast<uint32_t>(d);
}

// A number exactly representable as a 32-bit signed integer.
std::optional<int32_t> jsonInt32(const json& j) {
    if (!j.is_number()) {
        return std::nullopt;
    }
    const double d = j.get<double>();
    if (!(d >= -2147483648.0 && d <= 2147483647.0) || std::floor(d) != d) {
        return std::nullopt;
    }
    return static_cast<int32_t>(d);
}

const json* member(const json& object, const char* key) {
    const auto it = object.find(key);
    return it == object.end() ? nullptr : &*it;
}

// The deepest nesting of arrays and objects of a JSON text, without parsing it.
uint32_t nestingDepth(std::string_view text) {
    uint32_t depth = 0;
    uint32_t deepest = 0;
    bool inString = false;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (inString) {
            if (c == '\\') {
                ++i;
            } else if (c == '"') {
                inString = false;
            }
        } else if (c == '"') {
            inString = true;
        } else if (c == '[' || c == '{') {
            deepest = std::max(deepest, ++depth);
        } else if ((c == ']' || c == '}') && depth > 0) {
            --depth;
        }
    }
    return deepest;
}

std::string typeText(SocketType t) {
    return t.type == Type::Custom ? std::format("custom (type {})", t.custom) : std::string(typeName(t.type));
}

struct Declaration {
    const OpDef* op = nullptr; // null = unsupported: the nodes are no-ops
    std::vector<std::pair<std::string, SocketType>> inputs, outputs; // of an unsupported operation
};

// The parsed `values` entry of one input socket.
struct Source {
    std::string_view id;
    SocketType type;
    uint32_t node = Graph::kNoNode;
    uint32_t output = 0;
    Constant constant;
};

class Compiler {
public:
    Compiler(const json& graph, const Limits& limits, std::string& problem) : m_json(graph), m_limits(limits), m_problem(problem) {}

    bool run(const Path& p) {
        if (!m_json.is_object()) {
            return reject(p, "the graph is not an object");
        }
        if (const json* name = member(m_json, "name"); name && !name->is_string()) {
            return reject(p.at("name"), "is not a string");
        }
        return types(p) && variables(p) && events(p) && declarations(p) && nodes(p);
    }

    Graph graph;

private:
    bool reject(const Path& p, std::string_view why) {
        m_problem = std::format("{}: {}", p.str(), why);
        return false;
    }

    // An optional array of the graph: `out` stays null when absent.
    bool array(const Path& p, const char* key, uint32_t limit, const char* cvar, const json*& out) {
        out = member(m_json, key);
        if (!out) {
            return true;
        }
        if (!out->is_array() || out->empty()) {
            return reject(p.at(key), "is not a non-empty array");
        }
        if (out->size() > limit) {
            return reject(p.at(key), std::format("has {} elements, more than {} ({})", out->size(), cvar, limit));
        }
        return true;
    }

    // A required `type` property: an index into `types`.
    bool typeOf(const Path& p, const json& object, SocketType& out) {
        const json* t = member(object, "type");
        const std::optional<uint32_t> index = t ? jsonIndex(*t) : std::nullopt;
        if (!index || *index >= m_types.size()) {
            return reject(p.at("type"), t ? "is not an index into types" : "is missing");
        }
        out = m_types[*index];
        return true;
    }

    // The inline `value` property of an object with a type, or the type-default value without one.
    bool constantOf(const Path& p, const json& object, SocketType type, Constant& out) {
        out.value = defaultValue(type.type);
        out.refPointer = -1;
        const json* v = member(object, "value");
        if (!v) {
            return true;
        }
        const Path at = p.at("value");
        if (!v->is_array() || v->empty()) {
            return reject(at, "is not a non-empty array");
        }
        if (type.type == Type::Custom) {
            return true; // the value is defined by the extension of the custom type
        }
        const uint32_t floats = floatCount(type.type);
        const size_t expected = floats ? floats : 1;
        if (v->size() != expected) {
            return reject(at, std::format("has {} elements, {} needs {}", v->size(), typeName(type.type), expected));
        }
        const json& first = (*v)[0];
        switch (type.type) {
        case Type::Bool:
            if (!first.is_boolean()) {
                return reject(at.at(size_t{0}), "is not a boolean");
            }
            out.value.b = first.get<bool>();
            return true;
        case Type::Int: {
            const std::optional<int32_t> i = jsonInt32(first);
            if (!i) {
                return reject(at.at(size_t{0}), "is not a 32-bit signed integer");
            }
            out.value.i = *i;
            return true;
        }
        case Type::Ref:
            if (!first.is_string() || !isJsonPointer(first.get_ref<const std::string&>())) {
                return reject(at.at(size_t{0}), "is not a JSON pointer");
            }
            out.refPointer = static_cast<int32_t>(graph.refPointers.size());
            graph.refPointers.push_back(first.get<std::string>());
            return true;
        default:
            for (size_t i = 0; i < expected; ++i) {
                if (!(*v)[i].is_number()) {
                    return reject(at.at(i), "is not a number");
                }
                out.value.f[i] = (*v)[i].get<double>();
            }
            return true;
        }
    }

    bool types(const Path& p) {
        const json* a = nullptr;
        if (!array(p, "types", m_limits.maxTypes, "r.Interactivity.MaxTypes", a) || !a) {
            return m_problem.empty();
        }
        const Path at = p.at("types");
        uint32_t seen = 0;
        for (size_t i = 0; i < a->size(); ++i) {
            const json& t = (*a)[i];
            const Path here = at.at(i);
            if (!t.is_object()) {
                return reject(here, "is not an object");
            }
            const json* s = member(t, "signature");
            if (!s || !s->is_string()) {
                return reject(here.at("signature"), s ? "is not a string" : "is missing");
            }
            const std::string& name = s->get_ref<const std::string&>();
            uint32_t type = 0;
            while (type < kTypeCount && typeName(static_cast<Type>(type)) != name) {
                ++type;
            }
            if (type == kTypeCount) {
                return reject(here.at("signature"), std::format("unknown type signature '{}'", name));
            }
            const bool custom = static_cast<Type>(type) == Type::Custom;
            if (!custom && (seen & (1u << type))) {
                return reject(here.at("signature"), std::format("'{}' is defined twice", name));
            }
            seen |= 1u << type;
            m_types.push_back({static_cast<Type>(type), custom ? static_cast<int32_t>(i) : -1});
        }
        return true;
    }

    bool variables(const Path& p) {
        const json* a = nullptr;
        if (!array(p, "variables", m_limits.maxVariables, "r.Interactivity.MaxVariables", a) || !a) {
            return m_problem.empty();
        }
        const Path at = p.at("variables");
        graph.variables.resize(a->size());
        for (size_t i = 0; i < a->size(); ++i) {
            const json& v = (*a)[i];
            const Path here = at.at(i);
            Graph::Variable& out = graph.variables[i];
            if (!v.is_object()) {
                return reject(here, "is not an object");
            }
            if (!typeOf(here, v, out.type) || !constantOf(here, v, out.type, out.initial)) {
                return false;
            }
            if (const json* name = member(v, "name")) {
                if (!name->is_string()) {
                    return reject(here.at("name"), "is not a string");
                }
                out.name = name->get<std::string>();
            }
        }
        return true;
    }

    bool events(const Path& p) {
        const json* a = nullptr;
        if (!array(p, "events", m_limits.maxEvents, "r.Interactivity.MaxEvents", a) || !a) {
            return m_problem.empty();
        }
        const Path at = p.at("events");
        std::unordered_set<std::string> ids;
        graph.events.resize(a->size());
        for (size_t i = 0; i < a->size(); ++i) {
            const json& e = (*a)[i];
            const Path here = at.at(i);
            Graph::Event& out = graph.events[i];
            if (!e.is_object()) {
                return reject(here, "is not an object");
            }
            if (const json* id = member(e, "id")) {
                if (!id->is_string()) {
                    return reject(here.at("id"), "is not a string");
                }
                out.id = id->get<std::string>();
                if (!ids.insert(*out.id).second) {
                    return reject(here.at("id"), std::format("'{}' is defined twice", *out.id));
                }
            }
            if (const json* name = member(e, "name"); name && !name->is_string()) {
                return reject(here.at("name"), "is not a string");
            }
            const json* values = member(e, "values");
            if (!values) {
                continue;
            }
            const Path valuesAt = here.at("values");
            if (!values->is_object() || values->empty()) {
                return reject(valuesAt, "is not a non-empty object");
            }
            if (values->size() > m_limits.maxSocketsPerNode) {
                return rejectSockets(valuesAt, values->size());
            }
            for (const auto& [id, value] : values->items()) {
                const Path valueAt = valuesAt.at(id);
                if (id == "event") {
                    return reject(valueAt, "the id 'event' is reserved");
                }
                if (!value.is_object()) {
                    return reject(valueAt, "is not an object");
                }
                Graph::EventValue ev;
                ev.id = id;
                if (!typeOf(valueAt, value, ev.type) || !constantOf(valueAt, value, ev.type, ev.initial)) {
                    return false;
                }
                out.values.push_back(std::move(ev));
            }
        }
        return true;
    }

    bool rejectSockets(const Path& p, size_t count) {
        return reject(p, std::format("{} sockets, more than r.Interactivity.MaxSocketsPerNode ({})", count,
                                     m_limits.maxSocketsPerNode));
    }

    // inputValueSockets / outputValueSockets of a declaration.
    bool declaredSockets(const Path& p, const json& declaration, const char* key,
                         std::vector<std::pair<std::string, SocketType>>& out) {
        const json* s = member(declaration, key);
        if (!s) {
            return true;
        }
        const Path at = p.at(key);
        if (!s->is_object() || s->empty()) {
            return reject(at, "is not a non-empty object");
        }
        if (s->size() > m_limits.maxSocketsPerNode) {
            return rejectSockets(at, s->size());
        }
        for (const auto& [id, socket] : s->items()) {
            const Path here = at.at(id);
            if (!socket.is_object()) {
                return reject(here, "is not an object");
            }
            SocketType type;
            if (!typeOf(here, socket, type)) {
                return false;
            }
            out.emplace_back(id, type);
        }
        return true;
    }

    // The declared sockets are exactly the table's (ids and types; extension operations have no overloads).
    static bool sameSockets(std::span<const SocketDef> table, const std::vector<std::pair<std::string, SocketType>>& declared) {
        return table.size() == declared.size() &&
               std::all_of(declared.begin(), declared.end(), [&](const auto& d) {
                   return std::any_of(table.begin(), table.end(), [&](const SocketDef& s) {
                       return s.id == d.first && s.types == typeBit(d.second.type);
                   });
               });
    }

    bool declarations(const Path& p) {
        const json* a = nullptr;
        if (!array(p, "declarations", m_limits.maxDeclarations, "r.Interactivity.MaxDeclarations", a) || !a) {
            return m_problem.empty();
        }
        const Path at = p.at("declarations");
        // Equal declarations: same op, extension and input sockets (outputs do not count).
        using Key = std::pair<std::pair<std::string, std::optional<std::string>>,
                              std::vector<std::pair<std::string, std::pair<int, int32_t>>>>;
        std::map<Key, size_t> seen;
        for (size_t i = 0; i < a->size(); ++i) {
            const json& d = (*a)[i];
            const Path here = at.at(i);
            if (!d.is_object()) {
                return reject(here, "is not an object");
            }
            const json* op = member(d, "op");
            if (!op || !op->is_string()) {
                return reject(here.at("op"), op ? "is not a string" : "is missing");
            }
            const std::string& name = op->get_ref<const std::string&>();
            Declaration out;
            Key key{{name, std::nullopt}, {}};
            if (const json* ext = member(d, "extension")) {
                if (!ext->is_string()) {
                    return reject(here.at("extension"), "is not a string");
                }
                const std::string& extension = ext->get_ref<const std::string&>();
                if (!declaredSockets(here, d, "inputValueSockets", out.inputs) ||
                    !declaredSockets(here, d, "outputValueSockets", out.outputs)) {
                    return false;
                }
                const OpDef* def = extension.empty() ? nullptr : findOperation(name, extension);
                if (def && sameSockets(def->inputs, out.inputs) && sameSockets(def->outputs, out.outputs)) {
                    out.op = def;
                }
                key.first.second = extension;
                for (const auto& [id, type] : out.inputs) {
                    key.second.push_back({id, {static_cast<int>(type.type), type.custom}});
                }
            } else {
                out.op = findOperation(name, {});
                if (!out.op) {
                    return reject(here.at("op"), std::format("unknown operation '{}' without an extension", name));
                }
                for (const char* sockets : {"inputValueSockets", "outputValueSockets"}) {
                    if (member(d, sockets)) {
                        return reject(here.at(sockets), "is not allowed for an operation without an extension");
                    }
                }
            }
            if (const auto [it, inserted] = seen.emplace(std::move(key), i); !inserted) {
                return reject(here, std::format("is equal to declarations[{}]", it->second));
            }
            m_declarations.push_back(std::move(out));
        }
        return true;
    }

    // --- nodes ----------------------------------------------------------------------------------------------------

    // The `value` array of a configuration property, or null.
    static const json* configValue(const json* config, const char* name) {
        const json* property = config ? member(*config, name) : nullptr;
        return property ? member(*property, "value") : nullptr; // checked: an object with a non-empty array
    }
    static const json* configScalar(const json* config, const char* name) {
        const json* v = configValue(config, name);
        return v && v->size() == 1 ? &(*v)[0] : nullptr;
    }
    static std::optional<int32_t> configInt(const json* config, const char* name) {
        const json* v = configScalar(config, name);
        return v ? jsonInt32(*v) : std::nullopt;
    }
    static std::optional<bool> configBool(const json* config, const char* name) {
        const json* v = configScalar(config, name);
        return v && v->is_boolean() ? std::optional(v->get<bool>()) : std::nullopt;
    }
    static const std::string* configString(const json* config, const char* name) {
        const json* v = configScalar(config, name);
        return v && v->is_string() ? v->get_ptr<const std::string*>() : nullptr;
    }
    // A required index < count.
    std::optional<int32_t> configIndex(const json* config, const char* name, size_t count) const {
        const std::optional<int32_t> i = configInt(config, name);
        return i && *i >= 0 && static_cast<size_t>(*i) < count ? i : std::nullopt;
    }

    bool sources(const Path& p, size_t node, const json& object) {
        m_sources.clear();
        const json* values = member(object, "values");
        if (!values) {
            return true;
        }
        const Path at = p.at("values");
        if (!values->is_object() || values->empty()) {
            return reject(at, "is not a non-empty object");
        }
        for (auto it = values->begin(); it != values->end(); ++it) { // sorted by id (std::map)
            const Path here = at.at(it.key());
            const json& v = *it;
            if (!v.is_object()) {
                return reject(here, "is not an object");
            }
            Source s;
            s.id = it.key();
            const json* from = member(v, "node");
            if (!from) {
                if (!typeOf(here, v, s.type) || !constantOf(here, v, s.type, s.constant)) {
                    return false;
                }
                m_sources.push_back(std::move(s));
                continue;
            }
            if (member(v, "value")) {
                return reject(here, "has both node and value");
            }
            const std::optional<uint32_t> index = jsonIndex(*from);
            if (!index || *index >= node) {
                return reject(here.at("node"), "is not the index of an earlier node");
            }
            std::string_view socket = "value";
            if (const json* id = member(v, "socket")) {
                if (!id->is_string()) {
                    return reject(here.at("socket"), "is not a string");
                }
                socket = id->get_ref<const std::string&>();
            }
            const Graph::Node& source = graph.nodes[*index];
            uint32_t output = 0;
            while (output < source.outputCount && graph.outputs[source.firstOutput + output].id != socket) {
                ++output;
            }
            if (output == source.outputCount) {
                return reject(here, std::format("node {} has no output value socket '{}'", *index, socket));
            }
            s.type = graph.outputs[source.firstOutput + output].type;
            if (member(v, "type")) {
                SocketType declared;
                if (!typeOf(here, v, declared)) {
                    return false;
                }
                if (declared != s.type) {
                    return reject(here.at("type"), std::format("is {}, socket '{}' of node {} is {}", typeText(declared),
                                                               socket, *index, typeText(s.type)));
                }
            }
            if (source.op == OpCode::Unsupported) {
                s.constant.value = defaultValue(s.type.type); // a no-op's outputs are constant
            } else {
                s.node = *index;
                s.output = output;
            }
            m_sources.push_back(std::move(s));
        }
        return true;
    }

    // Takes the source of input socket `id` into the compiled node.
    const Source* input(const Path& p, std::string_view id) {
        const auto it = std::lower_bound(m_sources.begin(), m_sources.end(), id,
                                         [](const Source& s, std::string_view key) { return s.id < key; });
        if (it == m_sources.end() || it->id != id) {
            const Path values = p.at("values");
            reject(values.at(id), "the input value socket is missing");
            return nullptr;
        }
        if (it->node == Graph::kNoNode) {
            constantInput(it->constant, it->type);
        } else {
            graph.inputs.push_back({it->node, it->output, it->type});
        }
        return &*it;
    }

    void constantInput(const Constant& c, SocketType type) {
        graph.inputs.push_back({Graph::kNoNode, static_cast<uint32_t>(graph.constants.size()), type});
        graph.constants.push_back(c);
    }
    void intInput(int32_t i) {
        Constant c{defaultValue(Type::Int), -1};
        c.value.i = i;
        constantInput(c, {Type::Int, -1});
    }

    bool typedInput(const Path& p, std::string_view id, SocketType expected) {
        const Source* s = input(p, id);
        if (!s) {
            return false;
        }
        if (s->type != expected) {
            const Path values = p.at("values");
            return reject(values.at(id), std::format("is {}, the operation needs {}", typeText(s->type), typeText(expected)));
        }
        return true;
    }

    // The table's input sockets. `generic` is the type of the operation's overload set: given (from the configuration) or
    // found from the first generic socket; `overload` is its number.
    bool tableInputs(const Path& p, const OpDef& op, std::optional<SocketType>& generic, uint32_t& overload) {
        const bool fixed = generic.has_value();
        for (const SocketDef& s : op.inputs) {
            if (std::popcount(s.types) == 1) {
                if (!typedInput(p, s.id, {overloadType(s, 0), -1})) {
                    return false;
                }
                continue;
            }
            if (fixed) {
                if (!typedInput(p, s.id, *generic)) {
                    return false;
                }
                continue;
            }
            const Source* source = input(p, s.id);
            if (!source) {
                return false;
            }
            const Path values = p.at("values");
            const uint32_t bit = typeBit(source->type.type);
            if (!(s.types & bit)) {
                return reject(values.at(s.id), std::format("{} is not a type of this socket of {}", typeText(source->type), op.name));
            }
            const uint32_t n = static_cast<uint32_t>(std::popcount(s.types & (bit - 1)));
            if (!generic) {
                generic = source->type;
                overload = n;
            } else if (n != overload || source->type.custom != generic->custom) {
                return reject(values.at(s.id), std::format("{} does not match {} of the other sockets of {}",
                                                           typeText(source->type), typeText(*generic), op.name));
            }
        }
        return true;
    }

    bool compileNode(const Path& p, size_t index, const json& object) {
        if (!object.is_object()) {
            return reject(p, "is not an object");
        }
        const json* d = member(object, "declaration");
        const std::optional<uint32_t> declaration = d ? jsonIndex(*d) : std::nullopt;
        if (!declaration || *declaration >= m_declarations.size()) {
            return reject(p.at("declaration"), d ? "is not an index into declarations" : "is missing");
        }
        const json* config = member(object, "configuration");
        if (config) {
            const Path at = p.at("configuration");
            if (!config->is_object() || config->empty()) {
                return reject(at, "is not a non-empty object");
            }
            for (const auto& [name, property] : config->items()) {
                const json* value = property.is_object() ? member(property, "value") : nullptr;
                if (!value || !value->is_array() || value->empty()) {
                    return reject(at.at(name), "is not an object with a non-empty value array");
                }
            }
        }
        if (!sources(p, index, object)) {
            return false;
        }

        Graph::Node node;
        node.firstInput = static_cast<uint32_t>(graph.inputs.size());
        node.firstOutput = static_cast<uint32_t>(graph.outputs.size());
        const Declaration& decl = m_declarations[*declaration];
        if (!decl.op) {
            for (const auto& [id, type] : decl.inputs) {
                if (!typedInput(p, id, type)) {
                    return false;
                }
            }
            graph.inputs.resize(node.firstInput); // checked, never read
            for (const auto& [id, type] : decl.outputs) {
                graph.outputs.push_back({id, type});
            }
        } else {
            node.op = decl.op->code;
            if (!supportedNode(p, *decl.op, config, node)) {
                return false;
            }
        }
        node.inputCount = static_cast<uint32_t>(graph.inputs.size()) - node.firstInput;
        node.outputCount = static_cast<uint32_t>(graph.outputs.size()) - node.firstOutput;
        if (graph.inputs.size() > m_limits.maxSockets || graph.outputs.size() > m_limits.maxSockets) {
            return reject(p, std::format("the graph has more than {} value sockets", m_limits.maxSockets));
        }
        graph.nodes.push_back(node);
        return true;
    }

    // Sockets and configuration of a node with a known operation.
    bool supportedNode(const Path& p, const OpDef& op, const json* config, Graph::Node& node) {
        const Path configAt = p.at("configuration");
        const auto tooMany = [&](size_t sockets) { return sockets > m_limits.maxSocketsPerNode; };
        std::optional<SocketType> generic;
        uint32_t overload = 0;

        // Configurations that fix a type, before the inputs.
        const PointerTemplate* pointer = nullptr;
        switch (op.config) {
        case ConfigRule::Variable:
        case ConfigRule::VariableInterpolate: {
            const std::optional<int32_t> v = configIndex(config, "variable", graph.variables.size());
            if (!v) {
                return reject(configAt.at("variable"), "is not the index of a variable");
            }
            node.index = *v;
            generic = graph.variables[static_cast<size_t>(*v)].type;
            if (op.config == ConfigRule::Variable) {
                break;
            }
            const std::optional<bool> slerp = configBool(config, "useSlerp");
            if (!slerp) {
                return reject(configAt.at("useSlerp"), "is not a boolean");
            }
            if (*slerp && generic->type != Type::Float4) {
                return reject(configAt.at("useSlerp"), std::format("needs a float4 variable, not {}", typeText(*generic)));
            }
            if (generic->type == Type::Bool || generic->type == Type::Int || generic->type == Type::Ref) {
                return reject(configAt.at("variable"), std::format("a {} variable cannot be interpolated", typeText(*generic)));
            }
            node.useSlerp = *slerp;
            break;
        }
        case ConfigRule::Pointer: {
            const std::string* text = configString(config, "pointer");
            if (!text) {
                return reject(configAt.at("pointer"), "is not a string");
            }
            auto parsed = parsePointerTemplate(*text);
            if (!parsed) {
                return reject(configAt.at("pointer"), parsed.error());
            }
            const std::optional<int32_t> type = configIndex(config, "type", m_types.size());
            if (!type) {
                return reject(configAt.at("type"), "is not an index into types");
            }
            generic = m_types[static_cast<size_t>(*type)];
            if (op.code == OpCode::PointerInterpolate &&
                (generic->type == Type::Bool || generic->type == Type::Int || generic->type == Type::Ref)) {
                return reject(configAt.at("type"), std::format("a {} property cannot be interpolated", typeText(*generic)));
            }
            for (const PointerTemplate::Parameter& parameter : parsed->parameters) {
                if (std::any_of(op.inputs.begin(), op.inputs.end(), [&](const SocketDef& s) { return s.id == parameter.id; })) {
                    return reject(configAt.at("pointer"), std::format("the parameter id '{}' is reserved", parameter.id));
                }
            }
            if (tooMany(op.inputs.size() + parsed->parameters.size())) {
                return rejectSockets(configAt.at("pointer"), op.inputs.size() + parsed->parameters.size());
            }
            node.index = static_cast<int32_t>(graph.pointers.size());
            graph.pointers.push_back(std::move(*parsed));
            pointer = &graph.pointers.back();
            break;
        }
        case ConfigRule::Event: {
            const std::optional<int32_t> e = configIndex(config, "event", graph.events.size());
            if (!e) {
                return reject(configAt.at("event"), "is not the index of a custom event");
            }
            node.index = *e;
            break;
        }
        default: break;
        }

        if (!tableInputs(p, op, generic, overload)) {
            return false;
        }

        // Sockets and values that come from the configuration.
        switch (op.config) {
        case ConfigRule::Pointer:
            for (const PointerTemplate::Parameter& parameter : pointer->parameters) {
                if (!typedInput(p, parameter.id, {parameter.isRef ? Type::Ref : Type::Int, -1})) {
                    return false;
                }
            }
            break;
        case ConfigRule::Cases: {
            const std::vector<int32_t> cases = switchCases(config);
            // math/switch: + selection, default; flow/switch: + default.
            const size_t own = op.code == OpCode::MathSwitch ? 2 : 1;
            if (tooMany(cases.size() + own)) {
                return rejectSockets(configAt.at("cases"), cases.size() + own);
            }
            if (op.code == OpCode::MathSwitch) {
                for (const int32_t c : cases) {
                    intInput(c);
                    if (!typedInput(p, std::to_string(c), *generic)) {
                        return false;
                    }
                }
            } else {
                addInts(node, cases);
            }
            break;
        }
        case ConfigRule::AngleOrder: {
            static constexpr std::string_view kOrders[] = {"xyz", "xzy", "yxz", "yzx", "zxy", "zyx"}; // AngleOrder
            const std::string* order = configString(config, "order");
            const auto it = order ? std::find(std::begin(kOrders), std::end(kOrders), *order) : std::end(kOrders);
            intInput(it == std::end(kOrders) ? static_cast<int32_t>(AngleOrder::YXZ)
                                             : static_cast<int32_t>(it - std::begin(kOrders)));
            break;
        }
        case ConfigRule::InitialIndex: node.value = configInt(config, "initialIndex").value_or(0); break;
        case ConfigRule::MultiGate: {
            const std::optional<bool> random = configBool(config, "isRandom");
            const std::optional<bool> loop = configBool(config, "isLoop");
            if (random && loop) { // one bad property: the default for both
                node.isRandom = *random;
                node.isLoop = *loop;
            }
            break;
        }
        case ConfigRule::InputFlows: {
            const int32_t n = configInt(config, "inputFlows").value_or(0);
            node.value = n >= 0 && n <= 64 ? n : 0;
            break;
        }
        case ConfigRule::Variables: {
            const json* v = configValue(config, "variables");
            if (!v) {
                return reject(configAt.at("variables"), "is missing");
            }
            std::vector<int32_t> list;
            std::unordered_set<int32_t> seen;
            for (size_t i = 0; i < v->size(); ++i) {
                const std::optional<uint32_t> variable = jsonIndex((*v)[i]);
                if (!variable || *variable >= graph.variables.size()) {
                    const Path at = configAt.at("variables");
                    return reject(at.at(i), "is not the index of a variable");
                }
                if (seen.insert(static_cast<int32_t>(*variable)).second) {
                    list.push_back(static_cast<int32_t>(*variable));
                }
            }
            if (tooMany(list.size())) {
                return rejectSockets(configAt.at("variables"), list.size());
            }
            for (const int32_t variable : list) {
                if (!typedInput(p, std::to_string(variable), graph.variables[static_cast<size_t>(variable)].type)) {
                    return false;
                }
            }
            addInts(node, list);
            break;
        }
        case ConfigRule::Event:
            if (op.code == OpCode::EventSend) {
                for (const Graph::EventValue& v : graph.events[static_cast<size_t>(node.index)].values) {
                    if (!typedInput(p, v.id, v.type)) {
                        return false;
                    }
                }
            }
            break;
        case ConfigRule::Log: {
            const std::optional<int32_t> severity = configInt(config, "severity");
            const std::string* text = configString(config, "message");
            std::vector<Graph::MessagePart> parts;
            std::vector<std::string> parameters;
            if (severity && text && parseMessage(*text, parts, parameters)) {
                node.value = *severity;
            } else { // the default configuration: severity 0, an empty message
                parts.clear();
                parameters.clear();
            }
            if (tooMany(parameters.size())) {
                return rejectSockets(configAt.at("message"), parameters.size());
            }
            for (const std::string& id : parameters) {
                if (!input(p, id)) {
                    return false;
                }
            }
            node.index = static_cast<int32_t>(graph.messages.size());
            graph.messages.push_back(std::move(parts));
            break;
        }
        case ConfigRule::NodeIndex: {
            const int32_t n = configInt(config, "nodeIndex").value_or(-1);
            node.index = n >= 0 ? n : -1; // the runtime checks it against the asset's nodes
            break;
        }
        default: break;
        }

        for (const SocketDef& s : op.outputs) {
            const bool generics = std::popcount(s.types) > 1;
            SocketType type{overloadType(s, overload), -1};
            if (generics && (op.config == ConfigRule::Variable || op.config == ConfigRule::Pointer || generic->type == Type::Custom)) {
                type = *generic;
            }
            graph.outputs.push_back({std::string(s.id), type});
        }
        if (op.code == OpCode::EventReceive) {
            for (const Graph::EventValue& v : graph.events[static_cast<size_t>(node.index)].values) {
                graph.outputs.push_back({v.id, v.type});
            }
        }
        return true;
    }

    void addInts(Graph::Node& node, const std::vector<int32_t>& list) {
        node.firstInt = static_cast<uint32_t>(graph.ints.size());
        node.intCount = static_cast<uint32_t>(list.size());
        graph.ints.insert(graph.ints.end(), list.begin(), list.end());
    }

    // `cases` without duplicates; empty (the default configuration) when one element is not an int32.
    static std::vector<int32_t> switchCases(const json* config) {
        std::vector<int32_t> cases;
        std::unordered_set<int32_t> seen;
        if (const json* v = configValue(config, "cases")) {
            for (const json& c : *v) {
                const std::optional<int32_t> i = jsonInt32(c);
                if (!i) {
                    return {};
                }
                if (seen.insert(*i).second) {
                    cases.push_back(*i);
                }
            }
        }
        return cases;
    }

    // debug/log "Generation of the message": the state machine of the specification. False = invalid message.
    static bool parseMessage(const std::string& m, std::vector<Graph::MessagePart>& parts, std::vector<std::string>& parameters) {
        std::unordered_map<std::string, int32_t> index;
        std::string text;
        for (size_t i = 0; i < m.size(); ++i) {
            const char c = m[i];
            if (c != '{' && c != '}') {
                text.push_back(c);
                continue;
            }
            if (i + 1 < m.size() && m[i + 1] == c) { // a doubled bracket is a literal one
                text.push_back(c);
                ++i;
                continue;
            }
            const size_t end = c == '{' ? m.find_first_of("{}", i + 1) : std::string::npos;
            if (end == std::string::npos || m[end] == '{' || end == i + 1) {
                return false; // a single '}', an unclosed or an empty parameter
            }
            const auto [it, inserted] = index.emplace(m.substr(i + 1, end - i - 1), static_cast<int32_t>(parameters.size()));
            if (inserted) {
                parameters.push_back(it->first);
            }
            parts.push_back({std::move(text), it->second});
            text.clear();
            i = end;
        }
        if (!text.empty()) {
            parts.push_back({std::move(text), -1});
        }
        return true;
    }

    // Index of an input flow socket of a node, or nothing (the flow is then not connected).
    std::optional<uint32_t> flowSocket(const Graph::Node& node, const std::string& id) const {
        if (node.op == OpCode::Unsupported) {
            return std::nullopt;
        }
        const OpDef& op = operation(node.op);
        for (size_t i = 0; i < op.flowsIn.size(); ++i) {
            if (op.flowsIn[i] == id) {
                return static_cast<uint32_t>(i);
            }
        }
        if (node.op == OpCode::FlowWaitAll) {
            for (int32_t i = 0; i < node.value; ++i) {
                if (std::to_string(i) == id) {
                    return static_cast<uint32_t>(i) + 1;
                }
            }
        }
        return std::nullopt;
    }

    bool compileFlows(const Path& p, size_t index, const json& object) {
        Graph::Node& node = graph.nodes[index];
        const Path at = p.at("flows");
        const json* flows = member(object, "flows");
        if (flows) {
            if (!flows->is_object() || flows->empty()) {
                return reject(at, "is not a non-empty object");
            }
            if (flows->size() > m_limits.maxSocketsPerNode) {
                return rejectSockets(at, flows->size());
            }
            for (const auto& [id, f] : flows->items()) {
                const Path here = at.at(id);
                if (!f.is_object()) {
                    return reject(here, "is not an object");
                }
                const json* target = member(f, "node");
                const std::optional<uint32_t> t = target ? jsonIndex(*target) : std::nullopt;
                if (!t || *t <= index || *t >= graph.nodes.size()) {
                    return reject(here.at("node"), target ? "is not the index of a later node" : "is missing");
                }
                if (const json* socket = member(f, "socket"); socket && !socket->is_string()) {
                    return reject(here.at("socket"), "is not a string");
                }
            }
        }
        node.firstFlow = static_cast<uint32_t>(graph.flows.size());
        if (node.op == OpCode::Unsupported) {
            return true;
        }
        const OpDef& op = operation(node.op);
        std::vector<std::string> ids(op.flowsOut.begin(), op.flowsOut.end());
        if (op.config == ConfigRule::Sequence || op.config == ConfigRule::MultiGate) {
            if (flows) {
                for (auto it = flows->begin(); it != flows->end(); ++it) {
                    ids.push_back(it.key());
                }
            }
            std::sort(ids.begin(), ids.end(), utf16Less);
        } else if (node.op == OpCode::FlowSwitch) {
            for (uint32_t i = 0; i < node.intCount; ++i) {
                ids.push_back(std::to_string(graph.ints[node.firstInt + i]));
            }
        }
        for (std::string& id : ids) {
            Graph::Flow out;
            if (const auto it = flows ? flows->find(id) : m_json.end(); flows && it != flows->end()) {
                const uint32_t target = *jsonIndex((*it)["node"]);
                const json* socket = member(*it, "socket");
                if (const auto s = flowSocket(graph.nodes[target], socket ? socket->get<std::string>() : "in")) {
                    out.node = target;
                    out.socket = *s;
                }
            }
            out.id = std::move(id);
            graph.flows.push_back(std::move(out));
        }
        node.flowCount = static_cast<uint32_t>(ids.size());
        if (graph.flows.size() > m_limits.maxSockets) {
            return reject(p, std::format("the graph has more than {} output flow sockets", m_limits.maxSockets));
        }
        return true;
    }

    bool nodes(const Path& p) {
        const json* a = nullptr;
        if (!array(p, "nodes", m_limits.maxNodes, "r.Interactivity.MaxNodes", a) || !a) {
            return m_problem.empty();
        }
        const Path at = p.at("nodes");
        graph.nodes.reserve(a->size());
        for (size_t i = 0; i < a->size(); ++i) {
            if (!compileNode(at.at(i), i, (*a)[i])) {
                return false;
            }
        }
        for (size_t i = 0; i < a->size(); ++i) {
            if (!compileFlows(at.at(i), i, (*a)[i])) {
                return false;
            }
        }
        return true;
    }

    const json& m_json;
    const Limits& m_limits;
    std::string& m_problem; // the first problem
    std::vector<SocketType> m_types;
    std::vector<Declaration> m_declarations;
    std::vector<Source> m_sources; // of the node being compiled, sorted by id
};

} // namespace

bool utf16Less(std::string_view a, std::string_view b) {
    // The first differing byte decides like the code points do. UTF-16 differs from that order in one case: a code point
    // above U+FFFF (lead byte >= 0xF0) starts with a surrogate (0xD800..0xDBFF), which is less than U+E000..U+FFFF (lead
    // bytes 0xEE, 0xEF).
    const auto [x, y] = std::mismatch(a.begin(), a.end(), b.begin(), b.end());
    if (x == a.end() || y == b.end()) {
        return x == a.end() && y != b.end();
    }
    const auto ca = static_cast<unsigned char>(*x);
    const auto cb = static_cast<unsigned char>(*y);
    if (ca >= 0xEE && cb >= 0xEE && (ca >= 0xF0) != (cb >= 0xF0)) {
        return ca >= 0xF0;
    }
    return ca < cb;
}

ParseResult parseInteractivity(std::string_view text, const Limits& limits) {
    ParseResult result;
    const auto reject = [&](std::string why) {
        result.problems.push_back(std::move(why));
        return result;
    };
    if (const uint32_t depth = nestingDepth(text); depth > kMaxJsonDepth) {
        return reject(std::format("KHR_interactivity: nested {} levels deep, at most {} are read", depth, kMaxJsonDepth));
    }
    const json doc = json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (doc.is_discarded() || !doc.is_object()) {
        return reject("KHR_interactivity: is not a JSON object");
    }
    const json* graphs = member(doc, "graphs");
    if (!graphs || !graphs->is_array() || graphs->empty()) {
        return reject(std::string("graphs: ") + (graphs ? "is not a non-empty array" : "is missing"));
    }
    size_t index = 0;
    if (const json* g = member(doc, "graph")) {
        const std::optional<uint32_t> i = jsonIndex(*g);
        if (!i || *i >= graphs->size()) {
            return reject("graph: is not an index into graphs");
        }
        index = *i;
    }
    const Path root{nullptr, "graphs", -1};
    std::string problem;
    Compiler compiler((*graphs)[index], limits, problem);
    if (!compiler.run(root.at(index))) {
        return reject(std::move(problem));
    }
    result.graph = std::make_shared<const Graph>(std::move(compiler.graph));
    return result;
}

} // namespace eng::interactivity
