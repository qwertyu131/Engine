// Foreign access of the D3D12 backend (plan F9 Task 2, Foreign.h).
#include "D3D12Common.h"

#include <utility>

namespace eng::rhi::d3d12 {

Result<ForeignTexture> D3D12Foreign::texture(TextureHandle texture) {
    const Texture* t = dev_.textures_.tryGet(texture.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "d3d12: foreign access to an unknown texture"});
    }
    ForeignTexture f;
    f.d3d12 = t->resource;
    f.width = t->desc.width;
    f.height = t->desc.height;
    f.storage = any(t->desc.usage, TextureUsage::Storage);
    return f;
}

Result<void> D3D12Foreign::record(ICommandList& cmd, const std::function<Result<void>(const ForeignCommands&)>& record) {
    D3D12CommandList& list = *dev_.cmdList_;
    if (&cmd.target() != &list || !dev_.recording_ || list.inRenderPass_) {
        return std::unexpected(Error{kExitUsage, "d3d12: foreign commands need the open frame, outside a render pass"});
    }
    if (!list.cmd_) { // after a device removal (beginFrame)
        return std::unexpected(dev_.removedError());
    }
    ForeignCommands c;
    c.d3d12List = list.cmd_;
    auto r = record(c);
    list.begin(list.cmd_); // heaps bound again, everything else unset
    list.cmd_->IASetIndexBuffer(nullptr);
    dev_.drainMessages();
    return r;
}

void D3D12Foreign::defer(std::function<void()> release) {
    dev_.defer(std::move(release));
}

std::string D3D12Foreign::vulkanNeedsMissing(std::string_view) const {
    return "not a Vulkan device";
}

} // namespace eng::rhi::d3d12
