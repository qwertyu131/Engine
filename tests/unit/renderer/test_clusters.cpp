// Clustered lighting and merged shadow casters (plan F8 Task 8, engine/renderer/Clusters.h, Shadows.h).
//
//   renderer_cluster_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]
//                                                                    (ctest unit.renderer.clusters.<backend>)
//
// The grid is checked against the lights themselves: whatever cell the pixel shader's formula gives for a point, the lights
// that reach the point are in it. T0 has no storage buffers: the cvars change nothing there.
// Its own process: it sets cvars at Console.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "RendererTestMain.h"
#include "renderer/Clusters.h"
#include "renderer/RenderSettings.h"
#include "renderer/Shadows.h"
#include "rhi/ShaderLibrary.h"

#include <random>

using namespace facade_test;
using namespace eng::renderer;
namespace asset = eng::asset;
namespace rhi = eng::rhi;
namespace scene = eng::scene;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_cluster_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"}, g_desc);
}

namespace {

bool t0() { return g_desc.d3d11FeatureLevelCap == 0xa000; }
std::filesystem::path f08(const char* file) { return u8(ENG_TEST_ASSET_DIR) / "f08" / file; }

SceneLight pointLight(const scene::Vec3& position, float range, float intensity = 1.0f) {
    SceneLight l;
    l.position = position;
    l.range = range;
    l.intensity = intensity;
    return l;
}

scene::Mat4 orthographic(float xmag, float ymag, float n, float f) {
    scene::Mat4 p = scene::Mat4::identity();
    p.at(0, 0) = 1.0f / xmag;
    p.at(1, 1) = 1.0f / ymag;
    p.at(2, 2) = 1.0f / (n - f);
    p.at(2, 3) = n / (n - f);
    return p;
}

struct TestCamera {
    scene::Vec3 eye;
    scene::Mat4 view, proj;
    ClusterView cv;
    TestCamera(const scene::Vec3& e, const scene::Vec3& target, const scene::Mat4& p, float n, float f)
        : eye(e), view(scene::lookAt(e, target, {0, 1, 0})), proj(p), cv{view.m, p.m, n, f, {640, 360}} {}

    // shaders/pbr/lights.hlsli lightRange(); -1: the point is not on the screen.
    int cellOf(const scene::Vec3& p) const {
        const scene::Mat4 vp = proj * view;
        float clip[4];
        for (int r = 0; r < 4; ++r) {
            clip[r] = vp.at(r, 0) * p[0] + vp.at(r, 1) * p[1] + vp.at(r, 2) * p[2] + vp.at(r, 3);
        }
        if (clip[3] <= 0.0f || std::abs(clip[0]) >= clip[3] || std::abs(clip[1]) >= clip[3] || clip[2] < 0.0f || clip[2] > clip[3]) {
            return -1;
        }
        const float px = (clip[0] / clip[3] * 0.5f + 0.5f) * float(cv.renderSize.width);
        const float py = (0.5f - clip[1] / clip[3] * 0.5f) * float(cv.renderSize.height);
        const float depth = -(view.at(2, 0) * p[0] + view.at(2, 1) * p[1] + view.at(2, 2) * p[2] + view.at(2, 3));
        const ClusterSlices s = clusterSlices(cv);
        const int x = std::min(int(px / (float(cv.renderSize.width) / kClusterX)), int(kClusterX) - 1);
        const int y = std::min(int(py / (float(cv.renderSize.height) / kClusterY)), int(kClusterY) - 1);
        const int z = int(std::clamp(std::log(std::max(depth, 1e-20f)) * s.scale + s.bias, 0.0f, float(kClusterZ - 1)));
        return x + int(kClusterX) * (y + int(kClusterY) * z);
    }
};

std::span<const uint32_t> lightsOf(const ClusterGrid& g, size_t cell) {
    return std::span(g.indices).subspan(g.cells[cell][0], g.cells[cell][1]);
}

struct Restore { // sets cvars at Console, puts them back at the end
    std::vector<std::pair<eng::CVar*, eng::CVarValue>> before{};
    void set(const char* name, const char* value) {
        (void)renderCVars();
        eng::CVar* c = eng::CVarRegistry::get().find(name);
        REQUIRE_MESSAGE(c != nullptr, name);
        before.emplace_back(c, c->value());
        REQUIRE(eng::CVarRegistry::get().set(name, value, eng::CVarSource::Console));
    }
    ~Restore() {
        for (auto it = before.rbegin(); it != before.rend(); ++it) {
            (void)it->first->set(it->second, eng::CVarSource::Console);
        }
    }
};

std::unique_ptr<rhi::IDevice> device() {
    rhi::DeviceDesc dd;
    dd.backend = g_desc.backend;
    dd.warp = g_desc.warp;
    dd.gpuValidation = g_desc.gpuValidation;
    dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
    dd.validation = true;
    auto d = rhi::createDevice(dd);
    REQUIRE(d.has_value());
    return std::move(*d);
}

// The texels of a shadow atlas, copied by a pass (shaders/test/depth_sample.hlsl) at the end of a frame.
struct AtlasReader {
    rhi::IDevice& d;
    rhi::PipelineHandle pipeline;
    std::vector<rhi::Handle> owned;
    explicit AtlasReader(rhi::IDevice& device) : d(device) {
        rhi::GraphicsPipelineDesc pd;
        const char* key = d.caps().tier == 0 ? "default-t0" : "default";
        for (const auto& [entry, out] : {std::pair{"VSMain", &pd.vs}, std::pair{"PSMain", &pd.ps}}) {
            auto blob = rhi::ShaderLibrary::load(u8(ENG_TEST_SHADER_LIB_DIR), "depth_sample", entry, d.caps().backend, key);
            REQUIRE(blob.has_value());
            auto s = d.createShader(*blob);
            REQUIRE(s.has_value());
            *out = *s;
            owned.push_back(*s);
        }
        pd.colorFormats = {rhi::Format::RGBA32_FLOAT};
        auto p = d.createGraphicsPipeline(pd);
        REQUIRE(p.has_value());
        pipeline = *p;
        owned.push_back(*p);
    }
    std::vector<std::byte> read(DirectScene& s, double time, bool opaque, uint32_t size) {
        rhi::TextureDesc td;
        td.width = td.height = size;
        td.format = rhi::Format::RGBA32_FLOAT;
        td.usage = rhi::TextureUsage::RenderTarget | rhi::TextureUsage::CopySrc;
        auto copy = d.createTexture(td);
        REQUIRE(copy.has_value());
        rhi::ResourceState state = rhi::ResourceState::Undefined;
        rhi::BindGroupHandle group;
        const auto r = s.run(time, true, {}, [&](FrameGraph& graph) {
            const rhi::TextureHandle atlas = s.mr->shadowAtlas(opaque);
            REQUIRE(bool(atlas));
            rhi::BindGroupDesc gd;
            gd.pipeline = pipeline;
            gd.space = 2;
            gd.entries = {{"depthTexture", atlas}};
            auto g = d.createBindGroup(gd);
            REQUIRE(g.has_value());
            group = *g;
            const FgTexture target = graph.import("atlas copy", *copy, &state, rhi::ResourceState::CopySrc, {size, size});
            const FgTexture source = graph.import("atlas", atlas, &s.mr->shadowAtlasState(opaque), std::nullopt, {size, size});
            graph.raster("atlas copy", [this, &group, size](FgContext& c) -> eng::Result<void> {
                     rhi::ICommandList& cmd = c.cmd();
                     cmd.setViewport({0.0f, 0.0f, float(size), float(size), 0.0f, 1.0f});
                     cmd.setScissor({0, 0, size, size});
                     cmd.setPipeline(pipeline);
                     cmd.setBindGroup(2, group);
                     cmd.draw(3, 1, 0, 0);
                     return {};
                 })
                .color(target, FgLoad::DontCare)
                .read(source);
        });
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        auto texels = d.readbackSubresource(*copy, 0, 0);
        REQUIRE_MESSAGE(texels.has_value(), (texels ? std::string() : texels.error().message));
        d.destroy(group);
        d.destroy(*copy);
        return std::move(*texels);
    }
    ~AtlasReader() {
        for (auto it = owned.rbegin(); it != owned.rend(); ++it) {
            d.destroy(*it);
        }
    }
};

size_t texelsBelowOne(const std::vector<std::byte>& rgba) {
    size_t n = 0;
    for (size_t i = 0; i + 16 <= rgba.size(); i += 16) {
        float v;
        std::memcpy(&v, &rgba[i], 4);
        n += v < 1.0f ? 1 : 0;
    }
    return n;
}

void addNodeLight(asset::ModelData& m, asset::Light::Type type, std::array<float, 3> at, std::array<float, 4> rotation, float intensity) {
    asset::Light l;
    l.type = type;
    l.intensity = intensity;
    m.lights.push_back(l);
    asset::Node n;
    n.translation = at;
    n.rotation = rotation;
    n.light = int(m.lights.size()) - 1;
    m.nodes.push_back(n);
    m.scenes[size_t(std::max(0, m.defaultScene))].nodes.push_back(int(m.nodes.size()) - 1);
}

} // namespace

TEST_SUITE("renderer.clusters") {

TEST_CASE("no light that reaches a point is missing from the point's cell") {
    const scene::Vec3 eye{3.0f, 2.0f, 8.0f};
    const TestCamera cameras[] = {
        {eye, {0, 0, 0}, scene::perspectiveRhZo(0.9f, 640.0f / 360.0f, 0.05f, 60.0f), 0.05f, 60.0f},
        {eye, {0, 0, 0}, scene::perspectiveInfiniteRhZo(1.4f, 640.0f / 360.0f, 0.1f), 0.1f, std::numeric_limits<float>::infinity()},
        {eye, {-20, 5, 1}, orthographic(12.0f, 7.0f, 0.0f, 50.0f), 0.0f, 50.0f},
    };
    std::mt19937 rng(20261224);
    const auto uniform = [&](float a, float b) { return a + (b - a) * float(rng()) / 4294967296.0f; };
    std::vector<SceneLight> lights;
    for (int i = 0; i < 1000; ++i) {
        lights.push_back(pointLight({uniform(-30, 30), uniform(-20, 20), uniform(-40, 20)}, uniform(0.05f, 6.0f)));
    }
    lights[1] = pointLight({4.0f, 2.5f, 11.0f}, 9.0f);     // behind the first camera, reaches in front of it
    lights[2] = pointLight(eye, 3.0f);                     // around the eye
    lights[3] = pointLight({5.0f, 0.0f, 0.0f}, 0.0f);      // no range
    lights[4] = pointLight({5.0f, 0.0f, 0.0f}, -1.0f);
    lights[5].type = asset::Light::Type::Directional;
    lights[6] = pointLight({0, 0, 0}, 100.0f);
    lights[6].enabled = false;
    lights[7] = pointLight({0, 0, 0}, 100.0f);
    lights[7].visible = false;
    for (const TestCamera& cam : cameras) {
        ClusterGrid g;
        buildClusters(cam.cv, lights, 1024, g);
        REQUIRE(g.cells.size() == size_t(kClusterX) * kClusterY * kClusterZ);
        CHECK(g.droppedLights == 0);
        size_t entries = 0;
        for (size_t c = 0; c < g.cells.size(); ++c) {
            const auto l = lightsOf(g, c);
            entries += l.size();
            REQUIRE(std::adjacent_find(l.begin(), l.end(), std::greater_equal<>()) == l.end()); // ascending, each once
            for (const uint32_t always : {3u, 4u, 5u}) {
                REQUIRE(std::binary_search(l.begin(), l.end(), always));
            }
            REQUIRE_FALSE(std::binary_search(l.begin(), l.end(), 6u));
            REQUIRE_FALSE(std::binary_search(l.begin(), l.end(), 7u));
        }
        CHECK(entries == g.indices.size());
        CHECK(entries < g.cells.size() * 60); // the grid is worth it: 1000 lights
        // Points in the view, half of them just inside the range of some light.
        size_t tested = 0, reached = 0, missing = 0;
        for (int i = 0; i < 200'000 && tested < 1000; ++i) {
            scene::Vec3 p{uniform(-30, 30), uniform(-20, 20), uniform(-45, 12)};
            if (i % 2) {
                const SceneLight& l = lights[size_t(rng() % lights.size())];
                const scene::Vec3 d = scene::normalize({uniform(-1, 1), uniform(-1, 1), uniform(-1, 1)});
                for (int k = 0; k < 3; ++k) {
                    p[k] = l.position[k] + d[k] * std::max(l.range, 0.1f) * 0.999f;
                }
            }
            const int cell = cam.cellOf(p);
            if (cell < 0) {
                continue;
            }
            ++tested;
            const auto in = lightsOf(g, size_t(cell));
            for (uint32_t k = 0; k < lights.size(); ++k) {
                const scene::Vec3 d = scene::sub(p, lights[k].position);
                if (lights[k].enabled && lights[k].visible && lights[k].range > 0.0f && scene::dot(d, d) < lights[k].range * lights[k].range) {
                    ++reached;
                    missing += std::binary_search(in.begin(), in.end(), k) ? 0 : 1;
                }
            }
        }
        CHECK(tested == 1000);
        CHECK(reached > 500);
        CHECK(missing == 0);
    }
}

TEST_CASE("a cell keeps the brightest perCell lights; the others are counted") {
    const TestCamera cam({0, 0, 10}, {0, 0, 0}, scene::perspectiveRhZo(0.9f, 640.0f / 360.0f, 0.1f, 100.0f), 0.1f, 100.0f);
    std::vector<SceneLight> lights;
    for (int i = 0; i < 6; ++i) {
        lights.push_back(pointLight({0, 0, 0}, 1000.0f, float(i == 1 ? 100 : i == 4 ? 50 : 1 + i)));
    }
    lights.push_back(pointLight({0, 0, 0}, -1.0f));
    lights.back().type = asset::Light::Type::Directional; // always the strongest
    ClusterGrid g;
    buildClusters(cam.cv, lights, 3, g);
    CHECK(g.droppedLights == 4);
    for (size_t c = 0; c < g.cells.size(); ++c) {
        const auto l = lightsOf(g, c);
        REQUIRE(std::ranges::equal(l, std::array{1u, 4u, 6u}));
    }
    buildClusters(cam.cv, lights, 7, g);
    CHECK(g.droppedLights == 0);
    CHECK(g.cells[0][1] == 7);
    buildClusters(cam.cv, {}, 7, g);
    CHECK(g.indices.empty());
    CHECK(g.cells.size() == size_t(kClusterX) * kClusterY * kClusterZ);
}

TEST_CASE("merged ranges join neighbours and small gaps of drawable casters") {
    MergedCasters m;
    for (const uint32_t n : {30u, 60u, 90u, kMaxGapIndices + 3u, 30u}) {
        m.firstIndex.push_back(m.firstIndex.empty() ? 0u : m.firstIndex.back() + m.indexCount.back());
        m.indexCount.push_back(n);
    }
    const std::vector<bool> all(5, true), noThird{true, true, false, true, true};
    const std::vector<uint32_t> neighbours{0, 1}, gap{0, 2, 3}, over{1, 3}, apart{2, 4};
    CHECK((mergedRanges(m, neighbours, all) == std::vector<IndexRange>{{0, 90}}));
    CHECK((mergedRanges(m, gap, all) == std::vector<IndexRange>{{0, 183 + kMaxGapIndices}}));
    CHECK((mergedRanges(m, over, noThird) == std::vector<IndexRange>{{30, 60}, {180, kMaxGapIndices + 3}}));
    CHECK((mergedRanges(m, apart, all) == std::vector<IndexRange>{{90, 90}, {183 + kMaxGapIndices, 30}}));
    CHECK(mergedRanges(m, {}, all).empty());
}

TEST_CASE("up to 64 lights: clustered and forward give the same image") {
    Fixture f = open(f08("instances_grid.gltf")); // a sun, three point lights with ranges
    f.camera = *f.r->sceneCamera(f.scene, 0);
    f.r->setCamera(f.camera);
    for (int i = 0; i < 24; ++i) {
        eng::LightInfo l;
        l.type = i % 3 == 0 ? eng::LightType::Spot : eng::LightType::Point;
        l.position = {-4.0f + float(i % 8) * 1.2f, 1.5f + 0.2f * float(i % 3), -4.0f + 3.5f * float(i / 8)};
        l.direction = {0.0f, -1.0f, 0.0f};
        l.color = {i % 2 ? 1.0f : 0.3f, 0.6f, i % 5 ? 0.4f : 1.0f};
        l.intensity = 3.0f;
        l.range = i % 4 ? 2.5f : 0.0f;
        auto id = f.r->addLight(f.scene, l);
        REQUIRE(id.has_value());
        if (i == 5 || i == 6) { // a point and a spot light that are switched off
            REQUIRE(f.r->setLightEnabled(f.scene, *id, false));
        }
    }
    Restore cv;
    cv.set("r.Shadow.Cache", "0");
    for (const char* time : {"0", "1"}) {
        f.r->setTime(time[0] == '0' ? 0.0 : 0.5);
        cv.set("r.Lighting.Clustered", "0");
        const eng::Image forward = render(f);
        cv.set("r.Lighting.Clustered", "1");
        const eng::Image clustered = render(f);
        const int diff = maxDifference(forward.rgba8, clustered.rgba8);
        MESSAGE("largest difference " << diff << " / 255");
        CHECK(diff <= (t0() ? 0 : 1));
        CHECK(f.r->frameStats().shadowTiles > 6);
    }
    cv.set("r.Lighting.Punctual", "0");
    const eng::Image dark = render(f);
    cv.set("r.Lighting.Punctual", "1");
    CHECK(maxDifference(render(f).rgba8, dark.rgba8) > 50); // the lights show
    done(f);
}

// Every feature of the frame at once (review of the merge of F8 Batches C and D): batches, merged casters and clusters render
// at 71 %, and their motion vectors feed TAA. Instancing and merging change no pixel of any frame; clusters at most what they
// change in the plain frame (the case above).
TEST_CASE("TAA, bloom, 71 %, clusters, instances and merged casters in one moving frame") {
    if (t0()) {
        return; // no instancing, merging, clusters or TAA there
    }
    constexpr int kFrames = 16;
    struct Run {
        std::vector<std::vector<uint8_t>> images;
        uint32_t draws = 0, shadowDraws = 0, moved = 0;
    };
    const auto run = [&](const char* batches, const char* clustered) {
        CAPTURE(batches);
        CAPTURE(clustered);
        Fixture f = open(f08("instances_grid.gltf")); // a sun and three point lights with shadows, a row that turns
        f.camera = *f.r->sceneCamera(f.scene, 0);
        f.r->setCamera(f.camera);
        Restore cv;
        cv.set("r.TAA.Enable", "1");
        cv.set("r.Bloom.Quality", "3");
        cv.set("r.ScreenPercentage", "71");
        cv.set("r.Lighting.Clustered", clustered);
        cv.set("r.Instancing.Enable", batches);
        cv.set("r.Shadow.MergeCasters", batches);
        Run r;
        for (int i = 0; i < kFrames; ++i) {
            f.r->setTime(double(i) / 60.0);
            r.images.push_back(render(f).rgba8);
            const eng::FrameStats s = f.r->frameStats();
            CHECK(s.historyFrame == uint64_t(i));
            CHECK(s.renderWidth == 273); // 71 % of 384
            r.draws += s.drawCalls;
            r.shadowDraws += s.shadowDraws;
            r.moved += s.movedDraws;
        }
        CHECK(r.shadowDraws > 0);
        CHECK(r.moved > 0);
        done(f); // no validation message
        return r;
    };
    const Run on = run("1", "1"), off = run("0", "1"), forward = run("1", "0");
    CHECK(on.draws < off.draws);
    CHECK(on.shadowDraws < off.shadowDraws);
    CHECK(on.moved == off.moved);
    CHECK(on.images.back() != on.images.front());
    int clusterDiff = 0;
    for (int i = 0; i < kFrames; ++i) {
        CAPTURE(i);
        CHECK(on.images[i] == off.images[i]);
        clusterDiff = std::max(clusterDiff, maxDifference(on.images[i], forward.images[i]));
    }
    MESSAGE("largest difference of clustered to forward " << clusterDiff << " / 255");
    CHECK(clusterDiff <= 1);
}

TEST_CASE("512 lights: clustered draws every one, forward 64 per object") {
    Fixture f = open(f08("lights_512.gltf"));
    f.camera = *f.r->sceneCamera(f.scene, 0);
    f.camera.aspectRatio = 1.0f;
    f.r->setCamera(f.camera);
    REQUIRE(f.r->lights(f.scene).size() == 512);
    const eng::LightInfo l = f.r->lights(f.scene)[400];
    const std::array<int, 2> at = project(viewProj(f.camera, 1.0), {l.position[0], 0.0, l.position[2]});
    REQUIRE(at[0] > 0);
    REQUIRE(at[0] < int(kSize));
    REQUIRE(at[1] > 0);
    REQUIRE(at[1] < int(kSize));
    const auto sum = [&](const eng::Image& i) {
        const auto p = pixel(i, at[0], at[1]);
        return p[0] + p[1] + p[2];
    };
    Restore cv;
    cv.set("r.Shadow.Enable", "0");
    cv.set("r.IBL.Intensity", "0"); // the probe reads the lights only
    cv.set("r.Lighting.Clustered", "0");
    const eng::Image forward = render(f);
    cv.set("r.Lighting.Clustered", "1");
    const eng::Image on = render(f);
    REQUIRE(f.r->setLightEnabled(f.scene, 400, false));
    const eng::Image without = render(f);
    MESSAGE("under light 400: forward " << sum(forward) << ", clustered " << sum(on) << ", clustered without it " << sum(without));
    if (t0()) {
        CHECK(on.rgba8 == forward.rgba8);
    } else {
        CHECK(sum(on) > sum(forward) + 60);
        CHECK(sum(on) > sum(without) + 60);
    }
    done(f);
}

TEST_CASE("the grid of a frame: nothing dropped, the same with jitter, empty with forward lighting") {
    if (t0()) {
        return;
    }
    auto dev = device();
    DirectScene s(*dev, f08("lights_512.gltf"));
    s.frame.lighting.shadows = false;
    s.frame.lighting.clustered = true;
    s.render();
    const ClusterGrid plain = s.mr->clusterGrid();
    CHECK(plain.cells.size() == size_t(kClusterX) * kClusterY * kClusterZ);
    CHECK_FALSE(plain.indices.empty());
    s.settings.forceHdr = true;
    s.frame.jitterPixels = {0.45f, -0.4f};
    s.render();
    CHECK(s.mr->clusterGrid() == plain);
    s.frame.lighting.clustered = false;
    s.render();
    CHECK(s.mr->clusterGrid().cells.empty());
    s.close();
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("merged casters: the atlas is byte-equal, the draws at most half (Sponza, sun and eight point lights)") {
    auto dev = device();
    DirectScene::Setup setup;
    setup.edit = [](asset::ModelData& m) {
        addNodeLight(m, asset::Light::Type::Directional, {0, 0, 0}, {-0.68f, 0.1f, 0.1f, 0.72f}, 3.0f);
        for (const float x : {-10.0f, -3.5f, 3.5f, 10.0f}) {
            for (const float z : {-2.5f, 2.5f}) {
                addNodeLight(m, asset::Light::Type::Point, {x, 2.0f, z}, {0, 0, 0, 1}, 20.0f);
            }
        }
    };
    {
        DirectScene s(*dev, sample("Sponza"), kSize, rhi::Format::RGBA8_UNORM, setup);
        AtlasReader reader(*dev);
        s.frame.lighting.shadowResolution = 512;
        s.frame.lighting.shadowCache = false;
        std::vector<std::byte> atlas[2];
        std::vector<uint8_t> image[2];
        uint32_t draws[2]{};
        for (const bool merge : {false, true}) {
            s.frame.lighting.mergeCasters = merge;
            atlas[merge] = reader.read(s, 0.0, false, 4096);
            image[merge] = s.image();
            draws[merge] = s.mr->lastShadowDraws();
        }
        MESSAGE("shadow draws: " << draws[0] << " single, " << draws[1] << " merged");
        CHECK(texelsBelowOne(atlas[0]) > 1'000'000);
        CHECK(atlas[0] == atlas[1]);
        CHECK(image[0] == image[1]);
        CHECK(draws[0] > 1000);
        if (t0()) {
            CHECK(draws[1] == draws[0]);
        } else {
            CHECK(draws[1] * 2 <= draws[0]);
        }
        s.close();
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("a caster that moves leaves the merged buffer; both atlases stay equal to single draws") {
    auto dev = device();
    {
        DirectScene s(*dev, f08("instances_grid.gltf"));
        AtlasReader reader(*dev);
        s.frame.lighting.shadowResolution = 256;
        s.frame.lighting.shadowCache = false;
        uint32_t mergedDraws[2]{};
        int k = 0;
        for (const double time : {0.0, 0.5}) {
            CAPTURE(time);
            for (const bool opaque : {false, true}) { // the leaves transmit light: two atlases
                CAPTURE(opaque);
                s.frame.lighting.mergeCasters = false;
                const std::vector<std::byte> single = reader.read(s, time, opaque, 1280);
                s.frame.lighting.mergeCasters = true;
                const std::vector<std::byte> merged = reader.read(s, time, opaque, 1280);
                CHECK(texelsBelowOne(single) > 10'000);
                CHECK(single == merged);
                mergedDraws[k] = s.mr->lastShadowDraws();
            }
            ++k;
        }
        MESSAGE("shadow draws with the row at rest " << mergedDraws[0] << ", turned " << mergedDraws[1]);
        if (!t0()) {
            CHECK(mergedDraws[1] > mergedDraws[0]);
        }
        // The cache redraws the tiles of the moved casters only, and gives the same atlas.
        s.frame.lighting.shadowCache = true;
        const std::vector<std::byte> cachedStart = reader.read(s, 0.25, false, 1280);
        const std::vector<std::byte> cached = reader.read(s, 0.5, false, 1280);
        s.frame.lighting.shadowCache = false;
        CHECK(cached == reader.read(s, 0.5, false, 1280));
        CHECK(cached != cachedStart);
        s.close();
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("a hidden caster leaves the merged shadow too (KHR_node_visibility: CubeVisibility)") {
    Fixture f = open(sample("CubeVisibility"));
    eng::LightInfo sun;
    sun.type = eng::LightType::Directional;
    sun.intensity = 3.0f;
    sun.direction = {-0.3f, -0.8f, -0.5f};
    REQUIRE(f.r->addLight(f.scene, sun).has_value());
    Restore cv;
    cv.set("r.Shadow.Cache", "0");
    std::vector<uint8_t> image[2][2]; // merged, time
    uint32_t draws[2][2]{};
    for (const bool merge : {true, false}) {
        cv.set("r.Shadow.MergeCasters", merge ? "1" : "0");
        for (const bool hidden : {false, true}) { // the blue cube hides at 0.5
            f.r->setTime(hidden ? 0.75 : 0.25);
            image[merge][hidden] = render(f).rgba8;
            draws[merge][hidden] = f.r->frameStats().shadowDraws;
        }
    }
    CHECK(image[1][0] == image[0][0]);
    CHECK(image[1][1] == image[0][1]);
    CHECK(image[0][0] != image[0][1]);
    CHECK(draws[0][1] < draws[0][0]);
    CHECK(draws[1][0] > 0);
    if (t0()) {
        CHECK(draws[1][0] == draws[0][0]);
    } else {
        CHECK(draws[1][0] < draws[0][0]); // merged draws were used
    }
    done(f);
}

} // TEST_SUITE
