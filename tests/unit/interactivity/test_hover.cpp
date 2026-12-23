// Hover and select events (plan F16 Task 5): bubbling, a pointer at rest, skipped nodes, event/stopPropagation. The rays
// of the tests go down -Z at an x; node n of testModel() is a square there.
#include "RuntimeTestEnv.h"

#include "interactivity/Session.h"

#include <doctest/doctest.h>

using namespace eng::interactivity;
using namespace eng::interactivity::test;
namespace asset = eng::asset;
namespace scene = eng::scene;
using B = Builder;

namespace {

asset::Primitive square() { // [-1, 1]^2, facing +Z
    asset::Primitive p;
    p.vertexCount = 4;
    p.position = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}};
    p.indices = {0, 1, 2, 0, 2, 3};
    return p;
}

// Nodes: 0 (no mesh) -> 1 (x = 0) -> 2 (x = 10); 0 -> 3 (x = 20); 4 (x = 30), a root.
asset::ModelData testModel() {
    asset::ModelData m;
    m.meshes.resize(1);
    m.meshes[0].primitives.push_back(square());
    m.nodes.resize(5);
    m.nodes[0].children = {1, 3};
    m.nodes[1].children = {2};
    m.nodes[1].parent = m.nodes[3].parent = 0;
    m.nodes[2].parent = 1;
    m.nodes[2].translation = {10, 0, 0};
    m.nodes[3].translation = {20, 0, 0};
    m.nodes[4].translation = {30, 0, 0};
    for (size_t n = 1; n < 5; ++n) {
        m.nodes[n].mesh = 0;
    }
    m.scenes = {{"", {0, 4}}};
    m.defaultScene = 0;
    return m;
}

PointerRay ray(float x, int32_t controller = 0) {
    return {{{x, 0.5f, 7.0f}, {0, 0, -1}}, controller};
}

struct Scene {
    asset::ModelData model;
    std::unique_ptr<Session> session;
    double time = 0.0;

    Scene(asset::ModelData m, const Builder& b) : model(std::move(m)) {
        auto s = Session::create(model, -1, b.build(), RuntimeLimits{}, 1);
        REQUIRE(s.has_value());
        session = std::move(*s);
    }
    Runtime& runtime() { return session->runtime(); }
    Trace tick() {
        runtime().tick(time);
        time += 1.0;
        Trace t;
        for (LogLine& l : runtime().takeLog()) {
            t.push_back(std::move(l.text));
        }
        return t;
    }
    Trace hover(std::optional<PointerRay> pointer) {
        runtime().setPointer(pointer);
        return tick();
    }
    Trace select(const PointerRay& pointer) {
        runtime().select(pointer);
        return tick();
    }
};

size_t onNode(Builder& b, const char* op, int node) {
    return b.node(op, B::json::object(), {{"nodeIndex", node}});
}

// Every node logs its hover events as "in@<node> <hoveredNode> <controllerIndex>".
Builder hoverGraph(int nodes) {
    Builder b;
    for (int n = 0; n < nodes; ++n) {
        const std::string at = "@" + std::to_string(n) + " {n} {c}";
        const size_t in = onNode(b, "event/onHoverIn", n), out = onNode(b, "event/onHoverOut", n);
        b.log(in, "out", "in" + at, {{"n", B::from(in, "hoveredNode")}, {"c", B::from(in, "controllerIndex")}});
        b.log(out, "out", "out" + at, {{"n", B::from(out, "hoveredNode")}, {"c", B::from(out, "controllerIndex")}});
    }
    return b;
}

} // namespace

TEST_SUITE_BEGIN("interactivity.hover");

TEST_CASE("hover.transitions: the nodes that get an event") {
    Scene s(testModel(), hoverGraph(5));
    CHECK(s.tick() == Trace{});
    CHECK(s.hover(ray(0)) == Trace{"in@1 node 1 0", "in@0 node 1 0"});
    CHECK(s.runtime().hoveredNode() == 1u);
    CHECK(s.tick() == Trace{}); // still there
    CHECK(s.hover(ray(20)) == Trace{"out@1 node 1 0", "in@3 node 3 0"}); // to a sibling
    CHECK(s.hover(ray(0)) == Trace{"out@3 node 3 0", "in@1 node 1 0"});
    CHECK(s.hover(ray(10)) == Trace{"in@2 node 2 0"}); // to a child
    CHECK(s.hover(ray(0)) == Trace{"out@2 node 2 0"}); // to the parent
    CHECK(s.hover(ray(10)) == Trace{"in@2 node 2 0"});
    CHECK(s.hover(ray(30)) == Trace{"out@2 node 2 0", "out@1 node 2 0", "out@0 node 2 0", "in@4 node 4 0"}); // another tree
    CHECK(s.hover(ray(50)) == Trace{"out@4 node 4 0"}); // to nothing
    CHECK_FALSE(s.runtime().hoveredNode());
    CHECK(s.hover(ray(20)) == Trace{"in@3 node 3 0", "in@0 node 3 0"});
    CHECK(s.hover(std::nullopt) == Trace{"out@3 node 3 0", "out@0 node 3 0"}); // the pointer left
    CHECK_FALSE(s.runtime().hoveredNode());
}

TEST_CASE("hover.transitions: another controller shares no target with the old one") {
    Scene s(testModel(), hoverGraph(5));
    CHECK(s.hover(ray(0, 2)) == Trace{"in@1 node 1 2", "in@0 node 1 2"});
    CHECK(s.hover(ray(0, 5)) == Trace{"out@1 node 1 2", "out@0 node 1 2", "in@1 node 1 5", "in@0 node 1 5"});
    CHECK(s.hover(std::nullopt) == Trace{"out@1 node 1 5", "out@0 node 1 5"});
}

TEST_CASE("hover.stationary_pointer: a node that moves under the pointer") {
    asset::ModelData m = testModel();
    m.animations.resize(1);
    m.animations[0].samplers.resize(1);
    m.animations[0].samplers[0].input = {0.0f, 10.0f};
    m.animations[0].samplers[0].output = {30, 0, 0, 80, 0, 0}; // 5 per second
    m.animations[0].samplers[0].outputComponents = 3;
    m.animations[0].channels.push_back({0, 4, asset::AnimationChannel::Path::Translation, ""});
    Builder b = hoverGraph(5);
    const B::json animation = {{"type", static_cast<int>(Type::Ref)}, {"value", {"/animations/0"}}};
    const size_t start = b.node("event/onStart");
    b.connect(start, "out",
              b.node("animation/start", {{"animation", animation}, {"startTime", B::lit(0.0)}, {"endTime", B::lit(10.0)}, {"speed", B::lit(1.0)}}));
    Scene s(std::move(m), b);
    CHECK(s.hover(ray(40.5f)) == Trace{});       // x = 30
    CHECK(s.tick() == Trace{});                  // 35
    CHECK(s.tick() == Trace{"in@4 node 4 0"});   // 40
    CHECK(s.tick() == Trace{"out@4 node 4 0"});  // 45
}

TEST_CASE("hover.stationary_pointer: hoverable changes under the pointer") {
    Builder b = hoverGraph(5);
    for (const bool on : {false, true}) {
        const size_t receive = b.receive(b.event(on ? "on" : "off"));
        b.connect(receive, "out",
                  b.node("pointer/set", {{"value", B::lit(on)}},
                         {{"pointer", "/nodes/1/extensions/KHR_node_hoverability/hoverable"}, {"type", static_cast<int>(Type::Bool)}}));
    }
    Scene s(testModel(), b);
    CHECK(s.hover(ray(10)) == Trace{"in@2 node 2 0", "in@1 node 2 0", "in@0 node 2 0"});
    s.runtime().send({"off", {}}); // of the parent: inherited
    CHECK(s.tick() == Trace{"out@2 node 2 0", "out@1 node 2 0", "out@0 node 2 0"});
    CHECK(s.tick() == Trace{});
    s.runtime().send({"on", {}});
    CHECK(s.tick() == Trace{"in@2 node 2 0", "in@1 node 2 0", "in@0 node 2 0"});
}

TEST_CASE("hover.skip: the ray passes through a node that is not hoverable, and select is independent") {
    asset::ModelData m = testModel();
    m.nodes[4].translation = {0, 0, 3}; // in front of node 1
    m.nodes[4].hoverable = false;
    Builder b = hoverGraph(5);
    for (int n = 0; n < 5; ++n) {
        const size_t select = onNode(b, "event/onSelect", n);
        b.log(select, "out", "select@" + std::to_string(n) + " {n}", {{"n", B::from(select, "selectedNode")}});
    }
    Scene s(m, b);
    CHECK(s.hover(ray(0)) == Trace{"in@1 node 1 0", "in@0 node 1 0"});
    CHECK(s.select(ray(0)) == Trace{"select@4 node 4"});
    CHECK(s.session->pick(ray(0).ray, HitFilter::Hover)->node == 1);
    CHECK(s.session->pick(ray(0).ray, HitFilter::Select)->node == 4);
    CHECK(s.session->pick(ray(0).ray, std::nullopt)->node == 4);

    m.nodes[4].hoverable = true;
    m.nodes[4].selectable = false;
    Scene t(m, b);
    CHECK(t.hover(ray(0)) == Trace{"in@4 node 4 0"});
    CHECK(t.select(ray(0)) == Trace{"select@1 node 1", "select@0 node 1"});
}

TEST_CASE("hover.off: no hit test without hover nodes or hover reports") {
    MapAccess access;
    int tests = 0;
    const auto test = [&](const scene::Ray&, HitFilter) {
        ++tests;
        return std::optional(scene::Hit{3, 0, 0, 1.0, {}});
    };
    Builder none;
    none.node("event/onTick");
    Runtime plain(none.build(), access, RuntimeLimits{}, 1);
    plain.setHitTest(test);
    plain.setPointer(ray(0));
    plain.select(ray(0));
    plain.tick(0.0);
    CHECK(tests == 0);
    CHECK_FALSE(plain.hoveredNode());
    plain.setHoverReports(true);
    plain.tick(1.0);
    CHECK(tests == 1);
    CHECK(plain.hoveredNode() == 3u);
}

TEST_CASE("hover.off: nothing is hit without a hit test") {
    Player p(hoverGraph(2));
    p.runtime.setPointer(ray(0));
    CHECK(p.at({0.0, 1.0}) == Trace{});
}

TEST_CASE("select: outputs before and after the first event") {
    Builder b;
    const size_t select = onNode(b, "event/onSelect", 0), in = onNode(b, "event/onHoverIn", 0);
    const std::string outputs = "{n} {c} {p} {o}";
    const B::json sockets = {{"n", B::from(select, "selectedNode")}, {"c", B::from(select, "controllerIndex")},
                             {"p", B::from(select, "selectionPoint")}, {"o", B::from(select, "selectionRayOrigin")}};
    const size_t start = b.node("event/onStart");
    const size_t first = b.log(start, "out", outputs + " {e}", [&] {
        B::json v = sockets;
        v["e"] = B::from(select, "event");
        return v;
    }());
    b.log(first, "out", "{n} {c} {e}", {{"n", B::from(in, "hoveredNode")}, {"c", B::from(in, "controllerIndex")}, {"e", B::from(in, "event")}});
    b.log(select, "out", outputs, sockets);
    Scene s(testModel(), b);
    CHECK(s.tick() == Trace{"null -1 [nan, nan, nan] [nan, nan, nan] null", "null -1 null"});
    PointerRay p = ray(10.5f, 3);
    CHECK(s.select(p) == Trace{"node 2 3 [10.5, 0.5, 0] [10.5, 0.5, 7]"});
    CHECK(s.tick() == Trace{}); // one gesture, one event
    CHECK(s.select(ray(50)) == Trace{});
    s.runtime().select(ray(0));
    s.runtime().select(ray(20));
    CHECK(s.tick() == Trace{"node 1 0 [0, 0.5, 0] [0, 0.5, 7]", "node 3 0 [20, 0.5, 0] [20, 0.5, 7]"});
}

TEST_CASE("select: event/stopPropagation") {
    for (const bool immediate : {false, true}) {
        CAPTURE(immediate);
        Builder b;
        std::vector<size_t> handlers;
        for (const int n : {0, 1, 1, 2}) {
            handlers.push_back(onNode(b, "event/onSelect", n));
        }
        b.log(handlers[0], "out", "root");
        const size_t first = b.log(handlers[1], "out", "first");
        b.connect(first, "out", b.node("event/stopPropagation", {{"stopImmediate", B::lit(immediate)}, {"event", B::from(handlers[1], "event")}}));
        // Not the event of the running handler: no effect.
        const size_t second = b.log(handlers[2], "out", "second");
        const size_t child = b.log(handlers[3], "out", "child");
        b.connect(child, "out", b.node("event/stopPropagation", {{"stopImmediate", B::lit(true)}, {"event", B::from(handlers[0], "event")}}));
        (void)second;
        Scene s(testModel(), b);
        const Trace expected = immediate ? Trace{"child", "first"} : Trace{"child", "first", "second"};
        CHECK(s.select(ray(10)) == expected);
        CHECK(s.select(ray(10)) == expected); // the reference of the first event is stale now
        CHECK(s.select(ray(20)) == Trace{"root"});
    }
}

TEST_CASE("select: all handlers of a node see the same event") {
    Builder b;
    const size_t a = onNode(b, "event/onSelect", 4), c = onNode(b, "event/onSelect", 4);
    b.log(a, "out", "{same} {n}",
          {{"same", B::from(b.node("ref/eq", {{"a", B::from(a, "event")}, {"b", B::from(c, "event")}}))}, {"n", B::from(c, "selectedNode")}});
    Scene s(testModel(), b);
    CHECK(s.select(ray(30)) == Trace{"true node 4"});
}

TEST_CASE("select: an index that the asset does not have never runs") {
    Builder b;
    for (const int n : {-1, 5, 2147483647}) {
        b.log(onNode(b, "event/onSelect", n), "out", "ran");
    }
    b.log(b.node("event/onSelect"), "out", "ran");
    Scene s(testModel(), b);
    CHECK(s.select(ray(0)) == Trace{});
}

TEST_CASE("select: order in a tick") {
    Builder b = hoverGraph(5);
    b.log(b.receive(b.event("host")), "out", "host");
    b.log(b.node("event/onTick"), "out", "tick");
    b.log(onNode(b, "event/onSelect", 4), "out", "select");
    Scene s(testModel(), b);
    s.runtime().select(ray(30));
    s.runtime().setPointer(ray(30));
    s.runtime().send({"host", {}});
    CHECK(s.tick() == Trace{"host", "in@4 node 4 0", "select", "tick"});
}

TEST_CASE("select: a graph that never ends is stopped") {
    Builder b;
    const size_t select = onNode(b, "event/onSelect", 4);
    b.connect(select, "out", b.node("flow/while", {{"condition", B::lit(true)}}));
    Scene s(testModel(), b);
    s.runtime().select(ray(30));
    const Trace log = s.select(ray(30));
    CHECK(s.runtime().stopped());
    CHECK(log.size() == 1);
    CHECK(s.hover(ray(0)) == Trace{});
}

TEST_CASE("eventPath: deep chains") {
    constexpr uint32_t n = 200000;
    const ParentOf parent = [](uint32_t i) { return i ? std::optional(i - 1) : std::nullopt; };
    CHECK(eventPath(n, std::nullopt, parent).size() == n + 1);
    CHECK(eventPath(n, n - 1, parent) == std::vector<uint32_t>{n});
    CHECK(eventPath(n - 1, n, parent).empty());
    CHECK(eventPath(7, 7, parent).empty());
}

TEST_SUITE_END();
