// D3D12 bind groups (plan F7 Task 3). createBindGroup writes the group's descriptors once. setBindGroup resolves the
// buffers to GPU addresses (a dynamic buffer: the copy of the open frame, which updateBuffer writes in place) and keeps
// the group per space; the root arguments are set by the next draw (applyState), because a new root signature clears them
// all while Vulkan and D3D11 keep the groups of compatible spaces.
#include "D3D12Common.h"

#include <algorithm>
#include <format>

namespace eng::rhi::d3d12 {

namespace {

constexpr uint64_t kConstantsAlign = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT; // 256
constexpr uint64_t kStorageAlign = 4; // of a root SRV / UAV address

const char* stagesText(const BindGroupLayoutEntry& e) {
    constexpr const char* kText[kVisibilities] = {"vertex", "pixel", "vertex and pixel"};
    return e.stages[kStageCompute].used ? "compute" : kText[visibilityOf(e)];
}

// Empty if `group` can be bound where the pipeline expects `pipe`; otherwise the first difference (the D3D11 texts).
std::string layoutDifference(const BindGroupLayout& pipe, const BindGroupLayout& group) {
    if (pipe.entries.size() != group.entries.size()) {
        return std::format("{} resources in the group, {} in the pipeline", group.entries.size(), pipe.entries.size());
    }
    for (size_t i = 0; i < pipe.entries.size(); ++i) {
        const BindGroupLayoutEntry& a = pipe.entries[i];
        const BindGroupLayoutEntry& b = group.entries[i];
        if (a.name != b.name || a.kind != b.kind || a.index != b.index || a.arraySize != b.arraySize) {
            return std::format("group has {} ({}), pipeline has {} ({})", b.name, bindingKindName(b.kind), a.name,
                               bindingKindName(a.kind));
        }
        if (visibilityOf(a) != visibilityOf(b) || a.stages[kStageCompute].used != b.stages[kStageCompute].used) {
            return std::format("{} stages: group {}, pipeline {}", a.name, stagesText(b), stagesText(a));
        }
        if (b.sizeBytes < a.sizeBytes) { // createBindGroup checked the buffer for the group's size only (a root CBV has none)
            return std::format("{} is {} bytes in the group, {} in the pipeline", a.name, b.sizeBytes, a.sizeBytes);
        }
    }
    return {};
}

} // namespace

std::shared_ptr<const BindGroupLayout> D3D12Device::internLayout(BindGroupLayout&& layout) {
    const auto it = std::find_if(layouts_.begin(), layouts_.end(), [&](const auto& l) {
        return l->space == layout.space && layoutDifference(*l, layout).empty() &&
               std::equal(l->entries.begin(), l->entries.end(), layout.entries.begin(),
                          [](const auto& a, const auto& b) { return a.sizeBytes == b.sizeBytes; });
    });
    if (it != layouts_.end()) {
        return *it;
    }
    return layouts_.emplace_back(std::make_shared<const BindGroupLayout>(std::move(layout)));
}

Result<BindGroupHandle> D3D12Device::createBindGroup(const BindGroupDesc& desc) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    const Pipeline* p = pipelines_.tryGet(desc.pipeline.id);
    if (!p) {
        return std::unexpected(Error{kExitUsage, "d3d12: createBindGroup with an invalid pipeline handle"});
    }
    const auto lit = std::find_if(p->layouts.begin(), p->layouts.end(), [&](const auto& l) { return l->space == desc.space; });
    const BindGroupLayout empty{desc.space, {}};
    const BindGroupLayout& layout = lit != p->layouts.end() ? **lit : empty;
    auto match = matchBindGroupEntries(layout, desc);
    if (!match) {
        return std::unexpected(match.error());
    }
    if (layout.entries.empty()) {
        return std::unexpected(
            Error{kExitUsage, std::format("bind group space {}: the pipeline has no resources in this space", desc.space)});
    }
    const auto fail = [&](const BindGroupLayoutEntry& e, const std::string& what) {
        return std::unexpected(Error{kExitUsage, std::format("bind group space {} entry {}: {}", desc.space, e.name, what)});
    };
    BindGroup g;
    g.layout = *lit;
    g.buffers.resize(layout.entries.size());
    std::vector<D3D12_CPU_DESCRIPTOR_HANDLE> views[kVisibilities];
    std::vector<D3D12_SAMPLER_DESC> samplers[kVisibilities];
    for (size_t i = 0; i < layout.entries.size(); ++i) {
        const BindGroupLayoutEntry& e = layout.entries[i];
        const auto& res = desc.entries[(*match)[i]].resource;
        if (e.arraySize != 1) {
            return std::unexpected(Error{kExitUsage, std::format("bind group space {}: {} is an array (not supported "
                                                                 "by the F2 RHI)",
                                                                 desc.space, e.name)});
        }
        if (const auto* bb = std::get_if<BufferBinding>(&res)) {
            const Buffer* b = buffers_.tryGet(bb->buffer.id);
            const bool uniform = e.kind == BindingKind::UniformBuffer;
            if (!b || !any(b->usage, uniform ? BufferUsage::Uniform : BufferUsage::Storage)) {
                return fail(e, std::format("invalid buffer or buffer without {} usage", bindingKindName(e.kind)));
            }
            const uint64_t align = uniform ? kConstantsAlign : kStorageAlign;
            if (bb->offset >= b->size || bb->offset % align != 0) {
                return fail(e, std::format("offset {} not aligned to {} or past the buffer", bb->offset, align));
            }
            // A root CBV has no size, so the hardware does not bound the shader's reads.
            if (uniform && bb->offset + e.sizeBytes > b->allocBytes) {
                return fail(e, std::format("the shader reads {} bytes at offset {} of a {}-byte buffer", e.sizeBytes,
                                           bb->offset, b->size));
            }
            if (e.kind == BindingKind::StorageBufferRW && (b->dynamic || b->mapped)) {
                return fail(e, "a dynamic or host-visible buffer is not compute-writable");
            }
            g.buffers[i] = *bb;
        } else if (const auto* th = std::get_if<TextureHandle>(&res)) {
            const Texture* t = textures_.tryGet(th->id);
            if (!t || !t->srv.ptr) {
                return fail(e, "invalid texture or texture without Sampled usage");
            }
            views[visibilityOf(e)].push_back(t->srv);
            g.textures.push_back(*th);
        } else {
            const Sampler* s = samplers_.tryGet(std::get<SamplerHandle>(res).id);
            if (!s) {
                return fail(e, "invalid sampler");
            }
            samplers[visibilityOf(e)].push_back(s->desc);
        }
    }

    // One range for the group's texture tables, in visibility order; one shared table per sampler list.
    if (const auto count = static_cast<uint32_t>(g.textures.size()); count > 0) {
        auto first = viewHeap_.allocate(count);
        if (!first) {
            return std::unexpected(first.error());
        }
        g.firstView = *first;
        g.viewCount = count;
        uint32_t at = *first;
        for (uint32_t v = 0; v < kVisibilities; ++v) {
            g.textureTable[v] = viewHeap_.gpu(at);
            for (const D3D12_CPU_DESCRIPTOR_HANDLE srv : views[v]) {
                device_->CopyDescriptorsSimple(1, viewHeap_.cpu(at++), srv, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            }
        }
    }
    for (uint32_t v = 0; v < kVisibilities; ++v) {
        if (samplers[v].empty()) {
            continue;
        }
        auto table = samplerTables_.acquire(samplers[v]);
        if (!table) {
            releaseDescriptors(g, 0); // no command uses them yet
            return std::unexpected(table.error());
        }
        g.samplerTables[v] = *table;
        g.samplerTable[v] = samplerHeap_.gpu(*table);
    }
    drainMessages();
    return BindGroupHandle{bindGroups_.add(std::make_shared<const BindGroup>(std::move(g)))};
}

void D3D12Device::releaseDescriptors(const BindGroup& g, uint64_t serial) {
    viewHeap_.free(g.firstView, g.viewCount, serial);
    for (const uint32_t table : g.samplerTables) {
        if (table != kNoParameter) {
            samplerTables_.release(table, serial);
        }
    }
}

void D3D12CommandList::setBindGroup(uint32_t space, BindGroupHandle handle) {
    const auto* held = dev_.bindGroups().get(handle.id);
    if (!held) {
        return;
    }
    const BindGroup& g = **held;
    ENG_ASSERT_MSG(g.layout->space == space, "setBindGroup: the group was created for another space");
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    if (!p) {
        dev_.reportValidation(std::format("bind group space {} bound without a pipeline (setPipeline first); bind "
                                          "skipped",
                                          space));
        return;
    }
    const auto lit = std::find_if(p->layouts.begin(), p->layouts.end(), [&](const auto& l) { return l->space == space; });
    const std::string diff = lit == p->layouts.end() ? std::string("the pipeline has no resources in this space")
                             : *lit == g.layout      ? std::string()
                                                     : layoutDifference(**lit, *g.layout);
    if (!diff.empty()) {
        dev_.reportValidation(
            std::format("bind group space {} layout does not match pipeline ({}); bind skipped", space, diff));
        return;
    }
    if (!cmd_) {
        return;
    }
    BoundGroup& b = p->compute ? computeBound_[space] : bound_[space];
    if (b.group == *held) {
        return; // the addresses cannot change within a frame
    }
    std::vector<D3D12_GPU_VIRTUAL_ADDRESS> addresses(g.buffers.size(), 0);
    for (size_t i = 0; i < g.buffers.size(); ++i) {
        if (!g.buffers[i].buffer) {
            continue;
        }
        Buffer* buffer = dev_.buffers().tryGet(g.buffers[i].buffer.id);
        if (!buffer) {
            dev_.reportValidation(std::format("bind group space {}: the buffer of {} was destroyed; bind skipped", space,
                                              g.layout->entries[i].name));
            return;
        }
        addresses[i] = dev_.resolveBuffer(*buffer)->GetGPUVirtualAddress() + g.buffers[i].offset;
    }
    for (const TextureHandle t : g.textures) {
        if (!dev_.textures().tryGet(t.id)) {
            dev_.reportValidation(std::format("bind group space {}: a texture was destroyed; bind skipped", space));
            return;
        }
    }
    b.group = *held;
    b.addresses = std::move(addresses);
    b.stale = true;
}

void D3D12CommandList::setRootArguments(const RootLayout::Space& params, const BoundGroup& bound, bool compute) {
    const BindGroup& g = *bound.group;
    const auto cbv = compute ? &ID3D12GraphicsCommandList::SetComputeRootConstantBufferView
                             : &ID3D12GraphicsCommandList::SetGraphicsRootConstantBufferView;
    const auto srv = compute ? &ID3D12GraphicsCommandList::SetComputeRootShaderResourceView
                             : &ID3D12GraphicsCommandList::SetGraphicsRootShaderResourceView;
    const auto uav = compute ? &ID3D12GraphicsCommandList::SetComputeRootUnorderedAccessView
                             : &ID3D12GraphicsCommandList::SetGraphicsRootUnorderedAccessView;
    const auto table = compute ? &ID3D12GraphicsCommandList::SetComputeRootDescriptorTable
                               : &ID3D12GraphicsCommandList::SetGraphicsRootDescriptorTable;
    for (size_t i = 0; i < params.buffers.size(); ++i) {
        if (params.buffers[i] == kNoParameter) {
            continue;
        }
        const BindGroupLayoutEntry& e = g.layout->entries[i];
        if (e.kind == BindingKind::UniformBuffer) {
            (cmd_->*cbv)(params.buffers[i], bound.addresses[i]);
            continue;
        }
        const bool write = e.kind == BindingKind::StorageBufferRW;
        (cmd_->*(write ? uav : srv))(params.buffers[i], bound.addresses[i]);
        // The implicit promotion of this draw or dispatch: the next buffer barrier needs the real state.
        if (Buffer* b = dev_.buffers().tryGet(g.buffers[i].buffer.id); b && !b->mapped) {
            D3D12_RESOURCE_STATES& state = dev_.bufferState(*b);
            if (write) {
                state = state == D3D12_RESOURCE_STATE_COMMON ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : state;
            } else if (state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
                const Visibility v = visibilityOf(e);
                state |= v == kVisiblePixel ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
                         : compute || v == kVisibleVertex
                             ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE
                             : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            }
        }
    }
    for (uint32_t v = 0; v < kVisibilities; ++v) {
        if (params.textures[v] != kNoParameter) {
            (cmd_->*table)(params.textures[v], g.textureTable[v]);
        }
        if (params.samplers[v] != kNoParameter) {
            (cmd_->*table)(params.samplers[v], g.samplerTable[v]);
        }
    }
}

// Before a draw: pipeline state, stale root arguments, vertex buffers. False (and a validation error) when the pipeline
// or one of its groups is missing: the draw is skipped.
bool D3D12CommandList::applyState() {
    if (!cmd_) {
        return false;
    }
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    if (!p) {
        dev_.reportValidation("draw without a pipeline (setPipeline first); draw skipped");
        return false;
    }
    if (p->compute) {
        dev_.reportValidation("draw with a compute pipeline (setPipeline first); draw skipped");
        return false;
    }
    if (pipelineStale_) {
        cmd_->SetPipelineState(p->state.Get());
        cmd_->IASetPrimitiveTopology(p->topology);
        if (root_ != p->root) {
            cmd_->SetGraphicsRootSignature(p->root->signature.Get());
            root_ = p->root;
            for (BoundGroup& b : bound_) {
                b.stale = true; // a new root signature clears every root argument
            }
        }
        for (size_t s = 0; s < p->layouts.size(); ++s) {
            // The root signature does not hold the cbuffer sizes: another layout is checked again below.
            BoundGroup& b = bound_[p->root->spaces[s].space];
            b.stale = b.stale || (b.group && b.group->layout != p->layouts[s]);
        }
        pipelineStale_ = false;
    }
    for (size_t s = 0; s < p->layouts.size(); ++s) {
        const RootLayout::Space& params = p->root->spaces[s];
        BoundGroup& b = bound_[params.space];
        if (b.group && !b.stale) {
            continue;
        }
        if (!b.group || (b.group->layout != p->layouts[s] && !layoutDifference(*p->layouts[s], *b.group->layout).empty())) {
            dev_.reportValidation(std::format("bind group space {}: no group that matches the pipeline is bound; draw "
                                              "skipped",
                                              params.space));
            return false;
        }
        setRootArguments(params, b, false);
        ++drawRootArgumentSets_;
        b.stale = false;
    }
    if (vertexBuffersStale_) {
        // The stride is part of the RHI pipeline.
        for (size_t slot = 0; slot < p->strides.size(); ++slot) {
            vertexBuffers_[slot].StrideInBytes = p->strides[slot];
        }
        if (!p->strides.empty()) {
            cmd_->IASetVertexBuffers(0, static_cast<UINT>(p->strides.size()), vertexBuffers_.data());
        }
        vertexBuffersStale_ = false;
    }
    return true;
}

} // namespace eng::rhi::d3d12
