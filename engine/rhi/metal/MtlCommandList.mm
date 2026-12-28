// Command recording (plan F13 Task 5: render passes without draws; Task 6: the rest).
#include "MtlCommon.h"

#include "core/Assert.h"

namespace eng::rhi::metal {

void MetalCommandList::begin(id<MTLCommandBuffer> commands) {
    commands_ = commands;
}

void MetalCommandList::end() {
    [renderPass_ endEncoding]; // an encoder that is released without this is an assertion of the validation layer
    renderPass_ = nil;
    commands_ = nil;
}

void MetalCommandList::notImplemented(const char* what) {
    dev_.reportValidation(std::string(what) + " is not implemented; skipped");
}

// Metal tracks the hazards of its resources itself.
void MetalCommandList::barrier(std::span<const TextureBarrier>) {}

void MetalCommandList::barrier(std::span<const BufferBarrier>) {
    ENG_ASSERT_MSG(!inRenderPass(), "a buffer barrier inside a render pass");
}

void MetalCommandList::beginRenderPass(const RenderPassDesc& desc) {
    @autoreleasepool {
        ENG_ASSERT_MSG(!inRenderPass(), "beginRenderPass inside a render pass");
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        const auto load = [](LoadOp op) {
            return op == LoadOp::Load ? MTLLoadActionLoad : op == LoadOp::Clear ? MTLLoadActionClear : MTLLoadActionDontCare;
        };
        const auto store = [](StoreOp op) {
            return op == StoreOp::Store ? MTLStoreActionStore : MTLStoreActionDontCare;
        };
        for (size_t i = 0; i < desc.colors.size(); ++i) {
            const ColorAttachment& c = desc.colors[i];
            Texture* t = dev_.textures().get(c.texture.id);
            if (!t) {
                continue;
            }
            ENG_ASSERT_MSG(c.mipLevel < t->desc.mipLevels && c.arrayLayer < t->desc.arrayLayers,
                           "beginRenderPass: attachment mip / layer out of range");
            MTLRenderPassColorAttachmentDescriptor* a = pass.colorAttachments[i];
            a.texture = t->texture;
            a.level = c.mipLevel;
            a.slice = c.arrayLayer;
            a.loadAction = load(c.load);
            a.storeAction = store(c.store);
            a.clearColor = MTLClearColorMake(double(c.clear[0]), double(c.clear[1]), double(c.clear[2]), double(c.clear[3]));
            t->written = true;
        }
        if (desc.depth.texture) {
            if (Texture* t = dev_.textures().get(desc.depth.texture.id)) {
                pass.depthAttachment.texture = t->texture;
                pass.depthAttachment.loadAction = load(desc.depth.load);
                pass.depthAttachment.storeAction = store(desc.depth.store);
                pass.depthAttachment.clearDepth = double(desc.depth.clearDepth);
                t->written = true;
            }
        }
        renderPass_ = [commands_ renderCommandEncoderWithDescriptor:pass];
    }
}

void MetalCommandList::endRenderPass() {
    ENG_ASSERT_MSG(inRenderPass(), "endRenderPass without beginRenderPass");
    [renderPass_ endEncoding];
    renderPass_ = nil;
}

void MetalCommandList::setPipeline(PipelineHandle) { notImplemented("setPipeline"); }
void MetalCommandList::setBindGroup(uint32_t, BindGroupHandle) { notImplemented("setBindGroup"); }
void MetalCommandList::setVertexBuffer(uint32_t, BufferHandle, uint64_t) { notImplemented("setVertexBuffer"); }
void MetalCommandList::setIndexBuffer(BufferHandle, IndexType, uint64_t) { notImplemented("setIndexBuffer"); }
void MetalCommandList::setViewport(const Viewport&) { notImplemented("setViewport"); }
void MetalCommandList::setScissor(const Rect&) { notImplemented("setScissor"); }
void MetalCommandList::draw(uint32_t, uint32_t, uint32_t, uint32_t) { notImplemented("draw"); }
void MetalCommandList::drawIndexed(uint32_t, uint32_t, uint32_t, int32_t, uint32_t) { notImplemented("drawIndexed"); }
void MetalCommandList::dispatch(uint32_t, uint32_t, uint32_t) { notImplemented("dispatch"); }
void MetalCommandList::generateMips(TextureHandle) { notImplemented("generateMips"); }

} // namespace eng::rhi::metal
