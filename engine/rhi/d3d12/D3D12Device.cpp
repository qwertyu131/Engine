// D3D12 device (plan F7 Task 2): adapter / WARP selection, feature checks, caps, frames, submission, device loss,
// readback, teardown.
#include "D3D12Common.h"

#include "core/Log.h"

#include <algorithm>
#include <format>
#include <utility>

namespace eng::rhi {
Result<std::unique_ptr<IDevice>> createD3D12Device(const DeviceDesc& desc) {
    return d3d12::D3D12Device::create(desc);
}
} // namespace eng::rhi

namespace eng::rhi::d3d12 {

// --- errors, device loss ----------------------------------------------------------------------------

bool D3D12Device::removed() {
    if (!deviceLost_ && device_) {
        if (const HRESULT hr = device_->GetDeviceRemovedReason(); FAILED(hr)) {
            deviceLost_ = true;
            removedReason_ = hr;
            ENG_LOG_ERROR("d3d12: device removed ({})", hrString(hr));
        }
    }
    return deviceLost_;
}

Error D3D12Device::removedError() const {
    return Error{kExitDeviceLost, "d3d12: device removed (" + hrString(removedReason_) + ")"};
}

Error D3D12Device::hrError(const char* what, HRESULT hr) {
    drainMessages();
    if (removed()) {
        return removedError();
    }
    if (validationErrors_ > 0) {
        Error e = validationError();
        e.message = std::format("d3d12: {} failed ({}); {}", what, hrString(hr), e.message);
        return e;
    }
    return Error{kExitUsage, std::format("d3d12: {} failed ({})", what, hrString(hr))};
}

// --- creation ---------------------------------------------------------------------------------------

Result<std::unique_ptr<IDevice>> D3D12Device::create(const DeviceDesc& desc) {
    std::unique_ptr<D3D12Device> dev(new D3D12Device());
    if (auto r = dev->init(desc); !r) {
        return std::unexpected(r.error());
    }
    return std::unique_ptr<IDevice>(std::move(dev));
}

Result<void> D3D12Device::pickAdapter(const DeviceDesc& desc, ComPtr<IDXGIAdapter1>& adapter) {
    if (desc.warp) {
        if (const HRESULT hr = factory_->EnumWarpAdapter(IID_PPV_ARGS(&adapter)); FAILED(hr)) {
            return std::unexpected(Error{kExitNoBackend, "d3d12: EnumWarpAdapter failed (" + hrString(hr) + ")"});
        }
        return {};
    }
    if (desc.adapterIndex >= 0) {
        if (FAILED(factory_->EnumAdapters1(static_cast<UINT>(desc.adapterIndex), &adapter))) {
            return std::unexpected(Error{kExitUsage, std::format("d3d12: --adapter {} out of range", desc.adapterIndex)});
        }
        return {};
    }
    for (UINT i = 0; SUCCEEDED(factory_->EnumAdapterByGpuPreference(i, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                                    IID_PPV_ARGS(adapter.ReleaseAndGetAddressOf())));
         ++i) {
        DXGI_ADAPTER_DESC1 ad{};
        adapter->GetDesc1(&ad);
        if (!(ad.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            return {};
        }
    }
    adapter.Reset();
    return std::unexpected(Error{kExitNoBackend, "d3d12: no hardware adapter"});
}

Result<void> D3D12Device::init(const DeviceDesc& desc) {
    validation_ = desc.validation;
    gpuValidation_ = desc.validation && desc.gpuValidation;
    if (desc.adapterIndex >= 0 && desc.warp) {
        return std::unexpected(Error{kExitUsage, "d3d12: --adapter and --warp are exclusive"});
    }
    if (const HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_)); FAILED(hr)) {
        return std::unexpected(Error{kExitNoBackend, "d3d12: CreateDXGIFactory2 (IDXGIFactory6) failed (" + hrString(hr) + ")"});
    }
    ComPtr<IDXGIAdapter1> adapter;
    if (auto r = pickAdapter(desc, adapter); !r) {
        return r;
    }
    DXGI_ADAPTER_DESC1 ad{};
    adapter->GetDesc1(&ad);
    const std::string name = narrow(ad.Description);

    // The debug layer is process-wide and must be on before the device exists.
    if (auto r = acquireValidationSettings(validation_, gpuValidation_); !r) {
        return r;
    }
    settingsHeld_ = true;
    if (const HRESULT hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_)); FAILED(hr)) {
        return std::unexpected(Error{kExitNoBackend, std::format("d3d12: adapter '{}' lacks feature level 12_0 "
                                                                 "(D3D12CreateDevice: {})",
                                                                 name, hrString(hr))});
    }
    luid_ = ad.AdapterLuid;
    acquireAdapter(luid_);
    luidHeld_ = true;
    if (validation_) {
        if (FAILED(device_.As(&infoQueue_))) {
            return std::unexpected(Error{kExitValidation, "validation layer not available: ID3D12InfoQueue"});
        }
        // Plan F7 D7: only the two optimized-clear-value hints are filtered. RHI clear colours are per pass, so no value
        // given at creation can match them. INFO messages are stored too, hence no count limit (the queue is polled).
        static_assert(D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE == 820);
        static_assert(D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE == 821);
        D3D12_MESSAGE_ID denied[] = {D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE,
                                     D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE};
        D3D12_INFO_QUEUE_FILTER filter{};
        filter.DenyList.NumIDs = 2;
        filter.DenyList.pIDList = denied;
        infoQueue_->SetMessageCountLimit(UINT64_MAX);
        if (const HRESULT hr = infoQueue_->PushStorageFilter(&filter); FAILED(hr)) {
            return std::unexpected(hrError("ID3D12InfoQueue::PushStorageFilter", hr));
        }
    }

    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_0};
    if (FAILED(device_->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm))) ||
        sm.HighestShaderModel < D3D_SHADER_MODEL_6_0) {
        return std::unexpected(Error{kExitNoBackend, std::format("d3d12: adapter '{}' lacks shader model 6.0", name)});
    }
    const D3D_FEATURE_LEVEL wanted[] = {D3D_FEATURE_LEVEL_12_2, D3D_FEATURE_LEVEL_12_1, D3D_FEATURE_LEVEL_12_0};
    D3D12_FEATURE_DATA_FEATURE_LEVELS fl{static_cast<UINT>(std::size(wanted)), wanted, D3D_FEATURE_LEVEL_12_0};
    if (const HRESULT hr = device_->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS, &fl, sizeof(fl)); FAILED(hr)) {
        return std::unexpected(hrError("CheckFeatureSupport(FEATURE_LEVELS)", hr));
    }

    D3D12_COMMAND_QUEUE_DESC qd{};
    qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (const HRESULT hr = device_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_)); FAILED(hr)) {
        return std::unexpected(hrError("CreateCommandQueue", hr));
    }
    if (const HRESULT hr = device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)); FAILED(hr)) {
        return std::unexpected(hrError("CreateFence", hr));
    }
    fenceEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!fenceEvent_) {
        return std::unexpected(hrError("CreateEvent (fence)", HRESULT_FROM_WIN32(GetLastError())));
    }
    D3D12MA::ALLOCATOR_DESC al{};
    al.pDevice = device_.Get();
    al.pAdapter = adapter.Get();
    // Small buffers come from the heap blocks too: the overlay makes new vertex / index buffers (and their upload memory)
    // every frame, and a committed resource is a heap creation and release each, some milliseconds per frame.
    al.Flags = D3D12MA::ALLOCATOR_FLAG_DONT_PREFER_SMALL_BUFFERS_COMMITTED;
    if (const HRESULT hr = D3D12MA::CreateAllocator(&al, &allocator_); FAILED(hr)) {
        return std::unexpected(hrError("D3D12MA::CreateAllocator", hr));
    }
    for (Frame& f : frames_) {
        if (const HRESULT hr = device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.allocator));
            FAILED(hr)) {
            return std::unexpected(hrError("CreateCommandAllocator", hr));
        }
    }
    HRESULT hr = device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, frames_[0].allocator.Get(), nullptr,
                                            IID_PPV_ARGS(&frameList_));
    if (SUCCEEDED(hr)) {
        hr = frameList_->Close(); // beginFrame resets it
    }
    if (FAILED(hr)) {
        return std::unexpected(hrError("CreateCommandList", hr));
    }
    if (UINT64 ticks = 0; SUCCEEDED(queue_->GetTimestampFrequency(&ticks)) && ticks > 0) {
        D3D12_QUERY_HEAP_DESC th{};
        th.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
        th.Count = 2 * kFramesInFlight;
        if (hr = device_->CreateQueryHeap(&th, IID_PPV_ARGS(&timestampHeap_)); FAILED(hr)) {
            return std::unexpected(hrError("CreateQueryHeap (timestamps)", hr));
        }
        auto buffer = hostBuffer(th.Count * sizeof(uint64_t), D3D12_HEAP_TYPE_READBACK, "CreateResource (timestamps)",
                                 nullptr);
        if (!buffer) {
            return std::unexpected(buffer.error());
        }
        timestamps_ = std::move(*buffer);
        timestampFrequency_ = ticks;
    }
    rtvHeap_.init(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kRtvHeapDescriptors);
    dsvHeap_.init(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, kDsvHeapDescriptors);
    srvHeap_.init(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1024);
    hr = viewHeap_.init(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, "CBV_SRV_UAV", kViewHeapDescriptors);
    if (SUCCEEDED(hr)) {
        hr = samplerHeap_.init(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, "sampler", kSamplerHeapDescriptors);
    }
    if (FAILED(hr)) {
        return std::unexpected(hrError("CreateDescriptorHeap (shader visible)", hr));
    }
    samplerTables_.init(device_.Get(), &samplerHeap_);
    cmdList_ = std::make_unique<D3D12CommandList>(*this);

    caps_.backend = Backend::D3D12;
    caps_.tier = 2;
    caps_.apiVersion = std::format("{}_{}", (static_cast<int>(fl.MaxSupportedFeatureLevel) >> 12) & 0xF,
                                   (static_cast<int>(fl.MaxSupportedFeatureLevel) >> 8) & 0xF);
    caps_.adapterName = name;
    caps_.vendorId = ad.VendorId;
    caps_.software = desc.warp || (ad.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
    queryCaps();
    drainMessages();
    if (validationErrors_ > 0) {
        return std::unexpected(validationError());
    }
    ENG_LOG_INFO("d3d12: {} (FL {}){}{}", caps_.adapterName, caps_.apiVersion, validation_ ? ", debug layer" : "",
                 gpuValidation_ ? ", GPU-based validation" : "");
    return {};
}

void D3D12Device::queryCaps() {
    caps_.maxTexture2D = D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION;
    caps_.maxCubeSize = D3D12_REQ_TEXTURECUBE_DIMENSION;
    caps_.maxColorAttachments = D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT;
    caps_.maxVertexAttributes = D3D12_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT;
    caps_.maxUniformBufferBytes = uint64_t(D3D12_REQ_CONSTANT_BUFFER_ELEMENT_COUNT) * 16u;
    caps_.maxSamplerAnisotropy = D3D12_REQ_MAXANISOTROPY;
    D3D12_FEATURE_DATA_D3D12_OPTIONS o{};
    device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &o, sizeof(o));
    // Descriptors one stage can see, by resource binding tier (Direct3D 12 "Hardware Tiers"): "the full heap" = the
    // 1 000 000 descriptors every device has.
    constexpr uint32_t kHeap = D3D12_MAX_SHADER_VISIBLE_DESCRIPTOR_HEAP_SIZE_TIER_1;
    const bool tier2 = o.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_2;
    const bool tier3 = o.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_3;
    caps_.maxBindingsPerStage.cbuffer = tier3 ? kHeap : uint32_t(D3D12_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT);
    caps_.maxBindingsPerStage.texture = tier2 ? kHeap : uint32_t(D3D12_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT);
    caps_.maxBindingsPerStage.sampler =
        tier2 ? uint32_t(D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE) : uint32_t(D3D12_COMMONSHADER_SAMPLER_SLOT_COUNT);
    caps_.maxBindingsPerStage.storage = tier3 ? kHeap : uint32_t(D3D12_UAV_SLOT_COUNT);
    caps_.computeShaders = true;
    caps_.storageBuffers = true;
    caps_.vertexStorageBuffers = true;
    caps_.maxStorageBuffers = uniformStorageLimits(caps_);

    const auto support = [&](DXGI_FORMAT f) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT s{f, D3D12_FORMAT_SUPPORT1_NONE, D3D12_FORMAT_SUPPORT2_NONE};
        const bool ok = f != DXGI_FORMAT_UNKNOWN &&
                        SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &s, sizeof(s)));
        return ok ? s.Support1 : D3D12_FORMAT_SUPPORT1_NONE;
    };
    caps_.formatSupport.clear();
    for (const Format f : allFormats()) {
        const D3D12_FORMAT_SUPPORT1 s = support(toDxgiFormat(f));
        const bool tex2D = (s & D3D12_FORMAT_SUPPORT1_TEXTURE2D) != 0;
        FormatCaps c;
        c.sample = tex2D && (s & D3D12_FORMAT_SUPPORT1_SHADER_LOAD);
        c.filter = tex2D && (s & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE);
        c.render = (s & D3D12_FORMAT_SUPPORT1_RENDER_TARGET) != 0;
        c.blend = c.render && (s & D3D12_FORMAT_SUPPORT1_BLENDABLE);
        c.depth = (s & D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL) != 0;
        c.vertex = (s & D3D12_FORMAT_SUPPORT1_IA_VERTEX_BUFFER) != 0;
        c.mipGen = c.render && c.filter; // generateMips draws each level
        caps_.formatSupport.emplace_back(f, c);
    }
    const auto sampled = [&](std::initializer_list<Format> fs) {
        return std::all_of(fs.begin(), fs.end(), [&](Format f) { return caps_.format(f).filter; });
    };
    caps_.bc = sampled({Format::BC1_UNORM, Format::BC2_UNORM, Format::BC3_UNORM, Format::BC4_UNORM, Format::BC5_UNORM});
    caps_.bc6h7 = sampled({Format::BC6H_UFLOAT, Format::BC7_UNORM});
    caps_.etc2 = false; // no ETC2 / EAC / ASTC formats in DXGI
    caps_.astc = false;

    caps_.msaaSampleCounts = 0;
    for (uint32_t bit = 0; bit <= 5; ++bit) {
        const auto levels = [&](DXGI_FORMAT f) {
            D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS q{f, 1u << bit, D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE, 0};
            return SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &q, sizeof(q)))
                       ? q.NumQualityLevels
                       : 0u;
        };
        if (levels(DXGI_FORMAT_R8G8B8A8_UNORM) > 0 && levels(DXGI_FORMAT_D32_FLOAT) > 0) {
            caps_.msaaSampleCounts |= 1u << bit;
        }
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS1 o1{};
    D3D12_FEATURE_DATA_D3D12_OPTIONS4 o4{};
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 o5{};
    caps_.waveOps = SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &o1, sizeof(o1))) && o1.WaveOps;
    caps_.float16 = SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS4, &o4, sizeof(o4))) &&
                    o4.Native16BitShaderOpsSupported;
    caps_.rayTracing = SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &o5, sizeof(o5))) &&
                       o5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_0;
    caps_.bindless = tier2; // unbounded SRV ranges, unpopulated descriptors allowed
    caps_.timestampQueries = timestampHeap_ != nullptr;
}

// --- teardown ---------------------------------------------------------------------------------------

D3D12Device::~D3D12Device() {
    swapchains_.clear([this](Swapchain& sc) { destroySwapchain(sc); });
    if (fence_ && nextSerial_ > 1) {
        (void)waitSerial(nextSerial_ - 1); // bounded: returns at once after a device removal
    }
    runDeferred(true);
    openBatch_ = {}; // recorded but never submitted uploads
    transferBatches_.clear();
    textures_.clear([](Texture&) {});
    buffers_.clear([](Buffer&) {});
    samplers_.clear([](Sampler&) {});
    bindGroups_.clear([](std::shared_ptr<const BindGroup>&) {});
    pipelines_.clear([](Pipeline&) {});
    shaders_.clear([](Shader&) {});
    cmdList_.reset();
    frameList_.Reset();
    transferList_.Reset();
    for (Frame& f : frames_) {
        f.allocator.Reset();
    }
    timestampHeap_.Reset();
    timestamps_.Reset();
    rtvHeap_.shutdown();
    dsvHeap_.shutdown();
    srvHeap_.shutdown();
    samplerTables_.shutdown();
    viewHeap_.shutdown();
    samplerHeap_.shutdown();
    rootLayouts_.clear();
    mipPipelines_.clear();
    mipRoot_.Reset();
    allocator_.Reset();
    if (fenceEvent_) {
        CloseHandle(fenceEvent_);
        fenceEvent_ = nullptr;
    }
    fence_.Reset();
    queue_.Reset();
    const bool last = luidHeld_ && releaseAdapter(luid_);
    if (last) {
        reportLiveObjects(); // before the last release; another live device of the adapter would report its own objects
    }
    infoQueue_.Reset();
    device_.Reset();
    if (settingsHeld_) {
        releaseValidationSettings();
    }
}

NativeHandles D3D12Device::nativeHandles() const {
    NativeHandles h;
    h.backend = Backend::D3D12;
    h.d3d12Device = device_.Get();
    h.d3d12Queue = queue_.Get();
    return h;
}

// --- frames, submission -----------------------------------------------------------------------------

Result<void> D3D12Device::waitSerial(uint64_t serial) {
    if (fence_->GetCompletedValue() < serial) {
        if (const HRESULT hr = fence_->SetEventOnCompletion(serial, fenceEvent_); FAILED(hr)) {
            return std::unexpected(hrError("SetEventOnCompletion", hr));
        }
        while (fence_->GetCompletedValue() < serial) {
            const DWORD w = WaitForSingleObject(fenceEvent_, 1000);
            if (w == WAIT_FAILED) {
                return std::unexpected(hrError("WaitForSingleObject (fence event)", HRESULT_FROM_WIN32(GetLastError())));
            }
            if (w == WAIT_TIMEOUT && removed()) {
                break;
            }
        }
    }
    if (removed()) { // a removed device completes its fences with UINT64_MAX
        drainMessages();
        return std::unexpected(removedError());
    }
    completedSerial_ = std::max(completedSerial_, serial);
    drainMessages(); // GPU-based validation reports when the GPU has run the lists
    return {};
}

Result<void> D3D12Device::submitList(ID3D12GraphicsCommandList* list, uint64_t& serial) {
    serial = 0;
    if (const HRESULT hr = list->Close(); FAILED(hr)) {
        return std::unexpected(hrError("ID3D12GraphicsCommandList::Close", hr));
    }
    ID3D12CommandList* lists[] = {list};
    queue_->ExecuteCommandLists(1, lists);
    serial = nextSerial_++;
    if (const HRESULT hr = queue_->Signal(fence_.Get(), serial); FAILED(hr)) {
        return std::unexpected(hrError("ID3D12CommandQueue::Signal", hr));
    }
    drainMessages();
    return {};
}

void D3D12Device::readTimestamps() {
    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        const uint32_t slot = (frameIndex_ + i) % kFramesInFlight;
        Frame& f = frames_[slot];
        if (!f.timed || f.serial > completedSerial_) {
            continue;
        }
        f.timed = false;
        const D3D12_RANGE range{2 * slot * sizeof(uint64_t), (2 * slot + 2) * sizeof(uint64_t)};
        void* p = nullptr;
        if (SUCCEEDED(timestamps_->GetResource()->Map(0, &range, &p))) {
            const uint64_t* ticks = static_cast<const uint64_t*>(p) + 2 * slot;
            gpuFrameMs_ = ticks[1] > ticks[0] ? double(ticks[1] - ticks[0]) * 1000.0 / double(timestampFrequency_) : 0.0;
            const D3D12_RANGE none{0, 0}; // the CPU wrote nothing
            timestamps_->GetResource()->Unmap(0, &none);
        }
    }
}

Result<void> D3D12Device::submitFrame() {
    Frame& f = frames_[frameIndex_];
    if (timing_) {
        frameList_->EndQuery(timestampHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frameIndex_ + 1);
        frameList_->ResolveQueryData(timestampHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frameIndex_, 2,
                                     timestamps_->GetResource(), 2 * frameIndex_ * sizeof(uint64_t));
    }
    const auto uploads = flushTransfers(); // before the frame's list, on the same queue
    recording_ = false;
    ++frameEpoch_;
    const auto r = submitList(frameList_.Get(), f.serial);
    f.timed = timing_ && f.serial != 0;
    timing_ = false;
    if (f.serial == 0) {
        f.serial = nextSerial_ - 1; // not submitted: nothing of this frame is on the GPU
    }
    resolveDeferred(f.serial);
    frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
    return uploads ? r : uploads;
}

ICommandList& D3D12Device::beginFrame() {
    ENG_ASSERT_MSG(!recording_, "beginFrame while a frame is open");
    recording_ = true;
    ++frameEpoch_;
    Frame& f = frames_[frameIndex_];
    f.ringUsed = 0;
    ID3D12GraphicsCommandList* list = nullptr;
    if (!removed()) {
        if (auto r = waitSerial(f.serial); !r) {
            ENG_LOG_ERROR("{}", r.error().message);
        } else {
            runDeferred(false);
            readTimestamps();
            f.timed = false;
            HRESULT hr = f.allocator->Reset();
            if (SUCCEEDED(hr)) {
                hr = frameList_->Reset(f.allocator.Get(), nullptr);
            }
            if (SUCCEEDED(hr)) {
                list = frameList_.Get();
                if (timestampHeap_) {
                    list->EndQuery(timestampHeap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 2 * frameIndex_);
                    timing_ = true;
                }
            } else {
                ENG_LOG_ERROR("{}", hrError("open the frame's command list", hr).message);
            }
        }
    }
    cmdList_->begin(list); // null after a removal: recording does nothing, submitAndWait returns exit 5
    return *cmdList_;
}

Result<void> D3D12Device::submitAndWait() {
    if (removed()) {
        recording_ = false;
        drainMessages();
        return std::unexpected(removedError());
    }
    if (recording_) {
        if (auto r = submitFrame(); !r) {
            return r;
        }
    } else if (auto r = flushTransfers(); !r) {
        return r;
    }
    if (auto r = waitSerial(nextSerial_ - 1); !r) {
        return r;
    }
    runDeferred(false);
    readTimestamps();
    return frameStatus();
}

Result<void> D3D12Device::frameStatus() {
    const std::optional<Error> samples = cmdList_->samples_.take();
    if (validationErrors_ > 0) {
        return std::unexpected(validationError());
    }
    if (samples) {
        return std::unexpected(*samples);
    }
    return {};
}

// --- deferred destruction ---------------------------------------------------------------------------

void D3D12Device::defer(std::function<void()> fn) {
    // An open frame or open transfer list may use the object: its submission gets the serial (resolveDeferred).
    deferred_.emplace_back(releaseSerial(), std::move(fn));
}

void D3D12Device::resolveDeferred(uint64_t serial) {
    for (auto& d : deferred_) {
        if (d.first == kOpenSerial) {
            d.first = serial;
        }
    }
    viewHeap_.resolveOpen(serial);
    samplerHeap_.resolveOpen(serial);
}

void D3D12Device::runDeferred(bool all) {
    do {
        const auto it = std::stable_partition(deferred_.begin(), deferred_.end(),
                                              [&](const auto& d) { return !all && d.first > completedSerial_; });
        // Out of the list first: a release of foreign code may destroy objects and defer again.
        std::vector<std::pair<uint64_t, std::function<void()>>> due(std::make_move_iterator(it),
                                                                    std::make_move_iterator(deferred_.end()));
        deferred_.erase(it, deferred_.end());
        for (auto& d : due) {
            d.second();
        }
    } while (all && !deferred_.empty());
    viewHeap_.retire(completedSerial_);
    samplerHeap_.retire(completedSerial_);
    for (TransferBatch& b : transferBatches_) {
        if (all || b.serial <= completedSerial_) {
            b.staging.clear(); // the command allocator stays for openTransfers
        }
    }
}

void D3D12Device::destroy(Handle h) {
    switch (h.type) {
    case HandleType::Buffer:
        if (auto b = buffers_.remove(h.id)) {
            defer([b = std::move(*b)] {});
        }
        break;
    case HandleType::Texture:
        if (auto t = textures_.remove(h.id)) {
            destroyViews(*t);
            viewHeap_.free(t->mipViews, t->mipViewCount, releaseSerial());
            defer([a = t->allocation] {});
        }
        break;
    case HandleType::Pipeline:
        if (auto p = pipelines_.remove(h.id)) {
            defer([state = p->state] {}); // the root signature stays in rootLayouts_
        }
        break;
    case HandleType::BindGroup:
        if (auto g = bindGroups_.remove(h.id)) {
            releaseDescriptors(**g, releaseSerial());
        }
        break;
    case HandleType::Swapchain:
        if (auto sc = swapchains_.remove(h.id)) {
            destroySwapchain(*sc);
        }
        break;
    case HandleType::Shader: shaders_.remove(h.id); break;
    case HandleType::Sampler: samplers_.remove(h.id); break;
    default: ENG_ASSERT_MSG(false, "destroy: handle type not supported by the D3D12 backend yet"); break;
    }
}

// --- readback ---------------------------------------------------------------------------------------

Result<Image> D3D12Device::readback(TextureHandle handle) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    if (recording_) {
        return std::unexpected(Error{kExitUsage, "d3d12: readback during an open frame (call submitAndWait first)"});
    }
    Texture* t = textures_.get(handle.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "d3d12: readback of an invalid texture handle"});
    }
    if (t->desc.sampleCount != 1) {
        return std::unexpected(multisampleReadback("d3d12"));
    }
    const Format fmt = t->desc.format;
    if (fmt != Format::RGBA8_UNORM && fmt != Format::RGBA8_SRGB && fmt != Format::BGRA8_UNORM &&
        fmt != Format::BGRA8_SRGB) {
        return std::unexpected(Error{kExitUsage, std::string("d3d12: readback of ") + toString(fmt) + " not supported"});
    }
    if (!t->written) {
        return std::unexpected(Error{kExitUsage, "d3d12: readback of a texture that was never written"});
    }
    if (!any(t->desc.usage, TextureUsage::CopySrc)) {
        return std::unexpected(Error{kExitUsage, "d3d12: readback needs TextureUsage::CopySrc"});
    }
    auto bytes = copyOut(*t, 0, 0);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    Image img;
    img.width = t->desc.width;
    img.height = t->desc.height;
    img.rgba8.resize(bytes->size());
    std::transform(bytes->begin(), bytes->end(), img.rgba8.begin(), [](std::byte b) { return std::to_integer<uint8_t>(b); });
    if (fmt == Format::BGRA8_UNORM || fmt == Format::BGRA8_SRGB) {
        for (size_t i = 0; i < img.rgba8.size(); i += 4) {
            std::swap(img.rgba8[i], img.rgba8[i + 2]);
        }
    }
    return img;
}

Result<std::vector<std::byte>> D3D12Device::readbackSubresource(TextureHandle handle, uint32_t mip, uint32_t layer) {
    if (removed()) {
        return std::unexpected(removedError());
    }
    if (recording_) {
        return std::unexpected(Error{kExitUsage, "d3d12: readbackSubresource during an open frame (call submitAndWait "
                                                 "first)"});
    }
    Texture* t = textures_.get(handle.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "d3d12: readbackSubresource of an invalid texture handle"});
    }
    const TextureDesc& d = t->desc;
    if (d.sampleCount != 1) {
        return std::unexpected(multisampleReadback("d3d12"));
    }
    if (mip >= d.mipLevels || layer >= d.arrayLayers) {
        return std::unexpected(Error{kExitUsage, std::format("d3d12: readbackSubresource mip {} layer {} out of range "
                                                             "({} mips, {} layers)",
                                                             mip, layer, d.mipLevels, d.arrayLayers)});
    }
    if (isCompressed(d.format) || isDepthFormat(d.format) || formatBytes(d.format) == 0) {
        return std::unexpected(Error{kExitUsage, std::string("d3d12: readbackSubresource of ") + toString(d.format) +
                                                     " not supported"});
    }
    if (!t->written) {
        return std::unexpected(Error{kExitUsage, "d3d12: readbackSubresource of a texture that was never written"});
    }
    if (!any(d.usage, TextureUsage::CopySrc)) {
        return std::unexpected(Error{kExitUsage, "d3d12: readbackSubresource needs TextureUsage::CopySrc"});
    }
    return copyOut(*t, mip, layer);
}

} // namespace eng::rhi::d3d12
