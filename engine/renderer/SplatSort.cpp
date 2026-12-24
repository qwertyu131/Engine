// GPU radix sort (plan F6b Task 4). See SplatSort.h.
#include "SplatSort.h"

#include "rhi/ShaderLibrary.h"

#include <array>
#include <cstring>
#include <format>
#include <span>
#include <vector>

namespace eng::renderer {

using namespace rhi;

namespace {

constexpr uint32_t kBlock = 1024, kDigits = 16, kScanGroup = 256;

struct SortParams { // sort_count.hlsl, sort_scatter.hlsl
    uint32_t count, blocks, shift, pad0;
    uint32_t firstIn, firstOut, pad1[2];
};
struct ScanParams { // sort_scan.hlsl
    uint32_t counters, pad[3];
};

constexpr uint32_t groupsOf(uint32_t n, uint32_t size) {
    return (n + size - 1) / size;
}

BufferBinding whole(BufferHandle b) {
    BufferBinding r;
    r.buffer = b;
    return r;
}

} // namespace

Result<std::unique_ptr<SplatSorter>> SplatSorter::create(IDevice& device, const std::filesystem::path& shaderDir) {
    std::unique_ptr<SplatSorter> s(new SplatSorter(device));
    const struct {
        Kernel* kernel;
        const char *shader, *entry;
    } kernels[] = {{&s->count_, "sort_count", "CSCount"},
                   {&s->reduce_, "sort_scan", "CSReduce"},
                   {&s->sums_, "sort_scan", "CSSums"},
                   {&s->scan_, "sort_scan", "CSScan"},
                   {&s->scatter_, "sort_scatter", "CSScatter"}};
    for (const auto& k : kernels) {
        auto blob = ShaderLibrary::load(shaderDir, k.shader, k.entry, device.caps().backend, "default");
        if (!blob) {
            return std::unexpected(blob.error());
        }
        auto shader = device.createShader(*blob);
        if (!shader) {
            return std::unexpected(shader.error());
        }
        k.kernel->shader = *shader;
        ComputePipelineDesc pd;
        pd.cs = *shader;
        pd.debugName = k.entry;
        auto pipeline = device.createComputePipeline(pd);
        if (!pipeline) {
            return std::unexpected(pipeline.error());
        }
        k.kernel->pipeline = *pipeline;
    }
    return s;
}

SplatSorter::~SplatSorter() {
    for (const Kernel& k : {count_, reduce_, sums_, scan_, scatter_}) {
        if (k.pipeline) {
            dev_.destroy(k.pipeline);
        }
        if (k.shader) {
            dev_.destroy(k.shader);
        }
    }
    for (BufferHandle b : {keys_, values_, counters_, groupSums_}) {
        if (b) {
            dev_.destroy(b);
        }
    }
}

Result<void> SplatSorter::reserve(uint32_t elements) {
    if (elements > kMaxSortElements) {
        return std::unexpected(Error{2, std::format("splat sort: {} elements, at most {}", elements, kMaxSortElements)});
    }
    if (elements <= capacity_) {
        return {};
    }
    const uint32_t blocks = groupsOf(elements, kBlock);
    const struct {
        BufferHandle* buffer;
        uint64_t uints;
        const char* name;
    } buffers[] = {{&keys_, elements, "splat sort keys"},
                   {&values_, elements, "splat sort values"},
                   {&counters_, uint64_t(blocks) * kDigits, "splat sort counters"},
                   {&groupSums_, kScanGroup, "splat sort sums"}};
    capacity_ = 0;
    for (const auto& b : buffers) {
        if (*b.buffer) {
            dev_.destroy(*b.buffer); // deferred until the frames in flight are done
            *b.buffer = {};
        }
        BufferDesc bd;
        bd.size = b.uints * sizeof(uint32_t);
        bd.usage = BufferUsage::Storage;
        bd.debugName = b.name;
        auto created = dev_.createBuffer(bd);
        if (!created) {
            return std::unexpected(created.error());
        }
        *b.buffer = *created;
    }
    capacity_ = elements;
    return {};
}

Result<void> SplatSorter::record(ICommandList& cmd, BufferHandle keys, BufferHandle values, uint32_t first,
                                 uint32_t count) {
    if (count < 2) {
        return {};
    }
    if (auto r = reserve(count); !r) {
        return r;
    }
    const uint32_t blocks = groupsOf(count, kBlock);
    const ScanParams scanParams{blocks * kDigits, {}};
    const uint32_t scanGroups = groupsOf(scanParams.counters, kScanGroup);

    std::vector<BindGroupHandle> made;
    const auto release = [&] {
        for (BindGroupHandle g : made) {
            dev_.destroy(g); // deferred until the GPU is done with this frame
        }
    };
    const auto group = [&](const Kernel& k, const char* params, const auto& data,
                           std::vector<BindGroupEntry> entries) -> Result<BindGroupHandle> {
        const BufferBinding cb = dev_.allocTransient(sizeof(data), 256);
        if (!cb.buffer) {
            return std::unexpected(Error{2, "splat sort: allocTransient failed"});
        }
        std::memcpy(cb.cpu, &data, sizeof(data));
        entries.push_back({params, cb});
        BindGroupDesc gd;
        gd.pipeline = k.pipeline;
        gd.space = 3;
        gd.entries = std::move(entries);
        auto g = dev_.createBindGroup(gd);
        if (g) {
            made.push_back(*g);
        }
        return g;
    };
    const auto run = [&](const Kernel& k, BindGroupHandle g, uint32_t groups) {
        cmd.setPipeline(k.pipeline);
        cmd.setBindGroup(3, g);
        cmd.dispatch(groups, 1, 1);
    };
    using S = BufferState;

    const std::vector<BindGroupEntry> scanEntries = {{"scanCounters", whole(counters_)}, {"scanSums", whole(groupSums_)}};
    const auto reduce = group(reduce_, "ScanParams", scanParams, scanEntries);
    const auto sums = group(sums_, "ScanParams", scanParams, {{"scanSums", whole(groupSums_)}});
    const auto scan = group(scan_, "ScanParams", scanParams, scanEntries);
    for (const auto* g : {&reduce, &sums, &scan}) {
        if (!*g) {
            release();
            return std::unexpected(g->error());
        }
    }
    BufferHandle fromKeys = keys, fromValues = values, toKeys = keys_, toValues = values_;
    uint32_t firstIn = first, firstOut = 0;
    for (uint32_t shift = 0; shift < 32; shift += 4) { // 8 passes: the result ends in keys / values
        const SortParams params{count, blocks, shift, 0, firstIn, firstOut, {}};
        const auto counts = group(count_, "SortParams", params, {{"sortKeys", whole(fromKeys)}, {"sortCounters", whole(counters_)}});
        const auto scatter = group(scatter_, "SortParams", params,
                                   {{"sortKeys", whole(fromKeys)}, {"sortValues", whole(fromValues)},
                                    {"sortOffsets", whole(counters_)}, {"sortKeysOut", whole(toKeys)},
                                    {"sortValuesOut", whole(toValues)}});
        for (const auto* g : {&counts, &scatter}) {
            if (!*g) {
                release();
                return std::unexpected(g->error());
            }
        }
        const BufferBarrier beforeCount[] = {{counters_, S::ShaderRead, S::ShaderWrite}, {groupSums_, S::ShaderRead, S::ShaderWrite}};
        cmd.barrier(beforeCount);
        run(count_, *counts, blocks);
        const BufferBarrier counted[] = {{counters_, S::ShaderWrite, S::ShaderWrite}};
        cmd.barrier(counted);
        run(reduce_, *reduce, scanGroups);
        const BufferBarrier summed[] = {{groupSums_, S::ShaderWrite, S::ShaderWrite}};
        cmd.barrier(summed);
        run(sums_, *sums, 1);
        cmd.barrier(summed);
        run(scan_, *scan, scanGroups);
        const BufferBarrier beforeScatter[] = {{counters_, S::ShaderWrite, S::ShaderRead},
                                               {groupSums_, S::ShaderWrite, S::ShaderRead},
                                               {toKeys, S::ShaderRead, S::ShaderWrite},
                                               {toValues, S::ShaderRead, S::ShaderWrite}};
        cmd.barrier(beforeScatter);
        run(scatter_, *scatter, blocks);
        const BufferBarrier scattered[] = {{toKeys, S::ShaderWrite, S::ShaderRead}, {toValues, S::ShaderWrite, S::ShaderRead}};
        cmd.barrier(scattered);
        std::swap(fromKeys, toKeys);
        std::swap(fromValues, toValues);
        std::swap(firstIn, firstOut);
    }
    release();
    return {};
}

} // namespace eng::renderer
