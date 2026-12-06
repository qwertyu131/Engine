// KHR_animation_pointer targets and glTF cameras through the renderer facade (plan F4 Task 5). Fixtures
// tests/assets/f04/pointer_*.gltf (scripts/make_f04_assets.py), normal mode, shadows off, magenta background; the
// expected material colours come from the engine's CPU sampler (scene::applyAnimations), never from a render.
//
//   pointer_light        a directional light's intensity 0 -> 10 (t 0 -> 1): the lit quad is brighter at t = 1 than at
//                        t = 0.1 by >= 40 (R+G+B), and lights() reports the animated intensity;
//   pointer_camera       camera 0's yfov 0.4 -> 1.2 through sceneCamera(0): the quad's pixel width at t = 0 is > 1.8 x
//                        its width at t = 1; sceneCamera(1) is Error{2};
//   pointer_material     baseColorFactor red -> green: the probe is red at t = 0.1, green at t = 1;
//   pointer_unsupported  a pointer to /nodes/0/name in two channels: loads, one warning "cannot animate /nodes/0/name";
//                        the KHR_materials_emissive_strength pointer (Off until plan F6 Task 3) now resolves, and its
//                        material has no KHR_materials_emissive_strength (no rest value): one warning "cannot animate
//                        <pointer>: the material has no KHR_materials_emissive_strength"; no "KHR_animation_pointer:
//                        <extension>" Off row; the three channels are ignored (AnimationInfo::ignoredChannels);
//                        renders. (The Sample-Assets with Off pointers require extensions the loader refuses before
//                        F6; tests/unit/scene/test_pointer.cpp resolves their pointers.)
//   Cameras              (Sample-Assets) sceneCamera(1) is orthographic (xmag = ymag = 1): the centre is not background;
//   AnimationPointerUVs  plan F6 Task 9 (no Off kind left): every channel of its animation resolves (ignoredChannels
//                        0), no "cannot animate" warning, no "KHR_animation_pointer: <extension>" row, the
//                        KHR_animation_pointer row On; the renders at t = 1.8 and 4.2 differ;
//   AnimatedColorsCube   at t = 0.5 and 2.0 the dominant channel of the cube-face probe is the dominant channel of the
//                        baseColorFactor applyAnimations samples, and the two probes differ; SceneInfo::features
//                        lists KHR_animation_pointer On.
#include <engine/Renderer.h>

#include "asset/GltfLoader.h"
#include "scene/Animation.h"
#include "scene/Scene.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "FacadeTestUtil.h"

using namespace facade_test;

namespace {

std::filesystem::path f04(const char* name) {
    return u8(ENG_TEST_ASSET_DIR) / "f04" / name;
}

// Normal mode with the punctual lights dominant: dim IBL, no shadows. Restored on scope exit (cvars are process-wide).
struct PointerCVars {
    eng::Renderer& r;
    explicit PointerCVars(eng::Renderer& renderer) : r(renderer) {
        REQUIRE(r.settings().set("r.IBL.Intensity", "0.1"));
        REQUIRE(r.settings().set("r.Shadow.Enable", "0"));
    }
    ~PointerCVars() {
        (void)r.settings().set("r.IBL.Intensity", "1");
        (void)r.settings().set("r.Shadow.Enable", "1");
    }
};

eng::Image renderAt(Fixture& f, double t) {
    f.r->setTime(t);
    return render(f);
}

int sum(const std::array<int, 3>& p) {
    return p[0] + p[1] + p[2];
}

// Width (pixels) of the non-background run through the image centre on the middle row.
int centreRowWidth(const eng::Image& img) {
    const int y = int(img.height) / 2;
    int n = 0;
    for (int x = 0; x < int(img.width); ++x) {
        n += isBackground(pixel(img, x, y)) ? 0 : 1;
    }
    return n;
}

int dominant(float r, float g, float b) {
    return r >= g && r >= b ? 0 : (g >= b ? 1 : 2);
}
int dominant(const std::array<int, 3>& p) {
    return dominant(float(p[0]), float(p[1]), float(p[2]));
}

const eng::FeatureStatus* feature(const eng::SceneInfo& info, std::string_view name) {
    for (const eng::FeatureStatus& f : info.features) {
        if (f.feature == name) {
            return &f;
        }
    }
    return nullptr;
}

} // namespace

TEST_SUITE("renderer.pointer") {

TEST_CASE("pointer_light: the animated intensity lights the quad (t = 1 brighter than t = 0.1 by >= 40)") {
    Fixture f = open(f04("pointer_light.gltf"));
    PointerCVars cv(*f.r);
    const eng::Image dim = renderAt(f, 0.1);
    const std::vector<eng::LightInfo> l0 = f.r->lights(f.scene);
    const eng::Image lit = renderAt(f, 1.0);
    const std::vector<eng::LightInfo> l1 = f.r->lights(f.scene);
    const auto p0 = pixel(dim, kSize / 2, kSize / 2), p1 = pixel(lit, kSize / 2, kSize / 2);
    CAPTURE(sum(p0));
    CAPTURE(sum(p1));
    MESSAGE("pointer_light probe R+G+B: t = 0.1 ", sum(p0), ", t = 1 ", sum(p1));
    CHECK_FALSE(isBackground(p0));
    CHECK(sum(p1) >= sum(p0) + 40);
    REQUIRE(l0.size() == 1);
    REQUIRE(l1.size() == 1);
    CHECK(l0[0].intensity == doctest::Approx(1.0));
    CHECK(l1[0].intensity == doctest::Approx(10.0));
    done(f);
}

TEST_CASE("pointer_camera: sceneCamera(0) follows the animated yfov; width at t = 0 > 1.8 x width at t = 1") {
    Fixture f = open(f04("pointer_camera.gltf"));
    PointerCVars cv(*f.r);
    REQUIRE(f.r->sceneCameraCount(f.scene) == 1);
    const auto bad = f.r->sceneCamera(f.scene, 1);
    REQUIRE_FALSE(bad.has_value());
    CHECK(bad.error().exitCode == 2);
    int widths[2] = {0, 0};
    const double times[2] = {0.0, 1.0};
    for (int i = 0; i < 2; ++i) {
        f.r->setTime(times[i]);
        auto cam = f.r->sceneCamera(f.scene, 0);
        REQUIRE_MESSAGE(cam.has_value(), (cam ? std::string() : cam.error().message));
        CHECK(cam->projection == eng::Camera::Projection::Perspective);
        CHECK(cam->yfov == doctest::Approx(i == 0 ? 0.4 : 1.2));
        CHECK(cam->position[2] == doctest::Approx(5.0));
        CHECK(cam->target[2] < cam->position[2]); // looks down -Z
        f.r->setCamera(*cam);
        widths[i] = centreRowWidth(render(f));
    }
    MESSAGE("pointer_camera centre-row width: t = 0 ", widths[0], " px, t = 1 ", widths[1], " px");
    CHECK(widths[1] > 10);
    CHECK(widths[0] > 1.8 * widths[1]);
    done(f);
}

TEST_CASE("pointer_material: baseColorFactor red at t = 0.1, green at t = 1") {
    Fixture f = open(f04("pointer_material.gltf"));
    PointerCVars cv(*f.r);
    const auto red = pixel(renderAt(f, 0.1), kSize / 2, kSize / 2);
    const auto green = pixel(renderAt(f, 1.0), kSize / 2, kSize / 2);
    CAPTURE(red[0]);
    CAPTURE(red[1]);
    CAPTURE(green[0]);
    CAPTURE(green[1]);
    CHECK(isRed(red));
    CHECK(isGreen(green));
    done(f);
}

// Plan F6 Task 2: tests/assets/f06/pointer_uv_offset.gltf (scripts/make_f06_assets.py): KHR_texture_transform offset of
// the base colour texture animated (0, 0) -> (1, 0) over 2 s; the quad centre samples the red texel at t = 0.1 and the green
// one at t = 1; SceneInfo::features lists the material pointer kind On (no Off entry for KHR_texture_transform).
TEST_CASE("pointer_uv_offset: KHR_texture_transform offset pointer moves the probe from red (t = 0.1) to green (t = 1)") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "pointer_uv_offset.gltf");
    PointerCVars cv(*f.r);
    const auto red = pixel(renderAt(f, 0.1), kSize / 2, kSize / 2);
    const auto green = pixel(renderAt(f, 1.0), kSize / 2, kSize / 2);
    CAPTURE(red[0]);
    CAPTURE(red[1]);
    CAPTURE(green[0]);
    CAPTURE(green[1]);
    CHECK(isRed(red));
    CHECK(isGreen(green));
    const eng::SceneInfo si = f.r->sceneInfo(f.scene);
    CHECK(feature(si, "KHR_animation_pointer: KHR_texture_transform") == nullptr);
    const eng::FeatureStatus* on = feature(si, "KHR_animation_pointer");
    REQUIRE(on);
    CHECK(on->state == eng::FeatureState::On);
    CHECK(on->detail == "material properties");
    const std::vector<eng::AnimationInfo> anims = f.r->animations(f.scene);
    REQUIRE(anims.size() == 1);
    CHECK(anims[0].ignoredChannels == 0);
    done(f);
}

// Plan F6 Task 5: tests/assets/f06/pointer_sheen.gltf (scripts/make_f06_assets.py): a black, rough quad whose
// KHR_materials_sheen sheenColorFactor is animated (0, 0, 0) -> (0, 1, 0) over t = 0..1 through KHR_animation_pointer.
// The IBL sheen term (getIBLRadianceCharlie x sheenColor) turns the quad green: at t = 1 its green excess over red is
// at least 20 above the excess at t = 0.1 (0.1 x the colour), and the pointer resolves (no Off row, no ignored channel).
TEST_CASE("pointer_sheen: KHR_materials_sheen sheenColorFactor pointer turns the probe green (t = 0.1 -> t = 1)") {
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f06" / "pointer_sheen.gltf");
    REQUIRE(f.r->settings().set("r.Shadow.Enable", "0"));
    const auto early = pixel(renderAt(f, 0.1), kSize / 2, kSize / 2);
    const auto late = pixel(renderAt(f, 1.0), kSize / 2, kSize / 2);
    (void)f.r->settings().set("r.Shadow.Enable", "1");
    CAPTURE(early[0]);
    CAPTURE(early[1]);
    CAPTURE(late[0]);
    CAPTURE(late[1]);
    CHECK(late[1] - late[0] >= early[1] - early[0] + 20);
    const eng::SceneInfo si = f.r->sceneInfo(f.scene);
    CHECK(feature(si, "KHR_animation_pointer: KHR_materials_sheen") == nullptr);
    const eng::FeatureStatus* on = feature(si, "KHR_animation_pointer");
    REQUIRE(on);
    CHECK(on->state == eng::FeatureState::On);
    const std::vector<eng::AnimationInfo> anims = f.r->animations(f.scene);
    REQUIRE(anims.size() == 1);
    CHECK(anims[0].ignoredChannels == 0);
    done(f);
}

TEST_CASE("pointer_unsupported: loads, warns once per pointer, no Off row (F6 Task 3), every channel ignored, renders") {
    Fixture f = open(f04("pointer_unsupported.gltf"));
    const eng::AssetInfo* info = f.r->assetInfo(f.asset);
    REQUIRE(info);
    size_t warnings = 0;
    for (const std::string& m : info->messages) {
        if (m.starts_with("[warning]") && m.find("cannot animate /nodes/0/name") != std::string::npos) {
            ++warnings;
        }
    }
    CHECK(warnings == 1);
    const std::string esPointer = "/materials/0/extensions/KHR_materials_emissive_strength/emissiveStrength";
    CHECK(std::count_if(info->messages.begin(), info->messages.end(), [&](const std::string& m) {
              return m.starts_with("[warning]") &&
                     m.find("cannot animate " + esPointer + ": the material has no KHR_materials_emissive_strength") !=
                         std::string::npos;
          }) == 1);
    const std::vector<eng::AnimationInfo> anims = f.r->animations(f.scene);
    REQUIRE(anims.size() == 1);
    CHECK(anims[0].channels == 3);
    CHECK(anims[0].ignoredChannels == 3);
    const eng::SceneInfo si = f.r->sceneInfo(f.scene);
    CHECK(feature(si, "KHR_animation_pointer: KHR_materials_emissive_strength") == nullptr); // resolves since Task 3
    CHECK(feature(si, "KHR_animation_pointer") == nullptr); // nothing it animates
    CHECK_FALSE(isBackground(pixel(renderAt(f, 0.5), kSize / 2, kSize / 2)));
    done(f);
}

TEST_CASE("Cameras: sceneCamera(1) is orthographic and sees the model; sceneCamera(0) perspective, aspectRatio 1") {
    Fixture f = open(sample("Cameras"));
    REQUIRE(f.r->sceneCameraCount(f.scene) == 2);
    auto persp = f.r->sceneCamera(f.scene, 0);
    REQUIRE(persp.has_value());
    CHECK(persp->projection == eng::Camera::Projection::Perspective);
    CHECK(persp->aspectRatio == doctest::Approx(1.0));
    CHECK(persp->yfov == doctest::Approx(0.7));
    auto ortho = f.r->sceneCamera(f.scene, 1);
    REQUIRE(ortho.has_value());
    CHECK(ortho->projection == eng::Camera::Projection::Orthographic);
    CHECK(ortho->xmag == doctest::Approx(1.0));
    CHECK(ortho->ymag == doctest::Approx(1.0));
    CHECK(ortho->position[0] == doctest::Approx(0.5));
    CHECK(ortho->position[2] == doctest::Approx(3.0));
    f.r->setCamera(*ortho);
    const eng::Image o = render(f);
    CHECK_FALSE(isBackground(pixel(o, kSize / 2, kSize / 2)));
    f.r->setCamera(*persp);
    const eng::Image p = render(f);
    CHECK_FALSE(isBackground(pixel(p, kSize / 2, kSize / 2)));
    CHECK(o.rgba8 != p.rgba8);
    done(f);
}

TEST_CASE("AnimatedColorsCube: the probe's dominant channel is the sampled baseColorFactor's (t = 0.5, 2.0)") {
    const auto path = sample("AnimatedColorsCube");
    auto model = eng::asset::loadGltf(path, eng::asset::LoadOptions{}, nullptr);
    REQUIRE(model.has_value());
    int material = -1;
    for (const eng::asset::Animation& a : model->animations) {
        for (const eng::asset::AnimationChannel& c : a.channels) {
            const eng::scene::PointerTarget t = eng::scene::channelTarget(*model, a, c);
            if (t.kind == eng::scene::PointerTarget::Kind::MaterialBaseColorFactor) {
                material = t.index;
            }
        }
    }
    REQUIRE(material >= 0);
    // The probe: the projected animated origin of the node whose mesh uses that material (the other cubes keep fixed
    // colours).
    int node = -1;
    for (size_t n = 0; n < model->nodes.size() && node < 0; ++n) {
        const int mesh = model->nodes[n].mesh;
        if (mesh < 0) {
            continue;
        }
        for (const eng::asset::Primitive& p : model->meshes[size_t(mesh)].primitives) {
            node = p.material == material ? int(n) : node;
        }
    }
    REQUIRE(node >= 0);
    Fixture f = open(path);
    const M4 vp = viewProj(f.camera, 1.0);
    std::array<int, 3> probes[2]{};
    const double times[2] = {0.5, 2.0};
    for (int i = 0; i < 2; ++i) {
        eng::scene::Pose pose = eng::scene::restPose(*model);
        eng::scene::applyAnimations(*model, eng::scene::defaultAnimationSet(*model), times[i], true, pose);
        const auto& bc = pose.materials[size_t(material)].baseColorFactor;
        // The cube moves too (translation / rotation channels): its animated origin.
        const eng::scene::Vec3 o = eng::scene::transformPoint(eng::scene::worldMatrices(pose.nodes)[size_t(node)], {0, 0, 0});
        const auto px = project(vp, {o[0], o[1], o[2]});
        probes[i] = pixel(renderAt(f, times[i]), px[0], px[1]);
        CAPTURE(times[i]);
        CAPTURE(bc[0]);
        CAPTURE(bc[1]);
        CAPTURE(bc[2]);
        CAPTURE(probes[i][0]);
        CAPTURE(probes[i][1]);
        CAPTURE(probes[i][2]);
        CHECK_FALSE(isBackground(probes[i]));
        CHECK(dominant(probes[i]) == dominant(bc[0], bc[1], bc[2]));
    }
    CHECK(probes[0] != probes[1]);
    const eng::SceneInfo si = f.r->sceneInfo(f.scene);
    const eng::FeatureStatus* on = feature(si, "KHR_animation_pointer");
    REQUIRE(on);
    CHECK(on->state == eng::FeatureState::On);
    done(f);
}

TEST_CASE("AnimationPointerUVs: every channel resolved, no Off row, no warning (plan F6 Task 9)") {
    Fixture f = open(sample("AnimationPointerUVs"));
    const eng::AssetInfo* info = f.r->assetInfo(f.asset);
    REQUIRE(info);
    for (const std::string& m : info->messages) {
        CAPTURE(m);
        CHECK(m.find("cannot animate") == std::string::npos);
        CHECK(m.find("renders from") == std::string::npos);
    }
    const std::vector<eng::AnimationInfo> anims = f.r->animations(f.scene);
    REQUIRE_FALSE(anims.empty());
    for (const eng::AnimationInfo& a : anims) {
        CAPTURE(a.name);
        CHECK(a.channels > 0);
        CHECK(a.ignoredChannels == 0);
    }
    const eng::SceneInfo si = f.r->sceneInfo(f.scene);
    for (const eng::FeatureStatus& row : si.features) {
        CAPTURE(row.feature);
        CHECK_FALSE(row.feature.starts_with("KHR_animation_pointer: "));
    }
    const eng::FeatureStatus* on = feature(si, "KHR_animation_pointer");
    REQUIRE(on);
    CHECK(on->state == eng::FeatureState::On);
    const eng::Image a = renderAt(f, 1.8);
    const eng::Image b = renderAt(f, 4.2);
    CHECK(a.rgba8 != b.rgba8);
    done(f);
}

} // TEST_SUITE
