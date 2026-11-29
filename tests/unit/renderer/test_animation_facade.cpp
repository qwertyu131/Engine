// Animation through the renderer facade (plan F4 Task 3). The facade calls (setTime, animations, setActiveAnimations,
// activeAnimations, r.Animation.Loop) drive the renders; the expected positions come from the engine's CPU sampler
// (scene::applyAnimations + scene::worldMatrices, plan F4 Task 2) and the test's own camera model (FacadeTestUtil.h),
// never from a render. Links engine internals (the sampler), so it is its own target (renderer_animation_tests).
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
    if (backend != "vulkan" && backend != "d3d11" && backend != "d3d11-fl10_0") {
        std::printf("usage: renderer_animation_tests --backend=vulkan|d3d11|d3d11-fl10_0 [doctest options]\n");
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

