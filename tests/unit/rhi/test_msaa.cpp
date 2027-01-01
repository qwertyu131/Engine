// Plan F11 Task 11: render targets with several samples, and their resolve, on every backend.
//
// The expected values come from the definition: a pixel on the edge of a white triangle on black has k of 4 samples covered,
// so the resolve gives k / 4. Every API puts the 4 samples of a pixel at 4 different x and 4 different y, so a steep edge that
// crosses each pixel row somewhere else leaves each of the five values.
#include "renderer/builtin/Scenes.h"

#include "rhi/Rhi.h"
#include "rhi/ShaderLibrary.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "RhiTestEnv.h"
#if defined(ENG_RHI_HAS_GLES)
#include "rhi/gles/GlesTesting.h"
#endif

using namespace eng::rhi;
using eng::rhi::test::currentBackend;
using eng::rhi::test::shaderLibDir;
using eng::scenes::TriangleVertex;

namespace {

constexpr uint32_t kSize = 64;

template <class T>
T ok(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}

struct TargetOptions {
    uint32_t samples = 1;
    Format format = Format::RGBA8_UNORM;
    uint32_t size = kSize;
    const char* name = "";
};

struct Msaa {
    std::unique_ptr<IDevice> dev;
    ShaderHandle vs, ps;

    explicit Msaa(std::unique_ptr<IDevice> device = nullptr)
        : dev(device ? std::move(device) : ok(createDevice(currentBackend().desc))) {
        const DeviceCaps& b = dev->caps();
        const char* key = b.tier == 0 ? "default-t0" : "default";
        vs = ok(dev->createShader(ok(ShaderLibrary::load(shaderLibDir(), "color_triangle", "VSMain", b, key))));
        ps = ok(dev->createShader(ok(ShaderLibrary::load(shaderLibDir(), "color_triangle", "PSMain", b, key))));
    }

    TextureHandle target(const TargetOptions& o) {
        TextureDesc td;
        td.width = td.height = o.size;
        td.format = o.format;
        td.usage = o.format == Format::D32_FLOAT ? TextureUsage::DepthStencil
                   : o.samples > 1               ? TextureUsage::RenderTarget
                                                 : TextureUsage::RenderTarget | TextureUsage::CopySrc;
        td.sampleCount = o.samples;
        td.debugName = o.name;
        return ok(dev->createTexture(td));
    }

    GraphicsPipelineDesc pipelineDesc(uint32_t samples, Format color = Format::RGBA8_UNORM) {
        GraphicsPipelineDesc pd;
        pd.vs = vs;
        pd.ps = ps;
        pd.vertexLayout.buffers = {{sizeof(TriangleVertex), false}};
        pd.vertexLayout.attributes = {{"POSITION", Format::RG32_FLOAT, 0, 0}, {"COLOR0", Format::RGBA32_FLOAT, 0, 8}};
        pd.colorFormats = {color};
        pd.sampleCount = samples;
        pd.debugName = "msaa " + std::to_string(samples);
        return pd;
    }

    // `v`: NDC positions, three per triangle.
    BufferHandle triangles(const std::vector<std::array<float, 2>>& v, float grey = 1.0f) {
        std::vector<TriangleVertex> out;
        for (const auto& p : v) {
            out.push_back({{p[0], p[1]}, {grey, grey, grey, 1.0f}});
        }
        BufferDesc bd;
        bd.size = out.size() * sizeof(TriangleVertex);
        bd.usage = BufferUsage::Vertex;
        return ok(dev->createBuffer(bd, std::as_bytes(std::span(out))));
    }

    static void toState(ICommandList& cmd, TextureHandle t, ResourceState before, ResourceState after) {
        const TextureBarrier b{t, before, after};
        cmd.barrier({&b, 1});
    }

    static void drawTriangle(ICommandList& cmd, PipelineHandle pipe, BufferHandle vb, uint32_t size = kSize) {
        cmd.setPipeline(pipe);
        cmd.setVertexBuffer(0, vb, 0);
        cmd.setViewport({0, 0, static_cast<float>(size), static_cast<float>(size), 0, 1});
        cmd.setScissor({0, 0, size, size});
        cmd.draw(3, 1, 0, 0);
    }
};

// Counts per grey level 0..4 = k / 4; a value that is none of them (1 step for the rounding rule) goes into the last one.
std::array<uint32_t, 6> greyLevels(const Image& img) {
    std::array<uint32_t, 6> n{};
    for (size_t i = 0; i < img.rgba8.size(); i += 4) {
        size_t level = 5;
        for (size_t k = 0; k < 5; ++k) {
            if (std::abs(static_cast<float>(img.rgba8[i]) - static_cast<float>(k) * 63.75f) < 1.0f) {
                level = k;
            }
        }
        ++n[level];
    }
    return n;
}

// From row to row the edge moves by 0.302 pixels: 64 rows cross a pixel at 64 places. (A third of a pixel would give 3 places,
// which are not enough for all levels.)
const std::vector<std::array<float, 2>> kSteepEdge = {{{-1.0f, 1.0f}, {0.2371f, 1.0f}, {-1.0f, -3.1f}}};

// A white triangle with a steep edge, 4 samples, resolved; `store` of the samples. Gives the device back.
std::unique_ptr<IDevice> edgeHasFiveLevels(Format format, StoreOp store, bool withDepth, std::unique_ptr<IDevice> device = nullptr) {
    Msaa m(std::move(device));
    REQUIRE((m.dev->caps().msaaSampleCounts & 4u) != 0);
    const TextureHandle samples = m.target({4, format, kSize, "samples"});
    const TextureHandle resolved = m.target({1, format, kSize, "resolved"});
    const TextureHandle depth = withDepth ? m.target({4, Format::D32_FLOAT, kSize, "depth"}) : TextureHandle{};
    GraphicsPipelineDesc pd = m.pipelineDesc(4, format);
    if (withDepth) {
        pd.depthFormat = Format::D32_FLOAT;
        pd.depth = {true, true, CompareOp::Less};
    }
    const PipelineHandle pipe = ok(m.dev->createGraphicsPipeline(pd));
    const BufferHandle vb = m.triangles(kSteepEdge);
    for (int frame = 0; frame < 2; ++frame) { // the second one: the targets have been used before
        CAPTURE(frame);
        ICommandList& cmd = m.dev->beginFrame();
        m.toState(cmd, samples, ResourceState::Undefined, ResourceState::RenderTarget);
        m.toState(cmd, resolved, ResourceState::Undefined, ResourceState::RenderTarget);
        RenderPassDesc rp;
        rp.colors.push_back({samples, LoadOp::Clear, store, {0, 0, 0, 1}, 0, 0, resolved});
        if (withDepth) {
            m.toState(cmd, depth, ResourceState::Undefined, ResourceState::DepthWrite);
            rp.depth = {depth, LoadOp::Clear, StoreOp::DontCare, 1.0f};
        }
        cmd.beginRenderPass(rp);
        m.drawTriangle(cmd, pipe, vb);
        cmd.endRenderPass();
        m.toState(cmd, resolved, ResourceState::RenderTarget, ResourceState::CopySrc);
        const auto r = m.dev->submitAndWait();
        REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
        const auto n = greyLevels(ok(m.dev->readback(resolved)));
        CAPTURE(n[5]);
        for (size_t k = 0; k < 5; ++k) {
            CAPTURE(k);
            CHECK(n[k] > 0);
        }
        CHECK(n[5] == 0);
        CHECK(n[4] > 64 * 20); // the inside is white, the other side black
        CHECK(n[0] > 64 * 10);
    }
    CHECK(m.dev->validationErrorCount() == 0);
    return std::move(m.dev);
}

template <class T>
void refused(const Result<T>& r, std::initializer_list<const char*> parts) {
    REQUIRE_FALSE(r.has_value());
    CAPTURE(r.error().message);
    CHECK(r.error().exitCode == kExitUsage);
    for (const char* p : parts) {
        CAPTURE(p);
        CHECK(r.error().message.find(p) != std::string::npos);
    }
}

// "1, 2, 4": what the messages say of the possible counts.
std::string countsText(uint32_t mask) {
    std::string s;
    for (uint32_t n = 1; n != 0; n <<= 1) {
        if (((mask | 1u) & n) != 0) {
            s += (s.empty() ? "" : ", ") + std::to_string(n);
        }
    }
    return s;
}

} // namespace

TEST_SUITE("rhi.device") {

TEST_CASE("msaa: a triangle edge at 4 samples resolves to exactly the grey levels 0, 1/4, 1/2, 3/4, 1") {
    edgeHasFiveLevels(Format::RGBA8_UNORM, StoreOp::DontCare, false);
}

TEST_CASE("msaa: the same levels when the samples are kept, and with a depth texture of 4 samples") {
    edgeHasFiveLevels(Format::RGBA8_UNORM, StoreOp::Store, false);
    edgeHasFiveLevels(Format::RGBA8_UNORM, StoreOp::DontCare, true);
}

TEST_CASE("msaa: a second pass loads the samples, and a pass without a draw resolves them into mip 0") {
    Msaa m;
    const TextureHandle samples = m.target({4, Format::RGBA8_UNORM, kSize, "samples"});
    TextureDesc td;
    td.width = td.height = kSize;
    td.mipLevels = 3;
    td.usage = TextureUsage::RenderTarget | TextureUsage::Sampled | TextureUsage::GenerateMips | TextureUsage::CopySrc;
    const TextureHandle resolved = ok(m.dev->createTexture(td));
    const PipelineHandle pipe = ok(m.dev->createGraphicsPipeline(m.pipelineDesc(4)));
    // Two triangles side by side with the same edge: where they meet, each pixel gets samples of both, so the sum is 1.
    const BufferHandle left = m.triangles(kSteepEdge);
    const BufferHandle right = m.triangles({{{0.2371f, 1.0f}, {2.0f, 1.0f}, {-1.0f, -3.1f}}});
    ICommandList& cmd = m.dev->beginFrame();
    m.toState(cmd, samples, ResourceState::Undefined, ResourceState::RenderTarget);
    m.toState(cmd, resolved, ResourceState::Undefined, ResourceState::RenderTarget);
    RenderPassDesc rp;
    rp.colors.push_back({samples, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 1}});
    cmd.beginRenderPass(rp);
    m.drawTriangle(cmd, pipe, left);
    cmd.endRenderPass();
    m.toState(cmd, samples, ResourceState::RenderTarget, ResourceState::RenderTarget);
    rp.colors[0].load = LoadOp::Load;
    cmd.beginRenderPass(rp);
    m.drawTriangle(cmd, pipe, right);
    cmd.endRenderPass();
    m.toState(cmd, samples, ResourceState::RenderTarget, ResourceState::RenderTarget);
    rp.colors[0].store = StoreOp::DontCare;
    rp.colors[0].resolve = resolved;
    cmd.beginRenderPass(rp);
    cmd.endRenderPass();
    m.toState(cmd, resolved, ResourceState::RenderTarget, ResourceState::ShaderRead);
    cmd.generateMips(resolved);
    m.toState(cmd, resolved, ResourceState::ShaderRead, ResourceState::CopySrc);
    const auto r = m.dev->submitAndWait();
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    for (uint32_t mip = 0; mip < 3; ++mip) {
        CAPTURE(mip);
        const auto bytes = ok(m.dev->readbackSubresource(resolved, mip, 0));
        // Column 1 and the middle of the seam in row 1: both are white only when no sample of a pass got lost.
        const uint32_t w = kSize >> mip;
        const auto red = [&](uint32_t x, uint32_t y) { return std::to_integer<int>(bytes[(y * w + x) * 4]); };
        CHECK(red(1, 1) == 255);
        CHECK(red(w * 2 / 3, 1) == 255);
        for (uint32_t x = 0; x < w * 3 / 4; ++x) {
            CAPTURE(x);
            CHECK(red(x, 1) == 255);
        }
    }
    CHECK(m.dev->validationErrorCount() == 0);
}

TEST_CASE("msaa: a pipeline with another sample count than its target is Error 2, and the device still works") {
    Msaa m;
    const TextureHandle one = m.target({1, Format::RGBA8_UNORM, kSize, "one"});
    const TextureHandle four = m.target({4, Format::RGBA8_UNORM, kSize, "four"});
    const PipelineHandle pipe1 = ok(m.dev->createGraphicsPipeline(m.pipelineDesc(1)));
    const PipelineHandle pipe4 = ok(m.dev->createGraphicsPipeline(m.pipelineDesc(4)));
    const BufferHandle vb = m.triangles(kSteepEdge);
    const auto frame = [&](TextureHandle target, PipelineHandle pipe) {
        ICommandList& cmd = m.dev->beginFrame();
        m.toState(cmd, target, ResourceState::Undefined, ResourceState::RenderTarget);
        RenderPassDesc rp;
        rp.colors.push_back({target, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 1}});
        cmd.beginRenderPass(rp);
        m.drawTriangle(cmd, pipe, vb);
        cmd.endRenderPass();
        return m.dev->submitAndWait();
    };
    refused(frame(four, pipe1), {"pipeline 'msaa 1' has 1 sample, the render pass has 4 samples"});
    refused(frame(one, pipe4), {"pipeline 'msaa 4' has 4 samples, the render pass has 1 sample"});
    CHECK(frame(one, pipe1).has_value()); // the error belongs to its frame
    CHECK(frame(four, pipe4).has_value());
    CHECK(m.dev->validationErrorCount() == 0);
}

TEST_CASE("msaa: a render pass with a mix of sample counts, or with a resolve that does not fit, is Error 2") {
    Msaa m;
    const TextureHandle one = m.target({1, Format::RGBA8_UNORM, kSize, "one"});
    const TextureHandle four = m.target({4, Format::RGBA8_UNORM, kSize, "four"});
    const TextureHandle depth = m.target({1, Format::D32_FLOAT, kSize, "depth"});
    const TextureHandle small = m.target({1, Format::RGBA8_UNORM, kSize / 2, "small"});
    const TextureHandle half = m.target({1, Format::RGBA16_FLOAT, kSize, "half"});
    GraphicsPipelineDesc pd = m.pipelineDesc(4);
    const PipelineHandle pipe = ok(m.dev->createGraphicsPipeline(pd));
    const BufferHandle vb = m.triangles(kSteepEdge);
    const auto frame = [&](TextureHandle color, TextureHandle resolve, TextureHandle ds) {
        ICommandList& cmd = m.dev->beginFrame();
        for (const TextureHandle t : {color, resolve}) {
            if (t) {
                m.toState(cmd, t, ResourceState::Undefined, ResourceState::RenderTarget);
            }
        }
        RenderPassDesc rp;
        rp.colors.push_back({color, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 1}, 0, 0, resolve});
        if (ds) {
            m.toState(cmd, ds, ResourceState::Undefined, ResourceState::DepthWrite);
            rp.depth.texture = ds;
        }
        cmd.beginRenderPass(rp);
        m.drawTriangle(cmd, pipe, vb);
        cmd.endRenderPass();
        return m.dev->submitAndWait();
    };
    refused(frame(four, {}, depth), {"attachment 'four' has 4 samples, attachment 'depth' has 1 sample"});
    refused(frame(four, small, {}), {"'four'", "'small'", "another size"});
    refused(frame(four, half, {}), {"'four'", "'half'", "another format"});
    refused(frame(one, small, {}), {"'one'", "the attachment has one sample"});
    CHECK(frame(four, one, {}).has_value());
    CHECK(m.dev->validationErrorCount() == 0);
}

TEST_CASE("msaa: a sample count that the device has not got is Error 2 that names the possible ones") {
    Msaa m;
    const uint32_t counts = m.dev->caps().msaaSampleCounts;
    CAPTURE(counts);
    CHECK((counts & 4u) != 0);
    for (const uint32_t n : {0u, 3u, 128u}) {
        CAPTURE(n);
        TextureDesc td;
        td.usage = TextureUsage::RenderTarget;
        td.width = td.height = kSize;
        td.sampleCount = n;
        td.debugName = "odd";
        const auto tex = m.dev->createTexture(td);
        refused(tex, {"'odd'", "possible are 1", "4"});
        const auto pipe = m.dev->createGraphicsPipeline(m.pipelineDesc(n));
        refused(pipe, {"possible are 1", "4"});
    }
    // Every count of the caps works for the format of the tests, and the message lists exactly them.
    for (uint32_t n = 2; n <= 64; n *= 2) {
        CAPTURE(n);
        TextureDesc td;
        td.usage = TextureUsage::RenderTarget;
        td.width = td.height = kSize;
        td.sampleCount = n;
        const auto tex = m.dev->createTexture(td);
        const auto pipe = m.dev->createGraphicsPipeline(m.pipelineDesc(n));
        if ((counts & n) != 0) {
            CHECK_MESSAGE(tex.has_value(), (tex ? std::string() : tex.error().message));
            CHECK_MESSAGE(pipe.has_value(), (pipe ? std::string() : pipe.error().message));
        } else {
            refused(tex, {("possible are " + countsText(counts)).c_str()});
            refused(pipe, {("possible are " + countsText(counts)).c_str()});
        }
    }
    CHECK(m.dev->validationErrorCount() == 0);
}

TEST_CASE("msaa: a texture with 4 samples has no mips, layers, other usage, initial data, integer texels or readback") {
    Msaa m;
    TextureDesc good;
    good.width = good.height = 8;
    good.usage = TextureUsage::RenderTarget;
    good.sampleCount = 4;
    const auto with = [&](auto change) {
        TextureDesc td = good;
        change(td);
        return m.dev->createTexture(td);
    };
    refused(with([](TextureDesc& d) { d.mipLevels = 2; }), {"mip level"});
    refused(with([](TextureDesc& d) { d.arrayLayers = 2; }), {"layer"});
    refused(with([](TextureDesc& d) { d.usage = d.usage | TextureUsage::Sampled; }), {"usage"});
    refused(with([](TextureDesc& d) { d.usage = d.usage | TextureUsage::CopySrc; }), {"usage"});
    refused(with([](TextureDesc& d) { d.format = Format::RGBA32_FLOAT; }), {"RGBA32_FLOAT", "possible are 1"});
    const std::vector<std::byte> texels(8 * 8 * 4);
    const SubresourceData init{texels, 0};
    refused(m.dev->createTexture(good, {&init, 1}), {"initial data"});
    const TextureHandle t = ok(m.dev->createTexture(good));
    refused(m.dev->readback(t), {"several samples"});
    refused(m.dev->readbackSubresource(t, 0, 0), {"several samples"});
    CHECK(m.dev->validationErrorCount() == 0);
}

} // TEST_SUITE

#if defined(ENG_RHI_HAS_GLES)
TEST_SUITE("rhi.gles") {

TEST_CASE("gles msaa: with GL_EXT_multisampled_render_to_texture the driver resolves, without it a blit does, with equal levels") {
    GlesDriverClaims none;
    none.noExtensions = true;
    for (const bool depth : {false, true}) {
        CAPTURE(depth);
        const auto dev = edgeHasFiveLevels(Format::RGBA8_UNORM, StoreOp::DontCare, depth);
        const bool extension = glesHasExtension(*dev, "EXT_multisampled_render_to_texture");
        MESSAGE("GL_EXT_multisampled_render_to_texture: " << extension);
        CHECK(glesResolvesImplicitly(*dev) == extension); // after the pass: the driver took the framebuffer
        const auto blit = edgeHasFiveLevels(Format::RGBA8_UNORM, StoreOp::DontCare, depth,
                                            ok(createGlesDeviceAs(currentBackend().desc, none)));
        CHECK_FALSE(glesResolvesImplicitly(*blit));
    }
}

} // TEST_SUITE
#endif

#if defined(ENG_RHI_HAS_D3D11)
TEST_SUITE("rhi.t0") {

TEST_CASE("FL10_0 msaa: a triangle edge at 4 samples resolves to exactly the grey levels 0, 1/4, 1/2, 3/4, 1") {
    if ((ok(createDevice(currentBackend().desc))->caps().msaaSampleCounts & 4u) == 0) {
        MESSAGE("this FL10_0 device has no 4 samples");
        CHECK(true);
        return;
    }
    edgeHasFiveLevels(Format::RGBA8_UNORM, StoreOp::DontCare, true);
}

} // TEST_SUITE
#endif
