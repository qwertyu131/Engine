// D3D12-only RHI tests (plan F7 Task 2).
//   rhi.d3d12.core     ctest unit.rhi.d3d12-core (hardware) and unit.rhi.d3d12-warp-core (WARP): clears, uploads and
//                      readback, subresource attachments, state tracking, deferred destruction with the debug layer's
//                      live-object report at teardown, the validation hook on a native barrier misuse, process-wide
//                      validation settings;
//   rhi.d3d12.removed  ctest unit.rhi.d3d12-removed, its own process (Review Focus 3): ID3D12Device5::RemoveDevice()
//                      ends in Error{5} without a hang, a crash at teardown or a false exit 4.
#if defined(ENG_RHI_HAS_D3D12)
#include "rhi/Rhi.h"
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
#include <memory>
#include <span>
#include <string>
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

} // namespace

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
