// WebGPU compute (plan F10 Task 10): compute pipelines and dispatch. A dispatch has a pass of its own: the API orders the
// passes, so a BufferBarrier has nothing to do.
#include "WgpuCommon.h"

#include "core/Assert.h"

#include <format>

namespace eng::rhi::webgpu {

Result<PipelineHandle> WebGpuDevice::createComputePipeline(const ComputePipelineDesc& desc) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    const Shader* cs = shaders_.tryGet(desc.cs.id);
    if (!cs || cs->stage != ShaderStage::Compute) {
        return std::unexpected(Error{kExitUsage, "webgpu: createComputePipeline needs a compute shader"});
    }
    auto derived = deriveBindGroupLayouts(cs->reflection);
    if (!derived) {
        return std::unexpected(Error{derived.error().exitCode, "webgpu: " + derived.error().message});
    }
    const ShaderReflection* const stages[] = {&cs->reflection};
    Pipeline p;
    if (auto r = setLayouts(p, std::move(*derived), stages, desc.debugName); !r) {
        return std::unexpected(r.error());
    }
    WGPUComputePipelineDescriptor pd = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
    pd.label = view(desc.debugName);
    pd.compute.module = cs->module.get();
    pd.compute.entryPoint = view(cs->entry);
    const auto ok = scoped("createComputePipeline " + desc.debugName, [&] {
        const PipelineLayoutRef layout = pipelineLayout(p);
        pd.layout = layout.get();
        p.compute = ComputePipelineRef(wgpuDeviceCreateComputePipeline(device_.get(), &pd));
    });
    if (!ok) {
        return std::unexpected(ok.error());
    }
    return PipelineHandle{pipelines_.add(std::move(p))};
}

void WgpuCommandList::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    constexpr uint32_t kMaxGroupCount = 65535; // maxComputeWorkgroupsPerDimension, the default limit
    ENG_ASSERT_MSG(!inRenderPass_, "dispatch inside a render pass");
    ENG_ASSERT_MSG(x >= 1 && y >= 1 && z >= 1 && x <= kMaxGroupCount && y <= kMaxGroupCount && z <= kMaxGroupCount,
                   "dispatch: group counts must be 1..65535");
    if (!encoder_) {
        return;
    }
    const Pipeline* p = pipeline_ ? dev_.pipelines().tryGet(pipeline_.id) : nullptr;
    if (!p || !p->compute) {
        dev_.reportValidation("dispatch without a compute pipeline (setPipeline first); dispatch skipped");
        return;
    }
    for (uint32_t space = 0; space < p->layouts.size(); ++space) {
        if (p->layouts[space] && !computeBound_[space]) {
            dev_.reportValidation(std::format("dispatch: bind group space {} is not set; dispatch skipped", space));
            return;
        }
    }
    const WGPUComputePassDescriptor pd = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
    const ComputePassRef pass(wgpuCommandEncoderBeginComputePass(encoder_, &pd));
    wgpuComputePassEncoderSetPipeline(pass.get(), p->compute.get());
    bool complete = true;
    for (uint32_t space = 0; complete && space < p->layouts.size(); ++space) {
        if (!p->layouts[space]) {
            wgpuComputePassEncoderSetBindGroup(pass.get(), space, dev_.emptyGroup(), 0, nullptr);
        } else if (const auto group = resolveGroup(*p->layouts[space], *computeBound_[space], "dispatch skipped")) {
            wgpuComputePassEncoderSetBindGroup(pass.get(), space, group->get(), offsets_.size(), offsets_.data());
        } else {
            complete = false;
        }
    }
    if (complete) {
        wgpuComputePassEncoderDispatchWorkgroups(pass.get(), x, y, z);
    }
    wgpuComputePassEncoderEnd(pass.get());
}

} // namespace eng::rhi::webgpu
