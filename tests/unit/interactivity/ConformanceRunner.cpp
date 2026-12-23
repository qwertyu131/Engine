#include "ConformanceRunner.h"

#include "InteractivityTestEnv.h"

#include "asset/GltfLoader.h"
#include "interactivity/Session.h"
#include "scene/Scene.h"

#include <algorithm>
#include <format>
#include <limits>
#include <memory>
#include <optional>

namespace eng::interactivity::test {

namespace {

// A perspective camera that sees the whole scene; pointer/activeCamera expects one.
ActiveCamera sceneCamera(const asset::ModelData& model) {
    ActiveCamera c;
    const Result<scene::SceneInstance> instance = scene::instantiate(model, -1);
    REQUIRE(instance.has_value());
    c.aspectRatio = 16.0 / 9.0;
    const scene::FitCamera fit = scene::fitCamera(*instance, static_cast<float>(c.aspectRatio));
    c.valid = true;
    c.position = {fit.position[0], fit.position[1], fit.position[2]};
    c.rotation = {0.0, 0.0, 0.0, 1.0}; // the fit camera looks down -Z
    c.yfov = fit.yfov;
    c.znear = fit.znear;
    c.zfar = fit.zfar;
    return c;
}

// From one world unit in front of the node's bounds to their centre.
scene::Ray rayAt(Session& session, uint32_t node) {
    constexpr float big = std::numeric_limits<float>::max();
    scene::Vec3 lo{big, big, big}, hi{-big, -big, -big};
    const scene::SceneInstance& instance = session.instance();
    for (const scene::DrawNode& d : instance.draws) {
        if (d.node != static_cast<int>(node)) {
            continue;
        }
        for (const asset::Primitive& p : session.asset().meshes[static_cast<size_t>(d.mesh)].primitives) {
            for (const scene::Vec3& v : p.position) {
                const scene::Vec3 w = scene::transformPoint(d.world, v);
                for (size_t k = 0; k < 3; ++k) {
                    lo[k] = std::min(lo[k], w[k]);
                    hi[k] = std::max(hi[k], w[k]);
                }
            }
        }
    }
    REQUIRE(lo[0] <= hi[0]);
    return {{0.5f * (lo[0] + hi[0]), 0.5f * (lo[1] + hi[1]), hi[2] + 1.0f}, {0, 0, -1}};
}

std::string text(const std::optional<Value>& v) {
    if (!v) {
        return "no such variable";
    }
    switch (v->type) {
    case Type::Bool: return v->b ? "true" : "false";
    case Type::Int: return std::to_string(v->i);
    case Type::Ref:
        return v->ref.kind == Ref::Kind::Null ? "null" : std::format("ref {}:{}", static_cast<int>(v->ref.kind), v->ref.index);
    default: break;
    }
    std::string s;
    for (uint32_t i = 0; i < floatCount(v->type); ++i) {
        s += std::format("{}{}", i ? ", " : "", v->f[i]);
    }
    return s;
}

struct Gesture {
    int tick = 0;
    bool select = false; // else the pointer moves there
    std::optional<PointerRay> pointer;
};

// The oracle's requiredInteractions, one second apart: a click, or the pointer onto the node and off it half a second
// later. The rays go to the centre of the node's bounds from the front (+Z).
std::vector<Gesture> userGestures(const nlohmann::json& oracle, Session& session, std::string& problem) {
    std::vector<Gesture> gestures;
    size_t allowed = 0, forbidden = 0;
    for (const nlohmann::json& test : oracle.at("tests")) {
        for (const nlohmann::json& i : test.value("requiredInteractions", nlohmann::json::array())) {
            const auto node = i.at("targetNodeId").get<uint32_t>();
            const std::string type = i.at("type"), expectation = i.at("expectation");
            REQUIRE((type == "hover" || type == "select"));
            REQUIRE((expectation == "mustFire" || expectation == "mustNotFire"));
            ++(expectation == "mustFire" ? allowed : forbidden);
            const PointerRay pointer{rayAt(session, node), 0};
            const std::optional<scene::Hit> hit = session.pick(pointer.ray, std::nullopt);
            if (!hit || hit->node != node) { // the gesture would test nothing
                problem += std::format("the ray at node {} hits another node; ", node);
            }
            const int tick = 60 * (1 + static_cast<int>(gestures.size()));
            gestures.push_back({tick, type == "select", pointer});
            if (type == "hover") {
                gestures.push_back({tick + 30, false, std::nullopt});
            }
        }
    }
    CHECK((allowed == 0) == (forbidden == 0));
    return gestures;
}

} // namespace

std::vector<ConformanceCase> conformanceCases(const std::filesystem::path& root) {
    std::vector<ConformanceCase> cases;
    const auto add = [&](const std::string& name, const char* set, const std::string& glb, const std::string& oracle) {
        const std::filesystem::path dir = root / u8path(name);
        cases.push_back({name, set, dir / "glTF-Binary" / u8path(glb), dir / "test-Json" / u8path(oracle)});
        const bool present = std::filesystem::is_regular_file(cases.back().glb) && std::filesystem::is_regular_file(cases.back().oracle);
        CHECK_MESSAGE(present, "missing files of case " << name);
    };
    for (const char* set : {"test-index", "mathtests-index"}) {
        for (const nlohmann::json& e : readJson(root / (std::string(set) + ".json"))) {
            const nlohmann::json& v = e.at("variants");
            add(e.at("name"), set, v.at("glTF-Binary"), v.at("test-Json"));
        }
    }
    for (const char* file : {"UserInteractions/eventOnHover", "UserInteractions/eventOnSelect", "InterGlb/RefEcho_FileA", "InterGlb/RefEcho_FileB"}) {
        const std::string stem = std::string(file).substr(std::string(file).find('/') + 1);
        add(file, "unlisted", stem + ".glb", stem + ".json");
    }
    return cases;
}

size_t subTestCount(const ConformanceCase& c) {
    size_t n = 0;
    const nlohmann::json oracle = readJson(c.oracle);
    for (const nlohmann::json& test : oracle.at("tests")) {
        n += test.at("subTests").size();
    }
    return n;
}

CaseResult runConformanceCase(const ConformanceCase& c) {
    CaseResult result;
    const nlohmann::json oracle = readJson(c.oracle);
    // The case first; then the file that it exchanges events with.
    std::vector<std::filesystem::path> files{c.glb};
    if (c.name.starts_with("InterGlb/")) {
        const std::string other = c.name.ends_with("FileA") ? "RefEcho_FileB" : "RefEcho_FileA";
        files.push_back(c.glb.parent_path().parent_path().parent_path() / other / "glTF-Binary" / (other + ".glb"));
    }
    std::vector<std::unique_ptr<asset::ModelData>> models;
    std::vector<std::unique_ptr<Session>> sessions;
    std::vector<Runtime*> runtimes;
    for (const std::filesystem::path& file : files) {
        Result<asset::ModelData> model = asset::loadGltf(file, {}, nullptr);
        if (!model) {
            result.problem = "does not load: " + model.error().message;
            return result;
        }
        models.push_back(std::make_unique<asset::ModelData>(std::move(*model)));
        const ParseResult parsed = parseInteractivity(models.back()->interactivityJson, Limits{});
        if (!parsed.graph) {
            result.problem = "no valid graph: " + joined(parsed.problems);
            return result;
        }
        auto session = Session::create(*models.back(), -1, parsed.graph, RuntimeLimits{}, static_cast<uint32_t>(sessions.size() + 1));
        REQUIRE(session.has_value());
        sessions.push_back(std::move(*session));
        sessions.back()->model().setActiveCamera(sceneCamera(*models.back()));
        runtimes.push_back(&sessions.back()->runtime());
    }
    Runtime& runtime = *runtimes.front();
    const std::vector<Gesture> gestures = userGestures(oracle, *sessions.front(), result.problem);
    bool success = false, failed = false;
    double end = 10.0; // of the wait for test/onStart
    bool announced = false;
    std::vector<std::vector<CustomEvent>> sent(runtimes.size());
    for (int i = 0; i / 60.0 <= end; ++i) {
        for (const Gesture& g : gestures) {
            if (g.tick == i) {
                if (g.select) {
                    runtime.select(*g.pointer);
                } else {
                    runtime.setPointer(g.pointer);
                }
            }
        }
        for (size_t s = 0; s < runtimes.size(); ++s) {
            runtimes[s]->tick(i / 60.0);
            sent[s] = runtimes[s]->takeEvents();
        }
        forwardPublicEvents(runtimes, sent);
        for (const CustomEvent& e : sent.front()) {
            success = success || e.id == "test/onSuccess";
            failed = failed || e.id == "test/onFailed";
            if (e.id == "test/onStart" && !announced && !e.args.empty()) {
                announced = true;
                end = i / 60.0 + e.args.front().value.f[0] + 1.0;
            }
        }
        for (LogLine& l : runtime.takeLog()) {
            if (l.text.starts_with("ERROR") || l.text.starts_with("KHR_interactivity")) {
                result.log.push_back(std::move(l.text));
            }
        }
    }
    size_t bad = 0;
    for (const nlohmann::json& test : oracle.at("tests")) {
        for (const nlohmann::json& s : test.at("subTests")) {
            const std::optional<Value> ok = runtime.variable(s.at("successResultVarId").get<uint32_t>());
            SubTestResult& r = result.subTests.emplace_back();
            r.name = s.at("name");
            r.passed = ok && ok->type == Type::Bool && ok->b;
            r.actual = text(runtime.variable(s.at("resultVarId").get<uint32_t>()));
            r.expected = s.at("expectedResultValue").dump();
            bad += !r.passed;
        }
    }
    if (!announced) {
        result.problem += "test/onStart did not arrive; ";
    }
    if (!success) {
        result.problem += "test/onSuccess did not arrive; ";
    }
    if (failed) {
        result.problem += "test/onFailed arrived; ";
    }
    if (bad) {
        result.problem += std::format("{} of {} sub-tests failed; ", bad, result.subTests.size());
    }
    result.passed = result.problem.empty();
    return result;
}

nlohmann::json toJson(const ConformanceCase& c, const CaseResult& r) {
    nlohmann::json subs = nlohmann::json::array();
    for (const SubTestResult& s : r.subTests) {
        subs.push_back({{"name", s.name}, {"passed", s.passed}, {"actual", s.actual}, {"expected", s.expected}});
    }
    return {{"name", c.name}, {"set", c.set}, {"passed", r.passed}, {"problem", r.problem}, {"subTests", subs}, {"log", r.log}};
}

} // namespace eng::interactivity::test
