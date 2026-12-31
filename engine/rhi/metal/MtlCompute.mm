// Compute pipelines and dispatches (plan F13 Task 6).
#include "MtlCommon.h"

#include "core/Assert.h"

#include <format>

namespace eng::rhi::metal {

namespace {
constexpr uint32_t kMaxGroupCount = 65535; // Rhi.h dispatch
}

Result<PipelineHandle> MetalDevice::createComputePipeline(const ComputePipelineDesc& desc) {
    @autoreleasepool {
        const Shader* cs = shaders_.tryGet(desc.cs.id);
        if (!cs || cs->stage != ShaderStage::Compute) {
            return std::unexpected(Error{kExitUsage, "metal: createComputePipeline needs a compute shader"});
        }
        const auto [x, y, z] = cs->reflection.numthreads;
        const uint64_t threads = uint64_t(x) * y * z;
        if (threads == 0) {
            return std::unexpected(Error{kExitUsage, std::format("metal: the reflection of {} has no numthreads (compiled by an "
                                                                 "older shaderc)",
                                                                 cs->reflection.entry)});
        }
        if (auto r = checkArguments(cs->reflection, "compute", 0); !r) {
            return std::unexpected(r.error());
        }
        auto layouts = deriveBindGroupLayouts(cs->reflection);
        if (!layouts) {
            return std::unexpected(Error{kExitUsage, "metal: " + layouts.error().message});
        }
        auto p = std::make_shared<Pipeline>();
        if (auto r = p->setLayouts(std::move(*layouts)); !r) {
            return std::unexpected(r.error());
        }
        p->threadsPerGroup = MTLSizeMake(x, y, z);
        const MTLSize most = device_.maxThreadsPerThreadgroup;
        MTLComputePipelineDescriptor* cd = [[MTLComputePipelineDescriptor alloc] init];
        cd.label = label(desc.debugName);
        cd.computeFunction = cs->function;
        NSError* error = nil;
        p->compute = [device_ newComputePipelineStateWithDescriptor:cd options:MTLPipelineOptionNone reflection:nil error:&error];
        if (!p->compute) {
            return std::unexpected(creationFailed("newComputePipelineStateWithDescriptor", error));
        }
        // Depends on the registers that the compiled function needs.
        if (x > most.width || y > most.height || z > most.depth || threads > p->compute.maxTotalThreadsPerThreadgroup) {
            return std::unexpected(Error{kExitUsage, std::format("metal: {} has {} x {} x {} threads per group; this device allows "
                                                                 "it {}",
                                                                 cs->reflection.entry, x, y, z,
                                                                 static_cast<uint64_t>(p->compute.maxTotalThreadsPerThreadgroup))});
        }
        return PipelineHandle{pipelines_.add(std::move(p))};
    }
}

void MetalCommandList::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    ENG_ASSERT_MSG(!inRenderPass(), "dispatch inside a render pass");
    ENG_ASSERT_MSG(x >= 1 && y >= 1 && z >= 1 && x <= kMaxGroupCount && y <= kMaxGroupCount && z <= kMaxGroupCount,
                   "dispatch: group counts must be 1..65535");
    if (!pipeline_ || !pipeline_->compute) {
        report("dispatch without a compute pipeline (setPipeline first); dispatch skipped");
        return;
    }
    if (!checkBindGroups(computeGroups_, "dispatch")) {
        return;
    }
    @autoreleasepool {
        if (!compute_) {
            endEncoder();
            compute_ = [commands_ computeCommandEncoder]; // serial: a dispatch sees what the one before it wrote
            newEncoder();
        }
        applyBindGroups(computeGroups_);
        pipelineChanged_ = false;
        if (const void* p = (__bridge const void*)pipeline_->compute; state_.pipeline != p) {
            [compute_ setComputePipelineState:pipeline_->compute];
            state_.pipeline = p;
        }
        [compute_ dispatchThreadgroups:MTLSizeMake(x, y, z) threadsPerThreadgroup:pipeline_->threadsPerGroup];
    }
}

} // namespace eng::rhi::metal
