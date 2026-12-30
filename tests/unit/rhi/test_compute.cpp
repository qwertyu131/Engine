// Compute pipelines, buffer barriers, premultiplied blending (plan F6b Task 2).
//
// The shaders are shaders/test/{compute_fill,compute_probe,buffer_view}.hlsl. The RHI reads back textures only, so a
// storage buffer is checked through buffer_view.hlsl PSMain: element y * width + x as one RGBA8 texel. Every expected
// value is computed here from the shader's formula. The device suites run on vulkan (with synchronization validation),
// d3d11, d3d11-warp, d3d12 and d3d12-warp (GPU-based validation) and gles-es320; validation must stay at 0.
#include "rhi/Rhi.h"
#include "rhi/ShaderLibrary.h"

#include <doctest/doctest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "RhiTestEnv.h"

#if defined(ENG_RHI_HAS_D3D12)
#include "rhi/d3d12/D3D12Testing.h"
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

using namespace eng::rhi;
using eng::rhi::test::currentBackend;
using eng::rhi::test::shaderLibDir;

namespace {

constexpr uint32_t kElements = 100000; // 400 x 250 texels
constexpr uint32_t kViewWidth = 400;

template <class T>
T must(Result<T> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
    return std::move(*r);
}
void must(Result<void> r) {
    REQUIRE_MESSAGE(r.has_value(), (r ? std::string() : r.error().message));
}

std::unique_ptr<IDevice> makeDevice() {
    return must(createDevice(currentBackend().desc));
}

ShaderHandle loadShader(IDevice& d, const char* shader, const char* entry) {
    return must(d.createShader(must(ShaderLibrary::load(shaderLibDir(), shader, entry, d.caps(), "default"))));
}

PipelineHandle computePipeline(IDevice& d, const char* shader, const char* entry) {
    ComputePipelineDesc pd;
    pd.cs = loadShader(d, shader, entry);
    pd.debugName = entry;
    return must(d.createComputePipeline(pd));
}

PipelineHandle viewPipeline(IDevice& d, const char* vs, const char* ps, BlendState blend = {}) {
    GraphicsPipelineDesc pd;
    pd.vs = loadShader(d, "buffer_view", vs);
    pd.ps = loadShader(d, "buffer_view", ps);
    pd.colorFormats = {Format::RGBA8_UNORM};
    pd.blend = {blend};
    pd.raster.cull = CullMode::None;
    return must(d.createGraphicsPipeline(pd));
}

BufferHandle storageBuffer(IDevice& d, uint64_t bytes, std::span<const std::byte> init = {}) {
    BufferDesc bd;
    bd.size = bytes;
    bd.usage = BufferUsage::Storage;
    bd.debugName = "compute test storage";
    return must(d.createBuffer(bd, init));
}

TextureHandle target(IDevice& d, uint32_t w, uint32_t h) {
    TextureDesc td;
    td.width = w;
    td.height = h;
    td.format = Format::RGBA8_UNORM;
    td.usage = TextureUsage::RenderTarget | TextureUsage::CopySrc;
    return must(d.createTexture(td));
}

template <class T>
BufferBinding transient(IDevice& d, const T& value) {
    const BufferBinding b = d.allocTransient(sizeof(T));
    REQUIRE(b.buffer);
    std::memcpy(b.cpu, &value, sizeof(T));
    return b;
}

BufferBinding whole(BufferHandle b) {
    BufferBinding bb;
    bb.buffer = b;
    return bb;
}

// Creates the group, binds it, and destroys it (deferred until the GPU is done with the frame).
void bind(IDevice& d, ICommandList& cmd, PipelineHandle p, std::vector<BindGroupEntry> entries) {
    BindGroupDesc g;
    g.pipeline = p;
    g.space = 3;
    g.entries = std::move(entries);
    const BindGroupHandle group = must(d.createBindGroup(g));
    cmd.setBindGroup(3, group);
    d.destroy(group);
}

void bufferBarrier(ICommandList& cmd, BufferHandle b, BufferState before, BufferState after) {
    const BufferBarrier bb{b, before, after};
    cmd.barrier(std::span<const BufferBarrier>(&bb, 1));
}

struct ViewParams {
    uint32_t params[4];
    float color[4];
};

void beginTarget(ICommandList& cmd, TextureHandle t, uint32_t w, uint32_t h, std::array<float, 4> clear = {0, 0, 0, 0}) {
    const TextureBarrier toRt{t, ResourceState::Undefined, ResourceState::RenderTarget};
    cmd.barrier(std::span<const TextureBarrier>(&toRt, 1));
    RenderPassDesc rp;
    rp.colors.push_back({t, LoadOp::Clear, StoreOp::Store, {clear[0], clear[1], clear[2], clear[3]}});
    cmd.beginRenderPass(rp);
    cmd.setViewport({0, 0, float(w), float(h), 0, 1});
    cmd.setScissor({0, 0, w, h});
}

void endTarget(ICommandList& cmd, TextureHandle t) {
    cmd.endRenderPass();
    const TextureBarrier toCopy{t, ResourceState::RenderTarget, ResourceState::CopySrc};
    cmd.barrier(std::span<const TextureBarrier>(&toCopy, 1));
}

// Records the view pass of the first `count` elements of `b` (state ShaderRead).
TextureHandle recordView(IDevice& d, ICommandList& cmd, PipelineHandle view, BufferHandle b, uint32_t count) {
    const uint32_t h = (count + kViewWidth - 1) / kViewWidth;
    const TextureHandle t = target(d, kViewWidth, h);
    beginTarget(cmd, t, kViewWidth, h);
    cmd.setPipeline(view);
    bind(d, cmd, view, {{"ViewParams", transient(d, ViewParams{{kViewWidth, count, 0, 0}, {}})}, {"viewValues", whole(b)}});
    cmd.draw(3, 1, 0, 0);
    endTarget(cmd, t);
    return t;
}

std::vector<uint32_t> readElements(IDevice& d, TextureHandle t, uint32_t count) {
    const Image img = must(d.readback(t));
    REQUIRE(img.rgba8.size() >= size_t(count) * 4);
    std::vector<uint32_t> out(count);
    std::memcpy(out.data(), img.rgba8.data(), size_t(count) * 4); // little endian: red = byte 0
    return out;
}

struct Mismatch {
    size_t count = 0;
    size_t first = 0;
};
Mismatch compare(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want) {
    REQUIRE(got.size() == want.size());
    Mismatch m;
    for (size_t i = 0; i < got.size(); ++i) {
        if (got[i] != want[i] && m.count++ == 0) {
            m.first = i;
        }
    }
    return m;
}
void checkEqual(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want) {
    const Mismatch m = compare(got, want);
    CAPTURE(m.first);
    CAPTURE(got[m.first]);
    CAPTURE(want[m.first]);
    CHECK(m.count == 0);
}

struct FillParams {
    uint32_t count, multiplier, offset, pad;
};

constexpr uint32_t groups(uint32_t n, uint32_t perGroup) {
    return (n + perGroup - 1) / perGroup;
}

// The C++ reference of compute_probe.hlsl CSDistance: every operation is one IEEE single operation (no contraction).
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#elif defined(_MSC_VER)
#pragma fp_contract(off)
#endif
float worldAxis(const float* row, const float* p) {
    const float a = row[0] * p[0];
    const float b = row[1] * p[1];
    const float c = row[2] * p[2];
    const float ab = a + b;
    const float abc = ab + c;
    return abc + row[3];
}
float distanceSquared(const float* rows, const float* camera, const float* p) {
    const float dx = worldAxis(rows, p) - camera[0];
    const float dy = worldAxis(rows + 4, p) - camera[1];
    const float dz = worldAxis(rows + 8, p) - camera[2];
    const float xx = dx * dx;
    const float yy = dy * dy;
    const float zz = dz * dz;
    const float xy = xx + yy;
    return xy + zz;
}

struct ProbeParams {
    float rows[12][4];
    float camera[4];
    uint32_t count[4];
};

#if defined(_WIN32) || defined(__EMSCRIPTEN__)
#define ENG_TEST_HAS_WINDOW 1
// A hidden window, or the canvas of the test page (plan F10 Task 12), for a swapchain of size 0: present() then ends a frame
// without waiting for the GPU.
struct HiddenWindow {
#ifdef _WIN32
    static constexpr WindowSystem kSystem = WindowSystem::Win32; // plan F12 Task 1; the viewer tests cover Default
    HWND hwnd = CreateWindowExW(0, L"STATIC", L"compute test", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    ~HiddenWindow() {
        if (hwnd) {
            DestroyWindow(hwnd);
        }
    }
#else
    static constexpr WindowSystem kSystem = WindowSystem::Default;
    char hwnd[8] = "#canvas";
#endif
};
#endif

} // namespace

TEST_SUITE("rhi.device") {

TEST_CASE("compute: a dispatch with allocTransient uniforms fills 100,000 elements; a second dispatch reads and "
          "rewrites them after a ShaderWrite -> ShaderWrite barrier") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    REQUIRE(d.caps().computeShaders);
    const PipelineHandle fill = computePipeline(d, "compute_fill", "CSFill");
    const PipelineHandle modify = computePipeline(d, "compute_fill", "CSModify");
    const PipelineHandle view = viewPipeline(d, "VSMain", "PSMain");
    const BufferHandle b = storageBuffer(d, uint64_t(kElements) * 4);
    const BufferHandle twice = storageBuffer(d, uint64_t(kElements) * 4);

    ICommandList& cmd = d.beginFrame();
    bufferBarrier(cmd, b, BufferState::ShaderRead, BufferState::ShaderWrite);
    bufferBarrier(cmd, twice, BufferState::ShaderRead, BufferState::ShaderWrite);
    cmd.setPipeline(fill);
    bind(d, cmd, fill, {{"FillParams", transient(d, FillParams{kElements, 2654435761u, 0, 0})}, {"fillOutput", whole(b)}});
    cmd.dispatch(groups(kElements, 64), 1, 1);
    // Another transient range and another buffer, same pipeline and frame.
    bind(d, cmd, fill, {{"FillParams", transient(d, FillParams{kElements, 7u, 11u, 0})}, {"fillOutput", whole(twice)}});
    cmd.dispatch(groups(kElements, 64), 1, 1);
    bufferBarrier(cmd, twice, BufferState::ShaderWrite, BufferState::ShaderWrite);
    cmd.setPipeline(modify);
    bind(d, cmd, modify, {{"FillParams", transient(d, FillParams{kElements, 0, 0, 0})}, {"fillOutput", whole(twice)}});
    cmd.dispatch(groups(kElements, 64), 1, 1);
    // The group stays bound: the same pipeline runs again without another setBindGroup.
    bufferBarrier(cmd, twice, BufferState::ShaderWrite, BufferState::ShaderWrite);
    cmd.dispatch(groups(kElements, 64), 1, 1);
    bufferBarrier(cmd, b, BufferState::ShaderWrite, BufferState::ShaderRead);
    bufferBarrier(cmd, twice, BufferState::ShaderWrite, BufferState::ShaderRead);
    const TextureHandle t0 = recordView(d, cmd, view, b, kElements);
    const TextureHandle t1 = recordView(d, cmd, view, twice, kElements);
    must(d.submitAndWait());

    std::vector<uint32_t> want(kElements), wantTwice(kElements);
    for (uint32_t i = 0; i < kElements; ++i) {
        want[i] = i * 2654435761u;
        const uint32_t once = (i * 7u + 11u) * 3u + i;
        wantTwice[i] = once * 3u + i;
    }
    checkEqual(readElements(d, t0, kElements), want);
    checkEqual(readElements(d, t1, kElements), wantTwice);
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("compute: a draw reads what a dispatch wrote after an earlier draw with the same bind group") {
    // The group is bound before the first draw and only named again after the dispatches, so a backend that skips the bind of
    // a bound group must still let the draw see the new data (D3D12: the root argument promises static data while it is set).
    auto dev = makeDevice();
    IDevice& d = *dev;
    const PipelineHandle fill = computePipeline(d, "compute_fill", "CSFill");
    const PipelineHandle view = viewPipeline(d, "VSValue", "PSValue");
    const uint32_t first = 0xFF102030u;
    const BufferHandle b = storageBuffer(d, 4, std::as_bytes(std::span<const uint32_t>(&first, 1)));
    BindGroupDesc g;
    g.pipeline = view;
    g.space = 3;
    g.entries = {{"viewValues", whole(b)}};
    const BindGroupHandle group = must(d.createBindGroup(g));
    constexpr uint32_t kDraws = 4, kSize = 8;
    const auto value = [&](uint32_t i) { return first + i * 0x00112233u; };
    std::vector<TextureHandle> targets;
#if defined(ENG_RHI_HAS_D3D12)
    // The driver may show the new data also through an old argument, so the count says what the pixels cannot.
    const bool d3d12 = currentBackend().desc.backend == Backend::D3D12;
    const uint64_t setsBefore = d3d12 ? d3d12::drawRootArgumentSets(d) : 0;
#endif
    ICommandList& cmd = d.beginFrame();
    for (uint32_t i = 0; i < kDraws; ++i) {
        if (i > 0) {
            bufferBarrier(cmd, b, BufferState::ShaderRead, BufferState::ShaderWrite);
            cmd.setPipeline(fill);
            bind(d, cmd, fill, {{"FillParams", transient(d, FillParams{1, 0, value(i), 0})}, {"fillOutput", whole(b)}});
            cmd.dispatch(1, 1, 1);
            bufferBarrier(cmd, b, BufferState::ShaderWrite, BufferState::ShaderRead);
        }
        targets.push_back(target(d, kSize, kSize));
        beginTarget(cmd, targets[i], kSize, kSize);
        cmd.setPipeline(view);
        cmd.setBindGroup(3, group);
        cmd.draw(3, 1, 0, 0);
        endTarget(cmd, targets[i]);
    }
#if defined(ENG_RHI_HAS_D3D12)
    if (d3d12) { // one group: set for the first draw, and again after each dispatch
        CHECK(d3d12::drawRootArgumentSets(d) - setsBefore == kDraws);
    }
#endif
    must(d.submitAndWait());
    for (uint32_t i = 0; i < kDraws; ++i) {
        CAPTURE(i);
        const std::vector<uint32_t> px = readElements(d, targets[i], kSize * kSize);
        checkEqual(px, std::vector<uint32_t>(px.size(), value(i)));
    }
    CHECK(d.validationErrorCount() == 0);
}

#if defined(ENG_TEST_HAS_WINDOW)
TEST_CASE("compute: a draw's vertex stage reads what a dispatch wrote in the same frame, 10 frames, 2 in flight") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    HiddenWindow window;
    REQUIRE(window.hwnd != nullptr);
    SwapchainDesc sd;
    sd.nativeWindow = window.hwnd;
    sd.windowSystem = HiddenWindow::kSystem;
    sd.vsync = false;
    const SwapchainHandle swapchain = must(d.createSwapchain(sd)); // size 0: present() only submits
    const PipelineHandle fill = computePipeline(d, "compute_fill", "CSFill");
    const PipelineHandle view = viewPipeline(d, "VSValue", "PSValue");
    const BufferHandle b = storageBuffer(d, 256);
    constexpr uint32_t kFrames = 10, kSize = 8;
    std::vector<TextureHandle> targets;
    for (uint32_t f = 0; f < kFrames; ++f) {
        targets.push_back(target(d, kSize, kSize));
    }
    const auto value = [](uint32_t f) { return 0xFF000000u | (f * 20u + 5u) | ((250u - f * 9u) << 8) | ((f * f) << 16); };
    for (uint32_t f = 0; f < kFrames; ++f) {
        ICommandList& cmd = d.beginFrame();
        // The previous frame left the buffer in ShaderRead and may still be reading it.
        bufferBarrier(cmd, b, BufferState::ShaderRead, BufferState::ShaderWrite);
        cmd.setPipeline(fill);
        bind(d, cmd, fill, {{"FillParams", transient(d, FillParams{64, 0, value(f), 0})}, {"fillOutput", whole(b)}});
        cmd.dispatch(1, 1, 1);
        bufferBarrier(cmd, b, BufferState::ShaderWrite, BufferState::ShaderRead);
        beginTarget(cmd, targets[f], kSize, kSize);
        cmd.setPipeline(view);
        bind(d, cmd, view, {{"viewValues", whole(b)}});
        cmd.draw(3, 1, 0, 0);
        endTarget(cmd, targets[f]);
        must(d.present(swapchain));
    }
    d.beginFrame();
    must(d.submitAndWait());
    for (uint32_t f = 0; f < kFrames; ++f) {
        CAPTURE(f);
        const std::vector<uint32_t> px = readElements(d, targets[f], kSize * kSize);
        checkEqual(px, std::vector<uint32_t>(px.size(), value(f)));
    }
    CHECK(d.validationErrorCount() == 0);
    d.destroy(swapchain);
}
#endif

TEST_CASE("compute probe: `precise` d2 of 100,000 random inputs is bit-exact with C++; a groupshared InterlockedOr "
          "mask of 1024 elements") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    const PipelineHandle distance = computePipeline(d, "compute_probe", "CSDistance");
    const PipelineHandle mask = computePipeline(d, "compute_probe", "CSMask");
    const PipelineHandle view = viewPipeline(d, "VSMain", "PSMain");

    // Signed values with exponents spread over 2^-12 .. 2^12: contraction or reassociation changes many low bits. No
    // product comes near the denormal range (GPUs may flush it).
    std::mt19937 rng(20261222u);
    const auto draw = [&](int lo, int hi) {
        const float m = 1.0f + float(rng() & 0x7FFFFFu) / 8388608.0f;
        const float v = std::ldexp(m, lo + int(rng() % uint32_t(hi - lo + 1)));
        return (rng() & 1u) != 0 ? -v : v;
    };
    ProbeParams pp{};
    for (auto& row : pp.rows) {
        for (int c = 0; c < 3; ++c) {
            row[c] = draw(-3, 1);
        }
        row[3] = draw(-2, 6);
    }
    for (int c = 0; c < 3; ++c) {
        pp.camera[c] = draw(-2, 6);
    }
    pp.count[0] = kElements;
    std::vector<float> positions(size_t(kElements) * 4, 0.0f);
    std::vector<uint32_t> want(kElements);
    size_t fusedDiffers = 0;
    for (uint32_t i = 0; i < kElements; ++i) {
        float* p = &positions[size_t(i) * 4];
        for (int c = 0; c < 3; ++c) {
            p[c] = draw(-12, 12);
        }
        const float* rows = &pp.rows[(i & 3u) * 3u][0];
        want[i] = std::bit_cast<uint32_t>(distanceSquared(rows, pp.camera, p));
        // What a multiply-add contraction would give: proves that the inputs can tell the two apart.
        const auto fused = [&](const float* r) { return std::fma(r[2], p[2], std::fma(r[1], p[1], r[0] * p[0])) + r[3]; };
        const float dx = fused(rows) - pp.camera[0], dy = fused(rows + 4) - pp.camera[1], dz = fused(rows + 8) - pp.camera[2];
        fusedDiffers += std::bit_cast<uint32_t>(std::fma(dz, dz, std::fma(dy, dy, dx * dx))) != want[i] ? 1u : 0u;
    }
    CHECK(fusedDiffers > kElements / 4);

    constexpr uint32_t kMaskElements = 1024;
    std::vector<float> flags(size_t(kMaskElements) * 4, 0.0f);
    std::vector<uint32_t> wantMask(kMaskElements / 32, 0u);
    for (uint32_t i = 0; i < kMaskElements; ++i) {
        if ((rng() & 1u) != 0) {
            flags[size_t(i) * 4] = 1.0f;
            wantMask[i / 32] |= 1u << (i % 32);
        }
    }
    const BufferHandle input = storageBuffer(d, positions.size() * 4, std::as_bytes(std::span(positions)));
    const BufferHandle flagInput = storageBuffer(d, flags.size() * 4, std::as_bytes(std::span(flags)));
    const BufferHandle output = storageBuffer(d, uint64_t(kElements) * 4);
    const BufferHandle maskOutput = storageBuffer(d, wantMask.size() * 4);

    ICommandList& cmd = d.beginFrame();
    bufferBarrier(cmd, output, BufferState::ShaderRead, BufferState::ShaderWrite);
    bufferBarrier(cmd, maskOutput, BufferState::ShaderRead, BufferState::ShaderWrite);
    cmd.setPipeline(distance);
    bind(d, cmd, distance,
         {{"ProbeParams", transient(d, pp)}, {"probeInput", whole(input)}, {"probeOutput", whole(output)}});
    cmd.dispatch(groups(kElements, 64), 1, 1);
    cmd.setPipeline(mask);
    bind(d, cmd, mask, {{"probeInput", whole(flagInput)}, {"probeOutput", whole(maskOutput)}});
    cmd.dispatch(1, 1, 1);
    bufferBarrier(cmd, output, BufferState::ShaderWrite, BufferState::ShaderRead);
    bufferBarrier(cmd, maskOutput, BufferState::ShaderWrite, BufferState::ShaderRead);
    const TextureHandle t = recordView(d, cmd, view, output, kElements);
    const TextureHandle tm = recordView(d, cmd, view, maskOutput, uint32_t(wantMask.size()));
    must(d.submitAndWait());

    const Mismatch m = compare(readElements(d, t, kElements), want);
    MESSAGE("probe ", currentBackend().name, ": precise d2: ", kElements - m.count, " / ", kElements,
            " bit-exact (a fused multiply-add would change ", fusedDiffers, ")");
    if (std::string_view(currentBackend().name) == "d3d12-warp") {
        // The D3D12 version of WARP contracts multiply-adds that the DXIL marks precise: `dxc -dumpbin` of CSDistance lists
        // only fmul / fadd / fsub without fast-math flags and no FMad (the D3D11 version of WARP and the GPU are exact).
        // Measured: 33492 elements differ, the FMA model above predicts 30661; the bound leaves a quarter over the model.
        CHECK(m.count <= fusedDiffers + fusedDiffers / 4);
    } else {
        checkEqual(readElements(d, t, kElements), want);
    }
    checkEqual(readElements(d, tm, uint32_t(wantMask.size())), wantMask);
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("premultiplied blending: (0.25, 0, 0, 0.5) over (0, 1, 0, 1) = (64, 128, 0, 255)") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    const PipelineHandle premultiplied = viewPipeline(d, "VSMain", "PSColor", BlendState{true, true});
    const PipelineHandle straight = viewPipeline(d, "VSMain", "PSColor", BlendState{true});
    constexpr uint32_t kSize = 4;
    const TextureHandle t = target(d, kSize, kSize), s = target(d, kSize, kSize);
    ICommandList& cmd = d.beginFrame();
    for (const auto& [texture, pipeline] : {std::pair{t, premultiplied}, std::pair{s, straight}}) {
        beginTarget(cmd, texture, kSize, kSize, {0, 1, 0, 1});
        cmd.setPipeline(pipeline);
        bind(d, cmd, pipeline, {{"ViewParams", transient(d, ViewParams{{}, {0.25f, 0.0f, 0.0f, 0.5f}})}});
        cmd.draw(3, 1, 0, 0);
        endTarget(cmd, texture);
    }
    must(d.submitAndWait());
    const auto check = [&](TextureHandle h, std::array<int, 4> want) {
        const Image img = must(d.readback(h));
        for (size_t c = 0; c < 4; ++c) {
            CAPTURE(c);
            CHECK(std::abs(int(img.rgba8[c]) - want[c]) <= 1);
        }
    };
    check(t, {64, 128, 0, 255});
    // Straight alpha keeps its meaning: rgb 0.25 * 0.5, alpha 0.5 + 1 * 0.5.
    check(s, {32, 128, 0, 255});
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("compute errors: a vertex shader in createComputePipeline, a compute shader in createGraphicsPipeline, "
          "dynamic and host-visible buffers as compute output: exit 2") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    ComputePipelineDesc cd;
    cd.cs = loadShader(d, "buffer_view", "VSMain");
    auto notCompute = d.createComputePipeline(cd);
    REQUIRE_FALSE(notCompute.has_value());
    CHECK(notCompute.error().exitCode == 2);
    auto null = d.createComputePipeline({});
    REQUIRE_FALSE(null.has_value());
    CHECK(null.error().exitCode == 2);
    GraphicsPipelineDesc gd;
    gd.vs = loadShader(d, "compute_fill", "CSFill");
    gd.ps = loadShader(d, "buffer_view", "PSMain");
    gd.colorFormats = {Format::RGBA8_UNORM};
    auto notGraphics = d.createGraphicsPipeline(gd);
    REQUIRE_FALSE(notGraphics.has_value());
    CHECK(notGraphics.error().exitCode == 2);

    const PipelineHandle fill = computePipeline(d, "compute_fill", "CSFill");
    BufferDesc ud;
    ud.size = 256;
    ud.usage = BufferUsage::Uniform;
    const BufferHandle params = must(d.createBuffer(ud));
    for (const bool dynamic : {true, false}) {
        CAPTURE(dynamic);
        BufferDesc bd;
        bd.size = 256;
        bd.usage = BufferUsage::Storage;
        bd.dynamic = dynamic;
        bd.hostVisible = !dynamic;
        const BufferHandle b = must(d.createBuffer(bd));
        BindGroupDesc g;
        g.pipeline = fill;
        g.space = 3;
        g.entries = {{"FillParams", whole(params)}, {"fillOutput", whole(b)}};
        auto group = d.createBindGroup(g);
        REQUIRE_FALSE(group.has_value());
        CHECK(group.error().exitCode == 2);
        CHECK(group.error().message == "bind group space 3 entry fillOutput: a dynamic or host-visible buffer is not "
                                       "compute-writable");
    }
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("compute errors: a dispatch without its bind group after any setPipeline (compute, graphics, the same compute "
          "pipeline) is skipped and reported, exit 4") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    const PipelineHandle fill = computePipeline(d, "compute_fill", "CSFill");
    const PipelineHandle view = viewPipeline(d, "VSMain", "PSMain");
    const BufferHandle b = storageBuffer(d, kElements * 4);
    const auto bindFill = [&](ICommandList& cmd, uint32_t multiplier) {
        bind(d, cmd, fill, {{"FillParams", transient(d, FillParams{kElements, multiplier, 0, 0})}, {"fillOutput", whole(b)}});
    };
    bool viaGraphics = false;
    SUBCASE("a graphics pipeline in between") { viaGraphics = true; }
    SUBCASE("the same pipeline set twice") {}
    ICommandList& cmd = d.beginFrame();
    bufferBarrier(cmd, b, BufferState::ShaderRead, BufferState::ShaderWrite);
    cmd.setPipeline(fill);
    bindFill(cmd, 1);
    cmd.dispatch(groups(kElements, 64), 1, 1);
    bufferBarrier(cmd, b, BufferState::ShaderWrite, BufferState::ShaderWrite);
    if (viaGraphics) {
        cmd.setPipeline(view);
    }
    cmd.setPipeline(fill);
    CHECK(d.validationErrorCount() == 0);
    cmd.dispatch(groups(kElements, 64), 1, 1);
    CHECK(d.validationErrorCount() == 1);
    // With the group set again the same command list works.
    bindFill(cmd, 1);
    cmd.dispatch(groups(kElements, 64), 1, 1);
    bufferBarrier(cmd, b, BufferState::ShaderWrite, BufferState::ShaderRead);
    CHECK(d.validationErrorCount() == 1);
    auto r = d.submitAndWait();
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == kExitValidation);
    CHECK(r.error().message.find("ERROR rhi dispatch: bind group space 3 is not set; dispatch skipped") != std::string::npos);
}

TEST_CASE("compute errors: a dispatch without a compute pipeline is skipped and reported, exit 4") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    const PipelineHandle view = viewPipeline(d, "VSMain", "PSMain");
    ICommandList& cmd = d.beginFrame();
    SUBCASE("no pipeline") {}
    SUBCASE("a graphics pipeline") { cmd.setPipeline(view); }
    cmd.dispatch(1, 1, 1);
    CHECK(d.validationErrorCount() == 1);
    auto r = d.submitAndWait();
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == kExitValidation);
    CHECK(r.error().message.find("ERROR rhi dispatch without a compute pipeline (setPipeline first); dispatch skipped") !=
          std::string::npos);
}

} // TEST_SUITE

TEST_SUITE("rhi.layout") {

TEST_CASE("deriveBindGroupLayouts(cs): one layout per space, only the compute stage used") {
    ShaderReflection cs;
    ReflectedResource in, out;
    in.name = "input";
    in.kind = "storage_ro";
    in.space = 3;
    in.index = 1;
    in.arraySize = 1;
    in.registerClass = 't';
    in.registerSlot = 0;
    out.name = "output";
    out.kind = "storage_rw";
    out.space = 3;
    out.index = 0;
    out.arraySize = 1;
    out.registerClass = 'u';
    out.registerSlot = 2;
    cs.resources = {in, out};
    const auto layouts = must(deriveBindGroupLayouts(cs));
    REQUIRE(layouts.size() == 1);
    CHECK(layouts[0].space == 3);
    REQUIRE(layouts[0].entries.size() == 2);
    const BindGroupLayoutEntry& first = layouts[0].entries[0];
    CHECK(first.name == "output"); // sorted by index
    CHECK((first.kind == BindingKind::StorageBufferRW));
    CHECK_FALSE(first.stages[kStageVertex].used);
    CHECK_FALSE(first.stages[kStageFragment].used);
    CHECK(first.stages[kStageCompute].used);
    CHECK(first.stages[kStageCompute].registerClass == 'u');
    CHECK(first.stages[kStageCompute].registerSlot == 2);
}

} // TEST_SUITE

TEST_SUITE("rhi.t0") {

TEST_CASE("FL10_0: an SM 5.0 compute pipeline is rejected with the tier named, before the driver sees it") {
    auto dev = makeDevice();
    ComputePipelineDesc cd;
    cd.cs = loadShader(*dev, "compute_fill", "CSFill");
    auto p = dev->createComputePipeline(cd);
    REQUIRE_FALSE(p.has_value());
    CHECK(p.error().exitCode == kExitNoBackend);
    CHECK(p.error().message == "pipeline needs TIER 1, device is TIER 0");
    CHECK(dev->validationErrorCount() == 0);
}

} // TEST_SUITE
