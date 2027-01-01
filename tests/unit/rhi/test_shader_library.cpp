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
        } else if (backend == Backend::Metal) {
            CHECK(x.mslIndex == tb.at("mslIndex").get<uint32_t>());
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
    for (Backend b : {Backend::Vulkan, Backend::D3D11, Backend::D3D12, Backend::Metal}) {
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
            CHECK(std::string(blob->code.begin(), blob->code.begin() + 4) ==
                  (b == Backend::Metal ? "MTLB" : "DXBC")); // DXIL uses the same container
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
        auto host = ShaderLibrary::load(dir, "textured", entry, eng::test::kHostBackend, "default");
        REQUIRE_MESSAGE(host.has_value(), (host ? std::string() : host.error().message));
        CHECK(host->reflection.dxbcPath.empty());
        CHECK(host->reflection.renderTargets == (ps ? 1u : 0u));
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
    auto host = ShaderLibrary::load(dir, "pbr", "VSMain", eng::test::kHostBackend, "T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0");
    REQUIRE_MESSAGE(host.has_value(), (host ? std::string() : host.error().message));
    CHECK(host->reflection.shaderModel.empty());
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
    CHECK_FALSE(backendOfShaderTarget("").has_value());
    CHECK(std::string(toString(Backend::D3D12)) == "d3d12");
    // Appended: the values of the existing backends do not change.
    CHECK(static_cast<int>(Backend::Vulkan) == 0);
    CHECK(static_cast<int>(Backend::D3D11) == 1);
    CHECK(static_cast<int>(Backend::D3D12) == 2);
}

TEST_CASE("web backends: names, targets, pack ids (plan F10 Task 2)") {
    CHECK(std::string_view(toString(Backend::GLES)) == "gles");
    CHECK(std::string_view(toString(Backend::WebGPU)) == "webgpu");
    CHECK(static_cast<int>(Backend::D3D12) == 2);
    CHECK(static_cast<int>(Backend::GLES) == 3);
    CHECK(static_cast<int>(Backend::WebGPU) == 4);
    CHECK(shaderTarget(Backend::GLES, 0).name == "glsl-es300");
    CHECK(shaderTarget(Backend::GLES, 0).extension == "glsl");
    CHECK(shaderTarget(Backend::GLES, 0).packId == 4);
    CHECK(shaderTarget(Backend::GLES, 1).name == "glsl-es320");
    CHECK(shaderTarget(Backend::GLES, 1).extension == "glsl");
    CHECK(shaderTarget(Backend::GLES, 1).packId == 5);
    CHECK(shaderTarget(Backend::WebGPU, 1).name == "wgsl");
    CHECK(shaderTarget(Backend::WebGPU, 1).extension == "wgsl");
    CHECK(shaderTarget(Backend::WebGPU, 1).packId == 3);
    CHECK(shaderTarget(Backend::Vulkan, 2).packId == 0);
    CHECK(shaderTarget(Backend::D3D11, 0).name == "dxbc"); // the tier changes nothing for the other backends
    CHECK(shaderTarget(Backend::D3D11, 1).name == "dxbc");
    CHECK((backendOfShaderTarget("wgsl") == Backend::WebGPU));
    CHECK((backendOfShaderTarget("glsl-es300") == Backend::GLES));
    CHECK((backendOfShaderTarget("glsl-es320") == Backend::GLES));
}

TEST_CASE("Metal: name, target, pack id (plan F13 Task 4)") {
    CHECK(std::string_view(toString(Backend::Metal)) == "metal");
    CHECK(static_cast<int>(Backend::Metal) == 5);
    const ShaderTarget& t = shaderTarget(Backend::Metal);
    CHECK(t.name == "msl");
    CHECK(t.extension == "metallib");
    CHECK(t.packId == 6);
    CHECK(shaderTarget(Backend::Metal, 2).name == "msl");
    CHECK((backendOfShaderTarget("msl") == Backend::Metal));
    CHECK(ShaderLibrary::targetName(Backend::Metal) == "msl");
    CHECK(pathToUtf8(ShaderLibrary::blobPath("lib", "tri", "VSMain", Backend::Metal, "k").filename()) ==
          "tri.VSMain.msl.metallib");
}

TEST_CASE("GLES without a tier has no shader target; the load is Error{2} (plan F10 Task 2)") {
    CHECK(shaderTarget(Backend::GLES).name.empty());
    CHECK(ShaderLibrary::targetName(Backend::GLES).empty());
    CHECK(shaderTarget(Backend::WebGPU).name == "wgsl");
    auto r = ShaderLibrary::load(eng::rhi::test::shaderLibDir(), "triangle", "VSMain", Backend::GLES, "default");
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 2);
    CHECK(r.error().message == "gles: the shader target depends on the tier");
}

TEST_CASE("load with DeviceCaps takes the target of backend and tier (plan F10 Task 2)") {
    const fs::path dir = eng::rhi::test::shaderLibDir();
    const Backend host = eng::test::kD3DShaders ? Backend::D3D11 : eng::test::kHostBackend;
    DeviceCaps c;
    c.backend = host;
    c.tier = 1;
    auto byCaps = ShaderLibrary::load(dir, "triangle", "VSMain", c, "default");
    auto byBackend = ShaderLibrary::load(dir, "triangle", "VSMain", host, "default");
    REQUIRE(byCaps.has_value());
    REQUIRE(byBackend.has_value());
    CHECK(byCaps->code == byBackend->code);
    CHECK((byCaps->backend == host));

    // Loose files of the two GLES targets: the tier decides which one is read.
    const fs::path tmp = eng::rhi::test::perProcessTempDir("eng-rhi-shaderlib-gles");
    fs::remove_all(tmp);
    for (int tier : {0, 1}) {
        const ShaderTarget& t = shaderTarget(Backend::GLES, tier);
        const fs::path blob = ShaderLibrary::blobPath(tmp, "tri", "VSMain", t, "k");
        CHECK(pathToUtf8(blob.filename()) == "tri.VSMain." + std::string(t.name) + ".glsl");
        fs::create_directories(blob.parent_path());
        std::ofstream(blob, std::ios::binary) << "#version " << (tier ? "320" : "300") << " es";
        fs::path refl = blob;
        refl.replace_extension(".refl.json");
        std::ofstream(refl, std::ios::binary) << R"({"stage": "vs", "entry": "VSMain", "target": ")" << t.name
                                              << R"(", "resources": [], "vertexInputs": []})";
    }
    c.backend = Backend::GLES;
    for (int tier : {0, 1, 2}) {
        CAPTURE(tier);
        c.tier = tier;
        auto b = ShaderLibrary::load(tmp, "tri", "VSMain", c, "k");
        REQUIRE_MESSAGE(b.has_value(), (b ? std::string() : b.error().message));
        CHECK(std::string(b->code.begin(), b->code.end()) == (tier ? "#version 320 es" : "#version 300 es"));
        CHECK((b->backend == Backend::GLES));
    }
    fs::remove_all(tmp);
}

TEST_CASE("tierKey (plan F10 Task 2)") {
    DeviceCaps c;
    c.backend = Backend::GLES;
    c.tier = 0;
    CHECK(tierKey(c, "default") == "default-t0");
    c.tier = 1;
    CHECK(tierKey(c, "default") == "default");
    c.backend = Backend::D3D11; // as before: T0 = FL10_x
    CHECK(tierKey(c, "default") == "default");
    c.tier = 0;
    CHECK(tierKey(c, "default") == "default-t0");
}

// Every shader without a TIER axis that a tier 0 device loads has the key that tierKey / singleBuildKey names (plan F10
// Task 13): the dxbc of these has no "default-t0".
TEST_CASE("singleBuildKey: the keys of imgui, textured and triangle exist on every tier") {
    DeviceCaps c;
    c.backend = Backend::GLES;
    c.tier = 0;
    CHECK(singleBuildKey(c, "default") == "default-t0");
    c.tier = 1;
    CHECK(singleBuildKey(c, "default") == "default");
    for (const Backend b : {Backend::Vulkan, Backend::D3D11, Backend::D3D12, Backend::WebGPU}) {
        c.backend = b;
        c.tier = 0;
        CHECK(singleBuildKey(c, "default") == "default");
    }
#if defined(_WIN32) // only a build on Windows has dxbc
    c.backend = Backend::D3D11;
    for (const char* shader : {"imgui", "textured", "triangle"}) {
        CAPTURE(shader);
        const auto dir = eng::rhi::test::shaderLibDir();
        CHECK(ShaderLibrary::load(dir, shader, "VSMain", c, singleBuildKey(c, "default")).has_value());
        CHECK_FALSE(ShaderLibrary::load(dir, shader, "VSMain", c, tierKey(c, "default")).has_value());
    }
#endif
}

TEST_CASE("reflection: how a texture and a sampler are bound; defaults without the fields (plan F10 Task 2)") {
    const auto parse = [](const std::string& resources) {
        const std::string json = R"({"stage": "fs", "entry": "PSMain", "target": "wgsl", "vertexInputs": [], "resources": [)" +
                                 resources + "]}";
        return parseShaderReflection(std::span(reinterpret_cast<const uint8_t*>(json.data()), json.size()), "PSMain", "here");
    };
    const std::string base = R"("space": 0, "index": 1, "arraySize": 1, "targetBinding": {}, "name": "r")";
    auto old = parse(R"({"kind": "texture", )" + base + "}");
    REQUIRE_MESSAGE(old.has_value(), (old ? std::string() : old.error().message));
    CHECK((old->resources[0].dim == TextureDim::Unknown));
    CHECK((old->resources[0].sample == TextureSample::Unknown));
    CHECK_FALSE(old->resources[0].nonFiltering);
    CHECK(old->resources[0].glslUnits.empty());
    CHECK(old->resources[0].glslBlock == -1);

    auto full = parse(R"({"kind": "texture", "dim": "cube", "sample": "unfilterable-float", "glslUnits": [)"
                      R"({"uniform": "u_a", "sampler": "s0", "unit": 0}, {"uniform": "u_b", "sampler": "", "unit": 3}], )" +
                      base + R"(}, {"kind": "sampler", "nonFiltering": true, )" + base +
                      R"(}, {"kind": "texture", "dim": "2d", "sample": "float", )" + base +
                      R"(}, {"kind": "texture", "dim": "2d", "sample": "uint", )" + base +
                      R"(}, {"kind": "cbuffer", "glslBlock": 2, )" + base + "}");
    REQUIRE_MESSAGE(full.has_value(), (full ? std::string() : full.error().message));
    const auto& r = full->resources;
    CHECK((r[0].dim == TextureDim::Cube));
    CHECK((r[0].sample == TextureSample::UnfilterableFloat));
    REQUIRE(r[0].glslUnits.size() == 2);
    CHECK(r[0].glslUnits[0].uniform == "u_a");
    CHECK(r[0].glslUnits[0].sampler == "s0");
    CHECK(r[0].glslUnits[1].sampler.empty());
    CHECK(r[0].glslUnits[1].unit == 3);
    CHECK(r[1].nonFiltering);
    CHECK((r[2].dim == TextureDim::Tex2D));
    CHECK((r[2].sample == TextureSample::Float));
    CHECK((r[3].sample == TextureSample::Uint));
    CHECK(r[4].glslBlock == 2);

    for (const char* bad : {R"("dim": "3d")", R"("sample": "depth")", R"("glslUnits": 1)"}) {
        CAPTURE(bad);
        auto e = parse(std::string(R"({"kind": "texture", )") + bad + ", " + base + "}");
        REQUIRE_FALSE(e.has_value());
        CHECK(e.error().exitCode == 2);
        CHECK(e.error().message.starts_with("invalid shader reflection here: "));
    }
}

// data/taa.PSMain.spirv.refl.json: what shaderc wrote for shaders/post/taa.hlsl in F8, before those fields existed.
TEST_CASE("reflection: a stored F8 file without the web fields loads with the defaults (plan F10 Task 4)") {
    std::ifstream in(pathFromUtf8(ENG_TEST_RHI_DATA_DIR) / "taa.PSMain.spirv.refl.json", std::ios::binary);
    REQUIRE(in.good());
    const std::vector<uint8_t> json{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    auto r = parseShaderReflection(json, "PSMain", "F8 file");
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    REQUIRE(r->resources.size() == 7);
    CHECK(r->resources[2].name == "sceneDepth");
    CHECK(r->resources[2].binding == 2);
    CHECK(r->resources[6].kind == "sampler");
    for (const ReflectedResource& x : r->resources) {
        CAPTURE(x.name);
        CHECK((x.dim == TextureDim::Unknown));
        CHECK((x.sample == TextureSample::Unknown));
        CHECK_FALSE(x.nonFiltering);
        CHECK(x.glslUnits.empty());
        CHECK(x.glslBlock == -1);
    }
}

// data/pbr.PSMain.msl.refl.json: what shaderc writes for the pixel shader of shaders/pbr/pbr.hlsl, key
// T2_SKIN0_MORPH0_UNLIT0_LAYER1_TRANS1_INST0. Buffers, textures and samplers count on their own.
TEST_CASE("reflection: mslIndex of a stored pbr file; 0 for the other targets (plan F13 Task 4)") {
    const auto load = [](const char* file) {
        std::ifstream in(pathFromUtf8(ENG_TEST_RHI_DATA_DIR) / file, std::ios::binary);
        REQUIRE(in.good());
        const std::vector<uint8_t> json{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
        auto r = parseShaderReflection(json, "PSMain", file);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        return *r;
    };
    const ShaderReflection msl = load("pbr.PSMain.msl.refl.json");
    CHECK(msl.target == "msl");
    const nlohmann::json j = readJson(pathFromUtf8(ENG_TEST_RHI_DATA_DIR) / "pbr.PSMain.msl.refl.json");
    REQUIRE(msl.resources.size() == j.at("resources").size());
    uint32_t highest = 0;
    for (size_t i = 0; i < msl.resources.size(); ++i) {
        CAPTURE(msl.resources[i].name);
        CHECK(msl.resources[i].mslIndex == j.at("resources")[i].at("targetBinding").at("mslIndex").get<uint32_t>());
        highest = std::max(highest, msl.resources[i].mslIndex);
    }
    CHECK(highest > 16); // the textures of the LAYER and TRANS groups
    for (const ReflectedResource& x : load("taa.PSMain.spirv.refl.json").resources) {
        CHECK(x.mslIndex == 0);
    }
}

TEST_CASE("reflection: numthreads of a compute shader; zeros without the field (plan F13 Task 6)") {
    const auto parse = [](const std::string& fields) {
        const std::string json = R"({"stage": "cs", "entry": "CSMain", "target": "msl", "vertexInputs": [], "resources": [])" +
                                 fields + "}";
        return parseShaderReflection(std::span(reinterpret_cast<const uint8_t*>(json.data()), json.size()), "CSMain", "here");
    };
    auto with = parse(R"(, "numthreads": [64, 2, 1])");
    REQUIRE_MESSAGE(with.has_value(), (with ? std::string() : with.error().message));
    CHECK((with->numthreads == std::array<uint32_t, 3>{64, 2, 1}));
    auto without = parse("");
    REQUIRE(without.has_value());
    CHECK((without->numthreads == std::array<uint32_t, 3>{0, 0, 0}));
    CHECK_FALSE(parse(R"(, "numthreads": [64, 2])").has_value());
}

#ifdef ENG_TEST_WGSL_REFLECTION // only Windows compiles wgsl
// The words that shaderc writes are the words that the parser knows: the reflection of shaders/pbr/pbr.hlsl PSMain that this
// build compiled for wgsl (tests/unit/CMakeLists.txt).
TEST_CASE("reflection: what shaderc writes for wgsl has the types of every texture and sampler (plan F10 Task 4)") {
    std::ifstream in(pathFromUtf8(ENG_TEST_WGSL_REFLECTION), std::ios::binary);
    REQUIRE_MESSAGE(in.good(), ENG_TEST_WGSL_REFLECTION);
    const std::vector<uint8_t> json{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    auto r = parseShaderReflection(json, "PSMain", ENG_TEST_WGSL_REFLECTION);
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    CHECK(r->target == "wgsl");
    const auto find = [&](const std::string& name) -> const ReflectedResource& {
        const auto it = std::find_if(r->resources.begin(), r->resources.end(), [&](const auto& x) { return x.name == name; });
        REQUIRE_MESSAGE(it != r->resources.end(), "no resource " << name);
        return *it;
    };
    CHECK((find("specularEnvTexture").dim == TextureDim::Cube));
    CHECK((find("specularEnvTexture").sample == TextureSample::Float));
    CHECK((find("baseColorTexture").dim == TextureDim::Tex2D));
    CHECK((find("baseColorTexture").sample == TextureSample::Float));
    CHECK((find("shadowAtlas").sample == TextureSample::UnfilterableFloat));
    CHECK(find("shadowSampler").nonFiltering);
    CHECK_FALSE(find("envSampler").nonFiltering);
    for (const ReflectedResource& x : r->resources) {
        CAPTURE(x.name);
        CHECK((x.dim != TextureDim::Unknown) == (x.kind == "texture"));
        CHECK((x.sample != TextureSample::Unknown) == (x.kind == "texture"));
        CHECK(x.set == x.space);
        CHECK(x.binding == x.index);
    }
}
#endif

TEST_CASE("a backend that is not in the build is exit 3 (plan F10 Task 2)") {
    for (const Backend b : {Backend::GLES, Backend::WebGPU, Backend::Metal}) {
        CAPTURE(toString(b));
        const auto built = compiledBackends();
        if (std::find(built.begin(), built.end(), b) != built.end()) {
            continue;
        }
        DeviceDesc d;
        d.backend = b;
        auto r = createDevice(d);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 3);
        CHECK(r.error().message == std::string("backend '") + toString(b) + "' not available in this build");
    }
    CHECK(DeviceDesc{}.glesVersionCap == 0);
}

TEST_CASE("a missing shader is Error{2, shader not found: <path>}") {
    // Plan F5 Task 4: the engine library dir now holds <target>.shaderpack (the pack's message names the pack path,
    // test_shader_pack.cpp); the loose-file message is checked on the pack-less RHI test shader dir.
    const fs::path dir = pathFromUtf8(ENG_TEST_RHI_SHADER_DIR);
    const Backend host = eng::test::kHostBackend;
    const std::string pack = std::string(shaderTarget(host).name) + ".shaderpack";
    REQUIRE_FALSE(fs::exists(dir / pack));
    auto r = ShaderLibrary::load(dir, "no_such_shader", "VSMain", host, "default");
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 2);
    CHECK(r.error().message ==
          "shader not found: " + pathToUtf8(ShaderLibrary::blobPath(dir, "no_such_shader", "VSMain", host, "default")));
    // With the engine library's pack: the F2 prefix, then the pack path and the entry.
    const fs::path lib = eng::rhi::test::shaderLibDir();
    auto p = ShaderLibrary::load(lib, "no_such_shader", "VSMain", host, "default");
    REQUIRE_FALSE(p.has_value());
    CHECK(p.error().exitCode == 2);
    CHECK(p.error().message ==
          "shader not found: " + pathToUtf8(lib / pack) + ": no_such_shader.VSMain default");
}

TEST_CASE("shader directory under a non-ASCII path with spaces") {
    const fs::path src = eng::rhi::test::shaderLibDir() / "triangle";
    const fs::path dir = eng::rhi::test::perProcessTempDir("eng-rhi-shaderlib") / u8"ç ğ ü shaders";
    fs::remove_all(dir.parent_path());
    fs::create_directories(dir);
    fs::copy(src, dir / "triangle", fs::copy_options::recursive);
    for (Backend b : {Backend::Vulkan, Backend::D3D11, Backend::D3D12, Backend::Metal}) {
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
