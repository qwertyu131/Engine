#pragma once
// A dynamic buffer whose size follows its contents (plan F8 Task 7): per-frame data without a fixed limit, such as the
// matrices of the instanced draws.
#include "core/Result.h"
#include "rhi/Rhi.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace eng::renderer {

struct GrowingBuffer {
    rhi::BufferHandle handle; // null until the first write()
    uint64_t capacity = 0;    // bytes

    // Inside a frame, at most once per frame, before the first command that reads it. A larger buffer replaces one that is
    // too small, so make bind groups after it. `data` may be empty: the buffer exists then.
    Result<void> write(rhi::IDevice& device, std::span<const std::byte> data, rhi::BufferUsage usage, const char* name) {
        if (!handle || data.size() > capacity) {
            rhi::BufferDesc bd;
            bd.size = std::max<uint64_t>(4096, (data.size() + data.size() / 2 + 255) / 256 * 256);
            bd.usage = usage;
            bd.dynamic = true;
            bd.debugName = name;
            auto b = device.createBuffer(bd, {});
            if (!b) {
                return std::unexpected(b.error());
            }
            release(device);
            handle = *b;
            capacity = bd.size;
        }
        return data.empty() ? Result<void>{} : device.updateBuffer(handle, data);
    }
    rhi::BufferBinding binding(uint64_t offset = 0, uint64_t size = 0) const {
        rhi::BufferBinding b;
        b.buffer = handle;
        b.offset = offset;
        b.size = size;
        return b;
    }
    void release(rhi::IDevice& device) {
        if (handle) {
            device.destroy(handle);
        }
        handle = {};
        capacity = 0;
    }
};

} // namespace eng::renderer
