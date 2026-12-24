// interactivity_perf (plan F16 Tasks 5 and 8): the cost of Runtime::tick and of picking, on the CPU only. One JSON object on
// stdout:
//   {"iterations": n, "scenes": [{"scene": ..., "what": "tick" | "pick" | "hover", "meanMs": ..., "p95Ms": ..., "maxMs": ...,
//    "hits": ...}]}
//   tick   a showcase asset, 1/60 s per tick, after a warm-up tick (which has the event/onStart flows);
//   pick   seeded rays into a static scene, one sample per ray, after one pick that builds the BVHs of what it meets;
//   hover  an animated scene: one tick with a pointer at rest, which re-poses, deforms and refits; the ray goes to the
//          centre of the scene.
// --iterations=<n>  samples per scene (default 1000)
// --scene=<text>    only the scenes whose name contains the text
#include "asset/GltfLoader.h"
#include "interactivity/Session.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <random>
#include <string>
#include <string_view>

using namespace eng;
using namespace eng::interactivity;

namespace {

constexpr double kStep = 1.0 / 60.0;

struct Case {
    const char* what;
    const char* name;
    std::filesystem::path file;
};

template <class F> double milliseconds(F&& f) {
    const auto start = std::chrono::steady_clock::now();
    f();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

// A graph that plays animation 0 for ever; the scene of the hover case has none.
std::shared_ptr<const Graph> playGraph() {
    const std::string graph = R"({"graphs": [{
        "types": [{"signature": "ref"}, {"signature": "float"}],
        "declarations": [{"op": "event/onStart"}, {"op": "animation/start"}],
        "nodes": [{"declaration": 0, "flows": {"out": {"node": 1, "socket": "in"}}},
                  {"declaration": 1, "values": {"animation": {"type": 0, "value": ["/animations/0"]}, "startTime": {"type": 1, "value": [0]},
                                                "endTime": {"type": 1, "value": [1e9]}, "speed": {"type": 1, "value": [1]}}}]}]})";
    return parseInteractivity(graph, Limits{}).graph;
}

bool run(const Case& c, size_t iterations, nlohmann::json& out) {
    const Result<asset::ModelData> model = asset::loadGltf(c.file, {}, nullptr);
    if (!model) {
        std::fprintf(stderr, "interactivity_perf: %s: %s\n", c.name, model.error().message.c_str());
        return false;
    }
    const std::string_view what = c.what;
    std::shared_ptr<const Graph> graph;
    if (what == "hover") {
        graph = playGraph();
    } else if (what == "tick") {
        const ParseResult parsed = parseInteractivity(model->interactivityJson, Limits{});
        graph = parsed.graph;
    } else {
        graph = std::make_shared<const Graph>();
    }
    if (!graph) {
        std::fprintf(stderr, "interactivity_perf: %s: no valid graph\n", c.name);
        return false;
    }
    auto created = Session::create(*model, -1, graph, RuntimeLimits{}, 1);
    if (!created) {
        std::fprintf(stderr, "interactivity_perf: %s: %s\n", c.name, created.error().message.c_str());
        return false;
    }
    Session& session = **created;
    Runtime& runtime = session.runtime();
    const scene::SceneInstance& instance = session.instance();
    const scene::Vec3 lo = instance.extentMin, hi = instance.extentMax;
    const scene::Vec3 centre{0.5f * (lo[0] + hi[0]), 0.5f * (lo[1] + hi[1]), 0.5f * (lo[2] + hi[2])};
    const scene::Vec3 size = scene::sub(hi, lo);
    std::vector<double> samples;
    size_t hits = 0;
    if (what == "pick") {
        std::mt19937 rng(1);
        const auto point = [&](float margin) {
            scene::Vec3 p;
            for (size_t k = 0; k < 3; ++k) {
                p[k] = lo[k] - margin * size[k] + static_cast<float>(rng() / 4294967296.0) * (1.0f + 2.0f * margin) * size[k];
            }
            return p;
        };
        const auto ray = [&] {
            const scene::Vec3 origin = point(0.5f);
            return scene::Ray{origin, scene::sub(point(0.0f), origin)};
        };
        // Builds the BVHs, so that the samples are those of a running application.
        for (int i = 0; i < 1000; ++i) {
            (void)session.pick(ray(), std::nullopt);
        }
        for (size_t i = 0; i < iterations; ++i) {
            const scene::Ray r = ray();
            samples.push_back(milliseconds([&] { hits += session.pick(r, std::nullopt).has_value(); }));
        }
    } else {
        if (what == "hover") {
            runtime.setHoverReports(true);
            const scene::Vec3 origin{centre[0], centre[1], hi[2] + size[2] + 1.0f};
            runtime.setPointer(PointerRay{{origin, {0, 0, -1}}, 0});
        }
        runtime.tick(0.0);
        for (size_t i = 1; i <= iterations; ++i) {
            samples.push_back(milliseconds([&] { runtime.tick(static_cast<double>(i) * kStep); }));
            hits += runtime.hoveredNode().has_value();
            (void)runtime.takeEvents();
            (void)runtime.takeLog();
        }
        if (runtime.stopped()) {
            std::fprintf(stderr, "interactivity_perf: %s: the graph was stopped by a limit\n", c.name);
            return false;
        }
    }
    double sum = 0.0;
    for (const double s : samples) {
        sum += s;
    }
    std::sort(samples.begin(), samples.end());
    const size_t p95 = std::min(samples.size() - 1, samples.size() * 95 / 100);
    out.push_back({{"scene", c.name}, {"what", c.what}, {"meanMs", sum / static_cast<double>(samples.size())}, {"p95Ms", samples[p95]},
                   {"maxMs", samples.back()}, {"hits", hits}});
    return true;
}

} // namespace

int main(int argc, char** argv) {
    size_t iterations = 1000;
    std::string_view only;
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        const char* const end = a.data() + a.size();
        if (a.starts_with("--iterations=")) {
            if (std::from_chars(a.data() + 13, end, iterations).ptr != end || iterations == 0 || iterations > 1'000'000) {
                std::fprintf(stderr, "interactivity_perf: bad --iterations\n");
                return 2;
            }
        } else if (a.starts_with("--scene=")) {
            only = a.substr(8);
        } else {
            std::fprintf(stderr, "interactivity_perf: unknown argument %s\n", argv[i]);
            return 2;
        }
    }
    const std::filesystem::path sample = std::filesystem::path(ENG_PERF_SAMPLE_MODELS);
    const auto showcase = [](const char* name) {
        return std::filesystem::path(ENG_PERF_INTERACTIVITY_MODELS) / name / "glTF-Binary" / (std::string(name) + ".glb");
    };
    const Case cases[] = {
        {"tick", "Flocking", showcase("Flocking")},
        {"tick", "PerformanceTest", showcase("PerformanceTest")},
        {"pick", "ABeautifulGameInteractivity", showcase("ABeautifulGameInteractivity")},
        {"pick", "Sponza", sample / "Sponza" / "glTF" / "Sponza.gltf"},
        {"hover", "BrainStem", sample / "BrainStem" / "glTF" / "BrainStem.gltf"},
    };
    nlohmann::json report = {{"iterations", iterations}, {"scenes", nlohmann::json::array()}};
    bool ok = true;
    for (const Case& c : cases) {
        if (std::string_view(c.name).find(only) != std::string_view::npos) {
            ok = run(c, iterations, report["scenes"]) && ok;
        }
    }
    if (report["scenes"].empty()) {
        ok = false;
        std::fprintf(stderr, "interactivity_perf: no scene ran\n");
    }
    std::printf("%s\n", report.dump(1).c_str());
    return ok ? 0 : 1;
}
