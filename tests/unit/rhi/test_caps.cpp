// DeviceCaps measurement + the T0 tier (plan F2 Task 7; spec §6.1 / §6.2; Review Focus 4).
//
// Suites:
//   rhi.caps    backend-independent: the field list behind --dump-caps and the viewer panel, the JSON shape,
//               the Vulkan required-feature rule (a device without it exits 3 with the feature named);
//   rhi.device  every backend configuration: the measured caps are consistent with the backend / tier;
//               Vulkan computeShaders = the chosen queue family's VK_QUEUE_COMPUTE_BIT (plan F3 Task 1);
//   rhi.dumpcaps the JSON file `headless --dump-caps` wrote (rhi_unit_tests --caps-json=<file>, ctest
//               headless.dump_caps_json.*, plan F3 Task 1): tier / apiVersion / note present, and the field
//               names (nested objects flattened as "<object>.<member>") equal forEachCapsField, in order;
//   rhi.t0      D3D11 capped at FL10_0 (ctest unit.rhi.d3d11-fl10_0 on the GPU and unit.rhi.d3d11-warp-fl10_0
//               on WARP; DeviceDesc::d3d11FeatureLevelCap = 0xa000):
//                 - tier 0, FL10_0 limits from the SDK constants, computeShaders = the device's own
//                   D3D11_FEATURE_D3D10_X_HARDWARE_OPTIONS answer (queried here independently);
//                 - a T1 (SM 5.0) PBR pipeline is rejected at creation with "pipeline needs TIER 1, device is
//                   TIER 0" (exit 3) and no debug-layer message (the SM 5.0 blob never reaches the driver);
//                 - builtin:triangle (color_triangle "default-t0", SM 4.0) and builtin:pbr-spheres (dxbc
//                   T0_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0 + UNLIT1, skybox "default-t0") render with the absolute probes of
//                   the FL11 suites and validation 0;
//                 - pbr-spheres T0 vs the same adapter at FL11 (T1 shaders): mean FLIP <= 0.05. This is a K-C
//                   regression gate between T0 and T1 shader bodies (SM 4.0 vs SM 5.0 compiles of the same
//                   HLSL), not a reference gate.
// The FL10_0 numbers are API limits of the RTX 3070 Ti driver and of WARP at a capped feature level, not
// measurements of real FL10 hardware.
#include "Compare.h"
#include "renderer/builtin/Scenes.h"

#include "rhi/Rhi.h"
#include "rhi/ShaderLibrary.h"

#include <doctest/doctest.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

#include "RhiTestEnv.h"
#include "SceneProbes.h"

#if defined(ENG_RHI_HAS_VULKAN)
#include "rhi/vulkan/VkFeatureCheck.h"

#include <volk.h>
#endif
#if defined(ENG_RHI_HAS_D3D11)
#include <d3d11.h>
#endif

using namespace eng::rhi;
using eng::rhi::test::assetDir;
using eng::rhi::test::currentBackend;
using eng::rhi::test::shaderLibDir;

namespace {

std::unique_ptr<IDevice> makeDevice(const DeviceDesc& desc) {
    auto dev = createDevice(desc);
    REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
    return std::move(*dev);
}

std::vector<std::string> fieldNames(const DeviceCaps& caps) {
    std::vector<std::string> names;
    forEachCapsField(caps, [&](std::string_view n, const CapsValue&) { names.emplace_back(n); });
    return names;
}

#if defined(ENG_RHI_HAS_D3D11) // of suite rhi.t0
eng::golden::Image toGolden(Image&& img) {
    eng::golden::Image g;
    g.width = static_cast<int>(img.width);
    g.height = static_cast<int>(img.height);
    g.channels = 4;
    g.rgba8 = std::move(img.rgba8);
    return g;
}

Image renderPbr(IDevice& dev) {
    eng::scenes::SceneDesc sd;
    sd.shaderDir = shaderLibDir();
    sd.assetDir = assetDir();
    sd.colorFormat = Format::RGBA8_UNORM;
    sd.width = 256;
    sd.height = 256;
    auto img = eng::scenes::renderSceneOffscreen(dev, eng::scenes::kPbrSpheres, sd);
    REQUIRE_MESSAGE(img.has_value(), (img ? std::string() : img.error().message));
    return std::move(*img);
}

ShaderHandle loadPbr(IDevice& dev, const char* entry, const char* key) {
    auto blob = ShaderLibrary::load(shaderLibDir(), "pbr", entry, Backend::D3D11, key);
    REQUIRE_MESSAGE(blob.has_value(), (blob ? std::string() : blob.error().message));
    auto s = dev.createShader(*blob);
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    return *s;
}

GraphicsPipelineDesc pbrPipelineDesc(ShaderHandle vs, ShaderHandle ps) {
    GraphicsPipelineDesc pd;
    pd.vs = vs;
    pd.ps = ps;
    // Every VS input of pbr.hlsl (SKIN0 MORPH0): POSITION NORMAL TANGENT TEXCOORD0/1 COLOR0, one buffer.
    pd.vertexLayout.buffers = {{72, false}}; // engine/renderer/builtin/PbrSpheresScene.cpp PbrVertex
    pd.vertexLayout.attributes = {{"POSITION", Format::RGB32_FLOAT, 0, 0},   {"NORMAL", Format::RGB32_FLOAT, 0, 12},
                                  {"TANGENT", Format::RGBA32_FLOAT, 0, 24},  {"TEXCOORD0", Format::RG32_FLOAT, 0, 40},
                                  {"TEXCOORD1", Format::RG32_FLOAT, 0, 48}, {"COLOR0", Format::RGBA32_FLOAT, 0, 56}};
    pd.colorFormats = {Format::RGBA8_UNORM};
    pd.depthFormat = Format::D32_FLOAT;
    return pd;
}
#endif

} // namespace

TEST_SUITE("rhi.caps") {

TEST_CASE("forEachCapsField lists every DeviceCaps field of plan F2 Task 7, once, in order") {
    DeviceCaps caps;
    caps.formatSupport = {{Format::RGBA8_UNORM, {}}, {Format::D32_FLOAT, {}}};
    const std::vector<std::string> names = fieldNames(caps);
    const std::vector<std::string> expected = {
        "backend", "tier", "apiVersion", "adapterName", "vendorId", "software", "maxTexture2D", "maxCubeSize",
        "maxColorAttachments", "maxVertexAttributes", "maxUniformBufferBytes", "maxSamplerAnisotropy",
        "maxBindingsPerStage.cbuffer",
        "maxBindingsPerStage.texture", "maxBindingsPerStage.sampler", "maxBindingsPerStage.storage", "computeShaders",
        "storageBuffers", "vertexStorageBuffers", "formatSupport.RGBA8_UNORM", "formatSupport.D32_FLOAT", "bc", "bc6h7",
        "etc2", "astc", "msaaSampleCounts", "float16", "waveOps", "rayTracing", "bindless", "timestampQueries",
        "maxStorageBuffers.vertex", "maxStorageBuffers.fragment", "maxStorageBuffers.compute", "maxStorageBuffers.combined"};
    CHECK(names == expected);
    CHECK(std::set<std::string>(names.begin(), names.end()).size() == names.size());
}

TEST_CASE("capsToJson: nested objects, typed values, note") {
    DeviceCaps caps;
    caps.backend = Backend::D3D11;
    caps.tier = 0;
    caps.apiVersion = "10_0";
    caps.adapterName = "Gerät ç";
    caps.maxTexture2D = 8192;
    caps.maxUniformBufferBytes = 65536;
    caps.maxBindingsPerStage = {14, 128, 16, 0};
    caps.computeShaders = true;
    FormatCaps rgba;
    rgba.sample = rgba.filter = rgba.render = rgba.blend = true;
    caps.formatSupport = {{Format::RGBA8_UNORM, rgba}};
    caps.msaaSampleCounts = 0b1101;
    const nlohmann::json j = nlohmann::json::parse(capsToJson(caps, "API limits, not real FL10 hardware"));
    CHECK(j.at("backend") == "d3d11");
    CHECK(j.at("tier") == 0);
    CHECK(j.at("apiVersion") == "10_0");
    CHECK(j.at("adapterName") == "Gerät ç");
    CHECK(j.at("maxTexture2D") == 8192);
    CHECK(j.at("maxUniformBufferBytes") == 65536);
    CHECK(j.at("maxBindingsPerStage") == nlohmann::json({{"cbuffer", 14}, {"texture", 128}, {"sampler", 16}, {"storage", 0}}));
    CHECK(j.at("computeShaders") == true);
    CHECK(j.at("formatSupport").at("RGBA8_UNORM") ==
          nlohmann::json({{"sample", true}, {"filter", true}, {"render", true}, {"blend", true}, {"depth", false},
                          {"vertex", false}, {"mipGen", false}}));
    CHECK(j.at("msaaSampleCounts") == 13);
    CHECK(j.at("note") == "API limits, not real FL10 hardware");
    CHECK_FALSE(nlohmann::json::parse(capsToJson(caps, "")).contains("note"));
    CHECK(toString(rgba) == "sample filter render blend");
    CHECK(toString(FormatCaps{}) == "-");
}

// Plan F5 Task 3: capsFromJson is the inverse of capsToJson; the resolver tests read docs/caps/*.json with it.
TEST_CASE("capsFromJson(capsToJson(c)) == c for every docs/caps file; malformed JSON is Error{2}") {
    const std::filesystem::path dir = std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(ENG_TEST_CAPS_DIR)));
    int files = 0;
    for (const char* name : {"d3d11-fl10_0-hw.json", "d3d11-fl10_0-warp.json", "d3d11-fl11_1-hw.json", "vulkan-hw.json",
                             "d3d12-hw.json", "d3d12-warp.json", "vulkan-android-emulator.json",
                             "gles-android-emulator.json",
                             "vulkan-mobile-minimum.json", "vulkan-lavapipe.json", "metal-paravirtual.json"}) {
        CAPTURE(name);
        std::ifstream in(dir / name, std::ios::binary);
        REQUIRE(in.good());
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        auto c = capsFromJson(text);
        REQUIRE_MESSAGE(c.has_value(), (c ? std::string() : c.error().message));
        CHECK(c->formatSupport.size() == allFormats().size());
        CHECK(c->adapterName.empty() == false);
        auto again = capsFromJson(capsToJson(*c, "round trip"));
        REQUIRE_MESSAGE(again.has_value(), (again ? std::string() : again.error().message));
        CHECK(*again == *c);
        const bool minimum = std::string(name) == "vulkan-mobile-minimum.json"; // plan F11 Task 5: made by hand
        CHECK(c->maxSamplerAnisotropy == (minimum ? 1 : 16)); // plan F6 Task 2: D3D11 16 at every FL, RTX 3070 Ti Vulkan limit 16
        // Plan F6 Task 7: RGBA8_UNORM (the transmission target) has mip generation on every recorded device; depth none.
        CHECK(c->format(Format::RGBA8_UNORM).mipGen);
        CHECK_FALSE(c->format(Format::D32_FLOAT).mipGen);
        // The file itself is capsToJson output (+ note): re-serialising gives the same fields. maxStorageBuffers is newer
        // than these files but three (plan F10 Task 2): without it every supported stage has maxBindingsPerStage.storage.
        CHECK(nlohmann::json::parse(capsToJson(*c, "")) == [&] {
            auto j = nlohmann::json::parse(text);
            j.erase("note");
            REQUIRE(j.contains("maxStorageBuffers") ==
                    (std::set<std::string>{"vulkan-lavapipe.json", "gles-android-emulator.json", "metal-paravirtual.json"}.contains(name)));
            if (j.contains("maxStorageBuffers"))
                return j;
            const uint64_t storage = j.at("maxBindingsPerStage").at("storage");
            const uint64_t vs = j.at("vertexStorageBuffers") == true ? storage : 0;
            const uint64_t fs = j.at("storageBuffers") == true ? storage : 0;
            const uint64_t cs = j.at("computeShaders") == true ? storage : 0;
            j["maxStorageBuffers"] = {{"vertex", vs}, {"fragment", fs}, {"compute", cs},
                                      {"combined", std::min<uint64_t>(vs + fs, UINT32_MAX)}};
            return j;
        }());
        if (std::string(name).rfind("d3d12", 0) == 0) { // plan F7 Task 2
            CHECK((c->backend == Backend::D3D12));
            CHECK(c->tier == 2);
            CHECK(c->apiVersion.rfind("12_", 0) == 0);
            CHECK(c->software == (std::string(name) == "d3d12-warp.json"));
        }
        ++files;
    }
    CHECK(files == 11);
    DeviceCaps t1;
    t1.backend = Backend::D3D11;
    t1.tier = 1;
    t1.apiVersion = "11_1";
    t1.adapterName = "Gerät ç";
    t1.formatSupport = {{Format::RGBA8_UNORM, FormatCaps{true, true, true, true, false, true, true}}};
    t1.maxBindingsPerStage = {14, 128, 16, 8};
    t1.bc = t1.bc6h7 = true;
    t1.msaaSampleCounts = 13;
    t1.maxSamplerAnisotropy = 16; // plan F6 Task 2
    auto rt = capsFromJson(capsToJson(t1, ""));
    REQUIRE(rt.has_value());
    CHECK(*rt == t1);
    // Plan F10 Task 2, F13 Task 5: the later backends by name, and storage limits that differ per stage.
    for (const Backend b : {Backend::GLES, Backend::WebGPU, Backend::Metal}) {
        DeviceCaps web = t1;
        web.backend = b;
        web.maxStorageBuffers = {0, 4, 4, 4};
        auto back = capsFromJson(capsToJson(web, ""));
        REQUIRE_MESSAGE(back.has_value(), (back ? std::string() : back.error().message));
        CHECK(*back == web);
    }
    // Malformed / truncated / wrong types: Error{2}, never an exception.
    const std::string good = capsToJson(t1, "");
    nlohmann::json halfStorage = nlohmann::json::parse(good);
    halfStorage["maxStorageBuffers"].erase("compute");
    nlohmann::json storageNotObject = nlohmann::json::parse(good);
    storageNotObject["maxStorageBuffers"] = 4;
    nlohmann::json wrongTier = nlohmann::json::parse(good);
    wrongTier["tier"] = "one";
    nlohmann::json wrongBackend = nlohmann::json::parse(good);
    wrongBackend["backend"] = "opengl";
    nlohmann::json missing = nlohmann::json::parse(good);
    missing.erase("bc");
    nlohmann::json badFormat = nlohmann::json::parse(good);
    badFormat["formatSupport"]["NO_SUCH_FORMAT"] = badFormat["formatSupport"]["RGBA8_UNORM"];
    nlohmann::json negative = nlohmann::json::parse(good);
    negative["maxTexture2D"] = -1;
    nlohmann::json huge = nlohmann::json::parse(good);
    huge["maxCubeSize"] = 1ll << 40;
    nlohmann::json formatNotObject = nlohmann::json::parse(good);
    formatNotObject["formatSupport"]["RGBA8_UNORM"] = true;
    nlohmann::json flagNotBool = nlohmann::json::parse(good);
    flagNotBool["formatSupport"]["RGBA8_UNORM"]["sample"] = 1;
    const std::vector<std::string> bad = {
        "", "{", good.substr(0, good.size() / 2), "[]", "null", "42", wrongTier.dump(), wrongBackend.dump(),
        missing.dump(), badFormat.dump(), negative.dump(), huge.dump(), formatNotObject.dump(), flagNotBool.dump(),
        halfStorage.dump(), storageNotObject.dump()};
    for (const std::string& b : bad) {
        CAPTURE(b.substr(0, 80));
        auto r = capsFromJson(b);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
        CHECK(r.error().message.rfind("caps JSON: ", 0) == 0);
    }
}

#if defined(ENG_RHI_HAS_VULKAN)
TEST_CASE("Vulkan: a device without a required feature is unusable, exit 3 with the feature named") {
    using eng::rhi::vk::PhysicalDeviceSupport;
    PhysicalDeviceSupport ok13{true, 1, 3, 0, true, false};
    CHECK(eng::rhi::vk::missingRequiredFeature(ok13).empty());
    PhysicalDeviceSupport ok12{true, 1, 2, 199, false, true};
    CHECK(eng::rhi::vk::missingRequiredFeature(ok12).empty());

    // Plan F11 Task 5: Vulkan 1.1 is enough, with VkRenderPass where dynamic rendering is missing.
    PhysicalDeviceSupport v11{true, 1, 1, 128, false, false};
    CHECK(eng::rhi::vk::missingRequiredFeature(v11).empty());
    PhysicalDeviceSupport v10{true, 1, 0, 3, false, false};
    CHECK(eng::rhi::vk::missingRequiredFeature(v10) == "Vulkan 1.1 (device has 1.0.3)");
    PhysicalDeviceSupport noQueue = ok13;
    noQueue.graphicsQueue = false;
    CHECK(eng::rhi::vk::missingRequiredFeature(noQueue) == "graphics queue");

    const Error e = eng::rhi::vk::missingFeatureError("Test GPU", "graphics queue");
    CHECK(e.exitCode == 3);
    CHECK(e.message == "vulkan: device 'Test GPU' lacks required feature: graphics queue");
}

TEST_CASE("Vulkan: dynamic rendering where the device has it, else render passes") {
    using namespace eng::rhi::vk;
    CHECK(renderingPath({true, 1, 3, 0, true, false}) == RenderingPath::Dynamic);
    CHECK(renderingPath({true, 1, 3, 0, false, false}) == RenderingPath::RenderPass);
    CHECK(renderingPath({true, 1, 2, 199, false, true}) == RenderingPath::Dynamic);
    CHECK(renderingPath({true, 1, 2, 199, false, false}) == RenderingPath::RenderPass);
    // 1.1: the extension there needs four more extensions; such a device takes the render passes.
    CHECK(renderingPath({true, 1, 1, 128, false, true}) == RenderingPath::RenderPass);
}
#endif

} // TEST_SUITE

TEST_SUITE("rhi.device") {

TEST_CASE("DeviceCaps: measured values are consistent with the backend and tier") {
    auto dev = makeDevice(currentBackend().desc);
    const DeviceCaps& c = dev->caps();
    MESSAGE(capsToJson(c, ""));
    REQUIRE(c.formatSupport.size() == allFormats().size());
    for (size_t i = 0; i < allFormats().size(); ++i) {
        CHECK((c.formatSupport[i].first == allFormats()[i]));
    }
    const FormatCaps& rgba = c.format(Format::RGBA8_UNORM);
    CHECK(rgba.sample);
    CHECK(rgba.filter);
    CHECK(rgba.render);
    CHECK(rgba.blend);
    CHECK_FALSE(rgba.depth);
    CHECK(c.format(Format::RGBA8_SRGB).render);
    CHECK(c.format(Format::RGBA16_FLOAT).filter);
    CHECK(c.format(Format::D32_FLOAT).depth);
    CHECK(c.format(Format::RGB32_FLOAT).vertex);
    CHECK(c.format(Format::RG32_FLOAT).vertex);
    CHECK((c.msaaSampleCounts & 1u) == 1u);
    CHECK(c.maxColorAttachments >= 4);
    CHECK(c.maxBindingsPerStage.sampler >= 16);
    CHECK(c.maxUniformBufferBytes >= 16384);
#if defined(__EMSCRIPTEN__)
    CHECK((c.timestampQueries || c.backend == Backend::GLES)); // WebGL2: an extension that Firefox does not have
#else
    CHECK(c.timestampQueries);
#endif
    const uint32_t storage = c.maxBindingsPerStage.storage;
    if (c.backend != Backend::GLES) { // OpenGL ES asks for each stage and for the sum: test_gles.cpp
        // Plan F10 Task 2: every stage with storage buffers has the same limit (FL10_x: compute shaders, but no binding).
        CHECK(c.maxStorageBuffers.vertex == (c.vertexStorageBuffers ? storage : 0));
        CHECK(c.maxStorageBuffers.fragment == (c.storageBuffers ? storage : 0));
        CHECK(c.maxStorageBuffers.compute == (c.computeShaders ? storage : 0));
        CHECK(c.maxStorageBuffers.combined == uint64_t(c.maxStorageBuffers.vertex) + c.maxStorageBuffers.fragment);
    }
    // Plan F6 Task 2: D3D11 16 at every feature level; Vulkan limits.maxSamplerAnisotropy with samplerAnisotropy.
    CHECK(c.maxSamplerAnisotropy >= 1);
    if (c.backend == Backend::D3D11) {
        CHECK(c.maxSamplerAnisotropy == 16);
    }
    if (c.backend == Backend::Vulkan) {
        CHECK(c.tier == 2);
        // Vulkan 1.2 required minimums.
        CHECK(c.maxTexture2D >= 4096);
        CHECK(c.maxCubeSize >= 4096);
        CHECK(c.maxVertexAttributes >= 16);
        CHECK(c.computeShaders);
        CHECK(c.storageBuffers);
        CHECK(c.vertexStorageBuffers);
        CHECK(c.maxBindingsPerStage.storage >= 4);
#if defined(ENG_RHI_HAS_VULKAN)
        // computeShaders is the RHI queue family's VK_QUEUE_COMPUTE_BIT (queried here independently).
        const NativeHandles h = dev->nativeHandles();
        auto* pd = static_cast<VkPhysicalDevice>(h.vkPhysicalDevice);
        REQUIRE(pd != nullptr);
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> qf(qn);
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf.data());
        REQUIRE(h.vkQueueFamily < qn);
        CAPTURE(qf[h.vkQueueFamily].queueFlags);
        CHECK(c.computeShaders == ((qf[h.vkQueueFamily].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0));
        // Plan F6 Task 2: maxSamplerAnisotropy = limits.maxSamplerAnisotropy when samplerAnisotropy is supported, else 1.
        VkPhysicalDeviceFeatures pf{};
        vkGetPhysicalDeviceFeatures(pd, &pf);
        VkPhysicalDeviceProperties pp{};
        vkGetPhysicalDeviceProperties(pd, &pp);
        CHECK(c.maxSamplerAnisotropy ==
              (pf.samplerAnisotropy ? static_cast<uint32_t>(pp.limits.maxSamplerAnisotropy) : 1u));
#endif
    } else if (c.backend == Backend::GLES) { // plan F10 Tasks 7 and 8; test_gles.cpp has the rest
        CHECK(c.tier == (currentBackend().desc.glesVersionCap == 300 ? 0 : 1));
        CHECK(c.maxTexture2D >= 2048); // the minimums of OpenGL ES 3.0
        CHECK(c.maxCubeSize >= 2048);
        CHECK(c.maxVertexAttributes >= 16);
    } else if (c.backend == Backend::D3D12) {
        // Plan F7 Task 2, 3: tier 2 at FL 12_0 or higher, the D3D12_REQ_* limits of the SDK.
        CHECK(c.tier == 2);
        CHECK(c.apiVersion.rfind("12_", 0) == 0);
        CHECK(c.maxTexture2D == 16384);
        CHECK(c.maxCubeSize == 16384);
        CHECK(c.maxColorAttachments == 8);
        CHECK(c.maxVertexAttributes == 32);
        CHECK(c.maxUniformBufferBytes == 4096u * 16u);
        CHECK(c.maxSamplerAnisotropy == 16);
        CHECK(c.computeShaders);
        CHECK(c.storageBuffers);
        CHECK(c.vertexStorageBuffers);
        CHECK(c.bc);
        CHECK(c.bc6h7);
        CHECK_FALSE(c.etc2);
        CHECK_FALSE(c.astc);
    } else if (c.backend == Backend::WebGPU) {
        // Plan F10 Task 9: tier 1 with the default limits of the specification (test_webgpu.cpp has the binding limits).
        CHECK(c.tier == 1);
        CHECK(c.apiVersion.starts_with("WebGPU"));
        CHECK(c.maxTexture2D == 8192);
        CHECK(c.maxCubeSize == 8192);
        CHECK(c.maxColorAttachments == 8);
        CHECK(c.maxVertexAttributes == 16);
        CHECK(c.maxSamplerAnisotropy == 16);
        CHECK(c.computeShaders);
        CHECK(c.storageBuffers);
        CHECK(c.vertexStorageBuffers);
        CHECK(c.msaaSampleCounts == 0b101u); // 1 and 4
        CHECK_FALSE(c.format(Format::RGB32_FLOAT).sample);
        CHECK_FALSE(c.waveOps);
        CHECK_FALSE(c.rayTracing);
        CHECK_FALSE(c.bindless);
    } else if (c.backend == Backend::Metal) {
        // The full table: test_metal.mm.
        CHECK(c.tier == 2);
        CHECK(c.apiVersion.rfind("MSL ", 0) == 0);
        CHECK(c.maxTexture2D == 16384);
        CHECK(c.maxColorAttachments == 8);
        CHECK(c.computeShaders);
        CHECK(c.storageBuffers);
        CHECK(c.vertexStorageBuffers);
    } else {
        // D3D11 at FL11_x (the FL10_0 configurations run suite rhi.t0): D3D11_* SDK limits.
        CHECK(c.tier == 1);
        CHECK(c.apiVersion.rfind("11_", 0) == 0);
        CHECK(c.maxTexture2D == 16384);
        CHECK(c.maxCubeSize == 16384);
        CHECK(c.maxColorAttachments == 8);
        CHECK(c.maxVertexAttributes == 32);
        CHECK(c.maxUniformBufferBytes == 4096u * 16u);
        CHECK(c.maxBindingsPerStage.cbuffer == 14);
        CHECK(c.maxBindingsPerStage.texture == 128);
        CHECK(c.maxBindingsPerStage.storage == (c.apiVersion == "11_1" ? 64u : 8u));
        CHECK(c.computeShaders);
        CHECK(c.storageBuffers);
        CHECK(c.vertexStorageBuffers);
        CHECK(c.bc);
        CHECK(c.bc6h7);
        CHECK_FALSE(c.etc2);
        CHECK_FALSE(c.astc);
        CHECK_FALSE(c.waveOps);
        CHECK_FALSE(c.rayTracing);
        CHECK_FALSE(c.bindless);
    }
    CHECK(dev->validationErrorCount() == 0);
}

} // TEST_SUITE

#if defined(ENG_RHI_HAS_VULKAN)
TEST_SUITE("rhi.vulkan") {

TEST_CASE("without validation no object gets a debug name: VK_EXT_debug_utils is not enabled then") {
    DeviceDesc d = currentBackend().desc;
    d.validation = false;
    auto dev = createDevice(d);
    REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
    CHECK(vkSetDebugUtilsObjectNameEXT == nullptr); // Android 10's emulator gives it and ends the process at the first call
    TextureDesc td;
    td.width = td.height = 4;
    td.debugName = "named";
    CHECK((*dev)->createTexture(td).has_value());
}

} // TEST_SUITE
#endif

#if defined(ENG_RHI_HAS_D3D11)
TEST_SUITE("rhi.t0") {

TEST_CASE("FL10_0: tier 0, FL10_0 limits, computeShaders = D3D11_FEATURE_D3D10_X_HARDWARE_OPTIONS") {
    REQUIRE(currentBackend().desc.d3d11FeatureLevelCap == 0xa000);
    auto dev = makeDevice(currentBackend().desc);
    const DeviceCaps& c = dev->caps();
    MESSAGE(capsToJson(c, ""));
    CHECK((c.backend == Backend::D3D11));
    CHECK(c.tier == 0);
    CHECK(c.apiVersion == "10_0");
    CHECK(c.software == currentBackend().desc.warp);
    auto* d3d = static_cast<ID3D11Device*>(dev->nativeHandles().d3d11Device);
    REQUIRE(d3d != nullptr);
    REQUIRE(d3d->GetFeatureLevel() == D3D_FEATURE_LEVEL_10_0);
    D3D11_FEATURE_DATA_D3D10_X_HARDWARE_OPTIONS hw{};
    REQUIRE(SUCCEEDED(d3d->CheckFeatureSupport(D3D11_FEATURE_D3D10_X_HARDWARE_OPTIONS, &hw, sizeof(hw))));
    CAPTURE(hw.ComputeShaders_Plus_RawAndStructuredBuffers_Via_Shader_4_x);
    CHECK(c.computeShaders == (hw.ComputeShaders_Plus_RawAndStructuredBuffers_Via_Shader_4_x != FALSE));
    // D3D10_* constants of the Windows SDK d3d10.h (FL10_0).
    CHECK(c.maxTexture2D == 8192);
    CHECK(c.maxCubeSize == 8192);
    CHECK(c.maxColorAttachments == 8);
    CHECK(c.maxVertexAttributes == 16);
    CHECK(c.maxUniformBufferBytes == 4096u * 16u);
    CHECK(c.maxBindingsPerStage.cbuffer == 14);
    CHECK(c.maxBindingsPerStage.texture == 128);
    CHECK(c.maxBindingsPerStage.sampler == 16);
    CHECK(c.maxBindingsPerStage.storage == 0);
    CHECK_FALSE(c.storageBuffers);
    CHECK_FALSE(c.vertexStorageBuffers);
    CHECK(c.bc);
    CHECK_FALSE(c.bc6h7);
    CHECK(c.format(Format::RGBA8_UNORM).render);
    CHECK(c.format(Format::RGBA16_FLOAT).filter);
    CHECK(c.format(Format::D32_FLOAT).depth);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("FL10_0: a T1 (SM 5.0) PBR pipeline is rejected at creation (Review Focus 4)") {
    auto dev = makeDevice(currentBackend().desc);
    // createShader keeps an SM 5.0 blob without handing it to the driver (it would fail there with a
    // debug-layer error); the pipeline is the one place that reports the tier.
    const ShaderHandle vs1 = loadPbr(*dev, "VSMain", "T1_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0");
    const ShaderHandle ps1 = loadPbr(*dev, "PSMain", "T1_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0");
    auto t1 = dev->createGraphicsPipeline(pbrPipelineDesc(vs1, ps1));
    REQUIRE_FALSE(t1.has_value());
    CHECK(t1.error().exitCode == 3);
    CHECK(t1.error().message == "pipeline needs TIER 1, device is TIER 0");
    // One SM 5.0 stage is enough.
    const ShaderHandle vs0 = loadPbr(*dev, "VSMain", "T0_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0");
    const ShaderHandle ps0 = loadPbr(*dev, "PSMain", "T0_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0");
    auto mixed = dev->createGraphicsPipeline(pbrPipelineDesc(vs0, ps1));
    REQUIRE_FALSE(mixed.has_value());
    CHECK(mixed.error().message == "pipeline needs TIER 1, device is TIER 0");
    // The T0 pair (SM 4.0) is accepted.
    auto t0 = dev->createGraphicsPipeline(pbrPipelineDesc(vs0, ps0));
    CHECK_MESSAGE(t0.has_value(), (t0 ? std::string() : t0.error().message));
    REQUIRE(dev->submitAndWait().has_value());
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("FL10_0: builtin:triangle with the SM 4.0 shader, probes, validation clean") {
    auto dev = makeDevice(currentBackend().desc);
    auto img = eng::scenes::renderTriangle(*dev, shaderLibDir(), 64, 64);
    REQUIRE_MESSAGE(img.has_value(), (img ? std::string() : img.error().message));
    eng::rhi::test::checkTriangleProbes(*img);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("FL10_0: builtin:pbr-spheres with dxbc T0, probes, validation clean; vs FL11 (T1) mean FLIP <= 0.05") {
    auto t0 = makeDevice(currentBackend().desc);
    Image img0 = renderPbr(*t0);
    eng::rhi::test::checkPbrSpheresProbes(img0);
    CHECK(t0->validationErrorCount() == 0);

    DeviceDesc fl11 = currentBackend().desc;
    fl11.d3d11FeatureLevelCap = 0;
    auto t1 = makeDevice(fl11);
    REQUIRE(t1->caps().tier == 1);
    Image img1 = renderPbr(*t1);
    CHECK(t1->validationErrorCount() == 0);
    auto cmp = eng::golden::compare(toGolden(std::move(img0)), toGolden(std::move(img1)));
    REQUIRE_MESSAGE(cmp.has_value(), (cmp ? std::string() : cmp.error()));
    MESSAGE("pbr-spheres " << currentBackend().name << " (T0) vs FL11 (T1): flipMean=" << cmp->flipMean
                           << " psnr=" << cmp->psnr);
    CHECK(cmp->flipMean <= 0.05);
}

} // TEST_SUITE
#endif

TEST_SUITE("rhi.dumpcaps") {

TEST_CASE("headless --dump-caps JSON: tier, apiVersion, note present; field names = forEachCapsField") {
    const std::string& file = eng::rhi::test::capsJsonPath();
    REQUIRE_MESSAGE(!file.empty(), "run with --caps-json=<file written by headless --dump-caps>");
    std::ifstream in(pathFromUtf8(file), std::ios::binary);
    REQUIRE_MESSAGE(in.good(), "cannot open " << file);
    const nlohmann::ordered_json j = nlohmann::ordered_json::parse(in, nullptr, /*allow_exceptions=*/false);
    REQUIRE_MESSAGE(j.is_object(), "not a JSON object: " << file);
    REQUIRE(j.contains("tier"));
    CHECK(j.at("tier").is_number_integer());
    REQUIRE(j.contains("apiVersion"));
    CHECK(j.at("apiVersion").is_string());
    CHECK_FALSE(j.at("apiVersion").get<std::string>().empty());
    REQUIRE(j.contains("note"));
    CHECK(j.at("note").is_string());
    CHECK_FALSE(j.at("note").get<std::string>().empty());

    std::vector<std::string> got;
    for (const auto& [key, value] : j.items()) {
        if (key == "note") {
            continue;
        }
        // Nested objects (maxBindingsPerStage, formatSupport) are one field per member; a FormatCaps value
        // (formatSupport.<FORMAT>) is itself an object but one field.
        if (value.is_object()) {
            for (const auto& [member, v] : value.items()) {
                (void)v;
                got.push_back(key + "." + member);
            }
            continue;
        }
        got.push_back(key);
    }
    DeviceCaps every;
    for (const Format f : allFormats()) {
        every.formatSupport.push_back({f, {}});
    }
    CHECK(got == fieldNames(every));
}

} // TEST_SUITE
