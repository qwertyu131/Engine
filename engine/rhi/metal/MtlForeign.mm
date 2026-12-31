// Foreign access of the Metal backend (plan F13 Task 11, Foreign.h). Metal tracks the hazards of foreign encoders as well, so a
// texture needs no state for them.
#include "MtlCommon.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace eng::rhi::metal {

Result<ForeignTexture> MetalForeign::texture(TextureHandle handle) {
    Texture* t = dev_.textures().tryGet(handle.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "metal: foreign access to an unknown texture"});
    }
    ForeignTexture f;
    f.metalTexture = (__bridge void*)t->texture;
    f.width = t->desc.width;
    f.height = t->desc.height;
    f.storage = any(t->desc.usage, TextureUsage::Storage);
    t->written = t->written || f.storage; // foreign code may fill it: a readback is not refused
    return f;
}

Result<void> MetalForeign::record(ICommandList& cmd, const std::function<Result<void>(const ForeignCommands&)>& record) {
    if (&cmd.target() != &dev_.list()) {
        return std::unexpected(Error{kExitUsage, "metal: foreign commands need the list of this device"});
    }
    return dev_.list().recordForeign(record);
}

void MetalForeign::defer(std::function<void()> release) {
    dev_.defer(std::move(release));
}

std::string MetalForeign::vulkanNeedsMissing(std::string_view) const {
    return "not a Vulkan device";
}

Result<void> MetalCommandList::recordForeign(const std::function<Result<void>(const ForeignCommands&)>& record) {
    @autoreleasepool {
        if (!commands_ || inRenderPass()) {
            return std::unexpected(Error{kExitUsage, "metal: foreign commands need the open frame, outside a render pass"});
        }
        endEncoder(); // a command buffer has one open encoder at most
        ForeignCommands c;
        c.metalCommandBuffer = (__bridge void*)commands_;
        auto r = record(c);
        forget();
        return r;
    }
}

void MetalDevice::runReleases() {
    const auto due = std::stable_partition(releases_.begin(), releases_.end(), [&](const Release& r) { return r.frame > finishedFrame_; });
    // Out of the list first: a release may defer again.
    std::vector<Release> run(std::make_move_iterator(due), std::make_move_iterator(releases_.end()));
    releases_.erase(due, releases_.end());
    for (Release& r : run) {
        r.fn();
    }
}

} // namespace eng::rhi::metal
