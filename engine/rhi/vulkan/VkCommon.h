#pragma once
// Vulkan backend internals (plan F2 Task 2). Not part of the public RHI.
//   - volk (instance / device function loading) + VMA (memory);
//   - Vulkan 1.1+: dynamic rendering where the device has it (1.3 core, or VK_KHR_dynamic_rendering on 1.2), else
//     VkRenderPass (plan F11 Task 5; VkFeatureCheck.h renderingPath, VkRenderPass.h);
//   - negative-height viewport: NDC +Y up, framebuffer origin top-left (RHI convention);
//   - validation: VK_LAYER_KHRONOS_validation + synchronization validation (VK_EXT_layer_settings),
//     messages of severity warning or above are logged and counted (VkValidation.cpp).
#include "rhi/Foreign.h"
#include "rhi/HandlePool.h"
#include "rhi/Multisample.h"
#include "rhi/Rhi.h"
#include "VkTesting.h"

#include "VkFeatureCheck.h"
#include "VkRenderPass.h"
#include "VkSurface.h"

#include <volk.h>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#include <vk_mem_alloc.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__clang__)
#pragma clang diagnostic pop
#endif

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <variant>
#include <vector>

namespace eng::rhi::vk {

inline constexpr uint32_t kFramesInFlight = 2;

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE; // dynamic: the copy resolved for the open frame (resolveBuffer)
    VmaAllocation allocation = nullptr;
    uint64_t size = 0;
    BufferUsage usage = BufferUsage::None;
    void* mapped = nullptr;
    // BufferDesc::dynamic (plan F4 Task 3): one host-visible mapped copy per frame slot. `shadow` holds the latest
    // contents (version `version`); a copy whose version is older is refreshed from it when the frame of its slot
    // first binds the buffer (resolveBuffer), so a frame without an update reads the last written values and never a
    // copy another frame in flight still reads.
    bool dynamic = false;
    struct Copy {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation allocation = nullptr;
        void* mapped = nullptr;
        uint64_t version = 0;
    };
    Copy copies[kFramesInFlight];
    std::vector<std::byte> shadow;
    uint64_t version = 0;
    uint64_t updatedEpoch = 0; // frame epoch of the last updateBuffer (at most one per frame)
};

struct Texture {
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation allocation = nullptr;
    VkImageView view = VK_NULL_HANDLE; // full-resource view (render target / sampling)
    // 2D views of one subresource (layer * mipLevels + mip) of a render target with more than one (plan F3 Task 5,
    // ColorAttachment::{mipLevel, arrayLayer}).
    std::vector<VkImageView> subViews;
    TextureDesc desc;
    VkFormat format = VK_FORMAT_UNDEFINED;
    ResourceState state = ResourceState::Undefined; // last state recorded by barrier() (record order)
    bool swapchainImage = false; // image owned by a VkSwapchainKHR: only the view is ours (plan F2 Task 6)
};

// A VkSwapchainKHR + its images registered as textures (plan F2 Task 6, VkSwapchain.cpp).
struct Swapchain {
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    SwapchainDesc desc;                         // width / height = the current extent (0 = no images)
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkSurfaceTransformFlagBitsKHR preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    std::vector<TextureHandle> images;
    std::vector<VkSemaphore> renderFinished;    // per image (signalled by the frame's submit, waited by present)
    VkSemaphore acquired[kFramesInFlight] = {}; // per frame slot (signalled by vkAcquireNextImageKHR)
    int32_t acquiredIndex = -1;                 // image acquired and not yet presented
    VkSemaphore pendingWait = VK_NULL_HANDLE;   // acquire semaphore the next submit must wait on
    bool outOfDate = false;
    bool fifo = false;                          // the present mode
    std::unique_ptr<FrameSignal> frameSignal;   // null: presents do not wait for the window to be shown
    int32_t unpresented = -1;                   // rendered image whose present waits until the window is shown
};

struct Shader {
    VkShaderModule module = VK_NULL_HANDLE;
    ShaderStage stage = ShaderStage::Vertex;
    std::string entry;
    ShaderReflection reflection;
    std::vector<uint32_t> pointWords; // vertex shader, only without VK_KHR_maintenance5: the module for point lists
};

struct Pipeline {
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipelineBindPoint bindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; // compute: plan F6b Task 2
    // One VkDescriptorSetLayout per space 0..max used space (empty layouts for the gaps); index = space.
    std::vector<VkDescriptorSetLayout> setLayouts;
    std::vector<BindGroupLayout> bindGroupLayouts; // reflection-derived, sorted by space
    bool vsHasMorphStorage = false; // drawIndexed asserts baseVertex == 0 (F1 Limitations)
    uint32_t samples = 1;           // GraphicsPipelineDesc::sampleCount
    std::string name;
};

struct Sampler {
    VkSampler sampler = VK_NULL_HANDLE;
};

// A persistent bind group: the resolved resources. Its VkDescriptorSet is allocated and written from
// the current frame's descriptor pool when it is bound (cached for the rest of that frame).
struct BindGroup {
    uint32_t space = 0;
    BindGroupLayout layout;
    std::vector<std::variant<BufferBinding, TextureHandle, SamplerHandle>> resources; // per layout entry
    uint64_t cachedEpoch = 0;
    VkDescriptorSetLayout cachedSetLayout = VK_NULL_HANDLE;
    VkDescriptorSet cachedSet = VK_NULL_HANDLE;
};

// Layout / stage / access of a ResourceState (explicit barriers, sync validation clean).
struct StateInfo {
    VkImageLayout layout;
    VkPipelineStageFlags stage;
    VkAccessFlags access;
};
StateInfo stateInfo(ResourceState s, bool depth);

// Messenger create info that routes to VulkanDevice::onValidationMessage (VkValidation.cpp).
VkDebugUtilsMessengerCreateInfoEXT messengerCreateInfo(void* device);

VkFormat toVkFormat(Format f);
bool isDepthFormat(Format f);
VkDescriptorType toVkDescriptorType(BindingKind k);
std::string vkResultString(VkResult r);

class VulkanDevice;

class VulkanCommandList final : public ICommandList {
public:
    explicit VulkanCommandList(VulkanDevice& device) : dev_(device) {}
    void begin(VkCommandBuffer cmd);

    void barrier(std::span<const TextureBarrier> barriers) override;
    void barrier(std::span<const BufferBarrier> barriers) override; // VkCompute.cpp
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override;     // VkCompute.cpp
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
    // The RenderPass path of beginRenderPass. False (reported as a validation error) when an object cannot be created.
    bool beginVkRenderPass(std::span<const VkRenderingAttachmentInfo> colors, const VkRenderingAttachmentInfo* depth,
                           PassLayout& layout, VkExtent2D extent);
    VulkanDevice& dev_;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    PipelineHandle pipeline_;
    std::vector<uint32_t> computeSpaces_; // spaces set for the bound compute pipeline since the last setPipeline
    bool inRenderPass_ = false;
    bool vkPassOpen_ = false; // RenderPass path: vkCmdBeginRenderPass was recorded
    // True from IForeignAccess::record to the next graphics setPipeline: the pipeline the native code bound may still be
    // there, so the layer would accept a draw. Reports it then (VkForeign.cpp).
    bool drawWithoutPipeline();
    bool samplesFit(); // the bound pipeline and the render pass; else the draw is skipped
    PassSamples samples_;
    bool foreignRecorded_ = false;
    friend class VulkanForeign;
    friend class VulkanDevice; // samples_, at the end of a frame
};

// Foreign.h (plan F9 Task 2).
class VulkanForeign final : public IForeignAccess {
public:
    explicit VulkanForeign(VulkanDevice& device) : dev_(device) {}
    Result<ForeignTexture> texture(TextureHandle texture) override;
    Result<void> record(ICommandList& cmd, const std::function<Result<void>(const ForeignCommands&)>& record) override;
    void defer(std::function<void()> release) override;
    std::string vulkanNeedsMissing(std::string_view name) const override;

private:
    VulkanDevice& dev_;
};

class VulkanDevice final : public IDevice {
public:
    static Result<std::unique_ptr<IDevice>> create(const DeviceDesc& desc);
    ~VulkanDevice() override;

    const DeviceCaps& caps() const override { return caps_; }
    Result<BufferHandle> createBuffer(const BufferDesc& desc, std::span<const std::byte> init) override;
    Result<void> updateBuffer(BufferHandle buffer, std::span<const std::byte> data) override; // plan F4 Task 3
    Result<TextureHandle> createTexture(const TextureDesc& desc, std::span<const SubresourceData> init) override;
    Result<SamplerHandle> createSampler(const SamplerDesc& desc) override;
    Result<ShaderHandle> createShader(const ShaderBlob& blob) override;
    Result<PipelineHandle> createGraphicsPipeline(const GraphicsPipelineDesc& desc) override;
    Result<PipelineHandle> createComputePipeline(const ComputePipelineDesc& desc) override; // VkCompute.cpp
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
    uint32_t validationErrorCount() const override { return validationErrors_.load(); }
    double gpuFrameMs() const override { return gpuFrameMs_; }
    NativeHandles nativeHandles() const override;
    IForeignAccess* foreign() override { return &foreign_; }

    // --- internal (backend files) ---
    const CreateRecord& created() const { return created_; }   // VkTesting.h
    // VkValidation.cpp. `id`: the name that the layer gives the message.
    void onValidationMessage(bool error, const char* message, std::string_view id = {});
    uint32_t fsrWarnings() const { return fsrWarnings_.load(); } // VkTesting.h
    // An error the RHI finds itself (the layer cannot see it): counted and returned like a validation message.
    void reportValidation(const std::string& message);
    Error validationError() const;                              // exit 4 with the first message
    Error vkError(const char* what, VkResult r);                // exit 5 on device loss, else 4 / 2

    VkDevice device() const { return device_; }
    HandlePool<Buffer>& buffers() { return buffers_; }
    HandlePool<Texture>& textures() { return textures_; }
    HandlePool<Pipeline>& pipelines() { return pipelines_; }
    HandlePool<BindGroup>& bindGroups() { return bindGroups_; }
    // The group's descriptor set for `pipeline`'s layout in the open frame (VkResources.cpp);
    // VK_NULL_HANDLE (logged) if the layouts differ or a resource is gone.
    VkDescriptorSet descriptorSetFor(BindGroup& group, const Pipeline& pipeline);
    // The VkBuffer of `b` for the open frame (plan F4 Task 3): b.buffer, or for a dynamic buffer the frame slot's copy,
    // refreshed from the latest contents first when it is older.
    VkBuffer resolveBuffer(Buffer& b);
    void destroyBufferObjects(const Buffer& b); // every VkBuffer / allocation of b
    RenderingPath renderingPath() const { return renderingPath_; }
    RenderPassCache& renderPasses() { return renderPasses_; } // used by the RenderPass path only
    PFN_vkCmdBeginRendering cmdBeginRendering = nullptr;      // null on the RenderPass path
    PFN_vkCmdEndRendering cmdEndRendering = nullptr;

private:
    friend class VulkanForeign;
    VulkanDevice() = default;
    Result<void> init(const DeviceDesc& desc);
    Result<void> createInstance(const DeviceDesc& desc);
    Result<void> pickPhysicalDevice(const DeviceDesc& desc);
    void queryCaps(const VkPhysicalDeviceProperties& props); // plan F2 Task 7: limits, formats, features of caps_
    Result<void> createLogicalDevice();

    // VkForeign.cpp (plan F9 Task 2, DeviceDesc::vulkanNeeds).
    struct Need {
        IVulkanNeeds* needs = nullptr; // during createDevice
        std::string name, reason;      // reason: why it was dropped
        bool use = true;
        bool active() const { return use && reason.empty(); }
    };
    void takeNeeds(const DeviceDesc& desc);
    // False, with Need::reason: `asked` failed or names an extension that is not available.
    static bool addExtensions(Need& need, const char* kind, Result<std::vector<std::string>> asked,
                              const std::vector<VkExtensionProperties>& available, std::vector<std::string>& into);
    // Calls `create`, which uses the active needs. While it fails or the layer reports something, the needs that cause it
    // are dropped, so that the last call is one without them. `destroy` undoes a successful call.
    VkResult createWithNeeds(const char* what, const std::function<VkResult()>& create, const std::function<void()>& destroy);
    // vkCreateInstance / vkCreateDevice; without needs with exactly `ci`. Both fill created_.
    VkResult createInstanceWithNeeds(VkInstanceCreateInfo& ci);
    VkResult createDeviceWithNeeds(VkDeviceCreateInfo& ci, const std::vector<VkExtensionProperties>& available);
    void runDeferred(bool all);
    Result<void> waitFrame(uint32_t index);
    // Records `record` into a one-shot command buffer, submits it and waits (staging uploads).
    Result<void> immediateSubmit(const std::function<void(VkCommandBuffer)>& record);
    Result<void> uploadBuffer(const Buffer& dst, std::span<const std::byte> data);
    Result<void> uploadTexture(Texture& dst, std::span<const SubresourceData> init);
    void destroyViews(const Texture& t); // view + subViews, and the framebuffers that use them
    Result<void> createPipelineLayout(Pipeline& p); // set layouts per space + VkPipelineLayout into p
    // VkSwapchain.cpp
    bool stillFits(const Swapchain& sc) const;
    Result<void> buildSwapchain(Swapchain& sc, uint32_t width, uint32_t height); // (re)creates images
    void releaseSwapchainImages(Swapchain& sc);
    void destroySwapchain(Swapchain& sc);
    Result<void> presentImage(Swapchain& sc); // sc.unpresented; leaves it there while the window is hidden
    // Ends the open frame's command buffer and submits it, waiting on every pending acquire semaphore and
    // signalling `signal` (VK_NULL_HANDLE = none). Advances the frame slot.
    Result<void> submitFrame(VkSemaphore signal);
    Result<void> frameStatus(); // the errors recorded since the last frame: validation, then sample counts

    static constexpr uint64_t kTransientRingBytes = 4ull << 20; // per frame in flight

    struct Frame {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        uint64_t serial = 0; // submission serial of the last submit from this frame; 0 = none pending
        std::vector<VkDescriptorPool> descriptorPools; // reset at beginFrame; [0] is filled first
        size_t descriptorPoolInUse = 0;
        BufferHandle ring;      // transient uniform ring (allocTransient), host-visible + mapped
        uint64_t ringUsed = 0;
    };
    VkDescriptorPool newDescriptorPool();

    DeviceCaps caps_;
    CreateRecord created_;
    std::vector<Need> needs_;
    bool attempt_ = false; // inside createWithNeeds: validation messages are warnings
    VulkanForeign foreign_{*this};
    float maxSamplerLodBias_ = 0.0f;
    bool validation_ = false;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = 0;
    uint32_t apiVersion_ = 0;
    bool khrDynamicRendering_ = false; // the Dynamic path through the extension
    RenderingPath renderingPath_ = RenderingPath::Dynamic;
    uint32_t versionCap_ = VK_API_VERSION_1_3; // the newest version this device uses (DeviceDesc::vulkanVersionCap)
    RenderPassCache renderPasses_;
    SurfaceSupport surfaceSupport_;    // the surface extensions enabled on the instance
    bool swapchainExtension_ = false;  // VK_KHR_swapchain enabled on the device
    bool maintenance5_ = false;        // VK_KHR_maintenance5 enabled: point lists without a PointSize write
    VmaAllocator allocator_ = nullptr;

    Frame frames_[kFramesInFlight];
    uint32_t frameIndex_ = 0;
    bool recording_ = false;
    uint64_t nextSerial_ = 1;      // serial of the next submission
    uint64_t completedSerial_ = 0; // every submission <= this has finished on the GPU
    std::unique_ptr<VulkanCommandList> cmdList_;
    // GPU frame time (plan F7 Task 4): timestamps 2 i and 2 i + 1 of frame slot i, read by waitFrame after its fence. Null
    // without DeviceCaps::timestampQueries.
    VkQueryPool timestampPool_ = VK_NULL_HANDLE;
    double timestampPeriodNs_ = 0.0;
    uint64_t timestampMask_ = 0; // the queue family's timestampValidBits
    double gpuFrameMs_ = 0.0;

    // Readback: own pool / buffer / fence (outside the frames).
    VkCommandPool transferPool_ = VK_NULL_HANDLE;
    VkFence transferFence_ = VK_NULL_HANDLE;

    HandlePool<Buffer> buffers_;
    HandlePool<Texture> textures_;
    HandlePool<Shader> shaders_;
    HandlePool<Pipeline> pipelines_;
    HandlePool<Sampler> samplers_;
    HandlePool<BindGroup> bindGroups_;
    HandlePool<Swapchain> swapchains_;
    uint64_t frameEpoch_ = 0; // incremented by every beginFrame (bind group descriptor-set cache key)
    VkDeviceSize minUniformOffsetAlignment_ = 256;
    std::vector<std::pair<uint64_t, std::function<void()>>> deferred_; // (serial, destroy)

    std::atomic<uint32_t> validationErrors_{0};
    std::atomic<uint32_t> fsrWarnings_{0}; // not in validationErrors_
    bool fsrNeeds_ = false;                // the device was created with the needs of the FSR SDK
    mutable std::mutex messageMutex_;
    std::string firstMessage_;
    bool deviceLost_ = false;
};

} // namespace eng::rhi::vk
