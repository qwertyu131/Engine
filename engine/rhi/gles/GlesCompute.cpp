// OpenGL ES compute (plan F10 Task 8): compute pipelines, dispatch and buffer barriers. OpenGL ES orders every command, only the
// accesses of shaders to storage buffers are free until a glMemoryBarrier.
#include "GlesCommon.h"

#include "core/Assert.h"
#include "rhi/gles/GlesTesting.h"

#include <algorithm>
#include <format>

namespace eng::rhi {

using gles::kFragmentBlocks;
using gles::kVertexBlocks;

bool fragmentStorageUsable(const StorageLimits& limits) {
    return limits.fragment >= kFragmentBlocks;
}

bool vertexStorageUsable(const StorageLimits& limits, uint32_t bindings) {
    return limits.vertex >= kVertexBlocks && limits.combined >= kFragmentBlocks + kVertexBlocks &&
           bindings >= kFragmentBlocks + kVertexBlocks;
}

uint32_t bufferBarrierBits(BufferUsage usage, BufferState before, BufferState after) {
    if (before == BufferState::ShaderRead && after == BufferState::ShaderRead) {
        return 0;
    }
    // This bit works in both directions (OpenGL ES 3.2, 7.12.2): later accesses see the earlier writes, and later writes wait for
    // the earlier accesses, vertex fetches too.
    uint32_t bits = GL_SHADER_STORAGE_BARRIER_BIT;
    if (after == BufferState::ShaderRead) {
        bits |= any(usage, BufferUsage::Vertex) ? GL_VERTEX_ATTRIB_ARRAY_BARRIER_BIT : 0u;
        bits |= any(usage, BufferUsage::Uniform) ? GL_UNIFORM_BARRIER_BIT : 0u;
    }
    return bits;
}

} // namespace eng::rhi

namespace eng::rhi::gles {

Result<PipelineHandle> GlesDevice::createComputePipeline(const ComputePipelineDesc& desc) {
    if (!enter()) {
        return std::unexpected(lostError());
    }
    const Shader* cs = shaders_.tryGet(desc.cs.id);
    if (!cs || cs->stage != ShaderStage::Compute) {
        return std::unexpected(Error{kExitUsage, "gles: createComputePipeline needs a compute shader"});
    }
    if (!features_.compute) {
        return std::unexpected(
            Error{kExitUsage, std::format("gles: compute shaders need OpenGL ES 3.2, the device has {}", caps_.apiVersion)});
    }
    auto layouts = deriveBindGroupLayouts(cs->reflection);
    if (!layouts) {
        return std::unexpected(Error{layouts.error().exitCode, "gles: " + layouts.error().message});
    }
    Pipeline p;
    p.compute = true;
    if (auto r = bindProgram(p, {&cs, 1}, std::move(*layouts)); !r) {
        return std::unexpected(r.error());
    }
    return PipelineHandle{pipelines_.add(std::make_shared<const Pipeline>(std::move(p)))};
}

void GlesCommandList::barrier(std::span<const BufferBarrier> barriers) {
    ENG_ASSERT_MSG(!inRenderPass_, "buffer barrier inside a render pass");
    GLbitfield bits = 0;
    for (const BufferBarrier& b : barriers) {
        if (const auto* buffer = dev_.buffers().get(b.buffer.id)) {
            bits |= bufferBarrierBits((*buffer)->usage, b.before, b.after);
        }
    }
    // Without the function no shader writes a buffer.
    if (bits && dev_.gl().MemoryBarrier && dev_.enter()) {
        dev_.gl().MemoryBarrier(bits);
    }
}

void GlesCommandList::dispatch(uint32_t x, uint32_t y, uint32_t z) {
    constexpr uint32_t kMaxGroups = 65535; // the minimum of OpenGL ES 3.2 and the contract of the RHI
    ENG_ASSERT_MSG(!inRenderPass_, "dispatch inside a render pass");
    ENG_ASSERT_MSG(x >= 1 && y >= 1 && z >= 1 && x <= kMaxGroups && y <= kMaxGroups && z <= kMaxGroups,
                   "dispatch: group counts must be 1..65535");
    if (!dev_.enter()) {
        return;
    }
    if (!pipeline_ || !pipeline_->compute) {
        dev_.reportValidation("dispatch without a compute pipeline (setPipeline first); dispatch skipped");
        return;
    }
    for (uint32_t space = 0; space < kMaxSpaces; ++space) {
        if (pipeline_->layouts[space] && !computeGroups_[space].layout) {
            dev_.reportValidation(std::format("dispatch: bind group space {} is not set; dispatch skipped", space));
            return;
        }
    }
    dev_.flushTransient(); // uniforms written since the last draw or dispatch
    if (!bindResources(*pipeline_, computeGroups_, "dispatch")) {
        return;
    }
    dev_.state().program(pipeline_->program->name);
    dev_.gl().DispatchCompute(x, y, z);
    groupsStale_ = true; // the next draw binds its own buffers and textures again
    dev_.drainErrors("in a dispatch");
}

} // namespace eng::rhi::gles
