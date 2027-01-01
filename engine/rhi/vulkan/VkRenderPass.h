#pragma once
// VkRenderPass and VkFramebuffer objects for devices without dynamic rendering (plan F11 Task 5). The RHI's render passes
// have one subpass, and barrier() has already brought every attachment into its attachment layout, so a VkRenderPass here
// changes no layout and needs no subpass dependency: it does what vkCmdBeginRendering does.
#include <volk.h>

#include <compare>
#include <cstdint>
#include <map>
#include <span>
#include <vector>

namespace eng::rhi::vk {

struct PassAttachment {
    VkFormat format = VK_FORMAT_UNDEFINED; // UNDEFINED: the attachment is not used
    VkAttachmentLoadOp load = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    VkAttachmentStoreOp store = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    auto operator<=>(const PassAttachment&) const = default;
};

struct PassLayout {
    std::vector<PassAttachment> colors;
    PassAttachment depth;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT; // of every attachment above
    // Which colours are resolved into an attachment of their own (empty: none). Passes that differ only here are compatible.
    std::vector<bool> resolves;
    auto operator<=>(const PassLayout&) const = default;
};

class RenderPassCache {
public:
    // A pass with other load / store operations but the same formats and samples is compatible, so a pipeline is created with any of them.
    VkResult renderPass(VkDevice device, const PassLayout& layout, VkRenderPass& out);
    // `views`: the used colour attachments in their order, then the depth attachment, then the resolve attachments.
    VkResult framebuffer(VkDevice device, VkRenderPass pass, std::span<const VkImageView> views, VkExtent2D extent,
                         VkFramebuffer& out);
    // Destroys the framebuffers of `view`. Call it right before the view is destroyed: the GPU is then done with both, and a
    // later view may get the same handle.
    void forget(VkDevice device, VkImageView view);
    void clear(VkDevice device);

private:
    struct Framebuffer {
        VkRenderPass pass = VK_NULL_HANDLE;
        std::vector<VkImageView> views;
        uint32_t width = 0, height = 0;
        auto operator<=>(const Framebuffer&) const = default;
    };
    std::map<PassLayout, VkRenderPass> passes_; // few: one per combination of formats and operations
    std::map<Framebuffer, VkFramebuffer> framebuffers_;
};

} // namespace eng::rhi::vk
