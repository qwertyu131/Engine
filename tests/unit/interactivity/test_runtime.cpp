// The runtime (plan F16 Task 3): flow operations, events, time, determinism. Expected values follow the text of
// KHR_interactivity.
#include "RuntimeTestEnv.h"

#include "core/CVar.h"
#include "interactivity/Cvars.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <set>

using namespace eng::interactivity;
using namespace eng::interactivity::test;
using nlohmann::json;
using B = Builder;

namespace {

// A graph whose event "go" activates the node under test: go -> <node>.<socket>.
size_t on(Builder& b, const char* id) {
    return b.receive(b.event(id));
}

} // namespace

TEST_SUITE("interactivity.runtime") {

// --- runtime.flow ---------------------------------------------------------------------------------------------------

TEST_CASE("runtime.flow: sequence runs each output to its end, in socket order") {
    Builder b;
    const size_t start = b.node("event/onStart");
    const size_t seq = b.node("flow/sequence");
    b.connect(start, "out", seq);
    const size_t nine = b.log(seq, "9", "9");
    const size_t ten = b.log(seq, "10", "10");
    b.log(ten, "out", "10b");
    b.log(nine, "out", "9b");
    Player p(b);
    CHECK(p.at({0.0}) == Trace{"10", "10b", "9", "9b"});
    CHECK(p.at({1.0}).empty());
}

TEST_CASE("runtime.flow: branch evaluates its condition each time") {
    Builder b;
    const int v = b.variable(Type::Bool, {true});
    const size_t go = on(b, "go");
    const size_t get = b.get(v);
    const size_t branch = b.node("flow/branch", {{"condition", B::from(get)}});
    b.connect(go, "out", branch);
    const size_t yes = b.log(branch, "true", "yes");
    b.connect(yes, "out", b.set(v, B::lit(false)));
    b.log(branch, "false", "no");
    Player p(b);
    p.send("go");
    p.send("go");
    CHECK(p.at({0.0}) == Trace{"yes", "no"});
}

TEST_CASE("runtime.flow: switch with duplicate cases, a missing case and the default") {
    Builder b;
    const int e = b.event("go", {{"n", B::lit(0)}});
    const size_t go = b.receive(e);
    const size_t sw = b.node("flow/switch", {{"selection", B::from(go, "n")}}, {{"cases", {-1, 2, 2, 5}}});
    b.connect(go, "out", sw);
    b.log(sw, "-1", "minus one");
    b.log(sw, "2", "two");
    b.log(sw, "default", "default");
    Player p(b);
    for (const int n : {2, -1, 5, 7}) { // 5 is a case without a connected flow
        p.send("go", {{"n", intValue(n)}});
    }
    CHECK(p.at({0.0}) == Trace{"two", "minus one", "default"});
}

TEST_CASE("runtime.flow: while") {
    Builder b;
    const int v = b.variable(Type::Int, {0});
    const size_t start = b.node("event/onStart");
    const size_t get = b.get(v);
    const size_t less = b.node("math/lt", {{"a", B::from(get)}, {"b", B::lit(3)}});
    const size_t next = b.node("math/add", {{"a", B::from(get)}, {"b", B::lit(1)}});
    const size_t loop = b.node("flow/while", {{"condition", B::from(less)}});
    b.connect(start, "out", loop);
    const size_t body = b.log(loop, "loopBody", "{i}", {{"i", B::from(get)}});
    b.connect(body, "out", b.set(v, B::from(next)));
    b.log(loop, "completed", "done {i}", {{"i", B::from(get)}});
    Player p(b);
    CHECK(p.at({0.0}) == Trace{"0", "1", "2", "done 3"});
}

TEST_CASE("runtime.flow: for, also with start > end and a changing end") {
    Builder b;
    const int e = b.event("go", {{"from", B::lit(0)}, {"to", B::lit(0)}});
    const int end = b.variable(Type::Int, {0});
    const size_t start = b.node("event/onStart");
    const size_t go = b.receive(e);
    const size_t get = b.get(end);
    const size_t seq = b.node("flow/sequence");
    b.connect(go, "out", seq);
    const size_t set = b.set(end, B::from(go, "to"));
    b.connect(seq, "0", set);
    const size_t loop = b.node("flow/for", {{"startIndex", B::from(go, "from")}, {"endIndex", B::from(get)}}, {{"initialIndex", 42}});
    b.connect(seq, "1", loop);
    b.log(start, "out", "initial {i}", {{"i", B::from(loop, "index")}});
    const size_t body = b.log(loop, "loopBody", "{i}", {{"i", B::from(loop, "index")}});
    const size_t stopAt = b.node("math/eq", {{"a", B::from(loop, "index")}, {"b", B::lit(11)}});
    const size_t branch = b.node("flow/branch", {{"condition", B::from(stopAt)}});
    b.connect(body, "out", branch);
    b.connect(branch, "true", b.set(end, B::lit(0))); // the end index is evaluated before each round
    b.log(loop, "completed", "completed {i}", {{"i", B::from(loop, "index")}});
    Player p(b);
    const auto run = [&](int from, int to) {
        p.send("go", {{"from", intValue(from)}, {"to", intValue(to)}});
        return p.at({0.0});
    };
    CHECK(p.at({0.0}) == Trace{"initial 42"});
    CHECK(run(-1, 2) == Trace{"-1", "0", "1", "completed 2"});
    CHECK(run(5, 3) == Trace{"completed 5"});
    CHECK(run(10, 100) == Trace{"10", "11", "completed 12"});
    CHECK(run(std::numeric_limits<int32_t>::max() - 1, std::numeric_limits<int32_t>::max()) ==
          Trace{"2147483646", "completed 2147483647"});
}

TEST_CASE("runtime.flow: doN and its reset") {
    Builder b;
    const size_t go = on(b, "go");
    const size_t reset = on(b, "reset");
    const size_t doN = b.node("flow/doN", {{"n", B::lit(2)}});
    b.connect(go, "out", doN);
    b.connect(reset, "out", doN, "reset");
    b.log(doN, "out", "{n}", {{"n", B::from(doN, "currentCount")}});
    Player p(b);
    for (const char* e : {"go", "go", "go", "reset", "go"}) {
        p.send(e);
    }
    CHECK(p.at({0.0}) == Trace{"1", "2", "1"});
}

TEST_CASE("runtime.flow: waitAll with 3, 0 and 64 inputs") {
    {
        Builder b;
        const size_t a = on(b, "a"), c = on(b, "c"), d = on(b, "d"), reset = on(b, "reset");
        const size_t all = b.node("flow/waitAll", {}, {{"inputFlows", 3}});
        b.connect(a, "out", all, "0").connect(c, "out", all, "1").connect(d, "out", all, "2").connect(reset, "out", all, "reset");
        b.log(all, "out", "out {n}", {{"n", B::from(all, "remainingInputs")}});
        b.log(all, "completed", "completed {n}", {{"n", B::from(all, "remainingInputs")}});
        Player p(b);
        for (const char* e : {"a", "a", "c", "d", "a", "reset", "d"}) {
            p.send(e);
        }
        CHECK(p.at({0.0}) == Trace{"out 2", "out 2", "out 1", "completed 0", "completed 0", "out 2"});
    }
    {
        Builder b;
        const size_t start = b.node("event/onStart");
        const size_t all = b.node("flow/waitAll", {}, {{"inputFlows", 0}});
        b.connect(start, "out", all, "reset");
        b.log(all, "out", "out");
        b.log(all, "completed", "completed");
        Player p(b);
        CHECK(p.at({0.0}).empty());
    }
    {
        Builder b;
        const size_t start = b.node("event/onStart");
        const size_t seq = b.node("flow/sequence");
        b.connect(start, "out", seq);
        const size_t all = b.node("flow/waitAll", {}, {{"inputFlows", 64}});
        for (int i = 0; i < 64; ++i) {
            b.connect(seq, std::to_string(i), all, std::to_string(63 - i));
        }
        b.log(all, "completed", "completed {n}", {{"n", B::from(all, "remainingInputs")}});
        Player p(b);
        CHECK(p.at({0.0}) == Trace{"completed 0"});
    }
}

TEST_CASE("runtime.flow: multiGate, every isRandom / isLoop combination") {
    for (const bool random : {false, true}) {
        for (const bool loop : {false, true}) {
            CAPTURE(random);
            CAPTURE(loop);
            Builder b;
            const size_t go = on(b, "go");
            const size_t reset = on(b, "reset");
            const size_t gate = b.node("flow/multiGate", {}, {{"isRandom", random}, {"isLoop", loop}});
            b.connect(go, "out", gate);
            b.connect(reset, "out", gate, "reset");
            for (const char* id : {"a", "b", "c"}) {
                b.log(gate, id, std::string(id) + "{i}", {{"i", B::from(gate, "lastIndex")}});
            }
            Player p(b);
            const auto fire = [&](int n) {
                for (int i = 0; i < n; ++i) {
                    p.send("go");
                }
                return p.at({0.0});
            };
            const Trace all{"a0", "b1", "c2"};
            std::set<Trace> orders;
            Trace first = fire(3);
            if (!random) {
                CHECK(first == all);
            }
            std::sort(first.begin(), first.end());
            CHECK(first == all); // each output once
            if (!loop) {
                CHECK(fire(2).empty());
                p.send("reset");
                CHECK(fire(4).size() == 3);
                continue;
            }
            for (int round = 0; round < 20; ++round) {
                Trace t = fire(3);
                orders.insert(t);
                std::sort(t.begin(), t.end());
                CHECK(t == all);
            }
            CHECK((random ? orders.size() > 1 : orders == std::set<Trace>{all}));
        }
    }
    // No output: nothing to activate.
    Builder b;
    const size_t start = b.node("event/onStart");
    const size_t gate = b.node("flow/multiGate", {}, {{"isRandom", true}, {"isLoop", true}});
    b.connect(start, "out", gate);
    Player p(b);
    CHECK(p.at({0.0, 1.0}).empty());
}

TEST_CASE("runtime.flow: throttle") {
    Builder b;
    const int e = b.event("go", {{"d", B::lit(1.0)}});
    const size_t go = b.receive(e);
    const size_t reset = on(b, "reset");
    const size_t seq = b.node("flow/sequence");
    const size_t throttle = b.node("flow/throttle", {{"duration", B::from(go, "d")}});
    b.connect(go, "out", seq);
    b.connect(reset, "out", throttle, "reset");
    const json remaining = {{"r", B::from(throttle, "lastRemainingTime")}};
    b.connect(seq, "0", throttle);
    b.log(seq, "1", "{r}", remaining);
    b.log(throttle, "out", "out");
    b.log(throttle, "err", "err");
    Player p(b);
    const auto run = [&](double t, double duration) {
        p.send("go", {{"d", floatValue(duration)}});
        return p.at({t});
    };
    CHECK(run(0.0, -1.0) == Trace{"err", "nan"});
    CHECK(run(0.0, std::nan("")) == Trace{"err", "nan"});
    CHECK(run(0.0, std::numeric_limits<double>::infinity()) == Trace{"err", "nan"});
    CHECK(run(0.0, 1.0) == Trace{"out", "0"});
    CHECK(run(0.25, 1.0) == Trace{"0.75"});
    CHECK(run(0.25, -1.0) == Trace{"err", "0.75"});
    CHECK(run(1.0, 1.0) == Trace{"out", "0"}); // elapsed == duration
    p.send("reset");
    CHECK(run(1.5, 1.0) == Trace{"out", "0"});
}

TEST_CASE("runtime.flow: setDelay, cancel, cancelDelay") {
    Builder b;
    const int e = b.event("go", {{"d", B::lit(1.0)}});
    const int saved = b.variable(Type::Ref);
    const size_t go = b.receive(e);
    const size_t other = on(b, "other");
    const size_t cancel = on(b, "cancel");
    const size_t cancelSaved = on(b, "cancelSaved");
    const size_t get = b.get(saved);
    const size_t delay = b.node("flow/setDelay", {{"duration", B::from(go, "d")}});
    const size_t delay2 = b.node("flow/setDelay", {{"duration", B::lit(1.0)}});
    b.connect(go, "out", delay);
    b.connect(other, "out", delay2);
    b.connect(cancel, "out", delay, "cancel");
    const size_t isNull = b.node("ref/eq", {{"a", B::from(delay, "lastDelay")}, {"b", B::lit(Type::Ref)}});
    const size_t out = b.log(delay, "out", "out {null}", {{"null", B::from(isNull)}});
    b.connect(out, "out", b.set(saved, B::from(delay, "lastDelay")));
    b.log(delay, "err", "err");
    b.log(delay, "done", "done {null}", {{"null", B::from(isNull)}});
    b.log(delay2, "done", "other done");
    const size_t drop = b.node("flow/cancelDelay", {{"delay", B::from(get)}});
    b.connect(cancelSaved, "out", drop);
    b.log(drop, "out", "dropped");
    Player p(b);
    const auto wait = [&](double d) { p.send("go", {{"d", floatValue(d)}}); };
    wait(-1.0);
    wait(std::nan(""));
    wait(std::numeric_limits<double>::infinity());
    CHECK(p.at({0.0}) == Trace{"err", "err", "err"});
    // Several delays of one node.
    wait(1.0);
    wait(0.5);
    CHECK(p.at({0.0}) == Trace{"out false", "out false"});
    CHECK(p.at({0.5}) == Trace{"done false"});
    CHECK(p.at({1.0}) == Trace{"done false"});
    // cancel: only the delays of this node.
    wait(1.0);
    wait(2.0);
    p.send("other");
    p.send("cancel");
    CHECK(p.at({1.0, 10.0}) == Trace{"out false", "out false", "other done"});
    // cancelDelay: one delay; then a reference that is not scheduled any more, which is not an error.
    wait(1.0);
    wait(2.0);
    p.send("cancelSaved");
    p.send("cancelSaved");
    CHECK(p.at({10.0, 20.0}) == Trace{"out false", "out false", "dropped", "dropped", "done false"});
}

TEST_CASE("runtime.flow: cancelDelay with a null reference") {
    Builder b;
    const size_t start = b.node("event/onStart");
    const size_t drop = b.node("flow/cancelDelay", {{"delay", B::lit(Type::Ref)}});
    b.connect(start, "out", drop);
    b.log(drop, "out", "out");
    Player p(b);
    CHECK(p.at({0.0}) == Trace{"out"});
}

TEST_CASE("runtime.flow: an operation of an unknown extension ends the flow; its outputs are type defaults") {
    json g = {{"types", {{{"signature", "int"}}}},
              {"declarations",
               {{{"op", "event/onStart"}},
                {{"op", "x/y"}, {"extension", "EXT_unknown"}, {"outputValueSockets", {{"n", {{"type", 0}}}}}},
                {{"op", "flow/sequence"}},
                {{"op", "debug/log"}}}},
              {"nodes",
               {{{"declaration", 0}, {"flows", {{"out", {{"node", 1}}}}}},
                {{"declaration", 2}, {"flows", {{"0", {{"node", 2}}}, {"1", {{"node", 4}}}}}},
                {{"declaration", 1}, {"flows", {{"out", {{"node", 3}}}}}},
                {{"declaration", 3}, {"configuration", {{"severity", {{"value", {0}}}}, {"message", {{"value", {"never"}}}}}}},
                {{"declaration", 3},
                 {"values", {{"n", {{"node", 2}, {"socket", "n"}}}}},
                 {"configuration", {{"severity", {{"value", {7}}}}, {"message", {{"value", {"{n}"}}}}}}}}}};
    const ParseResult r = parseGraph(g);
    REQUIRE_MESSAGE(r.graph != nullptr, joined(r.problems));
    Player p(r.graph);
    p.runtime.tick(0.0);
    const std::vector<LogLine> log = p.runtime.takeLog();
    REQUIRE(log.size() == 1);
    CHECK(log[0].text == "0");
    CHECK(log[0].severity == 7);
}

TEST_CASE("runtime.flow: debug/log text of every type") {
    Builder b;
    const size_t start = b.node("event/onStart");
    b.log(start, "out", "{{{b}}} {i} {f} {v} {m} {r} {i}",
          {{"b", B::lit(true)},
           {"i", B::lit(-3)},
           {"f", B::lit(0.1)},
           {"v", B::lit(Type::Float3, {1, 2.5, -0.5})},
           {"m", B::lit(Type::Float2x2, {1, 0, 0, 1})},
           {"r", B::lit(Type::Ref)}});
    Player p(b);
    CHECK(p.at({0.0}) == Trace{"{true} -3 0.1 [1, 2.5, -0.5] [1, 0, 0, 1] null -3"});
}

// --- variables and pointers -----------------------------------------------------------------------------------------

TEST_CASE("runtime.variables: set evaluates all values first; host access by name and index") {
    Builder b;
    const int x = b.variable(Type::Int, {1}, "x");
    const int y = b.variable(Type::Int, {2}, "y");
    const int z = b.variable(Type::Float2, nullptr, "x"); // a name can occur twice
    const size_t start = b.node("event/onStart");
    const size_t gx = b.get(x), gy = b.get(y);
    const size_t swap = b.node("variable/set", {{"0", B::from(gy)}, {"1", B::from(gx)}}, {{"variables", {0, 1}}});
    b.connect(start, "out", swap);
    Player p(b);
    CHECK(p.runtime.variable("x")->i == 1);
    p.runtime.tick(0.0);
    CHECK(p.runtime.variable("x")->i == 2);
    CHECK(p.runtime.variable("y")->i == 1);
    CHECK(p.runtime.variable(static_cast<uint32_t>(y))->i == 1);
    CHECK(std::isnan(p.runtime.variable(static_cast<uint32_t>(z))->f[1]));
    CHECK_FALSE(p.runtime.variable(3).has_value());
    CHECK_FALSE(p.runtime.variable("z").has_value());
}

TEST_CASE("runtime.variables: interpolate") {
    Builder b;
    const int v = b.variable(Type::Float, {0.0}, "v");
    const int q = b.variable(Type::Float4, {0, 0, 0, 1}, "q");
    const int e = b.event("go", {{"to", B::lit(0.0)}, {"d", B::lit(1.0)}, {"p1", B::lit(Type::Float2, {0, 0})}, {"p2", B::lit(Type::Float2, {1, 1})}});
    const size_t go = b.receive(e);
    const size_t setIt = on(b, "set");
    const size_t start = b.node("event/onStart");
    const size_t ip = b.node("variable/interpolate",
                             {{"value", B::from(go, "to")}, {"duration", B::from(go, "d")}, {"p1", B::from(go, "p1")}, {"p2", B::from(go, "p2")}},
                             {{"variable", v}, {"useSlerp", false}});
    b.connect(go, "out", ip);
    b.log(ip, "out", "out");
    b.log(ip, "err", "err");
    const size_t get = b.get(v);
    b.log(ip, "done", "done {v}", {{"v", B::from(get)}});
    b.connect(setIt, "out", b.set(v, B::lit(-1.0)));
    const double h = std::sqrt(0.5);
    const size_t slerp = b.node("variable/interpolate",
                                {{"value", B::lit(Type::Float4, {0, h, 0, h})}, {"duration", B::lit(2.0)}, {"p1", B::lit(Type::Float2, {0, 0})}, {"p2", B::lit(Type::Float2, {1, 1})}},
                                {{"variable", q}, {"useSlerp", true}});
    b.connect(start, "out", slerp);
    Player p(b);
    const auto run = [&](double to, double d, std::initializer_list<double> p1 = {0, 0}, std::initializer_list<double> p2 = {1, 1}) {
        p.send("go", {{"to", floatValue(to)}, {"d", floatValue(d)}, {"p1", floats(Type::Float2, p1)}, {"p2", floats(Type::Float2, p2)}});
    };
    const auto value = [&] { return p.runtime.variable("v")->f[0]; };
    run(10, 1);
    CHECK(p.at({0.0}) == Trace{"out"});
    CHECK(value() == 0.0);
    CHECK(p.at({0.5}).empty());
    CHECK(value() == doctest::Approx(5.0).epsilon(1e-12)); // p1 = (0,0), p2 = (1,1): y == x
    const std::array<double, 16> f = p.runtime.variable("q")->f; // 90 degrees about y, a quarter of the way
    CHECK(f[1] == doctest::Approx(std::sin(0.125 * 3.14159265358979323846 / 2)).epsilon(1e-12));
    CHECK(p.at({1.0}) == Trace{"done 10"});
    // Bad values: the running interpolation is not touched.
    run(0, 1);
    CHECK(p.at({1.0}) == Trace{"out"});
    run(5, -1);
    run(5, std::nan(""));
    run(5, 1, {-0.1, 0});
    run(5, 1, {0, 0}, {1.1, 0});
    run(5, 1, {0, std::numeric_limits<double>::infinity()});
    CHECK(p.at({1.5}) == Trace{"err", "err", "err", "err", "err"});
    CHECK(value() == doctest::Approx(5.0));
    // A new one replaces the old one, which never ends; it starts at the current value.
    run(7, 1);
    CHECK(p.at({1.5}) == Trace{"out"});
    CHECK(p.at({2.0}).empty());
    CHECK(value() == doctest::Approx(6.0));
    CHECK(p.at({2.5}) == Trace{"done 7"});
    // variable/set ends it without `done`.
    run(0, 1);
    p.runtime.tick(2.5);
    p.send("set");
    CHECK(p.at({3.0, 9.0}) == Trace{"out"});
    CHECK(value() == -1.0);
    // Duration 0: `done` in the same tick, with the target value; until then the variable keeps its value.
    run(3, 0);
    CHECK(p.at({9.0}) == Trace{"out", "done 3"});
    // Easing: cubic-bezier(0.42, 0, 1, 1) at 0.5, and an overshoot below the start value.
    run(0, 0);
    p.at({9.5});
    run(1, 1, {0.42, 0}, {1, 1});
    p.at({10.0, 10.5});
    CHECK(value() == doctest::Approx(0.3153568).epsilon(1e-6));
    run(0, 0);
    p.at({19.0});
    run(1, 1, {0.5, -1}, {0.5, 1});
    p.at({20.0, 20.2});
    CHECK(value() < 0.0);
}

TEST_CASE("runtime.pointers: get and set through the access, parameters, invalid values") {
    Builder b;
    const int e = b.event("go", {{"i", B::lit(0)}, {"to", B::lit(0.0)}});
    const size_t go = b.receive(e);
    const json config = {{"pointer", "/a/[i]/b"}, {"type", static_cast<int>(Type::Float)}};
    const size_t get = b.node("pointer/get", {{"i", B::from(go, "i")}}, config);
    const size_t wrong = b.node("pointer/get", {{"i", B::from(go, "i")}}, {{"pointer", "/a/[i]/b"}, {"type", static_cast<int>(Type::Int)}});
    const size_t nullRef = b.node("pointer/get", {{"r", B::lit(Type::Ref)}}, {{"pointer", "/a/{r}/b"}, {"type", static_cast<int>(Type::Float)}});
    const size_t seq = b.node("flow/sequence");
    const size_t set = b.node("pointer/set", {{"i", B::from(go, "i")}, {"value", B::from(go, "to")}}, config);
    b.connect(go, "out", seq);
    b.log(seq, "0", "{v} {ok} {w} {wok} {n}",
          {{"v", B::from(get)}, {"ok", B::from(get, "isValid")}, {"w", B::from(wrong)}, {"wok", B::from(wrong, "isValid")}, {"n", B::from(nullRef, "isValid")}});
    b.connect(seq, "1", set);
    b.log(set, "out", "out {v}", {{"v", B::from(get)}});
    b.log(set, "err", "err");
    Player p(b);
    p.access.values["/a/3/b"] = floatValue(1.5);
    p.access.values["/a/<0>/b"] = floatValue(1.5); // a null ref must not become index 0
    p.access.values["/a/-1/b"] = floatValue(1.5);  // nor -1 text
    const auto run = [&](int i) {
        p.send("go", {{"i", intValue(i)}, {"to", floatValue(4.0)}});
        return p.at({0.0});
    };
    CHECK(run(3) == Trace{"1.5 true 0 false false", "out 4"});
    CHECK(run(2) == Trace{"nan false 0 false false", "err"});
    CHECK(run(-1) == Trace{"nan false 0 false false", "err"});
}

// --- runtime.events -------------------------------------------------------------------------------------------------

TEST_CASE("runtime.events: JSON order, first tick values") {
    Builder b;
    const size_t tick2 = b.node("event/onTick");
    const size_t start = b.node("event/onStart"), start2 = b.node("event/onStart");
    const size_t tick = b.node("event/onTick");
    b.log(start2, "out", "start 2 {t}", {{"t", B::from(tick, "timeSinceStart")}});
    b.log(tick, "out", "tick 2 {a} {b}", {{"a", B::from(tick, "timeSinceStart")}, {"b", B::from(tick, "timeSinceLastTick")}});
    b.log(start, "out", "start 1");
    b.log(tick2, "out", "tick 1 {a} {b}", {{"a", B::from(tick2, "timeSinceStart")}, {"b", B::from(tick2, "timeSinceLastTick")}});
    Player p(b);
    CHECK(p.at({100.0}) == Trace{"start 1", "start 2 nan", "tick 1 0 nan", "tick 2 0 nan"});
    CHECK(p.at({100.25}) == Trace{"tick 1 0.25 0.25", "tick 2 0.25 0.25"});
    CHECK(p.at({101.0}) == Trace{"tick 1 1 0.75", "tick 2 1 0.75"});
}

TEST_CASE("runtime.events: all handlers of an event have its values before the first one runs") {
    Builder b;
    const int e = b.event("e", {{"n", B::lit(0)}});
    const size_t start = b.node("event/onStart"), start2 = b.node("event/onStart");
    const size_t tick = b.node("event/onTick"), tick2 = b.node("event/onTick");
    const size_t r = b.receive(e), r2 = b.receive(e);
    const auto same = [&](size_t x, size_t y) {
        return B::from(b.node("ref/eq", {{"a", B::from(x, "event")}, {"b", B::from(y, "event")}}));
    };
    const json starts = same(start, start2), ticks = same(tick, tick2), receivers = same(r, r2);
    b.log(start, "out", "start {s}", {{"s", starts}});
    b.log(tick, "out", "tick {s} {t}", {{"s", ticks}, {"t", B::from(tick2, "timeSinceStart")}});
    b.log(r, "out", "receive {s} {n}", {{"s", receivers}, {"n", B::from(r2, "n")}});
    Player p(b);
    p.send("e", {{"n", intValue(3)}});
    CHECK(p.at({5.0}) == Trace{"start true", "receive true 3", "tick true 0"});
}

TEST_CASE("runtime.events: a sent event runs after the handlers of the current one, in JSON order") {
    Builder b;
    const int e = b.event(nullptr, {{"n", B::lit(5)}});
    const size_t r2 = b.receive(e);
    const size_t start = b.node("event/onStart"), start2 = b.node("event/onStart");
    const size_t r1 = b.receive(e);
    const size_t send = b.send(e, {{"n", B::lit(7)}});
    b.connect(start, "out", send);
    b.log(send, "out", "sent, last {n}", {{"n", B::from(r1, "n")}});
    b.log(start2, "out", "start 2");
    b.log(r1, "out", "r1 {n}", {{"n", B::from(r1, "n")}});
    b.log(r2, "out", "r2 {n}", {{"n", B::from(r2, "n")}});
    Player p(b);
    CHECK(p.at({0.0}) == Trace{"sent, last 5", "start 2", "r2 7", "r1 7"});
    CHECK(p.runtime.takeEvents().empty()); // no id: internal
}

TEST_CASE("runtime.events: a host event with every type comes back") {
    const std::vector<std::pair<std::string, Value>> args{
        {"b", boolValue(true)},
        {"i", intValue(-7)},
        {"f", floatValue(0.1)},
        {"f2", floats(Type::Float2, {1, 2})},
        {"f3", floats(Type::Float3, {1, 2, 3})},
        {"f4", floats(Type::Float4, {1, 2, 3, 4})},
        {"m2", floats(Type::Float2x2, {1, 2, 3, 4})},
        {"m3", floats(Type::Float3x3, {1, 2, 3, 4, 5, 6, 7, 8, 9})},
        {"m4", floats(Type::Float4x4, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16})},
        {"r", refValue(Ref::Kind::Mesh, 9, 3)}, // a ref of another session stays what it is
    };
    Builder b;
    json values, echo;
    for (const auto& [id, v] : args) {
        values[id] = B::lit(v.type);
    }
    const int in = b.event("in", values), out = b.event("out", values);
    const size_t r = b.receive(in);
    for (const auto& [id, v] : args) {
        echo[id] = B::from(r, id.c_str());
    }
    const size_t send = b.send(out, echo);
    b.connect(r, "out", send);
    Player p(b);
    std::vector<EventArg> sent;
    for (const auto& [id, v] : args) {
        sent.push_back({id, v});
    }
    p.send("in", sent);
    p.send("nobody listens");
    p.runtime.tick(0.0);
    const std::vector<CustomEvent> back = p.runtime.takeEvents();
    REQUIRE(back.size() == 1);
    CHECK(back[0].id == "out");
    REQUIRE(back[0].args.size() == args.size());
    for (const EventArg& a : back[0].args) {
        CAPTURE(a.id);
        const auto it = std::find_if(args.begin(), args.end(), [&](const auto& x) { return x.first == a.id; });
        REQUIRE(it != args.end());
        CHECK(a.value.type == it->second.type);
        CHECK(a.value.b == it->second.b);
        CHECK(a.value.i == it->second.i);
        CHECK(a.value.ref == it->second.ref);
        CHECK(a.value.f == it->second.f);
    }
    CHECK(p.runtime.takeEvents().empty());
}

TEST_CASE("runtime.events: arguments the host does not send are reset to the initial value") {
    Builder b;
    const int e = b.event("e", {{"a", B::lit(1)}, {"b", B::lit(Type::Int)}});
    const size_t r = b.receive(e);
    b.log(r, "out", "{a} {b}", {{"a", B::from(r, "a")}, {"b", B::from(r, "b")}});
    Player p(b);
    p.send("e", {{"a", intValue(5)}});
    p.send("e", {{"b", intValue(6)}});
    p.send("e", {{"b", floatValue(6)}, {"c", intValue(1)}}); // another type, an unknown id
    CHECK(p.at({0.0}) == Trace{"5 0", "1 6", "1 0"});
}

TEST_CASE("runtime.events: stopPropagation") {
    for (const bool immediate : {false, true}) {
        CAPTURE(immediate);
        Builder b;
        const size_t a = b.node("event/onTick"), c = b.node("event/onTick");
        const size_t stop = b.node("event/stopPropagation", {{"stopImmediate", B::lit(immediate)}, {"event", B::from(a, "event")}});
        b.connect(a, "out", stop);
        b.log(stop, "out", "stop");
        b.log(c, "out", "second");
        Player p(b);
        const Trace expected = immediate ? Trace{"stop", "stop"} : Trace{"stop", "second", "stop", "second"};
        CHECK(p.at({0.0, 1.0}) == expected);
    }
    // The reference of another event (here onStart, over long ago) and null stop nothing.
    Builder b;
    const size_t start = b.node("event/onStart");
    const size_t a = b.node("event/onTick"), c = b.node("event/onTick");
    const size_t seq = b.node("flow/sequence");
    b.connect(a, "out", seq);
    const size_t s1 = b.node("event/stopPropagation", {{"stopImmediate", B::lit(true)}, {"event", B::from(start, "event")}});
    const size_t s2 = b.node("event/stopPropagation", {{"stopImmediate", B::lit(true)}, {"event", B::lit(Type::Ref)}});
    b.connect(seq, "0", s1).connect(seq, "1", s2);
    b.log(c, "out", "second");
    Player p(b);
    CHECK(p.at({0.0}) == Trace{"second"});
}

TEST_CASE("runtime.events: public events go to the other sessions, '_' ones do not") {
    const auto echo = [](const char* in, const char* out) {
        Builder b;
        const size_t r = b.receive(b.event(in));
        const size_t log = b.log(r, "out", std::string("got ") + in);
        b.connect(log, "out", b.send(b.event(out)));
        return b;
    };
    Player a(echo("ping", "pong")), c(echo("pong", "_private")), d(echo("_private", "x"));
    Runtime* const sessions[] = {&a.runtime, &c.runtime, &d.runtime};
    Trace trace;
    a.send("ping");
    for (int tick = 0; tick < 4; ++tick) {
        std::vector<std::vector<CustomEvent>> sent;
        for (Runtime* r : sessions) {
            r->tick(tick);
            for (const LogLine& l : r->takeLog()) {
                trace.push_back(l.text);
            }
            sent.push_back(r->takeEvents());
        }
        forwardPublicEvents(sessions, sent);
    }
    CHECK(trace == Trace{"got ping", "got pong"});
}

// --- runtime.time ---------------------------------------------------------------------------------------------------

TEST_CASE("runtime.time: delays run in due order; one long tick and many short ones give the same order") {
    // Three delays, one of which starts another one when it ends; the due times are no multiples of the tick.
    Builder b;
    const int again = b.event();
    const size_t start = b.node("event/onStart"), r = b.receive(again);
    const size_t seq = b.node("flow/sequence");
    b.connect(start, "out", seq);
    const auto delay = [&](const char* out, double d) {
        const size_t n = b.node("flow/setDelay", {{"duration", B::lit(d)}});
        b.connect(seq, out, n);
        return n;
    };
    const size_t d1 = delay("1", 3.01), d2 = delay("2", 1.01), d3 = delay("3", 2.005), d4 = delay("4", 1.01);
    const size_t loop = b.node("flow/setDelay", {{"duration", B::lit(0.7)}});
    b.connect(r, "out", loop);
    b.log(d1, "done", "3.01");
    const size_t l2 = b.log(d2, "done", "1.01 a");
    b.connect(l2, "out", b.send(again));
    b.log(d3, "done", "2.005");
    b.log(d4, "done", "1.01 b");
    const size_t l5 = b.log(loop, "done", "+0.7");
    b.connect(l5, "out", b.send(again));
    Trace expected{"1.01 a", "1.01 b", "+0.7", "2.005", "+0.7", "3.01"};
    for (double t = 1.01 + 3 * 0.7; t <= 10.0; t += 0.7) {
        expected.push_back("+0.7");
    }
    Player once(b);
    CHECK(once.at({0.0, 10.0}) == expected);
    Player many(b);
    for (int i = 0; i <= 600; ++i) {
        many.runtime.tick(i / 60.0);
    }
    CHECK(many.texts() == expected);
}

TEST_CASE("runtime.time: a zero delay ends in the same tick; bad times are ignored with one warning") {
    Builder b;
    const size_t tick = b.node("event/onTick");
    const size_t delay = b.node("flow/setDelay", {{"duration", B::lit(0.0)}});
    b.connect(tick, "out", delay);
    b.log(delay, "out", "out");
    b.log(delay, "done", "done {t}", {{"t", B::from(tick, "timeSinceStart")}});
    Player p(b);
    CHECK(p.at({5.0}) == Trace{"out", "done 0"});
    p.runtime.tick(4.0);
    p.runtime.tick(std::nan(""));
    p.runtime.tick(std::numeric_limits<double>::infinity());
    const std::vector<LogLine> log = p.runtime.takeLog();
    REQUIRE(log.size() == 1);
    CHECK(log[0].severity == kLogWarning);
    CHECK(p.at({6.0}) == Trace{"out", "done 1"});
    CHECK_FALSE(p.runtime.stopped());
}

// --- runtime.reuse --------------------------------------------------------------------------------------------------

TEST_CASE("runtime.reuse: values are computed again only after an operation that can change them") {
    Builder b;
    const int v = b.variable(Type::Float, {1.0}, "v");
    size_t value = b.get(v);
    for (int i = 0; i < 100; ++i) {
        value = b.node("math/neg", {{"a", B::from(value)}});
    }
    const size_t one = b.node("math/eq", {{"a", B::from(value)}, {"b", B::lit(1.0)}});
    const size_t tick = b.node("event/onTick");
    size_t last = tick;
    for (int i = 0; i < 10; ++i) { // the same condition ten times
        const size_t branch = b.node("flow/branch", {{"condition", B::from(one)}});
        b.connect(last, last == tick ? "out" : "true", branch);
        last = branch;
    }
    const size_t set = b.set(v, B::lit(2.0));
    b.connect(last, "true", set);
    const size_t after = b.node("flow/branch", {{"condition", B::from(one)}});
    b.connect(set, "out", after);
    b.log(after, "true", "old value");
    b.log(after, "false", "new value");
    Player p(b);
    CHECK(p.at({0.0}) == Trace{"new value"});
    CHECK(p.runtime.workOfLastTick() > 200); // the chain before and after variable/set
    CHECK(p.runtime.workOfLastTick() < 250);
}

// --- runtime.deterministic ------------------------------------------------------------------------------------------

TEST_CASE("runtime.deterministic: two runs with random nodes are equal, another seed differs") {
    Builder b;
    const int sum = b.variable(Type::Float, {0.0}, "sum");
    const int e = b.event("value", {{"v", B::lit(0.0)}});
    const size_t tick = b.node("event/onTick");
    const size_t random = b.node("math/random"), get = b.get(sum);
    const size_t add = b.node("math/add", {{"a", B::from(random)}, {"b", B::from(get)}});
    const size_t set = b.set(sum, B::from(add));
    const size_t gate = b.node("flow/multiGate", {}, {{"isRandom", true}, {"isLoop", true}});
    b.connect(tick, "out", set);
    b.connect(set, "out", gate);
    const size_t a = b.log(gate, "a", "a {r}", {{"r", B::from(random)}});
    b.connect(a, "out", b.send(e, {{"v", B::from(get)}}));
    b.log(gate, "b", "b");
    b.log(gate, "c", "c");
    const auto play = [&](uint64_t seed) {
        RuntimeLimits limits;
        limits.seed = seed;
        Player p(b, limits);
        for (int i = 0; i < 100; ++i) {
            p.runtime.tick(i / 60.0);
        }
        Trace t = p.texts();
        for (const CustomEvent& c : p.runtime.takeEvents()) {
            t.push_back(std::to_string(c.args.at(0).value.f[0]));
        }
        t.push_back(std::to_string(p.runtime.variable("sum")->f[0]));
        return t;
    };
    const Trace first = play(1);
    CHECK(first.size() > 100);
    CHECK(first == play(1));
    CHECK(first != play(2));
}

TEST_CASE("runtime.cvars: the limits") {
    eng::CVarRegistry& reg = eng::CVarRegistry::get();
    const RuntimeLimits def, l = runtimeLimitsFromCVars();
    CHECK(l.maxWorkPerTick == def.maxWorkPerTick);
    CHECK(l.maxEventsPerTick == 100000);
    CHECK(l.maxDelays == 65536);
    CHECK(l.maxAnimations == 1024);
    CHECK(l.maxVariableInterpolations == 4096);
    CHECK(l.maxPropertyInterpolations == 4096);
    CHECK(l.seed == 1);
    REQUIRE(reg.set("r.Interactivity.MaxActiveDelays", "7", eng::CVarSource::Console));
    CHECK(runtimeLimitsFromCVars().maxDelays == 7);
    REQUIRE(reg.set("r.Interactivity.MaxActiveDelays", "65536", eng::CVarSource::Console));
}

} // TEST_SUITE
