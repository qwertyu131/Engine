#pragma once
// Paths and small helpers of the interactivity tests (plan F16).
#include "interactivity/Graph.h"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace eng::interactivity::test {

inline std::filesystem::path u8path(std::string_view utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

// tests/assets/glTF-Test-Assets-Interactivity. A missing checkout fails the test (never a skip).
inline std::filesystem::path assets() {
    const std::filesystem::path p = u8path(ENG_TEST_INTERACTIVITY_ASSETS);
    REQUIRE_MESSAGE(std::filesystem::is_directory(p / "Tests" / "Interactivity"),
                    "glTF-Test-Assets-Interactivity missing (run python scripts/fetch_assets.py --only interactivity-assets)");
    return p;
}

inline nlohmann::json readJson(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    REQUIRE_MESSAGE(f.good(), "cannot read " << p.generic_string());
    return nlohmann::json::parse(f);
}

inline std::string joined(const std::vector<std::string>& lines) {
    std::string s;
    for (const std::string& l : lines) {
        s += l + "\n";
    }
    return s;
}

// The graph of {"graphs": [<graph>]}.
inline ParseResult parseGraph(const nlohmann::json& graph, const Limits& limits = {}) {
    return parseInteractivity(nlohmann::json{{"graphs", nlohmann::json::array({graph})}}.dump(), limits);
}

} // namespace eng::interactivity::test
