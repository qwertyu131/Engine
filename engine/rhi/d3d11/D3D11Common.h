#pragma once
// D3D11 backend internals (plan F2 Task 2). Not part of the public RHI.
//   - the explicit RHI model is emulated: barriers are no-ops, the command list records straight into
//     the immediate context;
//   - every stage binds from its own reflection (D3D11 slots are per stage and permutation, F1);
//   - validation: D3D11_CREATE_DEVICE_DEBUG + ID3D11InfoQueue. The queue is drained after every call
//     that can produce messages; WARNING / ERROR / CORRUPTION are logged and counted.
#include "rhi/DxgiCommon.h"
#include "rhi/Foreign.h"
#include "rhi/HandlePool.h"
#include "rhi/Multisample.h"
#include "rhi/Rhi.h"

#include <d3d11_4.h> // ID3D11Fence / ID3D11DeviceContext4 (the GPU wait); includes d3d11_1.h
#include <d3d11sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <functional>
#include <memory>
#include <variant>
#include <utility>
#include <string>
#include <vector>

namespace eng::rhi::d3d11 {

using Microsoft::WRL::ComPtr;

struct Buffer {
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11ShaderResourceView> srv;  // Storage: raw (ByteAddressBuffer, the SPIRV-Cross form)
    ComPtr<ID3D11UnorderedAccessView> uav; // Storage on FL11+: raw
    uint64_t size = 0;       // BufferDesc::size
    uint64_t allocBytes = 0; // D3D11_BUFFER_DESC::ByteWidth (uniform buffers: whole 256-byte blocks)
    BufferUsage usage = BufferUsage::None;
    bool dynamic = false;     // plan F4 Task 3: USAGE_DYNAMIC, written with updateBuffer (Map WRITE_DISCARD)
    bool hostVisible = false; // BufferDesc::hostVisible: not compute-writable (plan F6b Task 2, as on Vulkan)
    uint64_t updatedFrame = 0; // frameSerial_ of the last updateBuffer (at most one per frame)
};

struct Sampler {
    ComPtr<ID3D11SamplerState> sampler;
};

// A bind group resolved to D3D11 slots: one entry per (stage, register class, slot) from each stage's own
// reflection (D3D11 slots are per stage and per permutation, F1).
struct BindGroup {
    struct Slot {
        uint32_t stage = kStageVertex;
        char registerClass = 'b';
        uint32_t slot = 0;
        uint32_t sizeBytes = 0; // cbuffer: reflected size
        std::variant<BufferBinding, TextureHandle, SamplerHandle> resource;
    };
    uint32_t space = 0;
    BindGroupLayout layout;
    std::vector<Slot> slots;
};

struct Texture {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> rtv;
    // One RTV per subresource (layer * mipLevels + mip) of a render target with more than one (plan F3 Task 5).
    std::vector<ComPtr<ID3D11RenderTargetView>> subRtvs;
    ComPtr<ID3D11DepthStencilView> dsv;
    ComPtr<ID3D11ShaderResourceView> srv;
    TextureDesc desc;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    bool swapchainImage = false; // a swapchain back buffer (plan F2 Task 6)
};

// DXGI flip-model swapchain (plan F2 Task 6, D3D11Swapchain.cpp). The buffers are UNORM (flip model
// rejects sRGB buffer formats); an sRGB SwapchainDesc::format gets an sRGB render-target view.
struct Swapchain {
    ComPtr<IDXGISwapChain1> swapchain;
    SwapchainDesc desc;         // width / height = the current buffer size (0 = minimised at creation)
    UINT flags = 0;             // DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING when supported (same on create / resize)
    bool tearing = false;
    TextureHandle backBuffer;   // null while the size is 0
};

struct Shader {
    ShaderStage stage = ShaderStage::Vertex;
    std::string entry;
    std::vector<uint8_t> code; // DXBC (the VS bytecode is needed for CreateInputLayout)
    ShaderReflection reflection;
    // Tier the shader model needs (plan F2 Task 7): SM 4.x = 0, SM 5.0 = 1. Above the device's tier the
    // blob is kept without a driver object (vs / ps / cs null); createGraphicsPipeline / createComputePipeline reject it.
    int requiredTier = 1;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11ComputeShader> cs; // plan F6b Task 2
};

struct Pipeline {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11ComputeShader> cs; // set = a compute pipeline (plan F6b Task 2); every graphics member is then unused
    ComPtr<ID3D11InputLayout> inputLayout;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3D11BlendState> blend;
    D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
    std::vector<uint32_t> strides; // per vertex buffer slot, from the pipeline's vertex layout
    std::vector<BindGroupLayout> bindGroupLayouts; // reflection-derived, per-stage registers
    uint32_t uavStartSlot = 0; // the PS reflection's renderTargets (F1: u slots start after the render targets)
    bool vsHasMorphStorage = false;
    uint32_t samples = 1; // GraphicsPipelineDesc::sampleCount
    std::string name;
};

// The range of a uniform-buffer binding for *SetConstantBuffers1: first / count in 16-byte constants, both multiples of
// 16; the count covers the reflected size and is clamped to the rest of the buffer (allocBytes and offset are multiples
// of 256). whole: no offset and no size given, the entire buffer is bound (null ranges).
struct ConstantRange {
    bool whole = false;
    UINT first = 0;
    UINT count = 0;
};
ConstantRange constantRange(const Buffer& b, const BufferBinding& bb, uint32_t reflectedBytes); // D3D11BindGroups.cpp

using dxgi::hrString;
using dxgi::narrow;
using dxgi::toDxgiFormat;

class D3D11Device;

class D3D11CommandList final : public ICommandList {
public:
    explicit D3D11CommandList(D3D11Device& device) : dev_(device) {}
    void begin();

    void barrier(std::span<const TextureBarrier> barriers) override; // no-op (implicit API)
    void barrier(std::span<const BufferBarrier> barriers) override;  // no-op (implicit API)
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override;      // D3D11Compute.cpp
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
    void generateMips(TextureHandle texture) override; // plan F6 Task 7

private:
    static constexpr uint32_t kMaxVertexBuffers = D3D11_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT;
    void flushVertexBuffers();
    // A bind group set for a compute pipeline, resolved at setBindGroup and applied by each dispatch (D3D11Compute.cpp).
    // It keeps its views alive: the caller may destroy the group or a buffer right after setBindGroup, as for a draw.
    struct ComputeSlot {
        char registerClass = 'b';
        UINT slot = 0;
        ConstantRange range;
        ComPtr<ID3D11Buffer> constants;
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11UnorderedAccessView> uav;
        ComPtr<ID3D11SamplerState> sampler;
    };
    struct ComputeGroup {
        uint32_t space = 0;
        std::vector<ComputeSlot> slots;
    };
    void setComputeGroup(const BindGroup& group);

    D3D11Device& dev_;
    PipelineHandle pipeline_;
    bool inRenderPass_ = false;
    std::array<std::pair<BufferHandle, uint64_t>, kMaxVertexBuffers> vertexBuffers_{};
    bool vertexBuffersDirty_ = false;
    std::vector<ComputeGroup> computeGroups_; // of the bound compute pipeline, one per space
    // True from IForeignAccess::record to the next graphics setPipeline. The runtime drops a draw without shaders, and says
    // nothing; reports it (D3D11Foreign.cpp).
    bool drawWithoutPipeline();
    bool foreignRecorded_ = false;
    bool samplesFit(); // the bound pipeline and the render pass; else the draw is skipped
    PassSamples samples_;
    std::vector<std::pair<TextureHandle, TextureHandle>> resolves_; // of the open render pass: from, to
    friend class D3D11Foreign;
    friend class D3D11Device; // samples_, at the end of a frame
};

// Foreign.h (plan F9 Task 2).
class D3D11Foreign final : public IForeignAccess {
public:
    explicit D3D11Foreign(D3D11Device& device) : dev_(device) {}
    Result<ForeignTexture> texture(TextureHandle texture) override;
    Result<void> record(ICommandList& cmd, const std::function<Result<void>(const ForeignCommands&)>& record) override;
    void defer(std::function<void()> release) override;
    std::string vulkanNeedsMissing(std::string_view name) const override;

private:
    D3D11Device& dev_;
};

class D3D11Device final : public IDevice {
public:
    static Result<std::unique_ptr<IDevice>> create(const DeviceDesc& desc);
    ~D3D11Device() override;

    const DeviceCaps& caps() const override { return caps_; }
    Result<BufferHandle> createBuffer(const BufferDesc& desc, std::span<const std::byte> init) override;
    Result<void> updateBuffer(BufferHandle buffer, std::span<const std::byte> data) override; // plan F4 Task 3
    Result<TextureHandle> createTexture(const TextureDesc& desc, std::span<const SubresourceData> init) override;
    Result<SamplerHandle> createSampler(const SamplerDesc& desc) override;
    Result<ShaderHandle> createShader(const ShaderBlob& blob) override;
    Result<PipelineHandle> createGraphicsPipeline(const GraphicsPipelineDesc& desc) override;
    Result<PipelineHandle> createComputePipeline(const ComputePipelineDesc& desc) override; // D3D11Compute.cpp
    Result<BindGroupHandle> createBindGroup(const BindGroupDesc& desc) override;
    BufferBinding allocTransient(uint64_t size, uint64_t align) override;
    Result<SwapchainHandle> createSwapchain(const SwapchainDesc& desc) override;
    Result<TextureHandle> acquireNextImage(SwapchainHandle swapchain) override;
    Result<void> resizeSwapchain(SwapchainHandle swapchain, uint32_t width, uint32_t height) override;
    Result<void> setSwapchainVsync(SwapchainHandle swapchain, bool vsync) override;
    void destroy(Handle handle) override;
    ICommandList& beginFrame() override;
    Result<void> submitAndWait() override;
    Result<void> present(SwapchainHandle swapchain) override;
    Result<Image> readback(TextureHandle texture) override;
    Result<std::vector<std::byte>> readbackSubresource(TextureHandle texture, uint32_t mip, uint32_t layer) override;
    uint32_t validationErrorCount() const override { return validationErrors_; }
    double gpuFrameMs() const override { return gpuFrameMs_; }
    NativeHandles nativeHandles() const override;
    IForeignAccess* foreign() override { return &foreign_; }

    // --- internal (backend files) ---
    void drainMessages();         // D3D11Validation.cpp: info queue -> log + counter
    // An RHI-level validation error (D3D11Validation.cpp): logged and counted like a debug-layer ERROR, so
    // submitAndWait / present return exit 4 with it (plan F3 Task 1: setBindGroup layout check).
    void reportValidation(const std::string& message);
    Error validationError() const; // exit 4 with the first message
    Result<void> frameStatus();    // the errors recorded since the last frame: validation, then sample counts
    uint32_t sampleCounts(Format f) const; // bit n = 2^n samples
    Error hrError(const char* what, long hr); // exit 5 on device removal, 4 with validation messages, else 2

    ID3D11DeviceContext1* context() const { return context_.Get(); }
    HandlePool<Buffer>& buffers() { return buffers_; }
    HandlePool<Texture>& textures() { return textures_; }
    HandlePool<Pipeline>& pipelines() { return pipelines_; }
    HandlePool<BindGroup>& bindGroups() { return bindGroups_; }
    HandlePool<Sampler>& samplers() { return samplers_; }
    // Copies the transient allocations written since the last flush into the dynamic ring (Map
    // DISCARD on the first flush of a frame, NO_OVERWRITE after it) and unmaps it. Before every draw.
    void flushTransient();
    void resetTransient(); // beginFrame

private:
    friend class D3D11Foreign;
    D3D11Device() = default;
    Result<void> init(const DeviceDesc& desc);
    void queryCaps(D3D_FEATURE_LEVEL level); // plan F2 Task 7: limits, formats, features of caps_
    Result<void> wrapBackBuffer(Swapchain& sc); // D3D11Swapchain.cpp: back buffer 0 -> RHI texture

    DeviceCaps caps_;
    bool validation_ = false;
    ComPtr<IDXGIFactory1> factory_;
    ComPtr<ID3D11Device1> device_;
    ComPtr<ID3D11DeviceContext1> context_;
    ComPtr<ID3D11InfoQueue> infoQueue_;
    ComPtr<ID3D11Query> eventQuery_;
    // The GPU wait of submitAndWait (F5 Task 6 review fix). With ID3D11Device5 / ID3D11DeviceContext4 (Windows 10
    // 1703+ runtime, a WDDM 2 driver): Signal(fence_, ++fenceValue_), Flush, SetEventOnCompletion(fenceEvent_) and a
    // kernel wait on the event. Without them: the GetData(EVENT) poll of eventQuery_. On this RTX 3070 Ti the poll
    // made one GetData call per frame block ~14 ms and return on the 15.6 ms system timer tick (every D3D11 frame
    // sat on a 15.6 ms step); the event wait does not depend on the timer resolution (build/f5_fix2/diag_wait.log).
    ComPtr<ID3D11DeviceContext4> context4_;
    ComPtr<ID3D11Fence> fence_;
    HANDLE fenceEvent_ = nullptr;
    uint64_t fenceValue_ = 0;
    std::unique_ptr<D3D11CommandList> cmdList_;
    bool recording_ = false;
    // GPU frame time (plan F7 Task 4): a ring of query triples. readTimers takes what is ready and never waits; a frame
    // that finds its triple still in use is not timed.
    struct FrameTimer {
        ComPtr<ID3D11Query> disjoint, begin, end;
        bool pending = false; // issued, not read
    };
    Result<void> createTimers();
    void beginTimer();
    void endTimer(); // before the frame's submit / Present
    void readTimers();
    std::array<FrameTimer, 4> timers_;
    uint32_t timerIndex_ = 0; // the next frame's, i.e. the oldest
    bool timing_ = false;     // the open frame has begun a timer
    double gpuFrameMs_ = 0.0;
    uint64_t frameSerial_ = 0; // incremented by every beginFrame (updateBuffer: once per buffer per frame)

    // IForeignAccess::defer (D3D11Foreign.cpp).
    struct Release {
        uint64_t frame = 0;       // frameSerial_ of the defer
        ComPtr<ID3D11Query> done; // event query behind that frame; null while the frame is open
        std::function<void()> fn;
    };
    void closeReleases();                 // at the end of a frame: the event query
    void runReleases(uint64_t lastFrame); // those of the frames up to lastFrame; waits for the GPU
    std::vector<Release> releases_;
    D3D11Foreign foreign_{*this};

    HandlePool<Buffer> buffers_;
    HandlePool<Texture> textures_;
    HandlePool<Shader> shaders_;
    HandlePool<Pipeline> pipelines_;
    HandlePool<Sampler> samplers_;
    HandlePool<BindGroup> bindGroups_;
    HandlePool<Swapchain> swapchains_;

    // Transient uniforms (plan F2 Task 4): D3D11_USAGE_DYNAMIC constant buffer ring + CPU shadow. allocTransient
    // hands out shadow memory; flushTransient() copies it into the ring before a draw.
    static constexpr uint64_t kTransientRingBytes = 4ull << 20;
    BufferHandle ring_;
    std::vector<std::byte> ringShadow_;
    uint64_t ringUsed_ = 0;     // bytes allocated this frame
    uint64_t ringFlushed_ = 0;  // bytes already copied into the ring this frame
    bool ringDiscarded_ = false; // the first Map of the frame (DISCARD) happened
    bool constantBufferOffsetting_ = false;    // D3D11_FEATURE_D3D11_OPTIONS
    bool mapNoOverwriteOnDynamicCb_ = false;   // D3D11_FEATURE_D3D11_OPTIONS

    uint32_t validationErrors_ = 0;
    std::string firstMessage_;
    bool deviceLost_ = false;
};

} // namespace eng::rhi::d3d11
