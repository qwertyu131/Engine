#include "VkRenderPass.h"

#include <algorithm>

namespace eng::rhi::vk {

VkResult RenderPassCache::renderPass(VkDevice device, const PassLayout& layout, VkRenderPass& out) {
    if (const auto it = passes_.find(layout); it != passes_.end()) {
        out = it->second;
        return VK_SUCCESS;
    }
    std::vector<VkAttachmentDescription> attachments;
    const auto add = [&](const PassAttachment& a, VkImageLayout imageLayout, VkSampleCountFlagBits samples) {
        if (a.format == VK_FORMAT_UNDEFINED) {
            return VkAttachmentReference{VK_ATTACHMENT_UNUSED, VK_IMAGE_LAYOUT_UNDEFINED};
        }
        VkAttachmentDescription d{};
        d.format = a.format;
        d.samples = samples;
        d.loadOp = a.load;
        d.storeOp = a.store;
        d.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; // the RHI has no stencil
        d.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        d.initialLayout = d.finalLayout = imageLayout;
        attachments.push_back(d);
        return VkAttachmentReference{static_cast<uint32_t>(attachments.size() - 1), imageLayout};
    };
    std::vector<VkAttachmentReference> colors;
    for (const PassAttachment& c : layout.colors) {
        colors.push_back(add(c, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, layout.samples));
    }
    const VkAttachmentReference depth = add(layout.depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, layout.samples);
    std::vector<VkAttachmentReference> resolves;
    for (size_t i = 0; i < layout.resolves.size(); ++i) {
        const PassAttachment a{layout.resolves[i] ? layout.colors[i].format : VK_FORMAT_UNDEFINED, VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                               VK_ATTACHMENT_STORE_OP_STORE};
        resolves.push_back(add(a, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_SAMPLE_COUNT_1_BIT));
    }
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = static_cast<uint32_t>(colors.size());
    subpass.pColorAttachments = colors.data();
    subpass.pResolveAttachments = resolves.empty() ? nullptr : resolves.data();
    subpass.pDepthStencilAttachment = &depth;
    VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ci.attachmentCount = static_cast<uint32_t>(attachments.size());
    ci.pAttachments = attachments.data();
    ci.subpassCount = 1;
    ci.pSubpasses = &subpass;
    const VkResult r = vkCreateRenderPass(device, &ci, nullptr, &out);
    if (r == VK_SUCCESS) {
        passes_.emplace(layout, out);
    }
    return r;
}

VkResult RenderPassCache::framebuffer(VkDevice device, VkRenderPass pass, std::span<const VkImageView> views, VkExtent2D extent,
                                      VkFramebuffer& out) {
    Framebuffer key{pass, {views.begin(), views.end()}, extent.width, extent.height};
    if (const auto it = framebuffers_.find(key); it != framebuffers_.end()) {
        out = it->second;
        return VK_SUCCESS;
    }
    VkFramebufferCreateInfo ci{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    ci.renderPass = pass;
    ci.attachmentCount = static_cast<uint32_t>(views.size());
    ci.pAttachments = views.data();
    ci.width = extent.width;
    ci.height = extent.height;
    ci.layers = 1;
    const VkResult r = vkCreateFramebuffer(device, &ci, nullptr, &out);
    if (r == VK_SUCCESS) {
        framebuffers_.emplace(std::move(key), out);
    }
    return r;
}

void RenderPassCache::forget(VkDevice device, VkImageView view) {
    std::erase_if(framebuffers_, [&](const auto& f) {
        const bool uses = std::find(f.first.views.begin(), f.first.views.end(), view) != f.first.views.end();
        if (uses) {
            vkDestroyFramebuffer(device, f.second, nullptr);
        }
        return uses;
    });
}

void RenderPassCache::clear(VkDevice device) {
    for (const auto& f : framebuffers_) {
        vkDestroyFramebuffer(device, f.second, nullptr);
    }
    framebuffers_.clear();
    for (const auto& p : passes_) {
        vkDestroyRenderPass(device, p.second, nullptr);
    }
    passes_.clear();
}

} // namespace eng::rhi::vk
