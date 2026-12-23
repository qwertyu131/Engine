#pragma once
// Runs the Khronos interactivity test assets (plan F16 Task 3). The success variables of the oracle JSON decide a
// sub-test (tests/assets/glTF-Test-Assets-Interactivity/Tests/Interactivity/README.md: the comparison with an epsilon is
// done inside the graph); the actual and expected values are only reported.
#include <nlohmann/json.hpp>

#include <filesystem>
#include <string>
#include <vector>

namespace eng::interactivity::test {

struct ConformanceCase {
    std::string name; // "math/abs"
    std::string set;  // "test-index", "mathtests-index", "unlisted"
    std::filesystem::path glb, oracle;
};

struct SubTestResult {
    std::string name;
    bool passed = false;
    std::string actual, expected;
};

struct CaseResult {
    bool passed = false; // test/onSuccess arrived, test/onFailed did not, every sub-test passed
    std::string problem; // why not, empty when passed
    std::vector<SubTestResult> subTests;
    std::vector<std::string> log; // debug/log lines with "ERROR" and runtime messages
};

// The cases of both indexes in index order, then the four files of UserInteractions and InterGlb, which no index lists. A
// missing file is a failed doctest assertion.
std::vector<ConformanceCase> conformanceCases(const std::filesystem::path& root);

size_t subTestCount(const ConformanceCase& c); // from the oracle

// Ticks at 1/60 s until the duration that test/onStart announces plus one second. The two InterGlb files run together, with
// their public events forwarded. The user interactions that the oracle requires are made as rays at the bounds centre of the
// target node, the forbidden ones too (they must not fire).
CaseResult runConformanceCase(const ConformanceCase& c);

nlohmann::json toJson(const ConformanceCase& c, const CaseResult& r);

} // namespace eng::interactivity::test
