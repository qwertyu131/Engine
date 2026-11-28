#pragma once
// Paths and helpers of scene_unit_tests (plan F4 Task 2).
#include "asset/GltfLoader.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace eng::scene::test {

inline std::filesystem::path u8path(std::string_view utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

inline std::string toUtf8(const std::filesystem::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

// tests/assets/glTF-Sample-Assets/Models (scripts/fetch_assets.py). A missing checkout fails the test (never a skip).
inline std::filesystem::path sampleModels() {
    const std::filesystem::path p = u8path(ENG_TEST_SAMPLE_MODELS);
    REQUIRE_MESSAGE(std::filesystem::is_directory(p),
                    "glTF-Sample-Assets missing: " << toUtf8(p) << " (run python scripts/fetch_assets.py)");
    return p;
}

// Models/<model>/<variant>/<model>.gltf|.glb (.glb for glTF-Binary).
inline std::filesystem::path sampleFile(std::string_view model, std::string_view variant = "glTF") {
    const std::string ext = variant.starts_with("glTF-Binary") ? ".glb" : ".gltf";
    const std::filesystem::path p = sampleModels() / u8path(model) / u8path(variant) / u8path(std::string(model) + ext);
    REQUIRE_MESSAGE(std::filesystem::is_regular_file(p), "missing sample asset " << toUtf8(p));
    return p;
}

inline asset::ModelData load(const std::filesystem::path& p, const asset::LoadOptions& o = {},
                             std::vector<asset::Diagnostic>* diags = nullptr) {
    auto r = asset::loadGltf(p, o, diags);
    REQUIRE_MESSAGE(r.has_value(), toUtf8(p) << ": " << (r ? std::string() : r.error().message));
    return std::move(*r);
}

// The plain variant of every Sample-Assets model: glTF, else glTF-Binary (as refgen / gen_core_subset).
inline std::vector<std::pair<std::string, std::filesystem::path>> plainSampleFiles() {
    std::vector<std::pair<std::string, std::filesystem::path>> out;
    for (const auto& e : std::filesystem::directory_iterator(sampleModels())) {
        if (!e.is_directory()) {
            continue;
        }
        const std::string model = toUtf8(e.path().filename());
        for (const char* variant : {"glTF", "glTF-Binary"}) {
            const std::string ext = std::string_view(variant) == "glTF" ? ".gltf" : ".glb";
            const std::filesystem::path f = e.path() / variant / u8path(model + ext);
            if (std::filesystem::is_regular_file(f)) {
                out.emplace_back(model + "/" + variant, f);
                break;
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace eng::scene::test
