// WebGPU backend (plan F10 Task 9), suite rhi.webgpu. The shaders are WGSL text with a reflection written by hand, so each
// case controls what the backend reads from it (the suites of rhi.device use the shaders and the reflection of shaderc).
#if defined(ENG_RHI_HAS_WEBGPU)
#include "RhiTestEnv.h"
#include "rhi/webgpu/WgpuTesting.h"

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace eng::rhi;
using eng::rhi::test::currentBackend;

namespace {

constexpr uint32_t kSize = 16;

// A triangle that covers the target, at depth 0.
const char* const kFullscreenVs = R"(
@vertex fn VSMain(@builtin(vertex_index) i : u32) -> @builtin(position) vec4<f32> {
  return vec4<f32>(f32((i << 1u) & 2u) * 2.0 - 1.0, f32(i & 2u) * 2.0 - 1.0, 0.0, 1.0);
})";

ShaderBlob blob(ShaderStage stage, const char* entry, const std::string& text, std::vector<ReflectedResource> resources = {}) {
    ShaderBlob b;
    b.backend = Backend::WebGPU;
    b.stage = stage;
    b.entry = entry;
    b.code.assign(text.begin(), text.end());
    b.reflection.stage = stage;
    b.reflection.entry = entry;
    b.reflection.target = "wgsl";
    b.reflection.renderTargets = stage == ShaderStage::Fragment ? 1 : 0;
    b.reflection.resources = std::move(resources);
    return b;
}

ReflectedResource resource(const char* name, const char* kind, uint32_t space, uint32_t index, uint32_t sizeBytes = 0) {
    ReflectedResource r;
    r.name = name;
    r.kind = kind;
    r.space = r.set = space;
    r.index = r.binding = index;
    r.sizeBytes = sizeBytes;
    return r;
}

template <class T>
T ok(eng::Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return *r;
}

struct Rig {
    std::unique_ptr<IDevice> dev;
    TextureHandle target;
    ShaderHandle vs;
    Rig() {
        auto d = createDevice(currentBackend().desc);
        REQUIRE_MESSAGE(d.has_value(), (d ? std::string() : d.error().message));
        dev = std::move(*d);
        TextureDesc td;
        td.width = td.height = kSize;
        td.format = Format::RGBA8_UNORM;
        td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
        td.debugName = "target";
        target = ok(dev->createTexture(td));
        vs = ok(dev->createShader(blob(ShaderStage::Vertex, "VSMain", kFullscreenVs)));
    }
    eng::Result<PipelineHandle> pipeline(const std::string& ps, std::vector<ReflectedResource> resources) {
        GraphicsPipelineDesc pd;
        pd.vs = vs;
        pd.ps = ok(dev->createShader(blob(ShaderStage::Fragment, "PSMain", ps, std::move(resources))));
        pd.colorFormats = {Format::RGBA8_UNORM};
        pd.debugName = "test pipeline";
        return dev->createGraphicsPipeline(pd);
    }
    ICommandList& beginPass() {
        ICommandList& cmd = dev->beginFrame();
        const TextureBarrier toRt{target, ResourceState::Undefined, ResourceState::RenderTarget};
        cmd.barrier({&toRt, 1});
        RenderPassDesc rp;
        rp.colors.push_back({target, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 1}});
        cmd.beginRenderPass(rp);
        cmd.setViewport({0, 0, float(kSize), float(kSize), 0, 1});
        cmd.setScissor({0, 0, kSize, kSize});
        return cmd;
    }
    BufferHandle uniforms(std::span<const float> values) {
        BufferDesc bd;
        bd.size = values.size_bytes();
        bd.usage = BufferUsage::Uniform;
        return ok(dev->createBuffer(bd, std::as_bytes(values)));
    }
    std::array<int, 4> pixel(uint32_t x, uint32_t y) {
        const Image img = ok(dev->readback(target));
        const uint8_t* p = &img.rgba8[(size_t(y) * img.width + x) * 4];
        return {p[0], p[1], p[2], p[3]};
    }
};

const char* const kUniformPs = R"(
struct S { color : vec4<f32> }
@group(3) @binding(0) var<uniform> Color : S;
@fragment fn PSMain() -> @location(0) vec4<f32> { return Color.color; })";

} // namespace

TEST_SUITE("rhi.webgpu") {

TEST_CASE("webgpu: requests only what the engine needs") {
    // The device has the default limits (https://www.w3.org/TR/webgpu/#limits); a higher limit is requested only when a caps
    // field reports it, and none does.
    Rig r;
    const DeviceCaps& caps = r.dev->caps();
    CHECK(caps.maxBindingsPerStage.texture >= 16);
    CHECK(caps.maxBindingsPerStage.texture == 16);
    CHECK(caps.maxBindingsPerStage.sampler == 16);
    CHECK(caps.maxBindingsPerStage.storage == 8);
    CHECK(caps.maxBindingsPerStage.cbuffer == 12);
    CHECK(caps.maxTexture2D == 8192);
    CHECK(caps.maxUniformBufferBytes == 65536);
    CHECK(caps.tier == 1);
    CHECK((caps.backend == Backend::WebGPU));
    CHECK_FALSE(caps.adapterName.empty());
    CHECK_FALSE(caps.software);
#if defined(_WIN32)
    CHECK(caps.apiVersion == "WebGPU (D3D12)");
#endif
}

TEST_CASE("webgpu: an invalid draw is exit 4 with the message of the API") {
    Rig r;
    IDevice& dev = *r.dev;
    ICommandList& cmd = r.beginPass();
    cmd.draw(3, 1, 0, 0); // no pipeline
    cmd.endRenderPass();
    auto s = dev.submitAndWait();
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == 4);
    CAPTURE(s.error().message);
    CHECK(s.error().message.find("ipeline") != std::string::npos);
    CHECK(s.error().message.find("Draw") != std::string::npos); // the call that the API names
    CHECK(dev.validationErrorCount() == 1);
}

TEST_CASE("webgpu: a draw without a bind group of its pipeline is exit 4") {
    Rig r;
    const PipelineHandle p = ok(r.pipeline(kUniformPs, {resource("Color", "cbuffer", 3, 0, 16)}));
    ICommandList& cmd = r.beginPass();
    cmd.setPipeline(p);
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    auto s = r.dev->submitAndWait();
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == 4);
    CHECK(r.dev->validationErrorCount() == 1);
}

TEST_CASE("webgpu: WGSL that does not compile is an error of createShader with the message of the compiler") {
    Rig r;
    auto s = r.dev->createShader(blob(ShaderStage::Fragment, "PSMain", "@fragment fn PSMain() { return unknown_name; }"));
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == 4);
    CAPTURE(s.error().message);
    CHECK(s.error().message.find("unknown_name") != std::string::npos);
    CHECK(s.error().message.find("PSMain") != std::string::npos);
}

TEST_CASE("webgpu: an error between two frames belongs to the next submitAndWait") {
    Rig r;
    TextureDesc td;
    td.width = td.height = 4;
    td.mipLevels = 9; // a 4 x 4 texture has 3
    (void)r.dev->createTexture(td);
    auto s = r.dev->submitAndWait();
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == 4);
}

TEST_CASE("webgpu: an error of a presented frame counts for a later present") {
    // present() does not wait for its own frame. Two frames are in flight, so the third beginFrame has waited for the first.
    Rig r;
    ICommandList& cmd = r.beginPass();
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    (void)r.dev->present(SwapchainHandle{}); // no swapchain: nothing to show, the frame ends
    eng::Result<void> last;
    for (int i = 0; i < 2; ++i) {
        r.beginPass().endRenderPass();
        last = r.dev->present(SwapchainHandle{});
    }
    REQUIRE_FALSE(last);
    CHECK(last.error().exitCode == 4);
    CHECK(r.dev->validationErrorCount() == 1);
}

TEST_CASE("webgpu: a lost device is exit 5, also for the calls that follow") {
    Rig r;
    webgpu::loseDevice(*r.dev);
    ICommandList& cmd = r.beginPass();
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    auto s = r.dev->submitAndWait();
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == 5);
    CHECK(s.error().message.starts_with("webgpu: device lost"));
    auto b = r.dev->createBuffer({16, BufferUsage::Uniform, false, false, {}});
    REQUIRE_FALSE(b);
    CHECK(b.error().exitCode == 5);
    CHECK(r.dev->validationErrorCount() == 0);
}

TEST_CASE("webgpu: a depth texture is read through an unfilterable layout") {
    Rig r;
    IDevice& dev = *r.dev;
    TextureDesc dd;
    dd.width = dd.height = kSize;
    dd.format = Format::D32_FLOAT;
    dd.usage = TextureUsage::DepthStencil | TextureUsage::Sampled;
    const TextureHandle depth = ok(dev.createTexture(dd));
    SamplerDesc sd;
    sd.minFilter = sd.magFilter = sd.mipFilter = Filter::Nearest;
    const SamplerHandle nearest = ok(dev.createSampler(sd));
    ReflectedResource tex = resource("depthTexture", "texture", 2, 0), smp = resource("nearestSampler", "sampler", 2, 1);
    tex.dim = TextureDim::Tex2D;
    tex.sample = TextureSample::UnfilterableFloat;
    smp.nonFiltering = true;
    const PipelineHandle p = ok(r.pipeline(R"(
@group(2) @binding(0) var depthTexture : texture_2d<f32>;
@group(2) @binding(1) var nearestSampler : sampler;
@fragment fn PSMain(@builtin(position) p : vec4<f32>) -> @location(0) vec4<f32> {
  return vec4<f32>(textureSample(depthTexture, nearestSampler, p.xy / 16.0).r, 0.0, 0.0, 1.0);
})",
                                           {tex, smp}));
    BindGroupDesc bg{p, 2, {{"depthTexture", depth}, {"nearestSampler", nearest}}};
    const BindGroupHandle group = ok(dev.createBindGroup(bg));

    ICommandList& cmd = dev.beginFrame();
    RenderPassDesc clear;
    clear.depth = {depth, LoadOp::Clear, StoreOp::Store, 0.25f};
    cmd.beginRenderPass(clear);
    cmd.endRenderPass();
    const TextureBarrier toRead{depth, ResourceState::DepthWrite, ResourceState::ShaderRead};
    cmd.barrier({&toRead, 1});
    RenderPassDesc rp;
    rp.colors.push_back({r.target, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 1}});
    cmd.beginRenderPass(rp);
    cmd.setPipeline(p);
    cmd.setBindGroup(2, group); // the groups 0 and 1 are empty
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    auto s = dev.submitAndWait();
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    CHECK(std::abs(r.pixel(8, 8)[0] - 64) <= 1);
    CHECK(dev.validationErrorCount() == 0);
}

TEST_CASE("webgpu: a texture without dimension or sample type in the reflection is an error that names it") {
    Rig r;
    const char* ps = R"(
@group(2) @binding(0) var albedo : texture_2d<f32>;
@fragment fn PSMain() -> @location(0) vec4<f32> { return textureLoad(albedo, vec2<i32>(0, 0), 0); })";
    auto p = r.pipeline(ps, {resource("albedo", "texture", 2, 0)});
    REQUIRE_FALSE(p);
    CHECK(p.error().exitCode == 2);
    CAPTURE(p.error().message);
    CHECK(p.error().message.find("albedo") != std::string::npos);
    CHECK(r.dev->validationErrorCount() == 0);
}

TEST_CASE("webgpu: uniform buffers have dynamic offsets in space 3 and fixed ones in space 2") {
    // Two draws in one frame, each with its own transient color, over a material color at offset 256 of its buffer.
    Rig r;
    IDevice& dev = *r.dev;
    const PipelineHandle p = ok(r.pipeline(R"(
struct S { color : vec4<f32> }
@group(2) @binding(1) var<uniform> Material : S;
@group(3) @binding(0) var<uniform> Color : S;
@fragment fn PSMain() -> @location(0) vec4<f32> { return vec4<f32>(Color.color.rg, Material.color.b, 1.0); })",
                                           {resource("Color", "cbuffer", 3, 0, 16), resource("Material", "cbuffer", 2, 1, 16)}));
    std::vector<float> material(68, 0.0f);
    material[64 + 2] = 0.6f; // offset 256: color.b
    const BufferHandle mat = r.uniforms(material);
    const BindGroupHandle matGroup = ok(dev.createBindGroup({p, 2, {{"Material", BufferBinding{mat, 256, 16}}}}));
    ICommandList& cmd = r.beginPass();
    cmd.setPipeline(p);
    cmd.setBindGroup(2, matGroup);
    const float colors[2][4] = {{1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f, 1.0f}};
    for (int i = 0; i < 2; ++i) {
        const BufferBinding b = dev.allocTransient(16);
        REQUIRE(b.cpu != nullptr);
        CHECK(b.offset % 256 == 0);
        std::memcpy(b.cpu, colors[i], 16);
        const BindGroupHandle g = ok(dev.createBindGroup({p, 3, {{"Color", b}}}));
        cmd.setScissor({i * 8, 0, 8, kSize});
        cmd.setBindGroup(3, g);
        cmd.draw(3, 1, 0, 0);
        dev.destroy(g); // the frame is still open
    }
    cmd.endRenderPass();
    auto s = dev.submitAndWait();
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    CHECK((r.pixel(4, 8) == std::array<int, 4>{255, 0, 153, 255}));
    CHECK((r.pixel(12, 8) == std::array<int, 4>{0, 255, 153, 255}));
    CHECK(dev.validationErrorCount() == 0);
}

TEST_CASE("webgpu: bind groups that differ only by a dynamic offset share one API object; a destroyed buffer frees it") {
    Rig r;
    IDevice& dev = *r.dev;
    const PipelineHandle p = ok(r.pipeline(kUniformPs, {resource("Color", "cbuffer", 3, 0, 16)}));
    const size_t before = webgpu::objectCounts(dev).bindGroups;
    const std::vector<float> values(132, 0.0f); // 528 bytes: offsets 0, 256 and 512
    const BufferHandle b = r.uniforms(values);
    BindGroupHandle groups[3];
    for (uint64_t i = 0; i < 3; ++i) {
        groups[i] = ok(dev.createBindGroup({p, 3, {{"Color", BufferBinding{b, i * 256, 16}}}}));
    }
    CHECK(webgpu::objectCounts(dev).bindGroups == before + 1);
    auto past = dev.createBindGroup({p, 3, {{"Color", BufferBinding{b, 1024, 16}}}});
    REQUIRE_FALSE(past);
    CHECK(past.error().exitCode == 2);
    auto odd = dev.createBindGroup({p, 3, {{"Color", BufferBinding{b, 16, 16}}}});
    REQUIRE_FALSE(odd);
    CHECK(odd.error().exitCode == 2);
    for (const BindGroupHandle g : groups) {
        dev.destroy(g);
    }
    dev.destroy(b);
    CHECK(webgpu::objectCounts(dev).bindGroups == before);
    CHECK(dev.submitAndWait().has_value());
}

TEST_CASE("webgpu: equal bind group layouts are one object") {
    Rig r;
    ok(r.pipeline(kUniformPs, {resource("Color", "cbuffer", 3, 0, 16)}));
    const size_t first = webgpu::objectCounts(*r.dev).bindGroupLayouts;
    CHECK(first == 1);
    ok(r.pipeline(kUniformPs, {resource("Color", "cbuffer", 3, 0, 16)}));
    CHECK(webgpu::objectCounts(*r.dev).bindGroupLayouts == first);
}

TEST_CASE("webgpu: a pipeline with more than 8 dynamic uniform buffers is an error; space 2 does not count") {
    Rig r;
    const auto make = [&](uint32_t space3, uint32_t space2) {
        std::string decl = "struct S { v : vec4<f32> }\n", sum = "vec4<f32>(0.0)";
        std::vector<ReflectedResource> resources;
        const auto add = [&](uint32_t space, uint32_t count) {
            for (uint32_t i = 0; i < count; ++i) {
                const std::string name = "u" + std::to_string(space) + std::to_string(i);
                decl += "@group(" + std::to_string(space) + ") @binding(" + std::to_string(i) + ") var<uniform> " + name + " : S;\n";
                sum += " + " + name + ".v";
                resources.push_back(resource(name.c_str(), "cbuffer", space, i, 16));
            }
        };
        add(3, space3);
        add(2, space2);
        return r.pipeline(decl + "@fragment fn PSMain() -> @location(0) vec4<f32> { return " + sum + "; }", resources);
    };
    CHECK(make(8, 3).has_value());
    auto p = make(9, 0);
    REQUIRE_FALSE(p);
    CHECK(p.error().exitCode == 2);
    CAPTURE(p.error().message);
    CHECK(p.error().message.find("9 dynamic uniform buffers") != std::string::npos);
    CHECK(r.dev->validationErrorCount() == 0);
}

TEST_CASE("webgpu: destroy during an open frame keeps the objects until the submit") {
    Rig r;
    IDevice& dev = *r.dev;
    const PipelineHandle p = ok(r.pipeline(kUniformPs, {resource("Color", "cbuffer", 3, 0, 16)}));
    const float color[4] = {0.2f, 0.4f, 0.6f, 1.0f};
    const BufferHandle b = r.uniforms(color);
    const BindGroupHandle g = ok(dev.createBindGroup({p, 3, {{"Color", BufferBinding{b}}}}));
    ICommandList& cmd = r.beginPass();
    cmd.setPipeline(p);
    cmd.setBindGroup(3, g);
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    dev.destroy(g);
    dev.destroy(b);
    dev.destroy(p);
    auto s = dev.submitAndWait();
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    CHECK((r.pixel(3, 3) == std::array<int, 4>{51, 102, 153, 255}));
}

TEST_CASE("webgpu: a barrier to a state that the texture's usage does not allow is a validation error") {
    Rig r;
    ICommandList& cmd = r.dev->beginFrame();
    const TextureBarrier bad{r.target, ResourceState::RenderTarget, ResourceState::ShaderRead}; // no Sampled usage
    cmd.barrier({&bad, 1});
    auto s = r.dev->submitAndWait();
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == 4);
    CHECK(s.error().message.find("ShaderRead") != std::string::npos);
}

} // TEST_SUITE
#endif
