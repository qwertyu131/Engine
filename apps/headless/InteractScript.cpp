#include "InteractScript.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <ostream>
#include <utility>

namespace eng::headless {

namespace {

using json = nlohmann::json;
using Error = std::unexpected<std::string>;

constexpr double kMaxTicks = 1'000'000.0;

struct TypeInfo {
    const char* name;
    GraphType type;
    size_t floats;
};
constexpr TypeInfo kTypes[] = {
    {"bool", GraphType::Bool, 0},         {"int", GraphType::Int, 0},           {"float", GraphType::Float, 1},
    {"float2", GraphType::Float2, 2},     {"float3", GraphType::Float3, 3},     {"float4", GraphType::Float4, 4},
    {"float2x2", GraphType::Float2x2, 4}, {"float3x3", GraphType::Float3x3, 9}, {"float4x4", GraphType::Float4x4, 16},
};

std::string dump(const json& j) {
    return j.dump(-1, ' ', false, json::error_handler_t::replace);
}

// Every key of the object is one of `keys`.
std::expected<void, std::string> onlyKeys(const json& j, const std::string& where, std::initializer_list<std::string_view> keys) {
    if (!j.is_object()) {
        return Error(where + " is not an object");
    }
    for (const auto& [key, value] : j.items()) {
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) {
            return Error(std::format("{}: unknown key '{}'", where, key));
        }
    }
    return {};
}

// A JSON number is always finite.
std::optional<std::vector<double>> numbers(const json& j, size_t count) {
    std::vector<double> out;
    for (const json& v : count == 1 && !j.is_array() ? json::array({j}) : j) {
        if (!v.is_number()) {
            return std::nullopt;
        }
        out.push_back(v.get<double>());
    }
    return out.size() == count ? std::optional(out) : std::nullopt;
}

std::expected<InteractScript::Pixel, std::string> pixel(const json& j, const std::string& where) {
    const auto v = numbers(j, 2);
    if (!j.is_array() || !v) {
        return Error(where + " must be [x, y] in pixels");
    }
    return InteractScript::Pixel{static_cast<float>((*v)[0]), static_cast<float>((*v)[1])};
}

std::expected<GraphValue, std::string> graphValue(const json& j, const std::string& where) {
    if (auto ok = onlyKeys(j, where, {"type", "value"}); !ok) {
        return Error(ok.error());
    }
    if (!j.contains("type") || !j["type"].is_string() || !j.contains("value")) {
        return Error(where + " needs a 'type' and a 'value'");
    }
    const std::string name = j["type"].get<std::string>();
    const auto* type = std::find_if(std::begin(kTypes), std::end(kTypes), [&](const TypeInfo& t) { return name == t.name; });
    if (type == std::end(kTypes)) {
        return Error(std::format("{}: unknown type '{}'", where, name));
    }
    const json& value = j["value"];
    GraphValue v;
    v.type = type->type;
    if (type->type == GraphType::Bool) {
        if (!value.is_boolean()) {
            return Error(where + ": the value is not a bool");
        }
        v.b = value.get<bool>();
    } else if (type->type == GraphType::Int) {
        const auto n = numbers(value, 1);
        if (!n || value.is_array() || !value.is_number_integer() || (*n)[0] < INT32_MIN || (*n)[0] > INT32_MAX) {
            return Error(where + ": the value is not a 32-bit integer");
        }
        v.i = static_cast<int32_t>((*n)[0]);
    } else {
        const auto n = numbers(value, type->floats);
        if (!n) {
            return Error(std::format("{}: the value is not {} number(s)", where, type->floats));
        }
        std::copy(n->begin(), n->end(), v.f.begin());
    }
    return v;
}

std::expected<InteractScript::Action, std::string> action(const json& j, const std::string& where) {
    if (auto ok = onlyKeys(j, where, {"t", "pointer", "select", "send"}); !ok) {
        return Error(ok.error());
    }
    if (j.size() != 2 || !j.contains("t")) {
        return Error(where + " needs 't' and one of 'pointer', 'select', 'send'");
    }
    InteractScript::Action a;
    if (!j["t"].is_number() || j["t"].get<double>() < 0.0) {
        return Error(where + ": 't' must be a number >= 0");
    }
    a.t = j["t"].get<double>();
    if (j.contains("send")) {
        const json& send = j["send"];
        if (auto ok = onlyKeys(send, where + ".send", {"id", "args"}); !ok) {
            return Error(ok.error());
        }
        if (!send.contains("id") || !send["id"].is_string()) {
            return Error(where + ".send needs a string 'id'");
        }
        GraphEvent e{send["id"].get<std::string>(), {}};
        if (send.contains("args")) {
            if (!send["args"].is_object()) {
                return Error(where + ".send.args is not an object");
            }
            for (const auto& [id, value] : send["args"].items()) {
                auto v = graphValue(value, std::format("{}.send.args.{}", where, id));
                if (!v) {
                    return Error(v.error());
                }
                e.args.push_back({id, *v});
            }
        }
        a.what = std::move(e);
        return a;
    }
    const bool select = j.contains("select");
    const json& at = select ? j["select"] : j["pointer"];
    if (!select && at.is_null()) {
        a.what = InteractScript::Pointer{};
        return a;
    }
    const auto p = pixel(at, where + (select ? ".select" : ".pointer"));
    if (!p) {
        return Error(p.error());
    }
    if (select) {
        a.what = InteractScript::Select{*p};
    } else {
        a.what = InteractScript::Pointer{*p};
    }
    return a;
}

std::expected<InteractScript::Expect, std::string> expectation(const json& j, const std::string& where) {
    using Expect = InteractScript::Expect;
    if (auto ok = onlyKeys(j, where, {"variable", "equals", "event", "count", "noEvent", "hovered"}); !ok) {
        return Error(ok.error());
    }
    Expect e;
    e.text = dump(j);
    const auto count = [](const json& v) { return v.is_number_integer() && v.get<double>() >= 0.0 && v.get<double>() <= UINT32_MAX; };
    if (j.size() == 2 && j.contains("variable") && j.contains("equals") && j["variable"].is_string()) {
        const json& equals = j["equals"];
        e.kind = Expect::Kind::Variable;
        e.name = j["variable"].get<std::string>();
        if (equals.is_boolean()) {
            e.boolean = true;
            e.equals = {equals.get<bool>() ? 1.0 : 0.0};
            return e;
        }
        if (const auto n = numbers(equals, equals.is_array() ? equals.size() : 1)) {
            e.equals = *n;
            return e;
        }
    } else if (j.size() == 2 && j.contains("event") && j.contains("count") && j["event"].is_string() && count(j["count"])) {
        e.kind = Expect::Kind::Event;
        e.name = j["event"].get<std::string>();
        e.count = j["count"].get<uint64_t>();
        return e;
    } else if (j.size() == 1 && j.contains("noEvent") && j["noEvent"].is_string()) {
        e.kind = Expect::Kind::Event;
        e.name = j["noEvent"].get<std::string>();
        return e;
    } else if (j.size() == 1 && j.contains("hovered") && (j["hovered"].is_null() || count(j["hovered"]))) {
        e.kind = Expect::Kind::Hovered;
        if (!j["hovered"].is_null()) {
            e.hovered = j["hovered"].get<uint32_t>();
        }
        return e;
    }
    return Error(where + " must be {variable, equals: bool | number | [number...]}, {event, count}, {noEvent} or {hovered: node | null}");
}

json toJson(const GraphValue& v) {
    switch (v.type) {
    case GraphType::Bool: return v.b;
    case GraphType::Int: return v.i;
    case GraphType::Ref: return v.ref == GraphRef{} ? json(nullptr) : json("ref");
    default: break;
    }
    const auto* type = std::find_if(std::begin(kTypes), std::end(kTypes), [&](const TypeInfo& t) { return t.type == v.type; });
    const size_t n = type == std::end(kTypes) ? 0 : type->floats;
    return n == 1 ? json(v.f[0]) : json(std::vector<double>(v.f.begin(), v.f.begin() + static_cast<std::ptrdiff_t>(n)));
}

bool equals(const GraphValue& v, const InteractScript::Expect& e) {
    if (v.type == GraphType::Bool || e.boolean) {
        return v.type == GraphType::Bool && e.boolean && e.equals[0] == (v.b ? 1.0 : 0.0);
    }
    const json j = toJson(v);
    const auto n = numbers(j, j.is_array() ? j.size() : 1); // NaN is a number here and equals nothing
    return n && *n == e.equals;
}

} // namespace

std::expected<InteractScript, std::string> parseInteractScript(std::string_view text) {
    const json j = json::parse(text, nullptr, /*allow_exceptions=*/false);
    if (j.is_discarded()) {
        return Error("the script is not valid JSON");
    }
    if (auto ok = onlyKeys(j, "the script", {"step", "duration", "variables", "actions", "expect"}); !ok) {
        return Error(ok.error());
    }
    InteractScript s;
    double duration = 0.0;
    for (const auto& [key, value] : {std::pair{"step", &s.step}, std::pair{"duration", &duration}}) {
        if (j.contains(key)) {
            if (!j[key].is_number()) {
                return Error(std::format("'{}' must be a number", key));
            }
            *value = j[key].get<double>();
        }
    }
    if (!(s.step > 0.0)) {
        return Error("'step' must be > 0");
    }
    if (!(duration >= 0.0)) {
        return Error("'duration' must be >= 0");
    }
    const double steps = std::floor(duration / s.step + 1e-9); // 0.3 / 0.1 is a little less than 3
    if (!(steps < kMaxTicks)) {
        return Error("more than 1000000 ticks ('duration' / 'step')");
    }
    s.ticks = static_cast<uint32_t>(steps) + 1;
    for (const char* key : {"variables", "actions", "expect"}) {
        if (j.contains(key) && !j[key].is_array()) {
            return Error(std::format("'{}' must be an array", key));
        }
    }
    const auto list = [&](const char* key) { return j.contains(key) ? j[key] : json::array(); };
    for (const json& v : list("variables")) {
        if (!v.is_string()) {
            return Error("'variables' must be names");
        }
        s.variables.push_back(v.get<std::string>());
    }
    size_t i = 0;
    for (const json& v : list("actions")) {
        const std::string where = std::format("actions[{}]", i++);
        auto a = action(v, where);
        if (!a) {
            return Error(a.error());
        }
        if (a->t > (s.ticks - 1) * s.step) {
            return Error(where + ": 't' is after the last tick");
        }
        s.actions.push_back(std::move(*a));
    }
    std::stable_sort(s.actions.begin(), s.actions.end(),
                     [](const InteractScript::Action& a, const InteractScript::Action& b) { return a.t < b.t; });
    i = 0;
    for (const json& v : list("expect")) {
        auto e = expectation(v, std::format("expect[{}]", i++));
        if (!e) {
            return Error(e.error());
        }
        s.expect.push_back(std::move(*e));
    }
    return s;
}

std::expected<InteractScript, std::string> loadInteractScript(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return Error("cannot read the file");
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return parseInteractScript(text);
}

Result<uint32_t> runInteractScript(Renderer& renderer, SceneHandle scene, const InteractScript& script, int gltfCamera,
                                   std::ostream& out, std::ostream& err) {
    if (auto r = renderer.startInteractivity(scene); !r) {
        return std::unexpected(r.error());
    }
    std::vector<std::string> names = script.variables;
    for (const InteractScript::Expect& e : script.expect) {
        if (e.kind == InteractScript::Expect::Kind::Variable) {
            names.push_back(e.name);
        }
    }
    for (const std::string& name : names) {
        if (!renderer.graphVariable(scene, name)) {
            return std::unexpected(eng::Error{2, std::format("the graph has no variable '{}'", name)});
        }
    }
    std::map<std::string, uint64_t> events;
    size_t next = 0;
    for (uint32_t i = 0; i < script.ticks; ++i) {
        const double t = i * script.step;
        for (; next < script.actions.size() && script.actions[next].t <= t; ++next) {
            const auto& what = script.actions[next].what;
            if (const auto* pointer = std::get_if<InteractScript::Pointer>(&what)) {
                renderer.setPointer(pointer->at ? std::optional(renderer.pixelRay((*pointer->at)[0], (*pointer->at)[1]))
                                                : std::nullopt);
            } else if (const auto* select = std::get_if<InteractScript::Select>(&what)) {
                renderer.select(renderer.pixelRay(select->at[0], select->at[1]));
            } else if (auto r = renderer.sendGraphEvent(scene, std::get<GraphEvent>(what)); !r) {
                return std::unexpected(r.error());
            }
        }
        if (auto r = renderer.tickInteractivity(t); !r) {
            return std::unexpected(r.error());
        }
        if (gltfCamera >= 0) {
            auto camera = renderer.sceneCamera(scene, static_cast<uint32_t>(gltfCamera));
            if (!camera) {
                return std::unexpected(camera.error());
            }
            renderer.setCamera(*camera);
        }
        for (const GraphLog& line : renderer.takeGraphLog(scene)) {
            out << std::format("interact: t={} log {} {}\n", t, line.severity, dump(line.text));
        }
        for (const GraphEvent& e : renderer.takeGraphEvents(scene)) {
            ++events[e.id];
            json args = json::object();
            for (const GraphEventArg& a : e.args) {
                args[a.id] = toJson(a.value);
            }
            out << std::format("interact: t={} event {} {}\n", t, dump(e.id), dump(args));
        }
    }
    for (const std::string& name : script.variables) {
        out << std::format("interact: variable {} = {}\n", dump(name), dump(toJson(*renderer.graphVariable(scene, name))));
    }
    uint32_t failed = 0;
    for (const InteractScript::Expect& e : script.expect) {
        bool ok = false;
        std::string got;
        switch (e.kind) {
        case InteractScript::Expect::Kind::Variable: {
            const GraphValue v = *renderer.graphVariable(scene, e.name);
            ok = equals(v, e);
            got = dump(toJson(v));
            break;
        }
        case InteractScript::Expect::Kind::Event:
            ok = events[e.name] == e.count;
            got = std::to_string(events[e.name]);
            break;
        case InteractScript::Expect::Kind::Hovered: {
            const auto node = renderer.hoveredNode(scene);
            ok = node == e.hovered;
            got = node ? std::to_string(*node) : "null";
            break;
        }
        }
        if (!ok) {
            ++failed;
            err << std::format("interact: expect failed: {} (got {})\n", e.text, got);
        }
    }
    return failed;
}

} // namespace eng::headless
