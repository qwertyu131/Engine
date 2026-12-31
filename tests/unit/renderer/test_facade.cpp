// Renderer facade (plan F3 Task 4, spec K-D). Uses ONLY include/engine/*.h (the K-D rule the apps follow; the target
// has no engine-internal include path) plus nlohmann/json for the test's own reading of the glTF files.
//
//   renderer_unit_tests --backend=vulkan|d3d11|d3d12|d3d11-fl10_0 [doctest options]
//   (one ctest entry per backend configuration, exit 77 = absent; d3d11-fl10_0 = D3D11 capped at FL10_0 = T0: SM 4.0
//   shaders, the skin cbuffer, morph targets as vertex attributes)
//
// Every case renders offscreen with r.Background=Color (magenta, r.Background.Color) so "background" is a known colour,
// and checks the validation message count is 0. Probes come from the assets' design, never from a render:
//   BoxTextured          the centre pixel is not background (the box covers the fit camera's centre);
//   OrientationTest      each arrow seen from outside its face: a point on its shaft (the node transform applied to a
//                        point of its mesh, the camera's projection computed here) has the arrow's colour; quaternion
//                        arrows (X1, Y1, Z1) and matrix arrows (X2, Y2, Z2);
//   NegativeScaleTest    CheckAndX.png: green checks show on correctly culled faces, red X marks only on wrongly culled
//                        ones (README); red-X pixels ~ 0, green pixels present;
//   AlphaBlendModeTest   AlphaBlendLabels.png: green checks / red X decals show checks only when OPAQUE / BLEND / MASK
//                        are right (README): no red-X pixel, every test column shows green;
//   f03/alpha            MASK and BLEND over the bare background (AlphaBlendModeTest's cut-outs show its marble bed,
//                        not the background): the cut-out is the background, the blend a half / half mix;
//   SimpleSkin, RecursiveSkeletons  rest pose with skinning renders (something drawn), validation 0;
//   f03/rest             a quad displaced +2 in x by a skin (joint translated) or a morph target (weight 0.5 of +4):
//                        drawn at the displaced place, nothing at the origin;
//   f03/colorspace/emissive_view  the renderer's slot -> view table (Review Focus 3): an emissive texture sampled
//                        midway equals the emissiveFactor of its sRGB-decoded midpoint;
//   f03/colorspace/slot_views  the same for baseColor (sRGB view: texture quad = factor quad) and occlusion (linear
//                        view: a 2 x 1 texture's midpoint = a 1 x 1 texture of that value);
//   f03/colorspace/mr_normal_views  the same for metallicRoughness and normal (linear views: a 2 x 1 texture's
//                        midpoint = a 1 x 1 texture of that value);
//   f03/missing          Review Focus 4: no material (default material), no normals, no tangents with a normal map, no
//                        UVs with a texture: each drawn; non-finite tangent input: renders with validation 0.
//   versionString()      the version of Version.h (plan F7 Task 9);
//   nativeHandles()      the device and queue of the backend, nothing of another backend, all null after finish().
// Every case ends with finish() (every GPU object released, GPU idle) and validation 0.
#include <engine/Renderer.h>
#include <engine/Version.h>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

#include "FacadeTestUtil.h"
#include "RendererTestMain.h"

using namespace facade_test;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_unit_tests",
                                       {"vulkan", "d3d11", "d3d12", "metal", "d3d11-fl10_0"}, g_desc);
}

TEST_SUITE("renderer.facade") {

TEST_CASE("BoxTextured.glb: create -> load -> instantiate -> fit -> render -> readback; the centre is the box") {
    Fixture f = open(sample("BoxTextured", "glTF-Binary"));
    const eng::SceneInfo info = f.r->sceneInfo(f.scene);
    CHECK(info.drawCount == 1);
    CHECK(info.extentsValid);
    const eng::Image img = render(f);
    CHECK_FALSE(isBackground(pixel(img, kSize / 2, kSize / 2)));
    CHECK(isBackground(pixel(img, 1, 1))); // the fit camera leaves a margin around the box
    done(f);
}

TEST_CASE("OrientationTest: every arrow's shaft is where its node transform puts it (quaternions and matrices)") {
    const std::filesystem::path file = sample("OrientationTest");
    Fixture f = open(file);
    const nlohmann::json d = readJson(file);
    struct Arrow {
        const char* node;
        std::array<double, 3> shaft; // a point inside the arrow mesh's shaft, mesh space (accessor min / max: the
                                     // X / Z arrows run along +Y from -1 to 3, the Y arrows along Z)
        bool (*colour)(const std::array<int, 3>&);
    };
    const auto red = [](const std::array<int, 3>& p) { return p[0] > 40 && p[0] > 2 * p[1] && p[0] > 2 * p[2]; };
    const auto green = [](const std::array<int, 3>& p) { return p[1] > 40 && p[1] > 2 * p[0] && p[1] > 2 * p[2]; };
    const auto blue = [](const std::array<int, 3>& p) { return p[2] > 40 && p[2] > 2 * p[0] && p[2] > 2 * p[1]; };
    const auto cyan = [](const std::array<int, 3>& p) { return p[1] > 40 && p[2] > 40 && p[1] > 2 * p[0] && p[2] > 2 * p[0]; };
    const auto magenta = [](const std::array<int, 3>& p) { return p[0] > 40 && p[2] > 40 && p[0] > 2 * p[1] && p[2] > 2 * p[1]; };
    const auto yellow = [](const std::array<int, 3>& p) { return p[0] > 40 && p[1] > 40 && p[0] > 2 * p[2] && p[1] > 2 * p[2]; };
    // MatX1 red, MatX2 cyan, MatY1 green, MatY2 magenta, MatZ1 blue, MatZ2 yellow (materials of the file).
    const Arrow arrows[] = {{"ArrowX1", {0, 1.5, 0}, red},   {"ArrowX2", {0, 1.5, 0}, cyan},
                            {"ArrowY1", {0, 0, -1.5}, green}, {"ArrowY2", {0, 0, 1.5}, magenta},
                            {"ArrowZ1", {0, 1.5, 0}, blue},  {"ArrowZ2", {0, 1.5, 0}, yellow}};
    for (const Arrow& a : arrows) {
        const std::string arrow = a.node;
        CAPTURE(arrow);
        const auto& nodes = d.at("nodes");
        const auto it = std::find_if(nodes.begin(), nodes.end(),
                                     [&](const nlohmann::json& n) { return n.value("name", "") == a.node; });
        REQUIRE(it != nodes.end());
        const M4 world = nodeMatrix(*it); // arrows are root nodes of the scene
        const V3 shaftWorld = xform(world, {a.shaft[0], a.shaft[1], a.shaft[2]});
        // Look at the arrow's cube face from outside: from 4 x the face centre (the node's translation), at the cube.
        const V3 face{world[12], world[13], world[14]};
        eng::Camera c = f.camera;
        c.position = {float(face[0] * 4), float(face[1] * 4), float(face[2] * 4)};
        c.target = {0, 0, 0};
        c.up = std::abs(face[1]) > 0.5 ? std::array<float, 3>{0, 0, -1} : std::array<float, 3>{0, 1, 0};
        f.r->setCamera(c);
        const eng::Image img = render(f);
        const auto px = project(viewProj(c, 1.0), shaftWorld);
        CAPTURE(px[0]);
        CAPTURE(px[1]);
        const auto p = pixel(img, px[0], px[1]);
        CAPTURE(p[0]);
        CAPTURE(p[1]);
        CAPTURE(p[2]);
        CHECK(a.colour(p));
    }
    done(f);
}

TEST_CASE("NegativeScaleTest: green checks shown, no red X (negative determinant flips the front face)") {
    Fixture f = open(sample("NegativeScaleTest"));
    const eng::Image img = render(f);
    const size_t red = count(img, isRed), green = count(img, isGreen);
    MESSAGE("NegativeScaleTest: red-X pixels " << red << ", green-check pixels " << green);
    CHECK(red == 0);
    CHECK(green >= 200); // six checks (front / back / sample x scale 1 / -1), about 80 pixels each at 384 x 384
    done(f);
}

TEST_CASE("AlphaBlendModeTest: every column shows its green check, no red X") {
    // AlphaBlendLabels.png (README): under each test quad a decal shows a green check when OPAQUE / BLEND / MASK
    // (cutoff 0.25, default 0.5, 0.75) is applied right, and a red X otherwise.
    // 1024 x 1024: the label checks are a few pixels wide at the fit camera's distance.
    constexpr uint32_t size = 1024;
    const std::filesystem::path file = sample("AlphaBlendModeTest");
    Fixture f = open(file);
    f.r->resize(size, size);
    const eng::Image img = render(f, size);
    const size_t red = count(img, isRed);
    MESSAGE("AlphaBlendModeTest: red-X pixels " << red << ", green-check pixels " << count(img, isGreen));
    CHECK(red == 0);
    // One column per test node (translation x = -3, -1.5, 0, 1.5, 3): a band +-0.75 around it, projected.
    const nlohmann::json d = readJson(file);
    const M4 vp = viewProj(f.camera, 1.0);
    for (const char* nodeName : {"TestOpaque", "TestBlend", "TestCutoff25", "TestCutoffDefault", "TestCutoff75"}) {
        const std::string node = nodeName;
        CAPTURE(node);
        const auto& nodes = d.at("nodes");
        const auto it = std::find_if(nodes.begin(), nodes.end(),
                                     [&](const nlohmann::json& n) { return n.value("name", "") == node; });
        REQUIRE(it != nodes.end());
        const double x = it->value("translation", std::vector<double>{0, 0, 0})[0];
        const int x0 = project(vp, {x - 0.75, 0.0, 0.0}, size)[0], x1 = project(vp, {x + 0.75, 0.0, 0.0}, size)[0];
        size_t green = 0;
        for (int px = std::max(0, x0); px < std::min(int(size), x1); ++px) {
            for (uint32_t py = 0; py < size; ++py) {
                green += isGreen(pixel(img, px, int(py))) ? 1 : 0;
            }
        }
        CAPTURE(green);
        CHECK(green >= 8);
    }
    done(f);
}

TEST_CASE("MASK cuts below alphaCutoff to the background; BLEND mixes with it (tests/assets/f03/alpha)") {
    // scripts/make_f03_assets.py: quad A (x -1.1 .. -0.1) MASK 0.5, left texel alpha 0, right texel alpha 1 (green);
    // quad B (x 0.1 .. 1.1) BLEND, baseColorFactor (0, 0, 1, 0.5). Over the magenta background (nothing behind).
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "alpha" / "mask_and_blend.gltf");
    const eng::Image img = render(f);
    const M4 vp = viewProj(f.camera, 1.0);
    const auto at = [&](double x, double y) {
        const auto px = project(vp, {x, y, 0.0});
        return pixel(img, px[0], px[1]);
    };
    const auto cut = at(-0.85, 0.0), kept = at(-0.35, 0.0), mixed = at(0.6, 0.0);
    CAPTURE(cut[0]);
    CAPTURE(kept[1]);
    CAPTURE(mixed[0]);
    CAPTURE(mixed[1]);
    CAPTURE(mixed[2]);
    CHECK(isBackground(cut));
    CHECK(isGreen(kept));
    // 50 % blend of a blue surface over magenta (255, 0, 255) in the target's encoded values: red ~ 255 / 2.
    CHECK_FALSE(isBackground(mixed));
    CHECK(mixed[0] >= 90);
    CHECK(mixed[0] <= 170);
    CHECK(mixed[2] >= 200);
    CHECK(mixed[1] <= 40);
    done(f);
}

TEST_CASE("skinned rest pose renders: SimpleSkin, RecursiveSkeletons") {
    for (const char* model : {"SimpleSkin", "RecursiveSkeletons"}) {
        const std::string name = model;
        CAPTURE(name);
        Fixture f = open(sample(model));
        const eng::Image img = render(f);
        size_t drawn = 0;
        for (uint32_t y = 0; y < img.height; ++y) {
            for (uint32_t x = 0; x < img.width; ++x) {
                drawn += isBackground(pixel(img, int(x), int(y))) ? 0 : 1;
            }
        }
        MESSAGE(std::string(model) << ": " << drawn << " non-background pixels");
        CHECK(drawn > 500);
        done(f);
    }
}

TEST_CASE("Review Focus 4: missing material / normals / tangents / UVs each render") {
    // f03/missing (scripts/make_f03_assets.py): one triangle (0, 0, 0) (1, 0, 0) (0, 1, 0) facing +Z; the fit camera
    // looks at it from +Z, so its centroid is drawn whatever the loader generated for it.
    for (const char* name : {"no_material", "no_normals", "no_tangents_normal_map", "no_uv_with_texture"}) {
        const std::string file = std::string(name) + ".gltf";
        CAPTURE(file);
        Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "missing" / u8(file));
        const eng::Image img = render(f);
        const M4 vp = viewProj(f.camera, 1.0);
        const auto px = project(vp, {1.0 / 3.0, 1.0 / 3.0, 0.0});
        const auto p = pixel(img, px[0], px[1]);
        CAPTURE(p[0]);
        CAPTURE(p[1]);
        CAPTURE(p[2]);
        CHECK_FALSE(isBackground(p));
        if (file == "no_material.gltf") {
            // The glTF default material (white base colour, metallic 1, roughness 1): grey, lit by the IBL.
            CHECK(std::abs(p[0] - p[1]) <= 24);
            CHECK(std::abs(p[1] - p[2]) <= 24);
        }
        done(f);
    }
    // NaN / Inf position and UV of one vertex with a normal map and no TANGENT: loads, renders, validation 0.
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "missing" / "nonfinite_tangent_input.gltf");
    (void)render(f);
    done(f);
}

TEST_CASE("rest pose: a skin and a morph target move the quad +2 in x (tests/assets/f03/rest)") {
    for (const char* name : {"skin_quad.gltf", "morph_quad.gltf"}) {
        const std::string file = name;
        CAPTURE(file);
        Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "rest" / u8(file));
        // The fit camera frames the undeformed quad (Sample-Viewer extents ignore skins and morphs); this camera sees
        // both the origin and x = 2.
        eng::Camera c;
        c.position = {1.0f, 0.0f, 6.0f};
        c.target = {1.0f, 0.0f, 0.0f};
        c.yfov = 0.785398163f;
        c.znear = 0.1f;
        c.zfar = 100.0f;
        f.r->setCamera(c);
        const eng::Image img = render(f);
        const M4 vp = viewProj(c, 1.0);
        const auto moved = project(vp, {2.0, 0.0, 0.0}), origin = project(vp, {0.0, 0.0, 0.0});
        const auto pm = pixel(img, moved[0], moved[1]), po = pixel(img, origin[0], origin[1]);
        CAPTURE(pm[0]);
        CAPTURE(po[0]);
        CHECK_FALSE(isBackground(pm));
        CHECK(isBackground(po));
        done(f);
    }
}

TEST_CASE("animations are sampled at t = 0, the fit camera frames the rest pose (tests/assets/f03/rest/anim_quad)") {
    // Plan F3 Task 6 (refgen: every animation not overlapping an earlier one, at t = 0): the quad rests at the origin,
    // animation 0 puts it at (2, 0, 0) at t = 0 (its first key at t = 1 s, clamped), animation 1 (same target) is not
    // played. The fit camera looks at the rest pose: target (0, 0, 0).
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "rest" / "anim_quad.gltf");
    CHECK(std::abs(f.camera.target[0]) < 1e-5f);
    eng::Camera c;
    c.position = {1.0f, 0.0f, 6.0f};
    c.target = {1.0f, 0.0f, 0.0f};
    c.yfov = 0.785398163f;
    c.znear = 0.1f;
    c.zfar = 100.0f;
    f.r->setCamera(c);
    const eng::Image img = render(f);
    const M4 vp = viewProj(c, 1.0);
    const auto moved = project(vp, {2.0, 0.0, 0.0}), origin = project(vp, {0.0, 0.0, 0.0}),
               other = project(vp, {-3.0, 0.0, 0.0});
    CHECK_FALSE(isBackground(pixel(img, moved[0], moved[1])));
    CHECK(isBackground(pixel(img, origin[0], origin[1])));
    CHECK(isBackground(pixel(img, other[0], other[1])));
    done(f);
}

TEST_CASE("Review Focus 3 in the renderer: the emissive texture's view decodes sRGB before filtering") {
    // f03/colorspace/emissive_view.gltf: quad A emits emissiveFactor (0, srgbToLinear(188 / 255) / 2, 0); quad B emits
    // its 2 x 1 texture (0, 0, 0) - (0, 188, 0) sampled midway with emissiveFactor 1. Same black base, same normal: both
    // must give the same pixel. GpuModel's slot table makes emissive an sRGB view; a linear view makes B brighter.
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "colorspace" / "emissive_view.gltf");
    const eng::Image img = render(f);
    const M4 vp = viewProj(f.camera, 1.0);
    const auto pa = project(vp, {-0.6, 0.0, 0.0}), pb = project(vp, {0.6, 0.0, 0.0});
    const auto a = pixel(img, pa[0], pa[1]), b = pixel(img, pb[0], pb[1]);
    MESSAGE("emissive factor quad " << a[0] << "," << a[1] << "," << a[2] << " / texture quad " << b[0] << "," << b[1]
                                    << "," << b[2]);
    CHECK_FALSE(isBackground(a));
    CHECK(std::abs(a[1] - b[1]) <= 3);
    CHECK(std::abs(a[0] - b[0]) <= 3);
    CHECK(std::abs(a[2] - b[2]) <= 3);
    done(f);
}

TEST_CASE("Review Focus 3 in the renderer: baseColor is an sRGB view, occlusion a linear view") {
    // f03/colorspace/slot_views.gltf (scripts/make_f03_assets.py): top row = baseColor factor quad A vs baseColor
    // texture quad B, bottom row = 1 x 1 occlusion quad C vs 2 x 1 occlusion midpoint quad D; each pair matches only
    // when GpuModel's slot table gives baseColor an sRGB view and occlusion a linear (UNORM) view. A distant
    // camera with a narrow field keeps the view vectors of the probes (+-0.6, +-0.6) nearly equal.
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "colorspace" / "slot_views.gltf");
    eng::Camera c;
    c.position = {0.0f, 0.0f, 40.0f};
    c.target = {0.0f, 0.0f, 0.0f};
    c.yfov = 2.0f * std::atan(1.4f / 40.0f);
    c.znear = 1.0f;
    c.zfar = 100.0f;
    f.r->setCamera(c);
    const eng::Image img = render(f);
    const M4 vp = viewProj(c, 1.0);
    const auto probe = [&](double x, double y) {
        const auto p = project(vp, {x, y, 0.0});
        return pixel(img, p[0], p[1]);
    };
    const auto a = probe(-0.6, 0.6), b = probe(0.6, 0.6), cq = probe(-0.6, -0.6), d = probe(0.6, -0.6);
    MESSAGE("baseColor factor " << a[0] << "," << a[1] << "," << a[2] << " / texture " << b[0] << "," << b[1] << ","
                                << b[2]);
    MESSAGE("occlusion 1 x 1 " << cq[0] << "," << cq[1] << "," << cq[2] << " / 2 x 1 midpoint " << d[0] << ","
                               << d[1] << "," << d[2]);
    for (const auto& p : {a, b, cq, d}) {
        CHECK_FALSE(isBackground(p));
    }
    for (int ch = 0; ch < 3; ++ch) {
        CAPTURE(ch);
        CHECK(std::abs(a[ch] - b[ch]) <= 3);
        CHECK(std::abs(cq[ch] - d[ch]) <= 3);
    }
    done(f);
}

// Plan F4 Task 1 carry-over 6: quad A's metallicRoughness texel / base colour (make_f03_assets.py) make the swap
// visible: correct (linear) view 183,141,49; with GpuModel's srgbSlot[metallicRoughness] mutated to sRGB 173,142,55
// (red 10 >= 3 x the tolerance 3; vulkan, d3d11 and d3d11-fl10_0 alike, 2026-11-28).
TEST_CASE("Review Focus 3 in the renderer: metallicRoughness and normal are linear views (MR quad A linear 183,141,49 "
          "vs sRGB-view 173,142,55)") {
    // f03/colorspace/mr_normal_views.gltf (scripts/make_f03_assets.py): top row = 1 x 1 metallicRoughness quad A vs
    // 2 x 1 metallicRoughness midpoint quad B (metallic 1, coloured base), bottom row = 1 x 1 normal quad C vs 2 x 1
    // normal midpoint quad D; each pair matches only when GpuModel's slot table gives the slot a linear (UNORM)
    // view. Same distant, narrow camera as the baseColor / occlusion case.
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "colorspace" / "mr_normal_views.gltf");
    eng::Camera c;
    c.position = {0.0f, 0.0f, 40.0f};
    c.target = {0.0f, 0.0f, 0.0f};
    c.yfov = 2.0f * std::atan(1.4f / 40.0f);
    c.znear = 1.0f;
    c.zfar = 100.0f;
    f.r->setCamera(c);
    const eng::Image img = render(f);
    const M4 vp = viewProj(c, 1.0);
    const auto probe = [&](double x, double y) {
        const auto p = project(vp, {x, y, 0.0});
        return pixel(img, p[0], p[1]);
    };
    const auto a = probe(-0.6, 0.6), b = probe(0.6, 0.6), cq = probe(-0.6, -0.6), d = probe(0.6, -0.6);
    MESSAGE("metallicRoughness 1 x 1 " << a[0] << "," << a[1] << "," << a[2] << " / 2 x 1 midpoint " << b[0] << ","
                                       << b[1] << "," << b[2]);
    MESSAGE("normal 1 x 1 " << cq[0] << "," << cq[1] << "," << cq[2] << " / 2 x 1 midpoint " << d[0] << "," << d[1]
                            << "," << d[2]);
    for (const auto& p : {a, b, cq, d}) {
        CHECK_FALSE(isBackground(p));
    }
    for (int ch = 0; ch < 3; ++ch) {
        CAPTURE(ch);
        CHECK(std::abs(a[ch] - b[ch]) <= 3);
        CHECK(std::abs(cq[ch] - d[ch]) <= 3);
    }
    done(f);
}

TEST_CASE("fit bounds come from the JSON POSITION min / max, not from the decoded data") {
    // Plan F4 Task 1 carry-over 7. f03/limits/accessor_minmax.gltf (scripts/make_f03_assets.py): the triangle's data
    // box is (0, 0, 0) - (1, 1, 0), its accessor declares min (-2, -3, -1), max (4, 5, 1) (glTF-Validator: 3 x
    // ACCESSOR_MIN_MISMATCH + 3 x ACCESSOR_MAX_MISMATCH errors; it loads, outside f03/bad). Sample-Renderer
    // getExtentsFromAccessor: the JSON box -> centre +- |half diagonal| = (1, 1, 0) +- sqrt(26).
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f03" / "limits" / "accessor_minmax.gltf");
    const eng::SceneInfo info = f.r->sceneInfo(f.scene);
    REQUIRE(info.extentsValid);
    const float r = std::sqrt(26.0f);
    const std::array<float, 3> centre{1.0f, 1.0f, 0.0f};
    for (int k = 0; k < 3; ++k) {
        CAPTURE(k);
        CHECK(info.extentMin[k] == doctest::Approx(centre[k] - r).epsilon(1e-5));
        CHECK(info.extentMax[k] == doctest::Approx(centre[k] + r).epsilon(1e-5));
    }
    // the decoded box would give (0.5, 0.5, 0) +- sqrt(0.5)
    CHECK(info.extentMax[0] > 2.0f);
    done(f);
}

TEST_CASE("r.Asset.MaxAnimationKeys / MaxJoints / MaxMorphTargets: the asset loads, its messages name the cap") {
    // Plan F4 Task 2. BoxAnimated's samplers have 2 and 4 keys, so the cap is 3 here (the plan's 4 is not exceeded by
    // any of them). SimpleSkin with 1 joint allowed draws unskinned; SimpleMorph with 1 target uses the first.
    struct Cap {
        const char* cvar;
        const char* value;
        const char* fallback;
        const char* model;
    };
    for (const Cap& c : {Cap{"r.Asset.MaxAnimationKeys", "3", "1048576", "BoxAnimated"},
                         Cap{"r.Asset.MaxJoints", "1", "4096", "SimpleSkin"},
                         Cap{"r.Asset.MaxMorphTargets", "1", "256", "SimpleMorph"}}) {
        CAPTURE(std::string(c.cvar));
        eng::RendererDesc d = g_desc;
        d.width = d.height = kSize;
        d.shaderDir = u8(ENG_TEST_SHADER_LIB_DIR);
        d.assetDir = u8(ENG_TEST_ASSET_DIR);
        auto r = eng::Renderer::create(d);
        REQUIRE(r.has_value());
        REQUIRE((*r)->settings().find(c.cvar) != nullptr);
        REQUIRE((*r)->settings().set(c.cvar, c.value));
        auto a = (*r)->loadAsset(sample(c.model));
        REQUIRE((*r)->settings().set(c.cvar, c.fallback)); // process-wide registry: back to the default
        REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
        const eng::AssetInfo* info = (*r)->assetInfo(*a);
        REQUIRE(info != nullptr);
        bool named = false;
        for (const std::string& m : info->messages) {
            named = named || (m.find(c.cvar) != std::string::npos && m.find("[warning]") != std::string::npos);
        }
        CHECK(named);
        Fixture f{std::move(*r), {}, {}, *a};
        REQUIRE(f.r->settings().set("r.Background", "Color"));
        REQUIRE(f.r->settings().set("r.Background.Color", "1,0,1"));
        auto s = f.r->instantiate(*a);
        REQUIRE(s.has_value());
        f.scene = *s;
        f.camera = f.r->fitCamera(f.scene, 1.0f);
        f.r->setCamera(f.camera);
        const eng::Image img = render(f);
        size_t drawn = 0;
        for (uint32_t y = 0; y < img.height; y += 4) {
            for (uint32_t x = 0; x < img.width; x += 4) {
                drawn += isBackground(pixel(img, int(x), int(y))) ? 0 : 1;
            }
        }
        MESSAGE(c.model << " with " << c.cvar << "=" << c.value << ": " << drawn << " sampled pixels drawn");
        CHECK(drawn > 0);
        done(f);
    }
}

TEST_CASE("r.Asset.MaxJoints = 1 draws the skin unskinned; r.Asset.MaxMorphTargets = 1 draws the first target only") {
    // Plan F4 Task 2 (review): the caps' effect on the drawn geometry, at the facade, with and without the cap.
    //   - f04/skin_no_ibm.gltf (2 joints, see the case below): skinned, (2.2, 0.3) is covered and (0.2, 0.7) is not;
    //     with MaxJoints = 1 the skin is ignored and the rest-pose triangle (0,0,0) (1,0,0) (0,1,0) is drawn: the
    //     reverse.
    //   - f04/morph_two_targets.gltf (scripts/make_f04_assets.py; SimpleMorph's animation sets its weights to 0 at
    //     t = 0, so it cannot show this before f04.t03's setTime): base (0,0) (1,0) (0,1), mesh weights (1, 1), target 0
    //     moves vertex 1 by (+1, 0), target 1 moves vertex 2 by (+1, 0). Both targets: (0,0) (2,0) (1,1), so
    //     (1.2, 0.7) is covered and (0.15, 0.7) is not; with MaxMorphTargets = 1 only target 0: (0,0) (2,0) (0,1), the
    //     reverse.
    struct Case {
        const char* cvar;
        const char* fallback;
        std::filesystem::path file;
        std::array<double, 3> eye, capOnly, uncappedOnly;
    };
    const Case cases[] = {
        {"r.Asset.MaxJoints", "4096", u8(ENG_TEST_ASSET_DIR) / "f04" / "skin_no_ibm.gltf", {1.5, 0.5, 6.0},
         {0.2, 0.7, 0.0}, {2.2, 0.3, 0.0}},
        {"r.Asset.MaxMorphTargets", "256", u8(ENG_TEST_ASSET_DIR) / "f04" / "morph_two_targets.gltf", {1.0, 0.5, 6.0},
         {0.15, 0.7, 0.0}, {1.2, 0.7, 0.0}},
    };
    for (const Case& c : cases) {
        for (const bool capped : {false, true}) {
            CAPTURE(std::string(c.cvar));
            CAPTURE(capped);
            eng::RendererDesc d = g_desc;
            d.width = d.height = kSize;
            d.shaderDir = u8(ENG_TEST_SHADER_LIB_DIR);
            d.assetDir = u8(ENG_TEST_ASSET_DIR);
            auto r = eng::Renderer::create(d);
            REQUIRE(r.has_value());
            REQUIRE((*r)->settings().set(c.cvar, capped ? "1" : c.fallback));
            auto a = (*r)->loadAsset(c.file);
            REQUIRE((*r)->settings().set(c.cvar, c.fallback)); // process-wide registry: back to the default
            REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
            Fixture f{std::move(*r), {}, {}, *a};
            REQUIRE(f.r->settings().set("r.Background", "Color"));
            REQUIRE(f.r->settings().set("r.Background.Color", "1,0,1"));
            auto s = f.r->instantiate(*a);
            REQUIRE(s.has_value());
            f.scene = *s;
            f.camera.position = {float(c.eye[0]), float(c.eye[1]), float(c.eye[2])};
            f.camera.target = {float(c.eye[0]), float(c.eye[1]), 0.0f};
            f.camera.yfov = 0.785398163f;
            f.camera.znear = 0.1f;
            f.camera.zfar = 100.0f;
            f.r->setCamera(f.camera);
            const eng::Image img = render(f);
            const M4 vp = viewProj(f.camera, 1.0);
            const auto pc = project(vp, c.capOnly), pu = project(vp, c.uncappedOnly);
            CHECK(isBackground(pixel(img, pc[0], pc[1])) == !capped);
            CHECK(isBackground(pixel(img, pu[0], pu[1])) == capped);
            done(f);
        }
    }
}

TEST_CASE("a skin without inverseBindMatrices renders with identity matrices (f04/skin_no_ibm)") {
    // Plan F4 Task 2 / Review Focus 1. tests/assets/f04/skin_no_ibm.gltf (scripts/make_f04_assets.py): the triangle
    // (0,0,0) (1,0,0) (0,1,0); vertex 0 on joint 0, vertices 1 and 2 on joint 1, which is translated +2 in x; no
    // inverseBindMatrices (identity). Drawn triangle (0,0,0) (3,0,0) (2,1,0): (2.2, 0.3) is covered, (0.2, 0.7) of the
    // rest-pose triangle is not.
    Fixture f = open(u8(ENG_TEST_ASSET_DIR) / "f04" / "skin_no_ibm.gltf");
    f.camera.position = {1.5f, 0.5f, 6.0f};
    f.camera.target = {1.5f, 0.5f, 0.0f};
    f.camera.yfov = 0.785398163f;
    f.camera.znear = 0.1f;
    f.camera.zfar = 100.0f;
    f.r->setCamera(f.camera);
    const eng::Image img = render(f);
    const M4 vp = viewProj(f.camera, 1.0);
    const auto moved = project(vp, {2.2, 0.3, 0.0}), rest = project(vp, {0.2, 0.7, 0.0});
    CHECK_FALSE(isBackground(pixel(img, moved[0], moved[1])));
    CHECK(isBackground(pixel(img, rest[0], rest[1])));
    done(f);
}

TEST_CASE("versionString() is the version of the headers") {
    CHECK(eng::versionString() == std::to_string(ENG_VERSION_MAJOR) + "." + std::to_string(ENG_VERSION_MINOR) + "." +
                                      std::to_string(ENG_VERSION_PATCH));
}

TEST_CASE("nativeHandles(): the device and queue of the backend until finish()") {
    eng::RendererDesc d = g_desc;
    d.shaderDir = u8(ENG_TEST_SHADER_LIB_DIR);
    d.assetDir = u8(ENG_TEST_ASSET_DIR);
    auto r = eng::Renderer::create(d);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    const auto check = [&](bool live) {
        const eng::rhi::NativeHandles h = (*r)->nativeHandles();
        const bool vulkan = live && d.backend == eng::rhi::Backend::Vulkan;
        const bool d3d11 = live && d.backend == eng::rhi::Backend::D3D11;
        const bool d3d12 = live && d.backend == eng::rhi::Backend::D3D12;
        const bool metal = live && d.backend == eng::rhi::Backend::Metal;
        CHECK((h.backend == d.backend));
        CHECK((h.vkInstance != nullptr) == vulkan);
        CHECK((h.vkPhysicalDevice != nullptr) == vulkan);
        CHECK((h.vkDevice != nullptr) == vulkan);
        CHECK((h.vkQueue != nullptr) == vulkan);
        CHECK((h.d3d11Device != nullptr) == d3d11);
        CHECK((h.d3d11Context != nullptr) == d3d11);
        CHECK((h.d3d12Device != nullptr) == d3d12);
        CHECK((h.d3d12Queue != nullptr) == d3d12);
        CHECK((h.metalDevice != nullptr) == metal);
        CHECK((h.metalQueue != nullptr) == metal);
    };
    check(true);
    const auto f = (*r)->finish();
    REQUIRE_MESSAGE(f.has_value(), (f ? std::string() : f.error().message));
    check(false);
    CHECK((*r)->validationErrorCount() == 0);
}

} // TEST_SUITE
