// D3D12 command recording (plan F7 Task 2, 3): legacy barriers from the tracked state, render passes as
// OMSetRenderTargets + clears / discards, draws. setBindGroup and the state a draw applies: D3D12BindGroups.cpp; dispatch and
// buffer barriers: D3D12Compute.cpp;
// generateMips: D3D12Mips.cpp.
#include "D3D12Common.h"

#include "core/Assert.h"

#include <algorithm>
#include <vector>

namespace eng::rhi::d3d12 {

D3D12_RESOURCE_STATES toD3D12State(ResourceState s, bool depth) {
    switch (s) {
    case ResourceState::Undefined: return D3D12_RESOURCE_STATE_COMMON;
    case ResourceState::RenderTarget: return D3D12_RESOURCE_STATE_RENDER_TARGET;
    case ResourceState::DepthWrite: return D3D12_RESOURCE_STATE_DEPTH_WRITE;
    case ResourceState::ShaderRead:
        return D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE |
               (depth ? D3D12_RESOURCE_STATE_DEPTH_READ : D3D12_RESOURCE_STATE_COMMON);
    case ResourceState::CopySrc: return D3D12_RESOURCE_STATE_COPY_SOURCE;
    case ResourceState::CopyDst: return D3D12_RESOURCE_STATE_COPY_DEST;
    case ResourceState::Present: return D3D12_RESOURCE_STATE_PRESENT;
    case ResourceState::ComputeRead: return D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    case ResourceState::ComputeWrite: return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    }
    return D3D12_RESOURCE_STATE_COMMON;
}

namespace {

D3D12_RESOURCE_BARRIER transitionBarrier(ID3D12Resource* r, UINT subresource, D3D12_RESOURCE_STATES before,
                                         D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = r;
    b.Transition.Subresource = subresource;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    return b;
}

} // namespace

void D3D12Device::transitionSubresource(Texture& t, uint32_t mip, uint32_t layer, D3D12_RESOURCE_STATES after,
                                        std::vector<D3D12_RESOURCE_BARRIER>& out) {
    const uint32_t sub = layer * t.desc.mipLevels + mip;
    if (t.states[sub] == after) {
        return;
    }
    for (uint32_t plane = 0; plane < t.planes; ++plane) {
        out.push_back(transitionBarrier(t.resource, sub + plane * static_cast<uint32_t>(t.states.size()), t.states[sub], after));
    }
    t.states[sub] = after;
}

void D3D12Device::transition(Texture& t, D3D12_RESOURCE_STATES after, std::vector<D3D12_RESOURCE_BARRIER>& out) {
    const bool uniform = std::all_of(t.states.begin(), t.states.end(), [&](auto s) { return s == t.states.front(); });
    if (uniform) {
        if (t.states.front() != after) {
            out.push_back(transitionBarrier(t.resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, t.states.front(), after));
            std::fill(t.states.begin(), t.states.end(), after);
        }
        return;
    }
    for (uint32_t layer = 0; layer < t.desc.arrayLayers; ++layer) {
        for (uint32_t mip = 0; mip < t.desc.mipLevels; ++mip) {
            transitionSubresource(t, mip, layer, after, out);
        }
    }
}

void D3D12CommandList::begin(ID3D12GraphicsCommandList* cmd) {
    cmd_ = cmd;
    inRenderPass_ = false;
    pipeline_ = {};
    pipelineStale_ = false;
    root_.reset();
    bound_ = {};
    computeBound_ = {};
    vertexBuffers_ = {};
    vertexBuffersStale_ = false;
    viewport_ = {};
    scissor_ = {};
    if (cmd_) {
        ID3D12DescriptorHeap* heaps[] = {dev_.viewHeap().heap(), dev_.samplerHeap().heap()};
        cmd_->SetDescriptorHeaps(2, heaps);
    }
}

void D3D12CommandList::barrier(std::span<const TextureBarrier> barriers) {
    if (!cmd_) {
        return;
    }
    // TextureBarrier::before is advisory: the tracker knows the real state, and a transition never discards contents.
    // after == Undefined asks for nothing.
    std::vector<D3D12_RESOURCE_BARRIER> native;
    const auto flush = [&] {
        if (!native.empty()) {
            cmd_->ResourceBarrier(static_cast<UINT>(native.size()), native.data());
            native.clear();
        }
    };
    for (const TextureBarrier& tb : barriers) {
        Texture* t = dev_.textures().get(tb.texture.id);
        if (!t || tb.after == ResourceState::Undefined) {
            continue;
        }
        // The debug layer warns about two barriers on one subresource in a call: a texture listed twice starts a new one.
        if (std::any_of(native.begin(), native.end(), [&](const auto& n) { return n.Transition.pResource == t->resource; })) {
            flush();
        }
        const size_t transitions = native.size();
        D3D12Device::transition(*t, toD3D12State(tb.after, isDepthFormat(t->desc.format)), native);
        if (tb.after == ResourceState::ComputeWrite) {
            t->written = true; // by foreign code (Foreign.h)
            if (native.size() == transitions) { // two writers in a row
                D3D12_RESOURCE_BARRIER uav{};
                uav.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                uav.UAV.pResource = t->resource;
                native.push_back(uav);
            }
        }
    }
    flush();
    dev_.drainMessages();
}

void D3D12CommandList::beginRenderPass(const RenderPassDesc& desc) {
    ENG_ASSERT_MSG(!inRenderPass_, "beginRenderPass inside a render pass");
    inRenderPass_ = true;
    resolves_.clear();
    const auto lookup = [this](TextureHandle h) {
        const Texture* t = dev_.textures().tryGet(h.id);
        return t ? AttachmentSamples{&t->desc, t->backBuffer != nullptr} : AttachmentSamples{};
    };
    if (!cmd_ || !samples_.begin(desc, lookup, "d3d12")) {
        return;
    }
    std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> rtvs;
    for (const ColorAttachment& c : desc.colors) {
        Texture* t = dev_.textures().get(c.texture.id);
        if (!t || t->rtvs.empty()) {
            continue;
        }
        const bool inRange = c.mipLevel < t->desc.mipLevels && c.arrayLayer < t->desc.arrayLayers;
        ENG_ASSERT_MSG(inRange, "beginRenderPass: attachment mip / layer out of range");
        if (!inRange) {
            continue;
        }
        const UINT sub = c.arrayLayer * t->desc.mipLevels + c.mipLevel;
        rtvs.push_back(t->rtvs[sub]);
        if (c.load == LoadOp::Clear) {
            cmd_->ClearRenderTargetView(rtvs.back(), c.clear, 0, nullptr);
        } else if (c.load == LoadOp::DontCare) {
            const D3D12_DISCARD_REGION region{0, nullptr, sub, 1};
            cmd_->DiscardResource(t->resource, &region);
        }
        t->written = true;
        if (c.resolve) {
            resolves_.emplace_back(c.texture, c.resolve);
        }
    }
    const D3D12_CPU_DESCRIPTOR_HANDLE* dsv = nullptr;
    if (desc.depth.texture) {
        if (Texture* t = dev_.textures().get(desc.depth.texture.id); t && t->dsv.ptr) {
            dsv = &t->dsv;
            if (desc.depth.load == LoadOp::Clear) {
                const D3D12_CLEAR_FLAGS flags =
                    t->planes > 1 ? D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL : D3D12_CLEAR_FLAG_DEPTH;
                cmd_->ClearDepthStencilView(t->dsv, flags, desc.depth.clearDepth, 0, 0, nullptr);
            } else if (desc.depth.load == LoadOp::DontCare) {
                cmd_->DiscardResource(t->resource, nullptr);
            }
            t->written = true;
        }
    }
    cmd_->OMSetRenderTargets(static_cast<UINT>(rtvs.size()), rtvs.data(), FALSE, dsv);
    dev_.drainMessages();
}

void D3D12CommandList::endRenderPass() {
    ENG_ASSERT_MSG(inRenderPass_, "endRenderPass without beginRenderPass");
    inRenderPass_ = false;
    samples_.end();
    for (const auto& [from, to] : resolves_) {
        Texture *src = dev_.textures().get(from.id), *dst = dev_.textures().get(to.id);
        if (!src || !dst) {
            continue;
        }
        // Subresource 0 of both, from the state that the caller's barriers gave it and back to it.
        const auto transition = [&](bool begin) {
            D3D12_RESOURCE_BARRIER b[2]{};
            UINT n = 0;
            const auto add = [&](const Texture& t, D3D12_RESOURCE_STATES during) {
                if (t.states[0] != during) {
                    b[n].Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                    b[n].Transition = {t.resource, 0, begin ? t.states[0] : during, begin ? during : t.states[0]};
                    ++n;
                }
            };
            add(*src, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
            add(*dst, D3D12_RESOURCE_STATE_RESOLVE_DEST);
            cmd_->ResourceBarrier(n, b);
        };
        transition(true);
        cmd_->ResolveSubresource(dst->resource, 0, src->resource, 0, dst->format);
        transition(false);
        dst->written = true;
    }
    if (!resolves_.empty()) {
        resolves_.clear();
        dev_.drainMessages();
    }
}

bool D3D12CommandList::samplesFit() {
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    return p ? samples_.draw(p->samples, p->name, "d3d12") : !samples_.refused();
}

void D3D12CommandList::setPipeline(PipelineHandle pipeline) {
    if (!dev_.pipelines().get(pipeline.id)) {
        return;
    }
    computeBound_ = {}; // Rhi.h dispatch: after any setPipeline the compute bind groups are set again
    if (pipeline != pipeline_) {
        pipeline_ = pipeline;
        pipelineStale_ = true;
        vertexBuffersStale_ = true; // the strides come from the pipeline
    }
}

void D3D12CommandList::setVertexBuffer(uint32_t slot, BufferHandle buffer, uint64_t offset) {
    Buffer* b = dev_.buffers().get(buffer.id);
    if (!cmd_ || !b) {
        return;
    }
    if (slot >= kMaxVertexBuffers || offset >= b->size) {
        dev_.reportValidation("setVertexBuffer: slot or offset out of range");
        return;
    }
    D3D12_VERTEX_BUFFER_VIEW& v = vertexBuffers_[slot];
    v.BufferLocation = dev_.resolveBuffer(*b)->GetGPUVirtualAddress() + offset;
    v.SizeInBytes = static_cast<UINT>(b->size - offset);
    vertexBuffersStale_ = true;
}

void D3D12CommandList::setIndexBuffer(BufferHandle buffer, IndexType type, uint64_t offset) {
    Buffer* b = dev_.buffers().get(buffer.id);
    if (!cmd_ || !b) {
        return;
    }
    if (offset >= b->size) {
        dev_.reportValidation("setIndexBuffer: offset past the buffer");
        return;
    }
    D3D12_INDEX_BUFFER_VIEW v{};
    v.BufferLocation = b->resource->GetGPUVirtualAddress() + offset;
    v.SizeInBytes = static_cast<UINT>(b->size - offset);
    v.Format = type == IndexType::Uint16 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
    cmd_->IASetIndexBuffer(&v);
}

void D3D12CommandList::setViewport(const Viewport& v) {
    if (cmd_) {
        viewport_ = {v.x, v.y, v.width, v.height, v.minDepth, v.maxDepth};
        cmd_->RSSetViewports(1, &viewport_);
    }
}

void D3D12CommandList::setScissor(const Rect& r) {
    if (cmd_) {
        scissor_ = {r.x, r.y, r.x + static_cast<LONG>(r.width), r.y + static_cast<LONG>(r.height)};
        cmd_->RSSetScissorRects(1, &scissor_);
    }
}

void D3D12CommandList::draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
    if (samplesFit() && applyState()) {
        cmd_->DrawInstanced(vertexCount, instanceCount, firstVertex, firstInstance);
    }
    dev_.drainMessages();
}

void D3D12CommandList::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t baseVertex,
                                   uint32_t firstInstance) {
    if (const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr) {
        ENG_ASSERT_MSG(!p->vsHasMorphStorage || baseVertex == 0,
                       "morph meshes draw with base vertex 0 (SV_VertexID includes it on Vulkan)");
    }
    if (samplesFit() && applyState()) {
        cmd_->DrawIndexedInstanced(indexCount, instanceCount, firstIndex, baseVertex, firstInstance);
    }
    dev_.drainMessages();
}

} // namespace eng::rhi::d3d12
