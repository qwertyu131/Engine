// D3D11 compute (plan F6b Task 2): compute pipelines and dispatch; buffer barriers are no-ops.
//
// D3D11 refuses to bind a buffer as an SRV while it is bound as a UAV (and the other way round) with a debug-layer
// warning, so nothing stays bound to the CS stage between dispatches: setBindGroup keeps the group's views, dispatch
// binds them, runs, and unbinds the UAVs and SRVs. When a group writes a buffer, the VS / PS
// shader-resource slots are cleared first (an earlier pass may still read that buffer there).
#include "D3D11Common.h"

#include "core/Assert.h"
#include "core/Log.h"

#include <algorithm>

namespace eng::rhi::d3d11 {

namespace {

constexpr uint32_t kMaxGroupCount = D3D11_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION; // 65535

} // namespace

Result<PipelineHandle> D3D11Device::createComputePipeline(const ComputePipelineDesc& desc) {
    const Shader* cs = shaders_.tryGet(desc.cs.id);
    if (!cs || cs->stage != ShaderStage::Compute) {
        return std::unexpected(Error{kExitUsage, "d3d11: createComputePipeline needs a compute shader"});
    }
    // As createGraphicsPipeline: an SM 5.0 blob on a T0 device was never handed to the driver (createShader).
    if (cs->requiredTier > caps_.tier) {
        return std::unexpected(Error{kExitNoBackend, "pipeline needs TIER " + std::to_string(cs->requiredTier) +
                                                         ", device is TIER " + std::to_string(caps_.tier)});
    }
    if (!caps_.computeShaders) {
        return std::unexpected(Error{kExitUsage, "d3d11: this device has no compute shaders (DeviceCaps::computeShaders)"});
    }
    auto bgl = deriveBindGroupLayouts(cs->reflection);
    if (!bgl) {
        return std::unexpected(Error{bgl.error().exitCode, "d3d11: " + bgl.error().message});
    }
    Pipeline p;
    p.cs = cs->cs;
    p.bindGroupLayouts = std::move(*bgl);
    if (!desc.debugName.empty()) {
        p.cs->SetPrivateData(WKPDID_D3DDebugObjectName, static_cast<UINT>(desc.debugName.size()), desc.debugName.data());
    }
    return PipelineHandle{pipelines_.add(std::move(p))};
}

void D3D11CommandList::barrier(std::span<const BufferBarrier>) {
    ENG_ASSERT_MSG(!inRenderPass_, "buffer barrier inside a render pass");
}

void D3D11CommandList::setComputeGroup(const BindGroup& group) {
    ComputeGroup out;
    out.space = group.space;
    for (const BindGroup::Slot& s : group.slots) {
        ComputeSlot c;
        c.registerClass = s.registerClass;
        c.slot = s.slot;
        if (const auto* bb = std::get_if<BufferBinding>(&s.resource)) {
            const Buffer* b = dev_.buffers().tryGet(bb->buffer.id);
            if (!b) {
                ENG_LOG_ERROR("d3d11: setBindGroup space {}: a buffer was destroyed", group.space);
                continue;
            }
            if (s.registerClass == 'b') {
                c.range = constantRange(*b, *bb, s.sizeBytes);
                c.constants = b->buffer;
            } else if (s.registerClass == 't') {
                c.srv = b->srv;
            } else {
                c.uav = b->uav;
            }
        } else if (const auto* th = std::get_if<TextureHandle>(&s.resource)) {
            if (const Texture* t = dev_.textures().tryGet(th->id)) {
                c.srv = t->srv;
            }
        } else if (const Sampler* sm = dev_.samplers().tryGet(std::get<SamplerHandle>(s.resource).id)) {
            c.sampler = sm->sampler;
        }
        out.slots.push_back(std::move(c));
    }
    const auto it = std::find_if(computeGroups_.begin(), computeGroups_.end(),
                                 [&](const ComputeGroup& g) { return g.space == out.space; });
    if (it != computeGroups_.end()) {
        *it = std::move(out);
    } else {
        computeGroups_.push_back(std::move(out));
    }
}

void D3D11CommandList::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    ENG_ASSERT_MSG(!inRenderPass_, "dispatch inside a render pass");
    ENG_ASSERT_MSG(x >= 1 && y >= 1 && z >= 1 && x <= kMaxGroupCount && y <= kMaxGroupCount && z <= kMaxGroupCount,
                   "dispatch: group counts must be 1..65535");
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    if (!p || !p->cs) {
        dev_.reportValidation("dispatch without a compute pipeline (setPipeline first); dispatch skipped");
        return;
    }
    for (const BindGroupLayout& l : p->bindGroupLayouts) {
        if (std::none_of(computeGroups_.begin(), computeGroups_.end(),
                         [&](const ComputeGroup& g) { return g.space == l.space; })) {
            dev_.reportValidation("dispatch: bind group space " + std::to_string(l.space) + " is not set; dispatch skipped");
            return;
        }
    }
    dev_.flushTransient(); // transient uniforms written since the last draw / dispatch
    ID3D11DeviceContext1* ctx = dev_.context();
    // Before the UAVs are bound: no VS / PS slot may still hold one of the written buffers.
    const bool writes = std::any_of(p->bindGroupLayouts.begin(), p->bindGroupLayouts.end(), [](const BindGroupLayout& l) {
        return std::any_of(l.entries.begin(), l.entries.end(),
                           [](const BindGroupLayoutEntry& e) { return e.kind == BindingKind::StorageBufferRW; });
    });
    ID3D11ShaderResourceView* noSrvs[D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT] = {};
    if (writes) {
        ctx->VSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, noSrvs);
        ctx->PSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, noSrvs);
    }
    for (const ComputeGroup& g : computeGroups_) {
        for (const ComputeSlot& s : g.slots) {
            if (s.registerClass == 'b') {
                ctx->CSSetConstantBuffers1(s.slot, 1, s.constants.GetAddressOf(), s.range.whole ? nullptr : &s.range.first,
                                           s.range.whole ? nullptr : &s.range.count);
            } else if (s.registerClass == 't') {
                ctx->CSSetShaderResources(s.slot, 1, s.srv.GetAddressOf());
            } else if (s.registerClass == 'u') {
                ctx->CSSetUnorderedAccessViews(s.slot, 1, s.uav.GetAddressOf(), nullptr);
            } else {
                ctx->CSSetSamplers(s.slot, 1, s.sampler.GetAddressOf());
            }
        }
    }
    ctx->Dispatch(x, y, z);
    if (writes) {
        ID3D11UnorderedAccessView* noUavs[D3D11_PS_CS_UAV_REGISTER_COUNT] = {};
        ctx->CSSetUnorderedAccessViews(0, D3D11_PS_CS_UAV_REGISTER_COUNT, noUavs, nullptr);
    }
    ctx->CSSetShaderResources(0, D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT, noSrvs);
    dev_.drainMessages();
}

} // namespace eng::rhi::d3d11
