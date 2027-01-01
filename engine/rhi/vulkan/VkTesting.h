#pragma once
// What the tests read from a live Vulkan device (plan F9 Task 2); `device` must be a Vulkan device. No Vulkan type appears
// in this header.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace eng::rhi {
class IDevice;
}

namespace eng::rhi::vk {

// Per structure of a pNext feature chain: its VkStructureType and the indices of the VkBool32 members that are on (none
// for a structure the RHI does not know).
using ChainRecord = std::vector<std::pair<uint32_t, std::vector<uint32_t>>>;

// The arguments of the vkCreateInstance and vkCreateDevice calls that made the device.
struct CreateRecord {
    std::vector<std::string> layers, instanceExtensions, deviceExtensions;
    ChainRecord features;
};
const CreateRecord& createRecord(const IDevice& device);

// How often the validation layer gave the one warning that the shaders of the FSR SDK cause (VkValidation.cpp). It is not in
// IDevice::validationErrorCount().
uint32_t fsrWarningCount(const IDevice& device);

} // namespace eng::rhi::vk
