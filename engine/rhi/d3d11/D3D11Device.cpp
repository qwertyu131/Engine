// D3D11 device: adapter / WARP selection, feature-level cap, debug layer + info queue, frames,
// submission, readback (plan F2 Task 2).
#include "D3D11Common.h"

#include "core/Log.h"

#include <windows.h>

#include <cstring>
#include <format>
#include <thread>

namespace eng::rhi {
Result<std::unique_ptr<IDevice>> createD3D11Device(const DeviceDesc& desc) {
    return d3d11::D3D11Device::create(desc);
}
} // namespace eng::rhi

namespace eng::rhi::d3d11 {

Error D3D11Device::hrError(const char* what, long hr) {
    drainMessages();
    if (device_) {
        const HRESULT removed = device_->GetDeviceRemovedReason();
        if (FAILED(removed)) {
            deviceLost_ = true;
            return Error{kExitDeviceLost, std::format("d3d11: {} failed ({}); device removed: {}", what, hrString(hr),
                                                      hrString(removed))};
        }
    }
    if (validationErrors_ > 0) {
        Error e = validationError();
        e.message = std::format("d3d11: {} failed ({}); {}", what, hrString(hr), e.message);
        return e;
    }
    return Error{kExitUsage, std::format("d3d11: {} failed ({})", what, hrString(hr))};
}

namespace {

// Feature-level limits of the Windows SDK headers (10.0.26100). d3d10.h / d3d10_1.h are not included next to
// d3d11.h; their values (FL10_x) are copied here with the header they come from:
constexpr uint32_t kD3D10Texture2D = 8192;      // d3d10.h D3D10_REQ_TEXTURE2D_U_OR_V_DIMENSION
constexpr uint32_t kD3D10TextureCube = 8192;    // d3d10.h D3D10_REQ_TEXTURECUBE_DIMENSION
constexpr uint32_t kD3D10VertexInputs = 16;     // d3d10.h D3D10_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT
constexpr uint32_t kD3D10_1VertexInputs = 32;   // d3d10_1.h D3D10_1_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT
static_assert(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT == 8); // = d3d10.h D3D10_SIMULTANEOUS_RENDER_TARGET_COUNT
static_assert(D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT == 4096); // = d3d10.h D3D10_REQ_CONSTANT_BUFFER_ELEMENT_COUNT
static_assert(D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT == 14); // = D3D10_COMMONSHADER_...
static_assert(D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT == 128);     // = D3D10_COMMONSHADER_...
static_assert(D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT == 16);             // = D3D10_COMMONSHADER_...

} // namespace

void D3D11Device::queryCaps(D3D_FEATURE_LEVEL level) {
    const bool fl11 = level >= D3D_FEATURE_LEVEL_11_0;
    const bool fl10_1 = level >= D3D_FEATURE_LEVEL_10_1;
    caps_.maxTexture2D = fl11 ? D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION : kD3D10Texture2D;
    caps_.maxCubeSize = fl11 ? D3D11_REQ_TEXTURECUBE_DIMENSION : kD3D10TextureCube;
    caps_.maxColorAttachments = D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT;
    caps_.maxVertexAttributes =
        fl11 ? D3D11_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT : (fl10_1 ? kD3D10_1VertexInputs : kD3D10VertexInputs);
    caps_.maxUniformBufferBytes = uint64_t(D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT) * 16u;
    caps_.maxSamplerAnisotropy = D3D11_REQ_MAXANISOTROPY; // 16 at every feature level (plan F6 Task 2)
    caps_.maxBindingsPerStage.cbuffer = D3D11_COMMONSHADER_CONSTANT_BUFFER_API_SLOT_COUNT;
    caps_.maxBindingsPerStage.texture = D3D11_COMMONSHADER_INPUT_RESOURCE_SLOT_COUNT;
    caps_.maxBindingsPerStage.sampler = D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT;
    // UAVs: pixel / compute stage only, FL11_0 8, FL11_1 64, none below FL11 in the graphics stages.
    caps_.maxBindingsPerStage.storage =
        level >= D3D_FEATURE_LEVEL_11_1 ? D3D11_1_UAV_SLOT_COUNT : (fl11 ? D3D11_PS_CS_UAV_REGISTER_COUNT : 0u);

    // Compute: FL11 always; FL10_x only as the optional CS 4.x (+ raw / structured buffers in CS).
    if (fl11) {
        caps_.computeShaders = true;
    } else {
        D3D11_FEATURE_DATA_D3D10_X_HARDWARE_OPTIONS hw{};
        caps_.computeShaders =
            SUCCEEDED(device_->CheckFeatureSupport(D3D11_FEATURE_D3D10_X_HARDWARE_OPTIONS, &hw, sizeof(hw))) &&
            hw.ComputeShaders_Plus_RawAndStructuredBuffers_Via_Shader_4_x != FALSE;
    }
    // Structured buffers in the graphics stages (T1/T2 skin + morph in the VS) need FL11.
    caps_.storageBuffers = fl11;
    caps_.vertexStorageBuffers = fl11;
    caps_.maxStorageBuffers = uniformStorageLimits(caps_);

    auto support = [&](DXGI_FORMAT f) {
        UINT s = 0;
        return SUCCEEDED(device_->CheckFormatSupport(f, &s)) ? s : 0u;
    };
    caps_.formatSupport.clear();
    for (const Format f : allFormats()) {
        const UINT s = support(toDxgiFormat(f));
        FormatCaps c;
        c.sample = (s & D3D11_FORMAT_SUPPORT_TEXTURE2D) && (s & D3D11_FORMAT_SUPPORT_SHADER_LOAD);
        c.filter = (s & D3D11_FORMAT_SUPPORT_TEXTURE2D) && (s & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE);
        c.render = (s & D3D11_FORMAT_SUPPORT_RENDER_TARGET) != 0;
        c.blend = c.render && (s & D3D11_FORMAT_SUPPORT_BLENDABLE);
        c.depth = (s & D3D11_FORMAT_SUPPORT_DEPTH_STENCIL) != 0;
        c.vertex = (s & D3D11_FORMAT_SUPPORT_IA_VERTEX_BUFFER) != 0;
        c.mipGen = (s & D3D11_FORMAT_SUPPORT_TEXTURE2D) && (s & D3D11_FORMAT_SUPPORT_MIP_AUTOGEN) &&
                   (s & D3D11_FORMAT_SUPPORT_RENDER_TARGET); // plan F6 Task 7 (generateMips)
        caps_.formatSupport.emplace_back(f, c);
    }
    auto sampled = [&](std::initializer_list<DXGI_FORMAT> fs) {
        for (DXGI_FORMAT f : fs) {
            const UINT s = support(f);
            if (!(s & D3D11_FORMAT_SUPPORT_TEXTURE2D) || !(s & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE)) {
                return false;
            }
        }
        return true;
    };
    caps_.bc = sampled({DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC2_UNORM, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC4_UNORM,
                        DXGI_FORMAT_BC5_UNORM});
    caps_.bc6h7 = sampled({DXGI_FORMAT_BC6H_UF16, DXGI_FORMAT_BC7_UNORM});
    caps_.etc2 = false; // no ETC2 / EAC / ASTC formats in DXGI
    caps_.astc = false;

    caps_.msaaSampleCounts = 0;
    for (uint32_t bit = 0; bit <= 5; ++bit) {
        const UINT n = 1u << bit;
        UINT qc = 0, qd = 0;
        if (SUCCEEDED(device_->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, n, &qc)) && qc > 0 &&
            SUCCEEDED(device_->CheckMultisampleQualityLevels(DXGI_FORMAT_D32_FLOAT, n, &qd)) && qd > 0) {
            caps_.msaaSampleCounts |= 1u << bit;
        }
    }
    // D3D11 has no 16-bit float arithmetic, only min-precision hints: reported when VS and PS both honour
    // 16-bit min precision.
    D3D11_FEATURE_DATA_SHADER_MIN_PRECISION_SUPPORT mp{};
    caps_.float16 = SUCCEEDED(device_->CheckFeatureSupport(D3D11_FEATURE_SHADER_MIN_PRECISION_SUPPORT, &mp, sizeof(mp))) &&
                    (mp.PixelShaderMinPrecision & D3D11_SHADER_MIN_PRECISION_16_BIT) &&
                    (mp.AllOtherShaderStagesMinPrecision & D3D11_SHADER_MIN_PRECISION_16_BIT);
    caps_.waveOps = false;    // SM 6 (D3D12)
    caps_.rayTracing = false; // DXR (D3D12)
    caps_.bindless = false;   // D3D12 descriptor heaps
    D3D11_QUERY_DESC tq{D3D11_QUERY_TIMESTAMP, 0};
    ComPtr<ID3D11Query> ts;
    caps_.timestampQueries = SUCCEEDED(device_->CreateQuery(&tq, &ts));
}

Result<std::unique_ptr<IDevice>> D3D11Device::create(const DeviceDesc& desc) {
    std::unique_ptr<D3D11Device> dev(new D3D11Device());
    if (auto r = dev->init(desc); !r) {
        return std::unexpected(r.error());
    }
    return std::unique_ptr<IDevice>(std::move(dev));
}

Result<void> D3D11Device::init(const DeviceDesc& desc) {
    validation_ = desc.validation;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory_)))) {
        return std::unexpected(Error{kExitNoBackend, "d3d11: CreateDXGIFactory1 failed"});
    }
    ComPtr<IDXGIAdapter1> adapter;
    D3D_DRIVER_TYPE driver = desc.warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE;
    if (desc.adapterIndex >= 0) {
        if (desc.warp) {
            return std::unexpected(Error{kExitUsage, "d3d11: --adapter and --warp are exclusive"});
        }
        if (FAILED(factory_->EnumAdapters1(static_cast<UINT>(desc.adapterIndex), &adapter))) {
            return std::unexpected(Error{kExitUsage, std::format("d3d11: --adapter {} out of range", desc.adapterIndex)});
        }
        driver = D3D_DRIVER_TYPE_UNKNOWN;
    }

    const D3D_FEATURE_LEVEL all[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                     D3D_FEATURE_LEVEL_10_0};
    std::vector<D3D_FEATURE_LEVEL> levels;
    for (D3D_FEATURE_LEVEL l : all) {
        if (desc.d3d11FeatureLevelCap == 0 || static_cast<int>(l) <= desc.d3d11FeatureLevelCap) {
            levels.push_back(l);
        }
    }
    if (levels.empty()) {
        return std::unexpected(
            Error{kExitUsage, std::format("d3d11: feature level cap 0x{:x} is below 10_0", desc.d3d11FeatureLevelCap)});
    }
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | (validation_ ? D3D11_CREATE_DEVICE_DEBUG : 0u);
    ComPtr<ID3D11Device> base;
    ComPtr<ID3D11DeviceContext> ctx;
    D3D_FEATURE_LEVEL got{};
    HRESULT hr = D3D11CreateDevice(adapter.Get(), driver, nullptr, flags, levels.data(), static_cast<UINT>(levels.size()),
                                   D3D11_SDK_VERSION, &base, &got, &ctx);
    if (hr == DXGI_ERROR_SDK_COMPONENT_MISSING) {
        return std::unexpected(Error{kExitValidation, "validation layer not available: D3D11 debug layer "
                                                      "(D3D11SDKLayers.dll, Windows optional feature 'Graphics Tools')"});
    }
    if (FAILED(hr)) {
        return std::unexpected(Error{kExitNoBackend, "d3d11: D3D11CreateDevice failed (" + hrString(hr) + ")"});
    }
    if (FAILED(base.As(&device_)) || FAILED(ctx.As(&context_))) {
        return std::unexpected(Error{kExitNoBackend, "d3d11: ID3D11Device1 not available (D3D11.1 runtime needed)"});
    }
    if (validation_) {
        if (FAILED(device_.As(&infoQueue_))) {
            return std::unexpected(Error{kExitValidation, "validation layer not available: ID3D11InfoQueue"});
        }
        infoQueue_->SetMessageCountLimit(4096);
        infoQueue_->ClearStoredMessages();
    }
    D3D11_QUERY_DESC qd{D3D11_QUERY_EVENT, 0};
    if (FAILED(device_->CreateQuery(&qd, &eventQuery_))) {
        return std::unexpected(Error{kExitNoBackend, "d3d11: CreateQuery(EVENT) failed"});
    }
    // The GPU wait (D3D11Common.h): an ID3D11Fence event when the runtime and driver offer it, else the query poll.
    std::string waitNote = "event query poll (";
    ComPtr<ID3D11Device5> device5;
    if (FAILED(device_.As(&device5)) || FAILED(context_.As(&context4_))) {
        waitNote += "ID3D11Device5 / ID3D11DeviceContext4 not available)";
        context4_.Reset();
    } else if (const HRESULT fhr = device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)); FAILED(fhr)) {
        waitNote += "CreateFence failed, " + hrString(fhr) + ")";
        context4_.Reset();
        fence_.Reset();
    } else if (fenceEvent_ = CreateEventW(nullptr, FALSE, FALSE, nullptr); !fenceEvent_) {
        waitNote += "CreateEvent failed)";
        context4_.Reset();
        fence_.Reset();
    } else {
        waitNote = "ID3D11Fence event";
    }

    caps_.backend = Backend::D3D11;
    caps_.tier = got >= D3D_FEATURE_LEVEL_11_0 ? 1 : 0;
    caps_.apiVersion = std::format("{}_{}", (static_cast<int>(got) >> 12) & 0xF, (static_cast<int>(got) >> 8) & 0xF);
    ComPtr<IDXGIDevice> dxgiDevice;
    ComPtr<IDXGIAdapter> used;
    if (SUCCEEDED(device_.As(&dxgiDevice)) && SUCCEEDED(dxgiDevice->GetAdapter(&used))) {
        DXGI_ADAPTER_DESC ad{};
        used->GetDesc(&ad);
        caps_.adapterName = narrow(ad.Description);
        caps_.vendorId = ad.VendorId;
    }
    caps_.software = desc.warp;
    queryCaps(got);
    // Transient uniforms bind ranges of one dynamic constant buffer (VS/PSSetConstantBuffers1) and append
    // to it with MAP_WRITE_NO_OVERWRITE (plan F2 Task 4); both are optional D3D11.1 features.
    D3D11_FEATURE_DATA_D3D11_OPTIONS opts{};
    if (SUCCEEDED(device_->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &opts, sizeof(opts)))) {
        constantBufferOffsetting_ = opts.ConstantBufferOffsetting != FALSE;
        mapNoOverwriteOnDynamicCb_ = opts.MapNoOverwriteOnDynamicConstantBuffer != FALSE;
    }
    if (auto r = createTimers(); !r) {
        return r;
    }
    cmdList_ = std::make_unique<D3D11CommandList>(*this);
    drainMessages();
    if (validationErrors_ > 0) {
        return std::unexpected(validationError());
    }
    ENG_LOG_INFO("d3d11: {} (FL {}){}; ConstantBufferOffsetting={} MapNoOverwriteOnDynamicConstantBuffer={}",
                 caps_.adapterName, caps_.apiVersion, validation_ ? ", debug layer" : "", constantBufferOffsetting_,
                 mapNoOverwriteOnDynamicCb_);
    ENG_LOG_INFO("d3d11: GPU wait: {}", waitNote);
    return {};
}

D3D11Device::~D3D11Device() {
    while (!releases_.empty()) { // a release may defer again
        closeReleases();
        runReleases(frameSerial_);
    }
    if (context_) {
        context_->ClearState();
        context_->Flush();
    }
    if (fenceEvent_) {
        CloseHandle(fenceEvent_);
        fenceEvent_ = nullptr;
    }
    bindGroups_.clear([](BindGroup&) {});
    textures_.clear([](Texture&) {}); // back buffers before their swapchains
    swapchains_.clear([](Swapchain&) {});
    samplers_.clear([](Sampler&) {});
    pipelines_.clear([](Pipeline&) {});
    shaders_.clear([](Shader&) {});
    textures_.clear([](Texture&) {});
    buffers_.clear([](Buffer&) {});
}

NativeHandles D3D11Device::nativeHandles() const {
    NativeHandles h;
    h.backend = Backend::D3D11;
    h.d3d11Device = device_.Get();
    h.d3d11Context = context_.Get();
    return h;
}

Result<void> D3D11Device::createTimers() {
    if (!caps_.timestampQueries) {
        return {};
    }
    const D3D11_QUERY_DESC disjoint{D3D11_QUERY_TIMESTAMP_DISJOINT, 0}, timestamp{D3D11_QUERY_TIMESTAMP, 0};
    for (FrameTimer& t : timers_) {
        HRESULT hr = device_->CreateQuery(&disjoint, &t.disjoint);
        if (SUCCEEDED(hr)) {
            hr = device_->CreateQuery(&timestamp, &t.begin);
        }
        if (SUCCEEDED(hr)) {
            hr = device_->CreateQuery(&timestamp, &t.end);
        }
        if (FAILED(hr)) {
            return std::unexpected(hrError("CreateQuery (timestamps)", hr));
        }
    }
    return {};
}

void D3D11Device::beginTimer() {
    FrameTimer& t = timers_[timerIndex_];
    timing_ = t.disjoint && !t.pending;
    if (timing_) {
        context_->Begin(t.disjoint.Get());
        context_->End(t.begin.Get());
    }
}

void D3D11Device::endTimer() {
    if (!timing_) {
        return;
    }
    FrameTimer& t = timers_[timerIndex_];
    context_->End(t.end.Get());
    context_->End(t.disjoint.Get());
    t.pending = true;
    timing_ = false;
    timerIndex_ = (timerIndex_ + 1) % timers_.size();
}

void D3D11Device::readTimers() {
    for (size_t i = 0; i < timers_.size(); ++i) { // oldest first
        FrameTimer& t = timers_[(timerIndex_ + i) % timers_.size()];
        if (!t.pending) {
            continue;
        }
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
        UINT64 begin = 0, end = 0;
        const auto read = [&](ID3D11Query* q, void* data, UINT size) {
            return context_->GetData(q, data, size, D3D11_ASYNC_GETDATA_DONOTFLUSH);
        };
        HRESULT hr = read(t.disjoint.Get(), &clock, sizeof(clock));
        if (hr == S_OK) {
            hr = read(t.begin.Get(), &begin, sizeof(begin));
        }
        if (hr == S_OK) {
            hr = read(t.end.Get(), &end, sizeof(end));
        }
        if (hr == S_FALSE) {
            return; // this frame and the newer ones are not finished
        }
        t.pending = false;
        if (hr == S_OK && !clock.Disjoint && clock.Frequency > 0 && end > begin) {
            gpuFrameMs_ = double(end - begin) * 1000.0 / double(clock.Frequency);
        }
    }
}

ICommandList& D3D11Device::beginFrame() {
    ENG_ASSERT_MSG(!recording_, "beginFrame while a frame is open");
    recording_ = true;
    ++frameSerial_;
    resetTransient();
    if (frameSerial_ > 2) {
        runReleases(frameSerial_ - 2); // as with two frames in flight
    }
    readTimers();
    beginTimer();
    cmdList_->begin();
    return *cmdList_;
}

Result<void> D3D11Device::submitAndWait() {
    if (deviceLost_) {
        return std::unexpected(Error{kExitDeviceLost, "d3d11: device removed"});
    }
    recording_ = false;
    flushTransient();
    endTimer();
    if (fence_) {
        // Event wait (D3D11Common.h). A removed device completes the fence with UINT64_MAX; the bounded wait plus
        // GetDeviceRemovedReason below still returns exit 5 if the event never fires.
        const uint64_t value = ++fenceValue_;
        if (const HRESULT shr = context4_->Signal(fence_.Get(), value); FAILED(shr)) {
            return std::unexpected(hrError("Signal(fence)", shr));
        }
        context_->Flush();
        if (fence_->GetCompletedValue() < value) {
            if (const HRESULT ehr = fence_->SetEventOnCompletion(value, fenceEvent_); FAILED(ehr)) {
                return std::unexpected(hrError("SetEventOnCompletion", ehr));
            }
            while (fence_->GetCompletedValue() < value) {
                const DWORD w = WaitForSingleObject(fenceEvent_, 1000);
                if (w == WAIT_FAILED) {
                    return std::unexpected(hrError("WaitForSingleObject(fence event)", HRESULT_FROM_WIN32(GetLastError())));
                }
                if (w == WAIT_TIMEOUT && FAILED(device_->GetDeviceRemovedReason())) {
                    break;
                }
            }
        }
    } else {
        context_->End(eventQuery_.Get());
        context_->Flush();
        BOOL done = FALSE;
        for (;;) {
            const HRESULT hr = context_->GetData(eventQuery_.Get(), &done, sizeof(done), 0);
            if (hr == S_OK && done) {
                break;
            }
            if (FAILED(hr)) {
                return std::unexpected(hrError("GetData(EVENT)", hr));
            }
            std::this_thread::yield();
        }
    }
    const HRESULT removed = device_->GetDeviceRemovedReason();
    if (FAILED(removed)) {
        deviceLost_ = true;
        return std::unexpected(Error{kExitDeviceLost, "d3d11: device removed (" + hrString(removed) + ")"});
    }
    closeReleases(); // their queries end at once: the GPU is idle
    runReleases(frameSerial_);
    readTimers();
    drainMessages();
    return frameStatus();
}

Result<void> D3D11Device::frameStatus() {
    const std::optional<Error> samples = cmdList_->samples_.take();
    if (validationErrors_ > 0) {
        return std::unexpected(validationError());
    }
    if (samples) {
        return std::unexpected(*samples);
    }
    return {};
}

void D3D11Device::destroy(Handle h) {
    // D3D11 keeps a released object alive until the GPU is done with it: release now.
    switch (h.type) {
    case HandleType::Buffer: buffers_.remove(h.id); break;
    case HandleType::Texture:
        ENG_ASSERT_MSG(!textures_.get(h.id) || !textures_.get(h.id)->swapchainImage,
                       "destroy of a swapchain back buffer (destroy the swapchain instead)");
        textures_.remove(h.id);
        break;
    case HandleType::Swapchain:
        if (auto sc = swapchains_.remove(h.id)) {
            context_->OMSetRenderTargets(0, nullptr, nullptr);
            if (sc->backBuffer) {
                textures_.remove(sc->backBuffer.id);
            }
            context_->Flush();
        }
        break;
    case HandleType::Shader: shaders_.remove(h.id); break;
    case HandleType::Pipeline: pipelines_.remove(h.id); break;
    case HandleType::Sampler: samplers_.remove(h.id); break;
    case HandleType::BindGroup: bindGroups_.remove(h.id); break;
    default: ENG_ASSERT_MSG(false, "destroy: handle type not supported by the D3D11 backend yet"); break;
    }
}


Result<Image> D3D11Device::readback(TextureHandle handle) {
    Texture* t = textures_.get(handle.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "d3d11: readback of an invalid texture handle"});
    }
    if (t->desc.sampleCount != 1) {
        return std::unexpected(multisampleReadback("d3d11"));
    }
    const Format fmt = t->desc.format;
    if (fmt != Format::RGBA8_UNORM && fmt != Format::RGBA8_SRGB && fmt != Format::BGRA8_UNORM &&
        fmt != Format::BGRA8_SRGB) {
        return std::unexpected(Error{kExitUsage, std::string("d3d11: readback of ") + toString(fmt) + " not supported"});
    }
    D3D11_TEXTURE2D_DESC sd{};
    t->texture->GetDesc(&sd);
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    if (HRESULT hr = device_->CreateTexture2D(&sd, nullptr, &staging); FAILED(hr)) {
        return std::unexpected(hrError("CreateTexture2D (readback staging)", hr));
    }
    context_->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, t->texture.Get(), 0, nullptr);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (HRESULT hr = context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m); FAILED(hr)) {
        return std::unexpected(hrError("Map (readback)", hr));
    }
    Image img;
    img.width = t->desc.width;
    img.height = t->desc.height;
    img.rgba8.resize(size_t(img.width) * img.height * 4u);
    for (uint32_t y = 0; y < img.height; ++y) {
        std::memcpy(img.rgba8.data() + size_t(y) * img.width * 4u, static_cast<const uint8_t*>(m.pData) + size_t(y) * m.RowPitch,
                    size_t(img.width) * 4u);
    }
    context_->Unmap(staging.Get(), 0);
    if (fmt == Format::BGRA8_UNORM || fmt == Format::BGRA8_SRGB) {
        for (size_t i = 0; i < img.rgba8.size(); i += 4) {
            std::swap(img.rgba8[i], img.rgba8[i + 2]);
        }
    }
    drainMessages();
    if (validationErrors_ > 0) {
        return std::unexpected(validationError());
    }
    return img;
}

Result<std::vector<std::byte>> D3D11Device::readbackSubresource(TextureHandle handle, uint32_t mip, uint32_t layer) {
    Texture* t = textures_.get(handle.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "d3d11: readbackSubresource of an invalid texture handle"});
    }
    const TextureDesc& d = t->desc;
    if (d.sampleCount != 1) {
        return std::unexpected(multisampleReadback("d3d11"));
    }
    if (mip >= d.mipLevels || layer >= d.arrayLayers) {
        return std::unexpected(Error{kExitUsage, std::format("d3d11: readbackSubresource mip {} layer {} out of range "
                                                             "({} mips, {} layers)",
                                                             mip, layer, d.mipLevels, d.arrayLayers)});
    }
    if (isCompressed(d.format) || d.format == Format::D32_FLOAT || d.format == Format::D24_UNORM_S8_UINT ||
        formatBytes(d.format) == 0) {
        return std::unexpected(Error{kExitUsage, std::string("d3d11: readbackSubresource of ") + toString(d.format) +
                                                     " not supported"});
    }
    const uint32_t w = std::max(1u, d.width >> mip), h = std::max(1u, d.height >> mip);
    D3D11_TEXTURE2D_DESC sd{};
    sd.Width = w;
    sd.Height = h;
    sd.MipLevels = 1;
    sd.ArraySize = 1;
    sd.Format = t->format;
    sd.SampleDesc.Count = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (HRESULT hr = device_->CreateTexture2D(&sd, nullptr, &staging); FAILED(hr)) {
        return std::unexpected(hrError("CreateTexture2D (subresource readback staging)", hr));
    }
    context_->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, t->texture.Get(),
                                    D3D11CalcSubresource(mip, layer, d.mipLevels), nullptr);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (HRESULT hr = context_->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m); FAILED(hr)) {
        return std::unexpected(hrError("Map (subresource readback)", hr));
    }
    const size_t row = size_t(w) * formatBytes(d.format);
    std::vector<std::byte> out(row * h);
    for (uint32_t y = 0; y < h; ++y) {
        std::memcpy(out.data() + y * row, static_cast<const std::byte*>(m.pData) + size_t(y) * m.RowPitch, row);
    }
    context_->Unmap(staging.Get(), 0);
    drainMessages();
    if (validationErrors_ > 0) {
        return std::unexpected(validationError());
    }
    return out;
}

} // namespace eng::rhi::d3d11
