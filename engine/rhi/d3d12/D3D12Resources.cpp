// D3D12 resources (plan F7 Task 2): buffers, dynamic buffers, textures and their CPU descriptors, samplers, shaders, the
// per-frame transient ring.
#include "D3D12Common.h"

#include "core/Log.h"

#include <algorithm>
#include <cstring>
#include <format>

namespace eng::rhi::d3d12 {

bool isDepthFormat(Format f) {
    return f == Format::D32_FLOAT || f == Format::D24_UNORM_S8_UINT;
}

namespace {

void setName(ID3D12Resource* r, const std::string& name) {
    if (!name.empty()) {
        r->SetPrivateData(WKPDID_D3DDebugObjectName, static_cast<UINT>(name.size()), name.data());
    }
}

D3D12_TEXTURE_ADDRESS_MODE toD3D(AddressMode m) {
    switch (m) {
    case AddressMode::Repeat: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    case AddressMode::ClampToEdge: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    case AddressMode::MirroredRepeat: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
    }
    return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
}

} // namespace

// --- CPU descriptors --------------------------------------------------------------------------------

void CpuDescriptors::init(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, uint32_t pageSize) {
    device_ = device;
    type_ = type;
    pageSize_ = pageSize;
}

D3D12_CPU_DESCRIPTOR_HANDLE CpuDescriptors::allocate(HRESULT& hr) {
    hr = S_OK;
    if (free_.empty()) {
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type = type_;
        hd.NumDescriptors = pageSize_;
        ComPtr<ID3D12DescriptorHeap> heap;
        hr = device_->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap));
        if (FAILED(hr)) {
            return {};
        }
        const D3D12_CPU_DESCRIPTOR_HANDLE first = heap->GetCPUDescriptorHandleForHeapStart();
        const UINT step = device_->GetDescriptorHandleIncrementSize(type_);
        for (uint32_t i = pageSize_; i-- > 0;) {
            free_.push_back({first.ptr + SIZE_T(i) * step});
        }
        pages_.push_back(std::move(heap));
    }
    const D3D12_CPU_DESCRIPTOR_HANDLE h = free_.back();
    free_.pop_back();
    return h;
}

void CpuDescriptors::release(D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    if (handle.ptr) {
        free_.push_back(handle);
    }
}

void CpuDescriptors::shutdown() {
    free_.clear();
    pages_.clear();
}

// --- buffers ----------------------------------------------------------------------------------------

// The scheme of vulkan/VkResources.cpp: the shadow takes the data (zero-padded), the open frame slot's copy is written at
// once, the other slot's copy when its frame first binds the buffer.
Result<void> D3D12Device::updateBuffer(BufferHandle handle, std::span<const std::byte> data) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    Buffer* b = buffers_.tryGet(handle.id);
    if (!b) {
        return std::unexpected(Error{kExitUsage, "d3d12: updateBuffer of an unknown buffer"});
    }
    if (!b->dynamic) {
        return std::unexpected(Error{kExitUsage, "d3d12: updateBuffer of a buffer without BufferDesc::dynamic"});
    }
    if (!recording_) {
        return std::unexpected(Error{kExitUsage, "d3d12: updateBuffer outside a frame (call it after beginFrame)"});
    }
    if (b->updatedEpoch == frameEpoch_) {
        return std::unexpected(Error{kExitUsage, "d3d12: updateBuffer called twice for one buffer in one frame"});
    }
    if (data.size() > b->size) {
        return std::unexpected(Error{kExitUsage, std::format("d3d12: updateBuffer of {} bytes into a {}-byte buffer",
                                                             data.size(), b->size)});
    }
    std::copy(data.begin(), data.end(), b->shadow.begin());
    std::fill(b->shadow.begin() + static_cast<std::ptrdiff_t>(data.size()), b->shadow.end(), std::byte{0});
    ++b->version;
    b->updatedEpoch = frameEpoch_;
    (void)resolveBuffer(*b);
    return {};
}

ID3D12Resource* D3D12Device::resolveBuffer(Buffer& b) {
    if (!b.dynamic) {
        return b.resource;
    }
    Buffer::Copy& c = b.copies[frameIndex_];
    if (c.version != b.version) {
        // The GPU is done with this slot's copy: beginFrame waited for the frame that last used the slot.
        std::memcpy(c.mapped, b.shadow.data(), b.shadow.size());
        c.version = b.version;
    }
    b.resource = c.allocation->GetResource();
    b.mapped = c.mapped;
    return b.resource;
}

Result<BufferHandle> D3D12Device::createBuffer(const BufferDesc& desc, std::span<const std::byte> init) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    if (desc.size == 0 || desc.size > UINT32_MAX) {
        return std::unexpected(Error{kExitUsage, "d3d12: createBuffer size must be in [1, 4 GiB)"});
    }
    if (init.size() > desc.size) {
        return std::unexpected(Error{kExitUsage, "d3d12: createBuffer: initial data larger than the buffer"});
    }
    if (desc.dynamic &&
        (any(desc.usage, BufferUsage::Index | BufferUsage::CopySrc | BufferUsage::CopyDst) ||
         !any(desc.usage, BufferUsage::Uniform | BufferUsage::Storage | BufferUsage::Vertex))) {
        return std::unexpected(Error{kExitUsage, "d3d12: a dynamic buffer must be Uniform, Storage and / or Vertex"});
    }
    Buffer b;
    b.size = desc.size;
    b.allocBytes = desc.size;
    b.usage = desc.usage;
    b.dynamic = desc.dynamic;
    if (any(desc.usage, BufferUsage::Uniform)) {
        b.allocBytes = (b.allocBytes + 255u) & ~uint64_t(255); // a constant-buffer view covers whole 256-byte blocks
    }
    if (any(desc.usage, BufferUsage::Storage)) {
        b.allocBytes = (b.allocBytes + 3u) & ~uint64_t(3); // raw views count 32-bit words
    }
    if (desc.dynamic) {
        b.shadow.assign(static_cast<size_t>(b.allocBytes), std::byte{0});
        std::copy(init.begin(), init.end(), b.shadow.begin());
        b.version = 1;
        for (uint32_t k = 0; k < kFramesInFlight; ++k) {
            Buffer::Copy& c = b.copies[k];
            auto a = hostBuffer(b.allocBytes, D3D12_HEAP_TYPE_UPLOAD, "CreateResource (dynamic buffer)", &c.mapped);
            if (!a) {
                return std::unexpected(a.error());
            }
            c.allocation = std::move(*a);
            std::memcpy(c.mapped, b.shadow.data(), b.shadow.size());
            c.version = b.version;
            if (!desc.debugName.empty()) {
                setName(c.allocation->GetResource(), std::format("{} (frame copy {})", desc.debugName, k));
            }
        }
        b.resource = b.copies[0].allocation->GetResource();
        b.mapped = b.copies[0].mapped;
    } else if (desc.hostVisible) {
        auto a = hostBuffer(b.allocBytes, D3D12_HEAP_TYPE_UPLOAD, "CreateResource (host-visible buffer)", &b.mapped);
        if (!a) {
            return std::unexpected(a.error());
        }
        b.allocation = std::move(*a);
        b.resource = b.allocation->GetResource();
        std::memcpy(b.mapped, init.data(), init.size());
    } else {
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = b.allocBytes;
        rd.Height = 1;
        rd.DepthOrArraySize = 1;
        rd.MipLevels = 1;
        rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        rd.Flags = any(desc.usage, BufferUsage::Storage) ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS
                                                         : D3D12_RESOURCE_FLAG_NONE;
        D3D12MA::ALLOCATION_DESC ad{};
        ad.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        if (const HRESULT hr = allocator_->CreateResource(&ad, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr, &b.allocation,
                                                          IID_NULL, nullptr);
            FAILED(hr)) {
            return std::unexpected(hrError("CreateResource (buffer)", hr));
        }
        b.resource = b.allocation->GetResource();
        if (!init.empty()) {
            if (auto r = uploadBuffer(b, init); !r) {
                return std::unexpected(r.error());
            }
        }
    }
    if (!desc.dynamic) {
        setName(b.resource, desc.debugName);
    }
    drainMessages();
    return BufferHandle{buffers_.add(std::move(b))};
}

BufferBinding D3D12Device::allocTransient(uint64_t size, uint64_t align) {
    if (!recording_) {
        ENG_LOG_ERROR("d3d12: allocTransient outside beginFrame / submit");
        return {};
    }
    Frame& f = frames_[frameIndex_];
    if (!f.ring) {
        BufferDesc bd;
        bd.size = kTransientRingBytes;
        bd.usage = BufferUsage::Uniform;
        bd.hostVisible = true;
        bd.debugName = std::format("transient ring {}", frameIndex_);
        auto ring = createBuffer(bd, {});
        if (!ring) {
            ENG_LOG_ERROR("d3d12: allocTransient: {}", ring.error().message);
            return {};
        }
        f.ring = *ring;
    }
    Buffer* ring = buffers_.get(f.ring.id);
    const uint64_t a = std::max<uint64_t>(align, D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT);
    const uint64_t offset = (f.ringUsed + a - 1) / a * a;
    if (size == 0 || offset + size > ring->size) {
        ENG_LOG_ERROR("d3d12: allocTransient({}) does not fit the {}-byte frame ring", size, ring->size);
        return {};
    }
    f.ringUsed = offset + size;
    return BufferBinding{f.ring, offset, size, ring->mapped + offset};
}

// --- textures ---------------------------------------------------------------------------------------

uint32_t D3D12Device::sampleCounts(Format f) const {
    uint32_t counts = 1;
    for (uint32_t n = 2; n <= 32; n *= 2) {
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS q{toDxgiFormat(f), n, D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE, 0};
        if ((formatSampleCounts(caps_.msaaSampleCounts, f) & n) != 0 &&
            SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &q, sizeof(q))) &&
            q.NumQualityLevels > 0) {
            counts |= n;
        }
    }
    return counts;
}

Result<TextureHandle> D3D12Device::createTexture(const TextureDesc& desc, std::span<const SubresourceData> init) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    if (desc.width == 0 || desc.height == 0 || desc.mipLevels == 0 || desc.arrayLayers == 0) {
        return std::unexpected(Error{kExitUsage, "d3d12: createTexture with a zero dimension"});
    }
    if (auto r = checkTextureSamples(desc, !init.empty(), sampleCounts(desc.format), "d3d12"); !r) {
        return std::unexpected(r.error());
    }
    Texture t;
    t.desc = desc;
    t.format = toDxgiFormat(desc.format);
    if (t.format == DXGI_FORMAT_UNKNOWN) {
        return std::unexpected(Error{kExitUsage, std::format("d3d12: createTexture: format {} has no DXGI format",
                                                             toString(desc.format))});
    }
    if (any(desc.usage, TextureUsage::GenerateMips)) {
        if (!any(desc.usage, TextureUsage::RenderTarget) || !any(desc.usage, TextureUsage::Sampled)) {
            return std::unexpected(Error{kExitUsage, "d3d12: createTexture: GenerateMips needs RenderTarget | Sampled"});
        }
        if (!caps_.format(desc.format).mipGen) {
            return std::unexpected(Error{kExitUsage, std::format("d3d12: createTexture: {} has no mip generation on this "
                                                                 "device (FormatCaps::mipGen)",
                                                                 toString(desc.format))});
        }
    }
    if (isCompressed(desc.format)) {
        if (!caps_.format(desc.format).sample) {
            return std::unexpected(Error{kExitUsage, std::format("d3d12: createTexture: {} is not supported by this "
                                                                 "device",
                                                                 toString(desc.format))});
        }
        if (any(desc.usage, TextureUsage::RenderTarget | TextureUsage::DepthStencil | TextureUsage::Storage)) {
            return std::unexpected(Error{kExitUsage, std::format("d3d12: createTexture: {} can only be sampled",
                                                                 toString(desc.format))});
        }
        if (desc.width % 4 != 0 || desc.height % 4 != 0) {
            return std::unexpected(Error{kExitUsage, std::format("d3d12: createTexture: {} needs a base level whose "
                                                                 "size is a multiple of 4 ({}x{})",
                                                                 toString(desc.format), desc.width, desc.height)});
        }
    }
    const bool depth = isDepthFormat(desc.format);
    const bool sampled = any(desc.usage, TextureUsage::Sampled);
    if (depth && sampled && (desc.arrayLayers > 1 || desc.mipLevels > 1)) {
        return std::unexpected(Error{kExitUsage, "d3d12: createTexture: a sampled depth texture must be 2D with one "
                                                 "layer and one mip"});
    }
    if (depth && !init.empty()) {
        return std::unexpected(Error{kExitUsage, std::format("d3d12: createTexture: {} takes no initial data",
                                                             toString(desc.format))});
    }
    if (!init.empty()) {
        if (init.size() != size_t(desc.mipLevels) * desc.arrayLayers) {
            return std::unexpected(Error{kExitUsage, std::format("d3d12: createTexture: {} initial subresources, the "
                                                                 "texture has {} (mips x layers)",
                                                                 init.size(), desc.mipLevels * desc.arrayLayers)});
        }
        for (size_t i = 0; i < init.size(); ++i) {
            const uint32_t mip = static_cast<uint32_t>(i % desc.mipLevels);
            const uint32_t w = std::max(1u, desc.width >> mip), h = std::max(1u, desc.height >> mip);
            const uint32_t rowBytes = subresourceRowBytes(desc.format, w), rows = subresourceRows(desc.format, h);
            const uint32_t pitch = init[i].rowPitch ? init[i].rowPitch : rowBytes;
            if (pitch < rowBytes || init[i].data.size() < size_t(pitch) * (rows - 1) + rowBytes) {
                return std::unexpected(Error{kExitUsage, std::format("d3d12: createTexture: initial data of "
                                                                     "subresource {} is too small ({} bytes for {}x{})",
                                                                     i, init[i].data.size(), w, h)});
            }
        }
    }

    // A sampled depth texture is typeless, with a depth view for the attachment and a float colour view for sampling.
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = desc.width;
    rd.Height = desc.height;
    rd.DepthOrArraySize = static_cast<UINT16>(desc.arrayLayers);
    rd.MipLevels = static_cast<UINT16>(desc.mipLevels);
    rd.Format = !(depth && sampled)              ? t.format
                : desc.format == Format::D32_FLOAT ? DXGI_FORMAT_R32_TYPELESS
                                                   : DXGI_FORMAT_R24G8_TYPELESS;
    rd.SampleDesc.Count = desc.sampleCount;
    rd.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    D3D12_CLEAR_VALUE clear{};
    const D3D12_CLEAR_VALUE* optimized = nullptr;
    D3D12MA::ALLOCATION_DESC ad{};
    ad.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    if (any(desc.usage, TextureUsage::RenderTarget)) {
        rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        clear.Format = t.format;
        clear.Color[3] = 1.0f; // ColorAttachment's default; other clear colours are allowed (messages 820 / 821)
        optimized = &clear;
    }
    if (any(desc.usage, TextureUsage::DepthStencil)) {
        rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        if (!sampled) {
            rd.Flags |= D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
        }
        clear = {};
        clear.Format = t.format;
        clear.DepthStencil.Depth = 1.0f;
        optimized = &clear;
    }
    if (any(desc.usage, TextureUsage::Storage)) {
        rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    }
    if (optimized) {
        // Attachments get their own heap: a placed one would need a clear, discard or copy before any other first use.
        ad.Flags = D3D12MA::ALLOCATION_FLAG_COMMITTED;
    }
    // Also with initial data: uploadTexture records COMMON -> COPY_DEST. GPU-based validation sometimes keeps the initial state of a
    // texture after the upload has left it, and then reports the first draw that reads a texture made in COPY_DEST (error 1358;
    // tests/unit/rhi/manual/gbv_initial_state.cpp shows it without the engine).
    const D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    if (const HRESULT hr = allocator_->CreateResource(&ad, &rd, state, optimized, &t.allocation, IID_NULL, nullptr);
        FAILED(hr)) {
        return std::unexpected(hrError("CreateResource (texture)", hr));
    }
    t.resource = t.allocation->GetResource();
    t.planes = desc.format == Format::D24_UNORM_S8_UINT ? 2u : 1u;
    t.states.assign(size_t(desc.mipLevels) * desc.arrayLayers, state);
    setName(t.resource, desc.debugName);
    if (auto r = createViews(t); !r) {
        destroyViews(t);
        return std::unexpected(r.error());
    }
    if (!init.empty()) {
        if (auto r = uploadTexture(t, init); !r) {
            // The copies may be recorded already: keep the resource until the transfer list has run.
            destroyViews(t);
            defer([a = t.allocation] {});
            return std::unexpected(r.error());
        }
    }
    drainMessages();
    return TextureHandle{textures_.add(std::move(t))};
}

Result<void> D3D12Device::createViews(Texture& t) {
    const TextureDesc& d = t.desc;
    HRESULT hr = S_OK;
    if (any(d.usage, TextureUsage::RenderTarget)) {
        // ColorAttachment::{mipLevel, arrayLayer}: one RTV per subresource, layer * mipLevels + mip.
        for (uint32_t layer = 0; layer < d.arrayLayers; ++layer) {
            for (uint32_t mip = 0; mip < d.mipLevels; ++mip) {
                D3D12_RENDER_TARGET_VIEW_DESC v{};
                v.Format = t.format;
                if (d.sampleCount > 1) {
                    v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DMS;
                } else if (d.arrayLayers > 1) {
                    v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
                    v.Texture2DArray.MipSlice = mip;
                    v.Texture2DArray.FirstArraySlice = layer;
                    v.Texture2DArray.ArraySize = 1;
                } else {
                    v.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
                    v.Texture2D.MipSlice = mip;
                }
                const D3D12_CPU_DESCRIPTOR_HANDLE h = rtvHeap_.allocate(hr);
                if (FAILED(hr)) {
                    return std::unexpected(hrError("CreateDescriptorHeap (RTV)", hr));
                }
                device_->CreateRenderTargetView(t.resource, &v, h);
                t.rtvs.push_back(h);
            }
        }
    }
    if (any(d.usage, TextureUsage::DepthStencil)) {
        D3D12_DEPTH_STENCIL_VIEW_DESC v{};
        v.Format = t.format;
        v.ViewDimension = d.sampleCount > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D;
        t.dsv = dsvHeap_.allocate(hr);
        if (FAILED(hr)) {
            return std::unexpected(hrError("CreateDescriptorHeap (DSV)", hr));
        }
        device_->CreateDepthStencilView(t.resource, &v, t.dsv);
    }
    if (any(d.usage, TextureUsage::Sampled)) {
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format = d.format == Format::D32_FLOAT           ? DXGI_FORMAT_R32_FLOAT
                   : d.format == Format::D24_UNORM_S8_UINT ? DXGI_FORMAT_R24_UNORM_X8_TYPELESS
                                                           : t.format;
        v.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        if (d.cube) {
            v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            v.TextureCube.MipLevels = d.mipLevels;
        } else if (d.arrayLayers > 1) {
            v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            v.Texture2DArray.MipLevels = d.mipLevels;
            v.Texture2DArray.ArraySize = d.arrayLayers;
        } else {
            v.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            v.Texture2D.MipLevels = d.mipLevels;
        }
        t.srv = srvHeap_.allocate(hr);
        if (FAILED(hr)) {
            return std::unexpected(hrError("CreateDescriptorHeap (SRV)", hr));
        }
        device_->CreateShaderResourceView(t.resource, &v, t.srv);
    }
    return {};
}

// A CPU descriptor is read when a command is recorded, never by the GPU: it can be reused at once.
void D3D12Device::destroyViews(const Texture& t) {
    for (const D3D12_CPU_DESCRIPTOR_HANDLE h : t.rtvs) {
        rtvHeap_.release(h);
    }
    dsvHeap_.release(t.dsv);
    srvHeap_.release(t.srv);
}

// --- samplers, shaders ------------------------------------------------------------------------------

Result<SamplerHandle> D3D12Device::createSampler(const SamplerDesc& desc) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    Sampler s;
    // D3D12_FILTER encoding = D3D11_FILTER: min linear 0x10, mag linear 0x4, mip linear 0x1.
    s.desc.Filter = static_cast<D3D12_FILTER>((desc.minFilter == Filter::Linear ? 0x10 : 0) |
                                              (desc.magFilter == Filter::Linear ? 0x4 : 0) |
                                              (desc.mipFilter == Filter::Linear ? 0x1 : 0));
    s.desc.AddressU = toD3D(desc.addressU);
    s.desc.AddressV = toD3D(desc.addressV);
    s.desc.AddressW = toD3D(desc.addressW);
    const uint32_t aniso = std::clamp<uint32_t>(desc.maxAnisotropy, 1u, std::max(1u, caps_.maxSamplerAnisotropy));
    if (aniso > 1) {
        s.desc.Filter = D3D12_FILTER_ANISOTROPIC;
    }
    s.desc.MaxAnisotropy = aniso;
    s.desc.MipLODBias = std::clamp(desc.mipLodBias, D3D12_MIP_LOD_BIAS_MIN, D3D12_MIP_LOD_BIAS_MAX);
    s.desc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
    s.desc.MinLOD = 0.0f;
    s.desc.MaxLOD = desc.maxLod >= kNoLodClamp ? D3D12_FLOAT32_MAX : desc.maxLod;
    return SamplerHandle{samplers_.add(s)}; // no API object: descriptors are written into sampler tables
}

Result<ShaderHandle> D3D12Device::createShader(const ShaderBlob& blob) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    if (blob.backend != Backend::D3D12) {
        return std::unexpected(Error{kExitUsage, "d3d12: createShader with a " + std::string(toString(blob.backend)) +
                                                     " blob (" + blob.entry + ")"});
    }
    if (blob.code.size() < 20 || std::memcmp(blob.code.data(), "DXBC", 4) != 0) {
        return std::unexpected(Error{kExitUsage, "d3d12: " + blob.entry + " is not a DXIL container"});
    }
    Shader s{blob.stage, blob.entry, blob.code, blob.reflection, {}};
    if (blob.stage == ShaderStage::Vertex) {
        auto inputs = readInputSignature(blob.code);
        if (!inputs) {
            return std::unexpected(Error{kExitUsage, "d3d12: " + blob.entry + ": malformed DXIL input signature"});
        }
        s.inputs = std::move(*inputs);
    }
    return ShaderHandle{shaders_.add(std::move(s))};
}

} // namespace eng::rhi::d3d12
