// D3D12 compute (plan F6b Task 2, written at the merge with plan F7): compute pipelines, dispatch, buffer barriers.
//
// A compute pipeline uses the root signature scheme of the graphics ones (D3D12RootSignature.cpp) on the compute root
// arguments, which D3D12 keeps apart from the graphics ones; the pipeline state is shared, so a draw after a dispatch
// sets its own again. Buffers have no state outside a command list (they decay to COMMON after each one), so a
// BufferBarrier's `before` is advisory: the state in the open list is known from the draws, dispatches and barriers
// recorded before it, and a buffer that a list has not used yet needs a transition only to be written.
#include "D3D12Common.h"

#include "core/Assert.h"

#include <algorithm>
#include <format>

namespace eng::rhi::d3d12 {

namespace {

constexpr uint32_t kMaxGroupCount = D3D12_CS_DISPATCH_MAX_THREAD_GROUPS_PER_DIMENSION; // 65535

} // namespace

D3D12_RESOURCE_STATES& D3D12Device::bufferState(Buffer& b) const {
    if (b.stateEpoch != frameEpoch_) {
        b.state = D3D12_RESOURCE_STATE_COMMON;
        b.stateEpoch = frameEpoch_;
    }
    return b.state;
}

Result<PipelineHandle> D3D12Device::createComputePipeline(const ComputePipelineDesc& desc) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    const Shader* cs = shaders_.tryGet(desc.cs.id);
    if (!cs || cs->stage != ShaderStage::Compute) {
        return std::unexpected(Error{kExitUsage, "d3d12: createComputePipeline needs a compute shader"});
    }
    auto layouts = deriveBindGroupLayouts(cs->reflection);
    if (!layouts) {
        return std::unexpected(Error{layouts.error().exitCode, "d3d12: " + layouts.error().message});
    }
    Pipeline p;
    p.compute = true;
    for (BindGroupLayout& l : *layouts) {
        if (l.space >= kMaxSpaces) {
            return std::unexpected(Error{kExitUsage, "d3d12: register space " + std::to_string(l.space) + " not supported"});
        }
        p.layouts.push_back(internLayout(std::move(l)));
    }
    auto root = rootLayoutFor(p.layouts);
    if (!root) {
        return std::unexpected(root.error());
    }
    p.root = *root;
    D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
    d.pRootSignature = p.root->signature.Get();
    d.CS = {cs->code.data(), cs->code.size()};
    if (const HRESULT hr = device_->CreateComputePipelineState(&d, IID_PPV_ARGS(&p.state)); FAILED(hr)) {
        return std::unexpected(hrError("CreateComputePipelineState", hr));
    }
    if (!desc.debugName.empty()) {
        p.state->SetPrivateData(WKPDID_D3DDebugObjectName, static_cast<UINT>(desc.debugName.size()), desc.debugName.data());
    }
    drainMessages();
    return PipelineHandle{pipelines_.add(std::move(p))};
}

void D3D12CommandList::barrier(std::span<const BufferBarrier> barriers) {
    ENG_ASSERT_MSG(!inRenderPass_, "buffer barrier inside a render pass");
    if (!cmd_) {
        return;
    }
    std::vector<D3D12_RESOURCE_BARRIER> native;
    const auto flush = [&] {
        if (!native.empty()) {
            cmd_->ResourceBarrier(static_cast<UINT>(native.size()), native.data());
            native.clear();
        }
    };
    for (const BufferBarrier& bb : barriers) {
        Buffer* b = dev_.buffers().get(bb.buffer.id);
        if (!b || b->dynamic || b->mapped) {
            continue; // an UPLOAD heap buffer stays in GENERIC_READ and is never written by a shader
        }
        D3D12_RESOURCE_STATES& state = dev_.bufferState(*b);
        const bool write = bb.after == BufferState::ShaderWrite;
        const D3D12_RESOURCE_STATES after =
            write ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS
                  : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        D3D12_RESOURCE_BARRIER n{};
        if (write && state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
            n.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV; // orders two dispatches
            n.UAV.pResource = b->resource;
        } else if (write || state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
            n.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            n.Transition.pResource = b->resource;
            n.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            n.Transition.StateBefore = state;
            n.Transition.StateAfter = after;
            state = after;
        } else {
            continue; // readable already, or COMMON: the reading draw promotes it
        }
        // As the texture barriers: a buffer listed twice starts a new call.
        if (std::any_of(native.begin(), native.end(), [&](const D3D12_RESOURCE_BARRIER& o) {
                return (o.Type == D3D12_RESOURCE_BARRIER_TYPE_UAV ? o.UAV.pResource : o.Transition.pResource) == b->resource;
            })) {
            flush();
        }
        native.push_back(n);
    }
    flush();
    dev_.drainMessages();
}

void D3D12CommandList::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    ENG_ASSERT_MSG(!inRenderPass_, "dispatch inside a render pass");
    ENG_ASSERT_MSG(x >= 1 && y >= 1 && z >= 1 && x <= kMaxGroupCount && y <= kMaxGroupCount && z <= kMaxGroupCount,
                   "dispatch: group counts must be 1..65535");
    if (!cmd_) {
        return;
    }
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    if (!p || !p->compute) {
        dev_.reportValidation("dispatch without a compute pipeline (setPipeline first); dispatch skipped");
        return;
    }
    for (const RootLayout::Space& s : p->root->spaces) {
        if (!computeBound_[s.space].group) {
            dev_.reportValidation(std::format("dispatch: bind group space {} is not set; dispatch skipped", s.space));
            return;
        }
    }
    if (pipelineStale_) {
        cmd_->SetPipelineState(p->state.Get());
        cmd_->SetComputeRootSignature(p->root->signature.Get()); // clears every compute root argument
        for (BoundGroup& b : computeBound_) {
            b.stale = true;
        }
        pipelineStale_ = false;
    }
    for (const RootLayout::Space& s : p->root->spaces) {
        if (BoundGroup& b = computeBound_[s.space]; b.stale) {
            setRootArguments(s, b, true); // setBindGroup checked it against this pipeline
            b.stale = false;
        }
    }
    cmd_->Dispatch(x, y, z);
    // The dispatch may have written a storage buffer that a graphics root argument points to, and that argument promises
    // static data from the moment it is set (D3D12RootSignature.cpp).
    for (BoundGroup& b : bound_) {
        b.stale = true;
    }
    dev_.drainMessages();
}

} // namespace eng::rhi::d3d12
