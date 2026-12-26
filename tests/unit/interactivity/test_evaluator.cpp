// The evaluator (plan F16 Task 2; Review Focus 1: shared and deep value graphs).
#include "InteractivityTestEnv.h"

#include "interactivity/Evaluator.h"

#include <doctest/doctest.h>

#include <functional>

using namespace eng::interactivity;
using namespace eng::interactivity::test;
using nlohmann::json;

namespace {

struct Source final : ValueSource {
    std::function<Value(uint32_t, uint32_t)> values;
    int reads = 0;
    Value ref;
    Value read(uint32_t node, uint32_t output) override {
        ++reads;
        return values(node, output);
    }
    const Value& refLiteral(uint32_t index) override {
        ref = defaultValue(Type::Ref);
        ref.ref.kind = Ref::Kind::Node;
        ref.ref.index = 100 + index;
        return ref;
    }
};

std::shared_ptr<const Graph> parse(const json& graph) {
    const ParseResult r = parseGraph(graph);
    REQUIRE_MESSAGE(r.graph != nullptr, joined(r.problems));
    return r.graph;
}

// `count` nodes of declaration 0; input `id` of each is the value of the node before it, of the first one `first`. Text,
// because building so many json objects is slow under ASan.
std::shared_ptr<const Graph> chain(size_t count, const std::string& head, const std::string& node, const std::string& id,
                                   const std::string& first) {
    std::string s = R"({"graphs":[{)" + head + R"(,"nodes":[)";
    for (size_t i = 0; i < count; ++i) {
        s += (i ? ",{" : "{") + node + R"("declaration":0,"values":{")" + id + "\":" +
             (i ? R"({"node":)" + std::to_string(i - 1) + "}" : first) + "}}";
    }
    const ParseResult r = parseInteractivity(s + "]}]}", Limits{});
    REQUIRE_MESSAGE(r.graph != nullptr, joined(r.problems));
    return r.graph;
}

json linkTo(size_t node, const char* socket = "value") {
    return {{"node", node}, {"socket", socket}};
}

Value number(double f) {
    Value v = defaultValue(Type::Float);
    v.f[0] = f;
    return v;
}

} // namespace

TEST_SUITE("interactivity.value") {

TEST_CASE("value.diamond: 40 chained add(x, x) are linear") {
    json nodes = json::array();
    nodes.push_back({{"declaration", 0}, {"values", {{"a", {{"type", 0}, {"value", {1}}}}, {"b", {{"type", 0}, {"value", {1}}}}}}});
    for (size_t i = 1; i < 40; ++i) {
        nodes.push_back({{"declaration", 0}, {"values", {{"a", linkTo(i - 1)}, {"b", linkTo(i - 1)}}}});
    }
    nodes.push_back({{"declaration", 1}, {"values", {{"a", linkTo(39)}}}});
    const auto g = parse({{"types", {{{"signature", "float"}}}}, {"declarations", {{{"op", "math/add"}}, {{"op", "math/isNaN"}}}}, {"nodes", nodes}});
    Source source;
    Rng rng(1);
    Evaluator e(*g, source, rng);
    CHECK(e.input(40, 0).f[0] == 1099511627776.0); // 2^40
    CHECK(e.evaluations() <= 41);
    const uint64_t once = e.evaluations();
    CHECK(e.input(40, 0).f[0] == 1099511627776.0);
    CHECK(e.evaluations() == once); // memoised
    e.invalidate();
    CHECK(e.input(40, 0).f[0] == 1099511627776.0);
    CHECK(e.evaluations() == 2 * once);
    CHECK(source.reads == 0);
}

TEST_CASE("value.deep: a chain of 60000 math/neg nodes") {
    const auto g = chain(60000, R"("types":[{"signature":"float"}],"declarations":[{"op":"math/neg"}])", "", "a",
                         R"({"type":0,"value":[3]})");
    Source source;
    Rng rng(1);
    Evaluator e(*g, source, rng);
    CHECK(e.input(59999, 0).f[0] == -3.0); // the 59999 nodes before it
    CHECK(e.evaluations() == 59999);
}

TEST_CASE("value.deep: 50000 pointer/get nodes, each the index of the next") {
    const auto g = chain(50000, R"("types":[{"signature":"int"}],"declarations":[{"op":"pointer/get"}])",
                         R"("configuration":{"pointer":{"value":["/nodes/[i]/x"]},"type":{"value":[0]}},)", "i",
                         R"({"type":0,"value":[0]})");
    Source source;
    Rng rng(1);
    Evaluator e(*g, source, rng);
    source.values = [&](uint32_t node, uint32_t) { // reads its input like the runtime does
        Value v = e.input(node, 0);
        ++v.i;
        return v;
    };
    CHECK(e.input(49999, 0).i == 49999);
    CHECK(source.reads == 49999);
}

TEST_CASE("value.random: one value per activation, reproducible") {
    const auto g = parse({{"types", {{{"signature", "float"}}}},
                          {"declarations", {{{"op", "math/random"}}, {{"op", "math/eq"}}, {{"op", "math/not"}}}},
                          {"nodes",
                           {{{"declaration", 0}},
                            {{"declaration", 0}},
                            {{"declaration", 1}, {"values", {{"a", linkTo(0)}, {"b", linkTo(0)}}}},
                            {{"declaration", 2}, {"values", {{"a", linkTo(2)}}}},
                            {{"declaration", 1}, {"values", {{"a", linkTo(0)}, {"b", linkTo(1)}}}}}}});
    const auto sequence = [&](uint64_t seed) {
        Source source;
        Rng rng(seed);
        Evaluator e(*g, source, rng);
        std::vector<double> values;
        for (int i = 0; i < 100; ++i) {
            CHECK(e.input(3, 0).b); // eq(random, random) of the same node
            const double a = e.input(4, 0).f[0];
            CHECK(a != e.input(4, 1).f[0]); // two nodes
            CHECK(a == e.input(2, 0).f[0]);
            CHECK((a >= 0.0 && a < 1.0));
            values.push_back(a);
            e.invalidate();
        }
        return values;
    };
    const std::vector<double> first = sequence(42);
    CHECK(first == sequence(42));
    CHECK(first != sequence(43));
    for (size_t i = 1; i < first.size(); ++i) {
        CHECK(first[i] != first[i - 1]);
    }
    Rng known(1234567); // the reference sequence of SplitMix64: 6457827717110365317, 3203168211198807973
    CHECK(known.next01() == static_cast<double>(6457827717110365317ull >> 11) / 9007199254740992.0);
    CHECK(known.next01() == static_cast<double>(3203168211198807973ull >> 11) / 9007199254740992.0);
    Rng below(5);
    int counts[3] = {};
    for (int i = 0; i < 3000; ++i) {
        const uint32_t n = below.below(3);
        REQUIRE(n < 3);
        ++counts[n];
    }
    CHECK((counts[0] > 900 && counts[1] > 900 && counts[2] > 900));
}

TEST_CASE("value.activation: without a state change only the values that depend on math/random are computed again") {
    const auto g = parse({{"types", {{{"signature", "float"}}, {{"signature", "int"}}}},
                          {"declarations", {{{"op", "math/random"}}, {{"op", "event/onTick"}}, {{"op", "math/neg"}}, {{"op", "math/add"}},
                                            {{"op", "type/floatToInt"}}, {{"op", "pointer/get"}}}},
                          {"nodes",
                           {{{"declaration", 0}},
                            {{"declaration", 1}},
                            {{"declaration", 2}, {"values", {{"a", linkTo(1, "timeSinceStart")}}}},
                            {{"declaration", 3}, {"values", {{"a", linkTo(0)}, {"b", linkTo(2)}}}},
                            {{"declaration", 2}, {"values", {{"a", linkTo(3)}}}},
                            {{"declaration", 4}, {"values", {{"a", linkTo(0)}}}},
                            {{"declaration", 5}, // its index is random
                             {"configuration", {{"pointer", {{"value", {"/nodes/[i]/x"}}}}, {"type", {{"value", {0}}}}}},
                             {"values", {{"i", linkTo(5)}}}},
                            {{"declaration", 2}, {"values", {{"a", linkTo(6, "value")}}}}}}});
    Source source;
    int ticks = 0, gets = 0;
    source.values = [&](uint32_t node, uint32_t) {
        ++(node == 1 ? ticks : gets);
        return number(10.0);
    };
    Rng rng(1);
    Evaluator e(*g, source, rng);
    const double first = e.input(4, 0).f[0];
    e.input(7, 0);
    CHECK((ticks == 1 && gets == 1));
    e.nextActivation();
    const double second = e.input(4, 0).f[0];
    e.input(7, 0);
    CHECK(second != first);
    CHECK(second == e.input(3, 0).f[0] - 10.0);
    CHECK((ticks == 1 && gets == 2));
    e.invalidate();
    e.input(4, 0);
    e.input(7, 0);
    CHECK((ticks == 2 && gets == 3));
}

TEST_CASE("value.source: stateful nodes are read once per activation and output, ref literals are resolved") {
    const auto g = parse({{"types", {{{"signature", "float"}}, {{"signature", "ref"}}}},
                          {"declarations", {{{"op", "event/onTick"}}, {{"op", "math/sub"}}, {{"op", "math/add"}}, {{"op", "ref/eq"}}}},
                          {"nodes",
                           {{{"declaration", 0}},
                            {{"declaration", 1}, {"values", {{"a", linkTo(0, "timeSinceStart")}, {"b", linkTo(0, "timeSinceLastTick")}}}},
                            {{"declaration", 2}, {"values", {{"a", linkTo(1)}, {"b", linkTo(0, "timeSinceStart")}}}},
                            {{"declaration", 3},
                             {"values", {{"a", {{"type", 1}, {"value", {"/nodes/1"}}}}, {"b", {{"type", 1}, {"value", {"/nodes/2"}}}}}}}}}});
    Source source;
    source.values = [](uint32_t, uint32_t output) { return number(output == 0 ? 10.0 : 4.0); };
    Rng rng(1);
    Evaluator e(*g, source, rng);
    const double sinceStart = e.input(2, 1).f[0];
    const double difference = e.input(2, 0).f[0];
    CHECK((sinceStart == 10.0 || sinceStart == 4.0)); // whichever output comes first in the table
    CHECK(difference == (sinceStart == 10.0 ? 6.0 : -6.0));
    CHECK(source.reads == 2);
    e.invalidate();
    e.input(2, 0);
    CHECK(source.reads == 4);
    CHECK(e.input(3, 0).ref.index == 100);
    CHECK(e.input(3, 1).ref.index == 101);
}

} // TEST_SUITE
