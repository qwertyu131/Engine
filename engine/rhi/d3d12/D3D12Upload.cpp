// D3D12 transfers (plan F7 Task 2): initial data and readback copies are recorded into the device's transfer list, which
// is submitted before the next frame's list on the same queue (submitFrame), or alone by a readback / submitAndWait.
// Its own ExecuteCommandLists lets a buffer decay from COPY_DEST to COMMON before the frame's list promotes it again.
#include "D3D12Common.h"

#include "D3D12Testing.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace eng::rhi::d3d12 {

Result<ComPtr<D3D12MA::Allocation>> D3D12Device::hostBuffer(uint64_t bytes, D3D12_HEAP_TYPE heap, const char* what,
                                                            std::byte** mapped) {
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = bytes;
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12MA::ALLOCATION_DESC ad{};
    ad.HeapType = heap;
    const D3D12_RESOURCE_STATES state =
        heap == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_GENERIC_READ;
    ComPtr<D3D12MA::Allocation> a;
    if (const HRESULT hr = allocator_->CreateResource(&ad, &rd, state, nullptr, &a, IID_NULL, nullptr); FAILED(hr)) {
        return std::unexpected(hrError(what, hr));
    }
    if (mapped) {
        const D3D12_RANGE none{0, 0}; // the CPU does not read it
        void* p = nullptr;
        if (const HRESULT hr = a->GetResource()->Map(0, &none, &p); FAILED(hr)) {
            return std::unexpected(hrError("Map (upload heap)", hr));
        }
        *mapped = static_cast<std::byte*>(p);
    }
    return a;
}

Result<ID3D12GraphicsCommandList*> D3D12Device::openTransfers() {
    if (openBatch_.allocator) {
        return transferList_.Get();
    }
    const auto free = std::find_if(transferBatches_.begin(), transferBatches_.end(),
                                   [&](const TransferBatch& b) { return b.serial <= completedSerial_; });
    TransferBatch batch;
    if (free != transferBatches_.end()) {
        batch = std::move(*free);
        transferBatches_.erase(free);
        batch.staging.clear();
        if (const HRESULT hr = batch.allocator->Reset(); FAILED(hr)) {
            return std::unexpected(hrError("ID3D12CommandAllocator::Reset (transfers)", hr));
        }
    } else if (const HRESULT hr =
                   device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&batch.allocator));
               FAILED(hr)) {
        return std::unexpected(hrError("CreateCommandAllocator (transfers)", hr));
    }
    HRESULT hr = S_OK;
    if (!transferList_) {
        hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, batch.allocator.Get(), nullptr,
                                        IID_PPV_ARGS(&transferList_));
    } else {
        hr = transferList_->Reset(batch.allocator.Get(), nullptr);
    }
    if (FAILED(hr)) {
        return std::unexpected(hrError("open the transfer list", hr));
    }
    openBatch_ = std::move(batch);
    return transferList_.Get();
}

Result<void> D3D12Device::flushTransfers() {
    if (!openBatch_.allocator) {
        return {};
    }
    TransferBatch batch = std::move(openBatch_);
    openBatch_ = {};
    pendingUploadBytes_ = 0;
    const auto r = submitList(transferList_.Get(), batch.serial);
    if (batch.serial == 0) {
        batch.serial = nextSerial_ - 1; // not submitted
    }
    if (r && !recording_) {
        resolveDeferred(batch.serial); // a frame being recorded may still use them: submitFrame resolves then
    }
    transferBatches_.push_back(std::move(batch));
    return r;
}

Result<void> D3D12Device::uploadBuffer(const Buffer& dst, std::span<const std::byte> data) {
    std::byte* mapped = nullptr;
    auto staging = hostBuffer(dst.allocBytes, D3D12_HEAP_TYPE_UPLOAD, "CreateResource (buffer staging)", &mapped);
    if (!staging) {
        return std::unexpected(staging.error());
    }
    std::memcpy(mapped, data.data(), data.size());
    std::memset(mapped + data.size(), 0, static_cast<size_t>(dst.allocBytes - data.size()));
    auto cmd = openTransfers();
    if (!cmd) {
        return std::unexpected(cmd.error());
    }
    // dst is in COMMON: promoted to COPY_DEST by the copy, back in COMMON after this ExecuteCommandLists.
    (*cmd)->CopyBufferRegion(dst.resource, 0, (*staging)->GetResource(), 0, dst.allocBytes);
    openBatch_.staging.push_back(std::move(*staging));
    pendingUploadBytes_ += dst.allocBytes;
    return pendingUploadBytes_ > kPendingUploadBytes ? flushTransfers() : Result<void>{};
}

// `init` was checked by createTexture: every subresource, layer-major (D3D subresource order). Rows (of texels, or of
// 4 x 4 blocks for a compressed format) go to the footprint's 256-byte aligned pitch.
Result<void> D3D12Device::uploadTexture(Texture& dst, std::span<const SubresourceData> init) {
    const D3D12_RESOURCE_DESC rd = dst.resource->GetDesc();
    const UINT n = static_cast<UINT>(init.size());
    std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints(n);
    std::vector<UINT> rows(n);
    std::vector<UINT64> rowBytes(n);
    UINT64 total = 0;
    device_->GetCopyableFootprints(&rd, 0, n, 0, footprints.data(), rows.data(), rowBytes.data(), &total);
    std::byte* mapped = nullptr;
    auto staging = hostBuffer(total, D3D12_HEAP_TYPE_UPLOAD, "CreateResource (texture staging)", &mapped);
    if (!staging) {
        return std::unexpected(staging.error());
    }
    for (UINT i = 0; i < n; ++i) {
        const size_t row = static_cast<size_t>(rowBytes[i]);
        const size_t srcPitch = init[i].rowPitch ? init[i].rowPitch : row;
        std::byte* out = mapped + footprints[i].Offset;
        for (UINT y = 0; y < rows[i]; ++y) {
            std::memcpy(out + size_t(y) * footprints[i].Footprint.RowPitch, init[i].data.data() + y * srcPitch, row);
        }
    }
    auto cmd = openTransfers();
    if (!cmd) {
        return std::unexpected(cmd.error());
    }
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    transition(dst, D3D12_RESOURCE_STATE_COPY_DEST, barriers); // no implicit promotion: it would hide a missing barrier below
    (*cmd)->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    for (UINT i = 0; i < n; ++i) {
        D3D12_TEXTURE_COPY_LOCATION to{}, from{};
        to.pResource = dst.resource;
        to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.SubresourceIndex = i;
        from.pResource = (*staging)->GetResource();
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = footprints[i];
        (*cmd)->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    barriers.clear();
    transition(dst, toD3D12State(ResourceState::ShaderRead, false), barriers);
    (*cmd)->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    dst.written = true;
    openBatch_.staging.push_back(std::move(*staging));
    pendingUploadBytes_ += total;
    return pendingUploadBytes_ > kPendingUploadBytes ? flushTransfers() : Result<void>{};
}

Result<std::vector<std::byte>> D3D12Device::copyOut(Texture& t, uint32_t mip, uint32_t layer) {
    const D3D12_RESOURCE_DESC rd = t.resource->GetDesc();
    const UINT sub = layer * t.desc.mipLevels + mip;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp{};
    UINT rows = 0;
    UINT64 rowBytes = 0, total = 0;
    device_->GetCopyableFootprints(&rd, sub, 1, 0, &fp, &rows, &rowBytes, &total);
    auto staging = hostBuffer(total, D3D12_HEAP_TYPE_READBACK, "CreateResource (readback)", nullptr);
    if (!staging) {
        return std::unexpected(staging.error());
    }
    auto cmd = openTransfers();
    if (!cmd) {
        return std::unexpected(cmd.error());
    }
    const D3D12_RESOURCE_STATES before = t.states[sub];
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    transitionSubresource(t, mip, layer, D3D12_RESOURCE_STATE_COPY_SOURCE, barriers);
    if (!barriers.empty()) {
        (*cmd)->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = (*staging)->GetResource();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = fp;
    from.pResource = t.resource;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.SubresourceIndex = sub;
    (*cmd)->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    barriers.clear();
    transitionSubresource(t, mip, layer, before, barriers); // back to the state the caller left it in
    if (!barriers.empty()) {
        (*cmd)->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }
    if (auto r = flushTransfers(); !r) {
        return std::unexpected(r.error());
    }
    if (auto r = waitSerial(nextSerial_ - 1); !r) {
        return std::unexpected(r.error());
    }
    const D3D12_RANGE range{0, static_cast<SIZE_T>(total)};
    void* p = nullptr;
    if (const HRESULT hr = (*staging)->GetResource()->Map(0, &range, &p); FAILED(hr)) {
        return std::unexpected(hrError("Map (readback)", hr));
    }
    const size_t row = static_cast<size_t>(rowBytes);
    std::vector<std::byte> out(row * rows);
    for (UINT y = 0; y < rows; ++y) {
        std::memcpy(out.data() + y * row, static_cast<const std::byte*>(p) + fp.Offset + size_t(y) * fp.Footprint.RowPitch,
                    row);
    }
    const D3D12_RANGE nothing{0, 0};
    (*staging)->GetResource()->Unmap(0, &nothing);
    drainMessages();
    if (validationErrors_ > 0) {
        return std::unexpected(validationError());
    }
    return out;
}

size_t D3D12Device::stagingCount() const {
    size_t n = openBatch_.staging.size();
    for (const TransferBatch& b : transferBatches_) {
        n += b.staging.size();
    }
    return n;
}

size_t stagingAllocations(const IDevice& device) {
    return static_cast<const D3D12Device&>(device).stagingCount();
}

uint64_t drawRootArgumentSets(const IDevice& device) {
    return static_cast<const D3D12Device&>(device).drawRootArgumentSets();
}

size_t uniqueSamplerTables(const IDevice& device) {
    return static_cast<const D3D12Device&>(device).samplerTables().uniqueTables();
}

} // namespace eng::rhi::d3d12
