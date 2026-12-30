// The Vulkan part of the XeSS adapter (plan F9 Task 7): what Intel XeSS needs of a Vulkan device, and its calls for Vulkan.
#include "XessApi.h"

#if ENG_UPSCALE_HAS_XESS && defined(ENG_RHI_HAS_VULKAN)

#include <volk.h>

#include <xess/xess_vk.h>

#include <algorithm>
#include <cstring>
#include <format>

namespace eng::upscale::detail {

namespace {

// The SDK names what it needs. Measured with SDK 3.0.2 on an RTX 3070 Ti: Vulkan 1.3, no instance extension, the device
// extension VK_EXT_mutable_descriptor_type, and the features mutableDescriptorType and shaderStorageImageWriteWithoutFormat,
// with scalarBlockLayout, shaderInt8 and shaderIntegerDotProduct (the guide: the last two for speed). Without mutable
// descriptors a context can be made, and only its initialisation fails.
//
// One object for the process; the structures that the SDK adds to the chain belong to the SDK.
class XessVulkanNeeds final : public rhi::IVulkanNeeds {
public:
    std::string_view name() const override { return "XeSS"; }

    Result<std::vector<std::string>> instanceExtensions() override {
        const auto library = XessLibrary::load();
        if (!library) {
            return std::unexpected(Error{rhi::kExitUsage, library.error()});
        }
        const auto ask = ENG_XESS_FUNCTION(**library, xessVKGetRequiredInstanceExtensions);
        uint32_t count = 0, version = 0;
        const char* const* names = nullptr;
        const xess_result_t rc = ask ? ask(&count, &names, &version) : XESS_RESULT_ERROR_NOT_IMPLEMENTED;
        if (xessFailed(rc)) {
            return failed("the instance extensions", rc);
        }
        if (version > VK_API_VERSION_1_3) { // the version of our instance (rhi/vulkan/VkDevice.cpp)
            return std::unexpected(Error{rhi::kExitUsage, std::format("it needs Vulkan {}.{}", VK_API_VERSION_MAJOR(version),
                                                                      VK_API_VERSION_MINOR(version))});
        }
        return std::vector<std::string>(names, names + count);
    }

    Result<std::vector<std::string>> deviceExtensions(void* instance, void* physicalDevice) override {
        const auto library = XessLibrary::load();
        if (!library) {
            return std::unexpected(Error{rhi::kExitUsage, library.error()});
        }
        const auto gpu = static_cast<VkPhysicalDevice>(physicalDevice);
        if (std::string lack = lackOf(gpu); !lack.empty()) {
            return std::unexpected(Error{rhi::kExitUsage, std::move(lack)});
        }
        const auto ask = ENG_XESS_FUNCTION(**library, xessVKGetRequiredDeviceExtensions);
        uint32_t count = 0;
        const char* const* names = nullptr;
        const xess_result_t rc =
            ask ? ask(static_cast<VkInstance>(instance), gpu, &count, &names) : XESS_RESULT_ERROR_NOT_IMPLEMENTED;
        if (xessFailed(rc)) {
            return failed("the device extensions", rc);
        }
        return std::vector<std::string>(names, names + count);
    }

    // The SDK looks for its structures in the chain and appends the ones it does not find.
    Result<void> patchFeatures(void* instance, void* physicalDevice, void** chain) override {
        const auto library = XessLibrary::load();
        if (!library) {
            return std::unexpected(Error{rhi::kExitUsage, library.error()});
        }
        const auto ask = ENG_XESS_FUNCTION(**library, xessVKGetRequiredDeviceFeatures);
        const xess_result_t rc = ask ? ask(static_cast<VkInstance>(instance), static_cast<VkPhysicalDevice>(physicalDevice), chain)
                                     : XESS_RESULT_ERROR_NOT_IMPLEMENTED;
        if (xessFailed(rc)) {
            return failed("the device features", rc);
        }
        return {};
    }

private:
    static std::unexpected<Error> failed(std::string_view what, xess_result_t rc) {
        return std::unexpected(Error{rhi::kExitUsage, std::format("{}: {}", what, xessResultText(rc))});
    }

    static std::string lackOf(VkPhysicalDevice gpu) {
        uint32_t count = 0;
        vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> extensions(count);
        vkEnumerateDeviceExtensionProperties(gpu, nullptr, &count, extensions.data());
        const bool extension = std::ranges::any_of(extensions, [](const VkExtensionProperties& e) {
            return std::strcmp(e.extensionName, VK_EXT_MUTABLE_DESCRIPTOR_TYPE_EXTENSION_NAME) == 0;
        });
        VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT descriptors{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT};
        VkPhysicalDeviceFeatures2 have{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, extension ? &descriptors : nullptr};
        vkGetPhysicalDeviceFeatures2(gpu, &have);
        return xessVulkanLack(descriptors.mutableDescriptorType, have.features.shaderStorageImageWriteWithoutFormat);
    }
};

class VulkanBackend final : public XessBackend {
public:
    VulkanBackend(const XessLibrary& library, const rhi::NativeHandles& handles)
        : handles_(handles), create_(ENG_XESS_FUNCTION(library, xessVKCreateContext)), init_(ENG_XESS_FUNCTION(library, xessVKInit)),
          execute_(ENG_XESS_FUNCTION(library, xessVKExecute)) {}
    bool complete() const { return create_ && init_ && execute_; }

    xess_result_t create(xess_context_handle_t& context) const override {
        return create_(static_cast<VkInstance>(handles_.vkInstance), static_cast<VkPhysicalDevice>(handles_.vkPhysicalDevice),
                       static_cast<VkDevice>(handles_.vkDevice), &context);
    }
    xess_result_t init(xess_context_handle_t context, const XessInit& i) const override {
        xess_vk_init_params_t p{}; // no external memory: the SDK owns its own
        p.outputResolution = {i.output.width, i.output.height};
        p.qualitySetting = i.quality;
        p.initFlags = i.flags;
        return init_(context, &p);
    }
    xess_result_t execute(xess_context_handle_t context, const rhi::ForeignCommands& commands, const XessExecute& e) const override {
        xess_vk_execute_params_t p{};
        xessFillCommon(p, e);
        p.colorTexture = view(e.color);
        p.velocityTexture = view(e.motion);
        p.depthTexture = view(e.depth);
        p.responsivePixelMaskTexture = view(e.mask);
        p.outputTexture = view(e.output);
        return execute_(context, static_cast<VkCommandBuffer>(commands.vkCommandBuffer), &p);
    }

private:
    // The textures of a frame have one mip and one layer.
    static xess_vk_image_view_info view(const rhi::ForeignTexture& t) {
        xess_vk_image_view_info v{};
        if (t.vkImage) {
            v.imageView = reinterpret_cast<VkImageView>(t.vkView);
            v.image = reinterpret_cast<VkImage>(t.vkImage);
            v.subresourceRange = {t.vkAspect, 0, 1, 0, 1};
            v.format = static_cast<VkFormat>(t.vkFormat);
            v.width = t.width;
            v.height = t.height;
        }
        return v;
    }

    rhi::NativeHandles handles_;
    decltype(&xessVKCreateContext) create_;
    decltype(&xessVKInit) init_;
    decltype(&xessVKExecute) execute_;
};

} // namespace

rhi::IVulkanNeeds* xessVulkanNeeds() {
    static XessVulkanNeeds needs;
    return &needs;
}

std::string xessVulkanLack(bool mutableDescriptorType, bool storageImageWriteWithoutFormat) {
    if (!mutableDescriptorType) {
        return "the GPU or its driver lacks VK_EXT_mutable_descriptor_type";
    }
    if (!storageImageWriteWithoutFormat) {
        return "the GPU or its driver lacks shaderStorageImageWriteWithoutFormat";
    }
    return {};
}

std::shared_ptr<const XessBackend> xessVulkanBackend(const XessLibrary& library, const rhi::NativeHandles& handles) {
    auto backend = std::make_shared<VulkanBackend>(library, handles);
    return backend->complete() ? backend : nullptr;
}

} // namespace eng::upscale::detail

#else

namespace eng::upscale::detail {

rhi::IVulkanNeeds* xessVulkanNeeds() {
    return nullptr;
}
std::string xessVulkanLack(bool, bool) {
    return {};
}
#if ENG_UPSCALE_HAS_XESS
std::shared_ptr<const XessBackend> xessVulkanBackend(const XessLibrary&, const rhi::NativeHandles&) {
    return nullptr; // no Vulkan device exists in this build
}
#endif

} // namespace eng::upscale::detail

#endif
