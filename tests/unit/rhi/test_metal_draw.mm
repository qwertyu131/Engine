// Metal backend (plan F13 Task 6): what the shared suite rhi.device does not cover of pipelines, bind groups, draws,
// dispatches and mips. Suites rhi.metal (ctest unit.rhi.metal) and rhi.metal.points (a process of its own).
#include "RhiTestEnv.h"

#include <doctest/doctest.h>

#import <QuartzCore/CAMetalLayer.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace eng;
using namespace eng::rhi;
using namespace eng::rhi::test;

namespace {

constexpr uint32_t kSize = 8;

template <class T>
T must(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}
void must(Result<void> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
}

std::unique_ptr<IDevice> device() {
    return must(createDevice(currentBackend().desc));
}

ShaderBlob blobOf(const char* shader, const char* entry, bool rhiTestShader = true) {
    const std::filesystem::path dir = rhiTestShader ? pathFromUtf8(ENG_TEST_RHI_SHADER_DIR) : shaderLibDir();
    return must(ShaderLibrary::load(dir, shader, entry, Backend::Metal, "default"));
}

GraphicsPipelineDesc pipelineDesc(IDevice& d, const ShaderBlob& vs, const ShaderBlob& ps) {
    GraphicsPipelineDesc pd;
    pd.vs = must(d.createShader(vs));
    pd.ps = must(d.createShader(ps));
    pd.colorFormats = {Format::RGBA8_UNORM};
    return pd;
}

// dynamic_buffer.hlsl: POSITION in the vertex buffer 0; space3 has the cbuffer Params (x: red) and the storage buffer
// storageValues ([0].x: green).
GraphicsPipelineDesc positionPipeline(IDevice& d) {
    GraphicsPipelineDesc pd = pipelineDesc(d, blobOf("dynamic_buffer", "VSMain"), blobOf("dynamic_buffer", "PSMain"));
    pd.vertexLayout.buffers = {{8, false}};
    pd.vertexLayout.attributes = {{"POSITION", Format::RG32_FLOAT, 0, 0}};
    return pd;
}

TextureHandle target(IDevice& d, TextureUsage more = TextureUsage::None, uint32_t mips = 1) {
    TextureDesc td;
    td.width = td.height = kSize;
    td.mipLevels = mips;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc | more;
    return must(d.createTexture(td));
}

template <class T, size_t N>
BufferHandle buffer(IDevice& d, BufferUsage usage, const std::array<T, N>& values) {
    BufferDesc bd;
    bd.size = sizeof(values);
    bd.usage = usage;
    return must(d.createBuffer(bd, std::as_bytes(std::span(values))));
}

BufferBinding whole(BufferHandle b) {
    BufferBinding bb;
    bb.buffer = b;
    return bb;
}

BindGroupHandle group(IDevice& d, PipelineHandle p, uint32_t space, std::vector<BindGroupEntry> entries) {
    BindGroupDesc g;
    g.pipeline = p;
    g.space = space;
    g.entries = std::move(entries);
    return must(d.createBindGroup(g));
}

void beginPass(ICommandList& cmd, TextureHandle t) {
    RenderPassDesc rp;
    rp.colors.push_back({t, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 0}});
    cmd.beginRenderPass(rp);
}

using Pixel = std::array<int, 4>;

Pixel pixel(const Image& img, uint32_t x, uint32_t y) {
    const uint8_t* p = &img.rgba8[(size_t(y) * img.width + x) * 4];
    return {p[0], p[1], p[2], p[3]};
}

// Two triangles over x in [l, r], the full height.
std::array<float, 12> quad(float l, float r) {
    return {l, -1.0f, r, -1.0f, l, 1.0f, l, 1.0f, r, -1.0f, r, 1.0f};
}

} // namespace

TEST_SUITE("rhi.metal") {

TEST_CASE("metal: resources reaching the vertex buffer slots are refused") {
    auto dev = device();
    IDevice& d = *dev;
    const auto create = [&](uint32_t mslIndex, uint32_t vertexBuffers, bool pixelStage = false) {
        ShaderBlob vs = blobOf("dynamic_buffer", "VSMain"), ps = blobOf("stage_index", "PSMain");
        ShaderReflection& r = (pixelStage ? ps : vs).reflection;
        r.resources[0].mslIndex = mslIndex;
        GraphicsPipelineDesc pd = pipelineDesc(d, vs, ps);
        pd.vertexLayout.buffers.assign(vertexBuffers, {8, false});
        pd.vertexLayout.attributes = {{"POSITION", Format::RG32_FLOAT, 0, 0}};
        return d.createGraphicsPipeline(pd);
    };
    auto one = create(30, 1); // vertex buffer 0 has slot 30
    REQUIRE_FALSE(one.has_value());
    CHECK(one.error().exitCode == 2);
    CHECK(one.error().message == "metal: the vertex shader's Params has buffer index 30; 1 vertex buffer(s) use the slots from "
                                 "30 on");
    auto three = create(28, 3);
    REQUIRE_FALSE(three.has_value());
    CHECK(three.error().exitCode == 2);
    CHECK(three.error().message == "metal: the vertex shader's Params has buffer index 28; 3 vertex buffer(s) use the slots "
                                   "from 28 on");
    // Every stage has 31 buffer slots, and vertex buffers take some of the vertex stage only.
    auto outside = create(31, 1, true);
    REQUIRE_FALSE(outside.has_value());
    CHECK(outside.error().exitCode == 2);
    CHECK(dev->validationErrorCount() == 0);
}

TEST_CASE("metal: VS and FS with different mslIndex for one buffer read the same value") {
    auto dev = device();
    IDevice& d = *dev;
    const ShaderBlob vs = blobOf("stage_index", "VSMain"), ps = blobOf("stage_index", "PSMain");
    const auto indexOf = [](const ShaderBlob& b, const char* name) {
        for (const ReflectedResource& r : b.reflection.resources) {
            if (r.name == name) {
                return int(r.mslIndex);
            }
        }
        return -1;
    };
    CHECK(indexOf(vs, "Shared") == 0);
    CHECK(indexOf(ps, "Shared") == 1);
    CHECK(indexOf(ps, "First") == 0);
    const PipelineHandle p = must(d.createGraphicsPipeline(pipelineDesc(d, vs, ps)));
    const TextureHandle t = target(d);
    const BufferHandle first = buffer(d, BufferUsage::Uniform, std::array<float, 4>{0.2f});
    // Two values at two offsets: the second draw changes only the offset.
    std::array<float, 68> values{};
    values[0] = 0.4f;
    values[64] = 0.8f;
    const BufferHandle shared = buffer(d, BufferUsage::Uniform, values);
    const BindGroupHandle g0 = group(d, p, 0, {{"First", whole(first)}});
    const BindGroupHandle a = group(d, p, 3, {{"Shared", BufferBinding{shared, 0, 16}}});
    const BindGroupHandle b = group(d, p, 3, {{"Shared", BufferBinding{shared, 256, 16}}});
    ICommandList& cmd = d.beginFrame();
    beginPass(cmd, t);
    cmd.setPipeline(p);
    cmd.setViewport({0, 0, float(kSize), float(kSize), 0, 1});
    cmd.setBindGroup(0, g0);
    cmd.setBindGroup(3, a);
    cmd.setScissor({0, 0, kSize / 2, kSize});
    cmd.draw(3, 1, 0, 0);
    cmd.setBindGroup(3, b);
    cmd.setScissor({kSize / 2, 0, kSize / 2, kSize});
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    must(d.submitAndWait());
    const Image img = must(d.readback(t));
    CHECK((pixel(img, 1, 4) == Pixel{102, 102, 51, 255}));
    CHECK((pixel(img, 6, 4) == Pixel{204, 204, 51, 255}));
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("metal: draws without a pipeline, a bind group or a buffer are skipped and reported, exit 4") {
    auto dev = device();
    IDevice& d = *dev;
    const PipelineHandle p = must(d.createGraphicsPipeline(positionPipeline(d)));
    const TextureHandle t = target(d);
    const BufferHandle red = buffer(d, BufferUsage::Uniform, std::array<float, 4>{1.0f});
    const BufferHandle green = buffer(d, BufferUsage::Storage, std::array<float, 4>{1.0f});
    const BufferHandle vertices = buffer(d, BufferUsage::Vertex, quad(-1.0f, 1.0f));
    const BindGroupHandle g = group(d, p, 3, {{"Params", whole(red)}, {"storageValues", whole(green)}});
    std::string want;
    ICommandList& cmd = d.beginFrame();
    beginPass(cmd, t);
    SUBCASE("no pipeline") {
        want = "ERROR rhi draw without a graphics pipeline (setPipeline first); draw skipped";
        cmd.draw(6, 1, 0, 0);
    }
    SUBCASE("no bind group") {
        want = "ERROR rhi draw: bind group space 3 is not set; draw skipped";
        cmd.setPipeline(p);
        cmd.setVertexBuffer(0, vertices, 0);
        cmd.draw(6, 1, 0, 0);
    }
    SUBCASE("no vertex buffer") {
        want = "ERROR rhi draw: vertex buffer 0 is not set; draw skipped";
        cmd.setPipeline(p);
        cmd.setBindGroup(3, g);
        cmd.draw(6, 1, 0, 0);
    }
    SUBCASE("a vertex buffer with an offset at its end") {
        want = "ERROR rhi draw: the offset 48 of vertex buffer 0 is not inside the buffer of 48 bytes; draw skipped";
        cmd.setPipeline(p);
        cmd.setBindGroup(3, g);
        cmd.setVertexBuffer(0, vertices, 48);
        cmd.draw(6, 1, 0, 0);
    }
    SUBCASE("no index buffer") {
        want = "ERROR rhi drawIndexed without an index buffer; draw skipped";
        cmd.setPipeline(p);
        cmd.setBindGroup(3, g);
        cmd.setVertexBuffer(0, vertices, 0);
        cmd.drawIndexed(6, 1, 0, 0, 0);
    }
    SUBCASE("a pipeline for another colour format") {
        want = "ERROR rhi draw: the pipeline's attachment formats are not those of the render pass; draw skipped";
        GraphicsPipelineDesc pd = positionPipeline(d);
        pd.colorFormats = {Format::RGBA16_FLOAT};
        cmd.setPipeline(must(d.createGraphicsPipeline(pd)));
        cmd.setBindGroup(3, g);
        cmd.setVertexBuffer(0, vertices, 0);
        cmd.draw(6, 1, 0, 0);
    }
    CHECK(d.validationErrorCount() == 1);
    cmd.endRenderPass();
    auto r = d.submitAndWait();
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 4);
    CHECK_MESSAGE(r.error().message.find(want) != std::string::npos, r.error().message);
    CHECK((pixel(must(d.readback(t)), 4, 4) == Pixel{0, 0, 0, 0}));
}

TEST_CASE("metal: a scissor larger than the target is clipped, an empty one draws nothing, both without an error") {
    auto dev = device();
    IDevice& d = *dev;
    const PipelineHandle p = must(d.createGraphicsPipeline(positionPipeline(d)));
    const BufferHandle red = buffer(d, BufferUsage::Uniform, std::array<float, 4>{1.0f});
    const BufferHandle green = buffer(d, BufferUsage::Storage, std::array<float, 4>{1.0f});
    const BufferHandle vertices = buffer(d, BufferUsage::Vertex, quad(-1.0f, 1.0f));
    const BindGroupHandle g = group(d, p, 3, {{"Params", whole(red)}, {"storageValues", whole(green)}});
    const auto draw = [&](rhi::Rect scissor) {
        const TextureHandle t = target(d);
        ICommandList& cmd = d.beginFrame();
        beginPass(cmd, t);
        cmd.setPipeline(p);
        cmd.setBindGroup(3, g);
        cmd.setVertexBuffer(0, vertices, 0);
        cmd.setScissor(scissor);
        cmd.draw(6, 1, 0, 0);
        cmd.endRenderPass();
        must(d.submitAndWait());
        const Image img = must(d.readback(t));
        return std::array{pixel(img, 0, 0)[0] != 0, pixel(img, 4, 4)[0] != 0, pixel(img, kSize - 1, kSize - 1)[0] != 0};
    };
    CHECK((draw({-3, -3, 2 * kSize, 2 * kSize}) == std::array{true, true, true}));
    CHECK((draw({4, 4, 2 * kSize, 2 * kSize}) == std::array{false, true, true}));
    CHECK((draw({4, 4, 0, 4}) == std::array{false, false, false}));
    CHECK((draw({int32_t(kSize), 0, 4, 4}) == std::array{false, false, false}));
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("metal: wrong pipelines and bind groups are Error{2} before Metal sees them") {
    auto dev = device();
    IDevice& d = *dev;
    const auto refused = [&](const GraphicsPipelineDesc& pd) {
        auto p = d.createGraphicsPipeline(pd);
        return !p.has_value() && p.error().exitCode == 2;
    };
    const GraphicsPipelineDesc good = positionPipeline(d);
    const PipelineHandle p = must(d.createGraphicsPipeline(good));
    CHECK(refused({}));
    GraphicsPipelineDesc pd = good;
    pd.vertexLayout.attributes.clear();
    CHECK(refused(pd));
    pd = good;
    pd.vertexLayout.attributes[0].buffer = 1;
    CHECK(refused(pd));
    pd = good;
    pd.vertexLayout.buffers[0].stride = 10; // Metal wants multiples of 4
    CHECK(refused(pd));
    pd = good;
    pd.vertexLayout.buffers[0].stride = 4; // the attribute has 8 bytes
    CHECK(refused(pd));
    pd = good;
    pd.vertexLayout.attributes[0].format = Format::D32_FLOAT;
    CHECK(refused(pd));
    pd = good;
    pd.colorFormats = {Format::D32_FLOAT};
    CHECK(refused(pd));
    pd = good;
    pd.colorFormats = {Format::RGBA8_UINT};
    pd.blend = {BlendState{true}};
    CHECK(refused(pd)); // no blending of integers
    pd = good;
    pd.colorFormats.assign(9, Format::R8_UNORM);
    CHECK(refused(pd));
    pd = good;
    pd.depthFormat = Format::RGBA8_UNORM;
    CHECK(refused(pd));

    ShaderBlob cs = blobOf("compute_fill", "CSFill", false);
    CHECK((cs.reflection.numthreads == std::array<uint32_t, 3>{64, 1, 1}));
    cs.reflection.numthreads = {};
    ComputePipelineDesc cd;
    cd.cs = must(d.createShader(cs));
    auto compute = d.createComputePipeline(cd);
    REQUIRE_FALSE(compute.has_value());
    CHECK(compute.error().exitCode == 2);
    CHECK(compute.error().message == "metal: the reflection of CSFill has no numthreads (compiled by an older shaderc)");

    const BufferHandle red = buffer(d, BufferUsage::Uniform, std::array<float, 68>{});
    const BufferHandle green = buffer(d, BufferUsage::Storage, std::array<float, 4>{});
    const auto bad = [&](uint32_t space, BufferBinding params, BufferBinding values) {
        BindGroupDesc g;
        g.pipeline = p;
        g.space = space;
        g.entries = {{"Params", params}, {"storageValues", values}};
        auto r = d.createBindGroup(g);
        return !r.has_value() && r.error().exitCode == 2;
    };
    CHECK_FALSE(bad(3, BufferBinding{red, 256, 16}, whole(green)));
    CHECK(bad(2, whole(red), whole(green)));                    // no resource in this space
    CHECK(bad(3, BufferBinding{red, 16, 16}, whole(green)));    // not aligned to 256
    CHECK(bad(3, BufferBinding{red, 512, 16}, whole(green)));   // past the end
    CHECK(bad(3, whole(green), whole(green)));                  // not a uniform buffer
    CHECK(bad(3, whole(red), BufferBinding{BufferHandle{}}));   // no buffer
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("metal: drawIndexed with first index, base vertex and an index buffer offset, 16 and 32 bit") {
    auto dev = device();
    IDevice& d = *dev;
    const PipelineHandle p = must(d.createGraphicsPipeline(positionPipeline(d)));
    const BufferHandle red = buffer(d, BufferUsage::Uniform, std::array<float, 4>{1.0f});
    const BufferHandle green = buffer(d, BufferUsage::Storage, std::array<float, 4>{0.6f});
    const BindGroupHandle g = group(d, p, 3, {{"Params", whole(red)}, {"storageValues", whole(green)}});
    // Vertices 0..5 cover the left half, 6..11 the right one.
    std::array<float, 24> vertices{};
    const auto left = quad(-1.0f, 0.0f), right = quad(0.0f, 1.0f);
    std::copy(left.begin(), left.end(), vertices.begin());
    std::copy(right.begin(), right.end(), vertices.begin() + 12);
    const BufferHandle vb = buffer(d, BufferUsage::Vertex, vertices);
    // Eight bytes in front; then 3 indices that a wrong first index would draw (the left half's first triangle).
    const BufferHandle ib16 = buffer(d, BufferUsage::Index, std::array<uint16_t, 14>{0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 0});
    const BufferHandle ib32 = buffer(d, BufferUsage::Index, std::array<uint32_t, 11>{0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5});
    for (const bool wide : {false, true}) {
        CAPTURE(wide);
        const TextureHandle t = target(d);
        ICommandList& cmd = d.beginFrame();
        beginPass(cmd, t);
        cmd.setPipeline(p);
        cmd.setBindGroup(3, g);
        cmd.setVertexBuffer(0, vb, 0);
        cmd.setIndexBuffer(wide ? ib32 : ib16, wide ? IndexType::Uint32 : IndexType::Uint16, 8);
        cmd.setViewport({0, 0, float(kSize), float(kSize), 0, 1});
        cmd.setScissor({0, 0, 100000, 100000}); // larger than the attachment
        cmd.drawIndexed(6, 1, 3, 6, 0);
        cmd.setScissor({-5, 2, 5, 4}); // nothing of it is inside
        cmd.drawIndexed(6, 1, 3, 0, 0);
        cmd.endRenderPass();
        must(d.submitAndWait());
        const Image img = must(d.readback(t));
        CHECK((pixel(img, 1, 4) == Pixel{0, 0, 0, 0}));
        CHECK((pixel(img, 6, 1) == Pixel{255, 153, 0, 255}));
        CHECK((pixel(img, 6, 6) == Pixel{255, 153, 0, 255}));
    }
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("metal: compute, render and blit encoders in one frame; vertex and pixel stage read what a dispatch wrote") {
    auto dev = device();
    IDevice& d = *dev;
    ComputePipelineDesc cd;
    cd.cs = must(d.createShader(blobOf("compute_fill", "CSFill", false)));
    const PipelineHandle fill = must(d.createComputePipeline(cd));
    const ShaderBlob vsValue = blobOf("buffer_view", "VSValue", false), psValue = blobOf("buffer_view", "PSValue", false);
    const PipelineHandle vertexRead = must(d.createGraphicsPipeline(pipelineDesc(d, vsValue, psValue)));
    const PipelineHandle bothRead =
        must(d.createGraphicsPipeline(pipelineDesc(d, vsValue, blobOf("buffer_view", "PSMain", false))));
    BufferDesc bd;
    bd.size = 256;
    bd.usage = BufferUsage::Storage;
    const BufferHandle b = must(d.createBuffer(bd));
    struct Draw {
        PipelineHandle pipeline;
        TextureHandle texture;
        uint32_t value;
    };
    std::vector<Draw> draws;
    for (uint32_t i = 0; i < 4; ++i) {
        draws.push_back({i % 2 ? bothRead : vertexRead, target(d, TextureUsage::Sampled | TextureUsage::GenerateMips, 3),
                         0xFF000000u | (i * 50u + 10u) | ((200u - i * 30u) << 8)});
    }
    ICommandList& cmd = d.beginFrame();
    for (const Draw& x : draws) { // the next dispatch overwrites the buffer: each draw must see its own
        const BufferBinding params = d.allocTransient(16);
        const uint32_t fillParams[4] = {64, 0, x.value, 0};
        std::memcpy(params.cpu, fillParams, sizeof(fillParams));
        const BufferBarrier write{b, BufferState::ShaderRead, BufferState::ShaderWrite};
        cmd.barrier({&write, 1});
        cmd.setPipeline(fill);
        const BindGroupHandle fg = group(d, fill, 3, {{"FillParams", params}, {"fillOutput", whole(b)}});
        cmd.setBindGroup(3, fg);
        d.destroy(fg);
        cmd.dispatch(1, 1, 1);
        const BufferBarrier read{b, BufferState::ShaderWrite, BufferState::ShaderRead};
        cmd.barrier({&read, 1});
        beginPass(cmd, x.texture);
        cmd.setPipeline(x.pipeline);
        std::vector<BindGroupEntry> entries{{"viewValues", whole(b)}};
        if (x.pipeline == bothRead) {
            const BufferBinding view = d.allocTransient(32);
            const uint32_t viewParams[8] = {kSize, kSize * kSize};
            std::memcpy(view.cpu, viewParams, sizeof(viewParams));
            entries.push_back({"ViewParams", view});
        }
        const BindGroupHandle vg = group(d, x.pipeline, 3, std::move(entries));
        cmd.setBindGroup(3, vg);
        d.destroy(vg);
        cmd.setViewport({0, 0, float(kSize), float(kSize), 0, 1});
        cmd.setScissor({0, 0, kSize, kSize});
        cmd.draw(3, 1, 0, 0);
        cmd.endRenderPass();
        cmd.generateMips(x.texture);
    }
    must(d.submitAndWait());
    for (size_t i = 0; i < draws.size(); ++i) {
        CAPTURE(i);
        for (uint32_t mip = 0; mip < 3; ++mip) {
            CAPTURE(mip);
            const std::vector<std::byte> bytes = must(d.readbackSubresource(draws[i].texture, mip, 0));
            size_t wrong = 0;
            for (size_t at = 0; at < bytes.size(); at += 4) {
                wrong += std::memcmp(&bytes[at], &draws[i].value, 4) != 0;
            }
            CHECK(wrong == 0);
        }
    }
    CHECK(d.validationErrorCount() == 0);
}

// The counterpart of the case with a Win32 window in test_compute.cpp: present() does not wait, so the next frame is
// recorded while the GPU still reads the buffer that it writes.
TEST_CASE("metal: a draw's vertex stage reads what a dispatch wrote in the same frame, 10 frames, 2 in flight") {
    auto dev = device();
    IDevice& d = *dev;
    CAMetalLayer* layer = [CAMetalLayer layer];
    SwapchainDesc sd;
    sd.nativeWindow = (__bridge void*)layer;
    sd.windowSystem = WindowSystem::MetalLayer;
    const SwapchainHandle swapchain = must(d.createSwapchain(sd)); // size 0: present() only submits
    ComputePipelineDesc cd;
    cd.cs = must(d.createShader(blobOf("compute_fill", "CSFill", false)));
    const PipelineHandle fill = must(d.createComputePipeline(cd));
    const PipelineHandle view = must(d.createGraphicsPipeline(
        pipelineDesc(d, blobOf("buffer_view", "VSValue", false), blobOf("buffer_view", "PSValue", false))));
    BufferDesc bd;
    bd.size = 256;
    bd.usage = BufferUsage::Storage;
    const BufferHandle b = must(d.createBuffer(bd));
    constexpr uint32_t kFrames = 10;
    const auto value = [](uint32_t f) { return 0xFF000000u | (f * 20u + 5u) | ((250u - f * 9u) << 8) | ((f * f) << 16); };
    std::vector<TextureHandle> targets;
    for (uint32_t f = 0; f < kFrames; ++f) {
        targets.push_back(target(d));
    }
    for (uint32_t f = 0; f < kFrames; ++f) {
        ICommandList& cmd = d.beginFrame();
        const BufferBinding params = d.allocTransient(16);
        const uint32_t fillParams[4] = {64, 0, value(f), 0};
        std::memcpy(params.cpu, fillParams, sizeof(fillParams));
        cmd.setPipeline(fill);
        const BindGroupHandle fg = group(d, fill, 3, {{"FillParams", params}, {"fillOutput", whole(b)}});
        cmd.setBindGroup(3, fg);
        d.destroy(fg);
        cmd.dispatch(1, 1, 1);
        beginPass(cmd, targets[f]);
        cmd.setPipeline(view);
        const BindGroupHandle vg = group(d, view, 3, {{"viewValues", whole(b)}});
        cmd.setBindGroup(3, vg);
        d.destroy(vg);
        cmd.setViewport({0, 0, float(kSize), float(kSize), 0, 1});
        cmd.setScissor({0, 0, kSize, kSize});
        cmd.draw(3, 1, 0, 0);
        cmd.endRenderPass();
        must(d.present(swapchain));
    }
    must(d.submitAndWait());
    for (uint32_t f = 0; f < kFrames; ++f) {
        CAPTURE(f);
        const std::vector<std::byte> bytes = must(d.readbackSubresource(targets[f], 0, 0));
        const uint32_t want = value(f);
        size_t wrong = 0;
        for (size_t at = 0; at < bytes.size(); at += 4) {
            wrong += std::memcmp(&bytes[at], &want, 4) != 0;
        }
        CHECK(wrong == 0);
    }
    CHECK(d.validationErrorCount() == 0);
    d.destroy(swapchain);
}

} // TEST_SUITE

// The HLSL shaders write no point size; the msl target of shaderc adds size 1. Without it Metal calls the size undefined and
// drew nothing. What the validation layer does then is not documented, so this case has a process of its own
// (unit.rhi.metal_points).
TEST_SUITE("rhi.metal.points") {

TEST_CASE("metal: a point list draws one pixel per point") {
    auto dev = device();
    IDevice& d = *dev;
    GraphicsPipelineDesc pd = positionPipeline(d);
    pd.topology = PrimitiveTopology::PointList;
    const PipelineHandle p = must(d.createGraphicsPipeline(pd));
    const BufferHandle red = buffer(d, BufferUsage::Uniform, std::array<float, 4>{1.0f});
    const BufferHandle green = buffer(d, BufferUsage::Storage, std::array<float, 4>{1.0f});
    const BindGroupHandle g = group(d, p, 3, {{"Params", whole(red)}, {"storageValues", whole(green)}});
    const auto ndc = [](uint32_t x) { return (float(x) + 0.5f) / float(kSize) * 2.0f - 1.0f; };
    const BufferHandle vb = buffer(d, BufferUsage::Vertex, std::array<float, 4>{ndc(2), -ndc(1), ndc(5), -ndc(6)});
    const TextureHandle t = target(d);
    ICommandList& cmd = d.beginFrame();
    beginPass(cmd, t);
    cmd.setPipeline(p);
    cmd.setBindGroup(3, g);
    cmd.setVertexBuffer(0, vb, 0);
    cmd.setViewport({0, 0, float(kSize), float(kSize), 0, 1});
    cmd.setScissor({0, 0, kSize, kSize});
    cmd.draw(2, 1, 0, 0);
    cmd.endRenderPass();
    must(d.submitAndWait());
    const Image img = must(d.readback(t));
    std::string covered;
    for (uint32_t y = 0; y < kSize; ++y) {
        for (uint32_t x = 0; x < kSize; ++x) {
            if (pixel(img, x, y)[0] != 0) {
                covered += std::to_string(x) + "," + std::to_string(y) + " ";
            }
        }
    }
    CHECK(covered == "2,1 5,6 ");
    CHECK(d.validationErrorCount() == 0);
}

} // TEST_SUITE
