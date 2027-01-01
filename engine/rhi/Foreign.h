#pragma once
// Foreign access (plan F9 Task 2): libraries that record into the native command list (the upscaler SDKs). Internal to the
// engine; the public facade exposes the device and the queue only (Types.h NativeHandles).
//
// Textures for foreign code are brought into ResourceState::ComputeRead (inputs) and ComputeWrite (output) with
// ICommandList::barrier before record(), and must be in the same state when the callback returns.
#include "Rhi.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace eng::rhi {

struct ForeignTexture {
    void* d3d11 = nullptr;            // ID3D11Resource*
    void* d3d12 = nullptr;            // ID3D12Resource*
    uint64_t vkImage = 0, vkView = 0; // the view covers every mip and layer; a depth texture: the depth aspect
    uint32_t vkFormat = 0, vkAspect = 0;
    void* metalTexture = nullptr; // id<MTLTexture>
    uint32_t width = 0, height = 0;
    bool storage = false; // TextureUsage::Storage
};

struct ForeignCommands {
    void* d3d11Context = nullptr;    // ID3D11DeviceContext*
    void* d3d12List = nullptr;       // ID3D12GraphicsCommandList*
    void* vkCommandBuffer = nullptr; // VkCommandBuffer
    // id<MTLCommandBuffer>, without an open encoder; the callback ends its own encoders and does not commit.
    void* metalCommandBuffer = nullptr;
};

class IForeignAccess {
public:
    virtual ~IForeignAccess() = default;
    // Error{2}: unknown handle. The handles are valid as long as the texture is.
    virtual Result<ForeignTexture> texture(TextureHandle texture) = 0;
    // Calls `record` with the native list of the open frame `cmd`, outside a render pass (Error{2} otherwise, without the
    // call). Afterwards, also after an error of `record`, the backend's heaps are bound again and pipeline, groups, vertex
    // and index buffers, viewport and scissor count as unset: a draw or dispatch before the next setPipeline is a
    // validation error and is skipped. D3D11 clears the context state before the call too, so that no view of a texture
    // is still bound.
    virtual Result<void> record(ICommandList& cmd, const std::function<Result<void>(const ForeignCommands&)>& record) = 0;
    // Runs `release` when every submission recorded so far, the open frame included, has finished, at the latest before
    // the device is destroyed (its native device is then still alive). `release` runs once, on the thread of the device,
    // inside beginFrame, submitAndWait, a swapchain call or the destructor; it may call destroy() and defer().
    virtual void defer(std::function<void()> release) = 0;
    // Empty = the needs with this name were enabled; else the reason why not. Vulkan only.
    virtual std::string vulkanNeedsMissing(std::string_view name) const = 0;
    // What a library remembers about the device, by an address of its own; null at first, gone with the device. It is destroyed
    // after the deferred releases. The native device lives then only if the library holds a reference to it (COM).
    std::shared_ptr<void>& memory(const void* library) { return memory_[library]; }

private:
    std::map<const void*, std::shared_ptr<void>> memory_;
};

// IForeignAccess::vulkanNeedsMissing() of a name that was not in DeviceDesc::vulkanNeeds: another device could have them.
inline constexpr std::string_view kVulkanNeedsNotRequested = "not requested when the device was created";

// What a library needs of a Vulkan device before it exists. Handles as void*, so that no Vulkan header is needed.
// createDevice calls the functions in this order; it may call them again while it looks for the need that fails.
class IVulkanNeeds {
public:
    virtual ~IVulkanNeeds() = default;
    virtual std::string_view name() const = 0;
    virtual Result<std::vector<std::string>> instanceExtensions() = 0;
    virtual Result<std::vector<std::string>> deviceExtensions(void* instance, void* physicalDevice) = 0;
    // *chain: the pNext chain for vkCreateDevice; it starts with VkPhysicalDeviceFeatures2. The need sets members of the
    // structures it finds and may append its own, which it keeps alive until createDevice returns. It may append a
    // structure whose type is there already, or one that a VkPhysicalDeviceVulkan1xFeatures of the chain replaces: the
    // RHI merges them.
    virtual Result<void> patchFeatures(void* instance, void* physicalDevice, void** chain) = 0;
};

} // namespace eng::rhi
