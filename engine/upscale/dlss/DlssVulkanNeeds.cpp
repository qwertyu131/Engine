// What NVIDIA DLSS needs of a Vulkan device (plan F9 Task 6): the extensions that NGX names for the GPU, and the feature
// bufferDeviceAddress, which NGX uses without naming it (it allocates memory with VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT).
//
// The extensions are a list and not the answer of NGX: a device can be prepared for every upscaler while r.Upscaler.Mode is
// None, and then NGX must not be touched (decision D14). A test compares the list with that answer (test_dlss.cpp).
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
        return std::vector<std::string>{VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME};
    }
    Result<std::vector<std::string>> deviceExtensions(void*, void*) override {
        return std::vector<std::string>{VK_NVX_BINARY_IMPORT_EXTENSION_NAME, VK_NVX_IMAGE_VIEW_HANDLE_EXTENSION_NAME,
                                        VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME};
    }
    Result<void> patchFeatures(void*, void* physicalDevice, void** chain) override {
        address_ = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES};
        VkPhysicalDeviceFeatures2 supported{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &address_};
        vkGetPhysicalDeviceFeatures2(static_cast<VkPhysicalDevice>(physicalDevice), &supported);
        if (!address_.bufferDeviceAddress) {
            return std::unexpected(Error{3, "the GPU or its driver lacks bufferDeviceAddress"});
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
};

Result<std::vector<std::string>> names(NVSDK_NGX_Result r, uint32_t count, const VkExtensionProperties* list) {
    if (NVSDK_NGX_FAILED(r)) {
        return std::unexpected(Error{3, "DLSS: " + ngxError(r)});
    }
    std::vector<std::string> out;
    for (const VkExtensionProperties& e : std::span(list, list ? count : 0)) {
        out.emplace_back(e.extensionName);
    }
    return out;
}

} // namespace

rhi::IVulkanNeeds* dlssVulkanNeeds() {
    static DlssVulkanNeeds needs;
    return &needs;
}

Result<std::vector<std::string>> ngxInstanceExtensions() {
    const NgxIdentity id;
    uint32_t count = 0;
    VkExtensionProperties* list = nullptr;
    const std::scoped_lock lock(ngxMutex());
    const NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&id.discovery, &count, &list);
    return names(r, count, list);
}

Result<std::vector<std::string>> ngxDeviceExtensions(void* instance, void* physicalDevice) {
    const NgxIdentity id;
    uint32_t count = 0;
    VkExtensionProperties* list = nullptr;
    const std::scoped_lock lock(ngxMutex());
    const NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(
        static_cast<VkInstance>(instance), static_cast<VkPhysicalDevice>(physicalDevice), &id.discovery, &count, &list);
    return names(r, count, list);
}

#else

rhi::IVulkanNeeds* dlssVulkanNeeds() {
    return nullptr;
}

#endif

} // namespace eng::upscale::detail
