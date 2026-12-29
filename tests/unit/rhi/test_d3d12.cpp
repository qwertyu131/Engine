// D3D12-only RHI tests (plan F7 Task 2, 3).
//   rhi.d3d12.core     ctest unit.rhi.d3d12-core (hardware) and unit.rhi.d3d12-warp-core (WARP): clears, uploads and
//                      readback, subresource attachments, state tracking, deferred destruction with the debug layer's
//                      live-object report at teardown, the validation hook on a native barrier misuse, process-wide
//                      validation settings;
//   rhi.d3d12          ctest unit.rhi.d3d12 and unit.rhi.d3d12-warp, with suite rhi.device (plan F7 Task 3): sampler
//                      tables (Review Focus 1), a pipeline change that keeps the bound groups (Review Focus 2), group
//                      and input layout mismatches, dynamic buffers over 300 frames, generateMips of sRGB cubes;
//   rhi.d3d12.removed  ctest unit.rhi.d3d12-removed, its own process (Review Focus 3): ID3D12Device5::RemoveDevice()
//                      ends in Error{5} without a hang, a crash at teardown or a false exit 4.
#if defined(ENG_RHI_HAS_D3D12)
#include "rhi/Rhi.h"
#include "rhi/ShaderLibrary.h"
#include "rhi/d3d12/D3D12Teardown.h"
#include "rhi/d3d12/D3D12Testing.h"

#include <doctest/doctest.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "RhiTestEnv.h"

using namespace eng::rhi;
using eng::rhi::test::currentBackend;
using Microsoft::WRL::ComPtr;

namespace {

std::unique_ptr<IDevice> makeDevice() {
    auto dev = createDevice(currentBackend().desc);
    REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
    return std::move(*dev);
}

TextureHandle makeTexture(IDevice& dev, const TextureDesc& desc, std::span<const SubresourceData> init = {}) {
    auto t = dev.createTexture(desc, init);
    REQUIRE_MESSAGE(t.has_value(), (t ? std::string() : t.error().message));
    return *t;
}

TextureDesc targetDesc(uint32_t size = 16) {
    TextureDesc td;
    td.width = td.height = size;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    td.debugName = "test target";
    return td;
}

void clearPass(ICommandList& cmd, TextureHandle t, std::array<float, 4> c, uint32_t mip = 0, uint32_t layer = 0) {
    RenderPassDesc rp;
    ColorAttachment a;
    a.texture = t;
    std::copy(c.begin(), c.end(), a.clear);
    a.mipLevel = mip;
    a.arrayLayer = layer;
    rp.colors.push_back(a);
    cmd.beginRenderPass(rp);
    cmd.endRenderPass();
}

void checkClean(IDevice& dev) {
    auto r = dev.submitAndWait();
    CHECK_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    CHECK(dev.validationErrorCount() == 0);
}

// Destroys the device and checks the debug layer's live-object report.
void checkTeardown(std::unique_ptr<IDevice>& dev) {
    const uint32_t before = d3d12::lastTeardown().teardowns;
    dev.reset();
    const d3d12::TeardownReport r = d3d12::lastTeardown();
    CHECK(r.teardowns == before + 1);
    CHECK_MESSAGE(r.liveObjects == 0, r.first);
}

// Bytes that differ per subresource and position.
std::vector<std::vector<std::byte>> pattern(const TextureDesc& d) {
    std::vector<std::vector<std::byte>> out;
    for (uint32_t layer = 0; layer < d.arrayLayers; ++layer) {
        for (uint32_t mip = 0; mip < d.mipLevels; ++mip) {
            const uint32_t w = std::max(1u, d.width >> mip), h = std::max(1u, d.height >> mip);
            std::vector<std::byte> b(size_t(subresourceRowBytes(d.format, w)) * subresourceRows(d.format, h));
            for (size_t i = 0; i < b.size(); ++i) {
                b[i] = static_cast<std::byte>((i * 7 + layer * 41 + mip * 97 + 3) & 0x7F);
            }
            out.push_back(std::move(b));
        }
    }
    return out;
}

std::vector<SubresourceData> asInit(const std::vector<std::vector<std::byte>>& data) {
    std::vector<SubresourceData> init;
    for (const auto& d : data) {
        init.push_back({d, 0});
    }
    return init;
}

void checkRoundTrip(IDevice& dev, const TextureDesc& desc) {
    const auto data = pattern(desc);
    const auto init = asInit(data);
    const TextureHandle t = makeTexture(dev, desc, init);
    for (uint32_t layer = 0; layer < desc.arrayLayers; ++layer) {
        for (uint32_t mip = 0; mip < desc.mipLevels; ++mip) {
            CAPTURE(layer);
            CAPTURE(mip);
            auto r = dev.readbackSubresource(t, mip, layer);
            REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
            CHECK((*r == data[size_t(layer) * desc.mipLevels + mip]));
        }
    }
    dev.destroy(t);
}

// --- pipelines (plan F7 Task 3) ---

ShaderHandle makeShader(IDevice& dev, const std::filesystem::path& dir, const char* shader, const char* entry,
                        const char* key = "default") {
    auto blob = ShaderLibrary::load(dir, shader, entry, Backend::D3D12, key);
    REQUIRE_MESSAGE(blob.has_value(), (blob ? std::string() : blob.error().message));
    auto s = dev.createShader(*blob);
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    return *s;
}

PipelineHandle makePipeline(IDevice& dev, GraphicsPipelineDesc pd) {
    pd.colorFormats = {Format::RGBA8_UNORM};
    auto p = dev.createGraphicsPipeline(pd);
    REQUIRE_MESSAGE(p.has_value(), (p ? std::string() : p.error().message));
    return *p;
}

// A pipeline of a shader in tests/unit/rhi/shaders without vertex input.
PipelineHandle testPipeline(IDevice& dev, const char* shader, const char* vsEntry) {
    const auto dir = pathFromUtf8(ENG_TEST_RHI_SHADER_DIR);
    GraphicsPipelineDesc pd;
    pd.vs = makeShader(dev, dir, shader, vsEntry);
    pd.ps = makeShader(dev, dir, shader, "PSMain");
    return makePipeline(dev, pd);
}

PipelineHandle pbrPipeline(IDevice& dev, const char* key) {
    GraphicsPipelineDesc pd;
    pd.vs = makeShader(dev, eng::rhi::test::shaderLibDir(), "pbr", "VSMain", key);
    pd.ps = makeShader(dev, eng::rhi::test::shaderLibDir(), "pbr", "PSMain", key);
    // PbrVertex of engine/renderer/builtin/PbrSpheresScene.cpp: position, normal, tangent, uv0, uv1, color.
    pd.vertexLayout.buffers = {{72, false}};
    pd.vertexLayout.attributes = {{"POSITION", Format::RGB32_FLOAT, 0, 0},  {"NORMAL", Format::RGB32_FLOAT, 0, 12},
                                  {"TANGENT", Format::RGBA32_FLOAT, 0, 24}, {"TEXCOORD0", Format::RG32_FLOAT, 0, 40},
                                  {"TEXCOORD1", Format::RG32_FLOAT, 0, 48}, {"COLOR0", Format::RGBA32_FLOAT, 0, 56}};
    return makePipeline(dev, pd);
}

BufferHandle uniformBuffer(IDevice& dev, uint64_t size, std::array<float, 4> first = {}, bool dynamic = false) {
    BufferDesc bd;
    bd.size = size;
    bd.usage = BufferUsage::Uniform;
    bd.dynamic = dynamic;
    std::vector<std::byte> data(size, std::byte{0});
    std::memcpy(data.data(), first.data(), sizeof(first));
    auto b = dev.createBuffer(bd, data);
    REQUIRE_MESSAGE(b.has_value(), (b ? std::string() : b.error().message));
    return *b;
}

BindGroupHandle makeGroup(IDevice& dev, PipelineHandle pipeline, uint32_t space, std::vector<BindGroupEntry> entries) {
    BindGroupDesc d;
    d.pipeline = pipeline;
    d.space = space;
    d.entries = std::move(entries);
    auto g = dev.createBindGroup(d);
    REQUIRE_MESSAGE(g.has_value(), (g ? std::string() : g.error().message));
    return *g;
}

void beginPass(ICommandList& cmd, TextureHandle rt, uint32_t width, uint32_t height, LoadOp load = LoadOp::Clear) {
    const TextureBarrier toRt{rt, ResourceState::Undefined, ResourceState::RenderTarget};
    cmd.barrier({&toRt, 1});
    RenderPassDesc rp;
    rp.colors.push_back({rt, load, StoreOp::Store, {0, 0, 0, 1}});
    cmd.beginRenderPass(rp);
    cmd.setViewport({0.0f, 0.0f, float(width), float(height), 0.0f, 1.0f});
    cmd.setScissor({0, 0, width, height});
}

std::array<int, 3> pixel(const Image& img, uint32_t x, uint32_t y) {
    const uint8_t* p = &img.rgba8[(size_t(y) * img.width + x) * 4];
    return {p[0], p[1], p[2]};
}

Image readImage(IDevice& dev, TextureHandle t) {
    auto img = dev.readback(t);
    REQUIRE_MESSAGE(img.has_value(), (img ? std::string() : img.error().message));
    return std::move(*img);
}

// The 4 x 1 texture of sampler_tables.hlsl: texel i has red 40 * (i + 1).
TextureHandle valuesTexture(IDevice& dev) {
    TextureDesc td;
    td.width = 4;
    td.height = 1;
    td.usage = TextureUsage::Sampled;
    std::array<uint8_t, 16> px{};
    for (size_t i = 0; i < 4; ++i) {
        px[i * 4] = static_cast<uint8_t>(40 * (i + 1));
    }
    const SubresourceData init{std::as_bytes(std::span(px)), 0};
    return makeTexture(dev, td, {&init, 1});
}

std::vector<BindGroupEntry> samplerEntries(TextureHandle values, const std::array<SamplerHandle, 12>& samplers) {
    std::vector<BindGroupEntry> e{{"values", values}};
    for (size_t i = 0; i < samplers.size(); ++i) {
        e.push_back({"sampler" + std::to_string(i), samplers[i]});
    }
    return e;
}

SamplerHandle makeSampler(IDevice& dev, const SamplerDesc& desc) {
    auto s = dev.createSampler(desc);
    REQUIRE(s.has_value());
    return *s;
}

} // namespace

TEST_SUITE("rhi.d3d12") {

TEST_CASE("createSwapchain: a window of another system is Error{2} (plan F12 Task 1)") {
    auto dev = makeDevice();
    SwapchainDesc sd;
    sd.nativeWindow = reinterpret_cast<void*>(0x1234); // never used
    for (const WindowSystem s : {WindowSystem::Xcb, WindowSystem::Wayland, WindowSystem::MetalLayer}) {
        sd.windowSystem = s;
        auto sc = dev->createSwapchain(sd);
        REQUIRE_FALSE(sc.has_value());
        CHECK(sc.error().exitCode == 2);
        CHECK(sc.error().message == std::string("d3d12: createSwapchain needs a Win32 window, got ") + toString(s));
    }
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("1000 material groups of 12 samplers from 3 lists share 3 sampler tables (Review Focus 1)") {
    auto dev = makeDevice();
    const PipelineHandle pipe = testPipeline(*dev, "sampler_tables", "VSMain");
    const TextureHandle values = valuesTexture(*dev);
    constexpr AddressMode kModes[3] = {AddressMode::Repeat, AddressMode::ClampToEdge, AddressMode::MirroredRepeat};
    constexpr int kExpected[3] = {80, 160, 120}; // texels 1, 3 and 2
    std::vector<BindGroupHandle> groups;
    for (int i = 0; i < 1000; ++i) {
        SamplerDesc sd;
        sd.minFilter = sd.magFilter = sd.mipFilter = Filter::Nearest;
        sd.addressU = kModes[i % 3];
        std::array<SamplerHandle, 12> samplers; // new sampler objects per group, equal descs
        for (SamplerHandle& s : samplers) {
            s = makeSampler(*dev, sd);
        }
        groups.push_back(makeGroup(*dev, pipe, 2, samplerEntries(values, samplers)));
        for (const SamplerHandle s : samplers) {
            dev->destroy(s); // the table holds the descriptors
        }
    }
    CHECK(d3d12::uniqueSamplerTables(*dev) == 3);
    TextureDesc td = targetDesc();
    td.width = 40;
    td.height = 25;
    const TextureHandle rt = makeTexture(*dev, td);
    ICommandList& cmd = dev->beginFrame();
    beginPass(cmd, rt, 40, 25);
    cmd.setPipeline(pipe);
    for (uint32_t i = 0; i < 1000; ++i) {
        cmd.setScissor({int32_t(i % 40), int32_t(i / 40), 1, 1});
        cmd.setBindGroup(2, groups[i]);
        cmd.draw(3, 1, 0, 0);
    }
    cmd.endRenderPass();
    checkClean(*dev);
    const Image img = readImage(*dev, rt);
    int wrong = 0;
    for (uint32_t i = 0; i < 1000; ++i) {
        const auto p = pixel(img, i % 40, i / 40);
        const int want = kExpected[i % 3];
        wrong += std::abs(p[0] - want) > 1 || std::abs(p[1] - want) > 1; // every one of the 12 samplers
    }
    CHECK(wrong == 0);
    for (const BindGroupHandle g : groups) {
        dev->destroy(g);
    }
    CHECK(d3d12::uniqueSamplerTables(*dev) == 0);
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("a texture filled in the frame that made many others is drawn without a message (plan F12 Task 11a-2)") {
    // GPU-based validation can lose the end of an upload for a texture that was created in COPY_DEST after other textures, and
    // then reports the next draw that reads it (id 1358, LEGACY_COPY_DEST). Resizing the viewer in the frame that changes the
    // atlas of the debug UI did it. It happens to some uploads only, hence their number.
    auto dev = makeDevice();
    const PipelineHandle pipe = testPipeline(*dev, "sampler_tables", "VSMain");
    std::array<SamplerHandle, 12> samplers;
    samplers.fill(makeSampler(*dev, {}));
    const TextureHandle rt = makeTexture(*dev, targetDesc());
    for (int frame = 0; frame < 100 && dev->validationErrorCount() == 0; ++frame) {
        CAPTURE(frame);
        ICommandList& cmd = dev->beginFrame();
        beginPass(cmd, rt, 16, 16);
        cmd.setPipeline(pipe);
        std::vector<TextureHandle> made;
        for (int upload = 0; upload < 5; ++upload) {
            for (int i = 0; i < 20; ++i) {
                made.push_back(makeTexture(*dev, targetDesc()));
            }
            made.push_back(valuesTexture(*dev));
            const BindGroupHandle group = makeGroup(*dev, pipe, 2, samplerEntries(made.back(), samplers));
            cmd.setBindGroup(2, group);
            cmd.draw(3, 1, 0, 0);
            dev->destroy(group);
        }
        cmd.endRenderPass();
        for (const TextureHandle t : made) {
            dev->destroy(t);
        }
        checkClean(*dev);
    }
    checkTeardown(dev);
}

TEST_CASE("171 distinct lists of 12 samplers: the heap holds 170, then Error{2}; a release makes room") {
    auto dev = makeDevice();
    const PipelineHandle pipe = testPipeline(*dev, "sampler_tables", "VSMain");
    const TextureHandle values = valuesTexture(*dev);
    const SamplerHandle common = makeSampler(*dev, {});
    const auto desc = [&](uint32_t i) { // 3 x 3 x 3 x 8 = 216 different first samplers
        SamplerDesc sd;
        sd.addressU = static_cast<AddressMode>(i % 3);
        sd.addressV = static_cast<AddressMode>(i / 3 % 3);
        sd.addressW = static_cast<AddressMode>(i / 9 % 3);
        sd.minFilter = static_cast<Filter>(i / 27 % 2);
        sd.magFilter = static_cast<Filter>(i / 54 % 2);
        sd.mipFilter = static_cast<Filter>(i / 108 % 2);
        std::array<SamplerHandle, 12> samplers;
        samplers.fill(common);
        samplers[0] = makeSampler(*dev, sd);
        BindGroupDesc d;
        d.pipeline = pipe;
        d.space = 2;
        d.entries = samplerEntries(values, samplers);
        return d;
    };
    std::vector<BindGroupHandle> groups;
    for (uint32_t i = 0; i < 170; ++i) {
        auto g = dev->createBindGroup(desc(i));
        REQUIRE_MESSAGE(g.has_value(), (g ? std::string() : g.error().message));
        groups.push_back(*g);
    }
    CHECK(d3d12::uniqueSamplerTables(*dev) == 170);
    const BindGroupDesc last = desc(170);
    auto full = dev->createBindGroup(last);
    REQUIRE_FALSE(full.has_value());
    CHECK(full.error().exitCode == 2);
    CHECK(full.error().message == "d3d12: sampler descriptor heap full (2040 of 2048)");
    CHECK(dev->createBindGroup(desc(3)).has_value()); // a known list needs no room
    // Destroyed inside an open frame: free when that frame is done, not before.
    (void)dev->beginFrame();
    dev->destroy(groups[7]);
    CHECK_FALSE(dev->createBindGroup(last).has_value());
    checkClean(*dev);
    auto again = dev->createBindGroup(last);
    CHECK_MESSAGE(again.has_value(), (again ? std::string() : again.error().message));
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("a pipeline change with another root signature keeps the bound groups (Review Focus 2)") {
    auto dev = makeDevice();
    const PipelineHandle left = testPipeline(*dev, "root_args", "VSLeft");
    const PipelineHandle right = testPipeline(*dev, "root_args", "VSDraw");
    const BindGroupHandle frame =
        makeGroup(*dev, left, 0, {{"Frame", BufferBinding{uniformBuffer(*dev, 16, {0.2f, 0.4f, 0.8f, 1.0f})}}});
    const BindGroupHandle draw =
        makeGroup(*dev, right, 3, {{"Draw", BufferBinding{uniformBuffer(*dev, 16, {1.0f, 0.0f, 0.0f, 0.0f})}}});
    const TextureHandle rt = makeTexture(*dev, targetDesc());
    const TextureHandle second = makeTexture(*dev, targetDesc());
    ICommandList& cmd = dev->beginFrame();
    beginPass(cmd, rt, 16, 16);
    cmd.setPipeline(left);
    cmd.setBindGroup(0, frame);
    cmd.draw(6, 1, 0, 0);
    cmd.setPipeline(right);
    cmd.setBindGroup(3, draw);
    cmd.draw(6, 1, 0, 0);
    cmd.endRenderPass();
    // Back to the first pipeline and forth again without any bind; the groups are destroyed before the last draws.
    beginPass(cmd, second, 16, 16);
    dev->destroy(frame);
    dev->destroy(draw);
    cmd.setPipeline(left);
    cmd.draw(6, 1, 0, 0);
    cmd.setPipeline(right);
    cmd.draw(6, 1, 0, 0);
    cmd.endRenderPass();
    checkClean(*dev);
    for (const TextureHandle t : {rt, second}) {
        const Image img = readImage(*dev, t);
        CHECK((pixel(img, 4, 8) == std::array<int, 3>{51, 102, 204}));
        CHECK((pixel(img, 12, 8) == std::array<int, 3>{51, 102, 204}));
    }
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("setBindGroup: a group whose layout differs from the bound pipeline's -> exit 4, bind skipped") {
    auto dev = makeDevice();
    const PipelineHandle lit = pbrPipeline(*dev, "T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0");
    const PipelineHandle unlit = pbrPipeline(*dev, "T2_SKIN0_MORPH0_UNLIT1_LAYER0_TRANS0_INST0");
    const TextureHandle tex = valuesTexture(*dev);
    const BindGroupHandle material = makeGroup(*dev, unlit, 2,
                                               {{"Material", BufferBinding{uniformBuffer(*dev, 512), 0, 0}},
                                                {"baseColorTexture", tex},
                                                {"baseColorSampler", makeSampler(*dev, {})}});
    const BindGroupHandle object =
        makeGroup(*dev, lit, 3, {{"Object", BufferBinding{uniformBuffer(*dev, 176), 0, 0}}});
    const TextureHandle rt = makeTexture(*dev, targetDesc());
    REQUIRE(dev->validationErrorCount() == 0);
    std::string expected;
    ICommandList& cmd = dev->beginFrame();
    beginPass(cmd, rt, 16, 16);
    SUBCASE("same layout in both pipelines: binds cleanly") {
        cmd.setPipeline(unlit);
        cmd.setBindGroup(3, object);
        cmd.setBindGroup(2, material);
        cmd.setPipeline(lit);
        cmd.setBindGroup(3, object);
    }
    SUBCASE("UNLIT1 material group with the UNLIT0 pipeline") {
        cmd.setPipeline(lit);
        cmd.setBindGroup(2, material);
        expected = "bind group space 2 layout does not match pipeline";
    }
    SUBCASE("no pipeline bound") {
        cmd.setBindGroup(3, object);
        expected = "bind group space 3 bound without a pipeline";
    }
    SUBCASE("a draw without the group its pipeline needs is skipped") {
        cmd.setPipeline(testPipeline(*dev, "root_args", "VSLeft"));
        cmd.draw(6, 1, 0, 0);
        expected = "bind group space 0: no group that matches the pipeline is bound";
    }
    cmd.endRenderPass();
    auto r = dev->submitAndWait();
    if (expected.empty()) {
        CHECK_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        CHECK(dev->validationErrorCount() == 0);
    } else {
        REQUIRE_FALSE(r.has_value());
        CAPTURE(r.error().message);
        CHECK(r.error().exitCode == 4);
        CHECK(r.error().message.find(expected) != std::string::npos);
        CHECK(dev->validationErrorCount() == 1);
    }
    checkTeardown(dev);
}

TEST_CASE("a group made for a smaller cbuffer than the pipeline's -> exit 4, bind skipped; a larger one binds") {
    // A root CBV has no size, so the shader would read past what createBindGroup checked. Name, kind and register of the
    // cbuffer are the same in all pipelines.
    auto dev = makeDevice();
    const auto pipeline = [&](uint32_t frameBytes) {
        const auto shader = [&](const char* entry) {
            auto blob = ShaderLibrary::load(pathFromUtf8(ENG_TEST_RHI_SHADER_DIR), "root_args", entry, Backend::D3D12, "default");
            REQUIRE_MESSAGE(blob.has_value(), (blob ? std::string() : blob.error().message));
            for (ReflectedResource& r : blob->reflection.resources) {
                if (r.name == "Frame") {
                    r.sizeBytes = frameBytes;
                }
            }
            auto s = dev->createShader(*blob);
            REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
            return *s;
        };
        GraphicsPipelineDesc pd;
        pd.vs = shader("VSLeft");
        pd.ps = shader("PSMain");
        return makePipeline(*dev, pd);
    };
    const PipelineHandle smallCb = pipeline(16), largeCb = pipeline(512);
    const BindGroupHandle smallGroup = makeGroup(*dev, smallCb, 0, {{"Frame", BufferBinding{uniformBuffer(*dev, 16)}}});
    const BindGroupHandle largeGroup = makeGroup(*dev, largeCb, 0, {{"Frame", BufferBinding{uniformBuffer(*dev, 512)}}});
    const TextureHandle rt = makeTexture(*dev, targetDesc());
    std::string expected;
    uint32_t errors = 0;
    ICommandList& cmd = dev->beginFrame();
    beginPass(cmd, rt, 16, 16);
    SUBCASE("a group for 16 bytes with a pipeline that reads 512") {
        cmd.setPipeline(largeCb);
        cmd.setBindGroup(0, smallGroup);
        expected = "bind group space 0 layout does not match pipeline (Frame is 16 bytes in the group, 512 in the pipeline); "
                   "bind skipped";
        errors = 1;
    }
    SUBCASE("the group stays bound over the change to the larger pipeline: the draw is skipped") {
        cmd.setPipeline(smallCb);
        cmd.setBindGroup(0, smallGroup);
        cmd.draw(6, 1, 0, 0);
        cmd.setPipeline(largeCb);
        cmd.draw(6, 1, 0, 0);
        expected = "bind group space 0: no group that matches the pipeline is bound; draw skipped";
        errors = 1;
    }
    SUBCASE("a group for 512 bytes with a pipeline that reads 16") {
        cmd.setPipeline(smallCb);
        cmd.setBindGroup(0, largeGroup);
        cmd.draw(6, 1, 0, 0);
    }
    cmd.endRenderPass();
    auto r = dev->submitAndWait();
    CHECK(dev->validationErrorCount() == errors);
    CHECK(r.has_value() == (errors == 0));
    if (!r) {
        CHECK(r.error().exitCode == 4);
        CHECK_MESSAGE(r.error().message.find(expected) != std::string::npos, r.error().message);
    }
    checkTeardown(dev);
}

TEST_CASE("a vertex shader that declares inputs it does not read makes a pipeline without messages") {
    // shadow.VSMain declares NORMAL and TANGENT (VSInput) and reads neither without a morph / skin axis. The DXIL input
    // signature keeps them, the reflection does not list them.
    auto dev = makeDevice();
    GraphicsPipelineDesc pd;
    pd.vs = makeShader(*dev, eng::rhi::test::shaderLibDir(), "shadow", "VSMain", "T2_SKIN0_MORPH0_INST0");
    pd.ps = makeShader(*dev, eng::rhi::test::shaderLibDir(), "shadow", "PSMain", "T2_SKIN0_MORPH0_INST0");
    pd.vertexLayout.buffers = {{48, false}};
    pd.vertexLayout.attributes = {{"POSITION", Format::RGB32_FLOAT, 0, 0},
                                  {"TEXCOORD0", Format::RG32_FLOAT, 0, 12},
                                  {"TEXCOORD1", Format::RG32_FLOAT, 0, 20},
                                  {"COLOR0", Format::RGBA32_FLOAT, 0, 28}};
    SUBCASE("the layout has no attribute for them") {
        dev->destroy(makePipeline(*dev, pd));
    }
    SUBCASE("the layout has them") {
        pd.vertexLayout.buffers = {{48, false}, {28, false}};
        pd.vertexLayout.attributes.push_back({"NORMAL", Format::RGB32_FLOAT, 1, 0});
        pd.vertexLayout.attributes.push_back({"TANGENT", Format::RGBA32_FLOAT, 1, 12});
        dev->destroy(makePipeline(*dev, pd));
    }
    dev->destroy(pd.vs);
    dev->destroy(pd.ps);
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("pipeline and bind group usage errors are Error{2}") {
    auto dev = makeDevice();
    GraphicsPipelineDesc pd;
    pd.vs = makeShader(*dev, eng::rhi::test::shaderLibDir(), "textured", "VSMain");
    pd.ps = makeShader(*dev, eng::rhi::test::shaderLibDir(), "textured", "PSMain");
    pd.colorFormats = {Format::RGBA8_UNORM};
    pd.vertexLayout.buffers = {{20, false}};
    pd.vertexLayout.attributes = {{"POSITION", Format::RGB32_FLOAT, 0, 0}};
    auto missing = dev->createGraphicsPipeline(pd);
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().exitCode == 2);
    CHECK(missing.error().message == "d3d12: vertex layout has no attribute for VS input TEXCOORD0");
    pd.vertexLayout.attributes.push_back({"TEXCOORD0", Format::RG32_FLOAT, 1, 12});
    auto slot = dev->createGraphicsPipeline(pd);
    REQUIRE_FALSE(slot.has_value());
    CHECK(slot.error().exitCode == 2);
    CHECK(slot.error().message == "d3d12: attribute TEXCOORD0 uses vertex buffer 1, layout has 1");
    std::swap(pd.vs, pd.ps);
    CHECK(dev->createGraphicsPipeline(pd).error().exitCode == 2);

    const PipelineHandle pipe = testPipeline(*dev, "root_args", "VSLeft");
    BindGroupDesc g;
    g.pipeline = pipe;
    g.entries = {{"Frame", BufferBinding{uniformBuffer(*dev, 512), 100, 16}}};
    CHECK(dev->createBindGroup(g).error().message ==
          "bind group space 0 entry Frame: offset 100 not aligned to 256 or past the buffer");
    BufferDesc storage;
    storage.size = 256;
    storage.usage = BufferUsage::Storage;
    g.entries = {{"Frame", BufferBinding{*dev->createBuffer(storage)}}};
    CHECK(dev->createBindGroup(g).error().message ==
          "bind group space 0 entry Frame: invalid buffer or buffer without uniform buffer usage");
    // The pbr Object cbuffer has 176 bytes; a root CBV would read past a buffer that ends before.
    const PipelineHandle lit = pbrPipeline(*dev, "T2_SKIN0_MORPH0_UNLIT0_LAYER0_TRANS0_INST0");
    BindGroupDesc m;
    m.pipeline = lit;
    m.space = 3;
    m.entries = {{"Object", BufferBinding{uniformBuffer(*dev, 176)}}};
    CHECK(dev->createBindGroup(m).has_value());
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("a dynamic buffer updated in 300 frames: each frame reads its own value") {
    auto dev = makeDevice();
    const PipelineHandle pipe = testPipeline(*dev, "root_args", "VSLeft");
    const BufferHandle cb = uniformBuffer(*dev, 16, {}, true);
    const BindGroupHandle group = makeGroup(*dev, pipe, 0, {{"Frame", BufferBinding{cb}}}); // one group for all frames
    TextureDesc td = targetDesc();
    td.width = 20;
    td.height = 15;
    const TextureHandle rt = makeTexture(*dev, td);
    for (int i = 0; i < 300; ++i) {
        ICommandList& cmd = dev->beginFrame();
        const std::array<float, 4> v{float(i % 256) / 255.0f, float(i / 256) / 255.0f, 1.0f, 1.0f};
        REQUIRE(dev->updateBuffer(cb, std::as_bytes(std::span(v))).has_value());
        beginPass(cmd, rt, 20, 15, i == 0 ? LoadOp::Clear : LoadOp::Load);
        cmd.setViewport({float(i % 20), float(i / 20), 2.0f, 1.0f, 0.0f, 1.0f}); // the left half: pixel i
        cmd.setPipeline(pipe);
        cmd.setBindGroup(0, group);
        cmd.draw(6, 1, 0, 0);
        cmd.endRenderPass();
        REQUIRE(dev->submitAndWait().has_value());
    }
    const Image img = readImage(*dev, rt);
    int wrong = 0;
    for (int i = 0; i < 300; ++i) {
        wrong += pixel(img, uint32_t(i % 20), uint32_t(i / 20)) != std::array<int, 3>{i % 256, i / 256, 255};
    }
    CHECK(wrong == 0);
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("generateMips: every face of an sRGB cube in linear light; the caller's pipeline, groups and viewport stay") {
    auto dev = makeDevice();
    TextureDesc td;
    td.width = td.height = 2;
    td.mipLevels = 2;
    td.arrayLayers = 6;
    td.cube = true;
    td.format = Format::RGBA8_SRGB;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::GenerateMips | TextureUsage::CopySrc;
    std::vector<std::vector<uint8_t>> data;
    for (uint32_t face = 0; face < 6; ++face) {
        std::vector<uint8_t> top(16, uint8_t(0));
        for (int c = 0; c < 4; ++c) {
            top[4 + c] = top[8 + c] = 255; // half black, half white: linear 0.5 = sRGB 188
        }
        top[0] = top[4] = top[8] = top[12] = uint8_t(20 * face); // red: constant per face
        data.push_back(std::move(top));
        data.emplace_back(4, uint8_t(0));
    }
    std::vector<SubresourceData> init;
    for (const auto& d : data) {
        init.push_back({std::as_bytes(std::span(d)), 0});
    }
    const TextureHandle cube = makeTexture(*dev, td, init);
    const PipelineHandle pipe = testPipeline(*dev, "root_args", "VSLeft");
    const BindGroupHandle frame =
        makeGroup(*dev, pipe, 0, {{"Frame", BufferBinding{uniformBuffer(*dev, 16, {0.0f, 1.0f, 0.0f, 1.0f})}}});
    const TextureHandle rt = makeTexture(*dev, targetDesc());
    ICommandList& cmd = dev->beginFrame();
    beginPass(cmd, rt, 16, 16);
    cmd.setPipeline(pipe);
    cmd.setBindGroup(0, frame);
    cmd.endRenderPass();
    cmd.generateMips(cube);
    RenderPassDesc rp;
    rp.colors.push_back({rt, LoadOp::Load, StoreOp::Store, {}});
    cmd.beginRenderPass(rp);
    cmd.draw(6, 1, 0, 0);
    cmd.endRenderPass();
    checkClean(*dev);
    for (uint32_t face = 0; face < 6; ++face) {
        CAPTURE(face);
        auto r = dev->readbackSubresource(cube, 1, face);
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        CHECK(std::abs(std::to_integer<int>((*r)[0]) - int(20 * face)) <= 1);
        CHECK(std::abs(std::to_integer<int>((*r)[1]) - 188) <= 1);
        CHECK(std::abs(std::to_integer<int>((*r)[3]) - 128) <= 1); // alpha is linear
    }
    const Image img = readImage(*dev, rt);
    CHECK((pixel(img, 4, 8) == std::array<int, 3>{0, 255, 0}));
    CHECK((pixel(img, 12, 8) == std::array<int, 3>{0, 0, 0}));
    dev->destroy(cube);
    checkClean(*dev);
    checkTeardown(dev);
}

} // TEST_SUITE

TEST_SUITE("rhi.d3d12.core") {

TEST_CASE("caps: tier 2, FL 12_x, native handles") {
    auto dev = makeDevice();
    const DeviceCaps& c = dev->caps();
    MESSAGE(capsToJson(c, ""));
    CHECK((c.backend == Backend::D3D12));
    CHECK(c.tier == 2);
    CHECK((c.apiVersion == "12_0" || c.apiVersion == "12_1" || c.apiVersion == "12_2"));
    CHECK(c.software == currentBackend().desc.warp);
    CHECK(c.maxTexture2D == 16384);
    CHECK(c.maxCubeSize == 16384);
    CHECK(c.maxColorAttachments == 8);
    CHECK(c.maxVertexAttributes == 32);
    CHECK(c.maxUniformBufferBytes == 65536);
    CHECK(c.maxSamplerAnisotropy == 16);
    CHECK(c.maxBindingsPerStage.cbuffer >= 14);
    CHECK(c.maxBindingsPerStage.texture >= 128);
    CHECK(c.maxBindingsPerStage.sampler >= 16);
    CHECK(c.maxBindingsPerStage.storage >= 64);
    CHECK(c.format(Format::RGBA8_UNORM).mipGen);
    CHECK_FALSE(c.format(Format::D32_FLOAT).mipGen);
    CHECK(c.format(Format::D32_FLOAT).depth);
    CHECK(c.bc);
    CHECK(c.bc6h7);
    const NativeHandles h = dev->nativeHandles();
    CHECK((h.backend == Backend::D3D12));
    CHECK(h.d3d12Device != nullptr);
    CHECK(h.d3d12Queue != nullptr);
    CHECK(h.d3d11Device == nullptr);
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("clear and readback") {
    auto dev = makeDevice();
    const TextureHandle t = makeTexture(*dev, targetDesc());
    ICommandList& cmd = dev->beginFrame();
    const TextureBarrier toRt{t, ResourceState::Undefined, ResourceState::RenderTarget};
    cmd.barrier({&toRt, 1});
    clearPass(cmd, t, {0.25f, 0.5f, 0.75f, 1.0f});
    checkClean(*dev);
    auto img = dev->readback(t);
    REQUIRE_MESSAGE(img.has_value(), (img ? std::string() : img.error().message));
    REQUIRE(img->rgba8.size() == 16u * 16u * 4u);
    const int want[4] = {64, 128, 191, 255};
    int worst = 0;
    for (size_t i = 0; i < img->rgba8.size(); ++i) {
        worst = std::max(worst, std::abs(int(img->rgba8[i]) - want[i % 4]));
    }
    CHECK(worst <= 1);
    CHECK(dev->validationErrorCount() == 0);
    checkTeardown(dev);
}

TEST_CASE("clears with different colours give no message (plan F7 D7)") {
    auto dev = makeDevice();
    const TextureHandle t = makeTexture(*dev, targetDesc());
    TextureDesc dd = targetDesc();
    dd.format = Format::D32_FLOAT;
    dd.usage = TextureUsage::DepthStencil;
    const TextureHandle depth = makeTexture(*dev, dd);
    ICommandList& cmd = dev->beginFrame();
    const TextureBarrier b[2] = {{t, ResourceState::Undefined, ResourceState::RenderTarget},
                                 {depth, ResourceState::Undefined, ResourceState::DepthWrite}};
    cmd.barrier(b);
    clearPass(cmd, t, {1.0f, 0.0f, 0.0f, 1.0f});
    clearPass(cmd, t, {0.0f, 1.0f, 0.0f, 0.5f});
    RenderPassDesc rp;
    rp.depth.texture = depth;
    rp.depth.clearDepth = 0.25f;
    cmd.beginRenderPass(rp);
    cmd.endRenderPass();
    checkClean(*dev);
    auto img = dev->readback(t);
    REQUIRE(img.has_value());
    CHECK(img->rgba8[0] == 0);
    CHECK(img->rgba8[1] == 255);
    checkTeardown(dev);
}

TEST_CASE("upload and readbackSubresource: row pitch, mips, cube, block formats") {
    auto dev = makeDevice();
    TextureDesc d;
    d.usage = TextureUsage::Sampled | TextureUsage::CopySrc | TextureUsage::CopyDst;
    d.width = 7;
    d.height = 5; // 28-byte rows, below the 256-byte copy pitch
    checkRoundTrip(*dev, d);
    d.format = Format::RGBA16_FLOAT;
    d.width = d.height = 8;
    d.mipLevels = 3;
    checkRoundTrip(*dev, d);
    d.format = Format::RGBA8_UNORM;
    d.mipLevels = 2;
    d.arrayLayers = 6;
    d.cube = true;
    checkRoundTrip(*dev, d);
    TextureDesc bc;
    bc.width = bc.height = 4;
    bc.format = Format::BC7_UNORM;
    bc.usage = TextureUsage::Sampled | TextureUsage::CopyDst;
    const auto block = pattern(bc);
    REQUIRE(block[0].size() == 16);
    const auto init = asInit(block);
    (void)makeTexture(*dev, bc, init);
    // A caller's padded rows.
    TextureDesc p;
    p.width = 2;
    p.height = 2;
    p.usage = TextureUsage::Sampled | TextureUsage::CopySrc;
    std::vector<std::byte> padded(12 + 8, std::byte{0xEE});
    for (size_t i = 0; i < 8; ++i) {
        padded[i] = static_cast<std::byte>(i);
        padded[12 + i] = static_cast<std::byte>(100 + i);
    }
    const SubresourceData one{padded, 12};
    const TextureHandle pt = makeTexture(*dev, p, {&one, 1});
    auto r = dev->readbackSubresource(pt, 0, 0);
    REQUIRE(r.has_value());
    REQUIRE(r->size() == 16);
    CHECK((*r)[7] == std::byte{7});
    CHECK((*r)[8] == std::byte{100});
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("ColorAttachment mip / layer changes only that subresource of a cube") {
    auto dev = makeDevice();
    TextureDesc d;
    d.width = d.height = 8;
    d.mipLevels = 2;
    d.arrayLayers = 6;
    d.cube = true;
    d.usage = TextureUsage::Sampled | TextureUsage::RenderTarget | TextureUsage::CopySrc | TextureUsage::CopyDst;
    const auto data = pattern(d);
    const auto init = asInit(data);
    const TextureHandle t = makeTexture(*dev, d, init);
    ICommandList& cmd = dev->beginFrame();
    const TextureBarrier toRt{t, ResourceState::ShaderRead, ResourceState::RenderTarget};
    cmd.barrier({&toRt, 1});
    clearPass(cmd, t, {1.0f, 1.0f, 1.0f, 1.0f}, 1, 3);
    const TextureBarrier toRead{t, ResourceState::RenderTarget, ResourceState::ShaderRead};
    cmd.barrier({&toRead, 1});
    checkClean(*dev);
    for (uint32_t layer = 0; layer < 6; ++layer) {
        for (uint32_t mip = 0; mip < 2; ++mip) {
            CAPTURE(layer);
            CAPTURE(mip);
            auto r = dev->readbackSubresource(t, mip, layer);
            REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
            const auto& before = data[size_t(layer) * 2 + mip];
            CHECK((*r == (mip == 1 && layer == 3 ? std::vector<std::byte>(before.size(), std::byte{255}) : before)));
        }
    }
    checkTeardown(dev);
}

TEST_CASE("the tracker knows the real state: a wrong `before` keeps the contents, repeated barriers are free") {
    auto dev = makeDevice();
    TextureDesc d;
    d.width = d.height = 4;
    d.usage = TextureUsage::Sampled | TextureUsage::CopySrc;
    const auto data = pattern(d);
    const auto init = asInit(data);
    const TextureHandle t = makeTexture(*dev, d, init);
    ICommandList& cmd = dev->beginFrame();
    const TextureBarrier b[3] = {{t, ResourceState::Undefined, ResourceState::CopySrc},
                                 {t, ResourceState::Undefined, ResourceState::CopySrc},
                                 {t, ResourceState::RenderTarget, ResourceState::ShaderRead}};
    cmd.barrier(b);
    checkClean(*dev);
    auto r = dev->readbackSubresource(t, 0, 0);
    REQUIRE(r.has_value());
    CHECK((*r == data[0]));
    // Depth: written, then sampled, then written again; both depth formats.
    for (const Format f : {Format::D32_FLOAT, Format::D24_UNORM_S8_UINT}) {
        CAPTURE(toString(f));
        TextureDesc dd;
        dd.width = dd.height = 32;
        dd.format = f;
        dd.usage = TextureUsage::DepthStencil | TextureUsage::Sampled;
        const TextureHandle depth = makeTexture(*dev, dd);
        ICommandList& c2 = dev->beginFrame();
        for (int pass = 0; pass < 2; ++pass) {
            const TextureBarrier w{depth, ResourceState::Undefined, ResourceState::DepthWrite};
            c2.barrier({&w, 1});
            RenderPassDesc rp;
            rp.depth.texture = depth;
            rp.depth.load = pass == 0 ? LoadOp::Clear : LoadOp::DontCare;
            c2.beginRenderPass(rp);
            c2.endRenderPass();
            const TextureBarrier s{depth, ResourceState::DepthWrite, ResourceState::ShaderRead};
            c2.barrier({&s, 1});
        }
        checkClean(*dev);
    }
    checkTeardown(dev);
}

TEST_CASE("200 create / destroy pairs inside open frames leave no live object") {
    auto dev = makeDevice();
    TextureDesc d;
    d.width = d.height = 32;
    d.usage = TextureUsage::Sampled | TextureUsage::RenderTarget | TextureUsage::CopySrc;
    const auto data = pattern(d);
    const auto init = asInit(data);
    BufferDesc bd;
    bd.size = 1000;
    bd.usage = BufferUsage::Uniform;
    const std::vector<std::byte> bytes(1000, std::byte{5});
    for (int i = 0; i < 200; ++i) {
        ICommandList& cmd = dev->beginFrame();
        const TextureHandle t = makeTexture(*dev, d, init);
        bd.dynamic = i % 2 == 0;
        auto b = dev->createBuffer(bd, bytes);
        REQUIRE(b.has_value());
        const TextureBarrier toRt{t, ResourceState::ShaderRead, ResourceState::RenderTarget};
        cmd.barrier({&toRt, 1});
        clearPass(cmd, t, {0.0f, 0.0f, 1.0f, 1.0f}); // the open frame uses the texture it then destroys
        dev->destroy(t);
        dev->destroy(*b);
        if (i % 3 != 0) {
            auto r = dev->submitAndWait();
            REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        } else {
            checkClean(*dev);
        }
    }
    // Uploads that no frame ever submits.
    (void)makeTexture(*dev, d, init);
    CHECK(dev->validationErrorCount() == 0);
    checkTeardown(dev);
}

TEST_CASE("the staging memory of finished uploads is released") {
    auto dev = makeDevice();
    TextureDesc d;
    d.width = d.height = 64;
    d.usage = TextureUsage::Sampled;
    const auto data = pattern(d);
    const auto init = asInit(data);
    (void)makeTexture(*dev, d, init);
    CHECK(d3d12::stagingAllocations(*dev) == 1);
    checkClean(*dev); // waits for the GPU
    (void)dev->beginFrame();
    CHECK(d3d12::stagingAllocations(*dev) == 0);
    (void)makeTexture(*dev, d, init); // the batch's command allocator is reused
    checkClean(*dev);
    (void)dev->beginFrame();
    CHECK(d3d12::stagingAllocations(*dev) == 0);
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("the live-object report sees an object that outlives the device") {
    auto dev = makeDevice();
    auto* native = static_cast<ID3D12Device*>(dev->nativeHandles().d3d12Device);
    ComPtr<ID3D12Fence> leaked;
    REQUIRE(SUCCEEDED(native->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&leaked))));
    dev.reset();
    const d3d12::TeardownReport r = d3d12::lastTeardown();
    CHECK(r.liveObjects == 1);
    CHECK(r.first.find("ID3D12Fence") != std::string::npos);
}

TEST_CASE("allocTransient: 256-byte aligned ranges; a full frame ring gives a null binding") {
    auto dev = makeDevice();
    CHECK_FALSE(dev->allocTransient(16, 16).buffer);
    (void)dev->beginFrame();
    const BufferBinding a = dev->allocTransient(100, 16);
    const BufferBinding b = dev->allocTransient(3u << 20, 16);
    REQUIRE(a.cpu != nullptr);
    REQUIRE(b.cpu != nullptr);
    CHECK(b.offset == 256);
    std::memset(b.cpu, 1, 3u << 20);
    const BufferBinding full = dev->allocTransient(2u << 20, 16);
    CHECK_FALSE(full.buffer);
    CHECK(full.cpu == nullptr);
    checkClean(*dev);
    (void)dev->beginFrame();
    CHECK(dev->allocTransient(4u << 20, 16).cpu != nullptr); // the next frame has a fresh ring
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("usage errors are Error{2} and leave the device usable") {
    auto dev = makeDevice();
    const TextureHandle never = makeTexture(*dev, targetDesc());
    auto r = dev->readback(never);
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 2);
    CHECK(r.error().message == "d3d12: readback of a texture that was never written");
    TextureDesc bc;
    bc.width = 6;
    bc.height = 4;
    bc.format = Format::BC7_UNORM;
    CHECK(dev->createTexture(bc).error().exitCode == 2);
    TextureDesc etc;
    etc.format = Format::ETC2_RGBA8_UNORM;
    CHECK(dev->createTexture(etc).error().exitCode == 2);
    CHECK(dev->createBuffer(BufferDesc{}).error().exitCode == 2);
    CHECK(dev->updateBuffer(BufferHandle{12345}, {}).error().exitCode == 2);
    const std::byte few[4] = {};
    const SubresourceData sd{few, 0};
    TextureDesc rgba;
    rgba.width = rgba.height = 2;
    CHECK(dev->createTexture(rgba, {&sd, 1}).error().exitCode == 2);
    checkClean(*dev);
    checkTeardown(dev);
}

TEST_CASE("a native barrier misuse reaches the validation hook: exit 4 with the message") {
    auto dev = makeDevice();
    const NativeHandles h = dev->nativeHandles();
    auto* native = static_cast<ID3D12Device*>(h.d3d12Device);
    auto* queue = static_cast<ID3D12CommandQueue*>(h.d3d12Queue);
    {
        // A render target cleared while it is in COPY_SOURCE.
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        rd.Width = rd.Height = 16;
        rd.DepthOrArraySize = rd.MipLevels = 1;
        rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        rd.SampleDesc.Count = 1;
        rd.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        ComPtr<ID3D12Resource> tex;
        REQUIRE(SUCCEEDED(native->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COPY_SOURCE,
                                                          nullptr, IID_PPV_ARGS(&tex))));
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        hd.NumDescriptors = 1;
        ComPtr<ID3D12DescriptorHeap> heap;
        REQUIRE(SUCCEEDED(native->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap))));
        native->CreateRenderTargetView(tex.Get(), nullptr, heap->GetCPUDescriptorHandleForHeapStart());
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> list;
        ComPtr<ID3D12Fence> fence;
        REQUIRE(SUCCEEDED(native->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&alloc))));
        REQUIRE(SUCCEEDED(native->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr,
                                                    IID_PPV_ARGS(&list))));
        REQUIRE(SUCCEEDED(native->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
        const float red[4] = {1, 0, 0, 1};
        list->ClearRenderTargetView(heap->GetCPUDescriptorHandleForHeapStart(), red, 0, nullptr);
        (void)list->Close();
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        REQUIRE(SUCCEEDED(queue->Signal(fence.Get(), 1)));
        REQUIRE(SUCCEEDED(fence->SetEventOnCompletion(1, nullptr))); // blocks until the GPU is done
    }
    auto r = dev->submitAndWait();
    REQUIRE_FALSE(r.has_value());
    CAPTURE(r.error().message);
    CHECK(r.error().exitCode == 4);
    CHECK(r.error().message.find("RENDER_TARGET") != std::string::npos);
    CHECK(r.error().message.find("COPY_SOURCE") != std::string::npos);
    CHECK(dev->validationErrorCount() >= 1);
    checkTeardown(dev);
}

TEST_CASE("validation settings are process-wide: a second device with other settings is Error{2}") {
    DeviceDesc other = currentBackend().desc;
    REQUIRE(other.validation);
    REQUIRE(other.gpuValidation);
    {
        auto first = makeDevice();
        auto same = createDevice(currentBackend().desc);
        CHECK(same.has_value());
        other.gpuValidation = false;
        auto r = createDevice(other);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
        CHECK(r.error().message.find("two devices with different validation settings cannot coexist") != std::string::npos);
        checkClean(*first);
    }
    // With no live device the settings may change, off and on again.
    for (const auto& [validation, gbv] : {std::pair{true, false}, std::pair{false, false}, std::pair{true, true}}) {
        CAPTURE(validation);
        CAPTURE(gbv);
        other.validation = validation;
        other.gpuValidation = gbv;
        auto dev = createDevice(other);
        REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
        checkClean(**dev);
    }
}

TEST_CASE("adapter selection errors") {
    DeviceDesc d = currentBackend().desc;
    d.warp = true;
    d.adapterIndex = 0;
    auto both = createDevice(d);
    REQUIRE_FALSE(both.has_value());
    CHECK(both.error().exitCode == 2);
    CHECK(both.error().message == "d3d12: --adapter and --warp are exclusive");
    d.warp = false;
    d.adapterIndex = 999;
    auto range = createDevice(d);
    REQUIRE_FALSE(range.has_value());
    CHECK(range.error().exitCode == 2);
}

} // TEST_SUITE

TEST_SUITE("rhi.d3d12.removed") {

// Review Focus 3. between: RemoveDevice() between two frames, else inside an open one.
void removeDevice(bool between) {
    // Two bounds (plan F7 Task 2, answered question): the calls after RemoveDevice() < 2 s in total (measured: at most
    // 4 ms), and RemoveDevice() to the end of the teardown < 30 s, which catches a hang; the driver's final ID3D12Device
    // release alone was seen to take 6.7 s, also for a device that was never removed. The time before the removal is
    // printed only (the ctest TIMEOUT covers it).
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto dev = makeDevice();
    const TextureHandle t = makeTexture(*dev, targetDesc());
    ComPtr<ID3D12Device5> device5;
    REQUIRE(SUCCEEDED(static_cast<ID3D12Device*>(dev->nativeHandles().d3d12Device)->QueryInterface(IID_PPV_ARGS(&device5))));
    const auto recordFrame = [&](ICommandList& cmd) {
        const TextureBarrier toRt{t, ResourceState::Undefined, ResourceState::RenderTarget};
        cmd.barrier({&toRt, 1});
        clearPass(cmd, t, {1.0f, 0.0f, 0.0f, 1.0f});
    };
    recordFrame(dev->beginFrame());
    REQUIRE(dev->submitAndWait().has_value());
    if (!between) {
        recordFrame(dev->beginFrame());
    }
    const auto removedAt = Clock::now();
    device5->RemoveDevice();
    if (between) {
        recordFrame(dev->beginFrame());
    }
    device5.Reset();
    auto r = dev->submitAndWait();
    REQUIRE_FALSE(r.has_value());
    CAPTURE(r.error().message);
    CHECK(r.error().exitCode == 5);
    CHECK(r.error().message.rfind("d3d12: device removed (HRESULT 0x887A", 0) == 0);
    // Every later call says the same.
    BufferDesc bd;
    bd.size = 16;
    bd.usage = BufferUsage::Uniform;
    CHECK(dev->createBuffer(bd).error().exitCode == 5);
    CHECK(dev->createTexture(targetDesc()).error().exitCode == 5);
    CHECK(dev->createSampler({}).error().exitCode == 5);
    CHECK(dev->readback(t).error().exitCode == 5);
    CHECK(dev->readbackSubresource(t, 0, 0).error().exitCode == 5);
    CHECK(dev->submitAndWait().error().exitCode == 5);
    CHECK(dev->submitAndWait().error().message == r.error().message);
    CHECK(dev->validationErrorCount() == 0); // messages caused by the removal do not count
    const auto callsDone = Clock::now();
    checkTeardown(dev);
    const auto end = Clock::now();
    const auto seconds = [](auto from, auto to) { return std::chrono::duration<double>(to - from).count(); };
    MESSAGE("before the removal ", seconds(start, removedAt), " s, calls after it ", seconds(removedAt, callsDone),
            " s, teardown ", seconds(callsDone, end), " s");
    CHECK(seconds(removedAt, callsDone) < 2.0);
    CHECK(seconds(removedAt, end) < 30.0);
}

TEST_CASE("RemoveDevice between two frames: exit 5, teardown returns (Review Focus 3)") {
    removeDevice(true);
}

TEST_CASE("RemoveDevice inside an open frame: exit 5, teardown returns") {
    removeDevice(false);
}

} // TEST_SUITE
#endif
