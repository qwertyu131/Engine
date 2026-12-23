// Behaviour graphs through the renderer facade (plan F16 Task 6). Offscreen 384 x 384, magenta r.Background=Color.
//
//   renderer_interactivity_tests --backend=vulkan|d3d11 [doctest options]   (ctest unit.renderer.interactivity.<backend>)
//
// The assets are tests/assets/f16 (scripts/make_f16_assets.py). Its own process (cvars at Console).
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "../common/CrashReport.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

using namespace facade_test;

namespace {

std::filesystem::path f16(const char* name) {
    return u8(ENG_TEST_ASSET_DIR) / "f16" / name;
}

eng::PickRay down(float x, float y) { // onto the quads, along -Z
    return {{x, y, 5.0f}, {0.0f, 0.0f, -1.0f}};
}

void start(Fixture& f) {
    const auto r = f.r->startInteractivity(f.scene);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
}

void tick(Fixture& f, std::initializer_list<double> times) {
    for (const double t : times) {
        REQUIRE(f.r->tickInteractivity(t).has_value());
    }
}

eng::GraphValue variable(const Fixture& f, const char* name, eng::SceneHandle scene) {
    const auto v = f.r->graphVariable(scene, name);
    REQUIRE_MESSAGE(v.has_value(), name);
    return *v;
}
eng::GraphValue variable(const Fixture& f, const char* name) {
    return variable(f, name, f.scene);
}

eng::GraphEvent reset(double amount) {
    eng::GraphValue v;
    v.type = eng::GraphType::Float;
    v.f[0] = amount;
    return {"reset", {{"amount", v}}};
}

float nodeX(const Fixture& f, uint32_t node) { // at the last frame
    const auto m = f.r->nodeWorldMatrix(f.scene, node);
    REQUIRE(m.has_value());
    return (*m)[12];
}

template <class T> void checkError(const eng::Result<T>& r, const char* text) {
    CAPTURE(text);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 2);
    CHECK_MESSAGE(r.error().message.find(text) != std::string::npos, r.error().message);
}

} // namespace

int main(int argc, char** argv) {
    eng::test::installCrashReport();
    std::vector<char*> args;
    std::string backend;
    for (int i = 0; i < argc; ++i) {
        if (std::strncmp(argv[i], "--backend=", 10) == 0) {
            backend = argv[i] + 10;
        } else {
            args.push_back(argv[i]);
        }
    }
    if (backend != "vulkan" && backend != "d3d11") {
        std::printf("usage: renderer_interactivity_tests --backend=vulkan|d3d11 [doctest options]\n");
        return 2;
    }
    g_desc.backend = backend == "vulkan" ? eng::rhi::Backend::Vulkan : eng::rhi::Backend::D3D11;
    g_desc.shaderDir = u8(ENG_TEST_SHADER_LIB_DIR);
    g_desc.assetDir = u8(ENG_TEST_ASSET_DIR);
    {
        auto r = eng::Renderer::create(g_desc);
        if (!r) {
            if (r.error().exitCode == 3) {
                std::printf("SKIP: backend %s not available: %s\n", backend.c_str(), r.error().message.c_str());
                return 77;
            }
            std::printf("FAIL: backend %s: exit %d: %s\n", backend.c_str(), r.error().exitCode, r.error().message.c_str());
            return 1;
        }
    }
    doctest::Context ctx(static_cast<int>(args.size()), args.data());
    return ctx.run();
}

TEST_SUITE("interactivity.facade") {

TEST_CASE("start, tick, events, variables, log, active camera") {
    Fixture f = open(f16("facade.gltf"));
    CHECK(f.r->hasInteractivity(f.scene));
    const std::vector<eng::NodeInfo> nodes = f.r->nodes(f.scene);
    CHECK((nodes.at(0).hoverable && nodes.at(0).selectable));
    CHECK_FALSE((nodes.at(1).hoverable || nodes.at(1).selectable));
    start(f);
    tick(f, {10.0}); // the first time is the start time
    CHECK_FALSE(variable(f, "late").b);

    REQUIRE(f.r->sendGraphEvent(f.scene, reset(1.5)).has_value());
    CHECK(f.r->takeGraphEvents(f.scene).empty()); // delivered in the next tick
    tick(f, {10.25});
    CHECK(variable(f, "total").type == eng::GraphType::Float);
    CHECK(variable(f, "total").f[0] == 1.5);
    CHECK(variable(f, "opened").i == 1); // the graph receives its own event
    CHECK(variable(f, "hidden").i == 1);
    const std::vector<eng::GraphEvent> events = f.r->takeGraphEvents(f.scene);
    REQUIRE(events.size() == 2);
    CHECK(events[0].id == "opened");
    REQUIRE(events[0].args.size() == 1);
    CHECK(events[0].args[0].id == "amount");
    CHECK(events[0].args[0].value.f[0] == 1.5);
    CHECK(events[1].id == "_hidden");
    CHECK(f.r->takeGraphEvents(f.scene).empty());
    const std::vector<eng::GraphLog> log = f.r->takeGraphLog(f.scene);
    REQUIRE(log.size() == 1);
    CHECK(log[0].severity == 1);
    CHECK(log[0].text == "reset 1.5");

    tick(f, {10.5}); // the delay of 0.5 s
    CHECK(variable(f, "late").b);

    // The camera of setCamera; its -Z axis looks at the target.
    f.camera.position = {1.0f, 2.0f, 6.0f};
    f.r->setCamera(f.camera);
    tick(f, {10.75});
    const std::array<double, 16> eye = variable(f, "eye").f, q = variable(f, "look").f;
    for (size_t k = 0; k < 3; ++k) {
        CHECK(eye[k] == f.camera.position[k]);
    }
    const V3 forward{-2.0 * (q[0] * q[2] + q[3] * q[1]), -2.0 * (q[1] * q[2] - q[3] * q[0]), 2.0 * (q[0] * q[0] + q[1] * q[1]) - 1.0};
    const V3 want = norm(sub({f.camera.target[0], f.camera.target[1], f.camera.target[2]}, {1.0, 2.0, 6.0}));
    for (size_t k = 0; k < 3; ++k) {
        CHECK(forward[k] == doctest::Approx(want[k]).epsilon(1e-6));
    }

    // A time that is not finite is an error; a smaller one than before is a line in the graph log.
    checkError(f.r->tickInteractivity(std::numeric_limits<double>::quiet_NaN()), "not finite");
    tick(f, {1.0});
    CHECK(f.r->takeGraphLog(f.scene).size() == 1);
    CHECK_FALSE(f.r->graphVariable(f.scene, "no such variable").has_value());
    done(f);
}

TEST_CASE("select and hover through the pointer of the active scene") {
    Fixture click = open(f16("click.gltf"));
    start(click);
    tick(click, {0.0});
    click.r->select(down(0.5f, 0.25f));
    click.r->select(down(50.0f, 0.0f)); // nothing there
    tick(click, {0.1});
    CHECK(variable(click, "count").i == 1);
    done(click);

    Fixture hover = open(f16("hover.gltf"));
    start(hover);
    CHECK_FALSE(hover.r->hoveredNode(hover.scene).has_value());
    hover.r->setPointer(down(0.0f, 0.5f));
    tick(hover, {0.0, 0.1}); // the pointer stays
    CHECK(hover.r->hoveredNode(hover.scene) == std::optional<uint32_t>(0));
    CHECK(variable(hover, "inside").b);
    hover.r->setPointer(down(2.5f, 0.0f)); // the quad behind
    tick(hover, {0.2});
    CHECK(hover.r->hoveredNode(hover.scene) == std::optional<uint32_t>(1));
    CHECK_FALSE(variable(hover, "inside").b);
    // The pointer leaves a scene that is no longer active.
    hover.r->setPointer(down(0.0f, 0.5f));
    tick(hover, {0.3});
    CHECK(variable(hover, "inside").b);
    const auto other = hover.r->instantiate(hover.asset);
    REQUIRE(other.has_value());
    hover.r->setActiveScene(hover.scene); // instantiate made the new scene the active one
    hover.r->setPointer(down(0.0f, 0.5f));
    hover.r->setActiveScene(*other);
    tick(hover, {0.4});
    CHECK_FALSE(variable(hover, "inside").b);
    done(hover);
}

TEST_CASE("an event of a graph goes to the other running scenes, except when its id begins with '_'") {
    Fixture f = open(f16("facade.gltf"));
    const auto b = f.r->instantiate(f.asset), idle = f.r->instantiate(f.asset);
    REQUIRE((b.has_value() && idle.has_value()));
    start(f);
    REQUIRE(f.r->startInteractivity(*b).has_value());
    tick(f, {0.0});
    REQUIRE(f.r->sendGraphEvent(f.scene, reset(2.0)).has_value());
    tick(f, {0.1, 0.2, 0.3});
    CHECK(variable(f, "opened").i == 1); // not sent back
    CHECK(variable(f, "opened", *b).i == 1);
    CHECK(variable(f, "hidden", *b).i == 0);
    CHECK(variable(f, "total", *b).f[0] == 0.0); // the scenes have their own variables
    CHECK(f.r->takeGraphEvents(*b).empty());
    done(f);
}

TEST_CASE("errors: unknown handle, no graph, not started, wrong events") {
    Fixture f = open(f16("facade.gltf"));
    const eng::SceneHandle unknown{999};
    eng::GraphEvent none{"reset", {}};
    CHECK_FALSE(f.r->hasInteractivity(unknown));
    checkError(f.r->startInteractivity(unknown), "startInteractivity: scene 999 is not a glTF scene");
    checkError(f.r->sendGraphEvent(unknown, none), "sendGraphEvent: scene 999 is not a glTF scene");
    checkError(f.r->pick(unknown, down(0, 0)), "pick: scene 999 is not a glTF scene");
    // The calls without a result do nothing, also without a running graph.
    for (const eng::SceneHandle scene : {unknown, f.scene}) {
        f.r->stopInteractivity(scene);
        f.r->setPointer(down(0, 0));
        f.r->select(down(0, 0));
        CHECK(f.r->takeGraphEvents(scene).empty());
        CHECK(f.r->takeGraphLog(scene).empty());
        CHECK_FALSE(f.r->graphVariable(scene, "total").has_value());
        CHECK_FALSE(f.r->hoveredNode(scene).has_value());
    }
    CHECK(f.r->tickInteractivity(0.0).has_value());
    checkError(f.r->sendGraphEvent(f.scene, none), "does not run");

    start(f);
    checkError(f.r->startInteractivity(f.scene), "runs already");
    checkError(f.r->sendGraphEvent(f.scene, {"nope", {}}), "the graph has no event 'nope'");
    checkError(f.r->sendGraphEvent(f.scene, {"reset", {{"size", {}}}}), "has no value 'size'");
    eng::GraphValue number;
    number.type = eng::GraphType::Int;
    checkError(f.r->sendGraphEvent(f.scene, {"reset", {{"amount", number}}}), "is a float, not a int");
    CHECK(f.r->sendGraphEvent(f.scene, none).has_value()); // a missing value has the initial one
    const uint32_t zero = 0;
    checkError(f.r->setActiveAnimations(f.scene, {&zero, 1}), "graph of the scene runs");
    const eng::AnimationLayer layer;
    checkError(f.r->setAnimationLayers(f.scene, {&layer, 1}), "graph of the scene runs");
    f.r->stopInteractivity(f.scene);
    CHECK(f.r->setActiveAnimations(f.scene, {&zero, 1}).has_value());
    done(f);

    Fixture plain = open(f16("click.end.gltf"));
    CHECK_FALSE(plain.r->hasInteractivity(plain.scene));
    checkError(plain.r->startInteractivity(plain.scene), "the asset has no behaviour graph");
    done(plain);
}

TEST_CASE("invalid graphs: a warning, no interactivity, and the asset renders") {
    const nlohmann::json expected = readJson(f16("bad/expected.json"));
    for (const nlohmann::json& e : expected["fixtures"]) {
        const std::string file = e["file"];
        CAPTURE(file);
        Fixture f = open(f16(("bad/" + file).c_str()));
        const std::vector<std::string>& messages = f.r->assetInfo(f.asset)->messages;
        const std::string warning = "[warning] " + e["warning"].get<std::string>();
        CHECK(std::any_of(messages.begin(), messages.end(), [&](const std::string& m) { return m.rfind(warning, 0) == 0; }));
        CHECK_FALSE(f.r->hasInteractivity(f.scene));
        checkError(f.r->startInteractivity(f.scene), "startInteractivity: invalid graph: ");
        const std::vector<eng::FeatureStatus> rows = f.r->capabilityTable(f.scene);
        const auto row = std::find_if(rows.begin(), rows.end(), [](const auto& r) { return r.feature == "KHR_interactivity"; });
        REQUIRE(row != rows.end());
        CHECK(row->state == eng::FeatureState::Off);
        CHECK_MESSAGE(row->detail.rfind("invalid graph: ", 0) == 0, row->detail);
        CHECK_FALSE(isBackground(pixel(render(f), kSize / 2, kSize / 2)));
        done(f);
    }
}

TEST_CASE("r.Interactivity.Enable = 0 when the asset is loaded") {
    Fixture f = open(f16("click.gltf"));
    REQUIRE(f.r->settings().set("r.Interactivity.Enable", "0"));
    const auto a = f.r->loadAsset(f16("animation.gltf"));
    REQUIRE(a.has_value());
    const auto s = f.r->instantiate(*a);
    REQUIRE(s.has_value());
    CHECK_FALSE(f.r->hasInteractivity(*s));
    CHECK(f.r->activeAnimations(*s).size() == 1); // as an asset without the extension
    checkError(f.r->startInteractivity(*s), "r.Interactivity.Enable was 0");
    REQUIRE(f.r->settings().set("r.Interactivity.Enable", "1"));
    done(f);
}

} // TEST_SUITE

TEST_SUITE("interactivity.no_autoplay") {

TEST_CASE("an asset with a graph and an animation renders its rest pose at any time") {
    Fixture f = open(f16("animation.gltf"));
    CHECK(f.r->activeAnimations(f.scene).empty());
    f.r->setTime(0.5);
    const eng::Image got = render(f);
    CHECK(nodeX(f, 0) == 0.0f);
    Fixture rest = open(f16("hover.end.gltf")); // the same scene without animation and graph
    CHECK(got.rgba8 == render(rest).rgba8);
    // Set by the host, while no graph runs.
    const uint32_t zero = 0;
    REQUIRE(f.r->setActiveAnimations(f.scene, {&zero, 1}).has_value());
    CHECK(render(f).rgba8 != got.rgba8);
    CHECK(nodeX(f, 0) == 0.5f);
    done(f);
    done(rest);
}

} // TEST_SUITE

TEST_SUITE("interactivity.rebuild_keeps_state") {

// Moves node 0 at the start and, with a delay, at 0.5 s. `churn`: a rebuild for a cvar and for a variant before the delay.
eng::Image play(bool churn) {
    Fixture f = open(f16("facade.gltf"));
    start(f);
    REQUIRE(f.r->sendGraphEvent(f.scene, reset(3.0)).has_value());
    tick(f, {0.0, 0.1});
    const eng::Image before = render(f);
    CHECK(nodeX(f, 0) == 0.25f);
    if (churn) {
        REQUIRE(f.r->settings().set("r.Material.Clearcoat", "0"));
        CHECK(render(f).rgba8 != before.rgba8);
        CHECK(f.r->frameStats().sceneRebuilds == 1);
        CHECK(nodeX(f, 0) == 0.25f);
        tick(f, {0.2});
        REQUIRE(f.r->setMaterialVariant(f.scene, 0).has_value());
        CHECK(render(f).rgba8 != before.rgba8);
        CHECK(f.r->frameStats().sceneRebuilds == 1);
        CHECK(nodeX(f, 0) == 0.25f);
        CHECK(variable(f, "total").f[0] == 3.0);
        CHECK_FALSE(variable(f, "late").b);
        REQUIRE(f.r->settings().set("r.Material.Clearcoat", "1"));
        REQUIRE(f.r->setMaterialVariant(f.scene, -1).has_value());
        CHECK(render(f).rgba8 == before.rgba8);
    }
    tick(f, {0.5});
    CHECK(variable(f, "late").b); // the pending delay
    CHECK(variable(f, "total").f[0] == 3.0);
    const eng::Image after = render(f);
    CHECK(nodeX(f, 0) == 0.5f);
    CHECK(after.rgba8 != before.rgba8);
    done(f);
    return after;
}

TEST_CASE("variables, a pending delay and a moved node survive pipeline rebuilds") {
    CHECK(play(true).rgba8 == play(false).rgba8);
}

TEST_CASE("material factors written by the graph survive a cvar rebuild and a variant switch, also of a material that is "
          "drawn for the first time after the switch") {
    Fixture f = open(f16("facade.gltf"));
    const auto strongest = [](const eng::Image& image) { // the dominant channel at the centre, which shows node 0
        const std::array<int, 3> c = pixel(image, kSize / 2, kSize / 2);
        INFO("pixel ", c[0], " ", c[1], " ", c[2]);
        const size_t k = static_cast<size_t>(std::max_element(c.begin(), c.end()) - c.begin());
        CHECK(c[k] > 2 * c[(k + 1) % 3]);
        CHECK(c[k] > 2 * c[(k + 2) % 3]);
        return "rgb"[k];
    };
    start(f);
    tick(f, {0.0});
    REQUIRE(f.r->sendGraphEvent(f.scene, {"paint", {}}).has_value());
    tick(f, {0.1});
    const eng::Image painted = render(f);
    CHECK(strongest(painted) == 'b');

    REQUIRE(f.r->settings().set("r.Material.Clearcoat", "0"));
    CHECK(strongest(render(f)) == 'b');
    CHECK(f.r->frameStats().sceneRebuilds == 1);

    // The material of the variant: green in the file, red after the graph.
    REQUIRE(f.r->setMaterialVariant(f.scene, 0).has_value());
    CHECK(strongest(render(f)) == 'r');
    CHECK(f.r->frameStats().sceneRebuilds == 1);

    REQUIRE(f.r->settings().set("r.Material.Clearcoat", "1"));
    REQUIRE(f.r->setMaterialVariant(f.scene, -1).has_value());
    CHECK(render(f).rgba8 == painted.rgba8);

    // Without the graph the file's colours are back.
    f.r->stopInteractivity(f.scene);
    REQUIRE(f.r->setMaterialVariant(f.scene, 0).has_value());
    CHECK(strongest(render(f)) == 'g');
    done(f);
}

} // TEST_SUITE

TEST_SUITE("interactivity.stop") {

TEST_CASE("the frame after stopInteractivity is the frame before the start; the graph starts again from the beginning") {
    for (const char* file : {"click.gltf", "facade.gltf"}) {
        CAPTURE(file);
        Fixture f = open(f16(file));
        const eng::Image before = render(f);
        eng::Image running;
        for (int i = 0; i < 2; ++i) {
            start(f);
            tick(f, {0.0});
            f.r->select(down(0.0f, 0.0f));
            tick(f, {0.1});
            running = render(f);
            CHECK(running.rgba8 != before.rgba8);
            f.r->stopInteractivity(f.scene);
            CHECK(render(f).rgba8 == before.rgba8);
        }
        done(f);
    }
}

} // TEST_SUITE

TEST_SUITE("interactivity.pixel_ray") {

// Distance of `p` from the line of the ray; negative when `p` is behind its origin.
double miss(const eng::PickRay& ray, const V3& p) {
    const V3 d{ray.direction[0], ray.direction[1], ray.direction[2]};
    const V3 v = sub(p, {ray.origin[0], ray.origin[1], ray.origin[2]});
    const V3 c = cross(d, v);
    return dot(d, v) > 0.0 ? std::sqrt(dot(c, c)) : -1.0;
}

TEST_CASE("a ray through a projected point hits that point: perspective and orthographic, off-centre pixels") {
    Fixture f = open(f16("click.gltf"));
    f.camera.position = {1.5f, 2.0f, 6.0f};
    f.camera.target = {0.25f, -0.5f, 0.0f};
    for (const bool orthographic : {false, true}) {
        CAPTURE(orthographic);
        eng::Camera c = f.camera;
        if (orthographic) {
            c.projection = eng::Camera::Projection::Orthographic;
            c.xmag = 3.0f;
            c.ymag = 2.0f;
        }
        f.r->setCamera(c);
        const V3 eye{c.position[0], c.position[1], c.position[2]};
        const V3 fwd = norm(sub({c.target[0], c.target[1], c.target[2]}, eye)), right = norm(cross(fwd, {0, 1, 0})),
                 up = cross(right, fwd);
        for (const V3& p : {V3{0.5, 0.25, 0.0}, V3{-0.875, 0.75, 0.0}, V3{0.0, -0.9, 0.0}, V3{-2.5, 1.0, -1.0}}) {
            CAPTURE(p[0]);
            const V3 v = sub(p, eye);
            double x = dot(v, right), y = dot(v, up); // in units of half the image
            if (orthographic) {
                x /= c.xmag;
                y /= c.ymag;
            } else {
                const double t = std::tan(c.yfov / 2.0) * dot(v, fwd);
                x /= t; // the target is square
                y /= t;
            }
            const eng::PickRay ray = f.r->pixelRay(float((x * 0.5 + 0.5) * kSize), float((0.5 - y * 0.5) * kSize));
            const double d = miss(ray, p);
            CHECK(d >= 0.0);
            CHECK(d < 1e-5);
            const auto hit = f.r->pick(f.scene, ray);
            REQUIRE(hit.has_value());
            REQUIRE(hit->has_value());
            CHECK((*hit)->node == (p[2] == 0.0 ? 0u : 1u));
            for (size_t k = 0; k < 3; ++k) {
                CHECK((*hit)->point[k] == doctest::Approx(p[k]).epsilon(1e-4));
            }
            const V3 from = sub(p, {ray.origin[0], ray.origin[1], ray.origin[2]});
            CHECK((*hit)->distance == doctest::Approx(std::sqrt(dot(from, from))).epsilon(1e-5));
        }
    }
    // The corner of the image, not its centre: half a pixel matters.
    CHECK(f.r->pixelRay(0.5f, 0.5f).origin != f.r->pixelRay(1.5f, 0.5f).origin); // orthographic is still set
    done(f);
}

TEST_CASE("pick needs no graph, and follows the pose") {
    Fixture f = open(f16("animation.gltf"));
    const auto node = [&](float x) {
        const auto hit = f.r->pick(f.scene, down(x, 0.25f));
        REQUIRE(hit.has_value());
        return *hit ? std::optional((*hit)->node) : std::nullopt;
    };
    CHECK(node(1.25f) == std::optional<uint32_t>(1));
    CHECK(node(9.0f) == std::nullopt);
    const uint32_t zero = 0;
    REQUIRE(f.r->setActiveAnimations(f.scene, {&zero, 1}).has_value());
    f.r->setTime(0.5);
    (void)render(f);
    CHECK(node(1.25f) == std::optional<uint32_t>(0)); // moved by 0.5
    REQUIRE(f.r->setActiveAnimations(f.scene, {}).has_value());
    (void)render(f);
    CHECK(node(1.25f) == std::optional<uint32_t>(1));
    start(f);
    tick(f, {0.0, 0.5});
    CHECK(node(1.25f) == std::optional<uint32_t>(0)); // before the frame
    checkError(f.r->pick(f.scene, {{0, 0, 0}, {0, 0, 0}}), "no direction");
    checkError(f.r->pick(f.scene, {{std::numeric_limits<float>::infinity(), 0, 0}, {0, 0, 1}}), "not finite");
    done(f);
}

} // TEST_SUITE
