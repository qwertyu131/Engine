// Hardware instancing (plan F8 Task 7). See InstanceBatches.h.
#include "InstanceBatches.h"

#include <cstring>

namespace eng::renderer {

namespace {
constexpr uint64_t kDrawStride = 256; // constant buffer offset alignment of every backend
constexpr uint64_t kDrawSize = 16;    // bindings.hlsli Instance
} // namespace

std::vector<InstanceBatch> buildInstanceBatches(std::span<const DrawItem> draws, const BatchKeyFn& key) {
    std::vector<InstanceBatch> out;
    uint64_t last = 0;
    for (size_t i = 0; i < draws.size(); ++i) {
        const uint64_t k = key(draws[i]);
        if (!out.empty() && k == last) {
            ++out.back().count;
        } else {
            out.push_back({static_cast<uint32_t>(i), 0, 1});
        }
        last = k;
    }
    uint32_t next = 0;
    for (InstanceBatch& b : out) {
        if (b.count > 1) {
            b.firstInstance = next;
            next += b.count;
        }
    }
    return out;
}

void InstanceBuffers::clear() {
    matrices_.clear();
    firsts_.clear();
}

void InstanceBuffers::add(const scene::Mat4& world, const scene::Mat4& normalMatrix) {
    matrices_.push_back(world);
    matrices_.push_back(normalMatrix);
}

uint32_t InstanceBuffers::addDraw(uint32_t firstInstance) {
    firsts_.push_back(firstInstance);
    return static_cast<uint32_t>(firsts_.size() - 1);
}

Result<void> InstanceBuffers::upload(rhi::IDevice& device) {
    if (firsts_.empty()) {
        return {};
    }
    if (auto r = matrixBuffer_.write(device, std::as_bytes(std::span(matrices_)), rhi::BufferUsage::Storage, "instance matrices"); !r) {
        return r;
    }
    scratch_.assign(firsts_.size() * kDrawStride, std::byte{0});
    for (size_t i = 0; i < firsts_.size(); ++i) {
        std::memcpy(&scratch_[i * kDrawStride], &firsts_[i], sizeof(uint32_t));
    }
    return drawBuffer_.write(device, scratch_, rhi::BufferUsage::Uniform, "instanced draws");
}

void InstanceBuffers::release(rhi::IDevice& device) {
    matrixBuffer_.release(device);
    drawBuffer_.release(device);
}

rhi::BufferBinding InstanceBuffers::draw(uint32_t slot) const {
    return drawBuffer_.binding(slot * kDrawStride, kDrawSize);
}

} // namespace eng::renderer
