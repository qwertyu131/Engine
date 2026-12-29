// The Vulkan part of the FSR adapter (plan F9 Task 5): what the AMD FSR SDK needs of a Vulkan device, and its device and
// texture descriptions.
#include "FsrApi.h"

#if ENG_UPSCALE_HAS_FSR && defined(ENG_RHI_HAS_VULKAN)

#include <volk.h>

#include <vk/ffx_api_vk.h>

#include <algorithm>
#include <cstring>
#include <utility>

namespace eng::upscale::detail {

namespace {

// The SDK chooses its shaders by what the GPU supports and does not look at what the device has enabled, so everything it may
// use is enabled when the GPU has it. Measured with SDK 2.4.0 on an RTX 3070 Ti under the validation layer, leaving out one
// at a time: without shaderInt16 or computeDerivativeGroupLinear no context can be created, FSR 2.3.4 also wants
// shaderFloat16. The others gave no message; the public source of the SDK's backend asks the GPU for them.
//
// One object for the process, whose structures are in the chain of vkCreateDevice: only one thread may create devices with it
// at a time. The name is also how the RHI knows a device made for FSR (rhi/vulkan/VkForeign.cpp).
class FsrVulkanNeeds final : public rhi::IVulkanNeeds {
public:
    std::string_view name() const override { return "FSR"; }
    Result<std::vector<std::string>> instanceExtensions() override { return std::vector<std::string>{}; }

    Result<std::vector<std::string>> deviceExtensions(void*, void* physicalDevice) override {
        const auto gpu = static_cast<VkPhysicalDevice>(physicalDevice);
        available_ = supported(gpu);
        VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR derivatives{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR};
        const bool extension = std::ranges::find(available_, VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME) != available_.end();
        VkPhysicalDeviceFeatures2 have{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, extension ? &derivatives : nullptr};
        vkGetPhysicalDeviceFeatures2(gpu, &have);
        if (std::string lack = fsrVulkanLack(derivatives.computeDerivativeGroupLinear, have.features.shaderInt16); !lack.empty()) {
            return std::unexpected(Error{rhi::kExitUsage, std::move(lack)});
        }
        return available_;
    }

    Result<void> patchFeatures(void*, void* physicalDevice, void** chain) override {
        available_ = supported(static_cast<VkPhysicalDevice>(physicalDevice));
        subgroupSize_ = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES};
        float16_ = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES};
        synchronization2_ = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES};
        indexing_ = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
        derivatives_ = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR};
        VkPhysicalDeviceFeatures2 have{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        const auto append = [&](void* head, const char* extension, auto& s) {
            if (std::ranges::find(available_, extension) != available_.end()) {
                auto* tail = static_cast<VkBaseOutStructure*>(head);
                while (tail->pNext) {
                    tail = tail->pNext;
                }
                s.pNext = nullptr;
                tail->pNext = reinterpret_cast<VkBaseOutStructure*>(&s);
            }
        };
        const auto appendAll = [&](void* head) {
            append(head, VK_EXT_SUBGROUP_SIZE_CONTROL_EXTENSION_NAME, subgroupSize_);
            append(head, VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME, float16_);
            append(head, VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME, synchronization2_);
            append(head, VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME, indexing_);
            append(head, VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME, derivatives_);
        };
        // The query turns on every feature the GPU has; the structures then go to vkCreateDevice as they are.
        appendAll(&have);
        vkGetPhysicalDeviceFeatures2(static_cast<VkPhysicalDevice>(physicalDevice), &have);
        auto* enable = static_cast<VkPhysicalDeviceFeatures2*>(*chain); // the chain starts with it
        if (have.features.shaderInt16) {
            enable->features.shaderInt16 = VK_TRUE;
        }
        appendAll(*chain);
        return {};
    }

private:
    static std::vector<std::string> supported(VkPhysicalDevice device) {
        uint32_t count = 0;
        vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> properties(count);
        vkEnumerateDeviceExtensionProperties(device, nullptr, &count, properties.data());
        std::vector<std::string> found;
        for (const char* name : {VK_EXT_SUBGROUP_SIZE_CONTROL_EXTENSION_NAME, VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME,
                                 VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME, VK_KHR_GET_MEMORY_REQUIREMENTS_2_EXTENSION_NAME,
                                 VK_KHR_DEDICATED_ALLOCATION_EXTENSION_NAME, VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME,
                                 VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME}) {
            if (std::ranges::any_of(properties, [&](const VkExtensionProperties& p) { return std::strcmp(p.extensionName, name) == 0; })) {
                found.push_back(name);
            }
        }
        return found;
    }

    std::vector<std::string> available_;
    VkPhysicalDeviceSubgroupSizeControlFeatures subgroupSize_{};
    VkPhysicalDeviceShaderFloat16Int8Features float16_{};
    VkPhysicalDeviceSynchronization2Features synchronization2_{};
    VkPhysicalDeviceDescriptorIndexingFeatures indexing_{};
    VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR derivatives_{};
};

class VulkanBackend final : public FsrBackend {
public:
    explicit VulkanBackend(const rhi::NativeHandles& h) {
        desc_.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
        desc_.deviceContext = {static_cast<VkDevice>(h.vkDevice), static_cast<VkPhysicalDevice>(h.vkPhysicalDevice), vkGetDeviceProcAddr};
        // Null unless the instance has VK_EXT_debug_utils, which the RHI enables with the validation layer only.
        validation_ = vkGetInstanceProcAddr(static_cast<VkInstance>(h.vkInstance), "vkCreateDebugUtilsMessengerEXT") != nullptr;
    }
    ffxCreateContextDescHeader* contextDesc() override { return &desc_.header; }
    void* queryDevice() override { return &desc_.deviceContext; }
    bool validation() const override { return validation_; }
    FfxApiResource resource(const rhi::ForeignTexture& t, uint32_t state) const override {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = static_cast<VkFormat>(t.vkFormat);
        ci.extent = {t.width, t.height, 1};
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.usage = t.storage ? VK_IMAGE_USAGE_STORAGE_BIT : 0;
        const auto image = reinterpret_cast<VkImage>(t.vkImage);
        return ffxApiGetResourceVK(reinterpret_cast<void*>(t.vkImage), ffxApiGetImageResourceDescriptionVK(image, ci, 0), state);
    }

private:
    ffxCreateBackendVKDesc desc_{};
    bool validation_ = false;
};

} // namespace

rhi::IVulkanNeeds* fsrVulkanNeeds() {
    static FsrVulkanNeeds needs;
    return &needs;
}

std::string fsrVulkanLack(bool computeDerivativeGroupLinear, bool shaderInt16) {
    if (!computeDerivativeGroupLinear) {
        return "the GPU or its driver lacks computeDerivativeGroupLinear (VK_KHR_compute_shader_derivatives)";
    }
    if (!shaderInt16) {
        return "the GPU or its driver lacks shaderInt16";
    }
    return {};
}

std::unique_ptr<FsrBackend> fsrVulkanBackend(const rhi::NativeHandles& handles) {
    return std::make_unique<VulkanBackend>(handles);
}

} // namespace eng::upscale::detail

#else

namespace eng::upscale::detail {

rhi::IVulkanNeeds* fsrVulkanNeeds() {
    return nullptr;
}
std::string fsrVulkanLack(bool, bool) {
    return {};
}
#if ENG_UPSCALE_HAS_FSR
std::unique_ptr<FsrBackend> fsrVulkanBackend(const rhi::NativeHandles&) {
    return nullptr; // no Vulkan device exists in this build
}
#endif

} // namespace eng::upscale::detail

#endif
