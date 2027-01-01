// Vulkan device: instance, validation, physical / logical device, frames, submission, readback,
// deferred destruction (plan F2 Task 2).
#include "VkCommon.h"

#include "core/Log.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <iterator>
#include <mutex>
#include <string_view>

#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

namespace eng::rhi {
Result<std::unique_ptr<IDevice>> createVulkanDevice(const DeviceDesc& desc) {
    return vk::VulkanDevice::create(desc);
}
} // namespace eng::rhi

namespace eng::rhi::vk {

namespace {

// The Vulkan driver of Google's Android emulator (ro.hardware = ranchu) keeps VK_EXT_debug_utils names in a part of the object that its
// images and buffers do not have: naming one frees whatever stands behind it, a crash now and then (plan F11 Task 4).
bool namesBreakTheDriver() {
#if defined(__ANDROID__)
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("ro.hardware", value) > 0 && std::string_view(value) == "ranchu";
#else
    return false;
#endif
}

constexpr const char* kValidationLayer = "VK_LAYER_KHRONOS_validation";

std::string versionString(uint32_t v) {
    return std::format("{}.{}.{}", VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v), VK_API_VERSION_PATCH(v));
}

bool hasExtension(const std::vector<VkExtensionProperties>& exts, const char* name) {
    return std::any_of(exts.begin(), exts.end(),
                       [&](const VkExtensionProperties& e) { return std::strcmp(e.extensionName, name) == 0; });
}

// Driver workaround (plan F4 Task 2 review, worklist f04.t02): one bare VkInstance (no layer, no extension) per process,
// created before the first device and never destroyed, so the ICD never runs its "last instance destroyed" teardown
// between two devices. Measured on NVIDIA 32.0.16.2140 (nvoglv64.dll, RTX 3070 Ti): a worker thread of the driver calls
// through a freed parameter block (nvoglv64+0xa3b745 `call [rbx+10h]`, the target 0 / garbage) while the main thread is
// in vkCreateInstance or in vkDestroyInstance's teardown; reproduced without any engine code by a loop of
// vkCreateInstance -> vkCreateDevice -> vkDestroyDevice -> vkDestroyInstance in parallel processes (with or without the
// validation layer, with VK_LAYER_NV_optimus / VK_LAYER_NV_present disabled too), and gone with such a kept instance.
// Only when an NVIDIA (PCI vendor 0x10DE) physical device is present: on other systems the bare instance is destroyed
// right away, before any other instance exists, so no instance outlives its use there (review of f04.t02).
// Best effort: a failure here changes nothing (the real instance reports its own error). The bare instance's own
// entry points come from vkGetInstanceProcAddr, so volk's global table (loaded for the real instance) is untouched.
constexpr uint32_t kVendorNvidia = 0x10DE;

void keepIcdLoaded() {
    static std::once_flag once;
    std::call_once(once, [] {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "eng (ICD keep-alive)";
        app.apiVersion = VK_API_VERSION_1_0;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo = &app;
        VkInstance keep = VK_NULL_HANDLE;
        if (vkCreateInstance(&ci, nullptr, &keep) != VK_SUCCESS || keep == VK_NULL_HANDLE) {
            return;
        }
        const auto destroy =
            reinterpret_cast<PFN_vkDestroyInstance>(vkGetInstanceProcAddr(keep, "vkDestroyInstance"));
        const auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(
            vkGetInstanceProcAddr(keep, "vkEnumeratePhysicalDevices"));
        const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(
            vkGetInstanceProcAddr(keep, "vkGetPhysicalDeviceProperties"));
        bool nvidia = false;
        uint32_t count = 0;
        if (enumerate != nullptr && properties != nullptr && enumerate(keep, &count, nullptr) == VK_SUCCESS) {
            std::vector<VkPhysicalDevice> gpus(count);
            if (count > 0 && enumerate(keep, &count, gpus.data()) >= VK_SUCCESS) {
                for (uint32_t i = 0; i < count; ++i) {
                    VkPhysicalDeviceProperties p{};
                    properties(gpus[i], &p);
                    nvidia = nvidia || p.vendorID == kVendorNvidia;
                }
            }
        }
        if (!nvidia && destroy != nullptr) {
            destroy(keep, nullptr);
        }
        // NVIDIA: intentionally never destroyed (process lifetime).
    });
}

} // namespace

const CreateRecord& createRecord(const IDevice& device) {
    return static_cast<const VulkanDevice&>(device).created();
}

uint32_t fsrWarningCount(const IDevice& device) {
    return static_cast<const VulkanDevice&>(device).fsrWarnings();
}

std::string vkResultString(VkResult r) {
    switch (r) {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_NOT_READY: return "VK_NOT_READY";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
    case VK_ERROR_VALIDATION_FAILED_EXT: return "VK_ERROR_VALIDATION_FAILED_EXT";
    default: return std::format("VkResult({})", static_cast<int>(r));
    }
}

Error VulkanDevice::vkError(const char* what, VkResult r) {
    if (r == VK_ERROR_DEVICE_LOST) {
        deviceLost_ = true;
        return Error{kExitDeviceLost, std::format("vulkan: {} failed: VK_ERROR_DEVICE_LOST", what)};
    }
    if (r == VK_ERROR_VALIDATION_FAILED_EXT || validationErrors_.load() > 0) {
        Error e = validationError();
        e.message = std::format("vulkan: {} failed ({}); {}", what, vkResultString(r), e.message);
        return e;
    }
    return Error{kExitDeviceLost, std::format("vulkan: {} failed: {}", what, vkResultString(r))};
}

Result<std::unique_ptr<IDevice>> VulkanDevice::create(const DeviceDesc& desc) {
    std::unique_ptr<VulkanDevice> dev(new VulkanDevice());
    if (auto r = dev->init(desc); !r) {
        return std::unexpected(r.error());
    }
    return std::unique_ptr<IDevice>(std::move(dev));
}

Result<void> VulkanDevice::createInstance(const DeviceDesc& desc) {
    uint32_t loaderVersion = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion) {
        vkEnumerateInstanceVersion(&loaderVersion);
    }
    if (loaderVersion < VK_API_VERSION_1_1) {
        return std::unexpected(Error{kExitNoBackend, "vulkan: loader supports Vulkan " + versionString(loaderVersion) +
                                                         ", need 1.1 or newer"});
    }
    std::vector<const char*> layers;
    std::vector<const char*> extensions;
    validation_ = desc.validation;
    if (validation_) {
        uint32_t n = 0;
        vkEnumerateInstanceLayerProperties(&n, nullptr);
        std::vector<VkLayerProperties> props(n);
        vkEnumerateInstanceLayerProperties(&n, props.data());
        const bool found = std::any_of(props.begin(), props.end(), [](const VkLayerProperties& p) {
            return std::strcmp(p.layerName, kValidationLayer) == 0;
        });
        if (!found) {
            return std::unexpected(
                Error{kExitValidation, std::string("validation layer not available: ") + kValidationLayer});
        }
        layers.push_back(kValidationLayer);
        uint32_t en = 0;
        vkEnumerateInstanceExtensionProperties(kValidationLayer, &en, nullptr);
        std::vector<VkExtensionProperties> layerExts(en);
        vkEnumerateInstanceExtensionProperties(kValidationLayer, &en, layerExts.data());
        uint32_t gn = 0;
        vkEnumerateInstanceExtensionProperties(nullptr, &gn, nullptr);
        std::vector<VkExtensionProperties> exts(gn);
        vkEnumerateInstanceExtensionProperties(nullptr, &gn, exts.data());
        if (!hasExtension(exts, VK_EXT_DEBUG_UTILS_EXTENSION_NAME) &&
            !hasExtension(layerExts, VK_EXT_DEBUG_UTILS_EXTENSION_NAME)) {
            return std::unexpected(Error{kExitValidation, "validation layer not available: " +
                                                              std::string(VK_EXT_DEBUG_UTILS_EXTENSION_NAME)});
        }
        if (!hasExtension(layerExts, VK_EXT_LAYER_SETTINGS_EXTENSION_NAME)) {
            return std::unexpected(Error{kExitValidation, std::string("validation layer not available: ") +
                                                              kValidationLayer + " without " +
                                                              VK_EXT_LAYER_SETTINGS_EXTENSION_NAME +
                                                              " (synchronization validation)"});
        }
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        extensions.push_back(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME);
    }
    // Window surfaces (plan F2 Task 6): enabled when the loader has them; createSwapchain fails without.
    {
        uint32_t gn = 0;
        vkEnumerateInstanceExtensionProperties(nullptr, &gn, nullptr);
        std::vector<VkExtensionProperties> exts(gn);
        vkEnumerateInstanceExtensionProperties(nullptr, &gn, exts.data());
        surfaceSupport_ = querySurfaceSupport(exts);
        appendSurfaceExtensions(surfaceSupport_, extensions);
    }

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "eng";
    app.pEngineName = "eng";
    app.apiVersion = versionCap_; // with a cap the validation layer reports every use of something newer

    // Synchronization validation (plan F2 Global Constraints) through VK_EXT_layer_settings.
    const VkBool32 on = VK_TRUE;
    const VkLayerSettingEXT settings[] = {
        {kValidationLayer, "validate_sync", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on},
        {kValidationLayer, "validate_core", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on},
    };
    VkLayerSettingsCreateInfoEXT layerSettings{VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT};
    layerSettings.settingCount = static_cast<uint32_t>(std::size(settings));
    layerSettings.pSettings = settings;
    // Messages during vkCreateInstance / vkDestroyInstance go through this chained messenger too.
    VkDebugUtilsMessengerCreateInfoEXT messenger = messengerCreateInfo(this);
    messenger.pNext = &layerSettings;

    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    ci.enabledLayerCount = static_cast<uint32_t>(layers.size());
    ci.ppEnabledLayerNames = layers.data();
    ci.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    ci.ppEnabledExtensionNames = extensions.data();
    if (validation_) {
        ci.pNext = &messenger;
    }
    created_.layers.assign(layers.begin(), layers.end());
    const VkResult r = createInstanceWithNeeds(ci); // VkForeign.cpp
    if (r == VK_ERROR_INCOMPATIBLE_DRIVER || r == VK_ERROR_INITIALIZATION_FAILED) {
        return std::unexpected(Error{kExitNoBackend, "vulkan: vkCreateInstance failed: " + vkResultString(r)});
    }
    if (r != VK_SUCCESS) {
        return std::unexpected(vkError("vkCreateInstance", r));
    }
    volkLoadInstanceOnly(instance_);
    if (validation_) {
        VkDebugUtilsMessengerCreateInfoEXT mci = messengerCreateInfo(this);
        if (const VkResult mr = vkCreateDebugUtilsMessengerEXT(instance_, &mci, nullptr, &messenger_); mr != VK_SUCCESS) {
            return std::unexpected(vkError("vkCreateDebugUtilsMessengerEXT", mr));
        }
    }
    return {};
}

Result<void> VulkanDevice::pickPhysicalDevice(const DeviceDesc& desc) {
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance_, &n, nullptr);
    std::vector<VkPhysicalDevice> devices(n);
    vkEnumeratePhysicalDevices(instance_, &n, devices.data());
    if (devices.empty()) {
        return std::unexpected(Error{kExitNoBackend, "vulkan: no physical device"});
    }
    if (desc.adapterIndex >= static_cast<int>(devices.size())) {
        return std::unexpected(Error{kExitUsage, std::format("vulkan: --adapter {} out of range ({} device(s))",
                                                             desc.adapterIndex, devices.size())});
    }

    struct Candidate {
        VkPhysicalDevice device;
        VkPhysicalDeviceProperties props;
        uint32_t queueFamily;
        RenderingPath path;
        std::string missing; // empty = usable
    };
    auto evaluate = [this](VkPhysicalDevice pd) {
        Candidate c{pd, {}, UINT32_MAX, RenderingPath::Dynamic, {}};
        vkGetPhysicalDeviceProperties(pd, &c.props);
        if (versionCap_ < VK_API_VERSION_1_3) {
            c.props.apiVersion = std::min(c.props.apiVersion, versionCap_);
        }
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> qf(qn);
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf.data());
        for (uint32_t i = 0; i < qn; ++i) {
            if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
                c.queueFamily = i;
                break;
            }
        }
        // Required features (VkFeatureCheck.h; Review Focus 4: a device without one exits 3, feature named).
        PhysicalDeviceSupport s;
        s.graphicsQueue = c.queueFamily != UINT32_MAX;
        s.apiMajor = VK_API_VERSION_MAJOR(c.props.apiVersion);
        s.apiMinor = VK_API_VERSION_MINOR(c.props.apiVersion);
        s.apiPatch = VK_API_VERSION_PATCH(c.props.apiVersion);
        if (c.props.apiVersion >= VK_API_VERSION_1_3) {
            VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
            VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            f2.pNext = &f13;
            vkGetPhysicalDeviceFeatures2(pd, &f2);
            s.dynamicRenderingFeature = f13.dynamicRendering == VK_TRUE;
        } else {
            uint32_t en = 0;
            vkEnumerateDeviceExtensionProperties(pd, nullptr, &en, nullptr);
            std::vector<VkExtensionProperties> exts(en);
            vkEnumerateDeviceExtensionProperties(pd, nullptr, &en, exts.data());
            s.khrDynamicRenderingExtension = hasExtension(exts, VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME);
        }
        c.missing = missingRequiredFeature(s);
        c.path = vk::renderingPath(s);
        return c;
    };

    std::vector<Candidate> cands;
    for (VkPhysicalDevice pd : devices) {
        cands.push_back(evaluate(pd));
    }
    const Candidate* chosen = nullptr;
    if (desc.adapterIndex >= 0) {
        chosen = &cands[static_cast<size_t>(desc.adapterIndex)];
    } else {
        for (const Candidate& c : cands) {
            if (c.missing.empty() && c.props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
                chosen = &c;
                break;
            }
        }
        if (!chosen) {
            for (const Candidate& c : cands) {
                if (c.missing.empty()) {
                    chosen = &c;
                    break;
                }
            }
        }
        if (!chosen) {
            chosen = &cands[0];
        }
    }
    if (!chosen->missing.empty()) {
        return std::unexpected(missingFeatureError(chosen->props.deviceName, chosen->missing));
    }
    physical_ = chosen->device;
    queueFamily_ = chosen->queueFamily;
    renderingPath_ = chosen->path;
    khrDynamicRendering_ = chosen->path == RenderingPath::Dynamic && chosen->props.apiVersion < VK_API_VERSION_1_3;
    apiVersion_ = std::min<uint32_t>(chosen->props.apiVersion, VK_API_VERSION_1_3);
    caps_.backend = Backend::Vulkan;
    caps_.tier = 2;
    caps_.apiVersion = versionString(chosen->props.apiVersion);
    caps_.adapterName = chosen->props.deviceName;
    caps_.vendorId = chosen->props.vendorID;
    caps_.software = chosen->props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
    maxSamplerLodBias_ = chosen->props.limits.maxSamplerLodBias;
    minUniformOffsetAlignment_ = std::max<VkDeviceSize>(chosen->props.limits.minUniformBufferOffsetAlignment, 1);
    queryCaps(chosen->props);
    return {};
}

// Plan F2 Task 7: what the physical device SUPPORTS. The RHI enables dynamicRendering and (plan F3 Task 3) the
// texture compression features the device has (createLogicalDevice).
void VulkanDevice::queryCaps(const VkPhysicalDeviceProperties& props) {
    const VkPhysicalDeviceLimits& l = props.limits;
    caps_.maxTexture2D = l.maxImageDimension2D;
    caps_.maxCubeSize = l.maxImageDimensionCube;
    caps_.maxColorAttachments = l.maxColorAttachments;
    caps_.maxVertexAttributes = l.maxVertexInputAttributes;
    caps_.maxUniformBufferBytes = l.maxUniformBufferRange;
    caps_.maxBindingsPerStage.cbuffer = l.maxPerStageDescriptorUniformBuffers;
    caps_.maxBindingsPerStage.texture = l.maxPerStageDescriptorSampledImages;
    caps_.maxBindingsPerStage.sampler = l.maxPerStageDescriptorSamplers;
    caps_.maxBindingsPerStage.storage = l.maxPerStageDescriptorStorageBuffers;
    // computeShaders: the RHI's queue family (the first with VK_QUEUE_GRAPHICS_BIT) has VK_QUEUE_COMPUTE_BIT
    // (plan F3 Task 1; set below with the queue family query) and runs groups of 256, the size of the engine's compute
    // shaders (plan F11 Task 5: Vulkan guarantees 128). Storage buffers are core; read-only storage in
    // the vertex stage needs no feature.
    caps_.storageBuffers = true;
    caps_.vertexStorageBuffers = true;

    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES}; // stays 0 on 1.1
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    f2.pNext = props.apiVersion >= VK_API_VERSION_1_2 ? &f12 : nullptr;
    vkGetPhysicalDeviceFeatures2(physical_, &f2);
    const VkPhysicalDeviceFeatures& f = f2.features;
    // Plan F6 Task 2: anisotropic filtering needs the samplerAnisotropy feature (createLogicalDevice enables it).
    caps_.maxSamplerAnisotropy =
        f.samplerAnisotropy == VK_TRUE ? std::max(1u, static_cast<uint32_t>(l.maxSamplerAnisotropy)) : 1u;

    caps_.formatSupport.clear();
    for (const Format fmt : allFormats()) {
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(physical_, toVkFormat(fmt), &fp);
        const VkFormatFeatureFlags o = fp.optimalTilingFeatures;
        FormatCaps c;
        c.sample = (o & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
        c.filter = c.sample && (o & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT);
        c.render = (o & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) != 0;
        c.blend = (o & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT) != 0;
        c.depth = (o & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0;
        c.vertex = (fp.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) != 0;
        // Plan F6 Task 7 (generateMips): a linear vkCmdBlitImage chain of a colour attachment.
        constexpr VkFormatFeatureFlags kMipGen = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT |
                                                 VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
                                                 VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
        c.mipGen = (o & kMipGen) == kMipGen;
        caps_.formatSupport.emplace_back(fmt, c);
    }
    // textureCompressionBC covers BC1..BC7.
    caps_.bc = f.textureCompressionBC == VK_TRUE;
    caps_.bc6h7 = f.textureCompressionBC == VK_TRUE;
    caps_.etc2 = f.textureCompressionETC2 == VK_TRUE;
    caps_.astc = f.textureCompressionASTC_LDR == VK_TRUE;
    caps_.msaaSampleCounts = l.framebufferColorSampleCounts & l.framebufferDepthSampleCounts; // bit n = 2^n samples
    caps_.float16 = f12.shaderFloat16 == VK_TRUE;
    caps_.bindless = f12.descriptorIndexing == VK_TRUE && f12.runtimeDescriptorArray == VK_TRUE &&
                     f12.descriptorBindingPartiallyBound == VK_TRUE &&
                     f12.shaderSampledImageArrayNonUniformIndexing == VK_TRUE;

    VkPhysicalDeviceSubgroupProperties sg{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &sg;
    vkGetPhysicalDeviceProperties2(physical_, &p2);
    const VkSubgroupFeatureFlags ops =
        VK_SUBGROUP_FEATURE_BASIC_BIT | VK_SUBGROUP_FEATURE_BALLOT_BIT | VK_SUBGROUP_FEATURE_ARITHMETIC_BIT;
    const VkShaderStageFlags stages = VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
    caps_.waveOps = (sg.supportedOperations & ops) == ops && (sg.supportedStages & stages) == stages;

    uint32_t en = 0;
    vkEnumerateDeviceExtensionProperties(physical_, nullptr, &en, nullptr);
    std::vector<VkExtensionProperties> exts(en);
    vkEnumerateDeviceExtensionProperties(physical_, nullptr, &en, exts.data());
    caps_.rayTracing = hasExtension(exts, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
                       (hasExtension(exts, VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME) ||
                        hasExtension(exts, VK_KHR_RAY_QUERY_EXTENSION_NAME));

    uint32_t qn = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &qn, nullptr);
    std::vector<VkQueueFamilyProperties> qf(qn);
    vkGetPhysicalDeviceQueueFamilyProperties(physical_, &qn, qf.data());
    const uint32_t timestampBits = queueFamily_ < qn ? qf[queueFamily_].timestampValidBits : 0;
    caps_.timestampQueries = l.timestampPeriod > 0.0f && timestampBits > 0;
    timestampPeriodNs_ = l.timestampPeriod;
    timestampMask_ = timestampBits >= 64 ? UINT64_MAX : (1ull << timestampBits) - 1;
    caps_.computeShaders = queueFamily_ < qn && (qf[queueFamily_].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0 &&
                           l.maxComputeWorkGroupInvocations >= 256 && l.maxComputeWorkGroupSize[0] >= 256;
    caps_.maxStorageBuffers = uniformStorageLimits(caps_);
}

Result<void> VulkanDevice::createLogicalDevice() {
    const float priority = 1.0f;
    VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = queueFamily_;
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;

    std::vector<const char*> exts;
    std::vector<VkExtensionProperties> avail;
    {
        uint32_t en = 0;
        vkEnumerateDeviceExtensionProperties(physical_, nullptr, &en, nullptr);
        avail.resize(en);
        vkEnumerateDeviceExtensionProperties(physical_, nullptr, &en, avail.data());
        swapchainExtension_ = surfaceSupport_.any() && hasExtension(avail, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        if (swapchainExtension_) {
            exts.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        }
        // Plan F3 Task 4: VK_KHR_maintenance5 lets a point-list pipeline's vertex shader leave PointSize unwritten
        // (size 1.0, as D3D11 and glTF POINTS); the PBR shader does not write it (VUID ...-topology-08773 otherwise).
        // The extension needs dynamic rendering. Without it a point list gets a module with the write (SpirvPointSize.h).
        if (renderingPath_ == RenderingPath::Dynamic && hasExtension(avail, VK_KHR_MAINTENANCE_5_EXTENSION_NAME)) {
            VkPhysicalDeviceMaintenance5FeaturesKHR m5{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR};
            VkPhysicalDeviceFeatures2 q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            q.pNext = &m5;
            vkGetPhysicalDeviceFeatures2(physical_, &q);
            maintenance5_ = m5.maintenance5 == VK_TRUE;
            if (maintenance5_) {
                exts.push_back(VK_KHR_MAINTENANCE_5_EXTENSION_NAME);
            }
        }
    }
    VkPhysicalDeviceMaintenance5FeaturesKHR m5f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR};
    m5f.maintenance5 = VK_TRUE;
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceDynamicRenderingFeaturesKHR fdr{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES_KHR};
    VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    if (renderingPath_ == RenderingPath::RenderPass) {
        // Nothing newer than 1.1 is enabled.
    } else if (khrDynamicRendering_) {
        exts.push_back(VK_KHR_DYNAMIC_RENDERING_EXTENSION_NAME);
        fdr.dynamicRendering = VK_TRUE;
        f2.pNext = &fdr;
        fdr.pNext = maintenance5_ ? &m5f : nullptr;
    } else {
        f13.dynamicRendering = VK_TRUE;
        f2.pNext = &f13;
        f13.pNext = maintenance5_ ? &m5f : nullptr;
    }
    // Plan F3 Task 3: block-compressed textures (KHR_texture_basisu transcode targets) need these core features
    // enabled; each is enabled exactly when the device supports it (DeviceCaps bc / bc6h7 / etc2 / astc).
    f2.features.textureCompressionBC = caps_.bc ? VK_TRUE : VK_FALSE;
    f2.features.textureCompressionETC2 = caps_.etc2 ? VK_TRUE : VK_FALSE;
    f2.features.textureCompressionASTC_LDR = caps_.astc ? VK_TRUE : VK_FALSE;
    f2.features.samplerAnisotropy = caps_.maxSamplerAnisotropy > 1 ? VK_TRUE : VK_FALSE; // plan F6 Task 2
    VkDeviceCreateInfo ci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    ci.pNext = &f2;
    ci.queueCreateInfoCount = 1;
    ci.pQueueCreateInfos = &qci;
    ci.enabledExtensionCount = static_cast<uint32_t>(exts.size());
    ci.ppEnabledExtensionNames = exts.data();
    if (const VkResult r = createDeviceWithNeeds(ci, avail); r != VK_SUCCESS) { // VkForeign.cpp
        if (r == VK_ERROR_FEATURE_NOT_PRESENT || r == VK_ERROR_EXTENSION_NOT_PRESENT) {
            return std::unexpected(Error{kExitNoBackend, "vulkan: vkCreateDevice failed: " + vkResultString(r)});
        }
        return std::unexpected(vkError("vkCreateDevice", r));
    }
    volkLoadDevice(device_);
    // Without validation the extension is not enabled. A loader can give the function all the same: Android 10's emulator does, and
    // ends the process when it is called.
    if (!validation_ || namesBreakTheDriver()) {
        vkSetDebugUtilsObjectNameEXT = nullptr;
    }
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);
    if (renderingPath_ == RenderingPath::Dynamic) {
        cmdBeginRendering = khrDynamicRendering_ ? vkCmdBeginRenderingKHR : vkCmdBeginRendering;
        cmdEndRendering = khrDynamicRendering_ ? vkCmdEndRenderingKHR : vkCmdEndRendering;
    }

    VmaVulkanFunctions fns{};
    fns.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    fns.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo aci{};
    aci.vulkanApiVersion = apiVersion_;
    aci.physicalDevice = physical_;
    aci.device = device_;
    aci.instance = instance_;
    aci.pVulkanFunctions = &fns;
    if (const VkResult r = vmaCreateAllocator(&aci, &allocator_); r != VK_SUCCESS) {
        return std::unexpected(vkError("vmaCreateAllocator", r));
    }

    for (Frame& f : frames_) {
        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pci.queueFamilyIndex = queueFamily_;
        if (const VkResult r = vkCreateCommandPool(device_, &pci, nullptr, &f.pool); r != VK_SUCCESS) {
            return std::unexpected(vkError("vkCreateCommandPool", r));
        }
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = f.pool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        if (const VkResult r = vkAllocateCommandBuffers(device_, &ai, &f.cmd); r != VK_SUCCESS) {
            return std::unexpected(vkError("vkAllocateCommandBuffers", r));
        }
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (const VkResult r = vkCreateFence(device_, &fci, nullptr, &f.fence); r != VK_SUCCESS) {
            return std::unexpected(vkError("vkCreateFence", r));
        }
    }
    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pci.queueFamilyIndex = queueFamily_;
    if (const VkResult r = vkCreateCommandPool(device_, &pci, nullptr, &transferPool_); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkCreateCommandPool", r));
    }
    VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    if (const VkResult r = vkCreateFence(device_, &fci, nullptr, &transferFence_); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkCreateFence", r));
    }
    if (caps_.timestampQueries) {
        VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qpi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qpi.queryCount = 2 * kFramesInFlight;
        if (const VkResult r = vkCreateQueryPool(device_, &qpi, nullptr, &timestampPool_); r != VK_SUCCESS) {
            return std::unexpected(vkError("vkCreateQueryPool (timestamps)", r));
        }
    }
    cmdList_ = std::make_unique<VulkanCommandList>(*this);
    return {};
}

Result<void> VulkanDevice::init(const DeviceDesc& desc) {
    if (desc.warp) {
        return std::unexpected(Error{kExitUsage, "vulkan: --warp is a D3D11 option"});
    }
    if (desc.vulkanVersionCap != 0) {
        if (desc.vulkanVersionCap < 11 || desc.vulkanVersionCap > 13) {
            return std::unexpected(Error{kExitUsage, "vulkan: the version cap must be 11, 12 or 13 (0 = none)"});
        }
        versionCap_ = VK_MAKE_API_VERSION(0, 1, uint32_t(desc.vulkanVersionCap) - 10, 0);
    }
    if (const VkResult r = volkInitialize(); r != VK_SUCCESS) {
        return std::unexpected(Error{kExitNoBackend, "vulkan: Vulkan loader not found (" + vkResultString(r) + ")"});
    }
    keepIcdLoaded();
    takeNeeds(desc);
    if (auto r = createInstance(desc); !r) {
        return r;
    }
    if (auto r = pickPhysicalDevice(desc); !r) {
        return r;
    }
    if (auto r = createLogicalDevice(); !r) {
        return r;
    }
    if (validationErrors_.load() > 0) {
        return std::unexpected(validationError());
    }
    ENG_LOG_INFO("vulkan: {} (API {}{}){}", caps_.adapterName, caps_.apiVersion,
                 renderingPath_ == RenderingPath::RenderPass ? ", render passes" : "",
                 validation_ ? ", VK_LAYER_KHRONOS_validation + sync validation" : "");
    return {};
}

VulkanDevice::~VulkanDevice() {
    if (device_) {
        vkDeviceWaitIdle(device_);
        swapchains_.clear([&](Swapchain& sc) { destroySwapchain(sc); });
        runDeferred(true);
        bindGroups_.clear([](BindGroup&) {});
        samplers_.clear([&](Sampler& s) { vkDestroySampler(device_, s.sampler, nullptr); });
        pipelines_.clear([&](Pipeline& p) {
            vkDestroyPipeline(device_, p.pipeline, nullptr);
            vkDestroyPipelineLayout(device_, p.layout, nullptr);
            for (VkDescriptorSetLayout l : p.setLayouts) {
                vkDestroyDescriptorSetLayout(device_, l, nullptr);
            }
        });
        shaders_.clear([&](Shader& s) { vkDestroyShaderModule(device_, s.module, nullptr); });
        textures_.clear([&](Texture& t) {
            destroyViews(t);
            if (!t.swapchainImage) {
                vmaDestroyImage(allocator_, t.image, t.allocation);
            }
        });
        buffers_.clear([&](Buffer& b) { destroyBufferObjects(b); });
        for (Frame& f : frames_) {
            vkDestroyFence(device_, f.fence, nullptr);
            vkDestroyCommandPool(device_, f.pool, nullptr);
            for (VkDescriptorPool dp : f.descriptorPools) {
                vkDestroyDescriptorPool(device_, dp, nullptr);
            }
        }
        renderPasses_.clear(device_);
        vkDestroyQueryPool(device_, timestampPool_, nullptr);
        vkDestroyFence(device_, transferFence_, nullptr);
        vkDestroyCommandPool(device_, transferPool_, nullptr);
        if (allocator_) {
            vmaDestroyAllocator(allocator_);
        }
        vkDestroyDevice(device_, nullptr);
    }
    if (messenger_) {
        vkDestroyDebugUtilsMessengerEXT(instance_, messenger_, nullptr);
    }
    if (instance_) {
        vkDestroyInstance(instance_, nullptr);
    }
}

NativeHandles VulkanDevice::nativeHandles() const {
    NativeHandles h;
    h.backend = Backend::Vulkan;
    h.vkInstance = instance_;
    h.vkPhysicalDevice = physical_;
    h.vkDevice = device_;
    h.vkQueue = queue_;
    h.vkQueueFamily = queueFamily_;
    return h;
}

// --- frames -----------------------------------------------------------------------------------------

Result<void> VulkanDevice::waitFrame(uint32_t index) {
    Frame& f = frames_[index];
    if (f.serial == 0) {
        return {};
    }
    if (const VkResult r = vkWaitForFences(device_, 1, &f.fence, VK_TRUE, UINT64_MAX); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkWaitForFences", r));
    }
    vkResetFences(device_, 1, &f.fence);
    completedSerial_ = std::max(completedSerial_, f.serial);
    f.serial = 0;
    uint64_t ticks[2] = {};
    if (timestampPool_ && vkGetQueryPoolResults(device_, timestampPool_, 2 * index, 2, sizeof(ticks), ticks, sizeof(ticks[0]),
                                                VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
        gpuFrameMs_ = double((ticks[1] - ticks[0]) & timestampMask_) * timestampPeriodNs_ / 1e6;
    }
    return {};
}

ICommandList& VulkanDevice::beginFrame() {
    ENG_ASSERT_MSG(!recording_, "beginFrame while a frame is open");
    Frame& f = frames_[frameIndex_];
    if (auto r = waitFrame(frameIndex_); !r) {
        ENG_LOG_ERROR("{}", r.error().message);
    }
    runDeferred(false);
    vkResetCommandPool(device_, f.pool, 0);
    // The GPU is done with this frame slot: its descriptor sets and transient ring are free again.
    for (VkDescriptorPool dp : f.descriptorPools) {
        vkResetDescriptorPool(device_, dp, 0);
    }
    f.descriptorPoolInUse = 0;
    f.ringUsed = 0;
    ++frameEpoch_;
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(f.cmd, &bi);
    if (timestampPool_) {
        vkCmdResetQueryPool(f.cmd, timestampPool_, 2 * frameIndex_, 2);
        vkCmdWriteTimestamp(f.cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timestampPool_, 2 * frameIndex_);
    }
    cmdList_->begin(f.cmd);
    recording_ = true;
    return *cmdList_;
}

Result<void> VulkanDevice::submitAndWait() {
    if (deviceLost_) {
        return std::unexpected(Error{kExitDeviceLost, "vulkan: device lost"});
    }
    if (recording_) {
        if (auto r = submitFrame(VK_NULL_HANDLE); !r) {
            return r;
        }
    }
    for (uint32_t i = 0; i < kFramesInFlight; ++i) { // oldest first, so gpuFrameMs() is the newest frame's
        if (auto r = waitFrame((frameIndex_ + i) % kFramesInFlight); !r) {
            return r;
        }
    }
    runDeferred(false);
    return frameStatus();
}

Result<void> VulkanDevice::frameStatus() {
    const std::optional<Error> samples = cmdList_->samples_.take();
    if (validationErrors_.load() > 0) {
        return std::unexpected(validationError());
    }
    if (samples) {
        return std::unexpected(*samples);
    }
    return {};
}

Result<void> VulkanDevice::submitFrame(VkSemaphore signal) {
    Frame& f = frames_[frameIndex_];
    recording_ = false;
    ++frameEpoch_; // descriptor sets cached during this frame are not reused by a later one
    if (f.ringUsed > 0) {
        if (Buffer* ring = buffers_.tryGet(f.ring.id)) {
            vmaFlushAllocation(allocator_, ring->allocation, 0, f.ringUsed);
        }
    }
    if (timestampPool_) {
        vkCmdWriteTimestamp(f.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestampPool_, 2 * frameIndex_ + 1);
    }
    if (const VkResult r = vkEndCommandBuffer(f.cmd); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkEndCommandBuffer", r));
    }
    // Acquired swapchain images: the first submit after the acquire waits on its semaphore before the
    // colour-attachment stage (the image's layout transition is ordered after it, VulkanCommandList::barrier).
    std::vector<VkSemaphore> waits;
    std::vector<VkPipelineStageFlags> waitStages;
    swapchains_.forEach([&](Swapchain& sc) {
        if (sc.pendingWait) {
            waits.push_back(sc.pendingWait);
            waitStages.push_back(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
            sc.pendingWait = VK_NULL_HANDLE;
        }
    });
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.waitSemaphoreCount = static_cast<uint32_t>(waits.size());
    si.pWaitSemaphores = waits.data();
    si.pWaitDstStageMask = waitStages.data();
    si.commandBufferCount = 1;
    si.pCommandBuffers = &f.cmd;
    si.signalSemaphoreCount = signal ? 1u : 0u;
    si.pSignalSemaphores = &signal;
    if (const VkResult r = vkQueueSubmit(queue_, 1, &si, f.fence); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkQueueSubmit", r));
    }
    f.serial = nextSerial_++;
    frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
    return {};
}

void VulkanDevice::destroy(Handle h) {
    // The object leaves its pool now (the handle is stale at once) and is destroyed when every
    // submission that could reference it has finished.
    const uint64_t serial = recording_ ? nextSerial_ : nextSerial_ - 1;
    std::function<void()> fn;
    switch (h.type) {
    case HandleType::Buffer:
        if (auto b = buffers_.remove(h.id)) {
            fn = [this, b = std::move(*b)] { destroyBufferObjects(b); };
        }
        break;
    case HandleType::Texture:
        if (auto t = textures_.remove(h.id)) {
            ENG_ASSERT_MSG(!t->swapchainImage, "destroy of a swapchain image (destroy the swapchain instead)");
            fn = [this, t = *t] {
                destroyViews(t);
                if (!t.swapchainImage) {
                    vmaDestroyImage(allocator_, t.image, t.allocation);
                }
            };
        }
        break;
    case HandleType::Shader:
        if (auto s = shaders_.remove(h.id)) {
            fn = [this, m = s->module] { vkDestroyShaderModule(device_, m, nullptr); };
        }
        break;
    case HandleType::Pipeline:
        if (auto p = pipelines_.remove(h.id)) {
            fn = [this, p = std::move(*p)] {
                vkDestroyPipeline(device_, p.pipeline, nullptr);
                vkDestroyPipelineLayout(device_, p.layout, nullptr);
                for (VkDescriptorSetLayout l : p.setLayouts) {
                    vkDestroyDescriptorSetLayout(device_, l, nullptr);
                }
            };
        }
        break;
    case HandleType::Sampler:
        if (auto s = samplers_.remove(h.id)) {
            fn = [this, sm = s->sampler] { vkDestroySampler(device_, sm, nullptr); };
        }
        break;
    case HandleType::BindGroup:
        // No Vulkan object of its own: its descriptor sets live in the frame pools (reset per frame).
        bindGroups_.remove(h.id);
        break;
    case HandleType::Swapchain:
        if (auto sc = swapchains_.remove(h.id)) {
            vkDeviceWaitIdle(device_); // rare (the window goes away): simplest correct teardown
            destroySwapchain(*sc);
        }
        break;
    default: ENG_ASSERT_MSG(false, "destroy: handle type not supported by the Vulkan backend yet"); break;
    }
    if (fn) {
        deferred_.emplace_back(serial, std::move(fn));
    }
}

void VulkanDevice::runDeferred(bool all) {
    do {
        const auto it = std::stable_partition(deferred_.begin(), deferred_.end(),
                                              [&](const auto& d) { return !all && d.first > completedSerial_; });
        // Out of the list first: a release of foreign code may destroy objects and defer again.
        std::vector<std::pair<uint64_t, std::function<void()>>> due(std::make_move_iterator(it),
                                                                    std::make_move_iterator(deferred_.end()));
        deferred_.erase(it, deferred_.end());
        for (auto& d : due) {
            d.second();
        }
    } while (all && !deferred_.empty());
}

// --- not yet (later plan tasks) ---------------------------------------------------------------------


// --- one-shot submissions (staging uploads) ----------------------------------------------------------

Result<void> VulkanDevice::immediateSubmit(const std::function<void(VkCommandBuffer)>& record) {
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = transferPool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (const VkResult r = vkAllocateCommandBuffers(device_, &ai, &cmd); r != VK_SUCCESS) {
        return std::unexpected(vkError("vkAllocateCommandBuffers (upload)", r));
    }
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    record(cmd);
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VkResult r = vkQueueSubmit(queue_, 1, &si, transferFence_);
    if (r == VK_SUCCESS) {
        r = vkWaitForFences(device_, 1, &transferFence_, VK_TRUE, UINT64_MAX);
    }
    vkResetFences(device_, 1, &transferFence_);
    vkFreeCommandBuffers(device_, transferPool_, 1, &cmd);
    if (r != VK_SUCCESS) {
        return std::unexpected(vkError("upload submit", r));
    }
    return {};
}

// --- readback ---------------------------------------------------------------------------------------

Result<Image> VulkanDevice::readback(TextureHandle handle) {
    if (recording_) {
        return std::unexpected(Error{kExitUsage, "vulkan: readback during an open frame (call submitAndWait first)"});
    }
    Texture* t = textures_.get(handle.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "vulkan: readback of an invalid texture handle"});
    }
    if (t->desc.sampleCount != 1) {
        return std::unexpected(multisampleReadback("vulkan"));
    }
    const Format fmt = t->desc.format;
    if (fmt != Format::RGBA8_UNORM && fmt != Format::RGBA8_SRGB && fmt != Format::BGRA8_UNORM &&
        fmt != Format::BGRA8_SRGB) {
        return std::unexpected(Error{kExitUsage, std::string("vulkan: readback of ") + toString(fmt) + " not supported"});
    }
    if (t->state == ResourceState::Undefined) {
        return std::unexpected(Error{kExitUsage, "vulkan: readback of a texture that was never written (state Undefined)"});
    }
    if (!any(t->desc.usage, TextureUsage::CopySrc)) {
        return std::unexpected(Error{kExitUsage, "vulkan: readback needs TextureUsage::CopySrc"});
    }
    const uint32_t w = t->desc.width, h = t->desc.height;
    const VkDeviceSize size = VkDeviceSize(w) * h * 4u;

    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo aci{};
    aci.usage = VMA_MEMORY_USAGE_AUTO;
    aci.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation alloc = nullptr;
    VmaAllocationInfo info{};
    if (const VkResult r = vmaCreateBuffer(allocator_, &bci, &aci, &staging, &alloc, &info); r != VK_SUCCESS) {
        return std::unexpected(vkError("vmaCreateBuffer (readback)", r));
    }

    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = transferPool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(device_, &ai, &cmd);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);

    const bool depth = isDepthFormat(fmt);
    const StateInfo from = stateInfo(t->state, depth);
    const StateInfo copy = stateInfo(ResourceState::CopySrc, depth);
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = t->image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (t->state != ResourceState::CopySrc) {
        b.oldLayout = from.layout;
        b.newLayout = copy.layout;
        b.srcAccessMask = from.access;
        b.dstAccessMask = copy.access;
        vkCmdPipelineBarrier(cmd, from.stage, copy.stage, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {w, h, 1};
    vkCmdCopyImageToBuffer(cmd, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, staging, 1, &region);
    VkBufferMemoryBarrier hb{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
    hb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    hb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    hb.srcQueueFamilyIndex = hb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    hb.buffer = staging;
    hb.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &hb, 0,
                         nullptr);
    if (t->state != ResourceState::CopySrc) {
        // Back to the state the app's barriers expect.
        std::swap(b.oldLayout, b.newLayout);
        b.srcAccessMask = copy.access;
        b.dstAccessMask = from.access;
        vkCmdPipelineBarrier(cmd, copy.stage, from.stage, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VkResult r = vkQueueSubmit(queue_, 1, &si, transferFence_);
    if (r == VK_SUCCESS) {
        r = vkWaitForFences(device_, 1, &transferFence_, VK_TRUE, UINT64_MAX);
    }
    vkResetFences(device_, 1, &transferFence_);
    vkFreeCommandBuffers(device_, transferPool_, 1, &cmd);
    if (r != VK_SUCCESS) {
        vmaDestroyBuffer(allocator_, staging, alloc);
        return std::unexpected(vkError("readback submit", r));
    }
    vmaInvalidateAllocation(allocator_, alloc, 0, VK_WHOLE_SIZE);
    Image img;
    img.width = w;
    img.height = h;
    img.rgba8.resize(static_cast<size_t>(size));
    std::memcpy(img.rgba8.data(), info.pMappedData, img.rgba8.size());
    vmaDestroyBuffer(allocator_, staging, alloc);
    if (fmt == Format::BGRA8_UNORM || fmt == Format::BGRA8_SRGB) {
        for (size_t i = 0; i < img.rgba8.size(); i += 4) {
            std::swap(img.rgba8[i], img.rgba8[i + 2]);
        }
    }
    if (validationErrors_.load() > 0) {
        return std::unexpected(validationError());
    }
    return img;
}

Result<std::vector<std::byte>> VulkanDevice::readbackSubresource(TextureHandle handle, uint32_t mip, uint32_t layer) {
    if (recording_) {
        return std::unexpected(Error{kExitUsage, "vulkan: readbackSubresource during an open frame (call "
                                                 "submitAndWait first)"});
    }
    Texture* t = textures_.get(handle.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "vulkan: readbackSubresource of an invalid texture handle"});
    }
    const TextureDesc& d = t->desc;
    if (d.sampleCount != 1) {
        return std::unexpected(multisampleReadback("vulkan"));
    }
    if (mip >= d.mipLevels || layer >= d.arrayLayers) {
        return std::unexpected(Error{kExitUsage, std::format("vulkan: readbackSubresource mip {} layer {} out of range "
                                                             "({} mips, {} layers)",
                                                             mip, layer, d.mipLevels, d.arrayLayers)});
    }
    if (isCompressed(d.format) || isDepthFormat(d.format) || formatBytes(d.format) == 0) {
        return std::unexpected(Error{kExitUsage, std::string("vulkan: readbackSubresource of ") + toString(d.format) +
                                                     " not supported"});
    }
    if (t->state == ResourceState::Undefined) {
        return std::unexpected(Error{kExitUsage, "vulkan: readbackSubresource of a texture that was never written"});
    }
    if (!any(d.usage, TextureUsage::CopySrc)) {
        return std::unexpected(Error{kExitUsage, "vulkan: readbackSubresource needs TextureUsage::CopySrc"});
    }
    const uint32_t w = std::max(1u, d.width >> mip), h = std::max(1u, d.height >> mip);
    const VkDeviceSize size = VkDeviceSize(w) * h * formatBytes(d.format);
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = size;
    bci.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo aci{};
    aci.usage = VMA_MEMORY_USAGE_AUTO;
    aci.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation alloc = nullptr;
    VmaAllocationInfo info{};
    if (const VkResult r = vmaCreateBuffer(allocator_, &bci, &aci, &staging, &alloc, &info); r != VK_SUCCESS) {
        return std::unexpected(vkError("vmaCreateBuffer (subresource readback)", r));
    }
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = transferPool_;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    vkAllocateCommandBuffers(device_, &ai, &cmd);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    const StateInfo from = stateInfo(t->state, false);
    const StateInfo copy = stateInfo(ResourceState::CopySrc, false);
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = t->image;
    // The whole image: barrier() tracks one state per texture.
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    if (t->state != ResourceState::CopySrc) {
        b.oldLayout = from.layout;
        b.newLayout = copy.layout;
        b.srcAccessMask = from.access;
        b.dstAccessMask = copy.access;
        vkCmdPipelineBarrier(cmd, from.stage, copy.stage, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1};
    region.imageExtent = {w, h, 1};
    vkCmdCopyImageToBuffer(cmd, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, staging, 1, &region);
    VkBufferMemoryBarrier hb{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
    hb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    hb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    hb.srcQueueFamilyIndex = hb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    hb.buffer = staging;
    hb.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &hb, 0,
                         nullptr);
    if (t->state != ResourceState::CopySrc) {
        std::swap(b.oldLayout, b.newLayout);
        b.srcAccessMask = copy.access;
        b.dstAccessMask = from.access;
        vkCmdPipelineBarrier(cmd, copy.stage, from.stage, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    vkEndCommandBuffer(cmd);
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd;
    VkResult r = vkQueueSubmit(queue_, 1, &si, transferFence_);
    if (r == VK_SUCCESS) {
        r = vkWaitForFences(device_, 1, &transferFence_, VK_TRUE, UINT64_MAX);
    }
    vkResetFences(device_, 1, &transferFence_);
    vkFreeCommandBuffers(device_, transferPool_, 1, &cmd);
    if (r != VK_SUCCESS) {
        vmaDestroyBuffer(allocator_, staging, alloc);
        return std::unexpected(vkError("subresource readback submit", r));
    }
    vmaInvalidateAllocation(allocator_, alloc, 0, VK_WHOLE_SIZE);
    std::vector<std::byte> out(static_cast<size_t>(size));
    std::memcpy(out.data(), info.pMappedData, out.size());
    vmaDestroyBuffer(allocator_, staging, alloc);
    if (validationErrors_.load() > 0) {
        return std::unexpected(validationError());
    }
    return out;
}

} // namespace eng::rhi::vk
