// WebGPU command recording (plan F10 Task 9). setBindGroup and the groups of a draw: WgpuBindGroups.cpp.
#include "WgpuCommon.h"

#include "core/Assert.h"

#include <algorithm>
#include <format>

namespace eng::rhi::webgpu {

void WgpuCommandList::begin(WGPUCommandEncoder encoder) {
    pass_.reset();
    encoder_ = encoder;
    inRenderPass_ = false;
    pipeline_ = {};
    bound_ = {};
    computeBound_ = {};
    vertexBuffers_ = {};
    index_ = {};
    viewport_.reset();
    scissor_.reset();
    pipelineStale_ = vertexBuffersStale_ = indexStale_ = viewportStale_ = scissorStale_ = false;
    staleSpaces_ = 0;
    set_ = {};
}

void WgpuCommandList::barrier(std::span<const TextureBarrier> barriers) {
    for (const TextureBarrier& b : barriers) {
        const Texture* t = dev_.textures().get(b.texture.id);
        if (!t || !encoder_) {
            continue;
        }
        const auto need = [&](TextureUsage usage, const char* text) {
            if (!any(t->desc.usage, usage)) {
                dev_.reportValidation(std::format("barrier of texture {} to {}", t->desc.debugName, text));
            }
        };
        switch (b.after) {
        case ResourceState::RenderTarget: need(TextureUsage::RenderTarget, "RenderTarget without RenderTarget usage"); break;
        case ResourceState::DepthWrite: need(TextureUsage::DepthStencil, "DepthWrite without DepthStencil usage"); break;
        case ResourceState::ShaderRead:
            need(TextureUsage::Sampled | TextureUsage::Storage, "ShaderRead without Sampled usage");
            break;
        case ResourceState::CopySrc: need(TextureUsage::CopySrc, "CopySrc without CopySrc usage"); break;
        case ResourceState::CopyDst: need(TextureUsage::CopyDst, "CopyDst without CopyDst usage"); break;
        case ResourceState::ComputeRead: need(TextureUsage::Sampled, "ComputeRead without Sampled usage"); break;
        case ResourceState::ComputeWrite: need(TextureUsage::Storage, "ComputeWrite without Storage usage"); break;
        case ResourceState::Undefined:
        case ResourceState::Present: break;
        }
    }
}

void WgpuCommandList::barrier(std::span<const BufferBarrier>) {}

void WgpuCommandList::beginRenderPass(const RenderPassDesc& desc) {
    ENG_ASSERT_MSG(!inRenderPass_, "beginRenderPass inside a render pass");
    inRenderPass_ = true;
    if (!encoder_) {
        return;
    }
    const auto lookup = [this](TextureHandle h) {
        const Texture* t = dev_.textures().tryGet(h.id);
        return t ? AttachmentSamples{&t->desc, dev_.isSwapchainImage(h)} : AttachmentSamples{};
    };
    if (!samples_.begin(desc, lookup, "webgpu")) {
        return;
    }
    passWidth_ = passHeight_ = UINT32_MAX;
    const auto attachment = [&](TextureHandle handle, uint32_t mip, uint32_t layer) -> WGPUTextureView {
        Texture* t = dev_.textures().get(handle.id);
        if (!t) {
            return nullptr;
        }
        const bool inRange = mip < t->desc.mipLevels && layer < t->desc.arrayLayers;
        ENG_ASSERT_MSG(inRange, "beginRenderPass: attachment mip / layer out of range");
        if (!inRange) {
            return nullptr;
        }
        passWidth_ = std::min(passWidth_, std::max(1u, t->desc.width >> mip));
        passHeight_ = std::min(passHeight_, std::max(1u, t->desc.height >> mip));
        t->written = true;
        return dev_.levelView(*t, mip, layer);
    };
    // There is no "don't care": a clear is what tile-based GPUs want, and the contents are defined.
    const auto loadOp = [](LoadOp o) { return o == LoadOp::Load ? WGPULoadOp_Load : WGPULoadOp_Clear; };
    const auto storeOp = [](StoreOp o) { return o == StoreOp::Store ? WGPUStoreOp_Store : WGPUStoreOp_Discard; };
    std::vector<WGPURenderPassColorAttachment> colors;
    for (const ColorAttachment& c : desc.colors) {
        WGPURenderPassColorAttachment a = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
        a.view = attachment(c.texture, c.mipLevel, c.arrayLayer);
        a.loadOp = loadOp(c.load);
        a.storeOp = storeOp(c.store);
        a.clearValue = {c.clear[0], c.clear[1], c.clear[2], c.clear[3]};
        a.resolveTarget = c.resolve ? attachment(c.resolve, 0, 0) : nullptr;
        colors.push_back(a);
    }
    WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
    if (desc.depth.texture) {
        depth.view = attachment(desc.depth.texture, 0, 0);
        depth.depthLoadOp = loadOp(desc.depth.load);
        depth.depthStoreOp = storeOp(desc.depth.store);
        depth.depthClearValue = desc.depth.clearDepth;
        if (depth.view && dev_.textures().get(desc.depth.texture.id)->desc.format == Format::D24_UNORM_S8_UINT) {
            depth.stencilLoadOp = depth.depthLoadOp;
            depth.stencilStoreOp = depth.depthStoreOp;
        }
    }
    WGPURenderPassDescriptor pd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    pd.colorAttachmentCount = colors.size();
    pd.colorAttachments = colors.data();
    pd.depthStencilAttachment = depth.view ? &depth : nullptr;
    pass_ = RenderPassRef(wgpuCommandEncoderBeginRenderPass(encoder_, &pd));
    pipelineStale_ = vertexBuffersStale_ = indexStale_ = viewportStale_ = scissorStale_ = true;
    staleSpaces_ = ~0u;
    set_ = {};
}

void WgpuCommandList::endRenderPass() {
    ENG_ASSERT_MSG(inRenderPass_, "endRenderPass without beginRenderPass");
    inRenderPass_ = false;
    samples_.end();
    if (pass_) {
        wgpuRenderPassEncoderEnd(pass_.get());
        pass_.reset();
    }
}

void WgpuCommandList::setPipeline(PipelineHandle pipeline) {
    computeBound_ = {}; // Rhi.h dispatch: compute bind groups are set again after any setPipeline
    if (!dev_.pipelines().get(pipeline.id) || pipeline == pipeline_) {
        return;
    }
    pipeline_ = pipeline;
    pipelineStale_ = true;
    staleSpaces_ = ~0u; // the layouts may differ
}

void WgpuCommandList::setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) {
    const Buffer* b = dev_.buffers().get(buffer.id);
    if (!b) {
        return;
    }
    if (slot >= kMaxVertexBuffers || offset >= b->size) {
        dev_.reportValidation("setVertexBuffer: slot or offset out of range");
        return;
    }
    vertexBuffers_[slot] = {b->buffer.get(), offset};
    vertexBuffersStale_ = true;
}

void WgpuCommandList::setIndexBuffer(BufferHandle buffer, IndexType type, uint64_t offset) {
    const Buffer* b = dev_.buffers().get(buffer.id);
    if (!b) {
        return;
    }
    if (offset >= b->size) {
        dev_.reportValidation("setIndexBuffer: offset past the buffer");
        return;
    }
    index_ = {b->buffer.get(), type == IndexType::Uint16 ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32, offset};
    indexStale_ = true;
}

void WgpuCommandList::setViewport(const Viewport& v) {
    viewport_ = v;
    viewportStale_ = true;
}

void WgpuCommandList::setScissor(const Rect& r) {
    scissor_ = r;
    scissorStale_ = true;
}

bool WgpuCommandList::applyState() {
    if (!encoder_) {
        return false;
    }
    const Pipeline* bound = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    if (bound ? !samples_.draw(bound->samples, bound->name, "webgpu") : samples_.refused()) {
        return false;
    }
    if (!pass_) {
        dev_.reportValidation("draw outside a render pass; draw skipped");
        return false;
    }
    if (pipeline_) { // without one the API reports the draw
        const Pipeline* p = dev_.pipelines().tryGet(pipeline_.id);
        if (!p) {
            dev_.reportValidation("draw with a destroyed pipeline; draw skipped");
            return false;
        }
        if (!p->render) {
            dev_.reportValidation("draw with a compute pipeline; draw skipped");
            return false;
        }
        if (pipelineStale_) {
            wgpuRenderPassEncoderSetPipeline(pass_.get(), p->render.get());
            pipelineStale_ = false;
        }
        if (staleSpaces_ != 0 && !applyBindGroups(*p)) {
            return false;
        }
    }
    if (vertexBuffersStale_) {
        for (uint32_t slot = 0; slot < kMaxVertexBuffers; ++slot) {
            if (const VertexBuffer& b = vertexBuffers_[slot]; b.buffer) {
                wgpuRenderPassEncoderSetVertexBuffer(pass_.get(), slot, b.buffer, b.offset, WGPU_WHOLE_SIZE);
            }
        }
        vertexBuffersStale_ = false;
    }
    if (viewportStale_ && viewport_) {
        const Viewport& v = *viewport_;
        wgpuRenderPassEncoderSetViewport(pass_.get(), v.x, v.y, v.width, v.height, v.minDepth, v.maxDepth);
    }
    if (scissorStale_ && scissor_) {
        // The API wants a rectangle inside the attachments; the RHI allows any.
        const auto clampTo = [](int64_t v, uint32_t size) { return static_cast<uint32_t>(std::clamp<int64_t>(v, 0, size)); };
        const Rect& r = *scissor_;
        const uint32_t x0 = clampTo(r.x, passWidth_), x1 = clampTo(int64_t(r.x) + r.width, passWidth_);
        const uint32_t y0 = clampTo(r.y, passHeight_), y1 = clampTo(int64_t(r.y) + r.height, passHeight_);
        wgpuRenderPassEncoderSetScissorRect(pass_.get(), x0, y0, x1 - x0, y1 - y0);
    }
    viewportStale_ = scissorStale_ = false;
    return true;
}

void WgpuCommandList::draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
    if (applyState()) {
        wgpuRenderPassEncoderDraw(pass_.get(), vertexCount, instanceCount, firstVertex, firstInstance);
    }
}

void WgpuCommandList::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                                  uint32_t firstInstance) {
    if (const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr) {
        ENG_ASSERT_MSG(!p->vsHasMorphStorage || baseVertex == 0,
                       "morph meshes draw with base vertex 0 (SV_VertexID includes it on Vulkan)");
    }
    if (!applyState()) {
        return;
    }
    if (indexStale_ && index_.buffer) {
        wgpuRenderPassEncoderSetIndexBuffer(pass_.get(), index_.buffer, index_.format, index_.offset, WGPU_WHOLE_SIZE);
        indexStale_ = false;
    }
    wgpuRenderPassEncoderDrawIndexed(pass_.get(), indexCount, instanceCount, firstIndex, baseVertex, firstInstance);
}

} // namespace eng::rhi::webgpu
