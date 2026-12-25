// Animation control (plan F16 Task 4): the effective time, the animation state and the animation/* operations.
#include "RuntimeTestEnv.h"

#include "asset/GltfLoader.h"
#include "interactivity/ObjectModel.h"

#include <doctest/doctest.h>

#include <cstring>

using namespace eng::interactivity;
using namespace eng::interactivity::test;
namespace asset = eng::asset;
namespace scene = eng::scene;
using B = Builder;

namespace {

// Animation 0: x of node 0 is the time, keys at 0 and 2 s. Animation 1: y of node 1, one key at 0 (length 0).
// Animation 2 has no channel. Animation 3: the weights of node 2, whose mesh node 3 draws too.
asset::ModelData testModel() {
    using Path = asset::AnimationChannel::Path;
    asset::ModelData m;
    m.nodes.resize(4);
    m.meshes.resize(1);
    m.meshes[0].primitives.resize(1);
    m.meshes[0].primitives[0].targets.resize(1); // no default weights
    m.nodes[2].mesh = m.nodes[3].mesh = 0;
    m.animations.resize(4);
    const auto animation = [&](size_t a, int node, Path path, std::vector<float> input, std::vector<float> output) {
        m.animations[a].samplers.resize(1);
        m.animations[a].samplers[0].input = std::move(input);
        m.animations[a].samplers[0].output = std::move(output);
        m.animations[a].channels.push_back({0, node, path, ""});
    };
    animation(0, 0, Path::Translation, {0, 2}, {0, 0, 0, 2, 0, 0});
    animation(1, 1, Path::Translation, {0}, {0, 7, 0});
    animation(3, 2, Path::Weights, {0, 1}, {0, 1});
    return m;
}

// Events: start(animation, from, to, speed), stopAt(time), stop. One start node and one stopAt node; the log is the trace.
struct AnimationPlayer {
    asset::ModelData data = testModel();
    ObjectModel model{data, 1};
    std::unique_ptr<Runtime> runtime;

    explicit AnimationPlayer(const RuntimeLimits& limits = {}) {
        Builder b;
        const int go = b.event("start", {{"a", B::lit(Type::Ref)}, {"from", B::lit(0.0)}, {"to", B::lit(0.0)}, {"speed", B::lit(1.0)}});
        const int at = b.event("stopAt", {{"a", B::lit(Type::Ref)}, {"t", B::lit(0.0)}});
        const int end = b.event("stop", {{"a", B::lit(Type::Ref)}});
        const size_t rGo = b.receive(go), rAt = b.receive(at), rEnd = b.receive(end);
        const size_t start = b.node("animation/start", {{"animation", B::from(rGo, "a")}, {"startTime", B::from(rGo, "from")}, {"endTime", B::from(rGo, "to")}, {"speed", B::from(rGo, "speed")}});
        const size_t stopAt = b.node("animation/stopAt", {{"animation", B::from(rAt, "a")}, {"stopTime", B::from(rAt, "t")}});
        const size_t stop = b.node("animation/stop", {{"animation", B::from(rEnd, "a")}});
        b.connect(rGo, "out", start).connect(rAt, "out", stopAt).connect(rEnd, "out", stop);
        // A pointer/get right after the start sees the animation at its start time.
        const size_t x = b.node("pointer/get", {}, {{"pointer", "/nodes/0/translation"}, {"type", static_cast<int>(Type::Float3)}});
        b.log(start, "out", "start {x}", {{"x", B::from(x)}});
        b.log(start, "err", "start err");
        b.log(start, "done", "done");
        b.log(stopAt, "out", "stopAt");
        b.log(stopAt, "err", "stopAt err");
        b.log(stopAt, "done", "stopped");
        b.log(stop, "out", "stop");
        b.log(stop, "err", "stop err");
        runtime = std::make_unique<Runtime>(b.build(), model, limits, 1);
    }
    void start(uint32_t a, double from, double to, double speed = 1.0) {
        runtime->send({"start", {{"a", refValue(Ref::Kind::Animation, 1, a)}, {"from", floatValue(from)}, {"to", floatValue(to)}, {"speed", floatValue(speed)}}});
    }
    void stopAt(uint32_t a, double t) { runtime->send({"stopAt", {{"a", refValue(Ref::Kind::Animation, 1, a)}, {"t", floatValue(t)}}}); }
    void stop(uint32_t a) { runtime->send({"stop", {{"a", refValue(Ref::Kind::Animation, 1, a)}}}); }
    Trace at(double time) {
        runtime->tick(time);
        Trace t;
        for (const LogLine& l : runtime->takeLog()) {
            t.push_back(l.text);
        }
        return t;
    }
    double x() const { return model.pose().nodes[0].translation[0]; }
    AnimationControl& control() { return *model.animations(); }
};

} // namespace

TEST_SUITE("interactivity.animation") {

TEST_CASE("animation.time: the effective time") {
    for (const double T : {2.0, 0.7}) {
        CAPTURE(T);
        CHECK(effectiveTime(-1.25 * T, T) == doctest::Approx(0.75 * T).epsilon(1e-12));
        CHECK(effectiveTime(-T, T) == 0.0);
        CHECK(effectiveTime(-0.25 * T, T) == doctest::Approx(0.75 * T).epsilon(1e-12));
        CHECK(effectiveTime(0.0, T) == 0.0);
        CHECK(effectiveTime(0.5 * T, T) == 0.5 * T);
        CHECK(effectiveTime(T, T) == T);
        CHECK(effectiveTime(1.25 * T, T) == doctest::Approx(0.25 * T).epsilon(1e-12));
        CHECK(effectiveTime(2 * T, T) == T);
    }
    for (const double r : {-1.0, 0.0, 3.0}) {
        CHECK(effectiveTime(r, 0.0) == 0.0);
    }
    for (const double r : {1e300, -1e300}) { // stays in range where the iteration number overflows
        const double t = effectiveTime(r, 1e-30);
        CHECK((t >= 0.0 && t <= 1e-30));
    }
}

TEST_CASE("animation.play: forward, the end, the state") {
    AnimationPlayer p;
    CHECK(p.control().maxTime(0) == 2.0);
    p.start(0, 0.5, 2.0);
    CHECK(p.at(0.0) == Trace{"start [0.5, 0, 0]"});
    CHECK(p.control().playing(0));
    CHECK(p.at(1.0).empty());
    CHECK(p.x() == 1.5);
    CHECK(p.at(3.0) == Trace{"done"});
    CHECK(p.x() == 2.0);
    CHECK_FALSE(p.control().playing(0));
    CHECK(p.control().playhead(0) == 2.0);
    CHECK(p.control().virtualPlayhead(0) == 2.0);
    CHECK(p.at(9.0).empty());
    // Two rounds at double speed.
    p.start(0, 0.0, 4.0, 2.0);
    CHECK(p.at(10.0) == Trace{"start [0, 0, 0]"});
    CHECK(p.at(11.5).empty());
    CHECK(p.x() == 1.0);
    CHECK(p.control().virtualPlayhead(0) == 3.0);
    CHECK(p.control().playhead(0) == 1.0);
    CHECK(p.at(12.0) == Trace{"done"});
    CHECK(p.x() == 2.0);
}

TEST_CASE("animation.play: reverse, endless, without length") {
    AnimationPlayer p;
    p.start(0, 2.0, 0.0);
    CHECK(p.at(0.0) == Trace{"start [2, 0, 0]"});
    p.at(0.5);
    CHECK(p.x() == 1.5);
    CHECK(p.at(2.0) == Trace{"done"});
    CHECK(p.x() == 0.0);
    p.start(0, 0.0, -std::numeric_limits<double>::infinity());
    CHECK(p.at(2.0) == Trace{"start [0, 0, 0]"});
    CHECK(p.at(1002.5).empty());
    CHECK(p.x() == 1.5); // -1000.5 -> 1.5
    CHECK(p.control().playing(0));
    // start == end: one update, `done` in the same tick. An animation with one key has the length 0.
    p.start(0, 1.25, 1.25);
    CHECK(p.at(1002.5) == Trace{"start [1.25, 0, 0]", "done"});
    p.start(1, 0.0, 1.0);
    CHECK(p.at(1003.0) == Trace{"start [1.25, 0, 0]"});
    CHECK(p.model.pose().nodes[1].translation[1] == 7.0f);
    CHECK(p.at(1004.0) == Trace{"done"});
}

TEST_CASE("animation.play: a restart and a stop drop `done`; the values stay") {
    AnimationPlayer p;
    p.start(0, 0.0, 1.0);
    p.at(0.0);
    p.start(0, 1.0, 2.0);
    CHECK(p.at(0.5) == Trace{"start [1, 0, 0]"});
    CHECK(p.at(1.25).empty());
    CHECK(p.x() == 1.75);
    p.stop(0);
    CHECK(p.at(1.25) == Trace{"stop"});
    CHECK(p.at(5.0).empty());
    CHECK(p.x() == 1.75);
    CHECK(p.control().playhead(0) == 1.75);
    p.stop(0); // not playing: no error
    CHECK(p.at(5.0) == Trace{"stop"});
}

TEST_CASE("animation.stopAt: later, now, earlier, outside the played range") {
    AnimationPlayer p;
    p.start(0, 0.5, 2.0);
    p.at(0.0);
    p.stopAt(0, 1.5);
    CHECK(p.at(0.5) == Trace{"stopAt"});
    CHECK(p.at(1.25) == Trace{"stopped"}); // reached at 1.0
    CHECK(p.x() == 1.5);
    CHECK_FALSE(p.control().playing(0));

    p.start(0, 0.0, 2.0);
    p.at(2.0);
    p.stopAt(0, 1.0); // the current time
    CHECK(p.at(3.0) == Trace{"stopAt", "stopped"});
    CHECK(p.x() == 1.0);

    p.start(0, 0.0, 2.0);
    p.at(4.0);
    p.stopAt(0, 0.25); // already passed: back to it
    CHECK(p.at(5.0) == Trace{"stopAt", "stopped"});
    CHECK(p.x() == 0.25);

    // Before the start time, after or at the end time: the animation ends as if there was no stop.
    double t = 10.0;
    for (const double stop : {0.0, 2.0, 5.0}) {
        CAPTURE(stop);
        p.start(0, 0.5, 2.0);
        p.at(t);
        p.stopAt(0, 1.0);
        p.stopAt(0, stop); // replaces the first one
        CHECK(p.at(t + 0.25) == Trace{"stopAt", "stopAt"});
        CHECK(p.at(t + 2.0) == Trace{"done"});
        CHECK(p.x() == 2.0);
        t += 10.0;
    }
    p.start(0, 2.0, 0.0); // reverse
    p.at(t);
    p.stopAt(0, 0.5);
    CHECK(p.at(t + 1.75) == Trace{"stopAt", "stopped"});
    CHECK(p.x() == 0.5);
    p.stopAt(0, 1.0); // not playing: no error, no `done`
    CHECK(p.at(t + 9.0) == Trace{"stopAt"});
}

TEST_CASE("animation.err: bad inputs") {
    constexpr double inf = std::numeric_limits<double>::infinity(), nan = std::numeric_limits<double>::quiet_NaN();
    RuntimeLimits limits;
    limits.maxAnimations = 1;
    AnimationPlayer p(limits);
    p.start(0, nan, 1.0);
    p.start(0, inf, 1.0);
    p.start(0, 0.0, nan);
    p.start(0, 0.0, 1.0, 0.0);
    p.start(0, 0.0, 1.0, -1.0);
    p.start(0, 0.0, 1.0, inf);
    p.start(0, 0.0, 1.0, nan);
    p.start(9, 0.0, 1.0);
    p.start(2, 0.0, 1.0); // no channel
    CHECK(p.at(0.0) == Trace(9, "start err"));
    CHECK(std::isnan(p.control().playhead(2)));
    CHECK(std::isnan(p.control().minTime(2)));
    p.stopAt(0, nan);
    p.stopAt(9, 0.0);
    p.stop(9);
    CHECK(p.at(0.0) == Trace{"stopAt err", "stopAt err", "stop err"});
    p.runtime->send({"stop", {}});                                                    // null
    p.runtime->send({"stop", {{"a", refValue(Ref::Kind::Animation, 2, 0)}}});         // another session
    p.runtime->send({"stop", {{"a", refValue(Ref::Kind::Node, 1, 0)}}});              // another kind
    CHECK(p.at(0.0) == Trace{"stop err", "stop err", "stop err"});
    p.start(0, 0.0, 1.0);
    p.start(1, 0.0, 1.0); // over the limit
    CHECK(p.at(0.0) == Trace{"start [0, 0, 0]", "start err"});
}

TEST_CASE("animation.weights: a weights channel animates its node only") {
    AnimationPlayer p;
    p.start(3, 0.0, 1.0);
    p.at(0.0);
    p.at(0.5);
    REQUIRE(p.model.pose().nodes[2].weights.size() == 1);
    CHECK(p.model.pose().nodes[2].weights[0] == 0.5f);
    CHECK(p.model.pose().nodes[3].weights.empty());
    CHECK(p.model.pose().meshWeights[0].empty());
}

TEST_CASE("animation.order: started at the end of a delay inside a long tick") {
    // onStart -> 1 s delay -> start (0 .. 2). One tick to 1.5 s: the animation has played for 0.5 s.
    const asset::ModelData data = testModel();
    Builder b;
    const size_t start = b.node("event/onStart");
    const size_t delay = b.node("flow/setDelay", {{"duration", B::lit(1.0)}});
    const size_t node = b.node("pointer/get", {}, {{"pointer", "/animations/0"}, {"type", static_cast<int>(Type::Ref)}});
    const size_t play = b.node("animation/start", {{"animation", B::from(node)}, {"startTime", B::lit(0.0)}, {"endTime", B::lit(2.0)}, {"speed", B::lit(1.0)}});
    b.connect(start, "out", delay).connect(delay, "done", play);
    b.log(play, "done", "done");
    ObjectModel model(data, 1);
    Runtime runtime(b.build(), model, RuntimeLimits{}, 1);
    runtime.tick(0.0);
    runtime.tick(1.5);
    CHECK(model.pose().nodes[0].translation[0] == 0.5f);
    runtime.tick(3.0);
    CHECK(model.pose().nodes[0].translation[0] == 2.0f);
    CHECK(runtime.takeLog().size() == 1);
}

TEST_CASE("animation.hostile: work of on-demand updates counts") {
    // while (true) { animation/start; pointer/get } applies an animation of 1000 channels each round.
    asset::ModelData data = testModel();
    for (int i = 0; i < 999; ++i) {
        data.animations[0].channels.push_back(data.animations[0].channels[0]);
    }
    Builder b;
    const int v = b.variable(Type::Float3);
    const size_t start = b.node("event/onStart");
    const size_t loop = b.node("flow/while", {{"condition", B::lit(true)}});
    const size_t ref = b.node("pointer/get", {}, {{"pointer", "/animations/0"}, {"type", static_cast<int>(Type::Ref)}});
    const size_t play = b.node("animation/start", {{"animation", B::from(ref)}, {"startTime", B::lit(0.0)}, {"endTime", B::lit(2.0)}, {"speed", B::lit(1.0)}});
    b.connect(start, "out", loop).connect(loop, "loopBody", play);
    const size_t x = b.node("pointer/get", {}, {{"pointer", "/nodes/0/translation"}, {"type", static_cast<int>(Type::Float3)}});
    b.connect(play, "out", b.set(v, B::from(x)));
    ObjectModel model(data, 1);
    RuntimeLimits limits;
    limits.maxWorkPerTick = 200'000;
    Runtime runtime(b.build(), model, limits, 1);
    runtime.tick(0.0);
    CHECK(runtime.stopped());
    CHECK(model.animations()->changes() < 201);
    CHECK_FALSE(model.animations()->playing(0));
}

TEST_CASE("animation.identical: applyAnimationAt equals applyAnimations without a loop") {
    const std::filesystem::path root = u8path(ENG_TEST_REPO);
    size_t animations = 0;
    for (const nlohmann::json& entry : readJson(root / "tests/golden/f04/anim_subset.json").at("models")) {
        const std::string file = entry.at("file");
        CAPTURE(file);
        const auto model = asset::loadGltf(root / u8path(file), {}, nullptr);
        REQUIRE_MESSAGE(model.has_value(), (model ? std::string() : model.error().message));
        const scene::ChannelTargets targets = scene::channelTargets(*model);
        for (uint32_t a = 0; a < model->animations.size(); ++a) {
            ++animations;
            const double duration = scene::animationDuration(model->animations[a]);
            for (const double part : {0.0, 0.21, 0.5, 0.87, 1.0}) {
                scene::Pose one = scene::restPose(*model), two = one;
                scene::applyAnimationAt(*model, targets, a, part * duration, one);
                scene::applyAnimations(*model, targets, std::span(&a, 1), part * duration, false, two);
                const auto equal = [](std::span<const float> x, std::span<const float> y) {
                    return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), x.size_bytes()) == 0);
                };
                bool same = one.visible == two.visible;
                for (size_t n = 0; n < one.nodes.size(); ++n) {
                    same = same && equal(one.nodes[n].translation, two.nodes[n].translation) &&
                           equal(one.nodes[n].rotation, two.nodes[n].rotation) && equal(one.nodes[n].scale, two.nodes[n].scale) &&
                           equal(one.nodes[n].weights, two.nodes[n].weights);
                }
                for (size_t m = 0; m < one.meshWeights.size(); ++m) {
                    same = same && equal(one.meshWeights[m], two.meshWeights[m]);
                }
                for (const scene::PointerTarget& t : targets[a]) { // materials, lights, cameras
                    if (t.kind != scene::PointerTarget::Kind::Unsupported) {
                        same = same && equal(scene::poseValues(one, t), scene::poseValues(two, t));
                    }
                }
                CHECK_MESSAGE(same, "animation " << a << " at " << part * duration);
            }
        }
    }
    CHECK(animations > 20);
}

} // TEST_SUITE
