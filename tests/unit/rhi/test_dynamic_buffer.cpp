// Dynamic buffers (plan F4 Task 3): BufferDesc::dynamic + IDevice::updateBuffer.
//
// tests/unit/rhi/shaders/dynamic_buffer.hlsl reads, in the vertex stage, a cbuffer (-> red), a storage buffer
// (-> green) and a vertex stream (the triangle's x offset). Every frame writes new values into all three with
// updateBuffer and reads the target back, so each readback must show that frame's values (frames in flight = 2: the
// Vulkan copies alternate per frame slot). Frames without an update keep the last written values (the copy of the
// current frame slot is two frames old on Vulkan). Expected values are the written ones: value v in [0, 1] stored
// in an RGBA8_UNORM target reads back round(v * 255) +- 1. Validation (Vulkan with synchronization validation, the
// D3D11 debug layer) must stay at 0. Contract errors: a second update in one frame, an update outside a frame, a
// non-dynamic buffer and an oversized update give Error{2}.
#include "rhi/Rhi.h"
#include "rhi/ShaderLibrary.h"

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdlib>
#include <string>

#include "RhiTestEnv.h"

using namespace eng::rhi;
using eng::rhi::test::currentBackend;

namespace {

constexpr uint32_t kSize = 32;

std::filesystem::path testShaderDir() {
    return pathFromUtf8(ENG_TEST_RHI_SHADER_DIR);
}

struct Rig {
    std::unique_ptr<IDevice> dev;
    TextureHandle target;
    PipelineHandle pipeline;
    BufferHandle cb, storage, vertices;
};

// Two triangles covering the left (offset -1) or right (offset 0) half of the target: x in [offset, offset + 1].
std::array<float, 12> triangle(float offset) {
    const float l = offset, r = offset + 1.0f;
    return {l, -1.0f, r, -1.0f, l, 1.0f, l, 1.0f, r, -1.0f, r, 1.0f};
}

Rig makeRig() {
    Rig r;
    auto dev = createDevice(currentBackend().desc);
    REQUIRE_MESSAGE(dev.has_value(), (dev ? std::string() : dev.error().message));
    r.dev = std::move(*dev);
    IDevice& d = *r.dev;
    TextureDesc td;
    td.width = td.height = kSize;
    td.format = Format::RGBA8_UNORM;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    auto t = d.createTexture(td);
    REQUIRE(t.has_value());
    r.target = *t;
    const Backend b = d.caps().backend;
    auto vsBlob = ShaderLibrary::load(testShaderDir(), "dynamic_buffer", "VSMain", b, "default");
    auto psBlob = ShaderLibrary::load(testShaderDir(), "dynamic_buffer", "PSMain", b, "default");
    REQUIRE_MESSAGE(vsBlob.has_value(), (vsBlob ? std::string() : vsBlob.error().message));
    REQUIRE_MESSAGE(psBlob.has_value(), (psBlob ? std::string() : psBlob.error().message));
    auto vs = d.createShader(*vsBlob);
    auto ps = d.createShader(*psBlob);
    REQUIRE(vs.has_value());
    REQUIRE(ps.has_value());
    GraphicsPipelineDesc pd;
    pd.vs = *vs;
    pd.ps = *ps;
    pd.vertexLayout.buffers = {{8, false}};
    pd.vertexLayout.attributes = {{"POSITION", Format::RG32_FLOAT, 0, 0}};
    pd.colorFormats = {Format::RGBA8_UNORM};
    pd.raster.cull = CullMode::None;
    auto p = d.createGraphicsPipeline(pd);
    REQUIRE_MESSAGE(p.has_value(), (p ? std::string() : p.error().message));
    r.pipeline = *p;
    const std::array<float, 4> zero{0, 0, 0, 0};
    BufferDesc cbd;
    cbd.size = 16;
    cbd.usage = BufferUsage::Uniform;
    cbd.dynamic = true;
    cbd.debugName = "dynamic cbuffer";
    auto cb = d.createBuffer(cbd, std::as_bytes(std::span(zero)));
    REQUIRE_MESSAGE(cb.has_value(), (cb ? std::string() : cb.error().message));
    r.cb = *cb;
    BufferDesc sbd;
    sbd.size = 64; // 4 x float4; the shader reads [0]
    sbd.usage = BufferUsage::Storage;
    sbd.dynamic = true;
    sbd.debugName = "dynamic storage";
    auto sb = d.createBuffer(sbd);
    REQUIRE_MESSAGE(sb.has_value(), (sb ? std::string() : sb.error().message));
    r.storage = *sb;
    BufferDesc vbd;
    vbd.size = 48;
    vbd.usage = BufferUsage::Vertex;
    vbd.dynamic = true;
    vbd.debugName = "dynamic vertices";
    const auto tri = triangle(-1.0f);
    auto vb = d.createBuffer(vbd, std::as_bytes(std::span(tri)));
    REQUIRE_MESSAGE(vb.has_value(), (vb ? std::string() : vb.error().message));
    r.vertices = *vb;
    return r;
}

struct Values {
    float red, green, offset;
};

// One frame: optional updates of all three buffers, a draw, submit + readback. Returns the left / right pixels.
std::array<std::array<int, 4>, 2> frame(Rig& r, const Values* v, ResourceState& state) {
    IDevice& d = *r.dev;
    ICommandList& cmd = d.beginFrame();
    if (v) {
        const std::array<float, 4> cbv{v->red, 0, 0, 0};
        const std::array<float, 4> sbv{v->green, 0, 0, 0}; // 16 of the 64 bytes: the rest reads 0
        const auto tri = triangle(v->offset);
        auto a = d.updateBuffer(r.cb, std::as_bytes(std::span(cbv)));
        REQUIRE_MESSAGE(a.has_value(), (a ? std::string() : a.error().message));
        auto b = d.updateBuffer(r.storage, std::as_bytes(std::span(sbv)));
        REQUIRE_MESSAGE(b.has_value(), (b ? std::string() : b.error().message));
        auto c = d.updateBuffer(r.vertices, std::as_bytes(std::span(tri)));
        REQUIRE_MESSAGE(c.has_value(), (c ? std::string() : c.error().message));
        // At most once per buffer per frame.
        auto again = d.updateBuffer(r.cb, std::as_bytes(std::span(cbv)));
        REQUIRE_FALSE(again.has_value());
        CHECK(again.error().exitCode == 2);
    }
    const TextureBarrier toRt{r.target, state, ResourceState::RenderTarget};
    cmd.barrier({&toRt, 1});
    RenderPassDesc rp;
    rp.colors.push_back({r.target, LoadOp::Clear, StoreOp::Store, {0, 0, 1, 1}});
    cmd.beginRenderPass(rp);
    cmd.setPipeline(r.pipeline);
    BindGroupDesc g;
    g.pipeline = r.pipeline;
    g.space = 3;
    BufferBinding cbb;
    cbb.buffer = r.cb;
    cbb.size = 16;
    BufferBinding sbb;
    sbb.buffer = r.storage;
    g.entries = {{"Params", cbb}, {"storageValues", sbb}};
    auto group = d.createBindGroup(g);
    REQUIRE_MESSAGE(group.has_value(), (group ? std::string() : group.error().message));
    cmd.setBindGroup(3, *group);
    cmd.setVertexBuffer(0, r.vertices, 0);
    cmd.setViewport({0, 0, float(kSize), float(kSize), 0, 1});
    cmd.setScissor({0, 0, kSize, kSize});
    cmd.draw(6, 1, 0, 0);
    cmd.endRenderPass();
    const TextureBarrier toCopy{r.target, ResourceState::RenderTarget, ResourceState::CopySrc};
    cmd.barrier({&toCopy, 1});
    state = ResourceState::CopySrc;
    auto s = d.submitAndWait();
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    d.destroy(*group);
    auto img = d.readback(r.target);
    REQUIRE(img.has_value());
    const auto px = [&](uint32_t x, uint32_t y) {
        const uint8_t* p = &img->rgba8[(size_t(y) * img->width + x) * 4];
        return std::array<int, 4>{p[0], p[1], p[2], p[3]};
    };
    return {px(kSize / 4, kSize / 2), px(3 * kSize / 4, kSize / 2)};
}

void checkCovered(const std::array<int, 4>& p, const Values& v) {
    CAPTURE(p[0]);
    CAPTURE(p[1]);
    CAPTURE(p[2]);
    CHECK(std::abs(p[0] - int(std::lround(v.red * 255.0f))) <= 1);
    CHECK(std::abs(p[1] - int(std::lround(v.green * 255.0f))) <= 1);
    CHECK(p[2] == 0);
}
void checkClear(const std::array<int, 4>& p) {
    CHECK(p[0] == 0);
    CHECK(p[1] == 0);
    CHECK(p[2] == 255);
}

} // namespace

TEST_SUITE("rhi.device") {

TEST_CASE("dynamic buffers: a cbuffer, a storage buffer and a vertex stream read by the vertex stage show each "
          "frame's updateBuffer values (frames in flight 2); frames without an update keep the last values") {
    Rig r = makeRig();
    ResourceState state = ResourceState::Undefined;
    const Values f1{0.2f, 0.4f, -1.0f}, f2{0.6f, 0.8f, 0.0f}, f3{1.0f, 0.1f, -1.0f}, f6{0.3f, 0.7f, 0.0f};
    // Three consecutive frames with three different values: each readback shows that frame's.
    auto p = frame(r, &f1, state);
    checkCovered(p[0], f1);
    checkClear(p[1]);
    p = frame(r, &f2, state);
    checkClear(p[0]);
    checkCovered(p[1], f2);
    p = frame(r, &f3, state);
    checkCovered(p[0], f3);
    checkClear(p[1]);
    // Two frames without an update (the other frame slot's copy is stale on Vulkan): still frame 3's values.
    p = frame(r, nullptr, state);
    checkCovered(p[0], f3);
    checkClear(p[1]);
    p = frame(r, nullptr, state);
    checkCovered(p[0], f3);
    checkClear(p[1]);
    p = frame(r, &f6, state);
    checkClear(p[0]);
    checkCovered(p[1], f6);
    CHECK(r.dev->validationErrorCount() == 0);
}

TEST_CASE("updateBuffer contract: outside a frame, a non-dynamic buffer and an oversized update give Error{2}") {
    Rig r = makeRig();
    IDevice& d = *r.dev;
    const std::array<float, 4> v{1, 2, 3, 4};
    auto outside = d.updateBuffer(r.cb, std::as_bytes(std::span(v)));
    REQUIRE_FALSE(outside.has_value());
    CHECK(outside.error().exitCode == 2);
    BufferDesc sd;
    sd.size = 16;
    sd.usage = BufferUsage::Uniform;
    auto stat = d.createBuffer(sd, std::as_bytes(std::span(v)));
    REQUIRE(stat.has_value());
    BufferDesc id;
    id.size = 16;
    id.usage = BufferUsage::Index;
    id.dynamic = true;
    auto idx = d.createBuffer(id);
    REQUIRE_FALSE(idx.has_value()); // only Uniform | Storage | Vertex may be dynamic
    CHECK(idx.error().exitCode == 2);
    (void)d.beginFrame();
    auto notDynamic = d.updateBuffer(*stat, std::as_bytes(std::span(v)));
    REQUIRE_FALSE(notDynamic.has_value());
    CHECK(notDynamic.error().exitCode == 2);
    const std::array<float, 8> big{};
    auto tooBig = d.updateBuffer(r.cb, std::as_bytes(std::span(big)));
    REQUIRE_FALSE(tooBig.has_value());
    CHECK(tooBig.error().exitCode == 2);
    auto ok = d.updateBuffer(r.cb, std::as_bytes(std::span(v)));
    CHECK(ok.has_value());
    REQUIRE(d.submitAndWait().has_value());
    d.destroy(*stat);
    d.destroy(r.cb);
    REQUIRE(d.submitAndWait().has_value());
    CHECK(d.validationErrorCount() == 0);
}

} // TEST_SUITE
