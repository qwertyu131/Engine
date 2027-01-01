// Vulkan command recording (plan F2 Task 2): explicit image barriers, dynamic rendering or VkRenderPass,
// negative-height viewport (NDC +Y up, framebuffer origin top-left).
#include "VkCommon.h"

#include "core/Assert.h"

#include <algorithm>
#include <vector>

namespace eng::rhi::vk {

void VulkanCommandList::begin(VkCommandBuffer cmd) {
    cmd_ = cmd;
    pipeline_ = {};
    computeSpaces_.clear();
    inRenderPass_ = false;
    vkPassOpen_ = false;
    foreignRecorded_ = false;
}

void VulkanCommandList::barrier(std::span<const TextureBarrier> barriers) {
    std::vector<VkImageMemoryBarrier> imgs;
    VkPipelineStageFlags src = 0, dst = 0;
    for (const TextureBarrier& tb : barriers) {
        Texture* t = dev_.textures().get(tb.texture.id);
        if (!t) {
            continue;
        }
        const bool depth = isDepthFormat(t->desc.format);
        StateInfo a = stateInfo(tb.before, depth);
        if (t->swapchainImage && (tb.before == ResourceState::Undefined || tb.before == ResourceState::Present)) {
            // Chains with the acquire-semaphore wait (COLOR_ATTACHMENT_OUTPUT, VulkanDevice::submitFrame):
            // a TOP_OF_PIPE source would let the layout transition run before the image is acquired.
            a.stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        }
        const StateInfo b = stateInfo(tb.after, depth);
        VkImageMemoryBarrier m{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        m.srcAccessMask = a.access;
        m.dstAccessMask = b.access;
        m.oldLayout = a.layout;
        m.newLayout = b.layout;
        m.srcQueueFamilyIndex = m.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        m.image = t->image;
        m.subresourceRange = {static_cast<VkImageAspectFlags>(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT),
                              0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        imgs.push_back(m);
        src |= a.stage;
        dst |= b.stage;
        t->state = tb.after;
    }
    if (!imgs.empty()) {
        vkCmdPipelineBarrier(cmd_, src, dst, 0, 0, nullptr, 0, nullptr, static_cast<uint32_t>(imgs.size()), imgs.data());
    }
}

namespace {

VkAttachmentLoadOp toVk(LoadOp op) {
    switch (op) {
    case LoadOp::Load: return VK_ATTACHMENT_LOAD_OP_LOAD;
    case LoadOp::Clear: return VK_ATTACHMENT_LOAD_OP_CLEAR;
    case LoadOp::DontCare: return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    }
    return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
}

VkAttachmentStoreOp toVk(StoreOp op) {
    return op == StoreOp::Store ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
}

} // namespace

void VulkanCommandList::beginRenderPass(const RenderPassDesc& desc) {
    ENG_ASSERT_MSG(!inRenderPass_, "beginRenderPass inside a render pass");
    const auto lookup = [this](TextureHandle h) {
        const Texture* t = dev_.textures().tryGet(h.id);
        return t ? AttachmentSamples{&t->desc, t->swapchainImage} : AttachmentSamples{};
    };
    if (!samples_.begin(desc, lookup, "vulkan")) {
        inRenderPass_ = true;
        return;
    }
    std::vector<VkRenderingAttachmentInfo> colors;
    PassLayout layout; // what the RenderPass path needs besides
    VkExtent2D extent{0, 0};
    for (const ColorAttachment& c : desc.colors) {
        Texture* t = dev_.textures().get(c.texture.id);
        if (!t) {
            continue;
        }
        VkRenderingAttachmentInfo a{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        a.imageView = t->view;
        if (!t->subViews.empty()) {
            ENG_ASSERT_MSG(c.mipLevel < t->desc.mipLevels && c.arrayLayer < t->desc.arrayLayers,
                           "beginRenderPass: attachment mip / layer out of range");
            a.imageView = t->subViews[size_t(c.arrayLayer) * t->desc.mipLevels + c.mipLevel];
        } else {
            ENG_ASSERT_MSG(c.mipLevel == 0 && c.arrayLayer == 0, "beginRenderPass: attachment mip / layer out of range");
        }
        a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a.loadOp = toVk(c.load);
        a.storeOp = toVk(c.store);
        for (int i = 0; i < 4; ++i) {
            a.clearValue.color.float32[i] = c.clear[i];
        }
        if (c.resolve) {
            const Texture* to = dev_.textures().get(c.resolve.id);
            a.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            a.resolveImageView = to->subViews.empty() ? to->view : to->subViews[0];
            a.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            layout.resolves.resize(layout.colors.size() + 1);
            layout.resolves.back() = true;
        }
        colors.push_back(a);
        layout.colors.push_back({t->format, a.loadOp, a.storeOp});
        layout.samples = static_cast<VkSampleCountFlagBits>(t->desc.sampleCount);
        extent = {std::max(1u, t->desc.width >> c.mipLevel), std::max(1u, t->desc.height >> c.mipLevel)};
    }
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    const bool hasDepth = static_cast<bool>(desc.depth.texture);
    if (hasDepth) {
        if (Texture* t = dev_.textures().get(desc.depth.texture.id)) {
            depth.imageView = t->view;
            depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
            depth.loadOp = toVk(desc.depth.load);
            depth.storeOp = toVk(desc.depth.store);
            depth.clearValue.depthStencil = {desc.depth.clearDepth, 0};
            layout.depth = {t->format, depth.loadOp, depth.storeOp};
            layout.samples = static_cast<VkSampleCountFlagBits>(t->desc.sampleCount);
            extent = {t->desc.width, t->desc.height};
        }
    }
    inRenderPass_ = true;
    if (dev_.renderingPath() == RenderingPath::RenderPass) {
        vkPassOpen_ = beginVkRenderPass(colors, depth.imageView ? &depth : nullptr, layout, extent);
        return;
    }
    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
    ri.renderArea = {{0, 0}, extent};
    ri.layerCount = 1;
    ri.colorAttachmentCount = static_cast<uint32_t>(colors.size());
    ri.pColorAttachments = colors.data();
    ri.pDepthAttachment = hasDepth ? &depth : nullptr;
    dev_.cmdBeginRendering(cmd_, &ri);
}

bool VulkanCommandList::beginVkRenderPass(std::span<const VkRenderingAttachmentInfo> colors,
                                          const VkRenderingAttachmentInfo* depth, PassLayout& layout, VkExtent2D extent) {
    std::vector<VkImageView> views;
    std::vector<VkClearValue> clears;
    for (const VkRenderingAttachmentInfo& c : colors) {
        views.push_back(c.imageView);
        clears.push_back(c.clearValue);
    }
    if (depth) {
        views.push_back(depth->imageView);
        clears.push_back(depth->clearValue);
    }
    if (!layout.resolves.empty()) {
        layout.resolves.resize(colors.size());
        for (const VkRenderingAttachmentInfo& c : colors) {
            if (c.resolveImageView) {
                views.push_back(c.resolveImageView); // no clear value: nothing is cleared after the last one given
            }
        }
    }
    VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    VkResult r = dev_.renderPasses().renderPass(dev_.device(), layout, bi.renderPass);
    if (r == VK_SUCCESS) {
        r = dev_.renderPasses().framebuffer(dev_.device(), bi.renderPass, views, extent, bi.framebuffer);
    }
    if (r != VK_SUCCESS) {
        dev_.reportValidation("beginRenderPass: no VkRenderPass / VkFramebuffer: " + vkResultString(r));
        return false;
    }
    bi.renderArea = {{0, 0}, extent};
    bi.clearValueCount = static_cast<uint32_t>(clears.size());
    bi.pClearValues = clears.data();
    vkCmdBeginRenderPass(cmd_, &bi, VK_SUBPASS_CONTENTS_INLINE);
    return true;
}

void VulkanCommandList::endRenderPass() {
    ENG_ASSERT_MSG(inRenderPass_, "endRenderPass without beginRenderPass");
    if (samples_.refused()) {
        // nothing was begun
    } else if (dev_.renderingPath() == RenderingPath::Dynamic) {
        dev_.cmdEndRendering(cmd_);
    } else if (vkPassOpen_) {
        vkCmdEndRenderPass(cmd_);
        vkPassOpen_ = false;
    }
    samples_.end();
    inRenderPass_ = false;
}

bool VulkanCommandList::samplesFit() {
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    return p ? samples_.draw(p->samples, p->name, "vulkan") : !samples_.refused();
}

void VulkanCommandList::setPipeline(PipelineHandle pipeline) {
    Pipeline* p = dev_.pipelines().get(pipeline.id);
    if (!p) {
        return;
    }
    vkCmdBindPipeline(cmd_, p->bindPoint, p->pipeline);
    pipeline_ = pipeline;
    foreignRecorded_ = foreignRecorded_ && p->bindPoint != VK_PIPELINE_BIND_POINT_GRAPHICS;
    computeSpaces_.clear(); // Rhi.h dispatch: compute bind groups are set again after any setPipeline
}

void VulkanCommandList::setBindGroup(uint32_t space, BindGroupHandle group) {
    // The descriptor set is written for the bound pipeline's layout: setPipeline comes first.
    BindGroup* g = dev_.bindGroups().get(group.id);
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    ENG_ASSERT_MSG(p != nullptr, "setBindGroup before setPipeline");
    if (!g || !p) {
        return;
    }
    ENG_ASSERT_MSG(g->space == space, "setBindGroup: the group was created for another space");
    const VkDescriptorSet set = dev_.descriptorSetFor(*g, *p);
    if (!set) {
        return; // logged; the draw then reaches the validation layer with the set missing (exit 4)
    }
    vkCmdBindDescriptorSets(cmd_, p->bindPoint, p->layout, space, 1, &set, 0, nullptr);
    if (p->bindPoint == VK_PIPELINE_BIND_POINT_COMPUTE) {
        computeSpaces_.push_back(space);
    }
}

void VulkanCommandList::setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) {
    Buffer* b = dev_.buffers().get(buffer.id);
    if (!b) {
        return;
    }
    const VkDeviceSize off = offset;
    const VkBuffer vb = dev_.resolveBuffer(*b); // dynamic: this frame's copy (plan F4 Task 3)
    vkCmdBindVertexBuffers(cmd_, slot, 1, &vb, &off);
}

void VulkanCommandList::setIndexBuffer(BufferHandle buffer, IndexType type, uint64_t offset) {
    Buffer* b = dev_.buffers().get(buffer.id);
    if (!b) {
        return;
    }
    vkCmdBindIndexBuffer(cmd_, b->buffer, offset, type == IndexType::Uint16 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
}

void VulkanCommandList::setViewport(const Viewport& v) {
    // Negative height (VK_KHR_maintenance1, core 1.1): y' = y + height, height' = -height, so NDC +Y is up
    // and the framebuffer origin stays top-left, as in D3D.
    const VkViewport vp{v.x, v.y + v.height, v.width, -v.height, v.minDepth, v.maxDepth};
    vkCmdSetViewport(cmd_, 0, 1, &vp);
}

void VulkanCommandList::setScissor(const Rect& r) {
    const VkRect2D rect{{r.x, r.y}, {r.width, r.height}};
    vkCmdSetScissor(cmd_, 0, 1, &rect);
}

void VulkanCommandList::draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
    // No pipeline check here on purpose: an invalid draw reaches the validation layer, which reports it
    // (exit 4) and skips the call (Review Focus 2). Only after foreign commands the layer may not see it.
    if (!samplesFit() || drawWithoutPipeline()) {
        return;
    }
    vkCmdDraw(cmd_, vertexCount, instanceCount, firstVertex, firstInstance);
}

void VulkanCommandList::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                                    uint32_t firstInstance) {
    if (pipeline_) {
        if (const Pipeline* p = dev_.pipelines().tryGet(pipeline_.id)) {
            ENG_ASSERT_MSG(!p->vsHasMorphStorage || baseVertex == 0,
                           "morph meshes draw with base vertex 0 (SV_VertexID includes it on Vulkan)");
        }
    }
    if (!samplesFit() || drawWithoutPipeline()) {
        return;
    }
    vkCmdDrawIndexed(cmd_, indexCount, instanceCount, firstIndex, baseVertex, firstInstance);
}

// Plan F6 Task 7 (Rhi.h): mip i = a linear 2x blit of mip i - 1 (an exact box for even sizes: each destination texel
// centre falls on the shared corner of its 2 x 2 source texels). Layouts: every mip from its tracked state to
// TRANSFER_DST, then per level the source to TRANSFER_SRC before its blit; at the end every mip to
// SHADER_READ_ONLY (ResourceState::ShaderRead).
void VulkanCommandList::generateMips(TextureHandle texture) {
    ENG_ASSERT_MSG(!inRenderPass_, "generateMips inside a render pass");
    Texture* t = dev_.textures().get(texture.id);
    if (!t) {
        return;
    }
    ENG_ASSERT_MSG(any(t->desc.usage, TextureUsage::GenerateMips), "generateMips needs TextureUsage::GenerateMips");
    const uint32_t mips = t->desc.mipLevels, layers = t->desc.arrayLayers;
    const StateInfo from = stateInfo(t->state, false);
    const auto imageBarrier = [&](uint32_t baseMip, uint32_t count, VkImageLayout oldLayout, VkImageLayout newLayout,
                                  VkAccessFlags srcAccess, VkAccessFlags dstAccess, VkPipelineStageFlags srcStage,
                                  VkPipelineStageFlags dstStage) {
        VkImageMemoryBarrier m{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        m.srcAccessMask = srcAccess;
        m.dstAccessMask = dstAccess;
        m.oldLayout = oldLayout;
        m.newLayout = newLayout;
        m.srcQueueFamilyIndex = m.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        m.image = t->image;
        m.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, baseMip, count, 0, layers};
        vkCmdPipelineBarrier(cmd_, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &m);
    };
    // Every mip: tracked state -> TRANSFER_DST (mip 0 keeps its contents: the old layout is its real one).
    imageBarrier(0, mips, from.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, from.access, VK_ACCESS_TRANSFER_WRITE_BIT,
                 from.stage, VK_PIPELINE_STAGE_TRANSFER_BIT);
    for (uint32_t i = 1; i < mips; ++i) {
        // The source level: TRANSFER_DST (mip 0 after the first barrier, or the previous blit's output) -> SRC.
        imageBarrier(i - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                     VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                     VK_PIPELINE_STAGE_TRANSFER_BIT);
        const int32_t sw = int32_t(std::max(1u, t->desc.width >> (i - 1))), sh = int32_t(std::max(1u, t->desc.height >> (i - 1)));
        const int32_t dw = int32_t(std::max(1u, t->desc.width >> i)), dh = int32_t(std::max(1u, t->desc.height >> i));
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, layers};
        blit.srcOffsets[1] = {sw, sh, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, layers};
        blit.dstOffsets[1] = {dw, dh, 1};
        vkCmdBlitImage(cmd_, t->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       1, &blit, VK_FILTER_LINEAR);
    }
    // Mips 0..n-2 are TRANSFER_SRC, the last one TRANSFER_DST: both -> SHADER_READ_ONLY.
    const StateInfo read = stateInfo(ResourceState::ShaderRead, false);
    if (mips > 1) {
        imageBarrier(0, mips - 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, read.layout, VK_ACCESS_TRANSFER_READ_BIT,
                     read.access, VK_PIPELINE_STAGE_TRANSFER_BIT, read.stage);
    }
    imageBarrier(mips - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, read.layout, VK_ACCESS_TRANSFER_WRITE_BIT, read.access,
                 VK_PIPELINE_STAGE_TRANSFER_BIT, read.stage);
    t->state = ResourceState::ShaderRead;
}

} // namespace eng::rhi::vk
