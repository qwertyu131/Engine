// Foreign access (plan F9 Task 2, engine/rhi/Foreign.h): native code that records into the RHI's command list, the compute
// texture states, deferred releases, sampler bias, and what a library needs of a Vulkan device.
//
// Suite rhi.foreign: ctest unit.rhi.foreign.<vulkan | d3d11 | d3d11-warp | d3d12 | d3d12-warp | metal>, validation on (Vulkan:
// synchronization validation, D3D12: GPU-based validation). The native code below stands for an upscaler SDK.
#include "rhi/Foreign.h"
#include "rhi/Rhi.h"
#include "rhi/ShaderLibrary.h"

#include <doctest/doctest.h>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <d3d11.h>
#include <d3d12.h>
#include <windows.h>
#include <wrl/client.h>
#endif
#if defined(ENG_RHI_HAS_D3D12)
#include "rhi/d3d12/D3D12Teardown.h"
#endif
#if defined(ENG_RHI_HAS_VULKAN)
#include "rhi/vulkan/VkNeeds.h"
#include "rhi/vulkan/VkTesting.h"

#include <volk.h>
#endif
#if defined(ENG_RHI_HAS_METAL)
#include "MetalNative.h"
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "RhiTestEnv.h"

using namespace eng::rhi;
using eng::rhi::test::currentBackend;
using eng::rhi::test::shaderLibDir;
#ifdef _WIN32
using Microsoft::WRL::ComPtr;
#endif

namespace {

using Color = std::array<float, 4>;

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

IForeignAccess& foreignOf(IDevice& d) {
    REQUIRE(d.foreign() != nullptr);
    return *d.foreign();
}

ShaderHandle shader(IDevice& d, const char* entry) {
    return must(d.createShader(
        must(ShaderLibrary::load(eng::rhi::pathFromUtf8(ENG_TEST_RHI_SHADER_DIR), "foreign_test", entry, d.caps().backend, "default"))));
}

PipelineHandle drawPipeline(IDevice& d, const char* ps, Format color = Format::RGBA8_UNORM, Format depth = Format::Unknown) {
    GraphicsPipelineDesc pd;
    pd.vs = shader(d, "VSMain");
    pd.ps = shader(d, ps);
    pd.colorFormats = {color};
    pd.depthFormat = depth;
    pd.depth = {depth != Format::Unknown, false, CompareOp::Equal};
    return must(d.createGraphicsPipeline(pd));
}

TextureHandle texture(IDevice& d, uint32_t size, Format format, TextureUsage usage) {
    TextureDesc td;
    td.width = td.height = size;
    td.format = format;
    td.usage = usage;
    td.debugName = "foreign test";
    return must(d.createTexture(td));
}

constexpr TextureUsage kTarget = TextureUsage::RenderTarget | TextureUsage::CopySrc;
constexpr TextureUsage kStorage =
    TextureUsage::Storage | TextureUsage::Sampled | TextureUsage::CopySrc | TextureUsage::CopyDst; // CopyDst: Vulkan clears

void transition(ICommandList& cmd, std::vector<TextureBarrier> barriers) {
    cmd.barrier(std::span<const TextureBarrier>(barriers));
}

void bindGroup(IDevice& d, ICommandList& cmd, PipelineHandle p, std::vector<BindGroupEntry> entries) {
    const BindGroupHandle g = must(d.createBindGroup({p, 3, std::move(entries)}));
    cmd.setBindGroup(3, g);
    d.destroy(g);
}

BufferBinding params(IDevice& d, const Color& value) {
    const BufferBinding b = d.allocTransient(sizeof(value));
    REQUIRE(b.buffer);
    std::memcpy(b.cpu, value.data(), sizeof(value));
    return b;
}

void begin(ICommandList& cmd, TextureHandle t, LoadOp load, const Rect& r, Color clear = {0, 0, 0, 1}) {
    RenderPassDesc rp;
    rp.colors.push_back({t, load, StoreOp::Store, {clear[0], clear[1], clear[2], clear[3]}});
    cmd.beginRenderPass(rp);
    cmd.setViewport({float(r.x), float(r.y), float(r.width), float(r.height), 0, 1});
    cmd.setScissor(r);
}

std::array<int, 4> pixel(const Image& img, uint32_t x, uint32_t y) {
    const uint8_t* p = &img.rgba8[(size_t(y) * img.width + x) * 4];
    return {p[0], p[1], p[2], p[3]};
}

bool closeTo(std::array<int, 4> a, std::array<int, 4> b, int tolerance) {
    for (size_t c = 0; c < 4; ++c) {
        if (std::abs(a[c] - b[c]) > tolerance) {
            return false;
        }
    }
    return true;
}

// Every texel of an RGBA16_FLOAT texture has these bits.
void checkHalf(IDevice& d, TextureHandle t, std::array<uint16_t, 4> want) {
    const std::vector<std::byte> bytes = must(d.readbackSubresource(t, 0, 0));
    std::vector<std::array<uint16_t, 4>> px(bytes.size() / 8);
    std::memcpy(px.data(), bytes.data(), bytes.size());
    CAPTURE(px.front()[0]);
    CHECK(std::all_of(px.begin(), px.end(), [&](const auto& p) { return p == want; }));
}
constexpr uint16_t kHalf0 = 0, kHalfQuarter = 0x3400, kHalfHalf = 0x3800, kHalf1 = 0x3C00, kHalf2 = 0x4000;

// --- the native code --------------------------------------------------------------------------------

#if defined(ENG_RHI_HAS_VULKAN)
void vkImageBarrier(VkCommandBuffer cmd, const ForeignTexture& t, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags src,
                    VkPipelineStageFlags dst, VkAccessFlags srcAccess, VkAccessFlags dstAccess) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = srcAccess;
    b.dstAccessMask = dstAccess;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = reinterpret_cast<VkImage>(t.vkImage);
    b.subresourceRange = {t.vkAspect, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, src, dst, 0, 0, nullptr, 0, nullptr, 1, &b);
}

// void main() {} as a compute shader.
constexpr uint32_t kEmptyCompute[] = {
    0x07230203, 0x00010000, 0, 5, 0,              // header, 4 ids
    (2 << 16) | 17, 1,                            // OpCapability Shader
    (3 << 16) | 14, 0, 1,                         // OpMemoryModel Logical GLSL450
    (5 << 16) | 15, 5, 1, 0x6E69616D, 0,          // OpEntryPoint GLCompute %1 "main"
    (6 << 16) | 16, 1, 17, 1, 1, 1,               // OpExecutionMode %1 LocalSize 1 1 1
    (2 << 16) | 19, 2, (3 << 16) | 33, 3, 2,      // %2 = void, %3 = void()
    (5 << 16) | 54, 2, 1, 0, 3, (2 << 16) | 248, 4, // %1 = function, %4 = label
    (1 << 16) | 253, (1 << 16) | 56,              // return, end
};
#endif

#if defined(ENG_RHI_HAS_D3D12)
ComPtr<ID3D12DescriptorHeap> d3d12Heap(ID3D12Device* device, bool visible) {
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    hd.NumDescriptors = 1;
    hd.Flags = visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    ComPtr<ID3D12DescriptorHeap> heap;
    REQUIRE(SUCCEEDED(device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap))));
    return heap;
}
#endif

// Clears a texture in ComputeWrite with an unordered access view (Vulkan: vkCmdClearColorImage, which is a transfer: the
// two barriers around it are the business of the native code, as an SDK's own barriers would be).
// [[maybe_unused]]: a build with OpenGL ES alone has none of the branches.
Result<void> nativeClear(IDevice& d, [[maybe_unused]] const ForeignCommands& c, [[maybe_unused]] const ForeignTexture& t,
                         [[maybe_unused]] const Color& value) {
    [[maybe_unused]] const NativeHandles h = d.nativeHandles();
#if defined(ENG_RHI_HAS_VULKAN)
    if (c.vkCommandBuffer) {
        const auto cmd = static_cast<VkCommandBuffer>(c.vkCommandBuffer);
        constexpr VkPipelineStageFlags kCompute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, kCopy = VK_PIPELINE_STAGE_TRANSFER_BIT;
        vkImageBarrier(cmd, t, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, kCompute, kCopy, VK_ACCESS_SHADER_WRITE_BIT,
                       VK_ACCESS_TRANSFER_WRITE_BIT);
        VkClearColorValue v{};
        std::copy(value.begin(), value.end(), v.float32);
        const VkImageSubresourceRange range{t.vkAspect, 0, 1, 0, 1};
        vkCmdClearColorImage(cmd, reinterpret_cast<VkImage>(t.vkImage), VK_IMAGE_LAYOUT_GENERAL, &v, 1, &range);
        vkImageBarrier(cmd, t, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, kCopy, kCompute, VK_ACCESS_TRANSFER_WRITE_BIT,
                       VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
    }
#endif
#if defined(ENG_RHI_HAS_D3D11)
    if (c.d3d11Context) {
        ComPtr<ID3D11UnorderedAccessView> view;
        REQUIRE(SUCCEEDED(static_cast<ID3D11Device*>(h.d3d11Device)
                              ->CreateUnorderedAccessView(static_cast<ID3D11Resource*>(t.d3d11), nullptr, &view)));
        static_cast<ID3D11DeviceContext*>(c.d3d11Context)->ClearUnorderedAccessViewFloat(view.Get(), value.data());
    }
#endif
#if defined(ENG_RHI_HAS_D3D12)
    if (c.d3d12List) {
        auto* device = static_cast<ID3D12Device*>(h.d3d12Device);
        auto* list = static_cast<ID3D12GraphicsCommandList*>(c.d3d12List);
        auto* resource = static_cast<ID3D12Resource*>(t.d3d12);
        const auto visible = d3d12Heap(device, true), cpu = d3d12Heap(device, false);
        for (const auto& heap : {visible, cpu}) {
            device->CreateUnorderedAccessView(resource, nullptr, nullptr, heap->GetCPUDescriptorHandleForHeapStart());
        }
        ID3D12DescriptorHeap* heaps[] = {visible.Get()};
        list->SetDescriptorHeaps(1, heaps);
        list->ClearUnorderedAccessViewFloat(visible->GetGPUDescriptorHandleForHeapStart(),
                                            cpu->GetCPUDescriptorHandleForHeapStart(), resource, value.data(), 0, nullptr);
        d.foreign()->defer([visible, cpu] {});
    }
#endif
#if defined(ENG_RHI_HAS_METAL)
    if (c.metalCommandBuffer) {
        test::metalClear(h.metalDevice, c.metalCommandBuffer, t.metalTexture, value);
    }
#endif
    return {};
}

// Leaves the list with other heaps, another pipeline and other dynamic state than the RHI set.
Result<void> nativeDisturb(IDevice& d, [[maybe_unused]] const ForeignCommands& c) {
    [[maybe_unused]] const NativeHandles h = d.nativeHandles();
#if defined(ENG_RHI_HAS_VULKAN)
    if (c.vkCommandBuffer) {
        const auto cmd = static_cast<VkCommandBuffer>(c.vkCommandBuffer);
        const auto device = static_cast<VkDevice>(h.vkDevice);
        VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mi.codeSize = sizeof(kEmptyCompute);
        mi.pCode = kEmptyCompute;
        VkShaderModule module = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        REQUIRE(vkCreateShaderModule(device, &mi, nullptr, &module) == VK_SUCCESS);
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        REQUIRE(vkCreatePipelineLayout(device, &li, nullptr, &layout) == VK_SUCCESS);
        VkComputePipelineCreateInfo pi{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pi.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        pi.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pi.stage.module = module;
        pi.stage.pName = "main";
        pi.layout = layout;
        REQUIRE(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pi, nullptr, &pipeline) == VK_SUCCESS);
        vkDestroyShaderModule(device, module, nullptr);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdDispatch(cmd, 1, 1, 1);
        const VkViewport viewport{0, 0, 1, 1, 0, 1};
        const VkRect2D scissor{{0, 0}, {1, 1}};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        d.foreign()->defer([device, layout, pipeline] { // the layer reports an object in use by the GPU
            vkDestroyPipeline(device, pipeline, nullptr);
            vkDestroyPipelineLayout(device, layout, nullptr);
        });
    }
#endif
#if defined(ENG_RHI_HAS_D3D11)
    if (c.d3d11Context) {
        static_cast<ID3D11DeviceContext*>(c.d3d11Context)->ClearState();
    }
#endif
#if defined(ENG_RHI_HAS_D3D12)
    if (c.d3d12List) {
        auto* list = static_cast<ID3D12GraphicsCommandList*>(c.d3d12List);
        list->ClearState(nullptr);
        const auto heap = d3d12Heap(static_cast<ID3D12Device*>(h.d3d12Device), true);
        ID3D12DescriptorHeap* heaps[] = {heap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        d.foreign()->defer([heap] {});
    }
#endif
#if defined(ENG_RHI_HAS_METAL)
    if (c.metalCommandBuffer) {
        test::metalDisturb(h.metalDevice, c.metalCommandBuffer);
    }
#endif
    return {};
}

// A barrier from the state that ComputeRead stands for and back: the debug layer reports any other current state.
Result<void> nativeStateRoundTrip([[maybe_unused]] const ForeignCommands& c, [[maybe_unused]] const ForeignTexture& t) {
#if defined(ENG_RHI_HAS_VULKAN)
    if (c.vkCommandBuffer) {
        const auto cmd = static_cast<VkCommandBuffer>(c.vkCommandBuffer);
        constexpr VkPipelineStageFlags kCompute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, kCopy = VK_PIPELINE_STAGE_TRANSFER_BIT;
        vkImageBarrier(cmd, t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, kCompute, kCopy, 0,
                       VK_ACCESS_TRANSFER_READ_BIT);
        vkImageBarrier(cmd, t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kCopy, kCompute, 0,
                       VK_ACCESS_SHADER_READ_BIT);
    }
#endif
#if defined(ENG_RHI_HAS_D3D12)
    if (c.d3d12List) {
        D3D12_RESOURCE_BARRIER b{};
        b.Transition = {static_cast<ID3D12Resource*>(t.d3d12), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                        D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE};
        auto* list = static_cast<ID3D12GraphicsCommandList*>(c.d3d12List);
        list->ResourceBarrier(1, &b);
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        list->ResourceBarrier(1, &b);
    }
#endif
    return {};
}

#if defined(_WIN32) || defined(ENG_RHI_HAS_METAL) // for the cases with a window or a layer
bool nativeDeviceAlive(const NativeHandles& h) {
#if defined(ENG_RHI_HAS_VULKAN)
    if (h.vkDevice) {
        return vkDeviceWaitIdle(static_cast<VkDevice>(h.vkDevice)) == VK_SUCCESS;
    }
#endif
#if defined(ENG_RHI_HAS_METAL)
    if (h.metalDevice) {
        return test::metalDeviceAlive(h.metalDevice);
    }
#endif
#ifdef _WIN32
    if (h.d3d11Device) {
        return static_cast<ID3D11Device*>(h.d3d11Device)->GetDeviceRemovedReason() == S_OK;
    }
    if (h.d3d12Device) {
        return static_cast<ID3D12Device*>(h.d3d12Device)->GetDeviceRemovedReason() == S_OK;
    }
#endif
    return false;
}

// A swapchain of size 0: present() ends a frame without waiting for the GPU.
struct Frames {
    explicit Frames(IDevice& device) : d(device) {
        SwapchainDesc sd;
#ifdef _WIN32
        REQUIRE(hwnd != nullptr);
        sd.nativeWindow = hwnd;
#else
        sd.nativeWindow = layer.get();
#endif
        sd.vsync = false;
        swapchain = must(d.createSwapchain(sd));
    }
#ifdef _WIN32
    ~Frames() { DestroyWindow(hwnd); }
#endif
    void present() { must(d.present(swapchain)); }
    IDevice& d;
#ifdef _WIN32
    HWND hwnd = CreateWindowExW(0, L"STATIC", L"foreign test", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, GetModuleHandleW(nullptr),
                                nullptr);
#else
    std::shared_ptr<void> layer = test::metalLayer();
#endif
    SwapchainHandle swapchain;
};
#endif

} // namespace

TEST_SUITE("rhi.foreign") {

TEST_CASE("foreign: native handles of a texture") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    IForeignAccess& f = foreignOf(d);
    const Backend backend = d.caps().backend;
    TextureDesc td;
    td.width = 24;
    td.height = 10;
    td.format = Format::RGBA16_FLOAT;
    td.usage = kStorage;
    const TextureHandle color = must(d.createTexture(td));
    td.format = Format::D32_FLOAT;
    td.usage = TextureUsage::DepthStencil | TextureUsage::Sampled;
    const TextureHandle depth = must(d.createTexture(td));
    for (const TextureHandle t : {color, depth}) {
        const bool isDepth = t == depth;
        CAPTURE(isDepth);
        const ForeignTexture n = must(f.texture(t));
        CHECK(n.width == 24);
        CHECK(n.height == 10);
        CHECK(n.storage == !isDepth);
        CHECK((n.d3d11 != nullptr) == (backend == Backend::D3D11));
        CHECK((n.d3d12 != nullptr) == (backend == Backend::D3D12));
        CHECK((n.vkImage != 0) == (backend == Backend::Vulkan));
        CHECK((n.vkView != 0) == (backend == Backend::Vulkan));
        CHECK((n.metalTexture != nullptr) == (backend == Backend::Metal));
#if defined(ENG_RHI_HAS_VULKAN)
        if (backend == Backend::Vulkan) {
            CHECK(n.vkFormat == uint32_t(isDepth ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R16G16B16A16_SFLOAT));
            CHECK(n.vkAspect == uint32_t(isDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT));
        }
#endif
#if defined(ENG_RHI_HAS_D3D12)
        if (backend == Backend::D3D12) {
            CHECK(static_cast<ID3D12Resource*>(n.d3d12)->GetDesc().Width == 24);
        }
#endif
    }
    d.destroy(color);
    for (const TextureHandle t : {color, TextureHandle{}}) { // stale, null
        auto r = f.texture(t);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == 2);
    }
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("foreign: a clear by native code is visible") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    IForeignAccess& f = foreignOf(d);
    const TextureHandle t = texture(d, 32, Format::RGBA16_FLOAT, kStorage), u = texture(d, 32, Format::RGBA16_FLOAT, kStorage);
    const ForeignTexture nt = must(f.texture(t)), nu = must(f.texture(u));
    ICommandList& cmd = d.beginFrame();
    transition(cmd, {{t, ResourceState::Undefined, ResourceState::ComputeWrite}, {u, ResourceState::Undefined, ResourceState::ComputeWrite}});
    must(f.record(cmd, [&](const ForeignCommands& c) -> Result<void> {
        CHECK((c.d3d11Context != nullptr) + (c.d3d12List != nullptr) + (c.vkCommandBuffer != nullptr) +
                  (c.metalCommandBuffer != nullptr) ==
              1);
        must(nativeClear(d, c, nt, {1, 1, 1, 1}));
        return nativeClear(d, c, nu, {0, 2, 0.25f, 1});
    }));
    // Two writers of one texture in a frame.
    transition(cmd, {{t, ResourceState::ComputeWrite, ResourceState::ComputeWrite}});
    must(f.record(cmd, [&](const ForeignCommands& c) { return nativeClear(d, c, nt, {0.25f, 0.5f, 2, 1}); }));
    transition(cmd, {{t, ResourceState::ComputeWrite, ResourceState::CopySrc}, {u, ResourceState::ComputeWrite, ResourceState::ShaderRead}});
    must(d.submitAndWait());
    checkHalf(d, t, {kHalfQuarter, kHalfHalf, kHalf2, kHalf1});
    checkHalf(d, u, {kHalf0, kHalf2, kHalfQuarter, kHalf1});
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("foreign: drawing after record() works") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    IForeignAccess& f = foreignOf(d);
    const PipelineHandle colorPipeline = drawPipeline(d, "PSColor"), sample = drawPipeline(d, "PSSample");
    const TextureHandle t = texture(d, 32, Format::RGBA8_UNORM, kTarget);
    const std::vector<uint8_t> blue{0, 0, 255, 255};
    const SubresourceData init{std::as_bytes(std::span(blue)), 0};
    const TextureHandle source = must(d.createTexture({}, {&init, 1}));
    const SamplerHandle sampler = must(d.createSampler({}));
    const BindGroupHandle group =
        must(d.createBindGroup({sample, 3, {{"probeTexture", source}, {"probeSampler", sampler}}}));

    ICommandList& cmd = d.beginFrame();
    transition(cmd, {{t, ResourceState::Undefined, ResourceState::RenderTarget}});
    begin(cmd, t, LoadOp::Clear, {0, 0, 8, 32});
    cmd.setPipeline(colorPipeline);
    bindGroup(d, cmd, colorPipeline, {{"ProbeParams", params(d, {1, 0, 0, 1})}});
    cmd.draw(3, 1, 0, 0);
    cmd.setPipeline(sample);
    cmd.setBindGroup(3, group);
    cmd.setViewport({8, 0, 8, 32, 0, 1});
    cmd.setScissor({8, 0, 8, 32});
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    must(f.record(cmd, [&](const ForeignCommands& c) { return nativeDisturb(d, c); }));
    // The same pipeline and the same group: nothing may be left out because it "is bound already".
    begin(cmd, t, LoadOp::Load, {16, 0, 8, 32});
    cmd.setPipeline(sample);
    cmd.setBindGroup(3, group);
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    // Also after an error of the native code.
    const auto failed = f.record(cmd, [&](const ForeignCommands& c) -> Result<void> {
        must(nativeDisturb(d, c));
        return std::unexpected(eng::Error{7, "the SDK said no"});
    });
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().exitCode == 7);
    CHECK(failed.error().message == "the SDK said no");
    begin(cmd, t, LoadOp::Load, {24, 0, 8, 32});
    cmd.setPipeline(colorPipeline);
    bindGroup(d, cmd, colorPipeline, {{"ProbeParams", params(d, {0, 1, 0, 1})}});
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    transition(cmd, {{t, ResourceState::RenderTarget, ResourceState::CopySrc}});
    must(d.submitAndWait());
    const Image img = must(d.readback(t));
    for (const uint32_t y : {0u, 31u}) {
        CHECK(pixel(img, 4, y) == std::array{255, 0, 0, 255});
        CHECK(pixel(img, 12, y) == std::array{0, 0, 255, 255});
        CHECK(pixel(img, 20, y) == std::array{0, 0, 255, 255});
        CHECK(pixel(img, 28, y) == std::array{0, 255, 0, 255});
    }
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("foreign: a draw without setPipeline after record() is reported") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    IForeignAccess& f = foreignOf(d);
    const PipelineHandle p = drawPipeline(d, "PSColor");
    const TextureHandle t = texture(d, 8, Format::RGBA8_UNORM, kTarget);
    ICommandList& cmd = d.beginFrame();
    transition(cmd, {{t, ResourceState::Undefined, ResourceState::RenderTarget}});
    begin(cmd, t, LoadOp::Clear, {0, 0, 8, 8});
    cmd.setPipeline(p);
    bindGroup(d, cmd, p, {{"ProbeParams", params(d, {1, 0, 0, 1})}});
    cmd.draw(3, 1, 0, 0);
    cmd.endRenderPass();
    REQUIRE(d.validationErrorCount() == 0);
    must(f.record(cmd, [](const ForeignCommands&) { return Result<void>(); })); // native code that changes nothing
    begin(cmd, t, LoadOp::Clear, {0, 0, 8, 8}); // not Load: every draw is skipped, and Metal warns of a pass that does nothing
    cmd.draw(3, 1, 0, 0);
    CHECK(d.validationErrorCount() == 1); // the RHI's own message; the layer sees nothing of the draw
    cmd.drawIndexed(3, 1, 0, 0, 0);
    CHECK(d.validationErrorCount() == 2);
    cmd.endRenderPass();
    cmd.dispatch(1, 1, 1);
    CHECK(d.validationErrorCount() == 3);
    transition(cmd, {{t, ResourceState::RenderTarget, ResourceState::CopySrc}});
    const auto r = d.submitAndWait();
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == 4);
    CHECK_MESSAGE(r.error().message.find("draw without a pipeline (setPipeline first)") != std::string::npos, r.error().message);
}

TEST_CASE("foreign: record() outside a frame, inside a render pass or with another device's list is refused") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    IForeignAccess& f = foreignOf(d);
    const TextureHandle t = texture(d, 8, Format::RGBA8_UNORM, kTarget);
    int calls = 0;
    const auto refused = [&](ICommandList& cmd) {
        const auto r = f.record(cmd, [&](const ForeignCommands&) {
            ++calls;
            return Result<void>();
        });
        return !r && r.error().exitCode == 2;
    };
    ICommandList& cmd = d.beginFrame();
    transition(cmd, {{t, ResourceState::Undefined, ResourceState::RenderTarget}});
    begin(cmd, t, LoadOp::Clear, {0, 0, 8, 8});
    CHECK(refused(cmd));
    cmd.endRenderPass();
    auto other = makeDevice();
    ICommandList& otherCmd = other->beginFrame();
    CHECK(refused(otherCmd));
    must(other->submitAndWait());
    must(d.submitAndWait());
    CHECK(refused(cmd));
    CHECK(calls == 0);
    CHECK(d.validationErrorCount() == 0);
}

#if defined(_WIN32) || defined(ENG_RHI_HAS_METAL)
TEST_CASE("foreign: defer waits for the frames in flight") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    IForeignAccess& f = foreignOf(d);
    Frames frames(d);
    int count = 0, between = 0;
    d.beginFrame();
    f.defer([&] { ++count; });
    frames.present();
    f.defer([&] { ++between; }); // between two frames: the frame before it may still run
    CHECK(count == 0);
    d.beginFrame();
    CHECK(count == 0);
    CHECK(between == 0);
    frames.present();
    CHECK(count == 0);
    d.beginFrame(); // the second one after the defer
    CHECK(count == 1);
    CHECK(between == 1);
    frames.present();
    d.beginFrame();
    must(d.submitAndWait());
    CHECK(count == 1);

    // submitAndWait: everything has finished. A release may destroy RHI objects and defer again.
    const TextureHandle t = texture(d, 8, Format::RGBA8_UNORM, kTarget);
    std::string order;
    d.beginFrame();
    f.defer([&] {
        order += 'a';
        d.destroy(t);
        f.defer([&] { order += 'c'; });
    });
    f.defer([&] { order += 'b'; });
    CHECK(order.empty());
    must(d.submitAndWait());
    CHECK(order.substr(0, 2) == "ab");
    d.beginFrame();
    must(d.submitAndWait());
    CHECK(order == "abc");
    CHECK_FALSE(f.texture(t).has_value());
    CHECK(d.validationErrorCount() == 0);
    d.destroy(frames.swapchain);
}

TEST_CASE("foreign: defer runs before the device is destroyed") {
    auto dev = makeDevice();
    int count = 0, nested = 0;
    bool alive = false;
    {
        IDevice& d = *dev;
        IForeignAccess& f = foreignOf(d);
        Frames frames(d);
        const TextureHandle t = texture(d, 32, Format::RGBA16_FLOAT, kStorage);
        const ForeignTexture n = must(f.texture(t));
        ICommandList& cmd = d.beginFrame();
        transition(cmd, {{t, ResourceState::Undefined, ResourceState::ComputeWrite}});
        must(f.record(cmd, [&](const ForeignCommands& c) {
            must(nativeDisturb(d, c));
            return nativeClear(d, c, n, {1, 0, 0, 1});
        }));
        f.defer([&, h = d.nativeHandles()] {
            ++count;
            alive = nativeDeviceAlive(h);
            f.defer([&] { ++nested; });
        });
        frames.present();
        CHECK(d.validationErrorCount() == 0);
        CHECK(count == 0);
        dev.reset(); // 0 frames after the last use
    }
    CHECK(count == 1);
    CHECK(nested == 1);
    CHECK(alive);
#if defined(ENG_RHI_HAS_D3D12)
    if (currentBackend().desc.backend == Backend::D3D12) {
        const d3d12::TeardownReport r = d3d12::lastTeardown();
        CHECK_MESSAGE(r.liveObjects == 0, r.first);
        CHECK(r.validationErrors == 0);
    }
#endif
}
#endif // _WIN32 or Metal

TEST_CASE("compute states: depth and colour, both directions") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    IForeignAccess& f = foreignOf(d);
    constexpr uint32_t kSize = 16;
    const TextureHandle color = texture(d, kSize, Format::RGBA16_FLOAT, kTarget | TextureUsage::Sampled);
    const TextureHandle depth =
        texture(d, kSize, Format::D32_FLOAT, TextureUsage::DepthStencil | TextureUsage::Sampled | TextureUsage::CopySrc);
    const TextureHandle storage = texture(d, kSize, Format::RGBA16_FLOAT, kStorage);
    const TextureHandle out = texture(d, kSize, Format::RGBA8_UNORM, kTarget), bits = texture(d, kSize, Format::RGBA8_UNORM, kTarget);
    const ForeignTexture nColor = must(f.texture(color)), nDepth = must(f.texture(depth)), nStorage = must(f.texture(storage));
    BufferDesc bd;
    bd.size = kSize * kSize * 4;
    bd.usage = BufferUsage::Storage;
    const BufferHandle buffer = must(d.createBuffer(bd));
    const PipelineHandle read = must(d.createComputePipeline({shader(d, "CSRead"), "CSRead"}));
    const PipelineHandle equal = drawPipeline(d, "PSColor", Format::RGBA16_FLOAT, Format::D32_FLOAT);
    const PipelineHandle sample = drawPipeline(d, "PSSample");
    GraphicsPipelineDesc vd; // shaders/test/buffer_view.hlsl: a storage buffer as an image
    vd.vs = must(d.createShader(must(ShaderLibrary::load(shaderLibDir(), "buffer_view", "VSMain", d.caps().backend, "default"))));
    vd.ps = must(d.createShader(must(ShaderLibrary::load(shaderLibDir(), "buffer_view", "PSMain", d.caps().backend, "default"))));
    vd.colorFormats = {Format::RGBA8_UNORM};
    const PipelineHandle view = must(d.createGraphicsPipeline(vd));
    const SamplerHandle sampler = must(d.createSampler({}));

    for (int frame = 0; frame < 2; ++frame) {
        CAPTURE(frame);
        ICommandList& cmd = d.beginFrame();
        const ResourceState last = frame == 0 ? ResourceState::Undefined : ResourceState::CopySrc;
        transition(cmd, {{color, last, ResourceState::RenderTarget},
                         {depth, frame == 0 ? ResourceState::Undefined : ResourceState::ComputeRead, ResourceState::DepthWrite},
                         {out, last, ResourceState::RenderTarget},
                         {bits, last, ResourceState::RenderTarget}});
        RenderPassDesc rp;
        rp.colors.push_back({color, LoadOp::Clear, StoreOp::Store, {0.5f, 0, 0, 1}});
        rp.depth = {depth, LoadOp::Clear, StoreOp::Store, 0.25f};
        cmd.beginRenderPass(rp);
        cmd.endRenderPass();

        transition(cmd, {{color, ResourceState::RenderTarget, ResourceState::ComputeRead},
                         {depth, ResourceState::DepthWrite, ResourceState::ComputeRead},
                         {storage, frame == 0 ? ResourceState::Undefined : ResourceState::ShaderRead, ResourceState::ComputeWrite}});
        must(f.record(cmd, [&](const ForeignCommands& c) {
            must(nativeStateRoundTrip(c, nColor));
            must(nativeStateRoundTrip(c, nDepth));
            return nativeClear(d, c, nStorage, {0, 1, 0, 1});
        }));
        // The compute stage reads the colour the render pass wrote (synchronization validation: no hazard).
        const BufferBarrier toWrite{buffer, BufferState::ShaderRead, BufferState::ShaderWrite};
        const BufferBarrier toRead{buffer, BufferState::ShaderWrite, BufferState::ShaderRead};
        cmd.barrier(std::span(&toWrite, 1));
        cmd.setPipeline(read);
        bindGroup(d, cmd, read,
                  {{"ProbeParams", params(d, {float(kSize), 0, 0, 0})}, {"probeTexture", color}, {"probeOutput", BufferBinding{buffer}}});
        cmd.dispatch(kSize / 8, kSize / 8, 1);
        cmd.barrier(std::span(&toRead, 1));

        // Depth kept its contents: only a fragment at exactly 0.25 passes.
        transition(cmd, {{color, ResourceState::ComputeRead, ResourceState::RenderTarget},
                         {depth, ResourceState::ComputeRead, ResourceState::DepthWrite},
                         {storage, ResourceState::ComputeWrite, ResourceState::ShaderRead}});
        rp.colors[0] = {color, LoadOp::Clear, StoreOp::Store, {0, 0, 0, 0}};
        rp.depth.load = LoadOp::Load;
        cmd.beginRenderPass(rp);
        cmd.setPipeline(equal);
        bindGroup(d, cmd, equal, {{"ProbeParams", params(d, {0.25f, 0.5f, 2, 1})}});
        cmd.setViewport({0, 0, float(kSize), float(kSize), 0.25f, 0.25f});
        cmd.setScissor({0, 0, kSize, kSize});
        cmd.draw(3, 1, 0, 0);
        cmd.endRenderPass();
        begin(cmd, out, LoadOp::Clear, {0, 0, kSize, kSize});
        cmd.setPipeline(sample);
        bindGroup(d, cmd, sample, {{"probeTexture", storage}, {"probeSampler", sampler}});
        cmd.draw(3, 1, 0, 0);
        cmd.endRenderPass();
        begin(cmd, bits, LoadOp::Clear, {0, 0, kSize, kSize});
        cmd.setPipeline(view);
        const BufferBinding vp = d.allocTransient(32);
        const uint32_t size[8] = {kSize, kSize * kSize};
        std::memcpy(vp.cpu, size, sizeof(size));
        bindGroup(d, cmd, view, {{"ViewParams", vp}, {"viewValues", BufferBinding{buffer}}});
        cmd.draw(3, 1, 0, 0);
        cmd.endRenderPass();
        transition(cmd, {{color, ResourceState::RenderTarget, ResourceState::CopySrc},
                         {depth, ResourceState::DepthWrite, ResourceState::ComputeRead},
                         {out, ResourceState::RenderTarget, ResourceState::CopySrc},
                         {bits, ResourceState::RenderTarget, ResourceState::CopySrc}});
        must(d.submitAndWait());
        checkHalf(d, color, {kHalfQuarter, kHalfHalf, kHalf2, kHalf1});
        const Image img = must(d.readback(out)), value = must(d.readback(bits));
        CHECK(pixel(img, 0, 0) == std::array{0, 255, 0, 255});
        CHECK(pixel(img, kSize - 1, kSize - 1) == std::array{0, 255, 0, 255});
        std::vector<float> values(size_t(kSize) * kSize);
        std::memcpy(values.data(), value.rgba8.data(), value.rgba8.size());
        CHECK(std::all_of(values.begin(), values.end(), [](float v) { return v == 0.5f; }));
    }
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("sampler: a bias of 1 reads the next mip") {
    auto dev = makeDevice();
    IDevice& d = *dev;
    constexpr uint32_t kMips = 4;
    const std::array<std::array<uint8_t, 4>, kMips> colors{{{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 0, 255}}};
    std::vector<std::vector<uint8_t>> data;
    std::vector<SubresourceData> init;
    for (uint32_t m = 0; m < kMips; ++m) {
        const size_t texels = size_t(8u >> m) * (8u >> m);
        auto& level = data.emplace_back();
        for (size_t i = 0; i < texels; ++i) {
            level.insert(level.end(), colors[m].begin(), colors[m].end());
        }
    }
    for (const auto& level : data) {
        init.push_back({std::as_bytes(std::span(level)), 0});
    }
    TextureDesc td;
    td.width = td.height = 8;
    td.mipLevels = kMips;
    const TextureHandle t = must(d.createTexture(td, init));
    const PipelineHandle p = drawPipeline(d, "PSSample");
    const TextureHandle target = texture(d, 8, Format::RGBA8_UNORM, kTarget);
    bool biased = true;
#if defined(ENG_RHI_HAS_METAL)
    biased = test::metalSamplerBias(); // without it SamplerDesc::mipLodBias has no effect
    MESSAGE("MTLSamplerDescriptor.lodBias: ", biased);
#endif
    struct Case {
        uint32_t viewport; // 8: level 0 without a bias, 4: level 1
        float bias;
        uint32_t mip;
    };
    for (const Case& c : {Case{8, 0, 0}, Case{8, 1, 1}, Case{8, 2, 2}, Case{4, 0, 1}, Case{4, -1, 0}, Case{4, 1, 2},
                          Case{8, 1000, 3}, Case{4, -1000, 0}}) { // clamped to the limit of the device, not refused
        CAPTURE(c.viewport);
        CAPTURE(c.bias);
        SamplerDesc sd;
        sd.mipLodBias = c.bias;
        const SamplerHandle s = must(d.createSampler(sd));
        ICommandList& cmd = d.beginFrame();
        transition(cmd, {{target, ResourceState::Undefined, ResourceState::RenderTarget}});
        begin(cmd, target, LoadOp::Clear, {0, 0, c.viewport, c.viewport});
        cmd.setPipeline(p);
        bindGroup(d, cmd, p, {{"probeTexture", t}, {"probeSampler", s}});
        cmd.draw(3, 1, 0, 0);
        cmd.endRenderPass();
        transition(cmd, {{target, ResourceState::RenderTarget, ResourceState::CopySrc}});
        must(d.submitAndWait());
        const Image img = must(d.readback(target));
        const auto got = pixel(img, c.viewport / 2, c.viewport / 2);
        CAPTURE(got[0]);
        CAPTURE(got[1]);
        CAPTURE(got[2]);
        const auto& w = colors[biased ? c.mip : c.viewport == 8 ? 0 : 1];
        CHECK(closeTo(got, {w[0], w[1], w[2], w[3]}, 3)); // the level of detail may be off by 1/256
        d.destroy(s);
    }
    CHECK(d.validationErrorCount() == 0);
}

TEST_CASE("vulkan needs: the reason of a name that was not asked for") {
    auto dev = makeDevice();
    const std::string reason = foreignOf(*dev).vulkanNeedsMissing("nothing");
    CHECK(reason == (currentBackend().desc.backend == Backend::Vulkan ? kVulkanNeedsNotRequested : "not a Vulkan device"));
    CHECK(kVulkanNeedsNotRequested == "not requested when the device was created");
}

#if defined(ENG_RHI_HAS_VULKAN)

TEST_CASE("vulkan needs: feature chains are merged") {
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.features.samplerAnisotropy = VK_TRUE;
    VkPhysicalDeviceVulkan13Features v13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    v13.pNext = &f2;
    v13.dynamicRendering = VK_TRUE;
    f2.pNext = nullptr;
    vk::FeatureChain chain;
    REQUIRE(chain.add(&v13).empty());
    const auto index = [](size_t offset) { return uint32_t((offset - 16) / 4); };
    const uint32_t kF2 = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, kV12 = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
                   kV13 = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    const uint32_t rendering = index(offsetof(VkPhysicalDeviceVulkan13Features, dynamicRendering));
    const uint32_t anisotropy = uint32_t(offsetof(VkPhysicalDeviceFeatures, samplerAnisotropy) / 4);

    // Structures that a Vulkan1xFeatures replaces: into the 1.3 one, which is there; on their own while no 1.2 one is.
    VkPhysicalDeviceSynchronization2Features sync{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES, nullptr, VK_TRUE};
    VkPhysicalDeviceShaderFloat16Int8Features int8{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES, &sync, VK_FALSE,
                                                    VK_TRUE};
    REQUIRE(chain.add(&int8).empty());
    vk::ChainRecord want{{kV13, {index(offsetof(VkPhysicalDeviceVulkan13Features, synchronization2)), rendering}},
                         {kF2, {anisotropy}},
                         {uint32_t(int8.sType), {1}}};
    CHECK(vk::describeChain(chain.link()) == want);
    CHECK(int8.pNext == &sync); // the caller's copies are left alone

    // The 1.2 structure arrives later and takes the old one in; the same type again only adds.
    VkPhysicalDeviceDescriptorIndexingFeatures indexing{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
    indexing.runtimeDescriptorArray = VK_TRUE;
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    v12.pNext = &indexing;
    v12.timelineSemaphore = VK_TRUE;
    REQUIRE(chain.add(&v12).empty());
    want.pop_back();
    want.push_back({kV12, {index(offsetof(VkPhysicalDeviceVulkan12Features, shaderInt8)),
                           index(offsetof(VkPhysicalDeviceVulkan12Features, descriptorIndexing)),
                           index(offsetof(VkPhysicalDeviceVulkan12Features, runtimeDescriptorArray)),
                           index(offsetof(VkPhysicalDeviceVulkan12Features, timelineSemaphore))}});
    CHECK(vk::describeChain(chain.link()) == want);

    // A structure the RHI does not know stays where it is; a second one of its type cannot be merged, and nothing of that
    // chain is taken.
    const auto kUnknown = static_cast<VkStructureType>(1999999000);
    VkBaseOutStructure a{kUnknown, nullptr}, b{kUnknown, nullptr};
    REQUIRE(chain.add(&a).empty());
    want.push_back({uint32_t(kUnknown), {}});
    CHECK(vk::describeChain(chain.link()) == want);
    chain.unlink();
    REQUIRE(chain.add(&a).empty()); // the same structure again
    sync.pNext = &b;
    v12.vulkanMemoryModel = VK_TRUE;
    v12.pNext = &sync;
    CHECK(chain.add(&v12).find("1999999000") != std::string::npos);
    CHECK(vk::describeChain(chain.link()) == want);
    VkBaseOutStructure loop{kUnknown, &loop};
    CHECK(chain.add(&loop) == "its feature chain is a loop");
}

} // TEST_SUITE

TEST_SUITE("rhi.foreign.vulkan") { // --rhi-backend=vulkan only

namespace {

// Needs made of functions; what is not set succeeds and asks for nothing.
struct TestNeeds final : IVulkanNeeds {
    explicit TestNeeds(std::string n) : id(std::move(n)) {}
    std::string id;
    Result<std::vector<std::string>> instance{std::vector<std::string>{}}, device{std::vector<std::string>{}};
    std::function<Result<void>(VkPhysicalDevice, VkPhysicalDeviceFeatures2&)> patch;
    std::string_view name() const override { return id; }
    Result<std::vector<std::string>> instanceExtensions() override { return instance; }
    Result<std::vector<std::string>> deviceExtensions(void* i, void* p) override {
        CHECK(i != nullptr);
        CHECK(p != nullptr);
        return device;
    }
    Result<void> patchFeatures(void*, void* p, void** chain) override {
        REQUIRE(chain != nullptr);
        auto* f2 = static_cast<VkPhysicalDeviceFeatures2*>(*chain);
        REQUIRE(f2 != nullptr);
        CHECK(f2->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
        return patch ? patch(static_cast<VkPhysicalDevice>(p), *f2) : Result<void>{};
    }
};

template <class T>
void append(VkPhysicalDeviceFeatures2& f2, T& s) {
    s.pNext = f2.pNext;
    f2.pNext = &s;
}

bool contains(const std::vector<std::string>& list, std::string_view s) {
    return std::find(list.begin(), list.end(), s) != list.end();
}

// The device extensions of the driver: some lack what every desktop driver has (the emulator of Android).
std::vector<std::string> offeredExtensions(IDevice& d) {
    const auto physical = static_cast<VkPhysicalDevice>(d.nativeHandles().vkPhysicalDevice);
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &n, exts.data());
    std::vector<std::string> names;
    for (const VkExtensionProperties& e : exts) {
        names.emplace_back(e.extensionName);
    }
    return names;
}

std::unique_ptr<IDevice> deviceWith(std::vector<IVulkanNeeds*> needs) {
    DeviceDesc desc = currentBackend().desc;
    desc.vulkanNeeds = needs;
    auto d = must(createDevice(desc));
    d->beginFrame();
    must(d->submitAndWait());
    CHECK(d->validationErrorCount() == 0);
    return d;
}

bool on(const vk::CreateRecord& r, VkStructureType type, size_t index) {
    return std::any_of(r.features.begin(), r.features.end(), [&](const auto& f) {
        return f.first == uint32_t(type) && std::find(f.second.begin(), f.second.end(), uint32_t(index)) != f.second.end();
    });
}

} // namespace

TEST_CASE("vulkan needs: none = the old create infos") {
    auto dev = makeDevice();
    const vk::CreateRecord& r = vk::createRecord(*dev);
    const bool maintenance5 = contains(offeredExtensions(*dev), "VK_KHR_maintenance5");
    // Written down from the code before foreign needs existed (fb52d09).
    CHECK(r.layers == std::vector<std::string>{"VK_LAYER_KHRONOS_validation"});
    std::vector<std::string> instance{"VK_EXT_debug_utils", "VK_EXT_layer_settings"}, device;
#ifdef _WIN32
    instance.insert(instance.end(), {"VK_KHR_surface", "VK_KHR_win32_surface"});
    device.push_back("VK_KHR_swapchain");
#else // plan F12 Task 7: what the loader offers, and the swapchain extension with any of them
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> offered(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, offered.data());
    const size_t withoutSurface = instance.size() + 1; // VK_KHR_surface alone
    for (const char* name : {"VK_KHR_surface", "VK_KHR_xcb_surface", "VK_KHR_wayland_surface", "VK_KHR_android_surface"}) {
        if (std::any_of(offered.begin(), offered.end(),
                        [&](const VkExtensionProperties& e) { return std::string_view(e.extensionName) == name; })) {
            instance.push_back(name);
        }
    }
    if (instance.size() > withoutSurface) {
        device.push_back("VK_KHR_swapchain");
    }
#endif
    if (maintenance5) {
        device.push_back("VK_KHR_maintenance5");
    }
    CHECK(r.instanceExtensions == instance);
    CHECK(r.deviceExtensions == device);
    const DeviceCaps& caps = dev->caps();
    std::vector<uint32_t> core; // members of VkPhysicalDeviceFeatures in its order
    for (const auto& [enabled, offset] : {std::pair{caps.maxSamplerAnisotropy > 1, offsetof(VkPhysicalDeviceFeatures, samplerAnisotropy)},
                                          std::pair{caps.etc2, offsetof(VkPhysicalDeviceFeatures, textureCompressionETC2)},
                                          std::pair{caps.astc, offsetof(VkPhysicalDeviceFeatures, textureCompressionASTC_LDR)},
                                          std::pair{caps.bc, offsetof(VkPhysicalDeviceFeatures, textureCompressionBC)}}) {
        if (enabled) {
            core.push_back(uint32_t(offset / 4));
        }
    }
    vk::ChainRecord features{{1000059000u, core}, {53u, {12u}}}; // Features2; Vulkan13Features: dynamicRendering
    if (maintenance5) {
        features.push_back({1000470000u, {0u}});
    }
    CHECK(r.features == features);
}

TEST_CASE("vulkan needs: enabled, without duplicates") {
    TestNeeds a("a"), b("b");
    a.instance = std::vector<std::string>{"VK_KHR_get_surface_capabilities2", "VK_KHR_surface"};
    b.instance = std::vector<std::string>{"VK_KHR_get_surface_capabilities2"};
    a.device = std::vector<std::string>{"VK_KHR_synchronization2", "VK_KHR_swapchain"};
    // Vulkan 1.2 has the features of this one in its core, so a driver need not have the name.
    const bool indexingName = contains(offeredExtensions(*makeDevice()), "VK_EXT_descriptor_indexing");
    if (indexingName) {
        a.device->push_back("VK_EXT_descriptor_indexing");
    }
    b.device = std::vector<std::string>{"VK_KHR_synchronization2"};
    VkPhysicalDeviceSynchronization2Features sync{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES, nullptr, VK_TRUE};
    VkPhysicalDeviceDescriptorIndexingFeatures indexing{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
    indexing.runtimeDescriptorArray = VK_TRUE;
    a.patch = [&](VkPhysicalDevice, VkPhysicalDeviceFeatures2& f2) -> Result<void> {
        append(f2, sync); // replaced by the VkPhysicalDeviceVulkan13Features that the chain has
        append(f2, indexing);
        f2.features.shaderInt16 = VK_TRUE;
        return {};
    };
    VkPhysicalDeviceVulkan12Features v12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
    v12.shaderFloat16 = VK_TRUE;
    b.patch = [&](VkPhysicalDevice, VkPhysicalDeviceFeatures2& f2) -> Result<void> {
        append(f2, v12);
        return {};
    };
    const auto dev = deviceWith({&a, &b});
    CHECK(foreignOf(*dev).vulkanNeedsMissing("a") == "");
    CHECK(foreignOf(*dev).vulkanNeedsMissing("b") == "");
    const vk::CreateRecord& r = vk::createRecord(*dev);
    for (const auto* list : {&r.instanceExtensions, &r.deviceExtensions}) {
        std::vector<std::string> sorted = *list;
        std::sort(sorted.begin(), sorted.end());
        CHECK(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end());
    }
    CHECK(contains(r.instanceExtensions, "VK_KHR_get_surface_capabilities2"));
    CHECK(contains(r.deviceExtensions, "VK_EXT_descriptor_indexing") == indexingName);
    CHECK(contains(r.deviceExtensions, "VK_KHR_synchronization2"));
    for (const auto& f : r.features) {
        CHECK(f.first != uint32_t(sync.sType));
        CHECK(f.first != uint32_t(indexing.sType));
        CHECK(std::count_if(r.features.begin(), r.features.end(), [&](const auto& o) { return o.first == f.first; }) == 1);
    }
    CHECK(on(r, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, offsetof(VkPhysicalDeviceFeatures, shaderInt16) / 4));
    CHECK(on(r, v12.sType, (offsetof(VkPhysicalDeviceVulkan12Features, runtimeDescriptorArray) - 16) / 4));
    CHECK(on(r, v12.sType, (offsetof(VkPhysicalDeviceVulkan12Features, shaderFloat16) - 16) / 4));
    CHECK(on(r, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, 9)); // synchronization2
    CHECK(on(r, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, 12)); // dynamicRendering stays
}

TEST_CASE("vulkan needs: a failing one is dropped") {
    TestNeeds instance("instance"), device("device"), instanceError("instance error"), deviceError("device error"),
        patchError("patch error"), unsupported("unsupported"), good("good");
    instance.instance = std::vector<std::string>{"VK_KHR_get_surface_capabilities2", "VK_ENG_no_such_instance_extension"};
    const std::vector<std::string> offered = offeredExtensions(*makeDevice());
    std::string extra; // one that the driver has and the engine does not ask for
    for (const char* name : {"VK_KHR_shader_draw_parameters", "VK_EXT_descriptor_indexing", "VK_KHR_create_renderpass2",
                             "VK_KHR_timeline_semaphore", "VK_KHR_maintenance1", "VK_KHR_maintenance4"}) {
        if (extra.empty() && contains(offered, name)) {
            extra = name;
        }
    }
    REQUIRE(!extra.empty());
    device.device = std::vector<std::string>{extra, "VK_ENG_no_such_device_extension"};
    instanceError.instance = std::unexpected(eng::Error{2, "no instance list"});
    deviceError.device = std::unexpected(eng::Error{2, "no device list"});
    patchError.patch = [](VkPhysicalDevice, VkPhysicalDeviceFeatures2& f2) -> Result<void> {
        f2.features.robustBufferAccess = VK_TRUE;
        return std::unexpected(eng::Error{2, "no features"});
    };
    patchError.device = std::vector<std::string>{extra};
    bool hasUnsupported = false; // a feature the GPU does not have: only vkCreateDevice finds it
    unsupported.patch = [&](VkPhysicalDevice p, VkPhysicalDeviceFeatures2& f2) -> Result<void> {
        VkPhysicalDeviceFeatures have{};
        vkGetPhysicalDeviceFeatures(p, &have);
        const auto* h = reinterpret_cast<const VkBool32*>(&have);
        auto* f = reinterpret_cast<VkBool32*>(&f2.features);
        for (size_t i = 0; i < sizeof(have) / sizeof(VkBool32) && !hasUnsupported; ++i) {
            hasUnsupported = h[i] == VK_FALSE;
        }
        const VkBool32* missing = std::find(h, h + sizeof(have) / sizeof(VkBool32), VkBool32(VK_FALSE));
        if (hasUnsupported) {
            f[missing - h] = VK_TRUE;
        }
        return {};
    };
    good.device = std::vector<std::string>{"VK_KHR_synchronization2"};
    good.patch = [](VkPhysicalDevice, VkPhysicalDeviceFeatures2& f2) -> Result<void> {
        f2.features.shaderInt16 = VK_TRUE;
        return {};
    };
    const auto dev = deviceWith({&instance, &device, &instanceError, &deviceError, &patchError, &unsupported, &good});
    IForeignAccess& f = foreignOf(*dev);
    const auto has = [&](const char* name, const char* text) {
        const std::string reason = f.vulkanNeedsMissing(name);
        CHECK_MESSAGE(reason.find(text) != std::string::npos, reason);
    };
    has("instance", "VK_ENG_no_such_instance_extension");
    has("device", "VK_ENG_no_such_device_extension");
    has("instance error", "no instance list");
    has("device error", "no device list");
    has("patch error", "no features");
    REQUIRE(hasUnsupported); // every GPU known to the tests lacks one of VkPhysicalDeviceFeatures
    has("unsupported", "vkCreateDevice");
    CHECK(f.vulkanNeedsMissing("good") == "");
    // Nothing of a dropped need is left.
    const vk::CreateRecord& r = vk::createRecord(*dev);
    CHECK_FALSE(contains(r.instanceExtensions, "VK_KHR_get_surface_capabilities2"));
    CHECK_FALSE(contains(r.deviceExtensions, extra));
    CHECK(contains(r.deviceExtensions, "VK_KHR_synchronization2"));
    CHECK_FALSE(on(r, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, 0)); // robustBufferAccess
    CHECK(on(r, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, offsetof(VkPhysicalDeviceFeatures, shaderInt16) / 4));

    // All of them fail: the device of today.
    const auto plain = deviceWith({&unsupported, &device});
    CHECK(vk::createRecord(*plain).features == vk::createRecord(*makeDevice()).features);
    CHECK(vk::createRecord(*plain).deviceExtensions == vk::createRecord(*makeDevice()).deviceExtensions);
}

namespace {

// Sends a warning through the messengers of the instance, as the validation layer does.
void warn(IDevice& d, const char* id) {
    VkDebugUtilsMessengerCallbackDataEXT data{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CALLBACK_DATA_EXT};
    data.pMessageIdName = id;
    data.pMessage = "a warning of the test";
    vkSubmitDebugUtilsMessageEXT(static_cast<VkInstance>(d.nativeHandles().vkInstance), VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT,
                                 VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT, &data);
}

Result<void> emptyFrame(IDevice& d) {
    d.beginFrame();
    return d.submitAndWait();
}

constexpr const char* kFsrWarning = "Undefined-Value-StorageImage-FormatMismatch-ImageView";

} // namespace

TEST_CASE("vulkan needs: the known warning of the FSR SDK is counted apart") { // plan F9, T5-Q1
    TestNeeds fsr("FSR");
    const auto dev = deviceWith({&fsr});
    REQUIRE(foreignOf(*dev).vulkanNeedsMissing("FSR") == "");
    CHECK(vk::fsrWarningCount(*dev) == 0);
    warn(*dev, kFsrWarning);
    const uint32_t once = vk::fsrWarningCount(*dev);
    CHECK(once > 0);
    warn(*dev, kFsrWarning);
    CHECK(vk::fsrWarningCount(*dev) == 2 * once);
    CHECK(dev->validationErrorCount() == 0);
    CHECK(emptyFrame(*dev).has_value());
}

TEST_CASE("vulkan needs: any other message still fails on a device for the FSR SDK") {
    TestNeeds fsr("FSR");
    for (const char* id : {"Undefined-Value-StorageImage-FormatMismatch-ImageView-2", "Undefined-Value-StorageImage-FormatMismatch",
                           "", static_cast<const char*>(nullptr)}) {
        const auto dev = deviceWith({&fsr});
        warn(*dev, kFsrWarning); // must not become the first message of the error
        warn(*dev, id);
        CHECK(dev->validationErrorCount() > 0);
        const auto r = emptyFrame(*dev);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == kExitValidation);
        CHECK_MESSAGE(r.error().message.ends_with("first: a warning of the test"), r.error().message);
    }
    // One that the layer itself finds.
    const auto dev = deviceWith({&fsr});
    ICommandList& cmd = dev->beginFrame();
    must(foreignOf(*dev).record(cmd, [](const ForeignCommands& c) -> Result<void> {
        vkCmdDispatch(static_cast<VkCommandBuffer>(c.vkCommandBuffer), 1, 1, 1); // without a pipeline
        return {};
    }));
    const auto r = dev->submitAndWait();
    REQUIRE_FALSE(r.has_value());
    CHECK(r.error().exitCode == kExitValidation);
    CHECK_MESSAGE(r.error().message.find("VUID-vkCmdDispatch-None") != std::string::npos, r.error().message);
    CHECK(vk::fsrWarningCount(*dev) == 0);
}

TEST_CASE("vulkan needs: the known warning of the FSR SDK fails on any other device") {
    TestNeeds other("other"), dropped("FSR");
    dropped.device = std::vector<std::string>{"VK_ENG_no_such_device_extension"};
    for (const std::vector<IVulkanNeeds*>& needs : {std::vector<IVulkanNeeds*>{}, {&other}, {&dropped, &other}}) {
        CAPTURE(needs.size());
        const auto dev = deviceWith(needs);
        warn(*dev, kFsrWarning);
        CHECK(dev->validationErrorCount() > 0);
        CHECK(vk::fsrWarningCount(*dev) == 0);
        const auto r = emptyFrame(*dev);
        REQUIRE_FALSE(r.has_value());
        CHECK(r.error().exitCode == kExitValidation);
    }
}

#endif // ENG_RHI_HAS_VULKAN

} // TEST_SUITE
