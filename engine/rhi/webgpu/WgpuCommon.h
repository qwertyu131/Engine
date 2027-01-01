#pragma once
// WebGPU backend internals (plan F10 Tasks 9 and 10). Not part of the public RHI. One code for the browser (emdawnwebgpu) and the
// native test library (Dawn): only the functions that both have.
//   - Tier 1 with the default limits; features only where a DeviceCaps field reports them (WebGpuDevice.cpp).
//   - The API validates everything and orders all work itself. Errors go to error scopes: one set is open from each submit to
//     the next (and from the creation of the device), so every error belongs to one submit. A scope keeps its first error,
//     so a broken frame counts once. A shader and a pipeline have a set of their own: their creation returns the error.
//   - Buffer and texture contents go through the queue (wgpuQueueWrite*), which runs before the open frame's commands.
//   - Bind group layouts are explicit, from the reflection of the WGSL shaders (plan F10 Task 4).
//   - WgpuAwait.h is the only place that waits.
#include "WgpuAwait.h"
#include "rhi/HandlePool.h"
#include "rhi/Multisample.h"
#include "rhi/Rhi.h"

#include <webgpu/webgpu.h>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace eng::rhi::webgpu {

#if defined(__EMSCRIPTEN__)
inline constexpr bool kBrowser = true;
#else
inline constexpr bool kBrowser = false; // the native Dawn
#endif

inline constexpr uint32_t kFramesInFlight = 2;
inline constexpr uint32_t kMaxSpaces = 4; // the binding convention: frame, view, material, draw = the default maxBindGroups
inline constexpr uint32_t kMaterialSpace = 2; // its uniform buffers have no dynamic offset
inline constexpr uint32_t kMaxVertexBuffers = 8;  // the default limits
inline constexpr uint32_t kOffsetAlignment = 256; // of uniform and storage bindings
inline constexpr uint32_t kCopyRowAlignment = 256;

// Owner of one reference to an API object.
template <class T, auto Release>
class Ref {
public:
    Ref() = default;
    explicit Ref(T object) : object_(object) {}
    Ref(Ref&& o) noexcept : object_(std::exchange(o.object_, nullptr)) {}
    Ref& operator=(Ref&& o) noexcept {
        std::swap(object_, o.object_);
        return *this;
    }
    ~Ref() {
        if (object_) {
            Release(object_);
        }
    }
    T get() const { return object_; }
    explicit operator bool() const { return object_ != nullptr; }
    void reset() { *this = Ref(); }

private:
    T object_ = nullptr;
};
using InstanceRef = Ref<WGPUInstance, wgpuInstanceRelease>;
using AdapterRef = Ref<WGPUAdapter, wgpuAdapterRelease>;
using DeviceRef = Ref<WGPUDevice, wgpuDeviceRelease>;
using QueueRef = Ref<WGPUQueue, wgpuQueueRelease>;
using BufferRef = Ref<WGPUBuffer, wgpuBufferRelease>;
using TextureRef = Ref<WGPUTexture, wgpuTextureRelease>;
using TextureViewRef = Ref<WGPUTextureView, wgpuTextureViewRelease>;
using SamplerRef = Ref<WGPUSampler, wgpuSamplerRelease>;
using ShaderModuleRef = Ref<WGPUShaderModule, wgpuShaderModuleRelease>;
using BindGroupLayoutRef = Ref<WGPUBindGroupLayout, wgpuBindGroupLayoutRelease>;
using PipelineLayoutRef = Ref<WGPUPipelineLayout, wgpuPipelineLayoutRelease>;
using BindGroupRef = Ref<WGPUBindGroup, wgpuBindGroupRelease>;
using RenderPipelineRef = Ref<WGPURenderPipeline, wgpuRenderPipelineRelease>;
using ComputePipelineRef = Ref<WGPUComputePipeline, wgpuComputePipelineRelease>;
using CommandEncoderRef = Ref<WGPUCommandEncoder, wgpuCommandEncoderRelease>;
using RenderPassRef = Ref<WGPURenderPassEncoder, wgpuRenderPassEncoderRelease>;
using ComputePassRef = Ref<WGPUComputePassEncoder, wgpuComputePassEncoderRelease>;
using CommandBufferRef = Ref<WGPUCommandBuffer, wgpuCommandBufferRelease>;
using QuerySetRef = Ref<WGPUQuerySet, wgpuQuerySetRelease>;
using SurfaceRef = Ref<WGPUSurface, wgpuSurfaceRelease>;

inline WGPUStringView view(std::string_view s) {
    return {s.data(), s.size()};
}
inline std::string str(WGPUStringView s) {
    return s.data ? (s.length == WGPU_STRLEN ? std::string(s.data) : std::string(s.data, s.length)) : std::string();
}
constexpr uint64_t alignUp(uint64_t v, uint64_t a) {
    return (v + a - 1) / a * a;
}

bool isDepthFormat(Format f);
WGPUTextureFormat toWgpuTexture(Format f); // Undefined: not a texture format of WebGPU
WGPUVertexFormat toWgpuVertex(Format f);   // 0: not a vertex format

struct WgpuLimits {
    uint32_t sampledTextures = 0, samplers = 0, storageBuffers = 0; // per shader stage
    bool float32Filterable = false, timestamps = false, bc = false, etc2 = false, astc = false;
};

struct Buffer {
    BufferRef buffer;
    uint64_t id = 0;         // of the object, never reused (bind group cache)
    uint64_t size = 0;       // BufferDesc::size
    uint64_t allocBytes = 0; // of the API buffer
    BufferUsage usage = BufferUsage::None;
    bool dynamic = false, hostVisible = false;
    std::vector<std::byte> shadow; // dynamic: scratch memory for the bytes after updateBuffer's data
    uint64_t updatedEpoch = 0;     // frame of the last updateBuffer (at most one per frame)
};

struct Texture {
    TextureRef texture;
    uint64_t id = 0;
    TextureDesc desc;
    WGPUTextureFormat format = WGPUTextureFormat_Undefined; // of the views; a swapchain image may have a texture of its UNORM twin
    TextureViewRef sampled;                  // the whole texture; null without Sampled usage
    std::vector<TextureViewRef> levels;      // per subresource (layer * mipLevels + mip), WebGpuDevice::levelView
    std::vector<BindGroupRef> mipSources;    // per subresource, made by the first generateMips
    bool written = false;                    // uploaded or rendered into (readback refuses a texture that never was)
};

struct Sampler {
    SamplerRef sampler;
    uint64_t id = 0;
};

struct Shader {
    ShaderModuleRef module;
    ShaderStage stage = ShaderStage::Vertex;
    std::string entry;
    ShaderReflection reflection;
};

// The bind group layout of one space. Equal layouts are one object (WebGpuDevice::internLayout).
struct Layout {
    BindGroupLayout desc;
    struct How { // of a texture or sampler entry
        TextureDim dim = TextureDim::Unknown;
        TextureSample sample = TextureSample::Unknown;
        bool nonFiltering = false;
        friend bool operator==(const How&, const How&) = default;
    };
    std::vector<How> how; // per entry
    uint64_t id = 0;
    uint32_t dynamicBuffers = 0; // uniform buffers with a dynamic offset (every space but kMaterialSpace)
    BindGroupLayoutRef layout;
    bool dynamic(size_t entry) const {
        return desc.space != kMaterialSpace && desc.entries[entry].kind == BindingKind::UniformBuffer;
    }
};

struct Pipeline {
    RenderPipelineRef render;   // one of the two
    ComputePipelineRef compute;
    std::vector<std::shared_ptr<const Layout>> layouts; // [space]; null: no resources in this space
    bool vsHasMorphStorage = false;
    uint32_t samples = 1; // GraphicsPipelineDesc::sampleCount
    std::string name;
};

struct BindGroup {
    std::shared_ptr<const Layout> layout;
    std::vector<std::variant<BufferBinding, TextureHandle, SamplerHandle>> resources; // per layout entry
};
using SharedBindGroup = std::shared_ptr<const BindGroupRef>;

// WgpuSwapchain.cpp. `direct`: the RHI image is the texture of the surface, from acquireNextImage to present. Otherwise it is a
// texture of ours that lives until the size changes, and present() draws it into the surface.
struct Swapchain {
    SwapchainDesc desc; // width 0: no image
    SurfaceRef surface;
    WGPUTextureFormat surfaceFormat = WGPUTextureFormat_Undefined; // what the surface prefers, UNORM
    WGPUTextureFormat viewFormat = WGPUTextureFormat_Undefined;    // the same, sRGB for an sRGB swapchain
    bool direct = false;
    bool copySrc = false; // the texture of the surface can be read back
    bool immediate = false, mailbox = false; // present modes without vsync
    bool acquired = false;
    bool noTexture = false; // the surface had none for the last frame (reported once)
    int failTextures = 0; // WgpuTesting.h failSurface
    TextureHandle image;
    BindGroupRef source; // not direct: `image` for the draw
};

// What callbacks report. They may run after the device object is gone, so they share it (share() / takeShared()).
struct Events {
    std::mutex mutex;
    uint32_t errors = 0;
    std::string firstError;
    bool lost = false;
    bool closing = false; // ~WebGpuDevice: the device is lost on purpose
    std::string lostMessage;
    void error(WGPUErrorType type, const std::string& message); // logs and counts
};

class WebGpuDevice;

class WgpuCommandList final : public ICommandList {
public:
    explicit WgpuCommandList(WebGpuDevice& device) : dev_(device) {}
    void begin(WGPUCommandEncoder encoder); // null after a device loss: every call then does nothing

    void barrier(std::span<const TextureBarrier> barriers) override; // checks the usage; the API orders the work
    void barrier(std::span<const BufferBarrier> barriers) override; // nothing: the API orders the work
    void beginRenderPass(const RenderPassDesc& desc) override;
    void endRenderPass() override;
    void setPipeline(PipelineHandle pipeline) override;
    void setBindGroup(uint32_t space, BindGroupHandle group) override; // WgpuBindGroups.cpp
    void setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) override;
    void setIndexBuffer(BufferHandle buffer, IndexType type, uint64_t offset) override;
    void setViewport(const Viewport& viewport) override;
    void setScissor(const Rect& rect) override;
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) override;
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                     uint32_t firstInstance) override;
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override; // WgpuCompute.cpp
    void generateMips(TextureHandle texture) override;          // WgpuMips.cpp

private:
    struct VertexBuffer {
        WGPUBuffer buffer = nullptr; // alive until the submit (WebGpuDevice::destroy)
        uint64_t offset = 0;
    };
    struct IndexBuffer {
        WGPUBuffer buffer = nullptr;
        WGPUIndexFormat format = WGPUIndexFormat_Undefined;
        uint64_t offset = 0;
    };
    struct SetGroup { // what the open pass has at a group index
        SharedBindGroup group;
        std::vector<uint32_t> offsets;
    };
    bool applyState();                       // before a draw; false: the draw is skipped (reported)
    bool applyBindGroups(const Pipeline& p); // the same for the groups, WgpuBindGroups.cpp
    // The API group of `g` for a pipeline's layout, its dynamic offsets in offsets_. Null: `skipped` is reported.
    SharedBindGroup resolveGroup(const Layout& layout, const BindGroup& g, const char* skipped);

    WebGpuDevice& dev_;
    WGPUCommandEncoder encoder_ = nullptr;
    RenderPassRef pass_;
    bool inRenderPass_ = false;
    uint32_t passWidth_ = 0, passHeight_ = 0;
    // The state of the RHI lives as long as the frame, that of WebGPU as long as the pass: a pass applies it again.
    PipelineHandle pipeline_;
    std::array<std::shared_ptr<const BindGroup>, kMaxSpaces> bound_; // kept here: a group may be destroyed before the draw
    std::array<std::shared_ptr<const BindGroup>, kMaxSpaces> computeBound_; // dropped by every setPipeline (Rhi.h dispatch)
    std::array<VertexBuffer, kMaxVertexBuffers> vertexBuffers_{};
    IndexBuffer index_;
    std::optional<Viewport> viewport_;
    std::optional<Rect> scissor_;
    bool pipelineStale_ = false, vertexBuffersStale_ = false, indexStale_ = false, viewportStale_ = false, scissorStale_ = false;
    uint32_t staleSpaces_ = 0; // bit per space
    std::array<SetGroup, kMaxSpaces> set_;
    std::vector<uint32_t> offsets_; // scratch of resolveGroup
    PassSamples samples_;
    friend class WebGpuDevice; // samples_, at the end of a frame
};

class WebGpuDevice final : public IDevice {
public:
    static Result<std::unique_ptr<IDevice>> create(const DeviceDesc& desc);
    ~WebGpuDevice() override;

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
    Result<void> present(SwapchainHandle swapchain) override;
    void destroy(Handle handle) override;
    ICommandList& beginFrame() override;
    Result<void> submitAndWait() override;
    Result<Image> readback(TextureHandle texture) override;
    Result<std::vector<std::byte>> readbackSubresource(TextureHandle texture, uint32_t mip, uint32_t layer) override;
    uint32_t validationErrorCount() const override;
    double gpuFrameMs() const override { return gpuMs_; }
    NativeHandles nativeHandles() const override;

    // --- internal (backend files) ---
    void reportValidation(const std::string& message); // an RHI-level validation error (counted: exit 4)
    HandlePool<Buffer>& buffers() { return buffers_; }
    bool isSwapchainImage(TextureHandle h);
    HandlePool<Texture>& textures() { return textures_; }
    HandlePool<Pipeline>& pipelines() { return pipelines_; }
    HandlePool<std::shared_ptr<const BindGroup>>& bindGroups() { return bindGroups_; }
    WGPUTextureView levelView(Texture& t, uint32_t mip, uint32_t layer); // one subresource: attachment or source of drawLevel
    // WgpuMips.cpp: `source` (levelSource) over the whole of `target`, through a linear sampler.
    BindGroupRef levelSource(WGPUTextureView source);
    void drawLevel(WGPUCommandEncoder encoder, const BindGroupRef& source, WGPUTextureView target, WGPUTextureFormat format);
    WGPUBindGroup emptyGroup() const { return emptyGroup_.get(); }
    // The API bind group of `group` for a compatible layout of a pipeline, from the cache. Error{2}: a resource is gone or too
    // small for the layout.
    Result<SharedBindGroup> apiGroup(const Layout& layout, const BindGroup& group);
    void failSurface(SwapchainHandle swapchain, int times) { // an invalid handle: nothing to fail
        if (Swapchain* s = swapchains_.tryGet(swapchain.id)) {
            s->failTextures = times;
        }
    }
    void failWait() { failWait_ = true; }
    size_t layoutCount() const { return layouts_.size(); }
    size_t groupCount() const { return groups_.size(); }
    WGPUDevice device() const { return device_.get(); }

private:
    static constexpr uint64_t kTransientRingBytes = 4ull << 20;

    WebGpuDevice() = default;
    Result<void> init(const DeviceDesc& desc);
    void fillCaps(const WGPULimits& limits, const WGPUAdapterInfo& info);

    // --- errors
    bool lost() const;
    Error lostError() const;      // exit 5 "webgpu: device lost: ..."
    Result<void> frameStatus();   // status(), then the wrong sample counts of the frame
    Result<void> status() const;  // Error{5} after a loss, Error{4} with the first message when errors were counted
    void pushScopes();
    // Runs `create` with error scopes of its own and waits for them: Error{4, "webgpu: <what>: <message>"}, counted.
    Result<void> scoped(const std::string& what, const std::function<void()>& create);

    std::string compilerErrors(WGPUShaderModule module); // of a module that failed: "\n<line>:<column>: <message>" each

    // --- submission
    struct Frame {
        std::vector<WGPUFuture> pending; // its error scopes, the end of its work on the GPU, the timestamps
        QuerySetRef queries;             // WgpuQueries.cpp: begin and end
        BufferRef resolved, timestamps;  // the second one is mapped after the submit
        uint64_t timedEpoch = 0;         // the frame whose timestamps are under way; 0 = none
    };
    void submitFrame();             // also without an open frame: closes the error scopes of the work since the last one
    Result<void> dropFrame();       // the end of a frame after a loss: Error{5}
    Result<void> waitFrame(Frame& frame);
    void waitIdle(); // between frames
    // --- GPU time, WgpuQueries.cpp
    void beginTimer();         // first and
    void endTimer(Frame& f);   // last command of the frame
    void mapTimer(Frame& f);   // after the submit
    void readTimer(Frame& f);  // after the wait
    void dropTimer(Frame& f);  // after a wait that failed

    // --- swapchains, WgpuSwapchain.cpp
    Result<void> configure(Swapchain& sc, uint32_t width, uint32_t height); // between frames, or before the first use of an image
    Result<void> configureSurface(Swapchain& sc, uint32_t width, uint32_t height); // without the image
    Result<TextureRef> surfaceTexture(Swapchain& sc); // of this frame; null: the surface has none now
    void dropImage(Swapchain& sc);
    void destroySwapchain(Swapchain& sc);

    Result<std::vector<std::byte>> copyOut(const Texture& t, uint32_t mip, uint32_t layer); // tightly packed rows

    // --- bind groups
    std::shared_ptr<const Layout> internLayout(BindGroupLayout&& desc, std::vector<Layout::How>&& how);
    Result<std::vector<std::shared_ptr<const Layout>>> layoutsFor(std::vector<BindGroupLayout>&& derived,
                                                                  std::span<const ShaderReflection* const> stages);
    // p.layouts. Error{2}: more dynamic uniform buffers than the API allows.
    Result<void> setLayouts(Pipeline& p, std::vector<BindGroupLayout>&& derived,
                            std::span<const ShaderReflection* const> stages, const std::string& name);
    PipelineLayoutRef pipelineLayout(const Pipeline& p); // of p.layouts, inside the scope of the pipeline
    void forgetGroups(uint64_t resource); // the cached groups that hold a destroyed resource

    DeviceCaps caps_;
    WgpuLimits limits_;
    uint64_t maxBufferSize_ = 0;
    std::shared_ptr<Events> events_ = std::make_shared<Events>();
    InstanceRef instance_;
    AdapterRef adapter_;
    DeviceRef device_;
    QueueRef queue_;

    Frame frames_[kFramesInFlight];
    uint32_t frameIndex_ = 0;
    uint64_t frameEpoch_ = 0;
    bool failWait_ = false; // WgpuTesting.h
    bool recording_ = false;
    CommandEncoderRef encoder_;
    WgpuCommandList cmdList_{*this};

    // allocTransient: CPU memory, written to the buffer with one call before the submit. One buffer for all frames: the queue
    // writes it between the commands of two frames.
    BufferHandle ring_;
    std::vector<std::byte> ringMemory_;
    uint64_t ringUsed_ = 0;

    HandlePool<Buffer> buffers_;
    HandlePool<Texture> textures_;
    HandlePool<Sampler> samplers_;
    HandlePool<Shader> shaders_;
    HandlePool<Pipeline> pipelines_;
    HandlePool<std::shared_ptr<const BindGroup>> bindGroups_;
    HandlePool<Swapchain> swapchains_;
    std::vector<Buffer> dyingBuffers_; // destroyed during the open frame: released after its submit
    std::vector<Texture> dyingTextures_;

    uint64_t nextId_ = 1;
    std::vector<std::shared_ptr<const Layout>> layouts_;
    BindGroupRef emptyGroup_; // for a space without resources below one that has some
    BindGroupLayoutRef emptyLayout_;
    // Key: layout id, then per entry the resource's id and, for a buffer, its offset (0 when it is dynamic) and size.
    std::map<std::vector<uint64_t>, SharedBindGroup> groups_;

    // drawLevel, made by its first use
    BindGroupLayoutRef levelLayout_;
    SamplerRef levelSampler_;
    ShaderModuleRef levelShader_;
    std::map<WGPUTextureFormat, RenderPipelineRef> levelPipelines_; // per target format

    double gpuMs_ = 0.0;
    uint64_t gpuMsEpoch_ = 0; // the frame of gpuMs_
};

} // namespace eng::rhi::webgpu
