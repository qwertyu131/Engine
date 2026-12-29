// EXT_lights_image_based in the loader (plan F8 Task 9, engine/asset/ImageBasedLights.cpp). Fixtures:
// scripts/make_f08_assets.py; the variants that require the extension are made here from the same files.
#include "AssetTestEnv.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <map>

using namespace eng::asset;
using namespace eng::asset::test;

namespace {
std::filesystem::path f08() {
    return u8path(ENG_TEST_F08_ASSETS);
}
// `file` with EXT_lights_image_based in extensionsRequired. The fixtures have no external files.
Loaded loadRequired(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    nlohmann::json doc = nlohmann::json::parse(in);
    doc["extensionsRequired"] = {"EXT_lights_image_based"};
    const std::filesystem::path tmp = tempFile("eng_f08t9_required", ".gltf");
    std::ofstream(tmp, std::ios::binary) << doc.dump();
    Loaded l = load(tmp);
    std::filesystem::remove(tmp);
    return l;
}
} // namespace

TEST_SUITE("asset.ibl") {

TEST_CASE("lights, their images and the light of a scene") {
    const Loaded l = load(f08() / "ibl_light.gltf");
    const ModelData& m = ok(l);
    CHECK_MESSAGE(!l.has(Diagnostic::Warning, ""), l.all());
    REQUIRE(m.scenes.size() == 2);
    CHECK(m.scenes[0].imageBasedLight == 1);
    CHECK(m.scenes[1].imageBasedLight == -1);
    REQUIRE(m.imageBasedLights.size() == 2);
    const ImageBasedLight& first = m.imageBasedLights[0];
    CHECK(first.intensity == 1.0f);
    CHECK(first.rotation == std::array<float, 4>{0, 0, 0, 1});
    CHECK(first.specularSize == 2);
    const ImageBasedLight& second = m.imageBasedLights[1];
    CHECK(second.name == "second");
    CHECK(second.intensity == 2.5f);
    CHECK(second.rotation[1] == doctest::Approx(0.6f));
    CHECK(second.rotation[3] == doctest::Approx(0.8f));
    CHECK(second.irradiance[0] == Vec3{0, 0, 0});
    CHECK(second.irradiance[8] == Vec3{0.8f, 1.6f, -2.4f});
    CHECK(second.specularSize == 4);
    REQUIRE(second.specular.size() == 2);
    CHECK(second.specular[1] == std::array<int, 6>{6, 7, 8, 9, 10, 11});
    CHECK_MESSAGE(!l.has(Diagnostic::Info, "EXT_lights_image_based"), l.all()); // Supported: nothing to report
}

TEST_CASE("a file that requires the extension loads") {
    const Loaded l = loadRequired(f08() / "ibl_light.gltf");
    CHECK(ok(l).imageBasedLights.size() == 2);
    CHECK(ok(l).scenes.at(0).imageBasedLight == 1);
}

TEST_CASE("r.Asset.MaxTextureSize leaves the images of a light alone") {
    LoadOptions o;
    o.maxTextureSize = 1;
    const Loaded l = load(f08() / "ibl_light.gltf", o);
    CHECK(ok(l).imageBasedLights.size() == 2);
    CHECK(ok(l).images[0].width == 4);
}

TEST_CASE("every bad light: a warning that names the fault, and no light; exit code 2 when the file requires the extension") {
    const std::map<std::string, const char*> faults{
        {"light_index", "scene 0: EXT_lights_image_based: no such light"},
        {"no_lights", "no lights"},
        {"eight_coefficients", "light 1: irradianceCoefficients is not 9 x 3"},
        {"two_colours", "light 1: irradianceCoefficients is not 9 x 3"},
        {"no_coefficients", "light 1: irradianceCoefficients is not 9 x 3"},
        {"infinite_coefficient", "light 1: irradianceCoefficients is not 9 x 3"},
        {"five_faces", "mip 1 does not have 6 faces"},
        {"no_mips", "not a list of 1 to 3 mips"},
        {"too_many_mips", "not a list of 1 to 3 mips"},
        {"image_index", "mip 1 face 5: no such image"},
        {"image_size", "mip 1: image 0 is 4 x 4, not 2 x 2"},
        {"not_square", "mip 0: image 3 is 4 x 2, not 4 x 4"},
        {"size_zero", "specularImageSize is not a power of two"},
        {"size_three", "specularImageSize is not a power of two"},
        {"size_8192", "specularImageSize is not a power of two up to 4096"},
        {"zero_rotation", "rotation is not a unit quaternion"},
        {"infinite_rotation", "rotation is not 4 finite numbers"},
        {"negative_intensity", "intensity is not a finite number of at least 0"},
        {"text_intensity", "intensity is not a finite number of at least 0"},
    };
    size_t files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(f08() / "ibl_bad")) {
        ++files;
        const std::string name = toUtf8(entry.path().stem());
        CAPTURE(name);
        const auto fault = faults.find(name);
        REQUIRE(fault != faults.end());
        const Loaded l = load(entry.path());
        const ModelData& m = ok(l);
        CHECK_MESSAGE(l.has(Diagnostic::Warning, fault->second), l.all());
        CHECK_MESSAGE(l.has(Diagnostic::Warning, "loaded without image-based lights"), l.all());
        CHECK(std::count_if(l.diags.begin(), l.diags.end(), [](const Diagnostic& d) { return d.level == Diagnostic::Warning; }) == 1);
        CHECK(m.imageBasedLights.empty());
        CHECK(m.scenes.at(0).imageBasedLight == -1);
        const Loaded required = loadRequired(entry.path());
        REQUIRE_FALSE(required.model.has_value());
        CHECK(required.model.error().exitCode == 2);
        CHECK_MESSAGE(required.model.error().message.find(fault->second) != std::string::npos, required.model.error().message);
    }
    CHECK(files == faults.size());
}

TEST_CASE("EnvironmentTest") {
    const Loaded l = load(sampleFile("EnvironmentTest", "glTF-IBL"));
    const ModelData& m = ok(l);
    CHECK_MESSAGE(!l.has(Diagnostic::Warning, "EXT_lights_image_based"), l.all());
    REQUIRE(m.imageBasedLights.size() == 1);
    const ImageBasedLight& light = m.imageBasedLights[0];
    CHECK(light.specularSize == 256);
    CHECK(light.specular.size() == 5);
    CHECK(light.irradiance[0][0] == doctest::Approx(1.8839f).epsilon(1e-3));
    CHECK(light.rotation[1] == doctest::Approx(0.70710671f));
    CHECK(m.scenes.at(0).imageBasedLight == 0);
}

} // TEST_SUITE
