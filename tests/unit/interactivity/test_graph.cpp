// Graph validation and compilation (plan F16 Task 1): Khronos valid graphs, the compiled form, configuration rules that
// readers get wrong, limits and hostile input (Review Focus 2, the static part).
#include "InteractivityTestEnv.h"

#include "asset/GltfLoader.h"
#include "core/CVar.h"
#include "interactivity/Cvars.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace eng::interactivity;
using namespace eng::interactivity::test;
using nlohmann::json;

namespace {

// Every type signature in enum order: type index = Type.
json allTypes() {
    json t = json::array();
    for (uint32_t i = 0; i < kTypeCount; ++i) {
        t.push_back({{"signature", typeName(static_cast<Type>(i))}});
    }
    return t;
}
int typeIndex(Type t) {
    return static_cast<int>(t);
}

struct NodeSpec {
    const char* op;
    json body = json::object(); // values / flows / configuration
    const char* extension = nullptr;
};

// {"types": all, "declarations": one per distinct op, "nodes": ...}.
json makeGraph(const std::vector<NodeSpec>& nodes, json extra = json::object()) {
    json g = {{"types", allTypes()}, {"declarations", json::array()}, {"nodes", json::array()}};
    g.update(extra);
    std::vector<std::string> ops;
    for (const NodeSpec& n : nodes) {
        size_t d = 0;
        while (d < ops.size() && ops[d] != n.op) {
            ++d;
        }
        if (d == ops.size()) {
            ops.emplace_back(n.op);
            json decl = {{"op", n.op}};
            if (n.extension) {
                decl["extension"] = n.extension;
            }
            g["declarations"].push_back(decl);
        }
        json node = n.body;
        node["declaration"] = d;
        g["nodes"].push_back(node);
    }
    return g;
}

json inlineValue(Type t, json array) {
    return {{"type", typeIndex(t)}, {"value", std::move(array)}};
}
json config(const char* name, json array) {
    return {{name, {{"value", std::move(array)}}}};
}

std::shared_ptr<const Graph> accept(const json& g, const Limits& limits = {}) {
    const ParseResult r = parseGraph(g, limits);
    REQUIRE_MESSAGE(r.graph != nullptr, joined(r.problems));
    CHECK_MESSAGE(r.problems.empty(), joined(r.problems));
    return r.graph;
}

// The KHR_interactivity text of a .glb without loading its images: the JSON chunk is the first one.
std::string glbInteractivity(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    uint32_t header[5] = {}; // magic, version, length, JSON chunk length, chunk type
    f.read(reinterpret_cast<char*>(header), sizeof header);
    std::string text(header[3], ' ');
    f.read(text.data(), static_cast<std::streamsize>(text.size()));
    REQUIRE_MESSAGE(f.good(), "cannot read " << p.generic_string());
    return json::parse(text).at("extensions").at("KHR_interactivity").dump();
}

// The problem of a rejected graph.
std::string rejected(const json& g, const Limits& limits = {}) {
    const ParseResult r = parseGraph(g, limits);
    CHECK(r.graph == nullptr);
    REQUIRE(r.problems.size() == 1);
    return r.problems[0];
}

std::vector<std::string> flowIds(const Graph& g, size_t node) {
    std::vector<std::string> ids;
    for (uint32_t i = 0; i < g.nodes[node].flowCount; ++i) {
        ids.push_back(g.flows[g.nodes[node].firstFlow + i].id);
    }
    return ids;
}

} // namespace

TEST_SUITE("interactivity.graph") {

TEST_CASE("graph.valid: every Khronos test graph and showcase model parses with 0 problems") {
    const std::filesystem::path root = assets();
    const std::filesystem::path tests = root / "Tests" / "Interactivity";
    std::vector<std::filesystem::path> files;
    for (const auto& [index, count] : {std::pair{"test-index.json", 42}, std::pair{"mathtests-index.json", 116}}) {
        const json entries = readJson(tests / index);
        CAPTURE(index);
        CHECK(entries.size() == static_cast<size_t>(count));
        for (const json& e : entries) {
            files.push_back(tests / u8path(e.at("name").get<std::string>()) / "glTF-Binary" /
                            u8path(e.at("variants").at("glTF-Binary").get<std::string>()));
        }
    }
    // In neither index: 2 user interaction and 2 inter-glb files.
    size_t unlisted = 0;
    for (const char* dir : {"UserInteractions", "InterGlb"}) {
        for (const auto& f : std::filesystem::recursive_directory_iterator(tests / dir)) {
            if (f.path().extension() == ".glb") {
                files.push_back(f.path());
                ++unlisted;
            }
        }
    }
    CHECK(unlisted == 4);
    for (const char* model : {"ABeautifulGameInteractivity", "ActiveCamera", "Events", "Flocking", "MagicBall", "PerformanceTest"}) {
        size_t found = 0;
        for (const auto& f : std::filesystem::directory_iterator(root / "Models" / model / "glTF-Binary")) {
            if (f.path().extension() == ".glb") {
                files.push_back(f.path());
                ++found;
            }
        }
        CAPTURE(model);
        CHECK(found == 1);
    }
    CHECK(files.size() == 168);
    for (const std::filesystem::path& file : files) {
        CAPTURE(file.generic_string());
        const ParseResult r = parseInteractivity(glbInteractivity(file), Limits{});
        CHECK_MESSAGE(r.graph != nullptr, joined(r.problems));
        CHECK_MESSAGE(r.problems.empty(), joined(r.problems));
        if (r.graph) {
            CHECK_FALSE(r.graph->nodes.empty());
        }
    }
    // The loader keeps the same text (one file: decoding every showcase texture is not this test's subject).
    const std::filesystem::path one = tests / "math" / "abs" / "glTF-Binary" / "abs.glb";
    const eng::Result<eng::asset::ModelData> model = eng::asset::loadGltf(one, {}, nullptr);
    REQUIRE_MESSAGE(model.has_value(), (model ? std::string() : model.error().message));
    CHECK(model->interactivityJson == glbInteractivity(one));
}

TEST_CASE("graph.compiled: links, constants, resolved types and flows") {
    const auto g = accept(makeGraph({
        {"event/onStart", {{"flows", {{"out", {{"node", 3}}}}}}},
        {"math/combine3", {{"values", {{"a", inlineValue(Type::Float, {1.5})},
                                       {"b", {{"type", typeIndex(Type::Float)}}},
                                       {"c", inlineValue(Type::Float, {2})}}}}},
        {"math/transform", {{"values", {{"a", {{"node", 1.0}}}, // an integral number is an index
                                        {"b", inlineValue(Type::Float3x3, {1, 0, 0, 0, 1, 0, 0, 0, 1})}}}}},
        {"flow/branch", {{"values", {{"condition", inlineValue(Type::Bool, {true})}}},
                         {"flows", {{"false", {{"node", 4}, {"socket", "reset"}}}, {"extra", {{"node", 4}}}}}}},
        {"flow/doN", {{"values", {{"n", inlineValue(Type::Int, {-3.0})}}}, {"flows", {{"out", {{"node", 5}}}}}}},
        {"math/eq", {{"values", {{"a", {{"node", 2}, {"socket", "value"}, {"type", typeIndex(Type::Float3)}}},
                                 {"b", inlineValue(Type::Float3, {1, 2, 3})},
                                 {"unused", inlineValue(Type::Int, {1})}}}}},
    }));
    REQUIRE(g->nodes.size() == 6);
    const Graph::Node& combine = g->nodes[1];
    REQUIRE(combine.inputCount == 3);
    const auto constant = [&](const Graph::Node& n, uint32_t i) {
        const Graph::Input& in = g->inputs[n.firstInput + i];
        REQUIRE(in.node == Graph::kNoNode);
        return g->constants[in.index].value;
    };
    CHECK(constant(combine, 0).f[0] == 1.5);
    CHECK(std::isnan(constant(combine, 1).f[0]));
    CHECK(constant(combine, 2).f[0] == 2.0);
    const Graph::Node& transform = g->nodes[2];
    CHECK(transform.op == OpCode::MathTransform);
    CHECK(g->inputs[transform.firstInput].node == 1);
    CHECK(g->inputs[transform.firstInput].index == 0);
    CHECK(g->outputs[transform.firstOutput].type.type == Type::Float3); // from the overload
    CHECK(flowIds(*g, 3) == std::vector<std::string>{"true", "false"}); // "extra" is checked and dropped
    CHECK(g->flows[g->nodes[3].firstFlow].node == Graph::kNoNode);
    CHECK(g->flows[g->nodes[3].firstFlow + 1].node == 4);
    CHECK(g->flows[g->nodes[3].firstFlow + 1].socket == 1); // flow/doN: in, reset
    CHECK(constant(g->nodes[4], 0).i == -3);
    CHECK(g->flows[g->nodes[4].firstFlow].node == Graph::kNoNode); // math/eq has no input flow "in"
    CHECK(g->nodes[5].inputCount == 2);
}

TEST_CASE("graph.types: overload sockets have the same type") {
    const auto add = [](Type a, Type b, const char* op) {
        return makeGraph({{op, {{"values", {{"a", {{"type", typeIndex(a)}}}, {"b", {{"type", typeIndex(b)}}}}}}}});
    };
    CHECK_NOTHROW(accept(add(Type::Int, Type::Int, "math/add")));
    CHECK(rejected(add(Type::Int, Type::Float, "math/add")).starts_with("graphs[0].nodes[0].values.b: "));
    CHECK(rejected(add(Type::Bool, Type::Bool, "math/add")).starts_with("graphs[0].nodes[0].values.a: "));
    CHECK(rejected(add(Type::Float2, Type::Float3x3, "math/transform")).starts_with("graphs[0].nodes[0].values.b: "));
    CHECK(rejected(add(Type::Float4, Type::Float4x4, "math/add")).starts_with("graphs[0].nodes[0].values.b: "));
    // Two custom types are different types.
    json g = makeGraph({{"math/select", {{"values", {{"condition", {{"type", 0}}}, {"a", {{"type", 10}}}, {"b", {{"type", 11}}}}}}}});
    g["types"].push_back({{"signature", "custom"}});
    CHECK(rejected(g).starts_with("graphs[0].nodes[0].values.b: "));
    g["nodes"][0]["values"]["b"]["type"] = 10;
    CHECK(accept(g)->outputs[0].type == SocketType{Type::Custom, 10});
}

TEST_CASE("graph.config: operations with a default configuration fall back to it without a problem") {
    const json selection = {{"selection", inlineValue(Type::Int, {1})}};
    const auto switchCases = [&](json cases) {
        const auto g = accept(makeGraph({{"flow/switch", {{"values", selection}, {"configuration", config("cases", std::move(cases))}}}}));
        return flowIds(*g, 0);
    };
    CHECK(switchCases({-1.0, 0, 1}) == std::vector<std::string>{"default", "-1", "0", "1"});
    CHECK(switchCases({1, 2, 2}) == std::vector<std::string>{"default", "1", "2"});
    CHECK(switchCases({0.5, 1}) == std::vector<std::string>{"default"});
    CHECK(switchCases({-2147483649LL, 0}) == std::vector<std::string>{"default"});
    CHECK(switchCases({"1"}) == std::vector<std::string>{"default"});

    // math/switch: a pair (case, value) per case after selection and default.
    json values = {{"selection", inlineValue(Type::Int, {7})}, {"default", {{"type", 9}}}, {"7", {{"type", 9}}}, {"-2", {{"type", 9}}}};
    auto g = accept(makeGraph({{"math/switch", {{"values", values}, {"configuration", config("cases", {7, -2, 7})}}}}));
    REQUIRE(g->nodes[0].inputCount == 6);
    CHECK(g->constants[g->inputs[2].index].value.i == 7);
    CHECK(g->constants[g->inputs[4].index].value.i == -2);
    CHECK(g->outputs[0].type.type == Type::Ref);
    values["7"]["type"] = 1;
    CHECK(rejected(makeGraph({{"math/switch", {{"values", values}, {"configuration", config("cases", {7, -2})}}}}))
              .starts_with("graphs[0].nodes[0].values.7: "));

    const auto node = [&](const char* op, json configuration, json v = nullptr) {
        json body = {{"configuration", std::move(configuration)}};
        if (!v.is_null()) {
            body["values"] = std::move(v);
        }
        return accept(makeGraph({{op, body}}))->nodes[0];
    };
    json gate = config("isRandom", {true});
    gate.update(config("isLoop", {true}));
    CHECK((node("flow/multiGate", gate).isRandom && node("flow/multiGate", gate).isLoop));
    gate["isLoop"]["value"] = {1};
    CHECK_FALSE(node("flow/multiGate", gate).isRandom); // one bad property: the default for both
    CHECK_FALSE(node("flow/multiGate", config("isRandom", {true})).isRandom);
    CHECK(node("flow/waitAll", config("inputFlows", {64})).value == 64);
    CHECK(node("flow/waitAll", config("inputFlows", {65})).value == 0);
    CHECK(node("flow/waitAll", config("inputFlows", {-1})).value == 0);
    const json loop = {{"startIndex", {{"type", 1}}}, {"endIndex", {{"type", 1}}}};
    CHECK(node("flow/for", config("initialIndex", {-5}), loop).value == -5);
    CHECK(node("flow/for", config("initialIndex", {0.25}), loop).value == 0);

    const json angles = {{"x", {{"type", 2}}}, {"y", {{"type", 2}}}, {"z", {{"type", 2}}}};
    for (const auto& [order, expected] : {std::pair{"zyx", AngleOrder::ZYX}, std::pair{"XYZ", AngleOrder::YXZ}}) {
        g = accept(makeGraph({{"math/quatFromAngles", {{"values", angles}, {"configuration", config("order", {order})}}}}));
        REQUIRE(g->nodes[0].inputCount == 4);
        CHECK(g->constants[g->inputs[3].index].value.i == static_cast<int32_t>(expected));
    }
}

TEST_CASE("graph.config: debug/log messages") {
    const auto log = [](const char* message, json values, json severity = json::array({2})) {
        json c = config("message", json::array({message}));
        c.update(config("severity", std::move(severity)));
        json body = {{"configuration", c}};
        if (!values.empty()) {
            body["values"] = std::move(values);
        }
        return makeGraph({{"debug/log", body}});
    };
    const json a = {{"a", inlineValue(Type::Int, {1})}, {"b", {{"type", 9}}}};
    auto g = accept(log("{{x}} {a}, {b} and {a}}}.", a));
    REQUIRE(g->messages.size() == 1);
    const auto& parts = g->messages[0];
    REQUIRE(parts.size() == 4);
    CHECK(parts[0].text == "{x} ");
    CHECK(parts[0].parameter == 0);
    CHECK(parts[1].text == ", ");
    CHECK(parts[1].parameter == 1);
    CHECK(parts[2].text == " and ");
    CHECK(parts[2].parameter == 0);
    CHECK(parts[3].text == "}.");
    CHECK(parts[3].parameter == -1);
    CHECK(g->nodes[0].inputCount == 2);
    CHECK(g->nodes[0].value == 2);
    CHECK(rejected(log("{a} {c}", a)).starts_with("graphs[0].nodes[0].values.c: "));
    for (const char* bad : {"{", "}", "{}", "{a", "a}", "{a{b}}", "{a}}"}) {
        CAPTURE(bad);
        g = accept(log(bad, json::object())); // no input value socket is needed either
        CHECK(g->messages[0].empty());
        CHECK(g->nodes[0].value == 0); // the default severity too
    }
    CHECK(accept(log("text", json::object(), {0.5}))->messages[0].empty());
}

TEST_CASE("graph.config: operations without a default configuration reject a bad one") {
    json vars = {{"variables", {{{"type", 2}}, {{"type", 5}, {"name", "q"}}, {{"type", 1}, {"value", {4}}}}}};
    CHECK(rejected(makeGraph({{"variable/get"}}, vars)).starts_with("graphs[0].nodes[0].configuration.variable: "));
    CHECK(rejected(makeGraph({{"variable/get", {{"configuration", config("variable", {3})}}}}, vars))
              .starts_with("graphs[0].nodes[0].configuration.variable: "));
    const auto get = accept(makeGraph({{"variable/get", {{"configuration", config("variable", {1})}}}}, vars));
    CHECK(get->outputs[0].type.type == Type::Float4);
    CHECK(get->variables[1].name == "q");
    CHECK(get->variables[2].initial.value.i == 4);
    CHECK(std::isnan(get->variables[0].initial.value.f[0]));

    const json two = {{"0", {{"type", 2}}}, {"2", {{"type", 1}}}};
    const auto set = accept(makeGraph({{"variable/set", {{"values", two}, {"configuration", config("variables", {2, 0, 2})}}}}, vars));
    CHECK(set->ints == std::vector<int32_t>{2, 0});
    CHECK(set->nodes[0].inputCount == 2);
    CHECK(set->inputs[0].type.type == Type::Int); // the order of `variables`

    const auto interpolate = [&](int variable, bool slerp, Type t) {
        json c = config("variable", {variable});
        c.update(config("useSlerp", json::array({slerp})));
        const json values = {{"value", {{"type", typeIndex(t)}}}, {"duration", {{"type", 2}}}, {"p1", {{"type", 3}}}, {"p2", {{"type", 3}}}};
        return makeGraph({{"variable/interpolate", {{"values", values}, {"configuration", c}}}}, vars);
    };
    CHECK(accept(interpolate(1, true, Type::Float4))->nodes[0].useSlerp);
    CHECK(rejected(interpolate(0, true, Type::Float)).starts_with("graphs[0].nodes[0].configuration.useSlerp: "));
    CHECK(rejected(interpolate(2, false, Type::Int)).starts_with("graphs[0].nodes[0].configuration.variable: "));
    CHECK(rejected(interpolate(0, false, Type::Float2)).starts_with("graphs[0].nodes[0].values.value: "));

    json pointer = config("pointer", {"/nodes/{n}/weights/[w]"});
    pointer.update(config("type", {2}));
    const json parameters = {{"n", inlineValue(Type::Ref, {"/nodes/1"})}, {"w", {{"type", 1}}}};
    const auto p = accept(makeGraph({{"pointer/get", {{"values", parameters}, {"configuration", pointer}}}}));
    CHECK(p->pointers[0].parameters.size() == 2);
    CHECK(p->outputs[0].type.type == Type::Float);
    CHECK(p->outputs[1].type.type == Type::Bool);
    const Constant& ref = p->constants[p->inputs[0].index];
    CHECK(p->refPointers[static_cast<size_t>(ref.refPointer)] == "/nodes/1");
    CHECK(ref.value.ref == Ref{});
    json wrong = parameters;
    wrong["w"]["type"] = 9; // [w] needs an int
    CHECK(rejected(makeGraph({{"pointer/get", {{"values", wrong}, {"configuration", pointer}}}}))
              .starts_with("graphs[0].nodes[0].values.w: "));
}

TEST_CASE("graph.events: values become sockets, initial values are kept") {
    const json events = {{"events", {{{"id", "go"}, {"values", {{"n", inlineValue(Type::Int, {7})}, {"p", {{"type", 9}}}}}}, json::object()}}};
    const auto g = accept(makeGraph({{"event/receive", {{"configuration", config("event", {0})}}},
                                     {"event/send", {{"configuration", config("event", {0})},
                                                     {"values", {{"n", {{"node", 0}, {"socket", "n"}}}, {"p", {{"node", 0}, {"socket", "p"}}}}}}}},
                                    events));
    CHECK(g->events[0].id == "go");
    CHECK_FALSE(g->events[1].id.has_value());
    CHECK(g->events[0].values[0].initial.value.i == 7);
    REQUIRE(g->nodes[0].outputCount == 3);
    CHECK(g->outputs[0].id == "event");
    CHECK(g->outputs[1].id == "n");
    CHECK(g->nodes[1].inputCount == 2);
    CHECK(g->inputs[1].index == 2);
}

TEST_CASE("graph.unsupported: an operation of an unknown extension is a no-op with type-default outputs") {
    json g = makeGraph({{"event/onStart", {{"flows", {{"out", {{"node", 1}}}}}}},
                        {"vnd/thing", {{"flows", {{"out", {{"node", 2}}}}}}, "VND_x"},
                        {"math/isNaN", {{"values", {{"a", {{"node", 1}, {"socket", "r"}}}}}}}});
    g["declarations"][1]["outputValueSockets"] = {{"r", {{"type", 2}}}};
    const auto graph = accept(g);
    CHECK(graph->nodes[1].op == OpCode::Unsupported);
    CHECK(graph->flows[0].node == Graph::kNoNode);
    REQUIRE(graph->inputs[graph->nodes[2].firstInput].node == Graph::kNoNode);
    CHECK(std::isnan(graph->constants[graph->inputs[graph->nodes[2].firstInput].index].value.f[0]));

    // A known operation whose declared sockets differ from the definition is unsupported too.
    json select = makeGraph({{"event/onSelect", {{"configuration", config("nodeIndex", {3})}}, "KHR_node_selectability"}});
    CHECK(accept(select)->nodes[0].op == OpCode::Unsupported);
    select["declarations"][0]["outputValueSockets"] = {{"selectedNode", {{"type", 9}}},
                                                        {"controllerIndex", {{"type", 1}}},
                                                        {"selectionPoint", {{"type", 4}}},
                                                        {"selectionRayOrigin", {{"type", 4}}},
                                                        {"event", {{"type", 9}}}};
    const auto known = accept(select);
    CHECK(known->nodes[0].op == OpCode::EventOnSelect);
    CHECK(known->nodes[0].index == 3);
    select["declarations"][0]["outputValueSockets"]["event"]["type"] = 1;
    CHECK(accept(select)->nodes[0].op == OpCode::Unsupported);
}

TEST_CASE("graph.order: flow/sequence outputs sort by UTF-16 code units") {
    const char* arrow = "\xF0\x9F\xA1\x95"; // U+1F855 (D83E DC55)
    const char* replacement = "\xEF\xBF\xBD"; // U+FFFD
    CHECK(utf16Less("10", "9"));
    CHECK(utf16Less("a", "ab"));
    CHECK_FALSE(utf16Less("ab", "a"));
    CHECK_FALSE(utf16Less("a", "a"));
    CHECK(utf16Less(arrow, replacement)); // UTF-8 bytes order them the other way
    CHECK_FALSE(utf16Less(replacement, arrow));
    CHECK(utf16Less("\xED\x9F\xBF", arrow)); // U+D7FF
    CHECK(utf16Less(arrow, "\xEE\x80\x80")); // U+E000
    CHECK(utf16Less(arrow, "\xF0\x9F\xA1\x96"));
    json flows = json::object();
    for (const char* id : {"9", "10", replacement, arrow, "b", "B"}) {
        flows[id] = {{"node", 1}};
    }
    for (const char* op : {"flow/sequence", "flow/multiGate"}) {
        const auto g = accept(makeGraph({{op, {{"flows", flows}}}, {"flow/sequence"}}));
        CHECK(flowIds(*g, 0) == std::vector<std::string>{"10", "9", "B", "b", arrow, replacement});
    }
}

TEST_CASE("graph.default: only the default graph is checked") {
    const json good = makeGraph({{"math/E"}});
    const auto parse = [](json doc) { return parseInteractivity(doc.dump(), Limits{}); };
    CHECK(parse({{"graphs", {5, good}}, {"graph", 1}}).graph != nullptr); // an invalid other graph does not matter
    CHECK(parse({{"graphs", {good, 5}}, {"graph", 1}}).graph == nullptr);
    CHECK(parse({{"graphs", json::array({good})}, {"graph", 1}}).problems == std::vector<std::string>{"graph: is not an index into graphs"});
    CHECK(parse({{"graphs", json::array({json::object()})}}).graph != nullptr); // every array of a graph is optional
}

TEST_CASE("graph.limits: one element over a limit rejects the graph and names the cvar") {
    json g = makeGraph({{"math/E"}, {"math/Pi"}, {"flow/switch", {{"values", {{"selection", {{"type", 1}}}}}, {"configuration", config("cases", {1, 2, 3})}}}},
                       {{"variables", {{{"type", 1}}, {{"type", 1}}}}, {"events", {json::object(), json::object()}}});
    const Limits exact{3, 3, 11, 2, 2, 4, 1000};
    accept(g, exact);
    const auto less = [&](uint32_t Limits::*m) {
        Limits l = exact;
        --(l.*m);
        return rejected(g, l);
    };
    CHECK(less(&Limits::maxNodes).find("r.Interactivity.MaxNodes") != std::string::npos);
    CHECK(less(&Limits::maxDeclarations).find("r.Interactivity.MaxDeclarations") != std::string::npos);
    CHECK(less(&Limits::maxTypes).find("r.Interactivity.MaxTypes") != std::string::npos);
    CHECK(less(&Limits::maxVariables).find("r.Interactivity.MaxVariables") != std::string::npos);
    CHECK(less(&Limits::maxEvents).find("r.Interactivity.MaxEvents") != std::string::npos);
    CHECK(less(&Limits::maxSocketsPerNode).find("r.Interactivity.MaxSocketsPerNode") != std::string::npos);
}

} // TEST_SUITE

TEST_SUITE("interactivity.hostile") {

TEST_CASE("graph.hostile: bad references, too many nodes, deep nesting") {
    // The node index is spliced as text: 1e300 and 2147483648 as written.
    const auto text = [](const std::string& valueNode, const std::string& flowNode) {
        return R"({"graphs":[{"types":[{"signature":"float"}],"declarations":[{"op":"math/neg"},{"op":"flow/sequence"}],"nodes":[)"
               R"({"declaration":0,"values":{"a":{"type":0}}},{"declaration":0,"values":{"a":{"node":)" +
               valueNode + R"(}}},{"declaration":1,"flows":{"x":{"node":)" + flowNode + R"(}}},{"declaration":1}]}]})";
    };
    REQUIRE(parseInteractivity(text("0", "3"), Limits{}).graph != nullptr);
    for (const char* bad : {"1", "2147483648", "-1", "1e300", "0.5", "\"0\"", "null", "[]"}) {
        CAPTURE(bad);
        const ParseResult r = parseInteractivity(text(bad, "3"), Limits{});
        CHECK(r.graph == nullptr);
        REQUIRE(r.problems.size() == 1);
        CHECK(r.problems[0].starts_with("graphs[0].nodes[1].values.a.node: "));
    }
    for (const char* bad : {"2", "4", "2147483648", "-1", "1e300", "3.5", "\"3\""}) {
        CAPTURE(bad);
        const ParseResult r = parseInteractivity(text("0", bad), Limits{});
        CHECK(r.graph == nullptr);
        REQUIRE(r.problems.size() == 1);
        CHECK(r.problems[0].starts_with("graphs[0].nodes[2].flows.x.node: "));
    }
    const auto many = [](size_t count) {
        std::string s = R"({"graphs":[{"declarations":[{"op":"math/E"}],"nodes":[)";
        for (size_t i = 0; i < count; ++i) {
            s += i ? R"(,{"declaration":0})" : R"({"declaration":0})";
        }
        return s + "]}]}";
    };
    CHECK(parseInteractivity(many(65536), Limits{}).graph != nullptr);
    CHECK(parseInteractivity(many(65537), Limits{}).graph == nullptr);

    const size_t half = size_t{1} << 19;
    for (const std::string& deep : {std::string(size_t{1} << 20, '['), std::string(half, '[') + std::string(half, ']'),
                                    R"({"graphs":)" + std::string(half, '[') + std::string(half, ']') + "}"}) {
        const ParseResult r = parseInteractivity(deep, Limits{});
        CHECK(r.graph == nullptr);
        REQUIRE(r.problems.size() == 1);
        CHECK(r.problems[0].find("levels deep") != std::string::npos);
    }
    for (const char* bad : {"", "{", "5", "[]", "{}", R"({"graphs":[]})", R"({"graphs":{}})", R"({"graphs":[1e999]})", "\xFF"}) {
        CAPTURE(bad);
        const ParseResult r = parseInteractivity(bad, Limits{});
        CHECK(r.graph == nullptr);
        CHECK(r.problems.size() == 1);
    }
}

TEST_CASE("graph.hostile: a small file that would compile to millions of sockets") {
    // event/receive nodes of one event with 1024 values: 65536 of them are 67 million outputs. The limit is lower here,
    // so that the test is about the check and not about filling memory.
    Limits limits;
    CHECK(limits.maxSockets == 1048576);
    limits.maxSockets = 50000;
    json event;
    for (int i = 0; i < 1024; ++i) {
        event["values"][std::to_string(i)] = {{"type", 0}};
    }
    std::string s = R"({"graphs":[{"types":[{"signature":"int"}],"events":[)" + event.dump() +
                    R"(],"declarations":[{"op":"event/receive"}],"nodes":[)";
    for (int i = 0; i < 100; ++i) {
        s += std::string(i ? "," : "") + R"({"declaration":0,"configuration":{"event":{"value":[0]}}})";
    }
    s += "]}]}";
    CHECK(parseInteractivity(s, Limits{}).graph != nullptr); // 102500 outputs
    const ParseResult r = parseInteractivity(s, limits);
    CHECK(r.graph == nullptr);
    REQUIRE(r.problems.size() == 1);
    CHECK(r.problems[0].find("more than 50000 value sockets") != std::string::npos);
}

} // TEST_SUITE

TEST_SUITE("interactivity.graph") {

TEST_CASE("graph.cvars: the limits and r.Interactivity.Enable") {
    const Limits def;
    const Limits fromCVars = limitsFromCVars();
    CHECK(fromCVars.maxNodes == def.maxNodes);
    CHECK(fromCVars.maxDeclarations == def.maxDeclarations);
    CHECK(fromCVars.maxTypes == def.maxTypes);
    CHECK(fromCVars.maxVariables == def.maxVariables);
    CHECK(fromCVars.maxEvents == def.maxEvents);
    CHECK(fromCVars.maxSocketsPerNode == def.maxSocketsPerNode);
    CHECK(fromCVars.maxSockets == def.maxSockets);
    const std::string text = json{{"graphs", json::array({makeGraph({{"math/E"}, {"math/Pi"}})})}}.dump();
    CHECK(parseInteractivityWithCVars(text).graph != nullptr);
    CHECK(parseInteractivityWithCVars("").problems.empty()); // an asset without the extension

    eng::CVarRegistry& reg = eng::CVarRegistry::get();
    REQUIRE(reg.set("r.Interactivity.MaxNodes", "1", eng::CVarSource::Console));
    CHECK(parseInteractivityWithCVars(text).problems.size() == 1);
    REQUIRE(reg.set("r.Interactivity.Enable", "0", eng::CVarSource::Console));
    const ParseResult off = parseInteractivityWithCVars(text);
    CHECK((off.graph == nullptr && off.problems.empty()));
    REQUIRE(reg.set("r.Interactivity.Enable", "1", eng::CVarSource::Console));
    REQUIRE(reg.set("r.Interactivity.MaxNodes", "65536", eng::CVarSource::Console));
}

} // TEST_SUITE
