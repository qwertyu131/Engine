#include "VkNeeds.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <iterator>

namespace eng::rhi::vk {

namespace {

constexpr size_t kHeader = sizeof(VkBaseOutStructure);
constexpr size_t kMaxStructures = 256; // a longer chain is a loop

// Every structure here is a VkBaseOutStructure followed by `members` VkBool32.
struct Known {
    VkStructureType type;
    size_t members;
    VkStructureType merged = VK_STRUCTURE_TYPE_MAX_ENUM; // the Vulkan1xFeatures structure that replaces it
    size_t first = 0;                                    // index of its first member there
};

template <class T>
constexpr size_t boolsOf() {
    return (sizeof(T) - kHeader) / sizeof(VkBool32);
}

constexpr VkStructureType kV11 = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES;
constexpr VkStructureType kV12 = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
constexpr VkStructureType kV13 = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;

// first .. last: the members of VkPhysicalDevice<Name>, which stand in the same order in VkPhysicalDeviceVulkan1<n>Features
// (sameOrder checks it at compile time).
#define ENG_MERGED(Name, TYPE, n, firstMember, lastMember)                                                              \
    Known {                                                                                                            \
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_##TYPE##_FEATURES,                                                           \
            sameOrder<offsetof(VkPhysicalDevice##Name##Features, firstMember),                                         \
                      offsetof(VkPhysicalDevice##Name##Features, lastMember),                                          \
                      offsetof(VkPhysicalDeviceVulkan1##n##Features, firstMember),                                     \
                      offsetof(VkPhysicalDeviceVulkan1##n##Features, lastMember)>(),                                   \
            kV1##n, (offsetof(VkPhysicalDeviceVulkan1##n##Features, firstMember) - kHeader) / sizeof(VkBool32)         \
    }

// The member count of a merged structure.
template <size_t First, size_t Last, size_t MergedFirst, size_t MergedLast>
constexpr size_t sameOrder() {
    static_assert(First == kHeader && Last - First == MergedLast - MergedFirst);
    return (Last - First) / sizeof(VkBool32) + 1;
}

constexpr Known kKnown[] = {
    {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, boolsOf<VkPhysicalDeviceFeatures2>()},
    {kV11, boolsOf<VkPhysicalDeviceVulkan11Features>()},
    {kV12, boolsOf<VkPhysicalDeviceVulkan12Features>()},
    {kV13, boolsOf<VkPhysicalDeviceVulkan13Features>()},
    {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES_KHR, 1},
    {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT, 1},
    {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT, 3},
    ENG_MERGED(16BitStorage, 16BIT_STORAGE, 1, storageBuffer16BitAccess, storageInputOutput16),
    ENG_MERGED(Multiview, MULTIVIEW, 1, multiview, multiviewTessellationShader),
    ENG_MERGED(VariablePointers, VARIABLE_POINTERS, 1, variablePointersStorageBuffer, variablePointers),
    ENG_MERGED(ProtectedMemory, PROTECTED_MEMORY, 1, protectedMemory, protectedMemory),
    ENG_MERGED(SamplerYcbcrConversion, SAMPLER_YCBCR_CONVERSION, 1, samplerYcbcrConversion, samplerYcbcrConversion),
    ENG_MERGED(ShaderDrawParameters, SHADER_DRAW_PARAMETERS, 1, shaderDrawParameters, shaderDrawParameters),
    ENG_MERGED(8BitStorage, 8BIT_STORAGE, 2, storageBuffer8BitAccess, storagePushConstant8),
    ENG_MERGED(ShaderAtomicInt64, SHADER_ATOMIC_INT64, 2, shaderBufferInt64Atomics, shaderSharedInt64Atomics),
    ENG_MERGED(ShaderFloat16Int8, SHADER_FLOAT16_INT8, 2, shaderFloat16, shaderInt8),
    ENG_MERGED(DescriptorIndexing, DESCRIPTOR_INDEXING, 2, shaderInputAttachmentArrayDynamicIndexing, runtimeDescriptorArray),
    ENG_MERGED(ScalarBlockLayout, SCALAR_BLOCK_LAYOUT, 2, scalarBlockLayout, scalarBlockLayout),
    ENG_MERGED(ImagelessFramebuffer, IMAGELESS_FRAMEBUFFER, 2, imagelessFramebuffer, imagelessFramebuffer),
    ENG_MERGED(UniformBufferStandardLayout, UNIFORM_BUFFER_STANDARD_LAYOUT, 2, uniformBufferStandardLayout,
               uniformBufferStandardLayout),
    ENG_MERGED(ShaderSubgroupExtendedTypes, SHADER_SUBGROUP_EXTENDED_TYPES, 2, shaderSubgroupExtendedTypes,
               shaderSubgroupExtendedTypes),
    ENG_MERGED(SeparateDepthStencilLayouts, SEPARATE_DEPTH_STENCIL_LAYOUTS, 2, separateDepthStencilLayouts,
               separateDepthStencilLayouts),
    ENG_MERGED(HostQueryReset, HOST_QUERY_RESET, 2, hostQueryReset, hostQueryReset),
    ENG_MERGED(TimelineSemaphore, TIMELINE_SEMAPHORE, 2, timelineSemaphore, timelineSemaphore),
    ENG_MERGED(BufferDeviceAddress, BUFFER_DEVICE_ADDRESS, 2, bufferDeviceAddress, bufferDeviceAddressMultiDevice),
    ENG_MERGED(VulkanMemoryModel, VULKAN_MEMORY_MODEL, 2, vulkanMemoryModel, vulkanMemoryModelAvailabilityVisibilityChains),
    ENG_MERGED(ImageRobustness, IMAGE_ROBUSTNESS, 3, robustImageAccess, robustImageAccess),
    ENG_MERGED(InlineUniformBlock, INLINE_UNIFORM_BLOCK, 3, inlineUniformBlock,
               descriptorBindingInlineUniformBlockUpdateAfterBind),
    ENG_MERGED(PipelineCreationCacheControl, PIPELINE_CREATION_CACHE_CONTROL, 3, pipelineCreationCacheControl,
               pipelineCreationCacheControl),
    ENG_MERGED(PrivateData, PRIVATE_DATA, 3, privateData, privateData),
    ENG_MERGED(ShaderDemoteToHelperInvocation, SHADER_DEMOTE_TO_HELPER_INVOCATION, 3, shaderDemoteToHelperInvocation,
               shaderDemoteToHelperInvocation),
    ENG_MERGED(ShaderTerminateInvocation, SHADER_TERMINATE_INVOCATION, 3, shaderTerminateInvocation,
               shaderTerminateInvocation),
    ENG_MERGED(SubgroupSizeControl, SUBGROUP_SIZE_CONTROL, 3, subgroupSizeControl, computeFullSubgroups),
    ENG_MERGED(Synchronization2, SYNCHRONIZATION_2, 3, synchronization2, synchronization2),
    ENG_MERGED(TextureCompressionASTCHDR, TEXTURE_COMPRESSION_ASTC_HDR, 3, textureCompressionASTC_HDR,
               textureCompressionASTC_HDR),
    ENG_MERGED(ZeroInitializeWorkgroupMemory, ZERO_INITIALIZE_WORKGROUP_MEMORY, 3, shaderZeroInitializeWorkgroupMemory,
               shaderZeroInitializeWorkgroupMemory),
    ENG_MERGED(DynamicRendering, DYNAMIC_RENDERING, 3, dynamicRendering, dynamicRendering),
    ENG_MERGED(ShaderIntegerDotProduct, SHADER_INTEGER_DOT_PRODUCT, 3, shaderIntegerDotProduct, shaderIntegerDotProduct),
    ENG_MERGED(Maintenance4, MAINTENANCE_4, 3, maintenance4, maintenance4),
};
#undef ENG_MERGED

const Known* known(VkStructureType type) {
    const auto it = std::find_if(std::begin(kKnown), std::end(kKnown), [&](const Known& k) { return k.type == type; });
    return it == std::end(kKnown) ? nullptr : it;
}

VkBool32* membersOf(VkBaseOutStructure* s) {
    return reinterpret_cast<VkBool32*>(reinterpret_cast<std::byte*>(s) + kHeader);
}

} // namespace

VkBaseOutStructure* FeatureChain::Entry::get() {
    return foreign ? foreign : reinterpret_cast<VkBaseOutStructure*>(copy.data());
}

FeatureChain::Entry* FeatureChain::find(VkStructureType type) {
    const auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.type == type; });
    return it == entries_.end() ? nullptr : &*it;
}

std::string FeatureChain::add(void* head) {
    std::vector<VkBaseOutStructure*> given;
    for (auto* s = static_cast<VkBaseOutStructure*>(head); s; s = s->pNext) {
        if (given.size() == kMaxStructures) {
            return "its feature chain is a loop";
        }
        given.push_back(s);
    }
    FeatureChain next = *this;
    std::string error;
    for (VkBaseOutStructure* s : given) {
        const Known* k = known(s->sType);
        Entry* e = next.find(s->sType);
        if (!k) {
            s->pNext = nullptr;
            if (!e) {
                next.entries_.push_back({s->sType, {}, s});
            } else if (e->foreign != s) {
                error = std::format("two feature structures of type {}, which the RHI cannot merge",
                                    static_cast<uint32_t>(s->sType));
            }
            continue;
        }
        if (!e) {
            const size_t words = (kHeader + k->members * sizeof(VkBool32) + sizeof(uint64_t) - 1) / sizeof(uint64_t);
            next.entries_.push_back({s->sType, std::vector<uint64_t>(words), nullptr});
            e = &next.entries_.back();
            e->get()->sType = s->sType;
        }
        for (size_t i = 0; i < k->members; ++i) {
            membersOf(e->get())[i] |= membersOf(s)[i];
        }
    }
    if (!error.empty()) {
        return error;
    }
    for (size_t i = 0; i < next.entries_.size();) {
        const Known* k = known(next.entries_[i].type);
        Entry* into = k ? next.find(k->merged) : nullptr;
        if (!into) {
            ++i;
            continue;
        }
        for (size_t m = 0; m < k->members; ++m) {
            membersOf(into->get())[k->first + m] |= membersOf(next.entries_[i].get())[m];
        }
        if (k->type == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES) {
            // With VK_EXT_descriptor_indexing the merged structure must have this one too; the old one has no such member.
            reinterpret_cast<VkPhysicalDeviceVulkan12Features*>(into->get())->descriptorIndexing = VK_TRUE;
        }
        next.entries_.erase(next.entries_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    *this = std::move(next);
    return {};
}

void* FeatureChain::link() {
    for (size_t i = 0; i < entries_.size(); ++i) {
        entries_[i].get()->pNext = i + 1 < entries_.size() ? entries_[i + 1].get() : nullptr;
    }
    return entries_.empty() ? nullptr : entries_.front().get();
}

void FeatureChain::unlink() {
    for (Entry& e : entries_) {
        if (e.foreign) {
            e.foreign->pNext = nullptr;
        }
    }
}

ChainRecord describeChain(const void* head) {
    ChainRecord out;
    for (auto* s = static_cast<const VkBaseInStructure*>(head); s && out.size() < kMaxStructures; s = s->pNext) {
        const Known* k = known(s->sType);
        const auto* members = reinterpret_cast<const VkBool32*>(reinterpret_cast<const std::byte*>(s) + kHeader);
        std::vector<uint32_t> on;
        for (uint32_t i = 0; k && i < k->members; ++i) {
            if (members[i] != VK_FALSE) {
                on.push_back(i);
            }
        }
        out.emplace_back(static_cast<uint32_t>(s->sType), std::move(on));
    }
    return out;
}

} // namespace eng::rhi::vk
