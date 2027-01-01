// Asynchronous asset loading through the renderer facade (plan F7 Task 7, Review Focus 4). Offscreen.
//
//   renderer_async_tests --backend=vulkan|d3d11|d3d12 [doctest options]   (ctest unit.renderer.async.<backend>)
//
//   frame time   at least 60 frames of IridescenceMetallicSpheres render while ABeautifulGame loads; no renderFrame call
//                before Ready takes longer than 3 x the median. A round starts the load again until it has 60 frames.
//                The clock is the wall clock, so other programs can stretch single frames: the scene has 346 draws (long
//                frames on the CPU) and up to 5 rounds run, one of which must hold (a load that blocks the render thread
//                fails every one). Five rounds are for ctest on a shared machine; the evidence of a phase gate is a run
//                alone under the bench lock that holds in round 1, Debug and Release, on the three backends.
//   equality     the first frame after instantiate equals the one of a synchronous load byte for byte.
//   states       Loading until pollAssets / waitForAsset / renderFrame; instantiate, assetInfo and the errors per state.
//   lifetime     release while Loading, double release, the renderer destroyed or finished while Loading, a load after a
//                failure.
//   graph        the behaviour graph of an async load is parsed with the cvars of the loadAssetAsync call (plan F8 Task 12).
//   stages       Renderer::instantiateStats (plan F8 Task 12).
// Its own process (cvars at Code).
#define DOCTEST_CONFIG_IMPLEMENT
#include "FacadeTestUtil.h"

#include "RendererTestMain.h"

#include <chrono>
#include <new>
#include <optional>
#include <thread>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#if defined(_WIN32) && defined(_DEBUG)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

// The Debug runtime fills every new and every freed block while it holds the lock of its heap. A worker that allocates
// 16 MB of pixels therefore stops each small allocation of the render thread: a 64-byte malloc waited up to 214 ms in a
// stand-alone measurement, 0.3 ms with the Release runtime. The frame-time case would measure that runtime and not the
// engine, so this program takes its C++ allocations from the process heap, as a Release build does.
void* operator new(std::size_t size) {
    if (void* p = HeapAlloc(GetProcessHeap(), 0, size ? size : 1)) {
        return p;
    }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    if (p) {
        HeapFree(GetProcessHeap(), 0, p);
    }
}
void operator delete(void* p, std::size_t) noexcept { operator delete(p); }
#endif

using namespace facade_test;

int main(int argc, char** argv) {
    return eng::test::rendererTestMain(argc, argv, "renderer_async_tests", {"vulkan", "d3d11", "d3d12", "metal"}, g_desc);
}

namespace {

int processId() {
#ifdef _WIN32
    return _getpid();
#else
    return static_cast<int>(getpid());
#endif
}

double msSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

std::unique_ptr<eng::Renderer> create(uint32_t width = kSize, uint32_t height = kSize) {
    eng::RendererDesc d = g_desc;
    d.width = width;
    d.height = height;
    d.shaderDir = u8(ENG_TEST_SHADER_LIB_DIR);
    d.assetDir = u8(ENG_TEST_ASSET_DIR);
    auto r = eng::Renderer::create(d);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    REQUIRE((*r)->settings().set("r.Background", "Color"));
    REQUIRE((*r)->settings().set("r.Background.Color", "1,0,1"));
    return std::move(*r);
}

eng::AssetHandle startLoad(eng::Renderer& r, const std::filesystem::path& file) {
    const auto a = r.loadAssetAsync(file);
    REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
    return *a;
}

eng::Image firstFrame(eng::Renderer& r, eng::AssetHandle asset) {
    const auto t0 = std::chrono::steady_clock::now();
    const auto s = r.instantiate(asset); // the GPU part: on the render thread
    std::printf("instantiate: %.1f ms\n", msSince(t0));
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    r.setCamera(r.fitCamera(*s, 1.0f));
    REQUIRE(r.renderFrame().has_value());
    auto img = r.readback();
    REQUIRE(img.has_value());
    return std::move(*img);
}

void finish(eng::Renderer& r) {
    const auto f = r.finish();
    REQUIRE_MESSAGE(f.has_value(), (f ? std::string() : f.error().message));
    CHECK(r.validationErrorCount() == 0);
}

const char* kBadFile = "f03/bad/node_cycle.gltf";

} // namespace

TEST_SUITE("renderer.async") {

TEST_CASE("frames go on while an asset loads; then its first frame equals the synchronous path") {
    auto r = create(1920, 1080);
    const auto spheres = r->loadAsset(sample("IridescenceMetallicSpheres"));
    REQUIRE(spheres.has_value());
    const auto scene = r->instantiate(*spheres);
    REQUIRE(scene.has_value());
    r->setCamera(r->fitCamera(*scene, 1920.0f / 1080.0f));
    for (int i = 0; i < 30; ++i) { // one-time work of the first frames (pipelines, uploads)
        REQUIRE(r->renderFrame().has_value());
    }
    eng::AssetHandle game;
    bool smooth = false;
    for (int round = 1; round <= 5 && !smooth; ++round) {
        std::vector<double> ms;
        double callMs = 0.0; // the longest loadAssetAsync call
        int loads = 0;
        const auto t0 = std::chrono::steady_clock::now();
        while (ms.size() < 60) { // a fast load or slow frames: one load may be too short
            if (game) {
                r->releaseAsset(game);
            }
            const auto call = std::chrono::steady_clock::now();
            game = startLoad(*r, sample("ABeautifulGame"));
            callMs = std::max(callMs, msSince(call));
            ++loads;
            for (;;) {
                const auto f0 = std::chrono::steady_clock::now();
                const auto frame = r->renderFrame();
                const double frameMs = msSince(f0);
                REQUIRE(frame.has_value());
                const eng::AssetStatus status = r->assetStatus(game);
                REQUIRE(status.state != eng::AssetState::Failed);
                if (status.state == eng::AssetState::Ready) {
                    break;
                }
                ms.push_back(frameMs);
                REQUIRE(msSince(t0) < 600000.0 * ENG_TEST_TIMEOUT_SCALE);
            }
        }
        const double loadMs = msSince(t0);
        std::vector<double> sorted = ms;
        std::sort(sorted.begin(), sorted.end());
        const double median = sorted[sorted.size() / 2], worst = sorted.back();
        std::printf("async round %d: %zu frames in %.0f ms (%d loads), frame ms median %.3f max %.3f, "
                    "loadAssetAsync call %.3f ms\n",
                    round, ms.size(), loadMs, loads, median, worst, callMs);
        std::fflush(stdout);
        smooth = worst <= 3.0 * median && callMs <= 3.0 * median;
    }
    CHECK(smooth);
    r->releaseAsset(*spheres);
    r->resize(kSize, kSize);
    const eng::Image async = firstFrame(*r, game);
    finish(*r);
    r.reset();

    auto sync = create();
    const auto a = sync->loadAsset(sample("ABeautifulGame"));
    REQUIRE(a.has_value());
    const eng::Image expected = firstFrame(*sync, *a);
    CHECK((async.rgba8 == expected.rgba8));
    size_t lit = 0;
    for (int y = 0; y < int(kSize); y += 8) {
        for (int x = 0; x < int(kSize); x += 8) {
            lit += isBackground(pixel(async, x, y)) ? 0 : 1;
        }
    }
    CHECK(lit > 100); // not two empty images
    finish(*sync);
}

TEST_CASE("states: Loading changes only in pollAssets, waitForAsset and renderFrame") {
    auto r = create();
    const auto file = sample("BoxTextured");
    CHECK(r->assetStatus(eng::AssetHandle{99}).state == eng::AssetState::Unknown);
    CHECK_FALSE(r->waitForAsset(eng::AssetHandle{99}).has_value());

    const eng::AssetHandle a = startLoad(*r, file);
    std::this_thread::sleep_for(std::chrono::milliseconds(200)); // most likely finished on the worker by now
    CHECK(r->assetStatus(a).state == eng::AssetState::Loading);
    CHECK_FALSE(r->assetStatus(a).error.has_value());
    CHECK(r->assetInfo(a) == nullptr);
    const auto early = r->instantiate(a);
    REQUIRE_FALSE(early.has_value());
    CHECK(early.error().exitCode == 2);
    CHECK(early.error().message == "asset " + std::to_string(a.id) + " is still loading");
    REQUIRE(r->waitForAsset(a).has_value());
    CHECK(r->waitForAsset(a).has_value()); // Ready: returns at once
    CHECK(r->assetStatus(a).state == eng::AssetState::Ready);
    // The same information as the synchronous load.
    const auto b = r->loadAsset(file);
    REQUIRE(b.has_value());
    CHECK(r->assetStatus(*b).state == eng::AssetState::Ready);
    REQUIRE(r->assetInfo(a) != nullptr);
    CHECK(r->assetInfo(a)->source == r->assetInfo(*b)->source);
    CHECK(r->assetInfo(a)->sceneCount == r->assetInfo(*b)->sceneCount);
    CHECK(r->assetInfo(a)->messages == r->assetInfo(*b)->messages);
    CHECK((firstFrame(*r, a).rgba8 == firstFrame(*r, *b).rgba8));

    for (const bool frame : {false, true}) { // the two other ways to publish
        const eng::AssetHandle c = startLoad(*r, file);
        const auto t0 = std::chrono::steady_clock::now();
        while (r->assetStatus(c).state == eng::AssetState::Loading && msSince(t0) < 60000.0) {
            if (frame) {
                REQUIRE(r->renderFrame().has_value());
            } else {
                r->pollAssets();
            }
        }
        CHECK(r->assetStatus(c).state == eng::AssetState::Ready);
    }
    // A built-in scene is Ready at once, an unknown one is an error at the call.
    const eng::AssetHandle triangle = startLoad(*r, "builtin:triangle");
    CHECK(r->assetStatus(triangle).state == eng::AssetState::Ready);
    CHECK_FALSE(r->loadAssetAsync("builtin:none").has_value());
    finish(*r);
}

TEST_CASE("a failed load: Failed with loadAsset's error, then a new load works") {
    auto r = create();
    const auto bad = u8(ENG_TEST_ASSET_DIR) / kBadFile;
    const auto sync = r->loadAsset(bad);
    REQUIRE_FALSE(sync.has_value());
    const eng::AssetHandle a = startLoad(*r, bad);
    const auto w = r->waitForAsset(a);
    REQUIRE_FALSE(w.has_value());
    CHECK(w.error().exitCode == sync.error().exitCode);
    CHECK(w.error().message == sync.error().message);
    const eng::AssetStatus s = r->assetStatus(a);
    CHECK(s.state == eng::AssetState::Failed);
    REQUIRE(s.error.has_value());
    CHECK(s.error->message == sync.error().message);
    CHECK(r->assetInfo(a) == nullptr);
    const auto i = r->instantiate(a);
    REQUIRE_FALSE(i.has_value());
    CHECK(i.error().message == sync.error().message);
    CHECK_FALSE(r->waitForAsset(a).has_value()); // again the same error
    const eng::AssetHandle good = startLoad(*r, sample("BoxTextured"));
    CHECK(r->waitForAsset(good).has_value());
    CHECK(r->instantiate(good).has_value());
    r->releaseAsset(a);
    CHECK(r->assetStatus(a).state == eng::AssetState::Unknown);
    finish(*r);
}

TEST_CASE("release while Loading, double release; other loads go on") {
    auto r = create();
    const eng::AssetHandle a = startLoad(*r, sample("ABeautifulGame"));
    const eng::AssetHandle b = startLoad(*r, sample("BoxTextured"));
    REQUIRE(r->renderFrame().has_value());
    r->releaseAsset(a);
    CHECK(r->assetStatus(a).state == eng::AssetState::Unknown);
    CHECK_FALSE(r->waitForAsset(a).has_value());
    CHECK_FALSE(r->instantiate(a).has_value());
    r->releaseAsset(a);
    REQUIRE(r->waitForAsset(b).has_value());
    for (int i = 0; i < 5; ++i) {
        r->pollAssets();
        REQUIRE(r->renderFrame().has_value());
        CHECK(r->assetStatus(a).state == eng::AssetState::Unknown); // no stale result
    }
    CHECK(r->instantiate(b).has_value());
    finish(*r);
}

TEST_CASE("the renderer destroyed, or finished, while assets load") {
    for (const int ms : {0, 50, 300}) {
        CAPTURE(ms);
        auto r = create();
        for (int i = 0; i < 6; ++i) { // more than the workers: some are queued
            (void)startLoad(*r, sample("DamagedHelmet", "glTF-Binary"));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        r.reset();
    }
    auto r = create();
    const eng::AssetHandle a = startLoad(*r, sample("DamagedHelmet", "glTF-Binary"));
    finish(*r);
    const eng::AssetStatus s = r->assetStatus(a);
    CHECK(s.state == eng::AssetState::Failed);
    REQUIRE(s.error.has_value());
    CHECK(s.error->message == "load cancelled");
    CHECK_FALSE(r->waitForAsset(a).has_value());
    r->pollAssets();
    const auto after = r->loadAssetAsync(sample("BoxTextured"));
    REQUIRE_FALSE(after.has_value());
    CHECK(after.error().exitCode == 2);
}

namespace {

std::filesystem::path graphAsset(const char* name) { return u8(ENG_TEST_ASSET_DIR) / "f16" / name; }

// Sets a cvar and puts the old value back.
struct Setting {
    eng::Renderer& r;
    std::string name, old;
    Setting(eng::Renderer& renderer, const char* cvar, const char* value)
        : r(renderer), name(cvar), old(text(*r.settings().find(cvar))) {
        REQUIRE(r.settings().set(name, value));
    }
    static std::string text(const eng::CVar& v) { // a bool or an int
        const bool* b = std::get_if<bool>(&v.value());
        return std::to_string(b ? int(*b) : v.getInt());
    }
    ~Setting() { CHECK(r.settings().set(name, old)); }
};

// Without waitForAsset: the load ends on the worker, pollAssets takes it over.
void pollUntilDone(eng::Renderer& r, eng::AssetHandle asset) {
    const auto t0 = std::chrono::steady_clock::now();
    while (r.assetStatus(asset).state == eng::AssetState::Loading && msSince(t0) < 60000.0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        r.pollAssets();
    }
}

bool graphStarts(eng::Renderer& r, eng::AssetHandle asset, std::string* why = nullptr) {
    const auto s = r.instantiate(asset);
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    const auto started = r.startInteractivity(*s);
    if (why && !started) {
        *why = started.error().message;
    }
    r.destroyScene(*s);
    return started.has_value();
}

} // namespace

TEST_CASE("the behaviour graph of an async load uses the cvars of the call") {
    auto r = create();
    const auto file = graphAsset("click.gltf");
    { // on at the call, off when the result is taken over
        const eng::AssetHandle a = startLoad(*r, file);
        {
            const Setting off(*r, "r.Interactivity.Enable", "0");
            pollUntilDone(*r, a);
        }
        REQUIRE(r->assetStatus(a).state == eng::AssetState::Ready);
        std::string why;
        CHECK_MESSAGE(graphStarts(*r, a, &why), why);
    }
    { // off at the call, on when the result is taken over
        std::optional<Setting> off;
        off.emplace(*r, "r.Interactivity.Enable", "0");
        const eng::AssetHandle a = startLoad(*r, file);
        off.reset();
        pollUntilDone(*r, a);
        std::string why;
        CHECK_FALSE(graphStarts(*r, a, &why));
        CHECK(why.find("r.Interactivity.Enable was 0 when the asset was loaded") != std::string::npos);
    }
    { // a limit: too low at the call only, then too low at the end only
        std::optional<Setting> low;
        low.emplace(*r, "r.Interactivity.MaxNodes", "1");
        const eng::AssetHandle a = startLoad(*r, file);
        const auto sync = r->loadAsset(file); // the same messages as the synchronous load with these cvars
        REQUIRE(sync.has_value());
        low.reset();
        pollUntilDone(*r, a);
        REQUIRE(r->assetInfo(a) != nullptr);
        CHECK(r->assetInfo(a)->messages == r->assetInfo(*sync)->messages);
        CHECK_FALSE(graphStarts(*r, a));

        const eng::AssetHandle b = startLoad(*r, file);
        low.emplace(*r, "r.Interactivity.MaxNodes", "1");
        pollUntilDone(*r, b);
        low.reset();
        CHECK(graphStarts(*r, b));
    }
    finish(*r);
}

TEST_CASE("a cancelled and a failed async load of an asset with a graph") {
    auto r = create();
    const eng::AssetHandle cancelled = startLoad(*r, graphAsset("click.gltf"));
    r->releaseAsset(cancelled);
    CHECK(r->assetStatus(cancelled).state == eng::AssetState::Unknown);
    // The graph is valid, the node hierarchy is not: the load fails as the synchronous one.
    nlohmann::json doc = nlohmann::json::parse(std::ifstream(graphAsset("click.gltf")));
    doc["nodes"][0]["children"] = {0};
    const auto bad = std::filesystem::temp_directory_path() / ("eng_async_graph_" + std::to_string(processId()) + "_" + std::to_string(int(g_desc.backend)) + ".gltf");
    std::ofstream(bad) << doc.dump();
    const auto sync = r->loadAsset(bad);
    REQUIRE_FALSE(sync.has_value());
    const eng::AssetHandle failed = startLoad(*r, bad);
    pollUntilDone(*r, failed);
    const eng::AssetStatus s = r->assetStatus(failed);
    CHECK(s.state == eng::AssetState::Failed);
    REQUIRE(s.error.has_value());
    CHECK(s.error->message == sync.error().message);
    std::filesystem::remove(bad);
    // A graph that is not valid does not fail the load; the messages are those of the synchronous load.
    const auto invalid = graphAsset("bad/flow_to_itself.gltf");
    const auto expected = r->loadAsset(invalid);
    REQUIRE(expected.has_value());
    const eng::AssetHandle a = startLoad(*r, invalid);
    REQUIRE(r->waitForAsset(a).has_value());
    CHECK(r->assetInfo(a)->messages == r->assetInfo(*expected)->messages);
    CHECK_FALSE(graphStarts(*r, a));
    for (int i = 0; i < 20; ++i) { // the cancelled load may still have run
        r->pollAssets();
        CHECK(r->assetStatus(cancelled).state == eng::AssetState::Unknown);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const eng::AssetHandle good = startLoad(*r, graphAsset("click.gltf"));
    REQUIRE(r->waitForAsset(good).has_value());
    CHECK(graphStarts(*r, good));
    finish(*r);
    { // the renderer goes while graphs are read
        auto gone = create();
        for (int i = 0; i < 6; ++i) {
            (void)startLoad(*gone, graphAsset("click.gltf"));
        }
    }
}

// Plan F10 Task 16: the reports come from the calls that work, on their thread, and each stage ends with its total.
TEST_CASE("onProgress: the stages of instantiate and of the first frame") {
    using Stage = eng::LoadProgress::Stage;
    std::vector<eng::LoadProgress> seen;
    const auto main = std::this_thread::get_id();
    bool wrongThread = false;
    eng::RendererDesc d = g_desc;
    d.shaderDir = u8(ENG_TEST_SHADER_LIB_DIR);
    d.assetDir = u8(ENG_TEST_ASSET_DIR);
    d.onProgress = [&](const eng::LoadProgress& p) {
        wrongThread = wrongThread || std::this_thread::get_id() != main;
        seen.push_back(p);
    };
    auto r = eng::Renderer::create(d);
    REQUIRE(r.has_value());
    const auto a = (*r)->loadAssetAsync(sample("DamagedHelmet"));
    REQUIRE(a.has_value());
    REQUIRE((*r)->waitForAsset(*a).has_value());
    CHECK(seen.empty()); // a worker thread does this load
    REQUIRE((*r)->instantiate(*a).has_value());
    const auto count = [&](Stage s) { return std::count_if(seen.begin(), seen.end(), [&](const auto& p) { return p.stage == s; }); };
    const auto last = [&](Stage s) {
        const auto it = std::find_if(seen.rbegin(), seen.rend(), [&](const auto& p) { return p.stage == s; });
        return it != seen.rend() && it->done == it->total && it->total > 0;
    };
    CHECK(count(Stage::Textures) == 6); // 5 images and the end
    CHECK(last(Stage::Textures));
    CHECK(last(Stage::Environment));
    CHECK(count(Stage::Programs) == 0);
    REQUIRE((*r)->renderFrame().has_value());
    CHECK(count(Stage::Programs) >= 2);
    CHECK(last(Stage::Programs));
    for (const eng::LoadProgress& p : seen) {
        CHECK(p.done <= p.total);
    }
    seen.clear();
    REQUIRE((*r)->renderFrame().has_value());
    CHECK(seen.empty());
    CHECK_FALSE(wrongThread);
    REQUIRE((*r)->finish().has_value());
    CHECK((*r)->validationErrorCount() == 0);
}

TEST_CASE("instantiateStats: the stages add up to the call") {
    auto r = create();
    const auto sum = [](const eng::InstantiateStats& s) {
        return s.iblMs + s.textureMs + s.geometryMs + s.pipelineMs + s.otherMs;
    };
    CHECK(sum(r->instantiateStats()) == 0.0);
    const auto a = r->loadAsset(sample("DamagedHelmet"));
    REQUIRE(a.has_value());
    const auto t0 = std::chrono::steady_clock::now();
    const auto scene = r->instantiate(*a);
    const double callMs = msSince(t0);
    REQUIRE(scene.has_value());
    const eng::InstantiateStats s = r->instantiateStats();
    for (const double part : {s.iblMs, s.textureMs, s.geometryMs, s.pipelineMs, s.otherMs}) {
        CHECK(part >= 0.0);
    }
    CHECK(s.iblMs > 0.0);
    CHECK(s.textureMs > 0.0);
    CHECK(s.geometryMs > 0.0);
    CHECK(s.pipelineMs > 0.0);
    CHECK(sum(s) <= callMs);
    CHECK(sum(s) >= 0.95 * callMs);
    // A failed call and a frame leave them; a built-in scene has one stage.
    CHECK_FALSE(r->instantiate(eng::AssetHandle{99}).has_value());
    REQUIRE(r->renderFrame().has_value());
    CHECK(sum(r->instantiateStats()) == sum(s));
    const auto triangle = r->loadAsset("builtin:triangle");
    REQUIRE(triangle.has_value());
    REQUIRE(r->instantiate(*triangle).has_value());
    CHECK(r->instantiateStats().otherMs > 0.0);
    CHECK(sum(r->instantiateStats()) == r->instantiateStats().otherMs);
    finish(*r);
}

}
