// Animation through the renderer facade (plan F4 Task 3; plan F4 Task 7 animation layers at the end). The facade
// calls (setTime, animations, setActiveAnimations, activeAnimations, r.Animation.Loop) drive the renders; the expected
// positions come from the engine's CPU sampler (scene::applyAnimations + scene::worldMatrices, plan F4 Task 2) and the
// test's own camera model (FacadeTestUtil.h), never from a render. Links engine internals (the sampler), so it is its own target (renderer_animation_tests).
//
//   renderer_animation_tests --backend=vulkan|d3d11|d3d11-fl10_0 [doctest options]
//
//   BoxAnimated     one animation (2 channels, last key 3.708 s): the inner box (node 2 under the translated node 0)
//                   moves up and turns. Its silhouette (pixels that differ from the rest-pose render) is centred on the
//                   CPU projection of its animated centre within 2 px at t = 0.5 and t = 2.0, and the two renders differ
//                   at the t = 2.0 centre; setActiveAnimations({}) gives the rest pose; a bad index is Error{2};
//                   r.Animation.Loop 0 clamps where 1 wraps;
//   Review Focus 5  the active set, r.Animation.Loop, destroyScene and releaseAsset change while animating, 20 frames
//                   each, validation 0;
//   Review Focus 3  f04/scale_flip.gltf: at the singular time (x scale 0) nothing is drawn; at the mirrored time
//                   (x scale -0.9, negative determinant) the single-sided triangle's front face is visible.
#include <engine/Renderer.h>

#include "asset/GltfLoader.h"
#include "scene/Animation.h"
#include "scene/Scene.h"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../common/CrashReport.h"
#include "FacadeTestUtil.h"

using namespace facade_test;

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
    if (backend == "none") { // the cases that need no device (ctest unit.renderer.picking_parity)
        args.push_back(const_cast<char*>("--test-suite=renderer.picking_parity"));
        doctest::Context ctx(static_cast<int>(args.size()), args.data());
        return ctx.run();
    }
    if (backend != "vulkan" && backend != "d3d11" && backend != "d3d11-fl10_0") {
        std::printf("usage: renderer_animation_tests --backend=vulkan|d3d11|d3d11-fl10_0|none [doctest options]\n");
        return 2;
    }
    g_desc.backend = backend == "vulkan" ? eng::rhi::Backend::Vulkan : eng::rhi::Backend::D3D11;
    g_desc.d3d11FeatureLevelCap = backend == "d3d11-fl10_0" ? 0xa000 : 0;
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

namespace {

// Fixed camera that sees BoxAnimated's inner box over its whole path (y 0 .. 2.52): far away, narrow field of view
// (perspective asymmetry of the box's silhouette well under a pixel).
eng::Camera boxCamera() {
    eng::Camera c;
    c.position = {0.0f, 1.5f, 20.0f};
    c.target = {0.0f, 1.5f, 0.0f};
    c.yfov = 0.4f;
    c.znear = 1.0f;
    c.zfar = 100.0f;
    return c;
}

eng::Image renderAt(Fixture& f, double t) {
    f.r->setTime(t);
    return render(f);
}

int diff(const eng::Image& a, const eng::Image& b, int x, int y) {
    const auto p = pixel(a, x, y), q = pixel(b, x, y);
    return std::abs(p[0] - q[0]) + std::abs(p[1] - q[1]) + std::abs(p[2] - q[2]);
}

// Bounding box centre (pixels) of the connected region (4-neighbours) of pixels that differ from `rest` by more than 24
// (R+G+B) and contain `seed` (the rest pose has the inner box inside the outer one, their top faces coplanar: a line of
// the outer box's top edge differs too, away from the moving box).
std::array<double, 2> silhouetteCentre(const eng::Image& img, const eng::Image& rest, std::array<int, 2> seed,
                                       size_t& count) {
    const int w = int(img.width), h = int(img.height);
    std::vector<char> seen(size_t(w) * h, 0);
    std::vector<std::array<int, 2>> stack;
    if (seed[0] >= 0 && seed[0] < w && seed[1] >= 0 && seed[1] < h && diff(img, rest, seed[0], seed[1]) > 24) {
        stack.push_back(seed);
        seen[size_t(seed[1]) * w + seed[0]] = 1;
    }
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
    count = 0;
    while (!stack.empty()) {
        const auto [x, y] = stack.back();
        stack.pop_back();
        ++count;
        x0 = std::min(x0, x);
        y0 = std::min(y0, y);
        x1 = std::max(x1, x);
        y1 = std::max(y1, y);
        const int nb[4][2] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
        for (const auto& n : nb) {
            if (n[0] < 0 || n[0] >= w || n[1] < 0 || n[1] >= h || seen[size_t(n[1]) * w + n[0]]) {
                continue;
            }
            seen[size_t(n[1]) * w + n[0]] = 1;
            if (diff(img, rest, n[0], n[1]) > 24) {
                stack.push_back({n[0], n[1]});
            }
        }
    }
    return {(x0 + x1 + 1) * 0.5, (y0 + y1 + 1) * 0.5};
}

// The CPU pose of `node`'s origin at time t (default set, loop): scene::applyAnimations on the engine's own loader output.
V3 animatedOrigin(const eng::asset::ModelData& model, int node, double t, bool loop = true) {
    eng::scene::Pose pose = eng::scene::restPose(model);
    eng::scene::applyAnimations(model, eng::scene::defaultAnimationSet(model), t, loop, pose);
    const std::vector<eng::scene::Mat4> world = eng::scene::worldMatrices(pose.nodes);
    const eng::scene::Vec3 o = eng::scene::transformPoint(world[node], {0.0f, 0.0f, 0.0f});
    return {o[0], o[1], o[2]};
}

eng::asset::ModelData loadModel(const std::filesystem::path& p) {
    auto m = eng::asset::loadGltf(p, eng::asset::LoadOptions{}, nullptr);
    REQUIRE_MESSAGE(m.has_value(), (m ? std::string() : m.error().message));
    return std::move(*m);
}

} // namespace

TEST_SUITE("renderer.animation") {

TEST_CASE("BoxAnimated: animations(), the default active set, a bad index") {
    Fixture f = open(sample("BoxAnimated"));
    const std::vector<eng::AnimationInfo> anims = f.r->animations(f.scene);
    REQUIRE(anims.size() == 1);
    CHECK(std::abs(anims[0].duration - 3.708329916000366) < 1e-9); // the file's last key (accessor 8 max)
    CHECK(anims[0].channels == 2);
    CHECK(anims[0].ignoredChannels == 0);
    CHECK(f.r->activeAnimations(f.scene) == std::vector<uint32_t>{0});
    const uint32_t bad[] = {0, 1};
    auto r = f.r->setActiveAnimations(f.scene, bad);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 2);
    CHECK(f.r->activeAnimations(f.scene) == std::vector<uint32_t>{0}); // unchanged
    done(f);
}

TEST_CASE("BoxAnimated at t = 0.5 and t = 2.0: the moving box is where applyAnimations + the camera put it (2 px)") {
    const auto path = sample("BoxAnimated");
    const eng::asset::ModelData model = loadModel(path);
    Fixture f = open(path);
    const eng::Camera cam = boxCamera();
    f.r->setCamera(cam);
    const M4 vp = viewProj(cam, 1.0);
    // Rest pose (no animation): the inner box sits inside the outer one, so the silhouette of the animated renders
    // against it is the inner box alone.
    REQUIRE(f.r->setActiveAnimations(f.scene, {}).has_value());
    const eng::Image rest = renderAt(f, 2.0);
    const eng::Image restAt0 = renderAt(f, 0.0);
    CHECK(rest.rgba8 == restAt0.rgba8); // empty set: the time changes nothing
    const uint32_t all[] = {0};
    REQUIRE(f.r->setActiveAnimations(f.scene, all).has_value());
    const eng::Image a = renderAt(f, 0.5);
    const eng::Image b = renderAt(f, 2.0);
    std::array<std::array<int, 2>, 2> centres{};
    int k = 0;
    for (const auto& [img, t] : {std::pair<const eng::Image&, double>{a, 0.5}, {b, 2.0}}) {
        const V3 c = animatedOrigin(model, 2, t); // node 2 = the inner box (mesh 0, POSITION box centred on 0)
        const auto px = project(vp, c);
        centres[k++] = px;
        size_t count = 0;
        const auto s = silhouetteCentre(img, rest, px, count);
        CAPTURE(t);
        CAPTURE(c[1]);
        CAPTURE(px[0]);
        CAPTURE(px[1]);
        CAPTURE(s[0]);
        CAPTURE(s[1]);
        CHECK(count > 200);
        CHECK(std::abs(s[0] - (px[0] + 0.5)) <= 2.0);
        CHECK(std::abs(s[1] - (px[1] + 0.5)) <= 2.0);
    }
    // The two renders differ at the probe on the moving box (its t = 2.0 centre: box there at 2.0, not at 0.5).
    CHECK(diff(a, b, centres[1][0], centres[1][1]) > 24);
    CHECK(diff(b, rest, centres[1][0], centres[1][1]) > 24);
    // setActiveAnimations({}) at t = 2.0: the rest pose again.
    REQUIRE(f.r->setActiveAnimations(f.scene, {}).has_value());
    CHECK(f.r->activeAnimations(f.scene).empty());
    const eng::Image back = renderAt(f, 2.0);
    CHECK(back.rgba8 == rest.rgba8);
    done(f);
}

TEST_CASE("r.Animation.Loop: 1 wraps t % duration (Sample-Viewer), 0 clamps to the duration") {
    const auto path = sample("BoxAnimated");
    const eng::asset::ModelData model = loadModel(path);
    Fixture f = open(path);
    const eng::Camera cam = boxCamera();
    f.r->setCamera(cam);
    const M4 vp = viewProj(cam, 1.0);
    const double t = 5.0; // loop: 5 % 3.708 = 1.29 (box up at y ~ 2.52); clamp: 3.708 (last key, box back at y 0)
    const eng::Image looped = renderAt(f, t);
    REQUIRE(f.r->settings().set("r.Animation.Loop", "0"));
    const eng::Image clamped = renderAt(f, t);
    REQUIRE(f.r->settings().set("r.Animation.Loop", "1"));
    const V3 up = animatedOrigin(model, 2, t, true);
    const V3 down = animatedOrigin(model, 2, t, false);
    CHECK(up[1] > 2.0);
    CHECK(std::abs(down[1]) < 1e-4);
    const auto pu = project(vp, up);
    CHECK(diff(looped, clamped, pu[0], pu[1]) > 24);
    CHECK(isBackground(pixel(clamped, pu[0], pu[1])));
    CHECK_FALSE(isBackground(pixel(looped, pu[0], pu[1])));
    done(f);
}

TEST_CASE("Review Focus 5: active set, r.Animation.Loop, destroyScene and releaseAsset change while animating") {
    Fixture f = open(sample("BoxAnimated"));
    const uint32_t one[] = {0};
    // The active set and the loop mode change every few frames, 20 frames.
    for (int i = 0; i < 20; ++i) {
        if (i % 5 == 0) {
            REQUIRE(f.r->setActiveAnimations(f.scene, (i / 5) % 2 ? std::span<const uint32_t>{} : std::span<const uint32_t>(one)).has_value());
        }
        if (i % 3 == 0) {
            REQUIRE(f.r->settings().set("r.Animation.Loop", (i / 3) % 2 ? "0" : "1"));
        }
        f.r->setTime(0.37 * i);
        auto rf = f.r->renderFrame();
        REQUIRE_MESSAGE(rf.has_value(), (rf ? std::string() : rf.error().message));
    }
    REQUIRE(f.r->settings().set("r.Animation.Loop", "1"));
    CHECK(f.r->validationErrorCount() == 0);
    // destroyScene mid-animation, then a new scene of the same asset: 20 frames.
    f.r->destroyScene(f.scene);
    REQUIRE(f.r->renderFrame().has_value()); // no scene: the background only
    auto s2 = f.r->instantiate(f.asset);
    REQUIRE(s2.has_value());
    for (int i = 0; i < 20; ++i) {
        f.r->setTime(0.21 * i);
        REQUIRE(f.r->renderFrame().has_value());
    }
    // releaseAsset mid-animation (its scene goes with it), then another animated asset: 20 frames.
    f.r->releaseAsset(f.asset);
    REQUIRE(f.r->renderFrame().has_value());
    auto a3 = f.r->loadAsset(sample("AnimatedCube"));
    REQUIRE(a3.has_value());
    auto s3 = f.r->instantiate(*a3);
    REQUIRE(s3.has_value());
    f.r->setCamera(f.r->fitCamera(*s3, 1.0f));
    for (int i = 0; i < 20; ++i) {
        f.r->setTime(0.13 * i);
        REQUIRE(f.r->renderFrame().has_value());
    }
    // Non-finite time: ignored with a warning (the frame still renders).
    f.r->setTime(std::nan(""));
    REQUIRE(f.r->renderFrame().has_value());
    CHECK(f.r->validationErrorCount() == 0);
    done(f);
}

TEST_CASE("Review Focus 3: scale_flip.gltf: nothing drawn at scale 0, the mirrored front face at scale -1") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f04" / "scale_flip.gltf");
    eng::Camera c;
    c.position = {0.0f, 0.5f, 4.0f};
    c.target = {0.0f, 0.5f, 0.0f};
    c.yfov = 0.785398163f;
    c.znear = 0.1f;
    c.zfar = 100.0f;
    f.r->setCamera(c);
    const M4 vp = viewProj(c, 1.0);
    const auto right = project(vp, {0.25, 0.25, 0.0}), left = project(vp, {-0.25, 0.25, 0.0});
    // t = 0: scale (1, 1, 1), the triangle in x [0, 1].
    const eng::Image i0 = renderAt(f, 0.0);
    CHECK_FALSE(isBackground(pixel(i0, right[0], right[1])));
    CHECK(isBackground(pixel(i0, left[0], left[1])));
    // t = 1: x scale 0, singular world matrix: not drawn at all.
    const eng::Image i1 = renderAt(f, 1.0);
    CHECK(count(i1, [](const std::array<int, 3>& p) { return !isBackground(p); }) == 0);
    // t = 1.9 (2.0 is the duration: it wraps to 0): x scale -0.9 (det < 0): the winding flips, the single-sided
    // triangle's front face shows in x [-0.9, 0].
    const eng::Image i2 = renderAt(f, 1.9);
    CHECK_FALSE(isBackground(pixel(i2, left[0], left[1])));
    CHECK(isBackground(pixel(i2, right[0], right[1])));
    done(f);
}

} // TEST_SUITE

// --- plan F4 Task 4 ------------------------------------------------------------------------------------------------

namespace {

bool isT0() {
    return g_desc.d3d11FeatureLevelCap == 0xa000;
}

const eng::FeatureStatus* feature(const eng::SceneInfo& info, const char* name) {
    for (const eng::FeatureStatus& f : info.features) {
        if (f.feature == name) {
            return &f;
        }
    }
    return nullptr;
}

eng::Camera lookAtZ(float x, float y, float distance) {
    eng::Camera c;
    c.position = {x, y, distance};
    c.target = {x, y, 0.0f};
    c.yfov = 0.785398163f;
    c.znear = 0.1f;
    c.zfar = 100.0f;
    return c;
}

// Resets the T0 / deform cvars a case changed (the cvar registry is process-wide).
struct CVarReset {
    eng::Renderer& r;
    ~CVarReset() {
        (void)r.settings().set("r.Skin.T0MaxJoints", "64");
        (void)r.settings().set("r.Morph.T0MaxTargets", "8");
        (void)r.settings().set("r.Deform.ForceCpu", "0");
    }
};

std::unique_ptr<eng::Renderer> makeRenderer() {
    eng::RendererDesc d = g_desc;
    d.width = d.height = kSize;
    auto r = eng::Renderer::create(d);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    REQUIRE((*r)->settings().set("r.Background", "Color"));
    REQUIRE((*r)->settings().set("r.Background.Color", "1,0,1"));
    return std::move(*r);
}

struct Opened {
    eng::AssetHandle asset;
    eng::SceneHandle scene;
};
Opened openIn(eng::Renderer& r, const std::filesystem::path& file) {
    auto a = r.loadAsset(file);
    REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
    auto s = r.instantiate(*a);
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    r.setCamera(r.fitCamera(*s, 1.0f));
    return {*a, *s};
}

} // namespace

TEST_SUITE("renderer.deform.facade") {

TEST_CASE("Review Focus 4: shared_mesh_two_skins: one mesh, two nodes, each drawn at its own skin's pose") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f04" / "shared_mesh_two_skins.gltf");
    const eng::Camera c = lookAtZ(0.0f, 0.5f, 7.0f);
    f.r->setCamera(c);
    const M4 vp = viewProj(c, 1.0);
    const eng::Image img = render(f);
    const auto a = project(vp, {-1.5, 0.5, 0.0}), b = project(vp, {1.5, 0.5, 1.0}), rest = project(vp, {0.5, 0.5, 0.0});
    CHECK_FALSE(isBackground(pixel(img, a[0], a[1]))); // skin A: x in [-2, -1]
    CHECK_FALSE(isBackground(pixel(img, b[0], b[1]))); // skin B: x in [1, 2], z 1
    CHECK(isBackground(pixel(img, rest[0], rest[1]))); // the mesh's rest place: no node draws there
    done(f);
}

TEST_CASE("Review Focus 4: RecursiveSkeletons at t = 0.5 renders, validation 0") {
    Fixture f = open(sample("RecursiveSkeletons"));
    const eng::Image img = renderAt(f, 0.5);
    CHECK(count(img, [](const std::array<int, 3>& p) { return !isBackground(p); }) > 500);
    done(f);
}

TEST_CASE("skin8: the vertices driven only by WEIGHTS_1 are at their moved position (t = 1)") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f04" / "skin8.gltf");
    const eng::Camera c = lookAtZ(0.0f, 0.0f, 4.0f);
    f.r->setCamera(c);
    const M4 vp = viewProj(c, 1.0);
    const auto moved = project(vp, {0.3, 0.0, 0.8});
    const eng::Image at0 = renderAt(f, 0.0);
    const eng::Image at1 = renderAt(f, 1.0);
    const auto p0 = pixel(at0, moved[0], moved[1]), p1 = pixel(at1, moved[0], moved[1]);
    CAPTURE(p1[0]);
    CAPTURE(p1[1]);
    CHECK(p1[0] > p1[1] + 40); // the red quad covers x = 0.3 only when JOINTS_1 / WEIGHTS_1 move its right edge
    CHECK_FALSE(p0[0] > p0[1] + 40);
    const eng::SceneInfo info1 = f.r->sceneInfo(f.scene);
    const eng::FeatureStatus* s = feature(info1, "skinning");
    REQUIRE(s != nullptr);
    CHECK(s->state == (isT0() ? eng::FeatureState::Fallback : eng::FeatureState::On));
    CHECK(s->detail == (isT0() ? "uniform array (<= 64 joints)" : "storage buffer"));
    done(f);
}

TEST_CASE("morph_uv_color: COLOR_0 and TEXCOORD_0 morph deltas are applied (green quad, blue texel)") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f04" / "morph_uv_color.gltf");
    const eng::Camera c = lookAtZ(0.0f, 0.5f, 4.0f);
    f.r->setCamera(c);
    const M4 vp = viewProj(c, 1.0);
    const eng::Image img = render(f);
    const auto a = project(vp, {-0.6, 0.5, 0.0}), b = project(vp, {0.6, 0.5, 0.0});
    const auto pa = pixel(img, a[0], a[1]), pb = pixel(img, b[0], b[1]);
    CAPTURE(pa[0]);
    CAPTURE(pa[1]);
    CAPTURE(pa[2]);
    CAPTURE(pb[0]);
    CAPTURE(pb[1]);
    CAPTURE(pb[2]);
    CHECK(pa[1] > pa[0] + 40); // white + (-1, 0, -1) = green
    CHECK(pa[1] > pa[2] + 40);
    CHECK(pb[2] > pb[0] + 40); // u 0.25 + 0.5 = 0.75: the blue texel
    const eng::SceneInfo info2 = f.r->sceneInfo(f.scene);
    const eng::FeatureStatus* m = feature(info2, "morph targets");
    REQUIRE(m != nullptr);
    if (isT0()) {
        CHECK(m->state == eng::FeatureState::Fallback);
        CHECK(m->detail.rfind("CPU morph", 0) == 0);
    } else {
        CHECK(m->state == eng::FeatureState::On);
    }
    done(f);
}

TEST_CASE("skin100 and morph12 report FALLBACK CPU at T0 (SceneInfo::features); ON storage buffer at T1 / T2") {
    for (const char* name : {"skin100.gltf", "morph12.gltf"}) {
        const std::string file = name;
        CAPTURE(file);
        Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f04" / u8(file));
        (void)renderAt(f, 1.0);
        const bool skin = file == "skin100.gltf";
        const eng::SceneInfo info3 = f.r->sceneInfo(f.scene);
        const eng::FeatureStatus* s = feature(info3, skin ? "skinning" : "morph targets");
        REQUIRE(s != nullptr);
        CAPTURE(s->detail);
        if (isT0()) {
            CHECK(s->state == eng::FeatureState::Fallback);
            CHECK(s->detail.rfind(skin ? "CPU skinning" : "CPU morph", 0) == 0);
            CHECK(s->detail.find(skin ? "100 joints > r.Skin.T0MaxJoints 64" : "12 targets > r.Morph.T0MaxTargets 8") !=
                  std::string::npos);
        } else {
            CHECK(s->state == eng::FeatureState::On);
            CHECK(s->detail == "storage buffer");
        }
        done(f);
    }
}

TEST_CASE("cvars: values above the shader constants clamp; r.Skin.T0MaxJoints / r.Morph.T0MaxTargets move T0 draws "
          "to the CPU path") {
    {
        auto r = makeRenderer();
        CVarReset reset{*r};
        REQUIRE(r->settings().set("r.Skin.T0MaxJoints", "100"));
        CHECK(r->settings().find("r.Skin.T0MaxJoints")->getInt() == 64); // clamped (warning logged)
        REQUIRE(r->settings().set("r.Morph.T0MaxTargets", "9"));
        CHECK(r->settings().find("r.Morph.T0MaxTargets")->getInt() == 8);
    }
    {
        // BrainStem's skins have 18 joints: CPU skinning at T0 with a limit of 16, and it still renders.
        auto r = makeRenderer();
        CVarReset reset{*r};
        REQUIRE(r->settings().set("r.Skin.T0MaxJoints", "16"));
        const Opened o = openIn(*r, sample("BrainStem"));
        r->setTime(0.5);
        REQUIRE(r->renderFrame().has_value());
        auto img = r->readback();
        REQUIRE(img.has_value());
        CHECK(count(*img, [](const std::array<int, 3>& p) { return !isBackground(p); }) > 500);
        const eng::SceneInfo info4 = r->sceneInfo(o.scene);
        const eng::FeatureStatus* st = feature(info4, "skinning");
        REQUIRE(st != nullptr);
        CAPTURE(st->detail);
        if (isT0()) {
            CHECK(st->detail.rfind("CPU skinning", 0) == 0);
            CHECK(st->detail.find("18 joints") != std::string::npos);
        } else {
            CHECK(st->detail == "storage buffer");
        }
        REQUIRE(r->finish().has_value());
        CHECK(r->validationErrorCount() == 0);
    }
    {
        // SimpleMorph (2 position targets) with r.Morph.T0MaxTargets = 1: CPU morph at T0.
        auto r = makeRenderer();
        CVarReset reset{*r};
        REQUIRE(r->settings().set("r.Morph.T0MaxTargets", "1"));
        const Opened o = openIn(*r, sample("SimpleMorph"));
        REQUIRE(r->renderFrame().has_value());
        const eng::SceneInfo info5 = r->sceneInfo(o.scene);
        const eng::FeatureStatus* st = feature(info5, "morph targets");
        REQUIRE(st != nullptr);
        CAPTURE(st->detail);
        CHECK(st->detail.rfind(isT0() ? "CPU morph" : "storage buffer", 0) == 0);
        REQUIRE(r->finish().has_value());
        CHECK(r->validationErrorCount() == 0);
    }
}

TEST_CASE("r.Deform.ForceCpu: every tier takes the CPU path, reports it and animates it") {
    auto r = makeRenderer();
    CVarReset reset{*r};
    REQUIRE(r->settings().set("r.Deform.ForceCpu", "1"));
    const Opened o = openIn(*r, sample("SimpleSkin"));
    std::vector<uint8_t> first;
    bool changed = false;
    for (int i = 0; i < 5; ++i) {
        r->setTime(0.4 * i);
        REQUIRE(r->renderFrame().has_value());
        auto img = r->readback();
        REQUIRE(img.has_value());
        if (i == 0) {
            first = img->rgba8;
        } else {
            changed = changed || img->rgba8 != first;
        }
    }
    CHECK(changed); // the CPU-deformed stream follows the animation
    const eng::SceneInfo info6 = r->sceneInfo(o.scene);
    const eng::FeatureStatus* st = feature(info6, "skinning");
    REQUIRE(st != nullptr);
    CHECK(st->state == eng::FeatureState::Fallback);
    CHECK(st->detail.rfind("CPU skinning", 0) == 0);
    CHECK(st->detail.find("r.Deform.ForceCpu") != std::string::npos);
    REQUIRE(r->finish().has_value());
    CHECK(r->validationErrorCount() == 0);
}

} // TEST_SUITE

// --- plan F4 Task 7 Part A: animation layers with bone-subtree masks ------------------------------------------------
//   layered_rig.gltf  (scripts/make_f04_assets.py) nodes(), findNode, every Error{2} case of setAnimationLayers (the
//                     layers stay unchanged), nodeWorldMatrix vs the CPU composition of the layered local transforms
//                     (walk's pose outside the spine subtree, attack's inside it, both from applyAnimations alone),
//                     render probes on arm_L and leg_L (layered vs walk alone), and Review Focus 5 churn.

namespace {

constexpr uint32_t kWalk = 0, kAttack = 1;

std::filesystem::path rigPath() {
    return u8(ENG_TEST_ASSET_DIR) / "f04" / "layered_rig.gltf";
}

uint32_t rigNode(const eng::asset::ModelData& m, std::string_view name) {
    for (size_t i = 0; i < m.nodes.size(); ++i) {
        if (m.nodes[i].name == name) {
            return static_cast<uint32_t>(i);
        }
    }
    FAIL("no node " << std::string(name));
    return 0;
}

eng::scene::Pose posed(const eng::asset::ModelData& m, uint32_t animation, double t) {
    eng::scene::Pose p = eng::scene::restPose(m);
    const uint32_t a[] = {animation};
    eng::scene::applyAnimations(m, a, t, true, p);
    return p;
}

// walk full body + attack masked to spine (both at t).
std::vector<eng::AnimationLayer> walkAttack(uint32_t spine, double t, float attackWeight = 1.0f) {
    eng::AnimationLayer w;
    w.animation = kWalk;
    w.time = t;
    eng::AnimationLayer a;
    a.animation = kAttack;
    a.time = t;
    a.weight = attackWeight;
    a.maskRoots = {spine};
    return {w, a};
}

bool sameLayers(const std::vector<eng::AnimationLayer>& a, const std::vector<eng::AnimationLayer>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].animation != b[i].animation || a[i].time != b[i].time || a[i].loop != b[i].loop ||
            a[i].weight != b[i].weight || a[i].maskRoots != b[i].maskRoots || a[i].maskExclude != b[i].maskExclude) {
            return false;
        }
    }
    return true;
}

// Front camera on the rig (y 0.1 .. 1.8), far enough for the attack arms (z up to 0.6).
eng::Camera rigCamera() {
    eng::Camera c;
    c.position = {0.0f, 1.0f, 6.0f};
    c.target = {0.0f, 1.0f, 0.0f};
    c.yfov = 0.6f;
    c.znear = 0.5f;
    c.zfar = 50.0f;
    return c;
}

// Error{2} without calling error() on a value (a RED stub returning success must fail the check, not abort).
template <class R>
bool isError2(const R& r) {
    return !r.has_value() && r.error().exitCode == 2;
}

V3 jointPoint(const eng::scene::Pose& p, uint32_t node, eng::scene::Vec3 local) {
    const std::vector<eng::scene::Mat4> world = eng::scene::worldMatrices(p.nodes);
    const eng::scene::Vec3 o = eng::scene::transformPoint(world[node], local);
    return {o[0], o[1], o[2]};
}

} // namespace

TEST_SUITE("renderer.layers") {

TEST_CASE("nodes() / findNode on layered_rig; findNode(nope) and built-in scenes give Error{2}") {
    Fixture f = open(rigPath());
    const std::vector<eng::NodeInfo> nodes = f.r->nodes(f.scene);
    REQUIRE(nodes.size() == 8);
    CHECK(nodes[0].name == "body");
    CHECK(nodes[0].parent == -1);
    CHECK(nodes[1].name == "root");
    CHECK(nodes[1].parent == -1);
    CHECK(nodes[5].name == "spine");
    CHECK(nodes[5].parent == 2); // hips
    CHECK(nodes[6].parent == 5); // arm_L under spine
    auto spine = f.r->findNode(f.scene, "spine");
    REQUIRE(spine.has_value());
    CHECK(*spine == 5u);
    auto nope = f.r->findNode(f.scene, "nope");
    REQUIRE_FALSE(nope.has_value());
    CHECK(nope.error().exitCode == 2);
    // A built-in scene has no nodes and no layers.
    auto b = f.r->loadAsset("builtin:triangle");
    REQUIRE(b.has_value());
    auto bs = f.r->instantiate(*b);
    REQUIRE(bs.has_value());
    CHECK(f.r->nodes(*bs).empty());
    CHECK(isError2(f.r->findNode(*bs, "spine")));
    const std::vector<eng::AnimationLayer> one = walkAttack(5, 0.25);
    CHECK(isError2(f.r->setAnimationLayers(*bs, one)));
    CHECK(isError2(f.r->nodeWorldMatrix(*bs, 0)));
    CHECK(isError2(f.r->nodeWorldMatrix(f.scene, 8)));
    done(f);
}

TEST_CASE("setAnimationLayers: every Error{2} case leaves animationLayers() unchanged") {
    Fixture f = open(rigPath());
    CHECK(f.r->animationLayers(f.scene).empty());
    const std::vector<eng::AnimationLayer> good = walkAttack(5, 0.25, 0.5f);
    REQUIRE(f.r->setAnimationLayers(f.scene, good).has_value());
    REQUIRE(sameLayers(f.r->animationLayers(f.scene), good));
    const auto rejected = [&](std::vector<eng::AnimationLayer> bad, const char* what) {
        CAPTURE(what);
        auto r = f.r->setAnimationLayers(f.scene, bad);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
        CHECK(sameLayers(f.r->animationLayers(f.scene), good));
    };
    auto bad = good;
    bad[1].animation = 9;
    rejected(bad, "animation 9");
    bad = good;
    bad[1].maskRoots = {99};
    rejected(bad, "mask root 99");
    bad = good;
    bad[1].maskExclude = {8};
    rejected(bad, "mask exclude 8");
    bad = good;
    bad[0].time = std::nan("");
    rejected(bad, "NaN time");
    bad = good;
    bad[0].time = INFINITY;
    rejected(bad, "Inf time");
    bad = good;
    bad[1].weight = 1.5f;
    rejected(bad, "weight 1.5");
    bad = good;
    bad[1].weight = -0.1f;
    rejected(bad, "weight -0.1");
    bad = good;
    bad[1].weight = std::nanf("");
    rejected(bad, "NaN weight");
    // An empty list returns to the active-set mode.
    REQUIRE(f.r->setAnimationLayers(f.scene, {}).has_value());
    CHECK(f.r->animationLayers(f.scene).empty());
    done(f);
}

TEST_CASE("nodeWorldMatrix(arm_L) with layers = the CPU composition of the layered local transforms (1e-5)") {
    const eng::asset::ModelData m = loadModel(rigPath());
    const uint32_t spine = rigNode(m, "spine"), armL = rigNode(m, "arm_L");
    Fixture f = open(rigPath());
    // Before any frame: the t = 0 pose of the default set (walk starts at the rest pose).
    auto w0 = f.r->nodeWorldMatrix(f.scene, armL);
    REQUIRE(w0.has_value());
    const eng::scene::Mat4 rest0 = eng::scene::worldMatrices(eng::scene::restPose(m).nodes)[armL];
    for (int i = 0; i < 16; ++i) {
        CHECK(std::abs((*w0)[i] - rest0.m[i]) <= 1e-5f);
    }
    const double t = 0.3;
    REQUIRE(f.r->setAnimationLayers(f.scene, walkAttack(spine, t)).has_value());
    (void)render(f);
    // Composition: walk's local transforms everywhere, attack's on the spine subtree (spine, arm_L, arm_R).
    const eng::scene::Pose walk = posed(m, kWalk, t), attack = posed(m, kAttack, t);
    eng::scene::Pose mixed = walk;
    for (const char* n : {"spine", "arm_L", "arm_R"}) {
        mixed.nodes[rigNode(m, n)] = attack.nodes[rigNode(m, n)];
    }
    const eng::scene::Mat4 want = eng::scene::worldMatrices(mixed.nodes)[armL];
    auto got = f.r->nodeWorldMatrix(f.scene, armL);
    REQUIRE(got.has_value());
    for (int i = 0; i < 16; ++i) {
        CAPTURE(i);
        CHECK(std::abs((*got)[i] - want.m[i]) <= 1e-5f);
    }
    // ... and differs from walk alone there (the arm points forward).
    const eng::scene::Mat4 walkOnly = eng::scene::worldMatrices(walk.nodes)[armL];
    float d = 0.0f;
    for (int i = 0; i < 16; ++i) {
        d = std::max(d, std::abs((*got)[i] - walkOnly.m[i]));
    }
    CHECK(d > 0.1f);
    done(f);
}

TEST_CASE("render probes: layered differs from walk alone on arm_L and equals it (+-2) on leg_L") {
    const eng::asset::ModelData m = loadModel(rigPath());
    const uint32_t spine = rigNode(m, "spine"), armL = rigNode(m, "arm_L"), legL = rigNode(m, "leg_L");
    Fixture f = open(rigPath());
    const eng::Camera cam = rigCamera();
    f.r->setCamera(cam);
    const M4 vp = viewProj(cam, 1.0);
    const double t = 0.25;
    const eng::scene::Pose walk = posed(m, kWalk, t);
    // The middle of each hanging box in walk's pose (arm_L: down 0.4 of 0.6; leg_L: down 0.4 of 0.8).
    const auto armProbe = project(vp, jointPoint(walk, armL, {0.0f, -0.4f, 0.0f}));
    const auto legProbe = project(vp, jointPoint(walk, legL, {0.0f, -0.4f, 0.0f}));
    const uint32_t walkSet[] = {kWalk};
    REQUIRE(f.r->setActiveAnimations(f.scene, walkSet).has_value());
    f.r->setTime(t);
    const eng::Image walkImg = render(f);
    REQUIRE(f.r->setAnimationLayers(f.scene, walkAttack(spine, t)).has_value());
    f.r->setTime(5.0); // ignored in layered mode
    const eng::Image layImg = render(f);
    const auto wa = pixel(walkImg, armProbe[0], armProbe[1]), la = pixel(layImg, armProbe[0], armProbe[1]);
    const auto wl = pixel(walkImg, legProbe[0], legProbe[1]), ll = pixel(layImg, legProbe[0], legProbe[1]);
    CAPTURE(armProbe[0]);
    CAPTURE(armProbe[1]);
    CAPTURE(legProbe[0]);
    CAPTURE(legProbe[1]);
    CHECK_FALSE(isBackground(wa)); // walk: the hanging arm
    CHECK(isBackground(la));       // layered: the arm points forward (attack)
    CHECK_FALSE(isBackground(wl));
    for (int c = 0; c < 3; ++c) {
        CHECK(std::abs(wl[c] - ll[c]) <= 2); // the leg follows walk in both
    }
    // Clearing the layers returns to the active set at the current time.
    REQUIRE(f.r->setAnimationLayers(f.scene, {}).has_value());
    f.r->setTime(t);
    const eng::Image back = render(f);
    CHECK(back.rgba8 == walkImg.rgba8);
    done(f);
}

TEST_CASE("Review Focus 5: layers change, are cleared, and the scene is destroyed mid-play; validation 0") {
    Fixture f = open(rigPath());
    for (int i = 0; i < 20; ++i) {
        if (i % 4 == 0) {
            REQUIRE(f.r->setAnimationLayers(f.scene, walkAttack(5, 0.07 * i, (i % 8) ? 0.5f : 1.0f)).has_value());
        } else if (i % 4 == 2) {
            REQUIRE(f.r->setAnimationLayers(f.scene, {}).has_value());
        }
        f.r->setTime(0.05 * i);
        REQUIRE(f.r->renderFrame().has_value());
    }
    CHECK(f.r->validationErrorCount() == 0);
    REQUIRE(f.r->setAnimationLayers(f.scene, walkAttack(5, 0.2)).has_value());
    REQUIRE(f.r->renderFrame().has_value());
    f.r->destroyScene(f.scene);
    REQUIRE(f.r->renderFrame().has_value());
    CHECK(isError2(f.r->setAnimationLayers(f.scene, walkAttack(5, 0.2)))); // destroyed
    auto s2 = f.r->instantiate(f.asset);
    REQUIRE(s2.has_value());
    CHECK(f.r->animationLayers(*s2).empty()); // a new scene starts without layers
    for (int i = 0; i < 20; ++i) {
        REQUIRE(f.r->setAnimationLayers(*s2, walkAttack(5, 0.03 * i)).has_value());
        REQUIRE(f.r->renderFrame().has_value());
    }
    f.r->releaseAsset(f.asset);
    REQUIRE(f.r->renderFrame().has_value());
    CHECK(f.r->validationErrorCount() == 0);
    done(f);
}

} // TEST_SUITE

// --- plan F4 Task 7 Part B: the bench scene and FrameStats ----------------------------------------------------------

TEST_SUITE("renderer.anim.bench") {

TEST_CASE("fox-x10: 20 animations, the default set has 10; frameStats().animationCpuMs > 0 after an animated frame") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f04" / "fox-x10.gltf");
    CHECK(f.r->animations(f.scene).size() == 20); // 10 Survey copies, then 10 Walk copies
    CHECK(f.r->activeAnimations(f.scene).size() == 10);
    CHECK(f.r->frameStats().animationCpuMs == 0.0); // before the first frame
    f.r->setTime(0.5);
    (void)render(f);
    CHECK(f.r->frameStats().animationCpuMs > 0.0);
    (void)render(f); // same time: nothing re-posed
    CHECK(f.r->frameStats().animationCpuMs == 0.0);
    // Layered (Walk on copy 0, Survey on its spine): an animated frame again.
    auto spine = f.r->findNode(f.scene, "b_Spine01_02_c0");
    REQUIRE(spine.has_value());
    eng::AnimationLayer walk, survey;
    walk.animation = 10;
    walk.time = 0.4;
    survey.animation = 0;
    survey.time = 1.0;
    survey.maskRoots = {*spine};
    const eng::AnimationLayer layers[] = {walk, survey};
    REQUIRE(f.r->setAnimationLayers(f.scene, layers).has_value());
    (void)render(f);
    CHECK(f.r->frameStats().animationCpuMs > 0.0);
    done(f);
}

TEST_CASE("a static scene: frameStats().animationCpuMs is 0") {
    Fixture f = open(sample("Box"));
    f.r->setTime(1.0);
    (void)render(f);
    CHECK(f.r->frameStats().animationCpuMs == 0.0);
    done(f);
}

} // TEST_SUITE
