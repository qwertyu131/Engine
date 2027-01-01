#pragma once
// D3D12 backend internals (plan F7 Task 2, 3). Not part of the public RHI.
//   - Windows SDK headers and the in-box runtime (no Agility SDK), FL 12_0 + SM 6.0 minimum, tier 2; D3D12MA (memory);
//   - one direct queue and one fence whose value is the submission serial: frames, uploads and readbacks take the next
//     serial, a resource is destroyed when the last submission that could use it has finished (as VkCommon.h);
//   - legacy ResourceBarrier. The real state of every texture subresource is tracked in record order:
//     TextureBarrier::before is advisory, a barrier that changes nothing is not recorded. Buffers rely on the implicit
//     promotion from / decay to COMMON, so uploads run in their own ExecuteCommandLists before the frame's list. A buffer
//     that compute shaders write is tracked inside the open list (Buffer::state, D3D12Compute.cpp);
//   - validation: the debug layer + GPU-based validation + ID3D12InfoQueue (D3D12Validation.cpp).
#include "D3D12Descriptors.h"
#include "rhi/DxgiCommon.h"
#include "rhi/Foreign.h"
#include "rhi/HandlePool.h"
#include "rhi/Multisample.h"
#include "rhi/Rhi.h"

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include <D3D12MemAlloc.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace eng::rhi::d3d12 {

using Microsoft::WRL::ComPtr;
using dxgi::hrString;
using dxgi::narrow;
using dxgi::toDxgiFormat;

inline constexpr uint32_t kFramesInFlight = 2;
inline constexpr uint32_t kMaxVertexBuffers = D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT;

struct Buffer {
    ComPtr<D3D12MA::Allocation> allocation; // null for a dynamic buffer
    ID3D12Resource* resource = nullptr;     // dynamic: the copy resolved for the open frame (resolveBuffer)
    uint64_t size = 0;       // BufferDesc::size
    uint64_t allocBytes = 0; // the resource's width (uniform buffers: whole 256-byte blocks, storage: whole words)
    BufferUsage usage = BufferUsage::None;
    std::byte* mapped = nullptr; // hostVisible / dynamic
    // BufferDesc::dynamic: one persistently mapped UPLOAD copy per frame slot, refreshed from `shadow` when the frame of
    // its slot first binds the buffer (the scheme of vulkan/VkCommon.h Buffer).
    bool dynamic = false;
    struct Copy {
        ComPtr<D3D12MA::Allocation> allocation;
        std::byte* mapped = nullptr;
        uint64_t version = 0;
    };
    Copy copies[kFramesInFlight];
    std::vector<std::byte> shadow;
    uint64_t version = 0;
    uint64_t updatedEpoch = 0; // frame epoch of the last updateBuffer (at most one per frame)
    // State in the open frame's list (D3D12Device::bufferState): a buffer is in COMMON at the start of every list, and a
    // draw or dispatch that reads or writes it promotes it.
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    uint64_t stateEpoch = 0; // frame epoch that `state` belongs to
};

struct Texture {
    ComPtr<D3D12MA::Allocation> allocation;
    ComPtr<ID3D12Resource> backBuffer; // swapchain images only (then no allocation)
    ID3D12Resource* resource = nullptr;
    TextureDesc desc;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; // of the views; the resource of a sampled depth texture is typeless
    uint32_t planes = 1;                      // 2 for D24_UNORM_S8_UINT
    // Real state per subresource (layer * mipLevels + mip), in record order.
    std::vector<D3D12_RESOURCE_STATES> states;
    bool written = false; // uploaded or rendered into (readback refuses a texture that never was)
    // CPU descriptors: one RTV per subresource, one DSV, one full-resource SRV (ptr 0 = none).
    std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs;
    D3D12_CPU_DESCRIPTOR_HANDLE dsv{};
    D3D12_CPU_DESCRIPTOR_HANDLE srv{};
    // generateMips: shader-visible views of the source levels, made by its first call (createMipViews).
    uint32_t mipViews = 0, mipViewCount = 0;
};

// Plan F7 Task 6 (D3D12Swapchain.cpp).
struct Swapchain {
    ComPtr<IDXGISwapChain3> swapchain;
    SwapchainDesc desc;
    UINT flags = 0;
    bool tearing = false;              // DXGI_FEATURE_PRESENT_ALLOW_TEARING
    std::vector<TextureHandle> images; // one per buffer; empty: size 0
};

struct Sampler {
    D3D12_SAMPLER_DESC desc{};
};

struct SignatureInput {
    std::string semantic; // upper case, without the index
    UINT index = 0;
    DXGI_FORMAT format = DXGI_FORMAT_R32_FLOAT; // one component of the element's type
};

struct Shader {
    ShaderStage stage = ShaderStage::Vertex;
    std::string entry;
    std::vector<uint8_t> code; // signed DXIL container
    ShaderReflection reflection;
    // Vertex shader: every user element of the DXIL input signature. DXC keeps the inputs the entry point never reads (the
    // reflection, taken from the SPIR-V, does not list them), and a pipeline's input layout must declare those too.
    std::vector<SignatureInput> inputs;
};
// The input signature (part ISG1) of a DXIL container; nullopt for a malformed container.
std::optional<std::vector<SignatureInput>> readInputSignature(std::span<const uint8_t> container);

// ResourceState -> the legacy barrier state. depth: a depth / stencil format (ShaderRead then keeps read-only depth use).
D3D12_RESOURCE_STATES toD3D12State(ResourceState s, bool depth);
bool isDepthFormat(Format f);

// CPU-only descriptors of one heap type, in pages of `pageSize`; released descriptors are reused.
class CpuDescriptors {
public:
    void init(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, uint32_t pageSize);
    D3D12_CPU_DESCRIPTOR_HANDLE allocate(HRESULT& hr); // ptr 0 and a failure code when a new page cannot be made
    void release(D3D12_CPU_DESCRIPTOR_HANDLE handle);  // ptr 0: nothing
    void shutdown();

private:
    ID3D12Device* device_ = nullptr;
    D3D12_DESCRIPTOR_HEAP_TYPE type_ = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    uint32_t pageSize_ = 0;
    std::vector<ComPtr<ID3D12DescriptorHeap>> pages_;
    std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> free_;
};

class D3D12Device;

class D3D12CommandList final : public ICommandList {
public:
    explicit D3D12CommandList(D3D12Device& device) : dev_(device) {}
    void begin(ID3D12GraphicsCommandList* cmd); // null after device removal: every call then does nothing

    void barrier(std::span<const TextureBarrier> barriers) override;
    void barrier(std::span<const BufferBarrier> barriers) override; // D3D12Compute.cpp
    void beginRenderPass(const RenderPassDesc& desc) override;
    void endRenderPass() override;
    void setPipeline(PipelineHandle pipeline) override;
    void setBindGroup(uint32_t space, BindGroupHandle group) override;
    void setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) override;
    void setIndexBuffer(BufferHandle buffer, IndexType type, uint64_t offset) override;
    void setViewport(const Viewport& viewport) override;
    void setScissor(const Rect& rect) override;
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) override;
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                     uint32_t firstInstance) override;
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override; // D3D12Compute.cpp
    void generateMips(TextureHandle texture) override;

    uint64_t drawRootArgumentSets() const { return drawRootArgumentSets_; } // of all frames; D3D12Testing.h

private:
    struct BoundGroup {
        std::shared_ptr<const BindGroup> group; // kept here: a group may be destroyed between its bind and the draw
        std::vector<D3D12_GPU_VIRTUAL_ADDRESS> addresses; // per layout entry
        bool stale = false; // root arguments not set yet
    };
    bool applyState();
    // The root arguments of one bind group, for a draw or (compute) a dispatch; promotes the state of its buffers.
    void setRootArguments(const RootLayout::Space& params, const BoundGroup& bound, bool compute);

    D3D12Device& dev_;
    ID3D12GraphicsCommandList* cmd_ = nullptr;
    bool inRenderPass_ = false;
    PipelineHandle pipeline_;
    bool pipelineStale_ = false;
    std::shared_ptr<const RootLayout> root_; // the root signature set in the list
    std::array<BoundGroup, kMaxSpaces> bound_;
    std::array<BoundGroup, kMaxSpaces> computeBound_; // of the bound compute pipeline; every setPipeline clears them
    std::array<D3D12_VERTEX_BUFFER_VIEW, kMaxVertexBuffers> vertexBuffers_{};
    bool vertexBuffersStale_ = false;
    uint64_t drawRootArgumentSets_ = 0;
    D3D12_VIEWPORT viewport_{};
    D3D12_RECT scissor_{};
    bool samplesFit(); // the bound pipeline and the render pass; else the draw is skipped
    PassSamples samples_;
    std::vector<std::pair<TextureHandle, TextureHandle>> resolves_; // of the open render pass: from, to
    friend class D3D12Foreign;
    friend class D3D12Device; // samples_, at the end of a frame
};

// Foreign.h (plan F9 Task 2).
class D3D12Foreign final : public IForeignAccess {
public:
    explicit D3D12Foreign(D3D12Device& device) : dev_(device) {}
    Result<ForeignTexture> texture(TextureHandle texture) override;
    Result<void> record(ICommandList& cmd, const std::function<Result<void>(const ForeignCommands&)>& record) override;
    void defer(std::function<void()> release) override;
    std::string vulkanNeedsMissing(std::string_view name) const override;

private:
    D3D12Device& dev_;
};

class D3D12Device final : public IDevice {
public:
    static Result<std::unique_ptr<IDevice>> create(const DeviceDesc& desc);
    ~D3D12Device() override;

    const DeviceCaps& caps() const override { return caps_; }
    Result<BufferHandle> createBuffer(const BufferDesc& desc, std::span<const std::byte> init) override;
    Result<void> updateBuffer(BufferHandle buffer, std::span<const std::byte> data) override;
    Result<TextureHandle> createTexture(const TextureDesc& desc, std::span<const SubresourceData> init) override;
    Result<SamplerHandle> createSampler(const SamplerDesc& desc) override;
    Result<ShaderHandle> createShader(const ShaderBlob& blob) override;
    Result<PipelineHandle> createGraphicsPipeline(const GraphicsPipelineDesc& desc) override;
    Result<PipelineHandle> createComputePipeline(const ComputePipelineDesc& desc) override; // D3D12Compute.cpp
    Result<BindGroupHandle> createBindGroup(const BindGroupDesc& desc) override;
    BufferBinding allocTransient(uint64_t size, uint64_t align) override;
    Result<SwapchainHandle> createSwapchain(const SwapchainDesc& desc) override; // D3D12Swapchain.cpp, as the four below
    Result<TextureHandle> acquireNextImage(SwapchainHandle swapchain) override;
    Result<void> resizeSwapchain(SwapchainHandle swapchain, uint32_t width, uint32_t height) override;
    Result<void> setSwapchainVsync(SwapchainHandle swapchain, bool vsync) override;
    Result<void> present(SwapchainHandle swapchain) override;
    void destroy(Handle handle) override;
    ICommandList& beginFrame() override;
    Result<void> submitAndWait() override;
    Result<Image> readback(TextureHandle texture) override;
    Result<std::vector<std::byte>> readbackSubresource(TextureHandle texture, uint32_t mip, uint32_t layer) override;
    uint32_t validationErrorCount() const override { return validationErrors_; }
    double gpuFrameMs() const override { return gpuFrameMs_; }
    NativeHandles nativeHandles() const override;
    IForeignAccess* foreign() override { return &foreign_; }

    // --- internal (backend files) ---
    // D3D12Validation.cpp: info queue -> log + counter. After a device removal the messages are logged, not counted.
    void drainMessages();
    void reportValidation(const std::string& message); // an RHI-level validation error (counted: exit 4)
    Error validationError() const;                     // exit 4 with the first message
    Result<void> frameStatus(); // the errors recorded since the last frame: validation, then sample counts
    uint32_t sampleCounts(Format f) const;             // bit n = 2^n samples
    Error hrError(const char* what, HRESULT hr);       // exit 5 on device removal, 4 with validation messages, else 2
    bool removed();                                    // GetDeviceRemovedReason, remembered
    Error removedError() const;                        // exit 5 "d3d12: device removed (<hr>)"

    size_t stagingCount() const; // D3D12Testing.h
    uint64_t drawRootArgumentSets() const { return cmdList_->drawRootArgumentSets(); } // D3D12Testing.h
    HandlePool<Buffer>& buffers() { return buffers_; }
    HandlePool<Texture>& textures() { return textures_; }
    HandlePool<Pipeline>& pipelines() { return pipelines_; }
    HandlePool<std::shared_ptr<const BindGroup>>& bindGroups() { return bindGroups_; }
    const DescriptorHeap& viewHeap() const { return viewHeap_; }
    const DescriptorHeap& samplerHeap() const { return samplerHeap_; }
    const SamplerTableCache& samplerTables() const { return samplerTables_; }
    // The resource of `b` for the open frame: b.resource, or a dynamic buffer's copy of this frame slot, refreshed.
    ID3D12Resource* resolveBuffer(Buffer& b);
    D3D12_RESOURCE_STATES& bufferState(Buffer& b) const; // Buffer::state of the open list (D3D12Compute.cpp)
    // Appends the barriers that bring the subresource (or every one of `t`) to `after`, and updates the tracker.
    static void transition(Texture& t, D3D12_RESOURCE_STATES after, std::vector<D3D12_RESOURCE_BARRIER>& out);
    static void transitionSubresource(Texture& t, uint32_t mip, uint32_t layer, D3D12_RESOURCE_STATES after,
                                      std::vector<D3D12_RESOURCE_BARRIER>& out);
    // generateMips (D3D12Mips.cpp).
    Result<ID3D12PipelineState*> mipPipeline(DXGI_FORMAT format);
    ID3D12RootSignature* mipRoot() const { return mipRoot_.Get(); }
    Result<void> createMipViews(Texture& t);

private:
    static constexpr uint64_t kTransientRingBytes = 4ull << 20; // per frame in flight
    static constexpr uint64_t kPendingUploadBytes = 256ull << 20; // staging memory held before an early submission

    friend class D3D12Foreign;
    D3D12Device() = default;
    Result<void> init(const DeviceDesc& desc);
    Result<void> pickAdapter(const DeviceDesc& desc, ComPtr<IDXGIAdapter1>& adapter);
    void queryCaps(); // limits, formats, features of caps_
    // D3D12Swapchain.cpp
    Error presentError(const char* what, HRESULT hr); // of a DXGI call: DXGI may report a removal first
    Result<void> waitIdle();                          // also behind the last Present; then runs the deferred releases
    Result<void> wrapBackBuffers(Swapchain& sc);
    void releaseBackBuffers(Swapchain& sc);
    void destroySwapchain(Swapchain& sc);
    void reportLiveObjects(); // D3D12Validation.cpp: the end of the destructor

    // Buffer memory: an UPLOAD (persistently mapped) or READBACK heap buffer.
    Result<ComPtr<D3D12MA::Allocation>> hostBuffer(uint64_t bytes, D3D12_HEAP_TYPE heap, const char* what,
                                                   std::byte** mapped);
    Result<void> createViews(Texture& t);
    void destroyViews(const Texture& t);

    // Equal layouts (names, registers, stages, sizes) share one object: compatibility is a pointer comparison.
    std::shared_ptr<const BindGroupLayout> internLayout(BindGroupLayout&& layout);
    // Cached by the serialized root signature (D3D12RootSignature.cpp).
    Result<std::shared_ptr<const RootLayout>> rootLayoutFor(std::span<const std::shared_ptr<const BindGroupLayout>> layouts);
    void releaseDescriptors(const BindGroup& g, uint64_t serial);

    // --- transfers (D3D12Upload.cpp): one list for uploads and readback copies, submitted before the next frame's.
    struct TransferBatch {
        ComPtr<ID3D12CommandAllocator> allocator;
        std::vector<ComPtr<D3D12MA::Allocation>> staging;
        uint64_t serial = 0; // of its submission
    };
    Result<ID3D12GraphicsCommandList*> openTransfers();
    Result<void> flushTransfers();
    Result<void> uploadBuffer(const Buffer& dst, std::span<const std::byte> data);
    Result<void> uploadTexture(Texture& dst, std::span<const SubresourceData> init);
    Result<std::vector<std::byte>> copyOut(Texture& t, uint32_t mip, uint32_t layer); // tightly packed rows

    // --- submission
    Result<void> submitList(ID3D12GraphicsCommandList* list, uint64_t& serial); // Close, execute, signal
    Result<void> submitFrame();
    Result<void> waitSerial(uint64_t serial); // bounded waits + GetDeviceRemovedReason; drains the messages
    void resolveDeferred(uint64_t serial);
    // Serial after which an object destroyed now is free: kOpenSerial while a list that may use it is open.
    uint64_t releaseSerial() const { return recording_ || openBatch_.allocator ? kOpenSerial : nextSerial_ - 1; }
    void defer(std::function<void()> fn);
    void runDeferred(bool all);

    struct Frame {
        ComPtr<ID3D12CommandAllocator> allocator;
        uint64_t serial = 0;
        BufferHandle ring; // allocTransient
        uint64_t ringUsed = 0;
        bool timed = false; // its two timestamps are in the submitted list and not read yet
    };

    DeviceCaps caps_;
    bool validation_ = false;
    bool gpuValidation_ = false;
    bool settingsHeld_ = false; // registered in the process-wide validation settings (D3D12Validation.cpp)
    LUID luid_{};
    bool luidHeld_ = false;
    ComPtr<IDXGIFactory6> factory_;
    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12InfoQueue> infoQueue_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<D3D12MA::Allocator> allocator_;
    ComPtr<ID3D12Fence> fence_;
    HANDLE fenceEvent_ = nullptr;
    CpuDescriptors rtvHeap_, dsvHeap_, srvHeap_;
    DescriptorHeap viewHeap_, samplerHeap_; // shader visible
    SamplerTableCache samplerTables_;
    std::vector<std::shared_ptr<const BindGroupLayout>> layouts_;
    std::unordered_map<std::string, std::shared_ptr<const RootLayout>> rootLayouts_;
    ComPtr<ID3D12RootSignature> mipRoot_;
    std::map<DXGI_FORMAT, ComPtr<ID3D12PipelineState>> mipPipelines_;

    Frame frames_[kFramesInFlight];
    ComPtr<ID3D12GraphicsCommandList> frameList_;
    std::unique_ptr<D3D12CommandList> cmdList_;
    uint32_t frameIndex_ = 0;
    // GPU frame time (plan F7 Task 4): timestamps 2 i and 2 i + 1 of frame slot i, resolved into a readback buffer. Without
    // timestamp support the heap is null.
    void readTimestamps(); // of every finished frame, oldest first
    ComPtr<ID3D12QueryHeap> timestampHeap_;
    ComPtr<D3D12MA::Allocation> timestamps_;
    uint64_t timestampFrequency_ = 0;
    bool timing_ = false; // the open frame's list has its first timestamp
    double gpuFrameMs_ = 0.0;
    bool recording_ = false;
    uint64_t frameEpoch_ = 0;      // incremented by every beginFrame (updateBuffer: once per buffer per frame)
    uint64_t nextSerial_ = 1;      // serial of the next submission
    uint64_t completedSerial_ = 0; // every submission <= this has finished on the GPU

    ComPtr<ID3D12GraphicsCommandList> transferList_;
    std::vector<TransferBatch> transferBatches_; // submitted or free (serial <= completedSerial_)
    TransferBatch openBatch_;                    // allocator set while the transfer list is recording
    uint64_t pendingUploadBytes_ = 0;

    HandlePool<Buffer> buffers_;
    HandlePool<Texture> textures_;
    HandlePool<Swapchain> swapchains_;
    HandlePool<Shader> shaders_;
    HandlePool<Sampler> samplers_;
    HandlePool<Pipeline> pipelines_;
    HandlePool<std::shared_ptr<const BindGroup>> bindGroups_;
    std::vector<std::pair<uint64_t, std::function<void()>>> deferred_; // (serial, destroy)
    D3D12Foreign foreign_{*this};

    uint32_t validationErrors_ = 0;
    std::string firstMessage_;
    bool deviceLost_ = false;
    HRESULT removedReason_ = S_OK;
};

// Process-wide debug-layer state (D3D12Validation.cpp). acquire: before D3D12CreateDevice; enables or disables the debug
// layer and GPU-based validation when no D3D12 device is live, Error{2} when a live one has other settings, Error{4}
// without the debug layer.
Result<void> acquireValidationSettings(bool validation, bool gpuValidation);
void releaseValidationSettings();
// Devices per adapter: D3D12CreateDevice returns the same ID3D12Device for one adapter, so only the last one destroyed can
// report live objects. release returns true for the last one.
void acquireAdapter(LUID luid);
bool releaseAdapter(LUID luid);

} // namespace eng::rhi::d3d12
