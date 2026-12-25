// Vulkan compute (plan F6b Task 2): compute pipelines, dispatch, buffer barriers.
//
// The bind point travels with the pipeline (Pipeline::bindPoint), so setPipeline / setBindGroup serve both kinds. A
// buffer barrier covers the whole buffer: ShaderRead is a shader read in the compute, vertex and fragment stages,
// ShaderWrite a shader read or write in the compute stage. Vulkan has no buffer layouts, so the caller-tracked state
// only selects stages and accesses; a barrier's first scope reaches back into the previous frames' submissions (one
// queue), which covers a buffer written while an earlier frame in flight still reads it.
#include "VkCommon.h"

#include "core/Assert.h"

#include <algorithm>
#include <string>
#include <vector>

namespace eng::rhi::vk {

namespace {

constexpr uint32_t kMaxGroupCount = 65535; // Rhi.h dispatch: the D3D11 limit, also Vulkan's required minimum

struct BufferStateInfo {
    VkPipelineStageFlags stage;
    VkAccessFlags access;
};

BufferStateInfo bufferStateInfo(BufferState s) {
    if (s == BufferState::ShaderWrite) {
        return {VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
    }
    return {VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT |
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            VK_ACCESS_SHADER_READ_BIT};
}

} // namespace

Result<PipelineHandle> VulkanDevice::createComputePipeline(const ComputePipelineDesc& desc) {
    const Shader* cs = shaders_.tryGet(desc.cs.id);
    if (!cs || cs->stage != ShaderStage::Compute) {
        return std::unexpected(Error{kExitUsage, "vulkan: createComputePipeline needs a compute shader"});
    }
    if (!caps_.computeShaders) {
        return std::unexpected(Error{kExitUsage, "vulkan: this device has no compute shaders (DeviceCaps::computeShaders)"});
    }
    auto bgl = deriveBindGroupLayouts(cs->reflection);
    if (!bgl) {
        return std::unexpected(Error{bgl.error().exitCode, "vulkan: " + bgl.error().message});
    }
    Pipeline p;
    p.bindPoint = VK_PIPELINE_BIND_POINT_COMPUTE;
    p.bindGroupLayouts = std::move(*bgl);
    if (auto l = createPipelineLayout(p); !l) { // VkBindGroups.cpp
        return std::unexpected(l.error());
    }
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = cs->module;
    ci.stage.pName = cs->entry.c_str();
    ci.layout = p.layout;
    if (const VkResult r = vkCreateComputePipelines(device_, VK_NULL_HANDLE, 1, &ci, nullptr, &p.pipeline);
        r != VK_SUCCESS) {
        vkDestroyPipelineLayout(device_, p.layout, nullptr);
        for (VkDescriptorSetLayout l : p.setLayouts) {
            vkDestroyDescriptorSetLayout(device_, l, nullptr);
        }
        return std::unexpected(vkError("vkCreateComputePipelines", r));
    }
    if (!desc.debugName.empty() && vkSetDebugUtilsObjectNameEXT) {
        VkDebugUtilsObjectNameInfoEXT ni{VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT};
        ni.objectType = VK_OBJECT_TYPE_PIPELINE;
        ni.objectHandle = reinterpret_cast<uint64_t>(p.pipeline);
        ni.pObjectName = desc.debugName.c_str();
        vkSetDebugUtilsObjectNameEXT(device_, &ni);
    }
    return PipelineHandle{pipelines_.add(std::move(p))};
}

void VulkanCommandList::barrier(std::span<const BufferBarrier> barriers) {
    ENG_ASSERT_MSG(!inRenderPass_, "buffer barrier inside a render pass");
    std::vector<VkBufferMemoryBarrier> bufs;
    VkPipelineStageFlags src = 0, dst = 0;
    for (const BufferBarrier& bb : barriers) {
        Buffer* b = dev_.buffers().get(bb.buffer.id);
        if (!b || (bb.before == BufferState::ShaderRead && bb.after == BufferState::ShaderRead)) {
            continue;
        }
        const BufferStateInfo from = bufferStateInfo(bb.before), to = bufferStateInfo(bb.after);
        VkBufferMemoryBarrier m{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        m.srcAccessMask = from.access;
        m.dstAccessMask = to.access;
        m.srcQueueFamilyIndex = m.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        m.buffer = dev_.resolveBuffer(*b);
        m.size = VK_WHOLE_SIZE;
        bufs.push_back(m);
        src |= from.stage;
        dst |= to.stage;
    }
    if (!bufs.empty()) {
        vkCmdPipelineBarrier(cmd_, src, dst, 0, 0, nullptr, static_cast<uint32_t>(bufs.size()), bufs.data(), 0, nullptr);
    }
}

void VulkanCommandList::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    ENG_ASSERT_MSG(!inRenderPass_, "dispatch inside a render pass");
    ENG_ASSERT_MSG(x >= 1 && y >= 1 && z >= 1 && x <= kMaxGroupCount && y <= kMaxGroupCount && z <= kMaxGroupCount,
                   "dispatch: group counts must be 1..65535");
    // The layer cannot see every case: a graphics pipeline in between leaves the compute bind point's sets valid, where
    // D3D11 has none. Both backends report the RHI rule (Rhi.h dispatch) with the same text.
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    if (!p || p->bindPoint != VK_PIPELINE_BIND_POINT_COMPUTE) {
        dev_.reportValidation("dispatch without a compute pipeline (setPipeline first); dispatch skipped");
        return;
    }
    for (const BindGroupLayout& l : p->bindGroupLayouts) {
        if (std::find(computeSpaces_.begin(), computeSpaces_.end(), l.space) == computeSpaces_.end()) {
            dev_.reportValidation("dispatch: bind group space " + std::to_string(l.space) + " is not set; dispatch skipped");
            return;
        }
    }
    vkCmdDispatch(cmd_, x, y, z);
}

} // namespace eng::rhi::vk
