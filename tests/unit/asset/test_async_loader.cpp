// The asynchronous glTF loader (plan F7 Task 7): the same data, diagnostics and errors as loadGltf, parallel loads,
// cancellation in the middle of a load, the loader destroyed while loads run (Review Focus 4). No GPU: the ASan build runs
// it (ctest unit.asset.async in build/asan).
#include "AssetTestEnv.h"

#include "asset/AsyncLoader.h"
#include "core/JobSystem.h"
#include "core/Log.h"
#include "core/Progress.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

using namespace eng::asset;
using namespace eng::asset::test;
using eng::Result;
using eng::jobs::CancelToken;
using eng::jobs::JobSystem;

namespace {

void checkSameModel(const ModelData& a, const ModelData& b) {
    CHECK(a.scenes.size() == b.scenes.size());
    CHECK(a.nodes.size() == b.nodes.size());
    CHECK(a.materials.size() == b.materials.size());
    CHECK(a.samplers.size() == b.samplers.size());
    CHECK(a.skins.size() == b.skins.size());
    CHECK(a.animations.size() == b.animations.size());
    CHECK(a.extensionsUsed == b.extensionsUsed);
    REQUIRE(a.meshes.size() == b.meshes.size());
    for (size_t m = 0; m < a.meshes.size(); ++m) {
        REQUIRE(a.meshes[m].primitives.size() == b.meshes[m].primitives.size());
        for (size_t p = 0; p < a.meshes[m].primitives.size(); ++p) {
            const Primitive &x = a.meshes[m].primitives[p], &y = b.meshes[m].primitives[p];
            CHECK(x.vertexCount == y.vertexCount);
            CHECK((x.position == y.position));
            CHECK((x.normal == y.normal));
            CHECK((x.tangent == y.tangent));
            CHECK((x.indices == y.indices));
        }
    }
    REQUIRE(a.images.size() == b.images.size());
    for (size_t i = 0; i < a.images.size(); ++i) {
        CHECK(a.images[i].width == b.images[i].width);
        CHECK(a.images[i].height == b.images[i].height);
        CHECK((a.images[i].rgba8 == b.images[i].rgba8));
        CHECK((a.images[i].encoded == b.images[i].encoded));
    }
}

bool sameDiagnostics(const std::vector<Diagnostic>& a, const std::vector<Diagnostic>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const Diagnostic& x, const Diagnostic& y) {
        return x.level == y.level && x.message == y.message;
    });
}

std::vector<std::filesystem::path> gltfFiles(const std::filesystem::path& dir) {
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
        if (e.is_regular_file() && (e.path().extension() == ".gltf" || e.path().extension() == ".glb")) {
            files.push_back(e.path());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

} // namespace

TEST_SUITE("asset.async") {

TEST_CASE("an asynchronous load equals the synchronous one") {
    JobSystem jobs;
    AsyncLoader loader(jobs);
    for (const auto& file : {sampleFile("BoxTextured", "glTF"), sampleFile("DamagedHelmet", "glTF-Binary")}) {
        CAPTURE(toUtf8(file));
        std::vector<Diagnostic> diags;
        const Result<ModelData> sync = loadGltf(file, {}, &diags);
        REQUIRE(sync.has_value());
        const uint64_t ticket = loader.start(file, {});
        CHECK(ticket != 0);
        const Result<LoadedAsset> async = loader.wait(ticket);
        REQUIRE(async.has_value());
        checkSameModel(async->model, *sync);
        CHECK(sameDiagnostics(async->diagnostics, diags));
        CHECK(loader.poll().empty()); // wait() returned it
        const Result<LoadedAsset> again = loader.wait(ticket);
        REQUIRE_FALSE(again.has_value());
        CHECK(again.error().exitCode == 2);
    }
}

// Plan F10 Task 11: no worker threads (the web build).
TEST_CASE("inline jobs: wait() runs the load, pump() feeds poll()") {
    JobSystem jobs(JobSystem::kInline);
    AsyncLoader loader(jobs);
    const std::filesystem::path box = sampleFile("BoxTextured", "glTF");
    const uint64_t first = loader.start(box, {}), second = loader.start(box, {}), third = loader.start(box, {});
    CHECK(loader.poll().empty());
    CHECK(loader.wait(second).has_value()); // runs the first one too: jobs run in order
    CHECK(jobs.pump(0.0) == 1);
    const std::vector<AsyncLoader::Done> done = loader.poll();
    REQUIRE(done.size() == 2);
    CHECK(done[0].ticket == first);
    CHECK(done[1].ticket == third);
    CHECK(done[0].result.has_value());
    CHECK(done[1].result.has_value());
}

// Plan F10 Task 16: only the thread that has a receiver reports.
TEST_CASE("progress: a load in inline mode reports its images and primitives, a worker nothing") {
    using eng::LoadProgress;
    std::vector<LoadProgress> seen;
    const eng::ProgressCallback receive = [&](const LoadProgress& p) { seen.push_back(p); };
    const std::filesystem::path box = sampleFile("BoxTextured", "glTF");
    {
        const eng::ProgressScope scope(receive);
        JobSystem jobs(JobSystem::kInline);
        AsyncLoader loader(jobs);
        REQUIRE(loader.wait(loader.start(box, {})).has_value());
        const std::vector<LoadProgress> want{{LoadProgress::Stage::Images, 0, 1}, {LoadProgress::Stage::Images, 1, 1},
                                             {LoadProgress::Stage::Geometry, 0, 1}, {LoadProgress::Stage::Geometry, 1, 1}};
        REQUIRE(seen.size() == want.size());
        for (size_t i = 0; i < want.size(); ++i) {
            CHECK(seen[i].stage == want[i].stage);
            CHECK(seen[i].done == want[i].done);
            CHECK(seen[i].total == want[i].total);
        }
        seen.clear();
        if (eng::jobs::kThreads) {
            JobSystem workers(1);
            AsyncLoader other(workers);
            REQUIRE(other.wait(other.start(box, {})).has_value());
        }
        const eng::ProgressScope none(nullptr); // an inner scope wins until it ends
        eng::reportProgress(LoadProgress::Stage::Images, 0, 1);
        CHECK(seen.empty());
    }
    eng::reportProgress(LoadProgress::Stage::Images, 0, 1);
    CHECK(seen.empty());
}

TEST_CASE("8 parallel loads all finish; poll returns each once, in start order" * doctest::skip(!eng::jobs::kThreads)) {
    const std::filesystem::path box = sampleFile("BoxTextured", "glTF"), helmet = sampleFile("DamagedHelmet", "glTF-Binary");
    const Result<ModelData> syncBox = loadGltf(box, {}, nullptr), syncHelmet = loadGltf(helmet, {}, nullptr);
    REQUIRE(syncBox.has_value());
    REQUIRE(syncHelmet.has_value());
    JobSystem jobs(4);
    AsyncLoader loader(jobs);
    std::vector<uint64_t> tickets;
    for (int i = 0; i < 8; ++i) {
        tickets.push_back(loader.start(i % 2 ? helmet : box, {}));
    }
    std::vector<bool> seen(8, false);
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(300);
    for (size_t finished = 0; finished < 8;) {
        REQUIRE(std::chrono::steady_clock::now() < end);
        uint64_t last = 0;
        for (const AsyncLoader::Done& d : loader.poll()) {
            CHECK(d.ticket > last);
            last = d.ticket;
            const size_t i = size_t(std::find(tickets.begin(), tickets.end(), d.ticket) - tickets.begin());
            REQUIRE(i < 8);
            CHECK_FALSE(seen[i]);
            seen[i] = true;
            ++finished;
            REQUIRE(d.result.has_value());
            checkSameModel(d.result->model, i % 2 ? *syncHelmet : *syncBox);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(loader.poll().empty());
}

TEST_CASE("a cancelled loadGltf stops at the next image, primitive or animation: Error{2, \"load cancelled\"}"
          * doctest::skip(!eng::jobs::kThreads)) {
    const std::filesystem::path game = sampleFile("ABeautifulGame", "glTF");
    CancelToken before;
    before.cancel();
    LoadOptions o;
    o.cancel = &before;
    const Result<ModelData> r = loadGltf(game, o, nullptr);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 2);
    CHECK(r.error().message == "load cancelled");

    CancelToken during;
    o.cancel = &during;
    std::thread canceller([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(150)); // the whole load takes seconds
        during.cancel();
    });
    const Result<ModelData> mid = loadGltf(game, o, nullptr);
    canceller.join();
    REQUIRE_FALSE(mid.has_value());
    CHECK(mid.error().message == "load cancelled");
}

TEST_CASE("cancel in the middle of a load, then destroy the loader: no result, no crash"
          * doctest::skip(!eng::jobs::kThreads)) {
    const std::filesystem::path helmet = sampleFile("DamagedHelmet", "glTF-Binary");
    JobSystem jobs(2);
    for (const int ms : {0, 1, 5, 20, 60, 150, 400}) {
        CAPTURE(ms);
        {
            AsyncLoader loader(jobs);
            const uint64_t cancelled = loader.start(helmet, {});
            const uint64_t kept = loader.start(helmet, {}); // still running when the loader goes
            (void)kept;
            std::this_thread::sleep_for(std::chrono::milliseconds(ms));
            loader.cancel(cancelled);
            loader.cancel(cancelled); // twice: ignored
            loader.cancel(12345);     // unknown: ignored
            for (const AsyncLoader::Done& d : loader.poll()) {
                CHECK(d.ticket != cancelled);
            }
            const Result<LoadedAsset> none = loader.wait(cancelled);
            REQUIRE_FALSE(none.has_value());
            CHECK(none.error().exitCode == 2);
        }
        // The workers are free again: a new loader on the same job system works.
        AsyncLoader next(jobs);
        CHECK(next.wait(next.start(sampleFile("BoxTextured", "glTF"), {})).has_value());
    }
}

TEST_CASE("the function given to start runs on the worker after a good load only; its exception fails the load"
          * doctest::skip(!eng::jobs::kThreads)) {
    const std::filesystem::path good = sampleFile("BoxTextured", "glTF");
    JobSystem jobs(2);
    AsyncLoader loader(jobs);
    std::thread::id worker;
    size_t nodes = 0;
    const uint64_t a = loader.start(good, {}, [&](const ModelData& m) {
        worker = std::this_thread::get_id();
        nodes = m.nodes.size();
    });
    const Result<LoadedAsset> loaded = loader.wait(a);
    REQUIRE(loaded.has_value());
    CHECK(nodes == loaded->model.nodes.size());
    CHECK(worker != std::thread::id());
    CHECK(worker != std::this_thread::get_id());

    std::atomic<bool> called{false};
    const uint64_t b = loader.start(good.parent_path() / "no such file.gltf", {}, [&](const ModelData&) { called = true; });
    CHECK_FALSE(loader.wait(b).has_value());
    CHECK_FALSE(called.load());

    const uint64_t c = loader.start(good, {}, [](const ModelData&) { throw std::runtime_error("from then"); });
    const Result<LoadedAsset> failed = loader.wait(c);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().exitCode == 2);
    CHECK(failed.error().message == "from then");
}

TEST_CASE("the job system destroyed right after the loader, with loads running and queued"
          * doctest::skip(!eng::jobs::kThreads)) {
    const std::filesystem::path helmet = sampleFile("DamagedHelmet", "glTF-Binary");
    for (const int ms : {0, 30}) {
        JobSystem jobs(1);
        AsyncLoader loader(jobs);
        for (int i = 0; i < 6; ++i) {
            (void)loader.start(helmet, {});
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
}

// A load that ends in any other way than by its result still ends: a waiting host would block forever (plan F7 Task 10).
TEST_CASE("a load that starts while the job system stops is an error at once: its job never runs"
          * doctest::skip(!eng::jobs::kThreads)) {
    std::vector<AsyncLoader::Done> done;
    bool waited = false;
    uint64_t ticket = 0;
    std::atomic<bool> running{false};
    auto jobs = std::make_unique<JobSystem>(1);
    AsyncLoader loader(*jobs);
    (void)jobs->submit([&](const CancelToken& cancel) {
        running = true;
        while (!cancel.cancelled()) { // the destructor below stops the job system
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ticket = loader.start(sampleFile("BoxTextured", "glTF"), {});
        done = loader.poll(); // poll first: a wait() without the error would not return
        if (!done.empty()) {
            waited = !loader.wait(loader.start(sampleFile("BoxTextured", "glTF"), {})).has_value();
        }
    });
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (!running && std::chrono::steady_clock::now() < end) { // a queued job would be dropped, not run
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    jobs.reset();
    REQUIRE(running);
    CHECK(ticket != 0);
    REQUIRE(done.size() == 1);
    CHECK(done[0].ticket == ticket);
    REQUIRE_FALSE(done[0].result.has_value());
    CHECK(done[0].result.error().exitCode == 2);
    CHECK(done[0].result.error().message == "load cancelled");
    CHECK(waited);
}

TEST_CASE("a load whose queued job is dropped when the job system stops is an error: its job never runs"
          * doctest::skip(!eng::jobs::kThreads)) {
    auto jobs = std::make_unique<JobSystem>(1);
    AsyncLoader loader(*jobs);
    std::atomic<bool> running{false};
    (void)jobs->submit([&](const CancelToken& cancel) { // keeps the only worker busy until the job system stops
        running = true;
        while (!cancel.cancelled()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    const uint64_t first = loader.start(sampleFile("BoxTextured", "glTF"), {});
    const uint64_t second = loader.start(sampleFile("BoxTextured", "glTF"), {});
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (!running && std::chrono::steady_clock::now() < end) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    REQUIRE(running);
    CHECK(loader.poll().empty());
    jobs.reset();
    const std::vector<AsyncLoader::Done> done = loader.poll(); // not wait(): without the error it would not return
    REQUIRE(done.size() == 2);
    CHECK(done[0].ticket == first);
    CHECK(done[1].ticket == second);
    for (const AsyncLoader::Done& d : done) {
        REQUIRE_FALSE(d.result.has_value());
        CHECK(d.result.error().exitCode == 2);
        CHECK(d.result.error().message == "load cancelled");
    }
}

#if defined(_MSC_VER) && defined(_DEBUG) && !defined(__SANITIZE_ADDRESS__)
namespace {
thread_local bool g_failAllocations = false;
int failingHook(int type, void*, size_t size, int, long, const unsigned char*, int) {
    // 16 bytes and less: the debug iterator proxy that every std::string of a Debug build allocates.
    return !(g_failAllocations && (type == _HOOK_ALLOC || type == _HOOK_REALLOC) && size > 16);
}
} // namespace
TEST_CASE("the error of a load that ran out of memory needs no memory") {
    const char* text = "a message that does not fit into the string object itself";
    CHECK(loadFailure(text).message == text);
    const _CRT_ALLOC_HOOK old = _CrtSetAllocHook(failingHook);
    g_failAllocations = true;
    const eng::Error e = loadFailure(text);
    g_failAllocations = false;
    (void)_CrtSetAllocHook(old);
    CHECK(e.exitCode == 2);
    CHECK(e.message == "out of memory");
}
#endif

TEST_CASE("an exception that is not a std::exception ends the load with an error" * doctest::skip(!eng::jobs::kThreads)) {
    // The way in: a load that fails logs its warnings on the worker, and this sink throws an int for them.
    const std::filesystem::path file = tempFile("eng_async_warning", ".gltf");
    {
        std::ifstream in(f03Dir() / "bad" / "node_cycle.gltf", std::ios::binary);
        std::string text(std::istreambuf_iterator<char>(in), {});
        REQUIRE(text.starts_with("{"));
        std::ofstream(file, std::ios::binary) << text.replace(0, 1, "{\"extensionsUsed\": [\"ENG_none\"],");
    }
    std::vector<Diagnostic> diags;
    REQUIRE_FALSE(loadGltf(file, {}, &diags).has_value());
    REQUIRE(std::any_of(diags.begin(), diags.end(), [](const Diagnostic& d) { return d.level == Diagnostic::Warning; }));
    eng::log::setSink([](eng::log::Level level, std::string_view) {
        if (level == eng::log::Level::Warn) {
            throw 7;
        }
    });
    struct Restore {
        ~Restore() { eng::log::setSink({}); }
    } restore;
    JobSystem jobs(1);
    AsyncLoader loader(jobs);
    const uint64_t ticket = loader.start(file, {});
    std::vector<AsyncLoader::Done> done;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (done.empty() && std::chrono::steady_clock::now() < end) { // not wait(): without the error it would not return
        done = loader.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    std::filesystem::remove(file);
    REQUIRE(done.size() == 1);
    CHECK(done[0].ticket == ticket);
    REQUIRE_FALSE(done[0].result.has_value());
    CHECK(done[0].result.error().exitCode == 2);
}

TEST_CASE("every file of f03/bad, f04 and f06/bad gives the synchronous result") {
    std::vector<std::filesystem::path> files = gltfFiles(f03Dir() / "bad");
    for (const auto& dir : {f04Dir(), f06Dir() / "bad"}) {
        const auto more = gltfFiles(dir);
        files.insert(files.end(), more.begin(), more.end());
    }
    REQUIRE(files.size() >= 80);
    files.push_back(f03Dir() / "bad" / "no such file.gltf");
    std::mutex m;
    std::string log;
    eng::log::setSink([&](eng::log::Level, std::string_view line) {
        std::lock_guard lock(m);
        log += std::string(line) + "\n";
    });
    struct Restore {
        ~Restore() { eng::log::setSink({}); }
    } restore;
    JobSystem jobs(eng::jobs::kThreads ? 4 : 0);
    AsyncLoader loader(jobs);
    std::vector<uint64_t> tickets;
    for (const auto& f : files) {
        tickets.push_back(loader.start(f, {}));
    }
    int failed = 0;
    for (size_t i = 0; i < files.size(); ++i) {
        CAPTURE(toUtf8(files[i]));
        std::vector<Diagnostic> diags;
        const Result<ModelData> sync = loadGltf(files[i], {}, &diags);
        const Result<LoadedAsset> async = loader.wait(tickets[i]);
        REQUIRE(async.has_value() == sync.has_value());
        if (sync) {
            checkSameModel(async->model, *sync);
            CHECK(sameDiagnostics(async->diagnostics, diags));
            continue;
        }
        ++failed;
        CHECK(async.error().exitCode == sync.error().exitCode);
        CHECK(async.error().message == sync.error().message);
        std::lock_guard lock(m); // the warnings of a failed load: in the log
        for (const Diagnostic& d : diags) {
            CHECK((d.level != Diagnostic::Warning || log.find(d.message) != std::string::npos));
        }
    }
    CHECK(failed >= 50);
}

}
