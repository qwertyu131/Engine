#pragma once
// Metal backend internals (plan F13). Included by .mm files only; ARC owns every Metal object.
//   - direct binding, no argument buffers;
//   - buffers are in shared storage; textures are private and are filled and read by blits;
//   - Metal tracks the hazards itself (default tracking mode), so barriers are no-ops;
//   - validation: the API validation layer (MTL_DEBUG_LAYER=1). It has no message callback: a wrong call aborts the process,
//     and apps/common/MetalValidation.mm turns that into exit code 4. validationErrorCount() counts what comes back as an
//     error: failed command buffers and failed object creations.
#include "rhi/HandlePool.h"
#include "rhi/Rhi.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

namespace eng::rhi::metal {

inline constexpr uint32_t kFramesInFlight = 2; // Rhi.h beginFrame

// --- MtlFormats.mm: no device needed ----------------------------------------------------------------

struct MetalFeatures {
    bool mac2 = false, apple4 = false, apple7 = false;
    bool bc = false;
    bool unified = false;
    uint32_t osMajor = 0;
    std::string name{};
    bool float32Filter = false;        // supports32BitFloatFiltering
    bool rayTracing = false;           // supportsRaytracing
    bool argumentBuffersTier2 = false; // argumentBuffersSupport
    uint32_t sampleCounts = 1;         // bit n = 2^n samples (DeviceCaps::msaaSampleCounts)
    uint32_t mslMajor = 0, mslMinor = 0; // newest shading language of the system (MTLCompileOptions)
};

MetalFeatures readFeatures(id<MTLDevice> device);
MTLPixelFormat pixelFormat(Format f); // MTLPixelFormatInvalid: no texture format of that kind
bool formatSupported(Format f, const MetalFeatures& m);
// Error{3} without the family Mac2 or Apple4. The Metal3 family is not asked for (plan F13, M2): the paravirtual device of a
// hosted runner denies it although it runs MSL 3.0.
Result<DeviceCaps> capsFrom(const MetalFeatures& m);

// --- MtlValidation.mm -------------------------------------------------------------------------------

bool validationLayerActive(id<MTLDevice> device);
bool isDeviceLoss(NSError* error); // a failed command buffer: the device is gone, not a wrong command


// --- device -----------------------------------------------------------------------------------------

struct Buffer {
    // One Metal buffer; a dynamic buffer has one per frame in flight (Rhi.h updateBuffer).
    std::array<id<MTLBuffer>, kFramesInFlight> copies{};
    uint64_t size = 0;
    BufferUsage usage = BufferUsage::None;
    bool hostVisible = false;
    bool dynamic = false;
    std::vector<std::byte> shadow; // dynamic: the newest contents
    uint64_t version = 0;          // of the shadow
    std::array<uint64_t, kFramesInFlight> copyVersions{};
    uint64_t updatedFrame = 0; // frame number of the last updateBuffer
};

struct Texture {
    TextureDesc desc;
    id<MTLTexture> texture = nil;
    bool written = false; // has contents: initial data, or it was an attachment
};

struct Sampler {
    id<MTLSamplerState> state = nil;
};

struct Shader {
    id<MTLFunction> function = nil;
    ShaderStage stage = ShaderStage::Vertex;
    ShaderReflection reflection;
};

class MetalDevice;

class MetalCommandList final : public ICommandList {
public:
    explicit MetalCommandList(MetalDevice& device) : dev_(device) {}
    void begin(id<MTLCommandBuffer> commands);
    void end(); // closes an open encoder and lets the command buffer go
    bool inRenderPass() const { return renderPass_ != nil; }

    void barrier(std::span<const TextureBarrier> barriers) override;
    void barrier(std::span<const BufferBarrier> barriers) override;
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
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override;
    void generateMips(TextureHandle texture) override;

private:
    void notImplemented(const char* what); // plan F13 Task 6

    MetalDevice& dev_;
    id<MTLCommandBuffer> commands_ = nil;
    id<MTLRenderCommandEncoder> renderPass_ = nil;
};

// Every entry point has its own @autoreleasepool: the caller may have none.
// Lifetime: a command buffer retains what it uses until it completed (retainedReferences, the default), so destroy() only
// drops the reference of the pool.
class MetalDevice final : public IDevice {
public:
    MetalDevice(id<MTLDevice> device, id<MTLCommandQueue> queue, DeviceCaps caps);
    ~MetalDevice() override;
    Result<void> init();

    const DeviceCaps& caps() const override { return caps_; }
    Result<BufferHandle> createBuffer(const BufferDesc& desc, std::span<const std::byte> init) override;
    Result<void> updateBuffer(BufferHandle buffer, std::span<const std::byte> data) override;
    Result<TextureHandle> createTexture(const TextureDesc& desc, std::span<const SubresourceData> init) override;
    Result<SamplerHandle> createSampler(const SamplerDesc& desc) override;
    Result<ShaderHandle> createShader(const ShaderBlob& blob) override;
    Result<PipelineHandle> createGraphicsPipeline(const GraphicsPipelineDesc& desc) override;
    Result<PipelineHandle> createComputePipeline(const ComputePipelineDesc& desc) override;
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
    NativeHandles nativeHandles() const override;
    double gpuFrameMs() const override { return gpuFrameMs_; }

    HandlePool<Buffer>& buffers() { return buffers_; }
    HandlePool<Texture>& textures() { return textures_; }
    // The Metal buffer that holds the contents of this frame.
    id<MTLBuffer> resolve(Buffer& buffer);
    void reportValidation(const std::string& message);

private:
    static constexpr uint64_t kTransientRingBytes = 4ull << 20;
    static constexpr uint64_t kStagingRingBytes = 8ull << 20;

    struct Frame {
        id<MTLCommandBuffer> commands = nil; // submitted, not yet waited for
        BufferHandle ring;                   // allocTransient
        uint64_t ringUsed = 0;
    };
    struct Upload {
        id<MTLCommandBuffer> commands = nil;
        uint64_t begin = 0, end = 0; // the range in the staging ring; empty = a staging buffer of its own
    };
    struct Staging {
        id<MTLBuffer> buffer = nil;
        uint64_t offset = 0;
        bool inRing = false;
    };

    // Waits for a submitted command buffer and judges its status: device loss = Error{5}, any other error is counted.
    Result<void> finish(id<MTLCommandBuffer> commands, const char* what);
    Result<void> waitFrame(Frame& frame);
    Result<void> waitUploads();
    Result<Staging> stagingRange(uint64_t size);
    Result<void> uploadTexture(const Texture& texture, std::span<const SubresourceData> init);
    Result<std::vector<std::byte>> readSubresource(const Texture& texture, uint32_t mip, uint32_t layer);
    Error creationFailed(const char* what, NSError* error); // counted (exit 4)
    Error validationError() const;
    Error deviceLost() const;

    id<MTLDevice> device_;
    id<MTLCommandQueue> queue_;
    DeviceCaps caps_;
    bool deviceLost_ = false;
    uint32_t validationErrors_ = 0;
    std::string firstMessage_;

    HandlePool<Buffer> buffers_;
    HandlePool<Texture> textures_;
    HandlePool<Sampler> samplers_;
    HandlePool<Shader> shaders_;

    MetalCommandList list_{*this};
    std::array<Frame, kFramesInFlight> frames_;
    uint32_t frameIndex_ = 0;
    uint64_t frameNumber_ = 0;
    bool recording_ = false;
    id<MTLCommandBuffer> commands_ = nil; // of the open frame
    double gpuFrameMs_ = 0.0;

    id<MTLBuffer> stagingRing_ = nil;
    uint64_t stagingHead_ = 0;
    std::deque<Upload> uploads_; // oldest first; one queue, so they complete in this order
};

} // namespace eng::rhi::metal
