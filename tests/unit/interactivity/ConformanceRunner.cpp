#include "ConformanceRunner.h"

#include "InteractivityTestEnv.h"

#include "asset/GltfLoader.h"
#include "interactivity/ObjectModel.h"
#include "scene/Scene.h"

#include <format>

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
    const Result<asset::ModelData> model = asset::loadGltf(c.glb, {}, nullptr);
    if (!model) {
        result.problem = "does not load: " + model.error().message;
        return result;
    }
    const ParseResult parsed = parseInteractivity(model->interactivityJson, Limits{});
    if (!parsed.graph) {
        result.problem = "no valid graph: " + joined(parsed.problems);
        return result;
    }
    ObjectModel objects(*model, 1);
    objects.setActiveCamera(sceneCamera(*model));
    Runtime runtime(parsed.graph, objects, RuntimeLimits{}, 1);
    bool success = false, failed = false;
    double end = 10.0; // of the wait for test/onStart
    bool announced = false;
    for (int i = 0; i / 60.0 <= end; ++i) {
        runtime.tick(i / 60.0);
        for (const CustomEvent& e : runtime.takeEvents()) {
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
        result.problem = "test/onStart did not arrive; ";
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

nlohmann::json toJson(const ConformanceCase& c, const CaseResult& r, bool pending) {
    nlohmann::json subs = nlohmann::json::array();
    for (const SubTestResult& s : r.subTests) {
        subs.push_back({{"name", s.name}, {"passed", s.passed}, {"actual", s.actual}, {"expected", s.expected}});
    }
    return {{"name", c.name}, {"set", c.set}, {"passed", r.passed}, {"pending", pending}, {"problem", r.problem}, {"subTests", subs}, {"log", r.log}};
}

} // namespace eng::interactivity::test
