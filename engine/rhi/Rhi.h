#pragma once
// Backend-independent render hardware interface (plan F2 Task 2; spec §5.3).
//
// Explicit model (D3D12 / Vulkan / Metal style): command lists, pipeline state objects, explicit texture
// barriers. D3D11 emulates it (barriers are no-ops). One IDevice per backend instance; it is owned by the
// render thread (no internal locking).
//
// Validation (plan F2 Global Constraints): with DeviceDesc::validation (default on) the backend enables
// VK_LAYER_KHRONOS_validation with synchronization validation, D3D11_CREATE_DEVICE_DEBUG + ID3D11InfoQueue, or
// the D3D12 debug layer + GPU-based validation + ID3D12InfoQueue. Every message of severity warning or above is
// logged through eng::log and counted (validationErrorCount()); submitAndWait() then fails with exit code 4. A missing validation layer is
// an error at createDevice (exit 4, "validation layer not available: <name>"), never a silent skip.
#include "DeviceCaps.h"
#include "Types.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace eng::rhi {

// --- bind group layouts (plan F2 Task 3) ----------------------------------------------------------
// Derived from the reflection of a pipeline's shaders: one layout per binding-convention space that a
// stage uses, resources merged across the stages by name. Each stage keeps its own target binding,
// because D3D11 slots are per stage and per permutation (F1); Vulkan uses set / binding.

enum class BindingKind : uint8_t { UniformBuffer, Texture, Sampler, StorageBuffer, StorageBufferRW };
const char* bindingKindName(BindingKind k); // "uniform buffer" | "texture" | "sampler" | "storage buffer" | ...

inline constexpr uint32_t kStageVertex = 0;
inline constexpr uint32_t kStageFragment = 1;
inline constexpr uint32_t kGraphicsStages = 2;
inline constexpr uint32_t kStageCompute = 2; // plan F6b Task 2
inline constexpr uint32_t kShaderStages = 3; // BindGroupLayoutEntry::stages

struct StageBinding {
    bool used = false;
    uint32_t set = 0, binding = 0;   // spirv targetBinding
    char registerClass = 0;          // dxbc targetBinding: 'b' | 't' | 's' | 'u'
    uint32_t registerSlot = 0;
    uint32_t mslIndex = 0;           // msl targetBinding: buffer, texture or sampler argument index
};

struct BindGroupLayoutEntry {
    std::string name;
    BindingKind kind = BindingKind::UniformBuffer;
    uint32_t index = 0;     // register index within the space (binding convention)
    uint32_t arraySize = 1;
    uint32_t sizeBytes = 0; // cbuffer size (reflection), else 0
    StageBinding stages[kShaderStages]; // [kStageVertex], [kStageFragment], [kStageCompute]
};

struct BindGroupLayout {
    uint32_t space = 0;
    std::vector<BindGroupLayoutEntry> entries; // sorted by index
};

// Layouts of every space used by vs or ps, sorted by space. Error{2} if the stages disagree about a
// resource (same name, different kind / space / index), or a resource is an unbounded array.
Result<std::vector<BindGroupLayout>> deriveBindGroupLayouts(const ShaderReflection& vs, const ShaderReflection& ps);
// The same for a compute pipeline (plan F6b Task 2): only stages[kStageCompute] is used.
Result<std::vector<BindGroupLayout>> deriveBindGroupLayouts(const ShaderReflection& cs);

// Matches desc.entries to layout.entries by name. Returns, per layout entry, the index of its entry in
// desc.entries. Errors (exit 2): "bind group space <S> missing <name>", "bind group space <S> has no
// resource <name>", "bind group space <S> entry <name> must be a <kind>".
Result<std::vector<size_t>> matchBindGroupEntries(const BindGroupLayout& layout, const BindGroupDesc& desc);

class IForeignAccess; // Foreign.h (plan F9 Task 2)
class IVulkanNeeds;

struct DeviceDesc {
    Backend backend = Backend::Vulkan;
    bool validation = true;
    // D3D12 only (plan F7 Task 2): GPU-based validation; needs `validation`. Both are process-wide and set before the
    // D3D12 device is created: while one is live, a createDevice with other settings is Error{2}.
    bool gpuValidation = true;
    bool warp = false;            // D3D11 / D3D12: WARP software rasterizer
    int adapterIndex = -1;        // -1 = default adapter (Vulkan: first discrete GPU, else the first device)
    int d3d11FeatureLevelCap = 0; // 0 = highest; 0xa000 = FL10_0 (plan F2 Task 7)
    int vulkanVersionCap = 0;     // 0 = highest; 11 = as on a Vulkan 1.1 device: nothing newer is used (plan F11 Task 5)
    // GLES (plan F10): 0 = highest; 300 = ES 3.0 (tier 0); 320 = ES 3.2 (tier 1), Error{3} when the device has not got it. An
    // ES 3.2 driver with fewer than 3 storage buffers in the fragment stage is tier 0 with 0 and Error{3} with 320.
    int glesVersionCap = 0;
    // GLES: SwapchainDesc::nativeWindow of the swapchain that will be made. A browser needs it, because a WebGL2 context belongs
    // to one canvas for its whole life; elsewhere it can stay null (plan F10 Task 8).
    void* nativeWindow = nullptr;
    // Vulkan only (plan F9 Task 2): what foreign libraries need enabled; read during createDevice only. A need that
    // cannot be met is dropped with its reason (IForeignAccess::vulkanNeedsMissing) and never fails the device.
    std::span<IVulkanNeeds* const> vulkanNeeds;
};

class ICommandList {
public:
    virtual ~ICommandList() = default;
    // The list of the device: a list that only forwards to another one (Renderer.cpp counts draws that way) returns that one's.
    virtual ICommandList& target() { return *this; }
    virtual void barrier(std::span<const TextureBarrier> barriers) = 0; // D3D11: no-op; D3D12: `before` is advisory
    // Plan F6b Task 2: outside a render pass. ShaderWrite -> ShaderWrite orders two dispatches (a UAV barrier). The
    // caller tracks the state of its compute-written buffers across frames; every buffer starts in ShaderRead.
    // D3D11: no-op; D3D12: `before` is advisory.
    virtual void barrier(std::span<const BufferBarrier> barriers) = 0;
    // color/depth attachments, load/store, clear. Every attachment has the same sample count, and so has every pipeline that
    // draws into them (plan F11 Task 11). A draw with another count is skipped, a pass with a mix of counts or with a resolve
    // texture that does not fit draws nothing, and submitAndWait / present give Error{2} that names them.
    virtual void beginRenderPass(const RenderPassDesc& desc) = 0;
    virtual void endRenderPass() = 0;
    virtual void setPipeline(PipelineHandle pipeline) = 0;
    // After setPipeline: the group is bound for the bound pipeline's layout of `space` (must equal the group's).
    virtual void setBindGroup(uint32_t space, BindGroupHandle group) = 0; // plan F2 Task 3 (Vulkan), Task 4 (D3D11)
    virtual void setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) = 0;
    virtual void setIndexBuffer(BufferHandle buffer, IndexType type, uint64_t offset) = 0;
    virtual void setViewport(const Viewport& viewport) = 0;
    virtual void setScissor(const Rect& rect) = 0;
    virtual void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) = 0;
    // Asserts baseVertex == 0 when the bound pipeline's VS reflects a morph storage buffer (Vulkan's
    // SV_VertexID includes the base vertex, D3D's does not; F1 Limitations).
    virtual void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                             uint32_t firstInstance) = 0;
    // Plan F6b Task 2: runs the bound compute pipeline (setPipeline + setBindGroup) on x * y * z thread groups, each
    // count in 1..65535, outside a render pass. Bind groups stay bound for the next dispatch until the next setPipeline:
    // after any setPipeline (a graphics one, or the same compute pipeline again), set the compute bind groups again.
    // Every backend skips a dispatch without a compute pipeline, or without a bind group for each space of its layout,
    // and reports it as a validation error (submitAndWait / present: exit 4). Before a draw that follows, set the
    // graphics pipeline and its bind groups again.
    virtual void dispatch(uint32_t x, uint32_t y, uint32_t z) = 0;
    // Plan F6 Task 7 (the transmission target, Sample-Viewer generateMipmap): outside a render pass, fills mips
    // 1..n-1 of `texture` from mip 0 by 2x box downsampling (each level from the previous one). The texture needs
    // TextureUsage::RenderTarget | Sampled | GenerateMips (createTexture checks it and DeviceCaps FormatCaps::mipGen)
    // and is in state ShaderRead (every mip) on exit. D3D11: ID3D11DeviceContext::GenerateMips. Vulkan:
    // vkCmdBlitImage per level, VK_FILTER_LINEAR, with layout barriers. D3D12: a full-screen draw per level and layer.
    virtual void generateMips(TextureHandle texture) = 0;
};

class IDevice {
public:
    virtual ~IDevice() = default;
    virtual const DeviceCaps& caps() const = 0;
    virtual Result<BufferHandle> createBuffer(const BufferDesc& desc, std::span<const std::byte> init = {}) = 0;
    // Plan F4 Task 3: new contents of a BufferDesc::dynamic buffer for this frame. Inside a frame (after beginFrame),
    // before the first command that reads the buffer this frame; at most once per buffer per frame. The bytes after
    // data.size() read as 0. Error{2}: not dynamic, unknown handle, outside a frame, a second call in the same frame,
    // or data.size() > desc.size. Commands recorded later in the frame (and later frames, until the next update) read
    // the new contents; frames still in flight keep theirs (Vulkan: one copy per frame in flight, bind groups and
    // vertex binds resolve the current frame's copy; D3D11: Map WRITE_DISCARD).
    virtual Result<void> updateBuffer(BufferHandle buffer, std::span<const std::byte> data) = 0;
    // With init (every subresource, SubresourceData order) the texture is uploaded through a staging
    // buffer and is in ResourceState::ShaderRead afterwards; without it, in Undefined.
    virtual Result<TextureHandle> createTexture(const TextureDesc& desc, std::span<const SubresourceData> init = {}) = 0;
    virtual Result<SamplerHandle> createSampler(const SamplerDesc& desc) = 0;
    virtual Result<ShaderHandle> createShader(const ShaderBlob& blob) = 0; // blob + parsed reflection
    virtual Result<PipelineHandle> createGraphicsPipeline(const GraphicsPipelineDesc& desc) = 0;
    // Plan F6b Task 2: the handle works with setPipeline, createBindGroup and destroy. Error{2}: not a compute shader, or
    // a device without DeviceCaps::computeShaders. Error{3} "pipeline needs TIER <n>, device is TIER <m>": D3D11 below
    // the tier of the shader model. A read-write storage buffer of a compute bind group must be neither dynamic nor
    // hostVisible (createBindGroup gives Error{2}).
    virtual Result<PipelineHandle> createComputePipeline(const ComputePipelineDesc& desc) = 0;
    // Resolves desc.entries against the pipeline's layout for desc.space (matchBindGroupEntries). The group
    // is persistent; the backend writes its descriptors when it is bound (Vulkan: per-frame pools) or here (D3D12).
    virtual Result<BindGroupHandle> createBindGroup(const BindGroupDesc& desc) = 0; // plan F2 Task 3
    // Per-frame ring of host-visible uniform memory (plan F2 Task 3). Only between beginFrame() and
    // submitAndWait() / present(): the range is valid for the frame that allocated it. The caller writes
    // `size` bytes to BufferBinding::cpu before its next command-list call (D3D11 unmaps the ring before
    // a draw). align is rounded up to 256 bytes. Returns a null binding (buffer 0) if the frame's ring
    // is full or no frame is open (logged).
    virtual BufferBinding allocTransient(uint64_t size, uint64_t align = 256) = 0;
    // Swapchains (plan F2 Task 6). createSwapchain with width or height 0 gives a swapchain without
    // images (minimised window); acquireNextImage then returns a null handle until a resize.
    virtual Result<SwapchainHandle> createSwapchain(const SwapchainDesc& desc) = 0; // plan F2 Task 6
    // Inside a frame (after beginFrame): the back buffer to draw into this frame (state Undefined on the first
    // acquire of an image; barrier it to RenderTarget, then to Present before present()). Returns the same
    // image until present(). A null handle = nothing to draw (zero size; Vulkan on Wayland: the compositor does not
    // show the window, known after a wait of 0.1 s; Metal: the layer had no free drawable for 1 s): still call
    // present() to end the frame. An out-of-date Vulkan swapchain is recreated here at its current size.
    virtual Result<TextureHandle> acquireNextImage(SwapchainHandle swapchain) = 0;
    // Between frames. width or height 0 does nothing (minimised window: rendering skips meanwhile).
    virtual Result<void> resizeSwapchain(SwapchainHandle swapchain, uint32_t width, uint32_t height) = 0;
    // Vulkan: FIFO when on; MAILBOX, else IMMEDIATE when off (recreates the swapchain). D3D11: present
    // interval 1 / 0 (+ DXGI_PRESENT_ALLOW_TEARING when supported). Metal: CAMetalLayer.displaySyncEnabled (macOS only).
    virtual Result<void> setSwapchainVsync(SwapchainHandle swapchain, bool vsync) = 0;
    virtual void destroy(Handle handle) = 0; // deferred until the GPU is done with it
    virtual ICommandList& beginFrame() = 0;  // frames in flight = 2
    // headless; exit 4 on validation errors, 5 on device loss, 2 on wrong sample counts (beginRenderPass)
    virtual Result<void> submitAndWait() = 0;
    // Ends the frame: submits it (without waiting for the GPU; frames in flight = 2) and presents the
    // acquired image, if any. Errors as submitAndWait.
    virtual Result<void> present(SwapchainHandle swapchain) = 0; // plan F2 Task 6
    virtual Result<Image> readback(TextureHandle texture) = 0; // RGBA8, rows top-down; one sample only, else Error{2}
    // Raw texels of one subresource (plan F3 Task 5), rows top-down, tightly packed (width * formatBytes per row);
    // uncompressed colour formats only, the texture needs TextureUsage::CopySrc (Vulkan) and data (written or
    // uploaded). Error{2} for a bad mip / layer or format. Outside a frame (after submitAndWait), as readback.
    virtual Result<std::vector<std::byte>> readbackSubresource(TextureHandle texture, uint32_t mip, uint32_t layer) = 0;
    virtual uint32_t validationErrorCount() const = 0;
    virtual NativeHandles nativeHandles() const = 0; // spec §5.3 getNativeHandle
    // Plan F7 Task 4: GPU time in ms from the first to the last command of a frame, of the last frame whose timestamps are
    // ready: after submitAndWait() that frame, with present() an earlier one. 0 = none yet, or no
    // DeviceCaps::timestampQueries. The backend brackets every frame itself; reading never waits for the GPU. Initial-data
    // uploads and readbacks are not part of a frame.
    virtual double gpuFrameMs() const = 0;
    // Plan F9 Task 2 (Foreign.h): recording by native code. Null: the backend has none. Owned by the device.
    virtual IForeignAccess* foreign() { return nullptr; }
};

// Exit 3 if the backend is not compiled into this build or not available on this machine.
Result<std::unique_ptr<IDevice>> createDevice(const DeviceDesc& desc);

// Backends compiled into this build.
std::span<const Backend> compiledBackends();

} // namespace eng::rhi
