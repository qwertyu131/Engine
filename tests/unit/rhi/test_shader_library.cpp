// ShaderLibrary (plan F2 Task 2): loose shaderc outputs from the `shaders` build step.
//   - triangle.VSMain (the F1 test shader) loads for every backend (plan F7 Task 1: DXIL too); every reflection field equals the
//     .refl.json shaderc wrote (F1 schema);
//   - a missing file is Error{2, "shader not found: <path>"};
//   - a shader directory with non-ASCII characters and spaces works.
#include "rhi/ShaderLibrary.h"

#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include "RhiTestEnv.h"
#include "../common/HostShaders.h"

namespace fs = std::filesystem;
using namespace eng::rhi;

namespace {

nlohmann::json readJson(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    REQUIRE_MESSAGE(in.good(), pathToUtf8(p));
    return nlohmann::json::parse(in);
}

void checkAgainstJson(const ShaderBlob& blob, const fs::path& jsonPath, Backend backend) {
    const nlohmann::json j = readJson(jsonPath);
    const ShaderReflection& r = blob.reflection;
    CHECK(r.entry == j.at("entry").get<std::string>());
    CHECK(r.target == j.at("target").get<std::string>());
    CHECK((j.at("stage") == "vs") == (r.stage == ShaderStage::Vertex));
    REQUIRE(r.resources.size() == j.at("resources").size());
    for (size_t i = 0; i < r.resources.size(); ++i) {
        const auto& jr = j.at("resources")[i];
        const ReflectedResource& x = r.resources[i];
        CAPTURE(x.name);
        CHECK(x.name == jr.at("name").get<std::string>());
        CHECK(x.kind == jr.at("kind").get<std::string>());
        CHECK(x.space == jr.at("space").get<uint32_t>());
        CHECK(x.index == jr.at("index").get<uint32_t>());
        CHECK(x.arraySize == jr.at("arraySize").get<uint32_t>());
        CHECK(x.sizeBytes == jr.value("sizeBytes", 0u));
        const auto& tb = jr.at("targetBinding");
        if (backend == Backend::Vulkan) {
            CHECK(x.set == tb.at("set").get<uint32_t>());
            CHECK(x.binding == tb.at("binding").get<uint32_t>());
        } else {
            const std::string reg = tb.at("register").get<std::string>();
            CHECK(std::string(1, x.registerClass) + std::to_string(x.registerSlot) == reg);
        }
    }
    REQUIRE(r.vertexInputs.size() == j.at("vertexInputs").size());
    for (size_t i = 0; i < r.vertexInputs.size(); ++i) {
        const auto& jv = j.at("vertexInputs")[i];
        CHECK(r.vertexInputs[i].location == jv.at("location").get<uint32_t>());
        CHECK(r.vertexInputs[i].semantic == jv.at("semantic").get<std::string>());
        CHECK(r.vertexInputs[i].format == jv.at("format").get<std::string>());
    }
}

} // namespace

TEST_SUITE("rhi.shaderlib") {

TEST_CASE("triangle.VSMain loads for every backend; reflection fields equal the F1 JSON") {
    const fs::path dir = eng::rhi::test::shaderLibDir();
    for (Backend b : {Backend::Vulkan, Backend::D3D11, Backend::D3D12}) {
        if (!eng::test::hasShaders(b)) {
            continue;
        }
        CAPTURE(toString(b));
        auto blob = ShaderLibrary::load(dir, "triangle", "VSMain", b, "default");
        REQUIRE_MESSAGE(blob.has_value(), (blob ? std::string() : blob.error().message));
        CHECK((blob->backend == b));
        CHECK((blob->stage == ShaderStage::Vertex));
        CHECK(blob->entry == "VSMain");
        REQUIRE(blob->code.size() > 32);
        if (b == Backend::Vulkan) {
            CHECK(blob->code[0] == 0x03); // SPIR-V magic 0x07230203, little endian
            CHECK(blob->code[3] == 0x07);
        } else {
            CHECK(std::string(blob->code.begin(), blob->code.begin() + 4) == "DXBC"); // DXIL uses the same container
        }
        CHECK(blob->reflection.target == shaderTarget(b).name);
        if (b == Backend::D3D12) {
            // Plan F7 Task 1: a signed DXIL container (bytes 4..19 = the validator's digest; unsigned = all zero).
            CHECK(blob->reflection.target == "dxil");
            CHECK(std::any_of(blob->code.begin() + 4, blob->code.begin() + 20, [](uint8_t v) { return v != 0; }));
            CHECK(blob->reflection.shaderModel.empty());
        }
        fs::path json = ShaderLibrary::blobPath(dir, "triangle", "VSMain", b, "default");
        json.replace_extension(".refl.json");
        checkAgainstJson(*blob, json, b);
        // The F1 triangle itself: Frame (b0, space0) and POSITION / TEXCOORD0 / COLOR0.
        REQUIRE(blob->reflection.resources.size() == 1);
        CHECK(blob->reflection.resources[0].name == "Frame");
        CHECK(blob->reflection.resources[0].kind == "cbuffer");
        CHECK(blob->reflection.resources[0].sizeBytes == 64);
        REQUIRE(blob->reflection.vertexInputs.size() == 3);
        CHECK(blob->reflection.vertexInputs[0].semantic == "POSITION");
        CHECK(blob->reflection.vertexInputs[1].semantic == "TEXCOORD0");
        CHECK(blob->reflection.vertexInputs[2].semantic == "COLOR0");
    }
}

TEST_CASE("reflection carries dxbcPath (D3D11) and renderTargets (pixel shader); direct-path variant key") {
    const fs::path dir = eng::rhi::test::shaderLibDir();
    for (const char* entry : {"VSMain", "PSMain"}) {
        CAPTURE(entry);
        const bool ps = std::string(entry) == "PSMain";
        auto spirv = ShaderLibrary::load(dir, "textured", entry, Backend::Vulkan, "default");
        REQUIRE_MESSAGE(spirv.has_value(), (spirv ? std::string() : spirv.error().message));
        CHECK(spirv->reflection.dxbcPath.empty());
        CHECK(spirv->reflection.renderTargets == (ps ? 1u : 0u));
        if constexpr (!eng::test::kD3DShaders) {
            continue;
        }
        auto cross = ShaderLibrary::load(dir, "textured", entry, Backend::D3D11, "default");
        auto direct = ShaderLibrary::load(dir, "textured", entry, Backend::D3D11, "default-direct");
        REQUIRE_MESSAGE(cross.has_value(), (cross ? std::string() : cross.error().message));
        REQUIRE_MESSAGE(direct.has_value(), (direct ? std::string() : direct.error().message));
        CHECK(cross->reflection.dxbcPath == "cross");
        CHECK(direct->reflection.dxbcPath == "direct");
        CHECK(cross->reflection.renderTargets == (ps ? 1u : 0u));
    }
}

TEST_CASE("reflection carries the DXBC shaderModel: 5_0 by default, 4_0 for the T0 keys (plan F2 Task 7)") {
    const fs::path dir = eng::rhi::test::shaderLibDir();
    struct Case {
        const char* shader;
        const char* key;
        const char* sm;
    };
    for (const Case& c : {Case{"pbr", "T1_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0", "5_0"},
                          Case{"pbr", "T0_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0", "4_0"},
                          Case{"pbr", "T0_SKIN1_MORPH1_UNLIT1_LAYER0_TRANS0_INST0", "4_0"},
                          Case{"pbr", "T0_SKIN0_MORPH0_UNLIT0_LAYER1_TRANS1_INST0", "4_0"}, // plan F6 Task 4
                          Case{"color_triangle", "default", "5_0"},
                          Case{"color_triangle", "default-t0", "4_0"}, Case{"skybox", "default", "5_0"},
                          Case{"skybox", "default-t0", "4_0"}, Case{"textured", "default", "5_0"}}) {
        if constexpr (!eng::test::kD3DShaders) {
            break;
        }
        for (const char* entry : {"VSMain", "PSMain"}) {
            CAPTURE(c.shader);
            CAPTURE(c.key);
            CAPTURE(entry);
            auto blob = ShaderLibrary::load(dir, c.shader, entry, Backend::D3D11, c.key);
            REQUIRE_MESSAGE(blob.has_value(), (blob ? std::string() : blob.error().message));
            CHECK(blob->reflection.shaderModel == c.sm);
            CHECK(blob->reflection.dxbcPath == "cross");
        }
    }
    auto spirv = ShaderLibrary::load(dir, "pbr", "VSMain", Backend::Vulkan, "T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0");
    REQUIRE_MESSAGE(spirv.has_value(), (spirv ? std::string() : spirv.error().message));
    CHECK(spirv->reflection.shaderModel.empty());
}

TEST_CASE("shaderTarget is the one backend -> shader target map; backendOfShaderTarget is its inverse (plan F7 Task 1)") {
    struct Want {
        Backend backend;
        const char* name;
        const char* extension;
        uint32_t packId;
    };
    for (const Want& w : {Want{Backend::Vulkan, "spirv", "spv", 0}, Want{Backend::D3D11, "dxbc", "dxbc", 1},
                          Want{Backend::D3D12, "dxil", "dxil", 2}}) {
        CAPTURE(w.name);
        const ShaderTarget& t = shaderTarget(w.backend);
        CHECK(t.name == w.name);
        CHECK(t.extension == w.extension);
        CHECK(t.packId == w.packId);
        const auto back = backendOfShaderTarget(w.name);
        REQUIRE(back.has_value());
        CHECK((*back == w.backend));
        CHECK(ShaderLibrary::targetName(w.backend) == w.name);
    }
    CHECK_FALSE(backendOfShaderTarget("msl").has_value());
    CHECK_FALSE(backendOfShaderTarget("").has_value());
    CHECK(std::string(toString(Backend::D3D12)) == "d3d12");
    // Appended: the values of the existing backends do not change.
    CHECK(static_cast<int>(Backend::Vulkan) == 0);
    CHECK(static_cast<int>(Backend::D3D11) == 1);
    CHECK(static_cast<int>(Backend::D3D12) == 2);
}

TEST_CASE("a missing shader is Error{2, shader not found: <path>}") {
    // Plan F5 Task 4: the engine library dir now holds <target>.shaderpack (the pack's message names the pack path,
    // test_shader_pack.cpp); the loose-file message is checked on the pack-less RHI test shader dir.
    const fs::path dir = pathFromUtf8(ENG_TEST_RHI_SHADER_DIR);
    REQUIRE_FALSE(fs::exists(dir / "spirv.shaderpack"));
    auto r = ShaderLibrary::load(dir, "no_such_shader", "VSMain", Backend::Vulkan, "default");
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 2);
    CHECK(r.error().message ==
          "shader not found: " + pathToUtf8(ShaderLibrary::blobPath(dir, "no_such_shader", "VSMain", Backend::Vulkan,
                                                                    "default")));
    // With the engine library's pack: the F2 prefix, then the pack path and the entry.
    const fs::path lib = eng::rhi::test::shaderLibDir();
    auto p = ShaderLibrary::load(lib, "no_such_shader", "VSMain", Backend::Vulkan, "default");
    REQUIRE_FALSE(p.has_value());
    CHECK(p.error().exitCode == 2);
    CHECK(p.error().message ==
          "shader not found: " + pathToUtf8(lib / "spirv.shaderpack") + ": no_such_shader.VSMain default");
}

TEST_CASE("shader directory under a non-ASCII path with spaces") {
    const fs::path src = eng::rhi::test::shaderLibDir() / "triangle";
    const fs::path dir = fs::temp_directory_path() / u8"eng-rhi-shaderlib" / u8"ç ğ ü shaders";
    fs::remove_all(dir.parent_path());
    fs::create_directories(dir);
    fs::copy(src, dir / "triangle", fs::copy_options::recursive);
    for (Backend b : {Backend::Vulkan, Backend::D3D11, Backend::D3D12}) {
        if (!eng::test::hasShaders(b)) {
            continue;
        }
        auto blob = ShaderLibrary::load(dir, "triangle", "PSMain", b, "default");
        REQUIRE_MESSAGE(blob.has_value(), (blob ? std::string() : blob.error().message));
        CHECK((blob->stage == ShaderStage::Fragment));
    }
    fs::remove_all(dir.parent_path());
}

} // TEST_SUITE
