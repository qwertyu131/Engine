// interactivity_conformance (plan F16 Task 3): the Khronos interactivity test assets, without a GPU.
//   --shard=<i>/<n>   only the cases whose number is i modulo n (default: all)
//   --report=<file>   the JSON report (default: interactivity_conformance.json in the working directory)
// conformance_pending.json lists the cases that cannot pass yet, each with the task that will make it pass. A listed case
// that passes is a failure, so the list only shrinks.
#define DOCTEST_CONFIG_IMPLEMENT
#include "InteractivityTestEnv.h"

#include "ConformanceRunner.h"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <map>
#include <string_view>

using namespace eng::interactivity::test;
using nlohmann::json;

namespace {

size_t g_shard = 0, g_shards = 1;
std::string g_report = "interactivity_conformance.json";

} // namespace

TEST_CASE("conformance: counts and the pending list") {
    const std::vector<ConformanceCase> cases = conformanceCases(assets() / "Tests" / "Interactivity");
    std::map<std::string, size_t> files, subTests;
    std::map<std::string, std::string> sets;
    for (const ConformanceCase& c : cases) {
        ++files[c.set];
        subTests[c.set] += subTestCount(c);
        sets[c.name] = c.set;
    }
    CHECK(files["test-index"] == 42);
    CHECK(subTests["test-index"] == 586);
    CHECK(files["mathtests-index"] == 116);
    CHECK(subTests["mathtests-index"] == 549);
    CHECK(files["unlisted"] == 4);
    CHECK(subTests["unlisted"] == 21);
    for (const auto& [name, task] : readJson(u8path(ENG_TEST_CONFORMANCE_PENDING)).items()) {
        CAPTURE(name);
        REQUIRE(sets.contains(name));
        CHECK(sets[name] != "mathtests-index");
        CHECK((task == "f16.t04" || task == "f16.t05"));
    }
}

TEST_CASE("conformance: every case passes or is pending") {
    const std::vector<ConformanceCase> cases = conformanceCases(assets() / "Tests" / "Interactivity");
    const json pending = readJson(u8path(ENG_TEST_CONFORMANCE_PENDING));
    json report = {{"cases", json::array()}};
    size_t run = 0, passedCases = 0, passed = 0, subTests = 0, waiting = 0, unexpected = 0;
    for (size_t i = g_shard; i < cases.size(); i += g_shards) {
        const ConformanceCase& c = cases[i];
        const CaseResult r = runConformanceCase(c);
        const bool isPending = pending.contains(c.name);
        ++run;
        waiting += isPending;
        passedCases += r.passed;
        for (const SubTestResult& s : r.subTests) {
            ++subTests;
            passed += s.passed;
        }
        report["cases"].push_back(toJson(c, r, isPending));
        if (r.passed != isPending) {
            continue;
        }
        ++unexpected;
        std::string detail = r.passed ? "passes, but conformance_pending.json lists it" : r.problem;
        for (const SubTestResult& s : r.subTests) {
            if (!s.passed && !r.passed) {
                detail += "\n  " + s.name + ": is " + s.actual + ", expected " + s.expected;
            }
        }
        for (const std::string& l : r.log) {
            detail += "\n  log: " + l;
        }
        FAIL_CHECK(c.name << ": " << detail);
    }
    report["summary"] = {{"files", run},         {"filesPassed", passedCases}, {"subTests", subTests},
                         {"subTestsPassed", passed}, {"pending", waiting},         {"unexpected", unexpected}};
    std::ofstream out(u8path(g_report), std::ios::binary);
    out << report.dump(1) << "\n";
    CHECK_MESSAGE(out.good(), "cannot write " << g_report);
    std::printf("conformance shard %zu/%zu: %s\n", g_shard, g_shards, report["summary"].dump().c_str());
}

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view a = argv[i];
        if (a.starts_with("--shard=")) {
            const char* const end = a.data() + a.size();
            const auto shard = std::from_chars(a.data() + 8, end, g_shard);
            if (shard.ptr == end || std::from_chars(shard.ptr + 1, end, g_shards).ptr != end || g_shard >= g_shards) {
                std::fprintf(stderr, "bad --shard, expected <i>/<n>\n");
                return 2;
            }
        } else if (a.starts_with("--report=")) {
            g_report = a.substr(9);
        }
    }
    doctest::Context context(argc, argv);
    return context.run();
}
