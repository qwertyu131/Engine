// KHR_materials_transmission / volume / dispersion and the transmission pass (plan F6 Task 7, Review Focus 2; hostile
// values: Review Focus 1). Offscreen 384 x 384, magenta r.Background=Color unless a case says otherwise.
//
//   renderer_transmission_tests --backend=vulkan|d3d11|d3d12 [doctest options]   (ctest unit.renderer.transmission.<backend>)
//
//   settings     transmissionSettings for r.Transmission.Quality 0..3 x reference mode off / on x tier 0 / 1 / 2 (the plan
//                F6 Global Constraints table; T0 always the single-level 1024² copy with the approximate blur).
//   no target    Box (no transmission): FrameStats::transmissionMs = 0 and drawCalls = the F5 count (1 draw), and the
//                ModelRenderer (engine internals) never allocates the target; TransmissionTest does (also with an
//                RGBA8_SRGB main target: the copy pass's RGBA8_UNORM pipelines differ by colour format).
//   overlap      tests/assets/f06/transmission_two vs transmission_one: the front glass over the back glass at the screen
//                centre renders the same with and without the back glass (transmissive draws never see each other).
//   fullscreen   transmission_one with the camera just in front of the glass (it fills the screen); camera inside the
//                volume_box; transmission + BLEND (transmission_blend): each renders twice byte-identically, no NaN
//                (black) centre, validation 0.
//   resize       the target keeps its size through a resize of the output (384 -> 256 x 192 -> 384).
//   churn        r.Transmission.Quality stepped 0 -> 3 -> 0 over 20 frames, then r.Transmission.Enable toggled every
//                frame (a pipeline rebuild each): validation 0, the last frame equals a fresh render.
//   quality      TransmissionOrderTest at quality 3 vs 2 differs only where glass is (the pixels that change with
//                r.Transmission.Enable = 0, grown by one pixel): its BLEND draw behind the glass is in the copy only at
//                quality 3.
//                TransmissionTest has no BLEND draw: quality 3 = quality 2 exactly (the plan names TransmissionTest; it
//                cannot differ, so TransmissionOrderTest carries the differs-only-behind-glass assertion).
//   own shadow   slab_diffuse_transmission / slab_transmission (tests/assets/f06): a light behind a closed slab gives the
//                same front side with shadows on and off (the slab does not shadow the light it transmits), an opaque quad
//                between the light and the slab (slab_occluded) darkens it; the opaque-caster atlas is cached like the
//                other one, and a scene without a transmitting caster does not draw it (+ FL10_0). slab_occluder_factor:
//                the occluder has the extension; it darkens the slab while its (animated) factor is 0;
//                slab_occluder_transmission0: the same with a static transmissionFactor.
//   two atlases  the atlas of the opaque casters across the frames of a scene: unused while no caster transmits and then
//                reused, r.Shadow.MapResolution and the output size changed, a graph that fails after both shadow passes.
//                Every image equals a fresh render (+ FL10_0, without the failing graph).
//   hostile      transmission_ior0 / volume_thickness_huge / volume_black_thin / volume_distance_tiny /
//                dispersion_huge / pointer_thickness_huge / pointer_dispersion_huge (+ D3D11 FL10_0): the centre stays
//                non-black (no NaN), dispersion / thicknessFactor beyond 1e6 warn once ("clamped").
// Its own process: it sets cvars at Console in the process-wide registry and restores their defaults.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "RendererTestMain.h"
#include "asset/GltfLoader.h"
#include "core/Log.h"
#include "renderer/Passes.h"
#include "renderer/Transmission.h"
#include "scene/Scene.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

using namespace facade_test;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_transmission_tests",
                                       {"vulkan", "d3d11", "d3d12"}, g_desc);
}

namespace {

// Restores every cvar a case set to its registered default (Console).
struct Restore {
    eng::Renderer& r;
    std::vector<std::string> names;
    void set(const std::string& name, const std::string& value) {
        REQUIRE_MESSAGE(r.settings().set(name, value, eng::CVarSource::Console), name << "=" << value);
        names.push_back(name);
    }
    ~Restore() {
        for (const std::string& n : names) {
            eng::CVar* c = r.settings().find(n);
            (void)c->set(c->defaultValue(), eng::CVarSource::Console);
        }
    }
};

std::filesystem::path f06(const char* file) {
    return u8(ENG_TEST_ASSET_DIR) / "f06" / file;
}

// The camera of the transmission fixtures: on +Z looking at the origin (yfov 0.8, square).
eng::Camera frontCamera(float z = 5.0f) {
    eng::Camera c;
    c.position = {0.0f, 0.0f, z};
    c.target = {0.0f, 0.0f, 0.0f};
    c.yfov = 0.8f;
    c.znear = 0.01f;
    c.zfar = 100.0f;
    return c;
}

// Behind the transmitting object of the shadow cases. 25 degrees off the view axis: with the light exactly opposite the
// eye, V.H is 0 and the Fresnel term reflects all of it, so nothing is transmitted with or without shadows.
eng::LightInfo backLight() {
    eng::LightInfo light;
    light.type = eng::LightType::Directional;
    light.intensity = 3.0f;
    light.direction = {0.42262f, 0.0f, 0.90631f};
    return light;
}

// slab_occluder_factor.gltf without the slab, so that the animated quad is the only object that can transmit light, plus
// an opaque quad ("blocker"). In state 0 (kIdleAtlasTimes) the quad's factor is 0, in state 1 it is 1, in
// state 2 it is 1 and the blocker stands between the light and the quad. For r.Animation.Loop = 0 (state 2 is the end).
constexpr std::array<double, 3> kIdleAtlasTimes{0.0, 1.5, 2.0};
std::filesystem::path idleAtlasScene() {
    nlohmann::json j = readJson(f06("slab_occluder_factor.gltf"));
    j["materials"].push_back({{"name", "blocker"}});
    nlohmann::json mesh = j["meshes"][1];
    mesh["primitives"][0]["material"] = 2;
    j["meshes"].push_back(mesh);
    j["nodes"].push_back({{"name", "blocker"}, {"mesh", 2}, {"translation", {9, 0, -3}}});
    j["scenes"][0]["nodes"] = {2, 3};
    // 3 x VEC3: (9, 0, -3), (9, 0, -3), (-0.7, 0, -3)
    j["buffers"].push_back({{"byteLength", 36},
                            {"uri", "data:application/octet-stream;base64,AAAQQQAAAAAAAEDAAAAQQQAAAAAAAEDAMzMzvwAAAAAAAEDA"}});
    j["bufferViews"].push_back({{"buffer", 1}, {"byteOffset", 0}, {"byteLength", 36}});
    j["accessors"].push_back({{"bufferView", 6}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"}});
    j["animations"][0]["samplers"].push_back({{"input", 4}, {"output", 6}, {"interpolation", "LINEAR"}});
    j["animations"][0]["channels"].push_back({{"sampler", 1}, {"target", {{"node", 3}, {"path", "translation"}}}});
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() / (std::string("eng_idle_atlas_") + eng::rhi::toString(g_desc.backend) + ".gltf");
    std::ofstream(file, std::ios::binary) << j.dump();
    return file;
}

int sum(const std::array<int, 3>& p) {
    return p[0] + p[1] + p[2];
}

eng::Image renderTwiceSame(Fixture& f) {
    const eng::Image a = render(f);
    const eng::Image b = render(f);
    CHECK(a.rgba8 == b.rgba8); // deterministic
    return a;
}

} // namespace

TEST_SUITE("renderer.transmission") {

TEST_CASE("transmissionSettings: r.Transmission.Quality 0..3 x reference mode x tier (plan F6 Global Constraints)") {
    using eng::renderer::TransmissionSettings;
    using eng::renderer::transmissionSettings;
    // quality -> {size, mips, blend in copy, approximate blur} at T1 / T2 without reference mode.
    const TransmissionSettings want[4] = {{512, false, false, true}, {512, true, false, false},
                                          {1024, true, false, false}, {1024, true, true, false}};
    for (int tier = 0; tier <= 2; ++tier) {
        for (int ref = 0; ref <= 1; ++ref) {
            for (int q = 0; q <= 3; ++q) {
                CAPTURE(tier);
                CAPTURE(ref);
                CAPTURE(q);
                const TransmissionSettings s = transmissionSettings(q, ref != 0, tier);
                TransmissionSettings w = want[ref ? 3 : q]; // reference mode forces quality 3
                if (tier == 0) { // §6.2 T0 FALLBACK: single-level 1024² copy, approximate blur; copy set of the quality
                    w.size = 1024;
                    w.mips = false;
                    w.approximateBlur = true;
                }
                CHECK(s == w);
            }
        }
    }
    CHECK(transmissionSettings(-5, false, 2) == want[0]); // clamped
    CHECK(transmissionSettings(9, false, 2) == want[3]);
    CHECK(eng::renderer::transmissionFrameFlags(want[0]) == (512u | 0x10000u));
    CHECK(eng::renderer::transmissionFrameFlags(want[3]) == 1024u);
}

TEST_CASE("a scene without a transmissive draw records the F5 commands, no transmission pass and no target") {
    Fixture f = open(sample("Box"));
    (void)render(f);
    const eng::FrameStats st = f.r->frameStats();
    CHECK(st.drawCalls == 1); // r.Background=Color: no background draw; Box has one primitive
    CHECK(st.transmissionMs == 0.0);
    done(f);
    Fixture t = open(sample("TransmissionTest"));
    (void)render(t);
    CHECK(t.r->frameStats().transmissionMs > 0.0); // the pass ran
    // With r.Transmission.Enable = 0 the scene has no transmissive draw again.
    Restore restore{*t.r};
    restore.set("r.Transmission.Enable", "0");
    (void)render(t);
    CHECK(t.r->frameStats().transmissionMs == 0.0);
    done(t);
}

TEST_CASE("engine internals: ModelRenderer allocates the transmission target only for a scene with a transmissive draw") {
    namespace r = eng::rhi;
    r::DeviceDesc dd;
    dd.backend = g_desc.backend;
    auto dev = r::createDevice(dd);
    REQUIRE(dev.has_value());
    r::IDevice& d = **dev;
    struct Case {
        const char* model;
        bool target;
        r::Format format; // the main target's format (the copy pass always renders RGBA8_UNORM)
    };
    // RGBA8_SRGB main target (as a swapchain's sRGB format): the copy pass's pipelines differ from the main pass's by
    // colour format (the pipeline key), both under validation.
    for (const Case c : {Case{"Box", false, r::Format::RGBA8_UNORM}, Case{"TransmissionTest", true, r::Format::RGBA8_UNORM},
                         Case{"TransmissionTest", true, r::Format::RGBA8_SRGB}}) {
        CAPTURE(c.model);
        CAPTURE(int(c.format));
        std::vector<eng::asset::Diagnostic> diags;
        auto model = eng::asset::loadGltf(sample(c.model), eng::asset::LoadOptions{}, &diags);
        REQUIRE(model.has_value());
        auto inst = eng::scene::instantiate(*model, -1);
        REQUIRE(inst.has_value());
        eng::renderer::EnvironmentDesc env;
        auto mr = eng::renderer::ModelRenderer::create(d, u8(ENG_TEST_SHADER_LIB_DIR), c.format, *model, *inst, env,
                                                       diags);
        REQUIRE_MESSAGE(mr.has_value(), (mr ? std::string() : mr.error().message));
        (*mr)->resize(64, 64);
        CHECK_FALSE((*mr)->transmissionTargetAllocated()); // nothing before the first frame
        r::TextureDesc td;
        td.width = td.height = 64;
        td.format = c.format;
        td.usage = r::TextureUsage::RenderTarget | r::TextureUsage::CopySrc;
        auto color = d.createTexture(td);
        REQUIRE(color.has_value());
        r::ICommandList& cmd = d.beginFrame();
        const eng::scene::FitCamera fc = eng::scene::fitCamera(*inst, 1.0f);
        eng::renderer::FrameParams fp;
        fp.view = eng::scene::lookAt(fc.position, fc.target, fc.up);
        fp.proj = eng::scene::perspectiveRhZo(fc.yfov, 1.0f, fc.znear, fc.zfar);
        fp.cameraPosition = fc.position;
        fp.environmentBackground = c.format == r::Format::RGBA8_SRGB; // the sRGB case also draws both backgrounds
        fp.gammaEncode = !r::isSrgbFormat(c.format);
        REQUIRE((*mr)->update(0.0, true).has_value());
        eng::renderer::TransientPool pool(d);
        eng::renderer::FrameGraph graph(d, pool);
        r::ResourceState state = r::ResourceState::Undefined;
        auto rec = (*mr)->addPasses(graph, graph.import("color", *color, &state), fp);
        if (rec) {
            rec = graph.execute(cmd);
        }
        REQUIRE_MESSAGE(rec.has_value(), (rec ? std::string() : rec.error().message));
        REQUIRE(d.submitAndWait().has_value());
        CHECK((*mr)->transmissionTargetAllocated() == c.target);
        if (c.target) {
            CHECK((*mr)->transmissionTargetSettings().size == 1024u); // quality 3 default (T2 / T1 / T0 all 1024²)
        }
        d.destroy(*color);
        mr->reset();
        REQUIRE(d.submitAndWait().has_value());
    }
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("two overlapping transmissive meshes do not see each other (Review Focus 2)") {
    std::array<int, 3> centre[2]{};
    const char* files[2] = {"transmission_two.gltf", "transmission_one.gltf"};
    for (int i = 0; i < 2; ++i) {
        Fixture f = open(f06(files[i]));
        f.r->setCamera(frontCamera());
        const eng::Image img = renderTwiceSame(f);
        centre[i] = pixel(img, kSize / 2, kSize / 2);
        done(f);
    }
    MESSAGE("centre: two glasses " << centre[0][0] << "," << centre[0][1] << "," << centre[0][2] << "; one glass "
                                   << centre[1][0] << "," << centre[1][1] << "," << centre[1][2]);
    // transmission_two: the front glass covers the centre with the back glass behind it; transmission_one: the back
    // glass alone covers it. The front glass samples only the opaque copy (the red backdrop), as the back glass does.
    CHECK(sum(centre[0]) > 30);
    CHECK(centre[0][0] > 2 * centre[0][1]); // red seen through the glass
    CHECK(std::abs(centre[0][0] - centre[1][0]) <= 2); // both see the backdrop, never each other
    CHECK(std::abs(centre[0][1] - centre[1][1]) <= 2);
    CHECK(std::abs(centre[0][2] - centre[1][2]) <= 2);
}

TEST_CASE("a screen-filling transmissive mesh, the camera inside a volume, transmission + BLEND: deterministic, no NaN") {
    struct Case {
        const char* file;
        eng::Camera camera;
    };
    eng::Camera inside = frontCamera(0.0f);
    inside.position = {0.0f, 0.0f, 0.0f};
    inside.target = {0.0f, 0.0f, -1.0f};
    const Case cases[] = {{"transmission_one.gltf", [] {
                               eng::Camera c = frontCamera(0.15f); // just in front of the glass at x = -0.3
                               c.position = {-0.3f, 0.0f, 0.15f};
                               c.target = {-0.3f, 0.0f, 0.0f};
                               return c;
                           }()},
                          {"volume_box.gltf", inside},
                          {"transmission_blend.gltf", frontCamera()}};
    for (const Case& c : cases) {
        CAPTURE(c.file);
        Fixture f = open(f06(c.file));
        f.r->setCamera(c.camera);
        const eng::Image img = renderTwiceSame(f);
        const std::array<int, 3> p = pixel(img, kSize / 2, kSize / 2);
        MESSAGE(std::string(c.file) << " centre " << p[0] << "," << p[1] << "," << p[2]);
        CHECK(sum(p) > 30); // not the black of a NaN
        CHECK(f.r->frameStats().transmissionMs > 0.0);
        done(f);
    }
}

TEST_CASE("resize: the transmission target keeps its size; renders stay valid") {
    Fixture f = open(f06("transmission_two.gltf"));
    f.r->setCamera(frontCamera());
    const eng::Image before = render(f);
    f.r->resize(256, 192);
    {
        auto rf = f.r->renderFrame();
        REQUIRE(rf.has_value());
        auto img = f.r->readback();
        REQUIRE(img.has_value());
        CHECK(img->width == 256);
        CHECK(img->height == 192);
    }
    f.r->resize(kSize, kSize);
    const eng::Image after = render(f);
    CHECK(before.rgba8 == after.rgba8); // the fixed-size target gives the same image at the same output size
    done(f);
}

TEST_CASE("r.Transmission.Quality 0 -> 3 -> 0 over 20 frames and r.Transmission.Enable toggled every frame") {
    Fixture f = open(sample("TransmissionTest"));
    Restore restore{*f.r};
    const eng::Image fresh = render(f);
    const int steps[20] = {0, 1, 2, 3, 3, 2, 1, 0, 0, 1, 2, 3, 2, 1, 0, 3, 0, 2, 1, 0};
    for (const int q : steps) {
        restore.set("r.Transmission.Quality", std::to_string(q));
        (void)render(f);
        CHECK(f.r->frameStats().sceneRebuilds == 0); // read per frame: no pipeline rebuild (F5 settings invariant)
    }
    restore.set("r.Transmission.Quality", "3");
    for (int i = 0; i < 20; ++i) {
        restore.set("r.Transmission.Enable", i % 2 == 0 ? "0" : "1");
        (void)render(f);
        CHECK(f.r->frameStats().sceneRebuilds == 1); // RequiresPipelineRebuild (the TRANS key bit)
        CHECK((f.r->frameStats().transmissionMs > 0.0) == (i % 2 == 1));
    }
    const eng::Image last = render(f); // Enable = 1, quality 3: the state of `fresh`
    CHECK(last.rgba8 == fresh.rgba8);
    CHECK(f.r->frameStats().pipelineCount < 64); // bounded
    done(f);
}

TEST_CASE("quality 3 vs 2: TransmissionOrderTest differs only behind glass; TransmissionTest (no BLEND) not at all") {
    for (const char* model : {"TransmissionOrderTest", "TransmissionTest"}) {
        CAPTURE(model);
        Fixture f = open(sample(model));
        Restore restore{*f.r};
        restore.set("r.Transmission.Quality", "3");
        const eng::Image q3 = render(f);
        restore.set("r.Transmission.Quality", "2");
        const eng::Image q2 = render(f);
        restore.set("r.Transmission.Enable", "0");
        const eng::Image off = render(f);
        // The glass mask: the pixels that change with r.Transmission.Enable = 0, grown by one pixel (a silhouette pixel
        // can match its transmission-off colour by chance).
        const int w = int(q3.width), h = int(q3.height);
        std::vector<char> glass(size_t(w) * h, 0);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const size_t i = (size_t(y) * w + x) * 4;
                if (std::memcmp(&q3.rgba8[i], &off.rgba8[i], 3) == 0) {
                    continue;
                }
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int xx = std::clamp(x + dx, 0, w - 1), yy = std::clamp(y + dy, 0, h - 1);
                        glass[size_t(yy) * w + xx] = 1;
                    }
                }
            }
        }
        size_t differ = 0, outsideGlass = 0;
        for (size_t p = 0; p < glass.size(); ++p) {
            const bool d = std::memcmp(&q3.rgba8[p * 4], &q2.rgba8[p * 4], 3) != 0;
            differ += d ? 1 : 0;
            outsideGlass += d && !glass[p] ? 1 : 0;
        }
        MESSAGE(std::string(model) << ": quality 3 vs 2 differ in " << differ << " pixels, " << outsideGlass << " outside glass");
        CHECK(outsideGlass == 0);
        if (std::string(model) == "TransmissionOrderTest") {
            CHECK(differ > 100); // its BLEND plane behind the glass is in the copy only at quality 3
        } else {
            CHECK(differ == 0);
        }
        done(f);
    }
}

TEST_CASE("an object does not shadow the light it transmits; an opaque one in front of the light does (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    struct Shot {
        std::array<int, 3> centre;
        eng::FrameStats first, second;
    };
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        const auto shoot = [&](const char* file, const char* shadows) {
            Fixture f = open(f06(file));
            Restore restore{*f.r};
            restore.set("r.IBL.Intensity", "0");
            restore.set("r.Shadow.Enable", shadows);
            eng::LightInfo light; // behind the slab
            light.type = eng::LightType::Directional;
            light.intensity = 3.0f;
            // 25 degrees off the view axis: with the light exactly opposite the eye, V.H is 0 and the Fresnel term reflects
            // all of it, so nothing is transmitted with or without shadows. The occluder still covers the centre ray.
            light.direction = {0.42262f, 0.0f, 0.90631f};
            REQUIRE(f.r->addLight(f.scene, light).has_value());
            f.r->setCamera(frontCamera());
            Shot s;
            s.centre = pixel(render(f), int(kSize) / 2, int(kSize) / 2);
            s.first = f.r->frameStats();
            (void)render(f);
            s.second = f.r->frameStats();
            done(f);
            return s;
        };
        for (const char* file : {"slab_diffuse_transmission.gltf", "slab_transmission.gltf"}) {
            CAPTURE(file);
            const Shot on = shoot(file, "1"), off = shoot(file, "0");
            MESSAGE(std::string(file) << " centre G (FL cap " << base.d3d11FeatureLevelCap << "): shadows on "
                                      << on.centre[1] << ", off " << off.centre[1]);
            CHECK(off.centre[1] > 100);
            for (int c = 0; c < 3; ++c) {
                CHECK(std::abs(on.centre[static_cast<size_t>(c)] - off.centre[static_cast<size_t>(c)]) <= 1);
            }
            // Both atlases hold the light's tiles; the slab's two quads are drawn into the first one only.
            CHECK(on.first.shadowTiles > 0);
            CHECK(on.first.shadowTilesDrawn == on.first.shadowTiles);
            CHECK(on.first.shadowDraws <= on.first.shadowTiles); // 2 quads x tiles / 2
            CHECK(on.second.shadowTilesDrawn == 0);              // r.Shadow.Cache
        }
        const Shot on = shoot("slab_occluded.gltf", "1"), off = shoot("slab_occluded.gltf", "0");
        MESSAGE("slab_occluded centre G: shadows on " << on.centre[1] << ", off " << off.centre[1]);
        CHECK(off.centre[1] > 100);
        CHECK(sum(on.centre) < 30);
    }
    g_desc = descs.front();
}

TEST_CASE("an object with a transmission factor of 0 shadows the light behind it, also when it is animated (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        Fixture f = open(f06("slab_occluder_factor.gltf"));
        Restore restore{*f.r};
        restore.set("r.IBL.Intensity", "0");
        restore.set("r.Shadow.Enable", "1");
        eng::LightInfo light; // as above
        light.type = eng::LightType::Directional;
        light.intensity = 3.0f;
        light.direction = {0.42262f, 0.0f, 0.90631f};
        REQUIRE(f.r->addLight(f.scene, light).has_value());
        f.r->setCamera(frontCamera());
        const auto centreAt = [&](double t) {
            f.r->setTime(t);
            return pixel(render(f), int(kSize) / 2, int(kSize) / 2);
        };
        // Factor 0, 1, and 0 again (r.Shadow.Cache must not keep the tiles of the other state).
        const std::array<int, 3> opaque = centreAt(0.0), through = centreAt(1.5), again = centreAt(0.0);
        MESSAGE("slab_occluder_factor centre G (FL cap " << base.d3d11FeatureLevelCap << "): factor 0 " << opaque[1]
                                                          << ", 1 " << through[1] << ", 0 again " << again[1]);
        CHECK(sum(opaque) < 30);
        CHECK(through[1] > 100);
        CHECK(again == opaque);
        done(f);
        Fixture g = open(f06("slab_occluder_transmission0.gltf"));
        Restore restoreG{*g.r};
        restoreG.set("r.IBL.Intensity", "0");
        restoreG.set("r.Shadow.Enable", "1");
        REQUIRE(g.r->addLight(g.scene, light).has_value());
        g.r->setCamera(frontCamera());
        const std::array<int, 3> fixed = pixel(render(g), int(kSize) / 2, int(kSize) / 2);
        MESSAGE("slab_occluder_transmission0 centre G: " << fixed[1]);
        CHECK(sum(fixed) < 30);
        done(g);
    }
    g_desc = descs.front();
}

TEST_CASE("the atlas of the opaque casters: unused while no caster transmits light, then used again (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    const std::filesystem::path file = idleAtlasScene();
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        const auto start = [&](Fixture& f, Restore& restore) {
            restore.set("r.IBL.Intensity", "0");
            restore.set("r.Animation.Loop", "0");
            REQUIRE(f.r->addLight(f.scene, backLight()).has_value());
            f.r->setCamera(frontCamera());
        };
        const auto at = [&](Fixture& f, int state) {
            f.r->setTime(kIdleAtlasTimes[size_t(state)]);
            return render(f);
        };
        std::array<eng::Image, 3> fresh; // each state in a renderer of its own
        for (int t = 0; t < 3; ++t) {
            Fixture f = open(file);
            Restore restore{*f.r};
            start(f, restore);
            fresh[size_t(t)] = at(f, t);
            done(f);
        }
        const auto centre = [&](int t) { return pixel(fresh[size_t(t)], int(kSize) / 2, int(kSize) / 2); };
        MESSAGE("centre R in state 0, 1, 2: " << centre(0)[0] << ", " << centre(1)[0] << ", " << centre(2)[0]);
        CHECK(sum(centre(0)) < 30);
        CHECK(centre(1)[0] > 100);
        CHECK(sum(centre(2)) < 30);

        Fixture f = open(file);
        Restore restore{*f.r};
        start(f, restore);
        const auto frame = [&](int t) {
            CHECK((at(f, t).rgba8 == fresh[size_t(t)].rgba8));
            return f.r->frameStats();
        };
        const uint32_t both = frame(1).shadowTiles;
        const auto idle = [&](int frames) { // more than the pool keeps an unused texture
            for (int i = 0; i < frames; ++i) {
                CHECK(frame(0).shadowTiles == both / 2);
            }
        };
        idle(12);
        CHECK(frame(1).shadowTiles == both);
        idle(12);
        const eng::FrameStats moved = frame(2); // the blocker moved while the atlas was unused: a stale tile would light
        CHECK(moved.shadowTiles == both);
        CHECK(moved.shadowTilesDrawn > 0);
        CHECK(frame(1).shadowTiles == both);
        done(f);
    }
    g_desc = descs.front();
    std::error_code ec;
    std::filesystem::remove(file, ec);
}

TEST_CASE("two shadow atlases: r.Shadow.MapResolution and the output size change between frames (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0
    }
    for (const eng::RendererDesc& base : descs) {
        CAPTURE(base.d3d11FeatureLevelCap);
        g_desc = base;
        const auto start = [&](Fixture& f, Restore& restore) {
            restore.set("r.IBL.Intensity", "0");
            REQUIRE(f.r->addLight(f.scene, backLight()).has_value());
            f.r->setCamera(frontCamera());
        };
        const std::array<const char*, 3> sizes{"512", "1024", "256"};
        std::array<eng::Image, 3> fresh;
        for (size_t i = 0; i < sizes.size(); ++i) {
            Fixture f = open(f06("slab_occluded.gltf"));
            Restore restore{*f.r};
            start(f, restore);
            restore.set("r.Shadow.MapResolution", sizes[i]);
            fresh[i] = render(f);
            done(f);
        }
        Fixture f = open(f06("slab_occluded.gltf"));
        Restore restore{*f.r};
        start(f, restore);
        for (const size_t i : {size_t(0), size_t(1), size_t(0), size_t(2), size_t(1)}) {
            CAPTURE(sizes[i]);
            restore.set("r.Shadow.MapResolution", sizes[i]);
            CHECK((render(f).rgba8 == fresh[i].rgba8));
            const eng::FrameStats drawn = f.r->frameStats();
            CHECK(drawn.shadowTiles > 0);
            CHECK(drawn.shadowTilesDrawn == drawn.shadowTiles); // both atlases are new
            CHECK((render(f).rgba8 == fresh[i].rgba8));
            CHECK(f.r->frameStats().shadowTilesDrawn == 0);
        }
        f.r->resize(200, 200); // the atlases do not depend on the output size
        (void)render(f, 200);
        CHECK(f.r->frameStats().shadowTiles > 0);
        f.r->resize(kSize, kSize);
        CHECK((render(f).rgba8 == fresh[1].rgba8));
        done(f);
    }
    g_desc = descs.front();
}

// One glTF file in a ModelRenderer without the facade; the graph is the test's.
struct Direct {
    eng::rhi::IDevice& d;
    eng::asset::ModelData model;
    eng::scene::SceneInstance inst;
    std::unique_ptr<eng::renderer::ModelRenderer> mr;
    eng::renderer::TransientPool pool{d};
    eng::rhi::TextureHandle color;
    eng::rhi::ResourceState state = eng::rhi::ResourceState::Undefined;
    eng::renderer::FrameParams fp;

    Direct(eng::rhi::IDevice& device, const std::filesystem::path& file) : d(device) {
        std::vector<eng::asset::Diagnostic> diags;
        auto m = eng::asset::loadGltf(file, eng::asset::LoadOptions{}, &diags);
        REQUIRE(m.has_value());
        model = std::move(*m);
        auto i = eng::scene::instantiate(model, -1);
        REQUIRE(i.has_value());
        inst = std::move(*i);
        auto r = eng::renderer::ModelRenderer::create(d, u8(ENG_TEST_SHADER_LIB_DIR), eng::rhi::Format::RGBA8_UNORM, model,
                                                      inst, eng::renderer::EnvironmentDesc{}, diags);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        mr = std::move(*r);
        mr->resize(kSize, kSize);
        eng::rhi::TextureDesc td;
        td.width = td.height = kSize;
        td.format = eng::rhi::Format::RGBA8_UNORM;
        td.usage = eng::rhi::TextureUsage::RenderTarget | eng::rhi::TextureUsage::CopySrc;
        auto c = d.createTexture(td);
        REQUIRE(c.has_value());
        color = *c;
        eng::renderer::SceneLight light;
        light.type = eng::asset::Light::Type::Directional;
        light.direction = {0.42262f, 0.0f, 0.90631f};
        light.intensity = 3.0f;
        mr->lights().push_back(light);
        if (!model.animations.empty()) {
            mr->setActiveAnimations({0});
        }
        const eng::Camera cam = frontCamera();
        fp.view = eng::scene::lookAt({cam.position[0], cam.position[1], cam.position[2]}, {0, 0, 0}, {0, 1, 0});
        fp.proj = eng::scene::perspectiveRhZo(cam.yfov, 1.0f, cam.znear, cam.zfar);
        fp.cameraPosition = {cam.position[0], cam.position[1], cam.position[2]};
        fp.yfov = cam.yfov;
        fp.aspect = 1.0f;
        fp.znear = cam.znear;
        fp.zfar = cam.zfar;
        fp.intensity = 0.0f;
        fp.environmentBackground = false;
        fp.gammaEncode = true;
    }
    // Adds the scene to `graph` and runs it with an optional last pass; the frame is submitted also after an error.
    eng::Result<void> frame(double time, bool executed = true, eng::renderer::FgExecute last = {}) {
        eng::rhi::ICommandList& cmd = d.beginFrame();
        REQUIRE(mr->update(time, false).has_value());
        eng::renderer::FrameGraph graph(d, pool);
        REQUIRE(mr->addPasses(graph, graph.import("color", color, &state, eng::rhi::ResourceState::CopySrc), fp).has_value());
        if (last) {
            graph.raw("last", std::move(last)).sideEffect();
        }
        eng::Result<void> r;
        if (executed) {
            r = graph.execute(cmd);
            pool.endFrame();
        }
        REQUIRE(d.submitAndWait().has_value());
        return r;
    }
    std::vector<uint8_t> image() {
        auto img = d.readback(color);
        REQUIRE(img.has_value());
        return img->rgba8;
    }
    void close() {
        mr.reset();
        pool.clear();
        d.destroy(color);
        REQUIRE(d.submitAndWait().has_value());
    }
};

TEST_CASE("engine internals: a graph that fails after both shadow passes; the next frame draws the same image") {
    eng::rhi::DeviceDesc dd;
    dd.backend = g_desc.backend;
    auto dev = eng::rhi::createDevice(dd);
    REQUIRE(dev.has_value());
    const std::filesystem::path file = idleAtlasScene();
    std::array<std::vector<uint8_t>, 3> fresh;
    for (int t = 0; t < 3; ++t) {
        Direct s(**dev, file);
        REQUIRE(s.frame(kIdleAtlasTimes[size_t(t)]).has_value());
        fresh[size_t(t)] = s.image();
        s.close();
    }
    CHECK((fresh[1] != fresh[0]));
    CHECK((fresh[1] != fresh[2]));
    {
        Direct s(**dev, file);
        for (const int t : {1, 2, 1, 0, 2}) { // the tiles of both atlases change in the frame that fails
            CAPTURE(t);
            bool reached = false;
            const auto r = s.frame(kIdleAtlasTimes[size_t(t)], true, [&](eng::renderer::FgContext&) -> eng::Result<void> {
                reached = true;
                return std::unexpected(eng::Error{5, "lost"});
            });
            CHECK(reached);
            REQUIRE_FALSE(r.has_value());
            CHECK(r.error().message == "lost");
            CHECK(s.mr->lastShadowTilesDrawn() > 0);
            REQUIRE(s.frame(kIdleAtlasTimes[size_t(t)]).has_value());
            CHECK(s.mr->lastShadowTilesDrawn() == 0); // the failed frame did draw them
            CHECK((s.image() == fresh[size_t(t)]));
        }
        s.close();
    }
    CHECK((*dev)->validationErrorCount() == 0);
    std::error_code ec;
    std::filesystem::remove(file, ec);
}

TEST_CASE("engine internals: lastTransmissionMs() is 0 when the graph of the frame did not run") {
    eng::rhi::DeviceDesc dd;
    dd.backend = g_desc.backend;
    auto dev = eng::rhi::createDevice(dd);
    REQUIRE(dev.has_value());
    Direct s(**dev, f06("transmission_one.gltf"));
    REQUIRE(s.frame(0.0, false).has_value());
    CHECK(s.mr->lastTransmissionMs() == 0.0); // no frame ran yet
    REQUIRE(s.frame(0.0).has_value());
    CHECK(s.mr->lastTransmissionMs() > 0.0);
    REQUIRE(s.frame(0.0, false).has_value()); // the time of the frame before is not this frame's
    CHECK(s.mr->lastTransmissionMs() == 0.0);
    REQUIRE(s.frame(0.0).has_value());
    CHECK(s.mr->lastTransmissionMs() > 0.0);
    s.close();
    CHECK((*dev)->validationErrorCount() == 0);
}

TEST_CASE("hostile transmission / volume / dispersion values: never black, dispersion / thickness clamp warns (+ FL10_0)") {
    std::vector<eng::RendererDesc> descs{g_desc};
    if (g_desc.backend == eng::rhi::Backend::D3D11) {
        descs.push_back(g_desc);
        descs.back().d3d11FeatureLevelCap = 0xa000; // T0: the approximate blur
    }
    struct Case {
        const char* file;
        const char* warning; // the clamped property ("" = none)
        bool animated;
    };
    const Case cases[] = {
        {"transmission_ior0.gltf", "", false},
        {"volume_thickness_huge.gltf", "KHR_materials_volume.thicknessFactor", false},
        {"volume_black_thin.gltf", "", false},
        {"volume_distance_tiny.gltf", "", false},
        {"dispersion_huge.gltf", "KHR_materials_dispersion.dispersion", false},
        {"pointer_thickness_huge.gltf", "KHR_materials_volume.thicknessFactor", true},
        {"pointer_dispersion_huge.gltf", "KHR_materials_dispersion.dispersion", true},
    };
    for (const eng::RendererDesc& base : descs) {
        for (const Case& c : cases) {
            CAPTURE(base.d3d11FeatureLevelCap);
            const std::string file = c.file;
            CAPTURE(file);
            std::vector<std::string> logged;
            std::mutex m;
            eng::log::setSink([&](eng::log::Level lvl, std::string_view msg) {
                std::lock_guard<std::mutex> lock(m);
                if (lvl >= eng::log::Level::Warn) {
                    logged.emplace_back(msg);
                }
                std::fprintf(stderr, "[%s] %.*s\n", std::string(eng::log::levelName(lvl)).c_str(), int(msg.size()),
                             msg.data());
            });
            eng::RendererDesc d = base;
            d.width = d.height = kSize;
            auto r = eng::Renderer::create(d);
            REQUIRE(r.has_value());
            REQUIRE((*r)->settings().set("r.Background", "Color"));
            auto a = (*r)->loadAsset(f06(c.file));
            REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
            auto s = (*r)->instantiate(*a);
            REQUIRE(s.has_value());
            (*r)->setCamera(frontCamera());
            std::vector<std::array<int, 3>> centre;
            // The back glass covers x = -0.7 .. 0.1 at z = 0: a probe at x = -0.3 (screen x = 192 - 0.3 / (5 tan 0.4) x 192).
            const int px = int(kSize / 2 - 0.3 / (5.0 * std::tan(0.4)) * (kSize / 2));
            const std::vector<double> times = c.animated ? std::vector<double>{0.25, 1.25} : std::vector<double>{0.0};
            for (const double t : times) {
                (*r)->setTime(t);
                REQUIRE((*r)->renderFrame().has_value());
                auto img = (*r)->readback();
                REQUIRE(img.has_value());
                centre.push_back(pixel(*img, px, kSize / 2));
            }
            REQUIRE((*r)->finish().has_value());
            CHECK((*r)->validationErrorCount() == 0);
            r->reset();
            eng::log::setSink({});
            for (size_t i = 0; i < centre.size(); ++i) {
                CAPTURE(i);
                MESSAGE(file << " (FL cap " << base.d3d11FeatureLevelCap << ") t[" << i << "]: " << centre[i][0] << ", "
                             << centre[i][1] << ", " << centre[i][2]);
                CHECK(sum(centre[i]) > 30); // finite: not the black of a NaN
            }
            const auto warned = std::count_if(logged.begin(), logged.end(), [&](const std::string& l) {
                return *c.warning != '\0' && l.find(c.warning) != std::string::npos &&
                       l.find("clamped") != std::string::npos;
            });
            CHECK(warned == (*c.warning != '\0' ? 1 : 0));
        }
    }
}

} // TEST_SUITE
