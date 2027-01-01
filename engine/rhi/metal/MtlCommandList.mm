// Command recording (plan F13 Tasks 5 and 6): render passes, draws, mips. Dispatches: MtlCompute.mm.
#include "MtlCommon.h"

#include "core/Assert.h"

#include <algorithm>
#include <bit>
#include <format>

namespace eng::rhi::metal {

void MetalCommandList::begin(id<MTLCommandBuffer> commands) {
    commands_ = commands;
}

void MetalCommandList::end() {
    endEncoder();
    samples_.end();
    commands_ = nil;
    forget();
}

void MetalCommandList::forget() {
    pipeline_ = nullptr;
    pipelineChanged_ = false;
    groups_ = {};
    computeGroups_ = {};
    vertexBuffers_ = {};
    index_ = {};
    viewport_.reset();
    scissor_.reset();
}

void MetalCommandList::report(const std::string& message) {
    dev_.reportValidation("ERROR rhi " + message);
}

void MetalCommandList::endEncoder() {
    // An encoder that is released without this is an assertion of the validation layer.
    [render_ endEncoding];
    [compute_ endEncoding];
    [blit_ endEncoding];
    render_ = nil;
    compute_ = nil;
    blit_ = nil;
}

void MetalCommandList::newEncoder() {
    slots_ = {};
    state_ = {};
    pipelineChanged_ = true;
}

// Metal tracks the hazards of its resources itself.
void MetalCommandList::barrier(std::span<const TextureBarrier>) {}

void MetalCommandList::barrier(std::span<const BufferBarrier>) {
    ENG_ASSERT_MSG(!inRenderPass(), "a buffer barrier inside a render pass");
}

void MetalCommandList::beginRenderPass(const RenderPassDesc& desc) {
    @autoreleasepool {
        ENG_ASSERT_MSG(!inRenderPass(), "beginRenderPass inside a render pass");
        endEncoder();
        passColors_.clear();
        passDepth_ = Format::Unknown;
        const auto lookup = [this](TextureHandle h) {
            const Texture* t = dev_.textures().tryGet(h.id);
            return t ? AttachmentSamples{&t->desc, t->swapchainImage} : AttachmentSamples{};
        };
        if (!samples_.begin(desc, lookup, "metal")) {
            return;
        }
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
            if (c.resolve) {
                Texture* to = dev_.textures().get(c.resolve.id);
                a.resolveTexture = to->texture; // level 0 of slice 0
                a.storeAction = c.store == StoreOp::Store ? MTLStoreActionStoreAndMultisampleResolve : MTLStoreActionMultisampleResolve;
                to->written = true;
            }
            a.clearColor = MTLClearColorMake(double(c.clear[0]), double(c.clear[1]), double(c.clear[2]), double(c.clear[3]));
            t->written = true;
            passColors_.push_back(t->desc.format);
            passWidth_ = std::max(1u, t->desc.width >> c.mipLevel);
            passHeight_ = std::max(1u, t->desc.height >> c.mipLevel);
        }
        if (desc.depth.texture) {
            if (Texture* t = dev_.textures().get(desc.depth.texture.id)) {
                pass.depthAttachment.texture = t->texture;
                pass.depthAttachment.loadAction = load(desc.depth.load);
                pass.depthAttachment.storeAction = store(desc.depth.store);
                pass.depthAttachment.clearDepth = double(desc.depth.clearDepth);
                t->written = true;
                passDepth_ = t->desc.format;
                passWidth_ = t->desc.width;
                passHeight_ = t->desc.height;
            }
        }
        render_ = [commands_ renderCommandEncoderWithDescriptor:pass];
        newEncoder();
        state_.viewport = {0.0f, 0.0f, float(passWidth_), float(passHeight_), 0.0f, 1.0f};
        state_.scissor = {0, 0, passWidth_, passHeight_};
    }
}

void MetalCommandList::endRenderPass() {
    ENG_ASSERT_MSG(inRenderPass(), "endRenderPass without beginRenderPass");
    endEncoder();
    samples_.end();
}

void MetalCommandList::setPipeline(PipelineHandle handle) {
    const std::shared_ptr<const Pipeline>* p = dev_.pipelines().get(handle.id);
    if (!p) {
        return;
    }
    pipeline_ = *p;
    pipelineChanged_ = true;
    computeGroups_ = {}; // Rhi.h dispatch: compute bind groups are set again after any setPipeline
}

void MetalCommandList::setVertexBuffer(uint32_t slot, BufferHandle handle, uint64_t offset) {
    Buffer* b = dev_.buffers().get(handle.id);
    ENG_ASSERT_MSG(slot < kBufferSlots, "setVertexBuffer: slot out of range");
    if (b && slot < kBufferSlots) {
        vertexBuffers_[slot] = {dev_.resolve(*b), offset};
    }
}

void MetalCommandList::setIndexBuffer(BufferHandle handle, IndexType type, uint64_t offset) {
    if (Buffer* b = dev_.buffers().get(handle.id)) {
        index_ = {dev_.resolve(*b), offset}; // an argument of the draw call
        indexType_ = type;
    }
}

// Metal's viewport is that of D3D: origin top-left, NDC +Y up, depth 0..1.
void MetalCommandList::setViewport(const Viewport& v) {
    viewport_ = v;
}

void MetalCommandList::setScissor(const Rect& r) {
    scissor_ = r;
}

bool MetalCommandList::checkDraw() {
    ENG_ASSERT_MSG(inRenderPass(), "a draw outside a render pass");
    if (pipeline_ ? !samples_.draw(pipeline_->samples, pipeline_->name, "metal") : samples_.refused()) {
        return false;
    }
    if (!pipeline_) {
        report("draw without a pipeline (setPipeline first); draw skipped");
        return false;
    }
    if (!pipeline_->render) {
        report("draw without a graphics pipeline (setPipeline first); draw skipped");
        return false;
    }
    const Pipeline& p = *pipeline_;
    if (pipelineChanged_ && (p.colorFormats != passColors_ || p.depthFormat != passDepth_)) {
        report("draw: the pipeline's attachment formats are not those of the render pass; draw skipped");
        return false;
    }
    if (!checkBindGroups(groups_, "draw")) {
        return false;
    }
    for (uint32_t bits = p.vertexBuffers; bits != 0; bits &= bits - 1) {
        const auto i = static_cast<uint32_t>(std::countr_zero(bits));
        const BoundBuffer& b = vertexBuffers_[i];
        if (!b.buffer) {
            report(std::format("draw: vertex buffer {} is not set; draw skipped", i));
            return false;
        }
        if (b.offset >= b.buffer.length) {
            report(std::format("draw: the offset {} of vertex buffer {} is not inside the buffer of {} bytes; draw skipped", b.offset,
                               i, uint64_t(b.buffer.length)));
            return false;
        }
    }
    return true;
}

bool MetalCommandList::applyDraw() {
    const Pipeline& p = *pipeline_;
    // Vulkan and D3D clip a scissor that is larger than the attachments; Metal refuses it.
    int64_t x0 = 0, y0 = 0, x1 = passWidth_, y1 = passHeight_;
    if (scissor_) {
        x0 = std::clamp<int64_t>(scissor_->x, 0, x1);
        y0 = std::clamp<int64_t>(scissor_->y, 0, y1);
        x1 = std::clamp<int64_t>(int64_t(scissor_->x) + scissor_->width, x0, x1);
        y1 = std::clamp<int64_t>(int64_t(scissor_->y) + scissor_->height, y0, y1);
    }
    if (x0 == x1 || y0 == y1) {
        return false; // Metal refuses an empty scissor too
    }
    applyBindGroups(groups_);
    pipelineChanged_ = false;
    for (uint32_t bits = p.vertexBuffers; bits != 0; bits &= bits - 1) {
        const auto i = static_cast<uint32_t>(std::countr_zero(bits));
        setArgument(kStageVertex, BindingKind::StorageBuffer, vertexBufferSlot(i), {vertexBuffers_[i].buffer, vertexBuffers_[i].offset});
    }
    if (const void* object = (__bridge const void*)p.render; state_.pipeline != object) {
        [render_ setRenderPipelineState:p.render];
        state_.pipeline = object;
    }
    if (const void* object = (__bridge const void*)p.depth; state_.depth != object) {
        [render_ setDepthStencilState:p.depth];
        state_.depth = object;
    }
    if (state_.cull != p.cull) {
        [render_ setCullMode:p.cull];
        state_.cull = p.cull;
    }
    if (state_.winding != p.winding) {
        [render_ setFrontFacingWinding:p.winding];
        state_.winding = p.winding;
    }
    if (viewport_) {
        const Viewport &v = *viewport_, &w = state_.viewport;
        if (v.x != w.x || v.y != w.y || v.width != w.width || v.height != w.height || v.minDepth != w.minDepth ||
            v.maxDepth != w.maxDepth) {
            [render_ setViewport:MTLViewport{v.x, v.y, v.width, v.height, v.minDepth, v.maxDepth}];
            state_.viewport = v;
        }
    }
    const std::array<uint32_t, 4> scissor{uint32_t(x0), uint32_t(y0), uint32_t(x1 - x0), uint32_t(y1 - y0)};
    if (state_.scissor != scissor) {
        [render_ setScissorRect:MTLScissorRect{scissor[0], scissor[1], scissor[2], scissor[3]}];
        state_.scissor = scissor;
    }
    return true;
}

void MetalCommandList::draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
    @autoreleasepool {
        if (!checkDraw() || vertexCount == 0 || instanceCount == 0 || !applyDraw()) { // Metal takes no count of 0
            return;
        }
        // The call with a base instance needs the family Apple3 ("Base vertex/instance drawing" in
        // https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf; that Mac2 has it is assumed). The simulator reports no
        // family above Apple2.
        if (firstInstance == 0) {
            [render_ drawPrimitives:pipeline_->primitive vertexStart:firstVertex vertexCount:vertexCount instanceCount:instanceCount];
            return;
        }
        [render_ drawPrimitives:pipeline_->primitive
                    vertexStart:firstVertex
                    vertexCount:vertexCount
                  instanceCount:instanceCount
                   baseInstance:firstInstance];
    }
}

void MetalCommandList::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                                   uint32_t firstInstance) {
    ENG_ASSERT_MSG(!pipeline_ || !pipeline_->vsHasMorphStorage || baseVertex == 0,
                   "morph meshes draw with base vertex 0 (SV_VertexID includes it on Metal)");
    @autoreleasepool {
        if (!checkDraw() || indexCount == 0 || instanceCount == 0) {
            return;
        }
        if (!index_.buffer) {
            report("drawIndexed without an index buffer; draw skipped");
            return;
        }
        const uint64_t size = indexType_ == IndexType::Uint32 ? 4 : 2;
        const uint64_t offset = index_.offset + firstIndex * size;
        if (offset % size != 0 || offset + indexCount * size > index_.buffer.length) {
            report(std::format("drawIndexed: {} indices at byte {} of a {}-byte index buffer; draw skipped", indexCount, offset,
                               static_cast<uint64_t>(index_.buffer.length)));
            return;
        }
        if (!applyDraw()) {
            return;
        }
        const MTLIndexType type = size == 4 ? MTLIndexTypeUInt32 : MTLIndexTypeUInt16;
        if (baseVertex == 0 && firstInstance == 0) { // as in draw()
            [render_ drawIndexedPrimitives:pipeline_->primitive
                                indexCount:indexCount
                                 indexType:type
                               indexBuffer:index_.buffer
                         indexBufferOffset:offset
                             instanceCount:instanceCount];
            return;
        }
        [render_ drawIndexedPrimitives:pipeline_->primitive
                            indexCount:indexCount
                             indexType:type
                           indexBuffer:index_.buffer
                     indexBufferOffset:offset
                         instanceCount:instanceCount
                            baseVertex:baseVertex
                          baseInstance:firstInstance];
    }
}

void MetalCommandList::generateMips(TextureHandle texture) {
    ENG_ASSERT_MSG(!inRenderPass(), "generateMips inside a render pass");
    const Texture* t = dev_.textures().get(texture.id);
    if (!t) {
        return;
    }
    ENG_ASSERT_MSG(any(t->desc.usage, TextureUsage::GenerateMips), "generateMips needs TextureUsage::GenerateMips");
    if (t->desc.mipLevels < 2) {
        return; // Metal refuses a texture with one level
    }
    @autoreleasepool {
        if (!blit_) {
            endEncoder();
            blit_ = [commands_ blitCommandEncoder];
        }
        [blit_ generateMipmapsForTexture:t->texture];
    }
}

} // namespace eng::rhi::metal
