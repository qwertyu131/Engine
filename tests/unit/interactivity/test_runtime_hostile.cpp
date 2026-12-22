// Graphs that never end (plan F16 Task 3, Review Focus 2). Bounds are counted in work, never in time: no assertion reads a
// clock. The ctest entry has TIMEOUT 120 (300 under ASan).
#include "RuntimeTestEnv.h"

#include <doctest/doctest.h>

using namespace eng::interactivity;
using namespace eng::interactivity::test;
using nlohmann::json;
using B = Builder;

namespace {

RuntimeLimits lowered() {
    RuntimeLimits l;
    l.maxWorkPerTick = 200'000;
    return l;
}

// The graph is stopped by the work cap: one error line, the counter at the cap (the last activation can go over it), and
// nothing happens after it.
void checkStopped(Player& p) {
    p.runtime.tick(0.0);
    CHECK(p.runtime.stopped());
    CHECK(p.runtime.workOfLastTick() >= 200'000);
    // The activation that reaches the cap is not cut off: it can add its own unit and the values it evaluates. No node of
    // these graphs reads more than a few.
    CHECK(p.runtime.workOfLastTick() <= 200'010);
    int errors = 0;
    for (const LogLine& l : p.runtime.takeLog()) {
        errors += l.severity == kLogError;
    }
    CHECK(errors == 1);
    (void)p.runtime.takeEvents(); // sent before the stop
    p.runtime.tick(1.0);
    p.send("go");
    p.runtime.tick(2.0);
    CHECK(p.runtime.takeLog().empty());
    CHECK(p.runtime.takeEvents().empty());
}

} // namespace

TEST_SUITE("interactivity.runtime_hostile") {

TEST_CASE("runtime.hostile: while (true)") {
    Builder b;
    const size_t start = b.node("event/onStart");
    const size_t loop = b.node("flow/while", {{"condition", B::lit(true)}});
    b.connect(start, "out", loop);
    SUBCASE("with a body") { b.log(loop, "loopBody", "x"); }
    SUBCASE("without a body") {}
    Player p(b, lowered());
    checkStopped(p);
}

TEST_CASE("runtime.hostile: for over the int range") {
    Builder b;
    const int v = b.variable(Type::Int, {0}, "v");
    const size_t start = b.node("event/onStart");
    const size_t loop = b.node("flow/for", {{"startIndex", B::lit(std::numeric_limits<int32_t>::min())}, {"endIndex", B::lit(std::numeric_limits<int32_t>::max())}}, {{"initialIndex", 0}});
    b.connect(start, "out", loop);
    b.connect(loop, "loopBody", b.set(v, B::from(loop, "index")));
    Player p(b, lowered());
    checkStopped(p);
    CHECK(p.runtime.variable("v")->i > std::numeric_limits<int32_t>::min() + 10'000); // values stay readable
}

TEST_CASE("runtime.hostile: two events that send each other") {
    Builder b;
    const int e1 = b.event("a"), e2 = b.event("b");
    const size_t start = b.node("event/onStart"), r1 = b.receive(e1), r2 = b.receive(e2);
    const size_t s1 = b.send(e1), s2 = b.send(e2);
    b.connect(start, "out", s1).connect(r1, "out", s2).connect(r2, "out", s1);
    SUBCASE("the work cap") {
        RuntimeLimits l = lowered();
        l.maxEventsPerTick = 100'000'000;
        Player p(b, l);
        checkStopped(p);
    }
    SUBCASE("the event cap") {
        RuntimeLimits l = lowered();
        l.maxEventsPerTick = 1000;
        Player p(b, l);
        p.runtime.tick(0.0);
        CHECK(p.runtime.stopped());
        CHECK(p.runtime.workOfLastTick() < 10'000);
        CHECK(p.runtime.takeEvents().size() == 1000);
        CHECK(p.runtime.takeLog().size() == 1);
    }
}

TEST_CASE("runtime.hostile: a chain of 60000 flow nodes") {
    // Compiled by hand: parsing such a graph is tested (and slow under ASan) in the graph and value suites. Every node is
    // entered from the one before it, which is not finished.
    constexpr uint32_t last = 60000;
    Graph g;
    g.variables.push_back({"v", {Type::Int}, {intValue(0)}});
    g.constants.push_back({intValue(7)});
    g.inputs.push_back({Graph::kNoNode, 0, {Type::Int}});
    g.ints.push_back(0);
    const auto node = [&](OpCode op, std::initializer_list<uint32_t> targets) {
        Graph::Node& n = g.nodes.emplace_back();
        n.op = op;
        n.firstFlow = static_cast<uint32_t>(g.flows.size());
        n.flowCount = static_cast<uint32_t>(targets.size());
        for (const uint32_t t : targets) {
            g.flows.push_back({std::to_string(g.flows.size() - n.firstFlow), t, 0});
        }
    };
    node(OpCode::EventOnStart, {1});
    for (uint32_t i = 1; i < last; ++i) {
        node(OpCode::FlowSequence, {i + 1, last});
    }
    node(OpCode::VariableSet, {Graph::kNoNode});
    g.nodes[last].inputCount = g.nodes[last].intCount = 1;
    Player p(std::make_shared<const Graph>(std::move(g)));
    p.runtime.tick(0.0);
    CHECK_FALSE(p.runtime.stopped());
    CHECK(p.runtime.variable(0u)->i == 7);
    CHECK(p.runtime.workOfLastTick() >= 120'000);
}

TEST_CASE("runtime.hostile: a zero delay that sets itself") {
    Builder b;
    const int again = b.event();
    const size_t start = b.node("event/onStart"), r = b.receive(again);
    const size_t delay = b.node("flow/setDelay", {{"duration", B::lit(0.0)}});
    b.connect(start, "out", delay).connect(r, "out", delay);
    b.connect(delay, "done", b.send(again));
    Player p(b, lowered());
    checkStopped(p);
}

TEST_CASE("runtime.hostile: 100000 delays; the ones over the limit take the err flow") {
    Builder b;
    const int errors = b.variable(Type::Int, {0}, "errors"), done = b.variable(Type::Int, {0}, "done");
    const size_t start = b.node("event/onStart"), cancel = b.receive(b.event("cancel"));
    const size_t loop = b.node("flow/for", {{"startIndex", B::lit(0)}, {"endIndex", B::lit(100'000)}}, {{"initialIndex", 0}});
    b.connect(start, "out", loop);
    const size_t delay = b.node("flow/setDelay", {{"duration", B::lit(1.0)}});
    b.connect(loop, "loopBody", delay).connect(cancel, "out", delay, "cancel");
    const size_t ge = b.get(errors), gd = b.get(done);
    const size_t e1 = b.node("math/add", {{"a", B::from(ge)}, {"b", B::lit(1)}});
    const size_t d1 = b.node("math/add", {{"a", B::from(gd)}, {"b", B::lit(1)}});
    b.connect(delay, "err", b.set(errors, B::from(e1)));
    b.connect(delay, "done", b.set(done, B::from(d1)));
    Player p(b);
    p.runtime.tick(0.0);
    CHECK(p.runtime.variable("errors")->i == 100'000 - 65536);
    SUBCASE("they all end") {
        p.runtime.tick(1.0);
        CHECK(p.runtime.variable("done")->i == 65536);
    }
    SUBCASE("they are cancelled") {
        p.send("cancel");
        p.runtime.tick(0.5);
        p.runtime.tick(1.0);
        CHECK(p.runtime.variable("done")->i == 0);
    }
    CHECK_FALSE(p.runtime.stopped());
}

TEST_CASE("runtime.hostile: logs and events the host never takes stay bounded") {
    Builder b;
    const int e = b.event("e");
    const size_t tick = b.node("event/onTick");
    const size_t loop = b.node("flow/for", {{"startIndex", B::lit(0)}, {"endIndex", B::lit(3000)}}, {{"initialIndex", 0}});
    b.connect(tick, "out", loop);
    const size_t log = b.log(loop, "loopBody", std::string(10'000, 'x'));
    b.connect(log, "out", b.send(e));
    RuntimeLimits l;
    l.maxEventsPerTick = 4000;
    Player p(b, l);
    for (int i = 0; i < 5; ++i) {
        p.runtime.tick(i);
    }
    CHECK_FALSE(p.runtime.stopped());
    const std::vector<LogLine> lines = p.runtime.takeLog();
    REQUIRE(lines.size() == 1002); // 1000, the warning about the events, the number of the others
    CHECK(lines.back().text == "14000 more debug/log lines");
    CHECK(lines.front().text.size() < 5000);
    CHECK(p.runtime.takeEvents().size() == 4000);
    p.runtime.tick(5);
    CHECK(p.runtime.takeEvents().size() == 3000);
}

TEST_CASE("runtime.hostile: a loop that schedules and cancels does not keep the cancelled work") {
    Builder b;
    const size_t start = b.node("event/onStart");
    const size_t loop = b.node("flow/for", {{"startIndex", B::lit(0)}, {"endIndex", B::lit(200'000)}}, {{"initialIndex", 0}});
    b.connect(start, "out", loop);
    const size_t seq = b.node("flow/sequence");
    b.connect(loop, "loopBody", seq);
    const size_t delay = b.node("flow/setDelay", {{"duration", B::lit(1e9)}});
    b.connect(seq, "0", delay).connect(seq, "1", delay, "cancel");
    b.log(delay, "err", "err");
    Player p(b);
    CHECK(p.at({0.0, 1.0}).empty());
    CHECK(p.runtime.scheduledWork() < 5000);
}

} // TEST_SUITE
