// Shader-visible descriptor heaps and the sampler table cache (plan F7 Task 3).
#include "D3D12Descriptors.h"

#include <algorithm>
#include <format>
#include <iterator>

namespace eng::rhi::d3d12 {

HRESULT DescriptorHeap::init(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, const char* name, uint32_t capacity) {
    D3D12_DESCRIPTOR_HEAP_DESC hd{};
    hd.Type = type;
    hd.NumDescriptors = capacity;
    hd.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (const HRESULT hr = device->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap_)); FAILED(hr)) {
        return hr;
    }
    cpuStart_ = heap_->GetCPUDescriptorHandleForHeapStart();
    gpuStart_ = heap_->GetGPUDescriptorHandleForHeapStart();
    step_ = device->GetDescriptorHandleIncrementSize(type);
    name_ = name;
    capacity_ = capacity;
    free_ = {{0u, capacity}};
    return S_OK;
}

void DescriptorHeap::shutdown() {
    heap_.Reset();
    free_.clear();
    pending_.clear();
}

Result<uint32_t> DescriptorHeap::allocate(uint32_t count) {
    const auto it = std::find_if(free_.begin(), free_.end(), [&](const auto& r) { return r.second >= count; });
    if (it == free_.end()) {
        return std::unexpected(
            Error{kExitUsage, std::format("d3d12: {} descriptor heap full ({} of {})", name_, used_, capacity_)});
    }
    const auto [first, size] = *it;
    free_.erase(it);
    if (size > count) {
        free_.emplace(first + count, size - count);
    }
    used_ += count;
    return first;
}

void DescriptorHeap::release(uint32_t first, uint32_t count) {
    used_ -= count;
    auto next = free_.lower_bound(first);
    if (next != free_.end() && next->first == first + count) {
        count += next->second;
        next = free_.erase(next);
    }
    if (next != free_.begin()) {
        if (const auto prev = std::prev(next); prev->first + prev->second == first) {
            prev->second += count;
            return;
        }
    }
    free_.emplace(first, count);
}

void DescriptorHeap::free(uint32_t first, uint32_t count, uint64_t serial) {
    if (count == 0) {
        return;
    }
    if (serial <= completed_) {
        release(first, count);
    } else {
        pending_.push_back({first, count, serial});
    }
}

void DescriptorHeap::resolveOpen(uint64_t serial) {
    for (Pending& p : pending_) {
        if (p.serial == kOpenSerial) {
            p.serial = serial;
        }
    }
}

void DescriptorHeap::retire(uint64_t completedSerial) {
    completed_ = std::max(completed_, completedSerial);
    std::erase_if(pending_, [&](const Pending& p) {
        if (p.serial > completed_) {
            return false;
        }
        release(p.first, p.count);
        return true;
    });
}

void SamplerTableCache::init(ID3D12Device* device, DescriptorHeap* heap) {
    device_ = device;
    heap_ = heap;
}

void SamplerTableCache::shutdown() {
    byFirst_.clear();
    tables_.clear();
}

Result<uint32_t> SamplerTableCache::acquire(std::span<const D3D12_SAMPLER_DESC> samplers) {
    static_assert(sizeof(D3D12_SAMPLER_DESC) == 13 * 4, "no padding: the bytes are the key");
    const std::string key(reinterpret_cast<const char*>(samplers.data()), samplers.size_bytes());
    if (const auto it = tables_.find(key); it != tables_.end()) {
        ++it->second.references;
        return it->second.first;
    }
    const auto count = static_cast<uint32_t>(samplers.size());
    auto first = heap_->allocate(count);
    if (!first) {
        return first;
    }
    for (uint32_t i = 0; i < count; ++i) {
        device_->CreateSampler(&samplers[i], heap_->cpu(*first + i));
    }
    byFirst_[*first] = tables_.emplace(key, Table{*first, count, 1}).first;
    return first;
}

void SamplerTableCache::release(uint32_t table, uint64_t serial) {
    const auto it = byFirst_.find(table);
    if (it == byFirst_.end() || --it->second->second.references > 0) {
        return;
    }
    heap_->free(table, it->second->second.count, serial);
    tables_.erase(it->second);
    byFirst_.erase(it);
}

} // namespace eng::rhi::d3d12
