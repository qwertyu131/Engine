#pragma once
// GPU radix sort (plan F6b Task 4; shaders/splat/sort_{count,scan,scatter}.hlsl): 32-bit keys with 32-bit values, ascending,
// stable, and the same permutation on every backend and driver (no wave operations, no dependence on thread order).
// 8 passes of 4 bits: digit counts per block of 1024 elements, a two-level exclusive prefix sum over the digit-major
// counters, and a scatter.
#include "rhi/Rhi.h"

#include <cstdint>
#include <filesystem>
#include <memory>

namespace eng::renderer {

inline constexpr uint32_t kMaxSortElements = 4194304; // 4096 blocks x 1024 elements: 65,536 counters = 256 x 256

class SplatSorter { // T1 / T2 (compute shaders)
public:
    static Result<std::unique_ptr<SplatSorter>> create(rhi::IDevice& device, const std::filesystem::path& shaderDir);
    ~SplatSorter();
    SplatSorter(const SplatSorter&) = delete;
    SplatSorter& operator=(const SplatSorter&) = delete;

    // Grows the scratch buffers. Error{2}: more than kMaxSortElements.
    Result<void> reserve(uint32_t elements);
    // keys / values: Storage buffers in state ShaderRead on entry and exit; sorts [first, first + count) in place. Outside a
    // render pass; the bound pipeline changes.
    Result<void> record(rhi::ICommandList& cmd, rhi::BufferHandle keys, rhi::BufferHandle values, uint32_t first,
                        uint32_t count);

private:
    struct Kernel {
        rhi::ShaderHandle shader;
        rhi::PipelineHandle pipeline;
    };

    explicit SplatSorter(rhi::IDevice& d) : dev_(d) {}

    rhi::IDevice& dev_;
    Kernel count_, reduce_, sums_, scan_, scatter_;
    uint32_t capacity_ = 0;
    rhi::BufferHandle keys_, values_; // scratch, `capacity_` elements
    rhi::BufferHandle counters_;      // 16 per block
    rhi::BufferHandle groupSums_;     // 256
};

} // namespace eng::renderer
