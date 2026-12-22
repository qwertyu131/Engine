// Khronos invalid graphs (plan F16 Task 1): every entry of invalid/invalid-index.json is rejected with a reason.
#include "InteractivityTestEnv.h"

#include "asset/GltfLoader.h"

#include <doctest/doctest.h>

using namespace eng::interactivity;
using namespace eng::interactivity::test;

TEST_SUITE("interactivity.invalid") {

TEST_CASE("invalid.khronos: 187 graphs, each rejected with a problem text") {
    const std::filesystem::path root = assets() / "Tests" / "Interactivity";
    const nlohmann::json index = readJson(root / "invalid" / "invalid-index.json");
    REQUIRE(index.is_array());
    CHECK(index.size() == 187); // the README table says 179, the index is right
    for (const nlohmann::json& entry : index) {
        const std::string label = entry.at("label").get<std::string>();
        CAPTURE(label);
        const std::filesystem::path file = root / u8path(entry.at("name").get<std::string>()) /
                                           u8path(entry.at("variants").at("glTF").get<std::string>());
        const eng::Result<eng::asset::ModelData> model = eng::asset::loadGltf(file, {}, nullptr);
        REQUIRE_MESSAGE(model.has_value(), (model ? std::string() : model.error().message));
        REQUIRE_FALSE(model->interactivityJson.empty());
        const ParseResult r = parseInteractivity(model->interactivityJson, Limits{});
        CHECK(r.graph == nullptr);
        REQUIRE(r.problems.size() == 1);
        CHECK(r.problems[0].starts_with("graph")); // the JSON path: graphs: / graph: / graphs[0]...
        MESSAGE(label << " -> " << r.problems[0]);
    }
}

} // TEST_SUITE
