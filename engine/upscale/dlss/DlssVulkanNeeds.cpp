// What NVIDIA DLSS needs of a Vulkan device (plan F9 Task 6): the extensions that NGX names for the GPU, and the feature
// bufferDeviceAddress, which NGX uses without naming it (it allocates memory with VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT).
#include "NgxInstance.h"

#if ENG_UPSCALE_HAS_DLSS && defined(ENG_RHI_HAS_VULKAN)
#include "NgxIdentity.h"

#include <span>
#include <string>
#include <vector>
#endif

namespace eng::upscale::detail {

#if ENG_UPSCALE_HAS_DLSS && defined(ENG_RHI_HAS_VULKAN)

namespace {

class DlssVulkanNeeds final : public rhi::IVulkanNeeds {
public:
    std::string_view name() const override { return kDlssNeeds; }
    Result<std::vector<std::string>> instanceExtensions() override {
        const NgxIdentity id;
        uint32_t count = 0;
        VkExtensionProperties* list = nullptr;
        const std::scoped_lock lock(ngxMutex());
        const NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&id.discovery, &count, &list);
        return names(r, count, list);
    }
    Result<std::vector<std::string>> deviceExtensions(void* instance, void* physicalDevice) override {
        const NgxIdentity id;
        uint32_t count = 0;
        VkExtensionProperties* list = nullptr;
        const std::scoped_lock lock(ngxMutex());
        const NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(
            static_cast<VkInstance>(instance), static_cast<VkPhysicalDevice>(physicalDevice), &id.discovery, &count, &list);
        return names(r, count, list);
    }
    Result<void> patchFeatures(void*, void* physicalDevice, void** chain) override {
        address_ = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
        VkPhysicalDeviceFeatures2 supported{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &address_};
        vkGetPhysicalDeviceFeatures2(static_cast<VkPhysicalDevice>(physicalDevice), &supported);
        if (!address_.bufferDeviceAddress) {
            return std::unexpected(Error{3, "DLSS: the GPU has no bufferDeviceAddress"});
        }
        address_ = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
        address_.bufferDeviceAddress = VK_TRUE;
        auto* last = static_cast<VkBaseOutStructure*>(*chain);
        while (last->pNext) {
            last = last->pNext;
        }
        last->pNext = reinterpret_cast<VkBaseOutStructure*>(&address_); // the RHI merges it into VkPhysicalDeviceVulkan12Features
        return {};
    }

private:
    VkPhysicalDeviceBufferDeviceAddressFeatures address_{}; // alive until createDevice returns

    static Result<std::vector<std::string>> names(NVSDK_NGX_Result r, uint32_t count, const VkExtensionProperties* list) {
        if (NVSDK_NGX_FAILED(r)) {
            return std::unexpected(Error{3, "DLSS: " + ngxError(r)});
        }
        std::vector<std::string> out;
        for (const VkExtensionProperties& e : std::span(list, list ? count : 0)) {
            out.emplace_back(e.extensionName);
        }
        return out;
    }
};

} // namespace

rhi::IVulkanNeeds* dlssVulkanNeeds() {
    static DlssVulkanNeeds needs;
    return &needs;
}

#else

rhi::IVulkanNeeds* dlssVulkanNeeds() {
    return nullptr;
}

#endif

} // namespace eng::upscale::detail
