#pragma once
// Hardware instancing (plan F8 Task 7): which draws of a list become one instanced draw, and the buffers it reads its
// matrices from (shaders/common/bindings.hlsli, FG_INSTANCED). T1 / T2 only: T0 has no storage buffers.
#include "DrawList.h"
#include "GrowingBuffer.h"
#include "core/Result.h"
#include "rhi/Rhi.h"

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace eng::renderer {

using BatchKeyFn = std::function<uint64_t(const DrawItem&)>; // equal keys may share one draw
struct InstanceBatch {
    uint32_t firstDraw = 0;     // DrawItem that supplies material, geometry and pipeline state
    uint32_t firstInstance = 0; // index into the instance buffer; 0 for a batch of one, which is not in it
    uint32_t count = 0;
};
// Runs of consecutive draws with equal keys, in list order: the draw order stays that of single draws.
std::vector<InstanceBatch> buildInstanceBatches(std::span<const DrawItem> draws, const BatchKeyFn& key);

// The matrices and first indices of one frame's instanced draws of one list. Fill it, upload() once per frame, then bind.
class InstanceBuffers {
public:
    void clear();
    uint32_t matrixCount() const { return static_cast<uint32_t>(matrices_.size() / 2); }
    void add(const scene::Mat4& world, const scene::Mat4& normalMatrix); // the next instance
    uint32_t addDraw(uint32_t firstInstance);                            // -> the slot of draw()
    Result<void> upload(rhi::IDevice& device); // Error{2}: out of memory. Grows the buffers; nothing to do when empty.
    rhi::BufferBinding matrices() const { return matrixBuffer_.binding(); }
    rhi::BufferBinding draw(uint32_t slot) const;
    void release(rhi::IDevice& device);

private:
    std::vector<scene::Mat4> matrices_; // world, normal matrix per instance
    std::vector<uint32_t> firsts_;
    std::vector<std::byte> scratch_;
    GrowingBuffer matrixBuffer_, drawBuffer_;
};

} // namespace eng::renderer
