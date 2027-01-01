// WebGPU backend (plan F10 Tasks 9 and 10), suite rhi.webgpu. The shaders are WGSL text with a reflection written by hand, so each
// case controls what the backend reads from it (the suites of rhi.device use the shaders and the reflection of shaderc).
#if defined(ENG_RHI_HAS_WEBGPU)
#include "RhiTestEnv.h"
#include "rhi/webgpu/WgpuTesting.h"

#include <doctest/doctest.h>

#include "core/Log.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#endif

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
    return std::move(*r);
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

#if defined(__EMSCRIPTEN__)
// What the canvas shows, as 0x00RRGGBB per pixel: a 2D canvas takes a copy of it. False: the canvas has another size.
EM_JS(bool, canvasPixels, (uint32_t * out, int width, int height), {
    const canvas = document.getElementById('canvas');
    if (canvas.width !== width || canvas.height !== height) return false;
    const context = new OffscreenCanvas(width, height).getContext('2d');
    context.drawImage(canvas, 0, 0);
    const data = context.getImageData(0, 0, width, height).data;
    for (let i = 0; i < width * height; ++i) HEAPU32[(out >> 2) + i] = data[4 * i] << 16 | data[4 * i + 1] << 8 | data[4 * i + 2];
    return true;
});
#endif

// What a swapchain shows its images in: a window left of every screen, or the canvas of the test page (plan F10 Task 12).
struct TestWindow {
    TestWindow(const TestWindow&) = delete;
    TestWindow& operator=(const TestWindow&) = delete;
#ifdef _WIN32
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"webgpu test", WS_POPUP, -30000, 0, 64, 32,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    TestWindow() { REQUIRE(hwnd != nullptr); }
    ~TestWindow() { DestroyWindow(hwnd); }
    void* native() const { return hwnd; }
    void show(uint32_t width, uint32_t height) const {
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(hwnd, nullptr, 0, 0, int(width), int(height), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    static void pause() { Sleep(20); }
    // What the desktop has for the window: PrintWindow asks the compositor for the presented image. 0x00RRGGBB per pixel.
    std::vector<uint32_t> pixels(uint32_t width, uint32_t height) const {
        const HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), int(width), -int(height), 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        const HBITMAP bitmap = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        REQUIRE(bitmap != nullptr);
        const HGDIOBJ old = SelectObject(dc, bitmap);
        PrintWindow(hwnd, dc, PW_CLIENTONLY | 2 /* PW_RENDERFULLCONTENT */);
        GdiFlush();
        const auto* first = static_cast<const uint32_t*>(bits);
        std::vector<uint32_t> out(first, first + size_t(width) * height);
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
        ReleaseDC(nullptr, screen);
        for (uint32_t& p : out) {
            p &= 0xFFFFFF;
        }
        return out;
    }
#else
    TestWindow() = default;
    void* native() const { return const_cast<char*>("#canvas"); }
    void show(uint32_t, uint32_t) const {} // the swapchain sets the size of the canvas
#if defined(__EMSCRIPTEN__)
    static void pause() { emscripten_sleep(20); } // the browser shows the canvas meanwhile
    std::vector<uint32_t> pixels(uint32_t width, uint32_t height) const {
        std::vector<uint32_t> out(size_t(width) * height);
        CHECK(canvasPixels(out.data(), int(width), int(height)));
        return out;
    }
#endif
#endif
    SwapchainDesc desc(uint32_t width, uint32_t height, Format format = Format::BGRA8_SRGB) const {
        SwapchainDesc sd;
        sd.nativeWindow = native();
        sd.width = width;
        sd.height = height;
        sd.format = format;
        return sd;
    }
};

#if defined(_WIN32) || defined(__EMSCRIPTEN__)
#define ENG_TEST_SEES_WINDOW 1
// Waits until the window shows `want` (the compositor takes the image some time after present()), then compares.
void checkShown(const TestWindow& window, uint32_t width, uint32_t height, const std::vector<uint32_t>& want) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    std::vector<uint32_t> got;
    do {
        TestWindow::pause();
        got = window.pixels(width, height);
    } while (got != want && std::chrono::steady_clock::now() < end);
    size_t different = 0;
    for (size_t i = 0; i < want.size(); ++i) {
        different += got[i] != want[i] ? 1u : 0u;
    }
    CAPTURE(got[0]);
    CAPTURE(want[0]);
    CHECK(different == 0);
}
#endif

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
    size_t times = 0; // the compiler's message, in the words of Dawn or of Firefox (naga)
    for (const std::string_view words : {"unresolved value", "no definition in scope"}) {
        for (size_t at = 0; (at = s.error().message.find(words, at)) != std::string::npos; ++at) {
            ++times;
        }
    }
    CHECK(times == 1);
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
    const TestWindow window;
    const SwapchainHandle none = ok(r.dev->createSwapchain(window.desc(0, 0))); // nothing to show: present() ends the frame
    ICommandList& cmd = r.beginPass();
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    (void)r.dev->present(none);
    eng::Result<void> last;
    for (int i = 0; i < 2; ++i) {
        r.beginPass().endRenderPass();
        last = r.dev->present(none);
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

#if defined(__EMSCRIPTEN__)
TEST_CASE("webgpu: a page can make any number of devices, one after the other") {
    // A destroyed device that stays alive in the browser makes the 65th request fail: "Not enough memory left".
    for (int i = 0; i < 70; ++i) {
        CAPTURE(i);
        auto d = createDevice(currentBackend().desc);
        REQUIRE_MESSAGE(d.has_value(), (d ? std::string() : d.error().message));
    }
}
#endif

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

// --- compute (Task 10) ---

TEST_CASE("webgpu: a dispatch without its bind group is skipped and counted; a draw with a compute pipeline too") {
    Rig r;
    IDevice& dev = *r.dev;
    const auto compute = [&](const char* value) {
        ComputePipelineDesc cd;
        cd.cs = ok(dev.createShader(blob(ShaderStage::Compute, "CSMain",
                                         std::string("@group(3) @binding(0) var<storage, read_write> data : array<f32>;\n"
                                                     "@compute @workgroup_size(1) fn CSMain() { data[0] = ") +
                                             value + "; }",
                                         {resource("data", "storage_rw", 3, 0)})));
        return ok(dev.createComputePipeline(cd));
    };
    const PipelineHandle one = compute("1.0"), half = compute("0.4");
    const PipelineHandle show = ok(r.pipeline(R"(
@group(3) @binding(0) var<storage, read> data : array<f32>;
@fragment fn PSMain() -> @location(0) vec4<f32> { return vec4<f32>(data[0], 0.0, 0.0, 1.0); })",
                                              {resource("data", "storage_ro", 3, 0)}));
    const BufferHandle data = ok(dev.createBuffer({16, BufferUsage::Storage, false, false, {}}));
    const BindGroupHandle write = ok(dev.createBindGroup({one, 3, {{"data", BufferBinding{data}}}}));
    const BindGroupHandle read = ok(dev.createBindGroup({show, 3, {{"data", BufferBinding{data}}}}));

    ICommandList& cmd = dev.beginFrame();
    cmd.setPipeline(one);
    cmd.setBindGroup(3, write);
    cmd.dispatch(1, 1, 1);
    cmd.setPipeline(half); // the groups are to be set again
    cmd.dispatch(1, 1, 1);
    CHECK(dev.validationErrorCount() == 1);
    RenderPassDesc rp;
    rp.colors.push_back({r.target, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 1}});
    cmd.beginRenderPass(rp);
    cmd.setPipeline(show);
    cmd.setBindGroup(3, read);
    cmd.draw(3, 1, 0, 0);
    cmd.setPipeline(one);
    cmd.draw(3, 1, 0, 0);
    CHECK(dev.validationErrorCount() == 2);
    cmd.endRenderPass();
    auto s = dev.submitAndWait();
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == 4);
    CAPTURE(s.error().message);
    CHECK(s.error().message.find("dispatch: bind group space 3 is not set; dispatch skipped") != std::string::npos);
    CHECK(dev.validationErrorCount() == 2); // the frame itself is valid
}

TEST_CASE("webgpu: a storage buffer read by two stages and written by none is legal") {
    Rig r;
    IDevice& dev = *r.dev;
    GraphicsPipelineDesc pd;
    pd.vs = ok(dev.createShader(blob(ShaderStage::Vertex, "VSMain", R"(
@group(3) @binding(0) var<storage, read> data : array<vec4<f32>>;
@vertex fn VSMain(@builtin(vertex_index) i : u32) -> @builtin(position) vec4<f32> { return data[i]; })",
                                     {resource("data", "storage_ro", 3, 0)})));
    pd.ps = ok(dev.createShader(blob(ShaderStage::Fragment, "PSMain", R"(
@group(3) @binding(0) var<storage, read> data : array<vec4<f32>>;
@fragment fn PSMain() -> @location(0) vec4<f32> { return data[3]; })",
                                     {resource("data", "storage_ro", 3, 0)})));
    pd.colorFormats = {Format::RGBA8_UNORM};
    pd.raster.cull = CullMode::None;
    const PipelineHandle p = ok(dev.createGraphicsPipeline(pd));
    const float values[4][4] = {{-1, -1, 0, 1}, {3, -1, 0, 1}, {-1, 3, 0, 1}, {0.2f, 0.4f, 0.6f, 1}};
    const BufferHandle b = ok(dev.createBuffer({sizeof values, BufferUsage::Storage, false, false, {}},
                                               std::as_bytes(std::span(values))));
    const BindGroupHandle g = ok(dev.createBindGroup({p, 3, {{"data", BufferBinding{b}}}}));
    ICommandList& cmd = r.beginPass();
    cmd.setPipeline(p);
    cmd.setBindGroup(3, g);
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    auto s = dev.submitAndWait();
    REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    CHECK((r.pixel(8, 8) == std::array<int, 4>{51, 102, 153, 255}));
    CHECK(dev.validationErrorCount() == 0);
}

// A dispatch that takes some milliseconds, also where the timestamps are rounded.
struct HeavyDispatch {
    PipelineHandle pipeline;
    BindGroupHandle group;
    explicit HeavyDispatch(IDevice& dev) {
        ComputePipelineDesc cd;
        cd.cs = ok(dev.createShader(blob(ShaderStage::Compute, "CSMain", R"(
@group(3) @binding(0) var<storage, read_write> data : array<f32>;
@compute @workgroup_size(64) fn CSMain(@builtin(global_invocation_id) id : vec3<u32>) {
  var x = f32(id.x);
  for (var i = 0u; i < 20000u; i++) { x = sin(x) + 1.0; }
  data[id.x] = x;
})",
                                         {resource("data", "storage_rw", 3, 0)})));
        pipeline = ok(dev.createComputePipeline(cd));
        const BufferHandle b = ok(dev.createBuffer({4 * 65536, BufferUsage::Storage, false, false, {}}));
        group = ok(dev.createBindGroup({pipeline, 3, {{"data", BufferBinding{b}}}}));
    }
    void record(ICommandList& cmd) const {
        cmd.setPipeline(pipeline);
        cmd.setBindGroup(3, group);
        cmd.dispatch(1024, 1, 1);
    }
};

TEST_CASE("webgpu: gpuFrameMs of presented frames comes with a later one, without waiting") {
    Rig r;
    IDevice& dev = *r.dev;
    REQUIRE(dev.caps().timestampQueries);
    const TestWindow window;
    const SwapchainHandle none = ok(dev.createSwapchain(window.desc(0, 0)));
    const HeavyDispatch work(dev);
    for (int frame = 0; frame < 4; ++frame) {
        ICommandList& cmd = dev.beginFrame();
        CAPTURE(frame);
        CHECK((dev.gpuFrameMs() > 0.0) == (frame >= 2)); // beginFrame has waited for the frame before the last
        work.record(cmd);
        auto s = dev.present(none);
        REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
    }
    dev.beginFrame(); // has waited for the third frame
    const double heavy = dev.gpuFrameMs();
    REQUIRE(dev.submitAndWait().has_value()); // an empty frame; both frames in flight are done now
    MESSAGE("gpuFrameMs of a dispatch " << heavy << ", of an empty frame " << dev.gpuFrameMs());
    CHECK(dev.gpuFrameMs() < heavy / 4); // the time of the last frame, not of an earlier one
}

TEST_CASE("webgpu: after a wait without an answer the next frames are valid and have their time") {
    Rig r;
    IDevice& dev = *r.dev;
    const HeavyDispatch work(dev);
    work.record(dev.beginFrame());
    webgpu::failWait(dev);
    auto s = dev.submitAndWait();
    REQUIRE_FALSE(s);
    CHECK(s.error().exitCode == 5);
    for (int frame = 0; frame < 4; ++frame) { // each of the two frames in flight twice
        CAPTURE(frame);
        work.record(dev.beginFrame());
        s = dev.submitAndWait();
        CHECK_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
        CHECK(dev.gpuFrameMs() > 0.0);
    }
    CHECK(dev.validationErrorCount() == 0);
}

// --- swapchain (Task 10) ---

TEST_CASE("webgpu: createSwapchain without a window, with an unknown format; calls with an invalid handle: exit 2") {
    Rig r;
    IDevice& dev = *r.dev;
    const TestWindow window;
    SwapchainDesc sd = window.desc(16, 16);
    sd.nativeWindow = nullptr;
    auto noWindow = dev.createSwapchain(sd);
    REQUIRE_FALSE(noWindow);
    CHECK(noWindow.error().exitCode == 2);
    auto format = dev.createSwapchain(window.desc(16, 16, Format::RGBA16_FLOAT));
    REQUIRE_FALSE(format);
    CHECK(format.error().exitCode == 2);
    CHECK(format.error().message.find("RGBA16_FLOAT") != std::string::npos);
#ifdef _WIN32
    sd = window.desc(16, 16);
    sd.windowSystem = WindowSystem::Xcb;
    auto system = dev.createSwapchain(sd);
    REQUIRE_FALSE(system);
    CHECK(system.error().exitCode == 2);
    CHECK(system.error().message == "webgpu: createSwapchain needs a Win32 window, got xcb");
#endif
    CHECK(dev.resizeSwapchain({}, 1, 1).error().exitCode == 2);
    CHECK(dev.setSwapchainVsync({}, false).error().exitCode == 2);
    auto outside = dev.present(ok(dev.createSwapchain(window.desc(0, 0))));
    REQUIRE_FALSE(outside); // no beginFrame
    CHECK(outside.error().exitCode == 2);
    dev.beginFrame();
    CHECK(dev.acquireNextImage({}).error().exitCode == 2);
    CHECK(dev.present({}).error().exitCode == 2);
    CHECK(dev.submitAndWait().has_value());
    CHECK(dev.validationErrorCount() == 0);
}

#if defined(ENG_TEST_SEES_WINDOW)
TEST_CASE("webgpu: the window shows what was drawn, in every swapchain format, after a resize and without vsync") {
    // BGRA8 is the format of the surface: drawn to directly. RGBA8 goes through a blit, as every format in a browser.
    Format format = Format::BGRA8_SRGB;
    SUBCASE("BGRA8_SRGB") {}
    SUBCASE("BGRA8_UNORM") { format = Format::BGRA8_UNORM; }
    SUBCASE("RGBA8_SRGB") { format = Format::RGBA8_SRGB; }
    SUBCASE("RGBA8_UNORM") { format = Format::RGBA8_UNORM; }
    const std::string formatName = toString(format);
    CAPTURE(formatName);
    Rig r;
    IDevice& dev = *r.dev;
    const TestWindow window;
    // Four quadrants of other colours: a flip, a mirror image and swapped channels are found.
    GraphicsPipelineDesc pd;
    pd.vs = r.vs;
    pd.ps = ok(dev.createShader(blob(ShaderStage::Fragment, "PSMain", R"(
struct S { half : vec4<f32> }
@group(3) @binding(0) var<uniform> Params : S;
@fragment fn PSMain(@builtin(position) p : vec4<f32>) -> @location(0) vec4<f32> {
  return vec4<f32>(select(0.1, 0.8, p.x > Params.half.x), select(0.3, 1.0, p.y > Params.half.y), Params.half.z, 1.0);
})",
                                     {resource("Params", "cbuffer", 3, 0, 16)})));
    pd.colorFormats = {format};
    const PipelineHandle p = ok(dev.createGraphicsPipeline(pd));
    const SwapchainHandle sc = ok(dev.createSwapchain(window.desc(64, 32, format)));
    struct Step {
        uint32_t width, height;
        bool vsync;
        float blue;
    };
    for (const Step& step : {Step{64, 32, true, 0.2f}, Step{100, 50, true, 0.5f}, Step{100, 50, false, 0.9f}}) {
        CAPTURE(step.width);
        CAPTURE(step.vsync);
        window.show(step.width, step.height);
        REQUIRE(dev.resizeSwapchain(sc, step.width, step.height).has_value());
        REQUIRE(dev.setSwapchainVsync(sc, step.vsync).has_value());
        Image drawn;
        for (int frame = 0; frame < 4; ++frame) {
            ICommandList& cmd = dev.beginFrame();
            const TextureHandle image = ok(dev.acquireNextImage(sc));
            REQUIRE(image);
            CHECK((ok(dev.acquireNextImage(sc)) == image)); // the same until present
            const float params[4] = {float(step.width / 2), float(step.height / 2), step.blue, 0};
            const BufferBinding u = dev.allocTransient(16);
            std::memcpy(u.cpu, params, 16);
            const TextureBarrier toRt{image, ResourceState::Undefined, ResourceState::RenderTarget};
            cmd.barrier({&toRt, 1});
            RenderPassDesc rp;
            rp.colors.push_back({image, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 1}});
            cmd.beginRenderPass(rp);
            cmd.setPipeline(p);
            const BindGroupHandle g = ok(dev.createBindGroup({p, 3, {{"Params", u}}}));
            cmd.setBindGroup(3, g);
            cmd.draw(3, 1, 0, 0);
            cmd.endRenderPass();
            dev.destroy(g);
            if (frame == 3) { // the way the renderer takes a screenshot: the image stays acquired over a submitAndWait
                const TextureBarrier toCopy{image, ResourceState::RenderTarget, ResourceState::CopySrc};
                cmd.barrier({&toCopy, 1});
                REQUIRE(dev.submitAndWait().has_value());
                drawn = ok(dev.readback(image));
                dev.beginFrame();
                CHECK((ok(dev.acquireNextImage(sc)) == image));
            }
            auto s = dev.present(sc);
            REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
        }
        REQUIRE(drawn.width == step.width);
        REQUIRE(drawn.height == step.height);
        const auto at = [&](uint32_t x, uint32_t y) {
            const uint8_t* c = &drawn.rgba8[(size_t(y) * drawn.width + x) * 4];
            return uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2];
        };
        CHECK(at(0, 0) != at(step.width - 1, 0));
        CHECK(at(0, 0) != at(0, step.height - 1));
        const bool srgb = format == Format::BGRA8_SRGB || format == Format::RGBA8_SRGB;
        CHECK(std::abs(int(at(0, 0) >> 16) - (srgb ? 89 : 26)) <= 1); // red 0.1
        std::vector<uint32_t> want;
        for (uint32_t y = 0; y < step.height; ++y) {
            for (uint32_t x = 0; x < step.width; ++x) {
                want.push_back(at(x, y));
            }
        }
        checkShown(window, step.width, step.height, want);
    }
    // A window takes a second swapchain after the first one is gone: destroyed, or with its device.
    dev.destroy(sc);
    for (int i = 0; i < 2; ++i) {
        CAPTURE(i);
        const SwapchainHandle again = ok(r.dev->createSwapchain(window.desc(100, 50, format)));
        r.dev->beginFrame();
        CHECK(ok(r.dev->acquireNextImage(again)));
        CHECK(r.dev->present(again).has_value());
        CHECK(r.dev->submitAndWait().has_value());
        CHECK(r.dev->validationErrorCount() == 0);
        if (i == 0) {
            r.dev.reset();
            r.dev = ok(createDevice(currentBackend().desc));
        }
    }
}

TEST_CASE("webgpu: a surface without a texture is configured again once, then it is reported") {
    Format format = Format::BGRA8_UNORM; // direct, except in a browser
    SUBCASE("BGRA8") {}
    SUBCASE("RGBA8, through a blit") { format = Format::RGBA8_UNORM; }
    Rig r;
    IDevice& dev = *r.dev;
    const TestWindow window;
    window.show(8, 8);
    const SwapchainHandle sc = ok(dev.createSwapchain(window.desc(8, 8, format)));
    std::vector<std::string> warnings;
    struct Restore {
        ~Restore() { eng::log::setSink({}); }
    } restore;
    eng::log::setSink([&](eng::log::Level level, std::string_view line) {
        if (level >= eng::log::Level::Warn) {
            warnings.emplace_back(line);
        }
    });
    const auto frame = [&](float red) { // true: the application had an image to draw to
        ICommandList& cmd = dev.beginFrame();
        const TextureHandle image = ok(dev.acquireNextImage(sc));
        if (image) {
            const TextureBarrier toRt{image, ResourceState::Undefined, ResourceState::RenderTarget};
            cmd.barrier({&toRt, 1});
            RenderPassDesc rp;
            rp.colors.push_back({image, LoadOp::Clear, StoreOp::Store, {red, 0, 0, 1}});
            cmd.beginRenderPass(rp);
            cmd.endRenderPass();
        }
        auto s = dev.present(sc);
        REQUIRE_MESSAGE(s.has_value(), (s ? std::string() : s.error().message));
        return bool(image);
    };
    CHECK(frame(1.0f));
    checkShown(window, 8, 8, std::vector<uint32_t>(64, 0xFF0000));
    webgpu::failSurface(dev, sc, 1);
    CHECK(frame(0.0f)); // this very frame is shown
    checkShown(window, 8, 8, std::vector<uint32_t>(64, 0x000000));
    CHECK(warnings.empty());
    webgpu::failSurface(dev, sc, 4); // two frames
    (void)frame(1.0f);
    (void)frame(1.0f);
    REQUIRE(warnings.size() == 1); // once, not every frame
    CHECK(warnings[0].find("no texture") != std::string::npos);
    webgpu::failSurface(dev, SwapchainHandle{}, 1); // no swapchain: ignored
    CHECK(frame(0.2f)); // it comes back
    checkShown(window, 8, 8, std::vector<uint32_t>(64, 0x330000));
    CHECK(warnings.size() == 1);
    CHECK(dev.submitAndWait().has_value());
    CHECK(dev.validationErrorCount() == 0);
}
#endif

TEST_CASE("webgpu: a resize frees the bind groups that hold the old swapchain image") {
    // RGBA8: the image is a texture of the backend, which a shader can read.
    Rig r;
    IDevice& dev = *r.dev;
    const TestWindow window;
    const SwapchainHandle sc = ok(dev.createSwapchain(window.desc(16, 16, Format::RGBA8_UNORM)));
    ReflectedResource tex = resource("image", "texture", 2, 0);
    tex.dim = TextureDim::Tex2D;
    tex.sample = TextureSample::Float;
    const PipelineHandle p = ok(r.pipeline(R"(
@group(2) @binding(0) var image : texture_2d<f32>;
@fragment fn PSMain() -> @location(0) vec4<f32> { return textureLoad(image, vec2<i32>(0, 0), 0); })",
                                           {tex}));
    const size_t before = webgpu::objectCounts(dev).bindGroups;
    dev.beginFrame();
    const BindGroupHandle g = ok(dev.createBindGroup({p, 2, {{"image", ok(dev.acquireNextImage(sc))}}}));
    CHECK(webgpu::objectCounts(dev).bindGroups == before + 1);
    dev.destroy(g);
    CHECK(dev.submitAndWait().has_value());
    REQUIRE(dev.resizeSwapchain(sc, 32, 16).has_value());
    CHECK(webgpu::objectCounts(dev).bindGroups == before);
    CHECK(dev.submitAndWait().has_value());
    CHECK(dev.validationErrorCount() == 0);
}

TEST_CASE("webgpu: a swapchain of size 0 has no image until it is resized") {
    Rig r;
    IDevice& dev = *r.dev;
    const TestWindow window;
    const SwapchainHandle sc = ok(dev.createSwapchain(window.desc(0, 0)));
    dev.beginFrame();
    CHECK_FALSE(ok(dev.acquireNextImage(sc)));
    CHECK(dev.present(sc).has_value());
    REQUIRE(dev.resizeSwapchain(sc, 0, 20).has_value()); // minimised: nothing changes
    REQUIRE(dev.setSwapchainVsync(sc, false).has_value());
    REQUIRE(dev.resizeSwapchain(sc, 64, 32).has_value());
    dev.beginFrame();
    CHECK(ok(dev.acquireNextImage(sc)));
    CHECK(dev.present(sc).has_value());
    CHECK(dev.submitAndWait().has_value());
    CHECK(dev.validationErrorCount() == 0);
}

} // TEST_SUITE
#endif
