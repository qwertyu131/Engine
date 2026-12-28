#pragma once
// A vertex shader that draws points must write PointSize unless the device has VK_KHR_maintenance5, and the HLSL shaders do not
// (D3D has no such output). Most Android drivers lack the extension (plan F11 Task 6), so the write is added to the module.
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace eng::rhi::vk {

// `words` with `PointSize = 1` as the first statement of the vertex entry point `entry`; everything else stays as it is. A module
// that has a PointSize already comes back unchanged. Empty: not a SPIR-V module, or no such entry point.
std::vector<uint32_t> withPointSize(std::span<const uint32_t> words, std::string_view entry);

} // namespace eng::rhi::vk
