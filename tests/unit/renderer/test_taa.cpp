// TAA with the reactive mask, FXAA at T0 (plan F8 Task 5; engine/renderer/Taa.h, PostChain.h).
//
//   renderer_taa_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]
//                                                               (ctest unit.renderer.taa.<backend>)
//
// The ghosting cases compare each frame with the same frame at r.TAA.HistoryWeight 0 (same jitter, no history). The scenes
// they move are made here: unlit quads on a dark floor, seen from the front. T0 runs only the FXAA cases.
// Its own process: it sets cvars at Console.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "RendererTestMain.h"
#include "Compare.h"
#include "renderer/Jitter.h"
#include "renderer/RenderSettings.h"

#include <cmath>
#include <functional>
#include <random>
#include <utility>

using namespace facade_test;
using namespace eng::renderer;
namespace scene = eng::scene;
namespace asset = eng::asset;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_taa_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"}, g_desc);
}

namespace {

constexpr uint32_t kN = 256;
using Bytes = std::vector<uint8_t>;
bool t0() { return g_desc.d3d11FeatureLevelCap == 0xa000; }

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

struct Cvar { // set at Console, put back at the end
    eng::CVar* c;
    eng::CVarValue before;
    Cvar(const char* name, const char* value) : c(eng::CVarRegistry::get().find(name)), before(c->value()) {
        REQUIRE(eng::CVarRegistry::get().set(name, value, eng::CVarSource::Console));
    }
    ~Cvar() { (void)c->set(before, eng::CVarSource::Console); }
};

PostSettings taaSettings(float historyWeight = 0.9f) {
    PostSettings s;
    s.taa = true;
    s.taaSamples = 8;
    s.taaHistoryWeight = historyWeight;
    return s;
}

DirectScene::Setup everythingMoves() { // every node and `visible` can change
    DirectScene::Setup s;
    s.writes = [](const asset::ModelData& m) {
        eng::interactivity::WriteSet w;
        w.nodes.assign(m.nodes.size(), 1);
        w.meshWeights.assign(m.meshes.size(), 1);
        w.materials.assign(m.materials.size(), 0);
        w.lights.assign(m.lights.size(), 0);
        w.cameras.assign(m.cameras.size(), 0);
        w.visibility = true;
        return w;
    };
    return s;
}

struct Rect { // in pixels of the kN x kN image, from its centre, y up; a linear colour
    float x0, y0, x1, y1;
    std::array<float, 4> color;
};
constexpr float kPixel = 2.0f / float(kN); // world units on the plane z = 0 (frontCamera)

// Two unlit meshes: node 0 the floor at z = 0, node 1 the mover right in front of it.
std::filesystem::path flatScene(const std::string& name, const std::vector<Rect>& floor, const std::vector<Rect>& mover, bool blend) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "eng_test_taa";
    std::filesystem::create_directories(dir);
    const std::string file = name + "_" + std::to_string(int(g_desc.backend)) + "_" + std::to_string(g_desc.d3d11FeatureLevelCap);
    std::ofstream bin(dir / (file + ".bin"), std::ios::binary);
    size_t offset = 0;
    nlohmann::json accessors = nlohmann::json::array(), views = nlohmann::json::array(), meshes = nlohmann::json::array();
    const auto add = [&](const auto& data, int componentType, const char* type, size_t count) {
        const size_t bytes = data.size() * sizeof(data[0]);
        bin.write(reinterpret_cast<const char*>(data.data()), std::streamsize(bytes));
        views.push_back({{"buffer", 0}, {"byteOffset", offset}, {"byteLength", bytes}});
        offset += bytes;
        accessors.push_back({{"bufferView", views.size() - 1}, {"componentType", componentType}, {"count", count}, {"type", type}});
        return accessors.size() - 1;
    };
    for (const std::vector<Rect>* rects : {&floor, &mover}) {
        const float z = rects == &floor ? 0.0f : 0.001f;
        std::vector<float> positions, colors;
        std::vector<uint32_t> indices;
        std::array<float, 3> lo{1e9f, 1e9f, z}, hi{-1e9f, -1e9f, z};
        for (const Rect& r : *rects) {
            const uint32_t base = uint32_t(positions.size() / 3);
            for (const auto& [x, y] : {std::pair{r.x0, r.y0}, {r.x1, r.y0}, {r.x1, r.y1}, {r.x0, r.y1}}) {
                const std::array<float, 3> p{x * kPixel, y * kPixel, z};
                positions.insert(positions.end(), p.begin(), p.end());
                colors.insert(colors.end(), r.color.begin(), r.color.end());
                for (size_t k = 0; k < 2; ++k) {
                    lo[k] = std::min(lo[k], p[k]);
                    hi[k] = std::max(hi[k], p[k]);
                }
            }
            for (const uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) {
                indices.push_back(base + i);
            }
        }
        const size_t position = add(positions, 5126, "VEC3", positions.size() / 3);
        accessors.back()["min"] = lo;
        accessors.back()["max"] = hi;
        const size_t color = add(colors, 5126, "VEC4", colors.size() / 4);
        const size_t index = add(indices, 5125, "SCALAR", indices.size());
        nlohmann::json primitive{{"attributes", {{"POSITION", position}, {"COLOR_0", color}}}, {"indices", index}, {"material", rects == &floor ? 0 : 1}};
        meshes.push_back({{"primitives", nlohmann::json::array({primitive})}});
    }
    const nlohmann::json unlit{{"KHR_materials_unlit", nlohmann::json::object()}};
    nlohmann::json doc{{"asset", {{"version", "2.0"}}}, {"scene", 0}, {"extensionsUsed", {"KHR_materials_unlit"}}, {"accessors", accessors}, {"bufferViews", views}, {"meshes", meshes}};
    doc["buffers"] = {{{"byteLength", offset}, {"uri", file + ".bin"}}};
    doc["scenes"] = {{{"nodes", {0, 1}}}};
    doc["nodes"] = {{{"mesh", 0}}, {{"mesh", 1}}};
    doc["materials"] = {{{"extensions", unlit}}, {{"extensions", unlit}, {"alphaMode", blend ? "BLEND" : "OPAQUE"}}};
    std::ofstream(dir / (file + ".gltf"), std::ios::binary) << doc.dump();
    return dir / (file + ".gltf");
}

void frontCamera(DirectScene& s) {
    eng::Camera c;
    c.position = {0, 0, 5};
    c.target = {0, 0, 0};
    c.yfov = 2.0f * std::atan(0.2f); // 2 units high at the origin
    c.znear = 0.1f;
    c.zfar = 100.0f;
    s.camera(c);
    s.frame.environmentBackground = false;
    s.frame.tonemap = 2;
}

const std::vector<Rect> kDarkFloor{{-200, -200, 200, 200, {0.02f, 0.03f, 0.04f, 1}}};

std::array<int, 3> at(const Bytes& img, size_t i) { return {img[i * 4], img[i * 4 + 1], img[i * 4 + 2]}; }
int difference(const std::array<int, 3>& a, const std::array<int, 3>& b) {
    return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}

struct Ghost {
    size_t uncovered = 0; // pixels that showed the moving object, but not in the last three frames
    int worst = 0;        // difference there from the frame without history, 0..255
};
// Plays `poseAt` (frame -> pose) over `frames` frames with and without history. `images`: the last frame of both.
Ghost ghosting(eng::rhi::IDevice& d, const std::filesystem::path& file, uint32_t frames, const std::function<void(DirectScene&)>& init,
               const std::function<scene::Pose(const asset::ModelData&, uint32_t)>& poseAt, std::array<Bytes, 2>* images = nullptr) {
    DirectScene with(d, file, kN, eng::rhi::Format::RGBA8_UNORM, everythingMoves());
    DirectScene without(d, file, kN, eng::rhi::Format::RGBA8_UNORM, everythingMoves());
    with.settings = taaSettings();
    without.settings = taaSettings(0.0f);
    init(with);
    init(without);
    std::vector<uint32_t> lastSeen(size_t(kN) * kN, UINT32_MAX);
    // At the outline of the object the two frames differ by design: one is antialiased.
    const auto outline = [&](size_t i, uint32_t n) {
        const int x = int(i % kN), y = int(i / kN);
        for (int ny = std::max(y - 1, 0); ny <= std::min(y + 1, int(kN) - 1); ++ny) {
            for (int nx = std::max(x - 1, 0); nx <= std::min(x + 1, int(kN) - 1); ++nx) {
                if (lastSeen[size_t(ny) * kN + size_t(nx)] == n) {
                    return true;
                }
            }
        }
        return false;
    };
    Ghost g;
    Bytes a, b;
    for (uint32_t n = 0; n < frames; ++n) {
        const scene::Pose pose = poseAt(with.model, n);
        with.mr->setExternalPose(&pose, n + 1);
        without.mr->setExternalPose(&pose, n + 1);
        a = with.render();
        b = without.render();
        const std::array<int, 3> back = at(b, 0); // the corner always shows the floor
        for (size_t i = 0; i < lastSeen.size(); ++i) {
            if (difference(at(b, i), back) > 1) {
                lastSeen[i] = n;
            }
        }
        for (size_t i = 0; i < lastSeen.size(); ++i) { // free since the frame n - 2 or longer
            if (lastSeen[i] != UINT32_MAX && n - lastSeen[i] >= 3 && !outline(i, n)) {
                ++g.uncovered;
                g.worst = std::max(g.worst, difference(at(a, i), at(b, i)));
            }
        }
    }
    if (images) {
        *images = {std::move(a), std::move(b)};
    }
    with.close();
    without.close();
    return g;
}

double contrast(const Bytes& img, const std::vector<size_t>& pixels) { // standard deviation of green
    double sum = 0, squares = 0;
    for (const size_t i : pixels) {
        const double v = img[i * 4 + 1];
        sum += v;
        squares += v * v;
    }
    const double n = double(pixels.size());
    return std::sqrt(std::max(0.0, squares / n - sum / n * (sum / n)));
}

double flip(const Bytes& a, const Bytes& b) {
    const auto image = [](const Bytes& rgba) { return eng::golden::Image{int(kN), int(kN), 3, rgba}; };
    const auto r = eng::golden::compare(image(a), image(b));
    REQUIRE(r.has_value());
    return r->flipMean;
}

} // namespace

TEST_SUITE("renderer.taa") {

TEST_CASE("resolvePostSettings: TAA at T1 / T2, FXAA at T0") {
    (void)renderCVars();
    eng::rhi::DeviceCaps t2, t0caps;
    t2.tier = 2;
    t0caps.tier = 0;
    CHECK_FALSE(resolvePostSettings(t2).taa); // the pins
    CHECK_FALSE(resolvePostSettings(t0caps).fxaa);
    const Cvar on("r.TAA.Enable", "1");
    const Cvar samples("r.TAA.Samples", "16"), weight("r.TAA.HistoryWeight", "0.5");
    const PostSettings high = resolvePostSettings(t2), low = resolvePostSettings(t0caps);
    CHECK(high.taa);
    CHECK_FALSE(high.fxaa);
    CHECK(high.taaSamples == 16);
    CHECK(high.taaHistoryWeight == 0.5f);
    CHECK_FALSE(low.taa);
    CHECK(low.fxaa);
    CHECK_FALSE(low.hdrPath());
}

TEST_CASE("a still scene settles; two runs are byte-identical") {
    if (t0()) {
        return;
    }
    Device dev;
    for (const std::string model : {"DamagedHelmet", "Fox", "AlphaBlendModeTest"}) {
        for (const uint32_t percentage : {100u, 71u}) {
            CAPTURE(model);
            CAPTURE(percentage);
            // The jitter repeats after 8 frames at 100 % and after 16 at 71 %.
            const uint32_t period = jitterLength(8, renderSize({kN, kN}, percentage), {kN, kN});
            CHECK(period == (percentage == 100 ? 8u : 16u));
            std::array<Bytes, 2> frame32;
            for (Bytes& out : frame32) {
                DirectScene s(*dev.d, sample(model.c_str()), kN);
                s.settings = taaSettings();
                s.settings.screenPercentage = percentage;
                for (int i = 0; i < 32; ++i) {
                    out = s.render();
                }
                Bytes later = out;
                int next = 0;
                for (uint32_t i = 0; i < period; ++i) {
                    const Bytes before = std::exchange(later, s.render());
                    next = std::max(next, maxDifference(before, later));
                }
                CHECK(maxDifference(out, later) <= 1);
                if (&out == &frame32[0]) {
                    MESSAGE(model << " at " << percentage << " %: from one frame to the next at most " << next << " / 255");
                }
                s.close();
            }
            CHECK(frame32[0] == frame32[1]);
        }
    }
}

TEST_CASE("32 frames are closer to a 64-sample average than one frame") {
    if (t0()) {
        return;
    }
    Device dev;
    DirectScene s(*dev.d, sample("DamagedHelmet"), kN);
    s.settings.forceHdr = true;
    s.frame.environmentBackground = false; // the sky has no edges, only the rounding of the average to 8 bits
    std::vector<double> sum(size_t(kN) * kN * 4, 0.0); // of the images; not of linear light: TAA blends c / (1 + luma)
    for (uint32_t i = 0; i < 64; ++i) {
        s.frame.jitterPixels = jitterOffset(i, 64);
        const Bytes img = s.render();
        for (size_t k = 0; k < img.size(); ++k) {
            sum[k] += img[k];
        }
    }
    Bytes average(sum.size());
    for (size_t k = 0; k < sum.size(); ++k) {
        average[k] = uint8_t(std::lround(sum[k] / 64.0));
    }
    s.frame.jitterPixels = {};
    const double single = flip(s.render(), average);
    s.settings = taaSettings();
    Bytes taa;
    for (int i = 0; i < 32; ++i) {
        taa = s.render();
    }
    const double settled = flip(taa, average);
    MESSAGE("mean FLIP against the average: one frame " << single << ", TAA " << settled);
    CHECK(settled < 0.8 * single);
    s.close();
}

TEST_CASE("no ghost behind a moving opaque box") {
    if (t0()) {
        return;
    }
    Device dev;
    const auto file = flatScene("box", kDarkFloor, {{-16, -16, 16, 16, {0.9f, 0.8f, 0.7f, 1}}}, false);
    const Ghost g = ghosting(*dev.d, file, 20, frontCamera, [](const asset::ModelData& m, uint32_t n) {
        scene::Pose p = scene::restPose(m);
        p.nodes[1].translation[0] = (-90.0f + 8.0f * float(n)) * kPixel;
        return p;
    });
    CHECK(g.uncovered > 10000);
    CHECK(g.worst <= 3);
}

TEST_CASE("no ghost behind a moving skinned model") {
    if (t0()) {
        return;
    }
    Device dev;
    const Ghost g = ghosting(
        *dev.d, sample("Fox"), 20,
        [](DirectScene& s) {
            s.frame.environmentBackground = false;
            s.frame.clear[0] = s.frame.clear[1] = s.frame.clear[2] = 0.1f;
        },
        [](const asset::ModelData& m, uint32_t n) {
            const uint32_t clip[] = {2}; // Run
            scene::Pose p = scene::restPose(m);
            scene::applyAnimations(m, clip, double(n) / 60.0, true, p);
            for (const int root : m.scenes[0].nodes) {
                p.nodes[root].translation[2] += -40.0f + 5.0f * float(n);
            }
            return p;
        });
    CHECK(g.uncovered > 1000);
    CHECK(g.worst <= 3);
}

TEST_CASE("a moving BLEND quad leaves no ghost and keeps its texture (reactive mask)") {
    if (t0()) {
        return;
    }
    Device dev;
    std::mt19937 rng(5);
    std::vector<Rect> cells; // noise of 3 x 3 pixels
    for (int y = -8; y < 8; ++y) {
        for (int x = -8; x < 8; ++x) {
            const float v = float(rng() % 1000) / 1000.0f;
            cells.push_back({x * 3.0f, y * 3.0f, x * 3.0f + 3, y * 3.0f + 3, {v, v, v, 0.6f}});
        }
    }
    std::array<Bytes, 2> last;
    constexpr uint32_t kFrames = 20;
    const auto x = [](uint32_t n) { return -70.0f + 5.0f * float(n); };
    const Ghost g = ghosting(
        *dev.d, flatScene("blend", kDarkFloor, cells, true), kFrames, frontCamera,
        [&](const asset::ModelData& m, uint32_t n) {
            scene::Pose p = scene::restPose(m);
            p.nodes[1].translation[0] = x(n) * kPixel;
            return p;
        },
        &last);
    CHECK(g.uncovered > 5000);
    CHECK(g.worst <= 3);
    std::vector<size_t> inside;
    const int middle = int(kN) / 2 + int(x(kFrames - 1));
    for (int py = int(kN) / 2 - 20; py < int(kN) / 2 + 20; ++py) {
        for (int px = middle - 20; px < middle + 20; ++px) {
            inside.push_back(size_t(py) * kN + size_t(px));
        }
    }
    const double kept = contrast(last[0], inside) / contrast(last[1], inside);
    MESSAGE("ghost " << g.worst << ", contrast of the moving texture: " << kept << " of a frame without history");
    CHECK(kept >= 0.75); // 0.67 without the mask
}

TEST_CASE("a moving texture stays sharp: the history follows the motion vectors") {
    if (t0()) {
        return;
    }
    Device dev;
    std::mt19937 rng(6);
    std::vector<Rect> cells;
    for (int y = -8; y < 8; ++y) {
        for (int x = -8; x < 8; ++x) {
            const float v = float(rng() % 1000) / 1000.0f;
            cells.push_back({x * 5.0f, y * 5.0f, x * 5.0f + 5, y * 5.0f + 5, {v, v, v, 1}});
        }
    }
    const auto file = flatScene("noise", kDarkFloor, cells, false);
    const auto last = [&](float step) { // the last of 24 frames, which ends at x = 0
        DirectScene s(*dev.d, file, kN, eng::rhi::Format::RGBA8_UNORM, everythingMoves());
        s.settings = taaSettings();
        frontCamera(s);
        Bytes img;
        for (uint32_t n = 0; n < 24; ++n) {
            scene::Pose p = scene::restPose(s.model);
            p.nodes[1].translation[0] = step * (float(n) - 23.0f) * kPixel;
            s.mr->setExternalPose(&p, n + 1);
            img = s.render();
        }
        s.close();
        return img;
    };
    const Bytes still = last(0.0f), moving = last(3.0f);
    std::vector<size_t> inside;
    double error = 0;
    for (size_t y = kN / 2 - 32; y < kN / 2 + 32; ++y) {
        for (size_t x = kN / 2 - 32; x < kN / 2 + 32; ++x) {
            inside.push_back(y * kN + x);
            error += difference(at(still, y * kN + x), at(moving, y * kN + x));
        }
    }
    error /= double(inside.size());
    MESSAGE("mean difference of the moving from the still texture " << error << " / 255");
    CHECK(error <= 6.0);
    CHECK(contrast(moving, inside) >= 0.95 * contrast(still, inside));
}

TEST_CASE("a NaN or an infinite pixel does not stay in the history") {
    if (t0()) {
        return;
    }
    Device dev;
    // The colours are vertex data: the glTF number 1e39 is not a float, so the bytes are set after loading.
    DirectScene::Setup setup = everythingMoves();
    setup.edit = [](asset::ModelData& m) {
        auto& colors = m.meshes[1].primitives[0].color0;
        for (size_t i = 0; i < colors.size(); ++i) {
            colors[i][0] = i < 4 ? std::numeric_limits<float>::quiet_NaN() : std::numeric_limits<float>::infinity();
        }
    };
    const auto file = flatScene("nan", kDarkFloor, {{-20, -20, 0, 20, {1, 1, 1, 1}}, {0, -20, 20, 20, {1, 1, 1, 1}}}, false);
    DirectScene s(*dev.d, file, kN, eng::rhi::Format::RGBA8_UNORM, setup);
    s.settings = taaSettings();
    frontCamera(s);
    const scene::Pose shown = scene::restPose(s.model);
    scene::Pose hidden = shown;
    hidden.visible[1] = 0;
    s.mr->setExternalPose(&hidden, 1);
    const Bytes clean = s.render();
    s.mr->setExternalPose(&shown, 2);
    s.render();
    s.render();
    s.mr->setExternalPose(&hidden, 3);
    s.render();
    s.render();
    CHECK(maxDifference(s.render(), clean) <= 3);
    s.close();
}

TEST_CASE("the history starts again: after resetTemporalHistory(), after another scene") {
    if (t0()) {
        return;
    }
    const Cvar on("r.TAA.Enable", "1");
    std::array<eng::Image, 2> fresh; // frames 1 and 32 of a new renderer
    {
        Fixture f = open(sample("DamagedHelmet"));
        fresh[0] = render(f);
        for (int i = 1; i < 32; ++i) {
            fresh[1] = render(f);
        }
        CHECK(fresh[0].rgba8 != fresh[1].rgba8);
        f.r->resetTemporalHistory();
        CHECK(render(f).rgba8 == fresh[0].rgba8);
        done(f);
    }
    Fixture f = open(sample("BoxTextured"));
    for (int i = 0; i < 5; ++i) {
        (void)render(f);
    }
    auto a = f.r->loadAsset(sample("DamagedHelmet"));
    REQUIRE(a.has_value());
    auto s = f.r->instantiate(*a);
    REQUIRE(s.has_value());
    f.r->setCamera(f.r->fitCamera(*s, 1.0f));
    CHECK(render(f).rgba8 == fresh[0].rgba8);
    eng::Image last;
    for (int i = 1; i < 32; ++i) {
        last = render(f);
    }
    CHECK(last.rgba8 == fresh[1].rgba8);
    done(f);
}

TEST_CASE("r.TAA.Enable = 0 has no history; a frame that was not drawn leaves none") {
    if (t0()) {
        return;
    }
    Device dev;
    DirectScene s(*dev.d, sample("BoxTextured"), kN);
    s.settings.forceHdr = true;
    s.render();
    REQUIRE(s.post);
    CHECK(s.post->historyTextures() == 0);
    uint32_t most = 0;
    for (int i = 0; i < 20; ++i) {
        const bool hdr = i % 3 != 0;
        s.settings = taaSettings();
        s.render();
        s.render();
        CHECK(s.post->historyTextures() == 2);
        most = std::max(most, s.pool.textureCount());
        s.settings = {};
        s.settings.forceHdr = hdr; // off by the HDR path and by the direct path
        s.render();
        CHECK(s.post->historyTextures() == 0);
    }
    CHECK(most <= 8);
    s.settings = taaSettings();
    const Bytes first = s.render();
    s.render();
    s.mr->resetHistory();
    CHECK(s.run(0.0, false).has_value()); // the first frame of the new history is dropped
    s.mr->resetHistory();
    CHECK(s.render() == first);
    // Dropped after the reset was taken: the next frame has nothing to read.
    s.mr->resetHistory();
    CHECK(s.run(0.0, false).has_value());
    s.render();
    s.close();
}

TEST_CASE("FXAA at T0: edges change, flat areas do not, after both paths") {
    if (!t0()) {
        return;
    }
    Device dev;
    for (const eng::rhi::Format format : {eng::rhi::Format::RGBA8_UNORM, eng::rhi::Format::RGBA8_SRGB}) {
        DirectScene s(*dev.d, sample("DamagedHelmet"), kN, format);
        s.frame.environmentBackground = false;
        s.frame.clear[0] = s.frame.clear[1] = s.frame.clear[2] = 0.7f;
        for (const bool hdr : {false, true}) {
            CAPTURE(int(format));
            CAPTURE(hdr);
            s.settings = {};
            s.settings.forceHdr = hdr;
            const Bytes off = s.render();
            const uint32_t passes = s.stats.passes;
            s.settings.fxaa = true;
            const Bytes on = s.render();
            CHECK(s.stats.passes == passes + 1);
            size_t flat = 0, flatChanged = 0, edges = 0, changed = 0;
            for (int y = 1; y < int(kN) - 1; ++y) {
                for (int x = 1; x < int(kN) - 1; ++x) {
                    const size_t i = size_t(y) * kN + size_t(x);
                    int contrastHere = 0;
                    for (int k = 0; k < 9; ++k) {
                        contrastHere = std::max(contrastHere, difference(at(off, i), at(off, i + size_t(k / 3) * kN + size_t(k % 3) - kN - 1)));
                    }
                    const bool differs = std::memcmp(&off[i * 4], &on[i * 4], 4) != 0;
                    if (contrastHere <= 3) {
                        ++flat;
                        flatChanged += differs ? 1 : 0;
                    } else if (contrastHere > 100) {
                        ++edges;
                        changed += differs ? 1 : 0;
                    }
                }
            }
            CAPTURE(flat);
            CAPTURE(edges);
            CHECK(flat > 10000);
            CHECK(flatChanged == 0);
            CHECK(edges > 200);
            CHECK(changed > edges / 2);
        }
        s.close();
    }
}

TEST_CASE("T0 through the facade: r.TAA.Enable = 1 runs FXAA and no TAA") {
    if (!t0()) {
        return;
    }
    Fixture f = open(sample("DamagedHelmet"));
    const eng::Image off = render(f);
    CHECK(f.r->frameStats().graphPasses == 1);
    const Cvar on("r.TAA.Enable", "1");
    const eng::Image first = render(f);
    CHECK(f.r->frameStats().graphPasses == 2);
    CHECK(f.r->frameStats().historyFrame == 0);
    CHECK(first.rgba8 != off.rgba8);
    CHECK(render(f).rgba8 == first.rgba8); // no jitter
    done(f);
}

} // TEST_SUITE
