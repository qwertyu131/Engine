// Hardware instancing (plan F8 Task 7, engine/renderer/InstanceBatches.h).
//
//   renderer_instancing_tests --backend=vulkan|d3d11|d3d11-fl10_0|d3d12 [doctest options]
//                                                                    (ctest unit.renderer.instancing.<backend>)
//
// An instanced draw is only an optimisation: every image here is compared byte for byte with the one that
// r.Instancing.Enable = 0 gives, and the draw counts show that the batches exist. T0 has no storage buffers: its images and
// counts do not change with the cvar.
// Its own process: it sets cvars at Console.
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "DirectScene.h"
#include "RendererTestMain.h"
#include "renderer/InstanceBatches.h"
#include "renderer/RenderSettings.h"

#include <nlohmann/json.hpp>

#include <fstream>

using namespace facade_test;
using namespace eng::renderer;
namespace asset = eng::asset;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_instancing_tests", {"vulkan", "d3d11", "d3d11-fl10_0", "d3d12", "metal"},
                                       g_desc);
}

namespace {

bool t0() { return g_desc.d3d11FeatureLevelCap == 0xa000; }
std::filesystem::path f08(const char* file) { return u8(ENG_TEST_ASSET_DIR) / "f08" / file; }

struct Cvar { // set at Console, put back at the end
    eng::CVar* c;
    eng::CVarValue before;
    Cvar(const char* name, const char* value) : c(find(name)), before(c->value()) {
        REQUIRE(eng::CVarRegistry::get().set(name, value, eng::CVarSource::Console));
    }
    ~Cvar() { (void)c->set(before, eng::CVarSource::Console); }
    static eng::CVar* find(const char* name) {
        (void)renderCVars();
        eng::CVar* v = eng::CVarRegistry::get().find(name);
        REQUIRE_MESSAGE(v != nullptr, name);
        return v;
    }
};

struct Shot {
    eng::Image image;
    uint32_t draws = 0, shadowDraws = 0;
};
Shot shoot(Fixture& f, const char* instancing, double time = 0.0) {
    const Cvar c("r.Instancing.Enable", instancing);
    f.r->setTime(time);
    Shot s;
    s.image = render(f);
    s.draws = f.r->frameStats().drawCalls;
    s.shadowDraws = f.r->frameStats().shadowDraws;
    return s;
}

} // namespace

TEST_SUITE("renderer.instancing") {

TEST_CASE("buildInstanceBatches: runs of equal keys, in list order; a batch of one takes no place in the buffer") {
    const uint64_t keys[] = {7, 7, 7, 3, 7, 7, 9};
    std::vector<DrawItem> draws(std::size(keys));
    const auto key = [&](const DrawItem& it) { return keys[&it - draws.data()]; };
    const std::vector<InstanceBatch> b = buildInstanceBatches(draws, key);
    REQUIRE(b.size() == 4);
    const uint32_t want[4][3] = {{0, 0, 3}, {3, 0, 1}, {4, 3, 2}, {6, 0, 1}};
    for (size_t i = 0; i < 4; ++i) {
        CAPTURE(i);
        CHECK(b[i].firstDraw == want[i][0]);
        CHECK(b[i].firstInstance == want[i][1]);
        CHECK(b[i].count == want[i][2]);
    }
    CHECK(buildInstanceBatches({}, key).empty());
}

TEST_CASE("SimpleInstancing: 125 draws become one; T0 keeps them and gives the reason") {
    Fixture f = open(sample("SimpleInstancing"));
    const Shot off = shoot(f, "0"), on = shoot(f, "1");
    CHECK(off.draws >= 125);
    CHECK(f.r->sceneInfo(f.scene).drawCount == 125);
    CHECK(on.draws == (t0() ? off.draws : off.draws - 124));
    CHECK(on.image.rgba8 == off.image.rgba8);
    bool found = false;
    for (const eng::FeatureStatus& s : f.r->sceneInfo(f.scene).features) {
        if (s.feature == "EXT_mesh_gpu_instancing") {
            found = true;
            CHECK(s.state == (t0() ? eng::FeatureState::Fallback : eng::FeatureState::On));
            CHECK(s.detail == (t0() ? "per-instance draws: no vertex storage buffers" : "instanced draws (storage buffer)"));
        }
    }
    CHECK(found);
    done(f);
}

TEST_CASE("instances_grid: mirrored, second material, BLEND, diffuse transmission, animated parent, lights: the same image") {
    Fixture f = open(f08("instances_grid.gltf"));
    f.camera = *f.r->sceneCamera(f.scene, 0);
    f.r->setCamera(f.camera);
    const Cvar noMerge("r.Shadow.MergeCasters", "0"); // it takes the casters first (plan F8 Task 8, test_clusters.cpp)
    std::vector<uint8_t> first;
    for (const char* maxLights : {"64", "2"}) { // 2: the sun and the nearest lamp, so neighbours select different lights
        CAPTURE(maxLights);
        const Cvar lights("r.Lighting.MaxLights", maxLights);
        for (const double time : {0.0, 0.5}) {
            CAPTURE(time);
            const Cvar noCache("r.Shadow.Cache", "0"); // the counts of a frame that draws every tile
            const Shot off = shoot(f, "0", time), on = shoot(f, "1", time);
            CHECK(on.image.rgba8 == off.image.rgba8);
            CHECK(off.shadowDraws > 0);
            if (t0()) {
                CHECK(on.draws == off.draws);
                CHECK(on.shadowDraws == off.shadowDraws);
            } else {
                CHECK(on.draws < off.draws);
                CHECK(on.shadowDraws < off.shadowDraws / 2);
            }
            if (first.empty()) {
                first = on.image.rgba8;
            } else {
                CHECK(on.image.rgba8 != first); // the time and the light limit show
            }
        }
    }
    done(f);
}

TEST_CASE("a hidden instanced node leaves its batch; front face and material split one") {
    eng::rhi::DeviceDesc dd;
    dd.backend = g_desc.backend;
    dd.warp = g_desc.warp;
    dd.gpuValidation = g_desc.gpuValidation;
    dd.d3d11FeatureLevelCap = g_desc.d3d11FeatureLevelCap;
    auto dev = eng::rhi::createDevice(dd);
    REQUIRE(dev.has_value());
    // Only the nodes named here are visible; -> draws of the main pass and the shadow pass (no light: the main pass only).
    struct Result {
        std::vector<uint8_t> on, off;
    };
    const auto renderNodes = [&](std::vector<std::string> names) {
        DirectScene::Setup setup;
        setup.edit = [&](asset::ModelData& m) {
            for (asset::Node& n : m.nodes) {
                n.visible = std::find(names.begin(), names.end(), n.name) != names.end();
            }
        };
        DirectScene s(**dev, f08("instances_grid.gltf"), kSize, eng::rhi::Format::RGBA8_UNORM, setup);
        Result r;
        {
            const Cvar c("r.Instancing.Enable", "0");
            r.off = s.render();
        }
        const Cvar c("r.Instancing.Enable", "1");
        r.on = s.render();
        s.close();
        CHECK(r.on == r.off);
        return r;
    };
    const Result both = renderNodes({"grid", "mirrored", "red"});
    const Result noRed = renderNodes({"grid", "mirrored"});
    const Result grid = renderNodes({"grid"});
    const Result none = renderNodes({});
    CHECK(both.on != noRed.on);
    CHECK(noRed.on != grid.on);
    CHECK(grid.on != none.on);
    CHECK((*dev)->validationErrorCount() == 0);
}

TEST_CASE("draw counts per node set: a batch joins the draws of equal keys and no others") {
    // Straight from above the opaque draws, sorted by distance, come node by node: row, mirrored, red, grid. So each change
    // of the key starts one batch.
    eng::Camera above;
    above.position = {0.0f, 50.0f, -5.0f};
    above.target = {0.0f, 0.0f, -5.0f};
    above.up = {0.0f, 0.0f, -1.0f};
    above.yfov = 0.25f;
    above.znear = 1.0f;
    above.zfar = 100.0f;
    const Cvar noMerge("r.Shadow.MergeCasters", "0"), noCache("r.Shadow.Cache", "0");
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path() / u8(std::string("eng f8t7 ") + eng::rhi::toString(g_desc.backend) + (t0() ? " t0" : ""));
    std::filesystem::create_directories(dir);
    // Draws of the main pass with only these mesh nodes visible (KHR_node_visibility), instancing off and on.
    const auto draws = [&](const std::vector<std::string>& names, const char* maxLights = "64") {
        nlohmann::json j;
        std::ifstream(f08("instances_grid.gltf"), std::ios::binary) >> j;
        for (nlohmann::json& n : j["nodes"]) {
            if (n.contains("mesh") && std::find(names.begin(), names.end(), n.at("name").get<std::string>()) == names.end()) {
                n["extensions"]["KHR_node_visibility"] = {{"visible", false}};
            }
        }
        j["extensionsUsed"].push_back("KHR_node_visibility");
        const std::filesystem::path file = dir / "nodes.gltf";
        std::ofstream(file, std::ios::binary) << j.dump();
        const Cvar lights("r.Lighting.MaxLights", maxLights);
        Fixture f = open(file);
        f.r->setCamera(above);
        const Shot off = shoot(f, "0"), on = shoot(f, "1");
        CHECK(on.image.rgba8 == off.image.rgba8);
        done(f);
        return std::array{off.draws - off.shadowDraws, on.draws - on.shadowDraws};
    };
    const std::array<uint32_t, 2> none = draws({}); // the background
    CHECK(none[0] == none[1]);
    struct Row {
        const char* what;
        std::vector<std::string> nodes;
        uint32_t instances, batches;
    };
    const Row rows[] = {
        {"one node", {"grid"}, 49, 1},
        {"two nodes with one mesh and front face", {"grid", "row"}, 56, 1},
        {"front face", {"grid", "mirrored"}, 54, 2},
        {"material", {"grid", "red"}, 56, 2},
        {"front face and material", {"grid", "mirrored", "red"}, 61, 3},
        {"BLEND stays single", {"glass"}, 5, 5},
        {"diffuse transmission stays single", {"leaf"}, 3, 3},
    };
    for (const Row& r : rows) {
        CAPTURE(r.what);
        const std::array<uint32_t, 2> n = draws(r.nodes);
        CHECK(n[0] - none[0] == r.instances);
        CHECK(n[1] - none[1] == (t0() ? r.instances : r.batches));
    }
    const std::array<uint32_t, 2> n = draws({"grid"}, "2"); // the sun and the nearest lamp: neighbours select different lights
    CHECK(n[0] - none[0] == 49);
    if (t0()) {
        CHECK(n[1] == n[0]);
    } else {
        CHECK(n[1] - none[1] > 1);
        CHECK(n[1] < n[0]);
    }
    std::filesystem::remove_all(dir);
}

TEST_CASE("10,000 instances: one draw, no validation message") {
    Fixture f = open(f08("instances_10k.gltf"));
    f.camera = *f.r->sceneCamera(f.scene, 0);
    f.r->setCamera(f.camera);
    const Shot on = shoot(f, "1");
    CHECK(f.r->sceneInfo(f.scene).drawCount == 10000);
    if (!t0()) {
        CHECK(on.draws <= 3);
        const Shot off = shoot(f, "0");
        CHECK(off.draws >= 10000);
        CHECK(on.image.rgba8 == off.image.rgba8);
    } else {
        CHECK(on.draws >= 10000);
    }
    CHECK(count(on.image, isBackground) < size_t(kSize) * kSize * 3 / 4); // the field fills the lower part, with gaps
    done(f);
}

} // TEST_SUITE
