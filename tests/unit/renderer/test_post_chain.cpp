// The HDR path (plan F8 Task 3): post settings, render size, tonemap pass, r.ScreenPercentage.
//
//   renderer_post_chain_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]
//                                                                    (ctest unit.renderer.post_chain.<backend>)
//
//   cpu          renderSize, resolvePostSettings per tier, the inverse tonemap operators.
//   pins         the pinned cvars record no post pass and allocate only the scene depth.
//   force        r.HDR.Force = 1 equals the direct path within 2/255: an opaque and a MASK scene, the three operators, a UNORM
//                and an sRGB target; opaque splats of both colour spaces within 3/255.
//   percentage   r.ScreenPercentage 50 / 100 / 200 with both filters: sizes, a constant image, the place of the object,
//                a resize and random switches (the pool stays bounded).
// Its own process: it sets cvars at Console in the process-wide registry and puts the pinned values back.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "RendererTestMain.h"
#include "renderer/RenderSettings.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <random>

using namespace facade_test;
using namespace eng::renderer;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_post_chain_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"},
                                       g_desc);
}

namespace {

// Sets cvars at Console and puts back the value each had (the pins).
struct Cvars {
    std::vector<std::pair<eng::CVar*, eng::CVarValue>> before{};
    void set(const std::string& name, const std::string& value) {
        eng::CVar* c = eng::CVarRegistry::get().find(name);
        REQUIRE_MESSAGE(c != nullptr, name);
        before.emplace_back(c, c->value());
        REQUIRE_MESSAGE(eng::CVarRegistry::get().set(name, value, eng::CVarSource::Console), name << "=" << value);
    }
    ~Cvars() {
        for (auto it = before.rbegin(); it != before.rend(); ++it) {
            (void)it->first->set(it->second, eng::CVarSource::Console);
        }
    }
};

struct Device {
    std::unique_ptr<eng::rhi::IDevice> d;
    Device() {
        eng::rhi::DeviceDesc dd;
        dd.backend = g_desc.backend;
        dd.warp = g_desc.warp;
        dd.gpuValidation = g_desc.gpuValidation;
        dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
        auto dev = eng::rhi::createDevice(dd);
        REQUIRE(dev.has_value());
        d = std::move(*dev);
    }
    ~Device() { CHECK(d->validationErrorCount() == 0); }
};

using Rgb = std::array<float, 3>;
float difference(const Rgb& a, const Rgb& b) {
    return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}

eng::Camera cameraAt(std::array<float, 3> position, std::array<float, 3> target) {
    eng::Camera c;
    c.position = position;
    c.target = target;
    c.yfov = 0.8f;
    c.znear = 0.1f;
    c.zfar = 100.0f;
    return c;
}

// A file with one splat of opacity 1 at the origin that fills the view of a camera at distance 1. SH degree 0.
std::filesystem::path fillingSplat(const std::string& space, const std::array<float, 3>& color) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "eng_test_post_chain";
    std::filesystem::create_directories(dir);
    const std::string name = "splat_" + std::to_string(int(g_desc.backend)) + "_" + std::to_string(g_desc.d3d11FeatureLevelCap);
    std::vector<float> v{0, 0, 0, 0, 0, 0, 1, 5, 5, 5, 1}; // position, rotation, scale, opacity
    for (const float x : color) {
        v.push_back((x - 0.5f) / 0.28209479f);
    }
    std::ofstream(dir / (name + ".bin"), std::ios::binary).write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * 4));
    nlohmann::json accessors = nlohmann::json::array(), views = nlohmann::json::array();
    size_t offset = 0;
    for (const auto& [type, width] : {std::pair{"VEC3", 3}, {"VEC4", 4}, {"VEC3", 3}, {"SCALAR", 1}, {"VEC3", 3}}) {
        const std::vector<float> value(v.begin() + ptrdiff_t(offset), v.begin() + ptrdiff_t(offset) + width);
        views.push_back({{"buffer", 0}, {"byteOffset", offset * 4}, {"byteLength", width * 4}});
        accessors.push_back({{"bufferView", views.size() - 1}, {"componentType", 5126}, {"count", 1}, {"type", type}, {"min", value}, {"max", value}});
        offset += size_t(width);
    }
    const std::string e = "KHR_gaussian_splatting";
    const nlohmann::json attributes{{"POSITION", 0}, {e + ":ROTATION", 1}, {e + ":SCALE", 2}, {e + ":OPACITY", 3}, {e + ":SH_DEGREE_0_COEF_0", 4}};
    const nlohmann::json extension{{e, {{"kernel", "ellipse"}, {"colorSpace", space}}}};
    nlohmann::json doc{{"asset", {{"version", "2.0"}}}, {"scene", 0}, {"extensionsUsed", {e}}, {"accessors", accessors}, {"bufferViews", views}};
    doc["buffers"] = {{{"byteLength", v.size() * 4}, {"uri", name + ".bin"}}};
    doc["scenes"] = {{{"nodes", {0}}}};
    doc["nodes"] = {{{"mesh", 0}}};
    doc["meshes"] = {{{"primitives", {{{"mode", 0}, {"attributes", attributes}, {"extensions", extension}}}}}};
    std::ofstream(dir / (name + ".gltf"), std::ios::binary) << doc.dump();
    return dir / (name + ".gltf");
}

// Mean position and count of the pixels that are not the (constant) colour of the top left corner.
std::array<double, 3> object(const eng::Image& img) {
    double x = 0, y = 0, n = 0;
    const std::array<int, 3> back = pixel(img, 0, 0);
    for (uint32_t j = 0; j < img.height; ++j) {
        for (uint32_t i = 0; i < img.width; ++i) {
            const std::array<int, 3> p = pixel(img, int(i), int(j));
            if (std::abs(p[0] - back[0]) + std::abs(p[1] - back[1]) + std::abs(p[2] - back[2]) > 60) {
                x += i;
                y += j;
                n += 1;
            }
        }
    }
    REQUIRE(n > 0);
    return {x / n, y / n, n};
}

} // namespace

TEST_SUITE("renderer.post_chain") {

TEST_CASE("renderSize") {
    const auto at = [](uint32_t w, uint32_t h, uint32_t p) {
        const FgSize s = renderSize({w, h}, p);
        return std::array<uint32_t, 2>{s.width, s.height};
    };
    CHECK(at(2560, 1440, 87) == std::array<uint32_t, 2>{2228, 1253});
    CHECK(at(2560, 1440, 100) == std::array<uint32_t, 2>{2560, 1440});
    CHECK(at(1, 1, 25) == std::array<uint32_t, 2>{1, 1});
    CHECK(at(300, 200, 200) == std::array<uint32_t, 2>{600, 400});
    CHECK(at(16000, 3, 200) == std::array<uint32_t, 2>{16384, 6});
    CHECK(at(0, 0, 100) == std::array<uint32_t, 2>{1, 1});
}

TEST_CASE("resolvePostSettings: the cvars and the limits of the tier") {
    (void)renderCVars();
    eng::rhi::DeviceCaps t2, t0;
    t2.tier = 2;
    t0.tier = 0;
    CHECK_FALSE(resolvePostSettings(t2).hdrPath()); // the pins
    CHECK_FALSE(resolvePostSettings(t0).hdrPath());
    Cvars c;
    c.set("r.TAA.Enable", "1");
    c.set("r.Bloom.Quality", "3");
    c.set("r.ScreenPercentage", "71");
    CHECK(resolvePostSettings(t2).taa);
    CHECK(resolvePostSettings(t2).bloomQuality == 3);
    CHECK(resolvePostSettings(t2).screenPercentage == 71);
    CHECK(resolvePostSettings(t2).catmullRom);
    CHECK_FALSE(resolvePostSettings(t0).taa);
    CHECK(resolvePostSettings(t0).bloomQuality == 1);
    CHECK(resolvePostSettings(t0).screenPercentage == 71);
    CHECK_FALSE(resolvePostSettings(t0).catmullRom);
    c.set("r.Upscale.Filter", "Bilinear");
    CHECK_FALSE(resolvePostSettings(t2).catmullRom);
    c.set("r.Upscale.Filter", "nonsense"); // a warning, the default
    CHECK(resolvePostSettings(t2).catmullRom);
    c.set("r.TAA.Enable", "0");
    c.set("r.Bloom.Quality", "0");
    c.set("r.ScreenPercentage", "100");
    CHECK_FALSE(resolvePostSettings(t2).hdrPath());
    c.set("r.HDR.Force", "1");
    CHECK(resolvePostSettings(t2).forceHdr);
    CHECK(resolvePostSettings(t2).hdrPath());
}

TEST_CASE("the inverse of the tonemap operators") {
    for (const TonemapOp op : {TonemapOp::PbrNeutral, TonemapOp::Aces, TonemapOp::None}) {
        CAPTURE(int(op));
        float worst = 0.0f;
        for (int i = 0; i <= 199; ++i) { // display greys 0 .. 0.995
            const float v = float(i) * 0.005f;
            worst = std::max(worst, difference(toneMap(inverseToneMap({v, v, v}, op), op), {v, v, v}));
        }
        CHECK(worst <= 1e-3f);
        // Every display colour that the operator makes: forward from an HDR grid, back and forward again.
        for (const float r : {0.0f, 0.01f, 0.05f, 0.2f, 0.6f, 0.9f, 1.5f, 4.0f, 12.0f}) {
            for (const float g : {0.0f, 0.02f, 0.1f, 0.5f, 1.0f, 3.0f}) {
                for (const float b : {0.0f, 0.03f, 0.3f, 0.8f, 2.0f}) {
                    Rgb d = toneMap({r, g, b}, op);
                    d = {std::min(d[0], 0.995f), std::min(d[1], 0.995f), std::min(d[2], 0.995f)};
                    const float peak = std::max({d[0], d[1], d[2]});
                    if (op == TonemapOp::PbrNeutral && peak > 0.99f) {
                        continue; // 0.995 changes its hue
                    }
                    worst = std::max(worst, difference(toneMap(inverseToneMap(d, op), op), d));
                }
            }
        }
        CHECK(worst <= 1e-3f);
    }
    // A colour that PbrNeutral cannot make becomes darker, with its hue and without bleaching.
    const Rgb red = toneMap(inverseToneMap({1.0f, 0.0f, 0.0f}, TonemapOp::PbrNeutral), TonemapOp::PbrNeutral);
    CHECK(red[0] == doctest::Approx(0.76).epsilon(0.002));
    CHECK(red[1] <= 0.002f);
    CHECK(red[2] <= 0.002f);
}

TEST_CASE("with the pins no post pass is recorded") {
    Fixture f = open(sample("DamagedHelmet"));
    (void)render(f);
    const eng::FrameStats st = f.r->frameStats();
    CHECK(st.graphPasses == 1); // main.0
    CHECK(st.graphCulled == 0);
    CHECK(st.graphTransients == 1); // its depth
    CHECK(st.drawCalls == 1);
    CHECK(st.renderWidth == kSize);
    CHECK(st.renderHeight == kSize);
    Cvars c;
    c.set("r.HDR.Force", "1");
    (void)render(f);
    CHECK(f.r->frameStats().graphPasses == 2);
    CHECK(f.r->frameStats().graphTransients == 2);
    CHECK(f.r->frameStats().drawCalls == 2);
    CHECK(f.r->frameStats().graphBarriers > st.graphBarriers);
    done(f);
}

TEST_CASE("r.HDR.Force = 1 equals the direct path (opaque and MASK, every operator, UNORM and sRGB)") {
    Device dev;
    for (const eng::rhi::Format format : {eng::rhi::Format::RGBA8_UNORM, eng::rhi::Format::RGBA8_SRGB}) {
        for (const char* model : {"DamagedHelmet", "TextureLinearInterpolationTest"}) {
            CAPTURE(int(format));
            CAPTURE(model);
            DirectScene s(*dev.d, sample(model), kSize, format);
            for (const float exposure : {1.0f, 2.5f}) {
                for (const uint32_t op : {0u, 1u, 2u}) {
                    CAPTURE(exposure);
                    CAPTURE(op);
                    s.frame.exposure = exposure;
                    s.frame.tonemap = op;
                    s.frame.environmentBackground = op != 2;
                    s.frame.clear[0] = 0.2f;
                    s.frame.clear[1] = 0.5f;
                    s.frame.clear[2] = 0.7f;
                    s.settings.forceHdr = false;
                    const std::vector<uint8_t> direct = s.render();
                    s.settings.forceHdr = true;
                    CHECK(maxDifference(direct, s.render()) <= 2);
                }
            }
            s.close();
        }
    }
}

TEST_CASE("an opaque splat looks the same in the HDR path") {
    const std::array<std::array<float, 3>, 3> colors{{{0.2f, 0.6f, 0.4f}, {0.9f, 0.85f, 0.7f}, {0.05f, 0.02f, 0.3f}}};
    for (const char* space : {"srgb_rec709_display", "lin_rec709_display"}) {
        for (size_t n = 0; n < colors.size(); ++n) {
            CAPTURE(space);
            CAPTURE(n);
            Fixture f = open(fillingSplat(space, colors[n]));
            f.r->setCamera(cameraAt({0, 0, 1}, {0, 0, 0}));
            for (const char* op : {"PbrNeutral", "Aces", "None"}) {
                CAPTURE(op);
                Cvars c;
                c.set("r.Tonemap", op);
                const std::array<int, 3> direct = pixel(render(f), int(kSize) / 2, int(kSize) / 2);
                c.set("r.HDR.Force", "1");
                const std::array<int, 3> hdr = pixel(render(f), int(kSize) / 2, int(kSize) / 2);
                for (size_t k = 0; k < 3; ++k) {
                    if (std::string_view(space).starts_with("srgb")) {
                        CHECK(std::abs(direct[k] - colors[n][k] * 255.0f) <= 2.0f);
                    }
                    CHECK(std::abs(direct[k] - hdr[k]) <= 3);
                }
            }
            done(f);
        }
    }
}

TEST_CASE("r.ScreenPercentage: render size, constant image, place of the object, resize") {
    Fixture f = open(sample("DamagedHelmet"));
    REQUIRE(f.r->settings().set("r.Background.Color", "0.2,0.5,0.7"));
    const eng::Image full = render(f);
    const std::array<double, 3> want = object(full);
    for (const char* filter : {"CatmullRom", "Bilinear"}) {
        for (const uint32_t p : {50u, 71u, 100u, 133u, 200u}) {
            CAPTURE(filter);
            CAPTURE(p);
            Cvars c;
            c.set("r.Upscale.Filter", filter);
            c.set("r.ScreenPercentage", std::to_string(p));
            const eng::Image img = render(f); // kSize x kSize, checked there
            const FgSize at = renderSize({kSize, kSize}, p);
            CHECK(f.r->frameStats().renderWidth == at.width);
            CHECK(f.r->frameStats().renderHeight == at.height);
            CHECK(f.r->frameStats().graphPasses == (p == 100 ? 1 : 3));
            CHECK(f.r->frameStats().sceneRebuilds == 0);
            const std::array<double, 3> got = object(img);
            CHECK(std::abs(got[0] - want[0]) <= 0.5);
            CHECK(std::abs(got[1] - want[1]) <= 0.5);
            CHECK(std::abs(got[2] - want[2]) <= 0.02 * want[2]);

            f.r->setCamera(cameraAt({0, 0, 50}, {0, 0, 90})); // away from the object
            const eng::Image flat = render(f);
            int low = 255, high = 0;
            for (size_t i = 0; i < flat.rgba8.size(); i += 4) {
                for (size_t k = 0; k < 3; ++k) {
                    const int d = int(flat.rgba8[i + k]) - int(std::array<int, 3>{51, 128, 179}[k]);
                    low = std::min(low, d);
                    high = std::max(high, d);
                }
                CHECK_MESSAGE(flat.rgba8[i + 3] == 255, i);
            }
            CHECK(low >= -1);
            CHECK(high <= 1);
            f.r->setCamera(f.camera);
        }
    }
    Cvars c;
    c.set("r.ScreenPercentage", "50");
    for (const uint32_t size : {200u, 77u, kSize}) {
        f.r->resize(size, size);
        (void)render(f, size);
        CHECK(f.r->frameStats().renderWidth == (size + 1) / 2);
    }
    done(f);
}

TEST_CASE("picking uses output pixels whatever the render size is") {
    Fixture f = open(sample("Box"));
    const auto hit = [&] {
        const auto h = f.r->pick(f.scene, f.r->pixelRay(kSize / 2.0f + 20.0f, kSize / 2.0f + 10.0f));
        REQUIRE(h.has_value());
        REQUIRE(h->has_value());
        return (*h)->point;
    };
    (void)render(f);
    const auto before = hit();
    Cvars c;
    c.set("r.ScreenPercentage", "50");
    (void)render(f);
    CHECK(hit() == before);
    done(f);
}

TEST_CASE("100 random switches: validation 0, the pool stays bounded") {
    Device dev;
    DirectScene s(*dev.d, sample("DamagedHelmet"), 160);
    std::mt19937 rng(8);
    const std::array<uint32_t, 6> percentages{25, 50, 87, 100, 133, 200};
    uint32_t most = 0;
    for (int i = 0; i < 100; ++i) {
        s.settings.screenPercentage = percentages[rng() % percentages.size()];
        s.settings.catmullRom = rng() % 2 != 0;
        s.settings.forceHdr = rng() % 2 != 0;
        REQUIRE(s.run(0.0).has_value());
        most = std::max(most, s.pool.textureCount());
    }
    CHECK(most <= 14); // two HDR sizes and a depth per percentage at most, minus what they share
    s.settings = {};
    for (int i = 0; i < 9; ++i) {
        REQUIRE(s.run(0.0).has_value());
    }
    CHECK(s.pool.textureCount() == 1);
    s.close();
}

} // TEST_SUITE
