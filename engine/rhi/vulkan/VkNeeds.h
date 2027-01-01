#pragma once
// The feature chain of vkCreateDevice when foreign libraries add to it (plan F9 Task 2, Foreign.h IVulkanNeeds). Internal.
#include "VkTesting.h"

#include <volk.h>

#include <cstdint>
#include <string>
#include <vector>

namespace eng::rhi::vk {

// Copies of the feature structures the RHI knows, pointers to the others. Each structure type appears once, and a
// structure that a VkPhysicalDeviceVulkan1xFeatures of the chain replaces is merged into that one (the Vulkan
// specification forbids both together).
class FeatureChain {
public:
    // Adds every structure of the chain `head`; a feature that is on stays on. Empty = done, else why the chain cannot be
    // used (this object is then unchanged). The structures the RHI does not know are unlinked (pNext null).
    std::string add(void* head);
    // The chain in the order in which the structures were added. Valid until this object changes.
    void* link();
    void unlink(); // pNext null in the structures that are not copies, so that their owner can append them again

private:
    struct Entry {
        VkStructureType type;
        std::vector<uint64_t> copy;            // empty for a structure the RHI does not know
        VkBaseOutStructure* foreign = nullptr; // that structure
        VkBaseOutStructure* get();
    };
    Entry* find(VkStructureType type);
    std::vector<Entry> entries_;
};

ChainRecord describeChain(const void* head);

} // namespace eng::rhi::vk
