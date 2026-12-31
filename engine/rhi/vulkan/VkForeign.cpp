// Foreign access of the Vulkan backend (plan F9 Task 2, Foreign.h) and the creation of the instance and the device with
// what foreign libraries need.
#include "VkCommon.h"
#include "VkNeeds.h"

#include "core/Log.h"

#include <algorithm>
#include <cstring>
#include <format>
#include <utility>

namespace eng::rhi::vk {

Result<ForeignTexture> VulkanForeign::texture(TextureHandle texture) {
    const Texture* t = dev_.textures_.tryGet(texture.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "vulkan: foreign access to an unknown texture"});
    }
    ForeignTexture f;
    f.vkImage = reinterpret_cast<uint64_t>(t->image);
    f.vkView = reinterpret_cast<uint64_t>(t->view);
    f.vkFormat = static_cast<uint32_t>(t->format);
    f.vkAspect = isDepthFormat(t->desc.format) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    f.width = t->desc.width;
    f.height = t->desc.height;
    f.storage = any(t->desc.usage, TextureUsage::Storage);
    return f;
}

Result<void> VulkanForeign::record(ICommandList& cmd, const std::function<Result<void>(const ForeignCommands&)>& record) {
    VulkanCommandList& list = *dev_.cmdList_;
    if (&cmd.target() != &list || !dev_.recording_ || list.inRenderPass_) {
        return std::unexpected(Error{kExitUsage, "vulkan: foreign commands need the open frame, outside a render pass"});
    }
    ForeignCommands c;
    c.vkCommandBuffer = list.cmd_;
    auto r = record(c);
    list.begin(list.cmd_);
    list.foreignRecorded_ = true;
    return r;
}

void VulkanForeign::defer(std::function<void()> release) {
    dev_.deferred_.emplace_back(dev_.recording_ ? dev_.nextSerial_ : dev_.nextSerial_ - 1, std::move(release));
}

std::string VulkanForeign::vulkanNeedsMissing(std::string_view name) const {
    for (const VulkanDevice::Need& n : dev_.needs_) {
        if (n.name == name) {
            return n.reason;
        }
    }
    return std::string(kVulkanNeedsNotRequested);
}

bool VulkanCommandList::drawWithoutPipeline() {
    if (foreignRecorded_) {
        dev_.reportValidation("draw without a pipeline (setPipeline first); draw skipped");
    }
    return foreignRecorded_;
}

void VulkanDevice::takeNeeds(const DeviceDesc& desc) {
    for (IVulkanNeeds* n : desc.vulkanNeeds) {
        needs_.push_back({n, std::string(n->name()), {}, true});
    }
}

bool VulkanDevice::addExtensions(Need& need, const char* kind, Result<std::vector<std::string>> asked,
                                 const std::vector<VkExtensionProperties>& available, std::vector<std::string>& into) {
    if (!asked) {
        need.reason = asked.error().message;
        return false;
    }
    for (const std::string& name : *asked) {
        const bool found = std::any_of(available.begin(), available.end(),
                                       [&](const VkExtensionProperties& e) { return name == e.extensionName; });
        if (!found && std::find(into.begin(), into.end(), name) == into.end()) {
            need.reason = std::format("vulkan: {} extension {} is not available", kind, name);
            return false;
        }
    }
    for (std::string& name : *asked) {
        if (std::find(into.begin(), into.end(), name) == into.end()) {
            into.push_back(std::move(name));
        }
    }
    return true;
}

VkResult VulkanDevice::createWithNeeds(const char* what, const std::function<VkResult()>& create,
                                       const std::function<void()>& destroy) {
    const auto active = [&] { return std::any_of(needs_.begin(), needs_.end(), [](const Need& n) { return n.active(); }); };
    // Empty = created without a validation message. The messages of a failed attempt count for the need, not the device.
    const auto attempt = [&]() -> std::string {
        const uint32_t messages = validationErrors_.load();
        const std::string first = std::exchange(firstMessage_, {});
        attempt_ = true;
        const VkResult r = create();
        attempt_ = false;
        std::string failure;
        if (r != VK_SUCCESS || validationErrors_.load() != messages) {
            failure = std::format("vulkan: {} failed: {}{}{}", what, vkResultString(r), firstMessage_.empty() ? "" : "; ",
                                  firstMessage_);
            if (r == VK_SUCCESS) {
                destroy();
            }
            validationErrors_.store(messages);
        }
        firstMessage_ = first;
        return failure;
    };
    if (!active()) {
        return create();
    }
    if (const std::string all = attempt(); all.empty()) {
        return VK_SUCCESS;
    } else if (std::count_if(needs_.begin(), needs_.end(), [](const Need& n) { return n.active(); }) == 1) {
        std::find_if(needs_.begin(), needs_.end(), [](const Need& n) { return n.active(); })->reason = all;
        return create();
    }
    // One more need at a time, so that the ones that fail are known.
    std::vector<Need*> open;
    for (Need& n : needs_) {
        if (n.active()) {
            n.use = false;
            open.push_back(&n);
        }
    }
    for (Need* n : open) {
        n->use = true;
        if (std::string failure = attempt(); !failure.empty()) {
            n->reason = std::move(failure);
        } else {
            destroy();
        }
    }
    return create();
}

VkResult VulkanDevice::createInstanceWithNeeds(VkInstanceCreateInfo& ci) {
    const std::vector<std::string> own(ci.ppEnabledExtensionNames, ci.ppEnabledExtensionNames + ci.enabledExtensionCount);
    uint32_t count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> available(count);
    vkEnumerateInstanceExtensionProperties(nullptr, &count, available.data());
    std::vector<const char*> names;
    return createWithNeeds(
        "vkCreateInstance",
        [&] {
            std::vector<std::string>& all = created_.instanceExtensions;
            all = own;
            for (Need& n : needs_) {
                if (n.active()) {
                    addExtensions(n, "instance", n.needs->instanceExtensions(), available, all);
                }
            }
            names.clear();
            for (const std::string& s : all) {
                names.push_back(s.c_str());
            }
            ci.enabledExtensionCount = static_cast<uint32_t>(names.size());
            ci.ppEnabledExtensionNames = names.data();
            instance_ = VK_NULL_HANDLE;
            return vkCreateInstance(&ci, nullptr, &instance_);
        },
        [&] {
            // The global functions only: volk loads the ones of the instance after this.
            const auto fn = reinterpret_cast<PFN_vkDestroyInstance>(vkGetInstanceProcAddr(instance_, "vkDestroyInstance"));
            fn(instance_, nullptr);
            instance_ = VK_NULL_HANDLE;
        });
}

VkResult VulkanDevice::createDeviceWithNeeds(VkDeviceCreateInfo& ci, const std::vector<VkExtensionProperties>& available) {
    const std::vector<std::string> own(ci.ppEnabledExtensionNames, ci.ppEnabledExtensionNames + ci.enabledExtensionCount);
    const void* const ownFeatures = ci.pNext;
    std::vector<const char*> names;
    FeatureChain chain;
    const VkResult r = createWithNeeds(
        "vkCreateDevice",
        [&] {
            std::vector<std::string>& all = created_.deviceExtensions;
            all = own;
            chain.unlink();
            chain = {};
            chain.add(const_cast<void*>(ownFeatures)); // copies: every structure of the RHI is a known one
            bool added = false;
            for (Need& n : needs_) {
                if (!n.active()) {
                    continue;
                }
                // Into copies first: nothing of a need that fails here is left.
                std::vector<std::string> extensions = all;
                if (!addExtensions(n, "device", n.needs->deviceExtensions(instance_, physical_), available, extensions)) {
                    continue;
                }
                FeatureChain features = chain;
                void* head = features.link();
                const auto patched = n.needs->patchFeatures(instance_, physical_, &head);
                n.reason = patched ? features.add(head) : patched.error().message;
                if (!n.reason.empty()) {
                    continue;
                }
                all = std::move(extensions);
                chain = std::move(features);
                added = true;
            }
            names.clear();
            for (const std::string& s : all) {
                names.push_back(s.c_str());
            }
            ci.enabledExtensionCount = static_cast<uint32_t>(names.size());
            ci.ppEnabledExtensionNames = names.data();
            ci.pNext = added ? chain.link() : ownFeatures;
            created_.features = describeChain(ci.pNext);
            device_ = VK_NULL_HANDLE;
            return vkCreateDevice(physical_, &ci, nullptr, &device_);
        },
        [&] {
            const auto fn = reinterpret_cast<PFN_vkDestroyDevice>(vkGetDeviceProcAddr(device_, "vkDestroyDevice"));
            fn(device_, nullptr);
            device_ = VK_NULL_HANDLE;
        });
    chain.unlink();
    for (Need& n : needs_) {
        n.needs = nullptr; // valid during createDevice only
        if (n.reason.empty()) {
            ENG_LOG_INFO("vulkan: enabled for {}", n.name);
            fsrNeeds_ = fsrNeeds_ || n.name == "FSR"; // VkValidation.cpp
        } else {
            ENG_LOG_WARN("vulkan: not enabled for {}: {}", n.name, n.reason);
        }
    }
    return r;
}

} // namespace eng::rhi::vk
