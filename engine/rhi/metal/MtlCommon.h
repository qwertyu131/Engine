#pragma once
// Metal backend internals (plan F13). Included by .mm files only; ARC owns every Metal object.
//   - direct binding, no argument buffers: an argument index comes from the reflection of its stage (StageBinding::mslIndex);
//   - buffers are in shared storage; textures are private and are filled and read by blits;
//   - Metal tracks the hazards itself (default tracking mode), so barriers are no-ops;
//   - validation: the API validation layer (MTL_DEBUG_LAYER=1). It has no message callback: a wrong call aborts the process,
//     and apps/common/MetalValidation.mm turns that into exit code 4. validationErrorCount() counts what comes back as an
//     error: failed command buffers and failed object creations.
#include "rhi/Foreign.h"
#include "rhi/HandlePool.h"
#include "rhi/Multisample.h"
#include "rhi/Rhi.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace eng::rhi::metal {

inline constexpr uint32_t kFramesInFlight = 2; // Rhi.h beginFrame
inline constexpr uint32_t kSpaces = 4;         // binding convention: frame, view, material, draw
// Arguments per stage, the largest number of any family (https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf; Mac2 has
// no column there: assumed). DeviceCaps::maxBindingsPerStage has the number of the device.
inline constexpr uint32_t kBufferSlots = 31;
inline constexpr uint32_t kTextureSlots = 128;
inline constexpr uint32_t kSamplerSlots = 16;

// Vertex buffer i is the buffer argument 30 - i of the vertex stage (plan F13, M3).
constexpr uint32_t vertexBufferSlot(uint32_t i) { return kBufferSlots - 1 - i; }

// Never nil: the validation layer refuses a pipeline descriptor whose label is nil.
inline NSString* label(const std::string& name) {
    NSString* s = [NSString stringWithUTF8String:name.c_str()]; // nil when the name is not UTF-8
    return s ? s : @"";
}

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
    bool simulator = false;              // the iOS simulator, in a build that accepts it (ENG_METAL_SIMULATOR)
};

MetalFeatures readFeatures(id<MTLDevice> device);
MTLPixelFormat pixelFormat(Format f); // MTLPixelFormatInvalid: no texture format of that kind
bool formatSupported(Format f, const MetalFeatures& m);
// Error{3} without the family Mac2 or Apple4. The Metal3 family is not asked for (plan F13, M2): the paravirtual device of a
// hosted runner denies it although it runs MSL 3.0. The iOS simulator reports no family above Apple2, so it is refused as well,
// unless the build has the CMake option ENG_METAL_SIMULATOR; then it has the limits of Apple2 (plan F13, D11).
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
    bool swapchainImage = false;
};

inline constexpr uint64_t kNoFrame = std::numeric_limits<uint64_t>::max(); // MetalDevice::frameNumber_ counts up from 0

struct Swapchain {
    SwapchainDesc desc; // the current size; 0 x 0 = no images
    CAMetalLayer* layer = nil;
    // From acquireNextImage to present():
    id<CAMetalDrawable> drawable = nil;
    TextureHandle image;
    uint64_t noImageFrame = kNoFrame; // the frame (MetalDevice::frameNumber_) in which nextDrawable gave nil
};

struct Sampler {
    id<MTLSamplerState> state = nil;
};

struct Shader {
    id<MTLFunction> function = nil;
    ShaderStage stage = ShaderStage::Vertex;
    ShaderReflection reflection;
};

struct Pipeline {
    id<MTLRenderPipelineState> render = nil; // or
    id<MTLComputePipelineState> compute = nil;
    std::vector<std::shared_ptr<const BindGroupLayout>> layouts; // at most one per space
    // render
    id<MTLDepthStencilState> depth = nil;
    MTLPrimitiveType primitive = MTLPrimitiveTypeTriangle;
    MTLCullMode cull = MTLCullModeNone;
    MTLWinding winding = MTLWindingClockwise;
    std::vector<Format> colorFormats;
    Format depthFormat = Format::Unknown;
    uint32_t vertexBuffers = 0; // bit i: the shader reads vertex buffer i
    bool vsHasMorphStorage = false;
    uint32_t samples = 1; // GraphicsPipelineDesc::sampleCount
    std::string name;
    // compute
    MTLSize threadsPerGroup{};

    Result<void> setLayouts(std::vector<BindGroupLayout> derived);
};

struct BindGroup {
    std::shared_ptr<const BindGroupLayout> layout;
    std::vector<std::variant<BufferBinding, TextureHandle, SamplerHandle>> resources; // in the order of layout->entries
};

// MtlPipeline.mm. Error{2} when an argument index of the shader does not exist or reaches the vertex buffers.
Result<void> checkArguments(const ShaderReflection& r, const char* stage, uint32_t vertexBuffers);

class MetalDevice;

// Encoders open when a command needs one and close when a command needs another kind. A new encoder knows nothing of the
// earlier ones, so the list keeps the state and the next draw or dispatch sets it again.
class MetalCommandList final : public ICommandList {
public:
    explicit MetalCommandList(MetalDevice& device) : dev_(device) {}
    void begin(id<MTLCommandBuffer> commands);
    void end(); // closes an open encoder and lets the command buffer go
    bool inRenderPass() const { return render_ != nil || samples_.refused(); }
    std::optional<Error> takeSampleError() { return samples_.take(); } // at the end of a frame
    // Foreign.h record(): Error{2} without an open frame or inside a render pass.
    Result<void> recordForeign(const std::function<Result<void>(const ForeignCommands&)>& record);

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
    PassSamples samples_;
    struct BoundResource {
        id object = nil;
        uint64_t offset = 0;
    };
    struct BoundGroup {
        std::shared_ptr<const BindGroupLayout> layout; // null: not set
        std::vector<BoundResource> resources;
        bool changed = false;
    };
    struct BoundBuffer {
        id<MTLBuffer> buffer = nil;
        uint64_t offset = 0;
    };
    // What the open encoder has in its argument slots. The command buffer keeps the objects alive, so an address that
    // compares equal is the same object.
    struct Slots {
        struct Buffer {
            const void* object = nullptr;
            uint64_t offset = 0;
        };
        std::array<Buffer, kBufferSlots> buffers{};
        std::array<const void*, kTextureSlots> textures{};
        std::array<const void*, kSamplerSlots> samplers{};
    };
    // The other state of the open encoder, first with Metal's defaults. The validation layer reports a call that changes
    // nothing, also when it sets the default.
    struct EncoderState {
        const void* pipeline = nullptr;
        const void* depth = nullptr;
        MTLCullMode cull = MTLCullModeNone;
        MTLWinding winding = MTLWindingClockwise;
        Viewport viewport;
        std::array<uint32_t, 4> scissor{};
    };

    void report(const std::string& message); // counted, exit 4; the call is skipped
    void endEncoder();
    void forget(); // pipeline, groups, buffers, viewport and scissor count as unset
    void newEncoder(); // forgets what the last encoder had
    // Every check of a draw or dispatch comes before the first argument is set: the validation layer also reports arguments
    // that no draw uses.
    bool checkDraw();
    bool applyDraw(); // false: nothing to draw
    bool checkBindGroups(const std::array<BoundGroup, kSpaces>& groups, const char* what);
    void applyBindGroups(std::array<BoundGroup, kSpaces>& groups);
    void setArgument(uint32_t stage, BindingKind kind, uint32_t index, const BoundResource& r);

    MetalDevice& dev_;
    id<MTLCommandBuffer> commands_ = nil;
    // At most one is open.
    id<MTLRenderCommandEncoder> render_ = nil;
    id<MTLComputeCommandEncoder> compute_ = nil;
    id<MTLBlitCommandEncoder> blit_ = nil;
    std::array<Slots, kShaderStages> slots_{};
    EncoderState state_;

    std::shared_ptr<const Pipeline> pipeline_;
    bool pipelineChanged_ = false; // the encoder does not have the arguments of pipeline_ yet
    std::array<BoundGroup, kSpaces> groups_{}, computeGroups_{};
    std::array<BoundBuffer, kBufferSlots> vertexBuffers_{};
    BoundBuffer index_;
    IndexType indexType_ = IndexType::Uint16;
    std::optional<Viewport> viewport_;
    std::optional<Rect> scissor_;
    // Of the open render pass.
    std::vector<Format> passColors_;
    Format passDepth_ = Format::Unknown;
    uint32_t passWidth_ = 0, passHeight_ = 0;
};

// Foreign.h (plan F13 Task 11).
class MetalForeign final : public IForeignAccess {
public:
    explicit MetalForeign(MetalDevice& device) : dev_(device) {}
    Result<ForeignTexture> texture(TextureHandle texture) override;
    Result<void> record(ICommandList& cmd, const std::function<Result<void>(const ForeignCommands&)>& record) override;
    void defer(std::function<void()> release) override;
    std::string vulkanNeedsMissing(std::string_view name) const override;

private:
    MetalDevice& dev_;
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
    IForeignAccess* foreign() override { return &foreign_; }

    HandlePool<Buffer>& buffers() { return buffers_; }
    HandlePool<Texture>& textures() { return textures_; }
    HandlePool<Sampler>& samplers() { return samplers_; }
    HandlePool<std::shared_ptr<const Pipeline>>& pipelines() { return pipelines_; }
    HandlePool<BindGroup>& bindGroups() { return bindGroups_; }
    // The Metal buffer that holds the contents of this frame.
    id<MTLBuffer> resolve(Buffer& buffer);
    void reportValidation(const std::string& message);
    MetalCommandList& list() { return list_; }
    void defer(std::function<void()> release) { releases_.push_back({frameNumber_, std::move(release)}); }

private:
    static constexpr uint64_t kTransientRingBytes = 4ull << 20;
    static constexpr uint64_t kStagingRingBytes = 8ull << 20;

    struct Frame {
        id<MTLCommandBuffer> commands = nil; // submitted, not yet waited for
        BufferHandle ring;                   // allocTransient
        uint64_t ringUsed = 0;
        uint64_t number = 0; // frameNumber_ of `commands`
    };
    struct Release { // MetalForeign::defer
        uint64_t frame = 0; // the last frame that may use what it releases
        std::function<void()> fn;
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
    Result<void> finishCompletedUploads(); // does not wait
    // Ends the open frame and commits it; the drawable, if any, is shown when the GPU is done.
    void submitFrame(id<CAMetalDrawable> drawable);
    void releaseImage(Swapchain& swapchain);
    void runReleases(); // those of the frames up to finishedFrame_
    Result<Staging> stagingRange(uint64_t size);
    Result<void> uploadTexture(const Texture& texture, std::span<const SubresourceData> init);
    Result<std::vector<std::byte>> readSubresource(const Texture& texture, uint32_t mip, uint32_t layer);
    Error creationFailed(const char* what, NSError* error); // counted (exit 4)
    Error validationError() const;
    Result<void> frameStatus(); // the errors recorded since the last frame: validation, then sample counts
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
    HandlePool<std::shared_ptr<const Pipeline>> pipelines_; // shared: the list may record with one that was destroyed
    HandlePool<BindGroup> bindGroups_;
    HandlePool<Swapchain> swapchains_;

    MetalCommandList list_{*this};
    std::array<Frame, kFramesInFlight> frames_;
    uint32_t frameIndex_ = 0;
    uint64_t frameNumber_ = 0;
    uint64_t finishedFrame_ = 0; // the newest frame that was waited for
    std::vector<Release> releases_;
    bool recording_ = false;
    id<MTLCommandBuffer> commands_ = nil; // of the open frame
    double gpuFrameMs_ = 0.0;

    id<MTLBuffer> stagingRing_ = nil;
    uint64_t stagingHead_ = 0;
    std::deque<Upload> uploads_; // oldest first; one queue, so they complete in this order
    MetalForeign foreign_{*this}; // last: what a library remembers goes before the native device
};

} // namespace eng::rhi::metal
