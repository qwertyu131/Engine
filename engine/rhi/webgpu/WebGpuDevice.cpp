// WebGPU device (plan F10 Tasks 9 and 10): creation, caps, error scopes, frames, readback. The rules are in WgpuCommon.h.
#include "WebGpuDevice.h"

#include "WgpuCommon.h"
#include "WgpuTesting.h"

#include "core/Assert.h"
#include "core/Log.h"
#include "rhi/DeviceCaps.h"

#include <algorithm>
#include <cstring>
#include <format>

#if defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>

// The emdawnwebgpu port sets `onuncapturederror` again when the device is lost, also by its destruction. Firefox never frees a
// device that has such a handler, and a page gets no more than 64 devices. The port's `lost` callback runs before this one.
EM_JS(void, engFreeWhenLost, (WGPUDevice handle), {
    const device = WebGPU.getJsObject(handle);
    device.lost.then(() => { device.onuncapturederror = null; });
});
#else
#include "DawnShim.h"

#include <windows.h>
#endif

namespace eng::rhi::webgpu {

namespace {

const char* backendName(WGPUBackendType t) {
    switch (t) {
    case WGPUBackendType_D3D12: return "D3D12";
    case WGPUBackendType_D3D11: return "D3D11";
    case WGPUBackendType_Vulkan: return "Vulkan";
    case WGPUBackendType_Metal: return "Metal";
    case WGPUBackendType_OpenGL: return "OpenGL";
    case WGPUBackendType_OpenGLES: return "OpenGL ES";
    default: return "browser"; // it does not tell
    }
}

const char* errorTypeName(WGPUErrorType t) {
    switch (t) {
    case WGPUErrorType_Validation: return "validation error";
    case WGPUErrorType_OutOfMemory: return "out of memory";
    case WGPUErrorType_Internal: return "internal error";
    default: return "error";
    }
}

// One instance for the process, never released: Dawn looks for the adapters once per instance, which takes seconds.
InstanceRef sharedInstance() {
    static const WGPUInstance instance = [] {
        const WGPUInstanceFeatureName timedWait = WGPUInstanceFeatureName_TimedWaitAny; // WgpuAwait.h
        WGPUInstanceDescriptor id = WGPU_INSTANCE_DESCRIPTOR_INIT;
        id.requiredFeatureCount = 1;
        id.requiredFeatures = &timedWait;
#if defined(__EMSCRIPTEN__)
        return wgpuCreateInstance(&id);
#else
        return engDawnCreateInstance(&id);
#endif
    }();
    if (instance) {
        wgpuInstanceAddRef(instance);
    }
    return InstanceRef(instance);
}

struct AdapterReply {
    AdapterRef adapter;
    std::string message;
};
struct DeviceReply {
    DeviceRef device;
    std::string message;
};

struct ScopeReply {
    WGPUErrorType type = WGPUErrorType_NoError;
    std::string message;
};

FormatCaps formatCaps(Format f, const WgpuLimits& limits) {
    // The table of https://www.w3.org/TR/webgpu/#texture-format-caps for the features that this backend requests.
    FormatCaps c;
    c.vertex = toWgpuVertex(f) != WGPUVertexFormat(0);
    if (toWgpuTexture(f) == WGPUTextureFormat_Undefined) {
        return c;
    }
    if (isDepthFormat(f)) {
        c.sample = c.depth = true;
        return c;
    }
    if (isCompressed(f)) {
        const bool etc2 = f == Format::ETC2_RGBA8_UNORM || f == Format::ETC2_RGBA8_SRGB;
        const bool astc = f == Format::ASTC_4x4_UNORM || f == Format::ASTC_4x4_SRGB;
        c.sample = c.filter = etc2 ? limits.etc2 : astc ? limits.astc : limits.bc;
        return c;
    }
    c.sample = c.render = true;
    switch (f) {
    case Format::R32_FLOAT:
    case Format::RG32_FLOAT:
    case Format::RGBA32_FLOAT: c.filter = limits.float32Filterable; break; // blending: float32-blendable, not requested
    case Format::R32_UINT:
    case Format::RG32_UINT:
    case Format::RGBA32_UINT:
    case Format::R32_SINT:
    case Format::RGBA32_SINT:
    case Format::RGBA16_UINT:
    case Format::RGBA8_UINT: break;
    default: c.filter = c.blend = true; break;
    }
    c.mipGen = c.render && c.filter; // generateMips draws each level
    return c;
}

} // namespace

// --- errors -----------------------------------------------------------------------------------------

void Events::error(WGPUErrorType type, const std::string& message) {
    const std::lock_guard lock(mutex);
    if (lost) {
        return; // the loss explains it
    }
    const std::string text = std::string(errorTypeName(type)) + ": " + message;
    if (errors++ == 0) {
        firstError = text;
    }
    ENG_LOG_ERROR("webgpu: {}", text);
}

bool WebGpuDevice::lost() const {
    const std::lock_guard lock(events_->mutex);
    return events_->lost;
}

Error WebGpuDevice::lostError() const {
    const std::lock_guard lock(events_->mutex);
    return Error{kExitDeviceLost, "webgpu: device lost: " + events_->lostMessage};
}

Result<void> WebGpuDevice::status() const {
    if (lost()) {
        return std::unexpected(lostError());
    }
    const std::lock_guard lock(events_->mutex);
    if (events_->errors > 0) {
        return std::unexpected(
            Error{kExitValidation, std::format("webgpu: {} error(s); first: {}", events_->errors, events_->firstError)});
    }
    return {};
}

uint32_t WebGpuDevice::validationErrorCount() const {
    const std::lock_guard lock(events_->mutex);
    return events_->errors;
}

void WebGpuDevice::reportValidation(const std::string& message) {
    events_->error(WGPUErrorType_Validation, "ERROR rhi " + message); // the prefix of the other backends
}

void WebGpuDevice::pushScopes() {
    for (const WGPUErrorFilter f : {WGPUErrorFilter_Validation, WGPUErrorFilter_OutOfMemory, WGPUErrorFilter_Internal}) {
        wgpuDevicePushErrorScope(device_.get(), f);
    }
}

Result<void> WebGpuDevice::scoped(const std::string& what, const std::function<void()>& create) {
    pushScopes();
    create();
    const auto reply = std::make_shared<ScopeReply>();
    WGPUFuture futures[3];
    for (WGPUFuture& f : futures) {
        WGPUPopErrorScopeCallbackInfo cb = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
        cb.mode = WGPUCallbackMode_WaitAnyOnly;
        cb.userdata1 = share(reply);
        cb.callback = [](WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void* user, void*) {
            const auto r = takeShared<ScopeReply>(user);
            if (status == WGPUPopErrorScopeStatus_Success && type != WGPUErrorType_NoError) {
                r->type = type;
                r->message = str(message);
            }
        };
        f = wgpuDevicePopErrorScope(device_.get(), cb);
    }
    for (const WGPUFuture& f : futures) {
        if (auto r = await(instance_.get(), f, what); !r) {
            return lost() ? std::unexpected(lostError()) : r;
        }
    }
    if (lost()) {
        return std::unexpected(lostError());
    }
    if (reply->type != WGPUErrorType_NoError) {
        events_->error(reply->type, what + ": " + reply->message);
        return std::unexpected(Error{kExitValidation, "webgpu: " + what + ": " + reply->message});
    }
    return {};
}

// --- creation ---------------------------------------------------------------------------------------

Result<std::unique_ptr<IDevice>> WebGpuDevice::create(const DeviceDesc& desc) {
    std::unique_ptr<WebGpuDevice> d(new WebGpuDevice());
    if (auto r = d->init(desc); !r) {
        return std::unexpected(r.error());
    }
    return d;
}

Result<void> WebGpuDevice::init(const DeviceDesc& desc) {
    const auto absent = [](const std::string& why) { return std::unexpected(Error{kExitNoBackend, "webgpu: " + why}); };
    if (desc.adapterIndex > 0) {
        return absent("no adapter " + std::to_string(desc.adapterIndex) + ": the API chooses the adapter");
    }
#if !defined(__EMSCRIPTEN__)
    // Stays loaded; the delay-loaded imports then find it by its name. The build made this file, so a machine that cannot load
    // it is a broken build, not a missing backend: no exit 3, which the tests report as Skipped.
    static const HMODULE dawn = LoadLibraryA(ENG_WEBGPU_DAWN_DLL);
    if (!dawn) {
        return std::unexpected(Error{kExitUsage, "webgpu: the Dawn library of this build does not load: " ENG_WEBGPU_DAWN_DLL});
    }
#endif
    instance_ = sharedInstance();
    if (!instance_) {
        return absent("no instance (WebGPU with a waitable instance is not available)");
    }

    const auto ar = std::make_shared<AdapterReply>();
    WGPURequestAdapterOptions ao = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    ao.featureLevel = WGPUFeatureLevel_Core;
    ao.powerPreference = WGPUPowerPreference_HighPerformance;
#if !defined(__EMSCRIPTEN__)
    ao.backendType = WGPUBackendType_D3D12;
    ao.forceFallbackAdapter = desc.warp;
#endif
    WGPURequestAdapterCallbackInfo ac = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    ac.mode = WGPUCallbackMode_WaitAnyOnly;
    ac.userdata1 = share(ar);
    ac.callback = [](WGPURequestAdapterStatus, WGPUAdapter adapter, WGPUStringView message, void* user, void*) {
        const auto r = takeShared<AdapterReply>(user);
        r->adapter = AdapterRef(adapter);
        r->message = str(message);
    };
    if (auto r = await(instance_.get(), wgpuInstanceRequestAdapter(instance_.get(), &ao, ac), "request adapter"); !r) {
        return absent(r.error().message);
    }
    if (!ar->adapter) {
        return absent("no adapter: " + ar->message);
    }
    adapter_ = std::move(ar->adapter);

    // Only what a caps field or the renderer's fallbacks use; the limits stay the defaults of the specification.
    std::vector<WGPUFeatureName> features;
    const auto want = [&](WGPUFeatureName f) {
        const bool has = wgpuAdapterHasFeature(adapter_.get(), f) != 0;
        if (has) {
            features.push_back(f);
        }
        return has;
    };
    limits_.bc = want(WGPUFeatureName_TextureCompressionBC);
    limits_.etc2 = want(WGPUFeatureName_TextureCompressionETC2);
    limits_.astc = want(WGPUFeatureName_TextureCompressionASTC);
    limits_.float32Filterable = want(WGPUFeatureName_Float32Filterable);
    limits_.timestamps = want(WGPUFeatureName_TimestampQuery);

    WGPUDeviceDescriptor dd = WGPU_DEVICE_DESCRIPTOR_INIT;
    dd.requiredFeatureCount = features.size();
    dd.requiredFeatures = features.data();
#if !defined(__EMSCRIPTEN__)
    // Dawn rounds timestamps to 65,536 ns by default, as a browser does for a page: a short frame would often take 0 ms.
    const char* const exactTime = "timestamp_quantization";
    WGPUDawnTogglesDescriptor toggles = WGPU_DAWN_TOGGLES_DESCRIPTOR_INIT;
    toggles.disabledToggleCount = 1;
    toggles.disabledToggles = &exactTime;
    dd.nextInChain = &toggles.chain;
#endif
    dd.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
    dd.deviceLostCallbackInfo.userdata1 = share(events_);
    dd.deviceLostCallbackInfo.callback = [](WGPUDevice const*, WGPUDeviceLostReason, WGPUStringView message, void* user,
                                            void*) {
        const auto e = takeShared<Events>(user);
        const std::lock_guard lock(e->mutex);
        if (!e->closing) {
            e->lost = true;
            e->lostMessage = str(message);
            ENG_LOG_ERROR("webgpu: device lost: {}", e->lostMessage);
        }
    };
    // The scopes catch every error of this code; an error outside them must still count. Called any number of times until
    // the device is released, so the userdata is the Events object itself, which ~WebGpuDevice releases later.
    dd.uncapturedErrorCallbackInfo.userdata1 = events_.get();
    dd.uncapturedErrorCallbackInfo.callback = [](WGPUDevice const*, WGPUErrorType type, WGPUStringView message, void* user,
                                                 void*) { static_cast<Events*>(user)->error(type, str(message)); };
    const auto dr = std::make_shared<DeviceReply>();
    WGPURequestDeviceCallbackInfo dc = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    dc.mode = WGPUCallbackMode_WaitAnyOnly;
    dc.userdata1 = share(dr);
    dc.callback = [](WGPURequestDeviceStatus, WGPUDevice device, WGPUStringView message, void* user, void*) {
        const auto r = takeShared<DeviceReply>(user);
        r->device = DeviceRef(device);
        r->message = str(message);
    };
    if (auto r = await(instance_.get(), wgpuAdapterRequestDevice(adapter_.get(), &dd, dc), "request device"); !r) {
        return r;
    }
    if (!dr->device) {
        return absent("no device: " + dr->message);
    }
    device_ = std::move(dr->device);
    queue_ = QueueRef(wgpuDeviceGetQueue(device_.get()));
#if defined(__EMSCRIPTEN__)
    engFreeWhenLost(device_.get());
#endif

    WGPULimits limits = WGPU_LIMITS_INIT;
    WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
    if (wgpuDeviceGetLimits(device_.get(), &limits) != WGPUStatus_Success ||
        wgpuAdapterGetInfo(adapter_.get(), &info) != WGPUStatus_Success) {
        return std::unexpected(Error{kExitDeviceLost, "webgpu: the device does not report its limits"});
    }
    fillCaps(limits, info);
    ENG_LOG_INFO("webgpu: {} (vendor {:#06x}), backend {}, type {}", caps_.adapterName, caps_.vendorId,
                 backendName(info.backendType), static_cast<int>(info.adapterType));
    wgpuAdapterInfoFreeMembers(info);

    pushScopes(); // of the first frame
    WGPUBindGroupLayoutDescriptor ld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    emptyLayout_ = BindGroupLayoutRef(wgpuDeviceCreateBindGroupLayout(device_.get(), &ld));
    WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    gd.layout = emptyLayout_.get();
    emptyGroup_ = BindGroupRef(wgpuDeviceCreateBindGroup(device_.get(), &gd));
    return {};
}

void WebGpuDevice::fillCaps(const WGPULimits& limits, const WGPUAdapterInfo& info) {
    limits_.sampledTextures = limits.maxSampledTexturesPerShaderStage;
    limits_.samplers = limits.maxSamplersPerShaderStage;
    limits_.storageBuffers = limits.maxStorageBuffersPerShaderStage;
    maxBufferSize_ = limits.maxBufferSize;

    caps_.backend = Backend::WebGPU;
    caps_.tier = 1;
    caps_.apiVersion = std::format("WebGPU ({})", backendName(info.backendType));
    // Browsers give a vendor and an architecture ("nvidia", "lovelace"), some of them nothing.
    caps_.adapterName = str(info.device);
    if (caps_.adapterName.empty()) {
        caps_.adapterName = str(info.description);
    }
    if (caps_.adapterName.empty()) {
        caps_.adapterName = str(info.vendor) + (info.architecture.length ? " " + str(info.architecture) : std::string());
    }
    if (caps_.adapterName.empty()) {
        caps_.adapterName = "unknown adapter";
    }
    caps_.vendorId = info.vendorID;
    caps_.software = info.adapterType == WGPUAdapterType_CPU;
    caps_.maxTexture2D = limits.maxTextureDimension2D;
    caps_.maxCubeSize = limits.maxTextureDimension2D;
    caps_.maxColorAttachments = limits.maxColorAttachments;
    caps_.maxVertexAttributes = limits.maxVertexAttributes;
    caps_.maxUniformBufferBytes = limits.maxUniformBufferBindingSize;
    caps_.maxSamplerAnisotropy = 16; // the specification clamps to what the platform has
    caps_.maxBindingsPerStage = {limits.maxUniformBuffersPerShaderStage, limits_.sampledTextures, limits_.samplers,
                                 limits_.storageBuffers};
    caps_.computeShaders = true;
    caps_.storageBuffers = true;
    caps_.vertexStorageBuffers = true;
    for (const Format f : allFormats()) {
        caps_.formatSupport.emplace_back(f, formatCaps(f, limits_));
    }
    caps_.bc = caps_.bc6h7 = limits_.bc;
    caps_.etc2 = limits_.etc2;
    caps_.astc = limits_.astc;
    caps_.msaaSampleCounts = 0b101; // 1 and 4, the only counts of the specification
    caps_.timestampQueries = limits_.timestamps;
    caps_.maxStorageBuffers = uniformStorageLimits(caps_);
}

WebGpuDevice::~WebGpuDevice() {
    if (!device_) {
        return;
    }
    for (Frame& f : frames_) {
        if (!waitFrame(f)) {
            break; // logged as the loss
        }
    }
    {
        const std::lock_guard lock(events_->mutex);
        events_->closing = true;
    }
    cmdList_.begin(nullptr);
    swapchains_.clear([&](Swapchain& sc) { destroySwapchain(sc); });
    wgpuDeviceDestroy(device_.get()); // frees the memory of every object now, not when the last reference goes
}

NativeHandles WebGpuDevice::nativeHandles() const {
    NativeHandles h;
    h.backend = Backend::WebGPU;
    return h;
}

// --- frames, submission -----------------------------------------------------------------------------

ICommandList& WebGpuDevice::beginFrame() {
    ENG_ASSERT_MSG(!recording_, "beginFrame while a frame is open");
    recording_ = true;
    ++frameEpoch_;
    ringUsed_ = 0;
    if (auto r = waitFrame(frames_[frameIndex_]); !r) {
        ENG_LOG_ERROR("{}", r.error().message);
    }
    encoder_.reset();
    if (!lost()) {
        const WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        encoder_ = CommandEncoderRef(wgpuDeviceCreateCommandEncoder(device_.get(), &ed));
    }
    cmdList_.begin(encoder_.get());
    if (encoder_) {
        beginTimer();
    }
    return cmdList_;
}

void WebGpuDevice::submitFrame() {
    Frame& f = frames_[frameIndex_];
    if (encoder_) {
        if (ringUsed_ > 0) {
            wgpuQueueWriteBuffer(queue_.get(), buffers_.get(ring_.id)->buffer.get(), 0, ringMemory_.data(),
                                 static_cast<size_t>(alignUp(ringUsed_, 4)));
        }
        endTimer(f);
        const WGPUCommandBufferDescriptor cd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        const CommandBufferRef commands(wgpuCommandEncoderFinish(encoder_.get(), &cd));
        const WGPUCommandBuffer list = commands.get();
        wgpuQueueSubmit(queue_.get(), 1, &list);
        encoder_.reset();
        mapTimer(f);
    }
    cmdList_.begin(nullptr); // a use of the list after the submit does nothing
    // The callbacks get the shared Events: they may run after this device object is gone.
    for (int i = 0; i < 3; ++i) {
        WGPUPopErrorScopeCallbackInfo cb = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
        cb.mode = WGPUCallbackMode_WaitAnyOnly;
        cb.userdata1 = share(events_);
        cb.callback = [](WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void* user, void*) {
            const auto e = takeShared<Events>(user);
            if (status == WGPUPopErrorScopeStatus_Success && type != WGPUErrorType_NoError) {
                e->error(type, str(message));
            }
        };
        f.pending.push_back(wgpuDevicePopErrorScope(device_.get(), cb));
    }
    WGPUQueueWorkDoneCallbackInfo done = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
    done.mode = WGPUCallbackMode_WaitAnyOnly;
    done.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void*, void*) {};
    f.pending.push_back(wgpuQueueOnSubmittedWorkDone(queue_.get(), done));
    pushScopes();
    if (recording_) {
        recording_ = false;
        frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
    }
    for (const Buffer& b : dyingBuffers_) {
        wgpuBufferDestroy(b.buffer.get());
    }
    dyingBuffers_.clear();
    for (const Texture& t : dyingTextures_) {
        wgpuTextureDestroy(t.texture.get());
    }
    dyingTextures_.clear();
}

Result<void> WebGpuDevice::waitFrame(Frame& frame) {
    Result<void> out;
    for (const WGPUFuture& f : std::exchange(frame.pending, {})) {
        if (out) { // after a timeout the others would wait as long again
            out = std::exchange(failWait_, false)
                      ? std::unexpected(Error{kExitDeviceLost, "webgpu: wait for the GPU: failed by a test"})
                      : await(instance_.get(), f, "wait for the GPU", queue_.get());
        }
    }
    if (out) {
        readTimer(frame);
    } else {
        dropTimer(frame);
    }
    return out;
}

void WebGpuDevice::waitIdle() {
    if (lost()) {
        return;
    }
    submitFrame();
    for (Frame& f : frames_) {
        (void)waitFrame(f);
    }
}

Result<void> WebGpuDevice::dropFrame() {
    recording_ = false;
    encoder_.reset();
    cmdList_.begin(nullptr);
    return std::unexpected(lostError());
}

Result<void> WebGpuDevice::submitAndWait() {
    if (lost()) {
        return dropFrame();
    }
    submitFrame();
    for (Frame& f : frames_) {
        if (auto r = waitFrame(f); !r) {
            return lost() ? std::unexpected(lostError()) : r;
        }
    }
    return frameStatus();
}

Result<void> WebGpuDevice::frameStatus() {
    const std::optional<Error> samples = cmdList_.samples_.take();
    if (auto r = status(); !r) {
        return r;
    }
    if (samples) {
        return std::unexpected(*samples);
    }
    return {};
}

bool WebGpuDevice::isSwapchainImage(TextureHandle h) {
    bool found = false;
    swapchains_.forEach([&](const Swapchain& sc) { found = found || sc.image == h; });
    return found;
}

// --- readback ---------------------------------------------------------------------------------------

Result<std::vector<std::byte>> WebGpuDevice::copyOut(const Texture& t, uint32_t mip, uint32_t layer) {
    const uint32_t w = std::max(1u, t.desc.width >> mip), h = std::max(1u, t.desc.height >> mip);
    const size_t row = subresourceRowBytes(t.desc.format, w);
    const uint64_t pitch = alignUp(row, kCopyRowAlignment);
    const size_t bytes = static_cast<size_t>(pitch) * h;
    BufferRef staging;
    WGPUFuture mapped{};
    const auto ok = scoped("readback", [&] {
        WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
        bd.size = bytes;
        bd.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
        staging = BufferRef(wgpuDeviceCreateBuffer(device_.get(), &bd));
        const WGPUCommandEncoderDescriptor ed = WGPU_COMMAND_ENCODER_DESCRIPTOR_INIT;
        const CommandEncoderRef encoder(wgpuDeviceCreateCommandEncoder(device_.get(), &ed));
        WGPUTexelCopyTextureInfo from = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        from.texture = t.texture.get();
        from.mipLevel = mip;
        from.origin.z = layer;
        WGPUTexelCopyBufferInfo to = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
        to.buffer = staging.get();
        to.layout.bytesPerRow = static_cast<uint32_t>(pitch);
        to.layout.rowsPerImage = h;
        const WGPUExtent3D size{w, h, 1};
        wgpuCommandEncoderCopyTextureToBuffer(encoder.get(), &from, &to, &size);
        const WGPUCommandBufferDescriptor cd = WGPU_COMMAND_BUFFER_DESCRIPTOR_INIT;
        const CommandBufferRef commands(wgpuCommandEncoderFinish(encoder.get(), &cd));
        const WGPUCommandBuffer list = commands.get();
        wgpuQueueSubmit(queue_.get(), 1, &list);
        WGPUBufferMapCallbackInfo cb = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
        cb.mode = WGPUCallbackMode_WaitAnyOnly;
        cb.callback = [](WGPUMapAsyncStatus, WGPUStringView, void*, void*) {}; // the mapped range below tells the result
        mapped = wgpuBufferMapAsync(staging.get(), WGPUMapMode_Read, 0, bytes, cb);
    });
    if (!ok) {
        return std::unexpected(ok.error());
    }
    if (auto r = await(instance_.get(), mapped, "map the readback buffer", queue_.get()); !r) {
        return std::unexpected(lost() ? lostError() : r.error());
    }
    const auto* data = static_cast<const std::byte*>(wgpuBufferGetConstMappedRange(staging.get(), 0, bytes));
    if (!data) {
        return std::unexpected(lost() ? lostError() : Error{kExitDeviceLost, "webgpu: the readback buffer was not mapped"});
    }
    std::vector<std::byte> out(row * h);
    for (uint32_t y = 0; y < h; ++y) {
        std::memcpy(out.data() + y * row, data + y * static_cast<size_t>(pitch), row);
    }
    wgpuBufferUnmap(staging.get());
    wgpuBufferDestroy(staging.get());
    if (auto s = status(); !s) {
        return std::unexpected(s.error());
    }
    return out;
}

Result<Image> WebGpuDevice::readback(TextureHandle handle) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    if (recording_) {
        return std::unexpected(Error{kExitUsage, "webgpu: readback during an open frame (call submitAndWait first)"});
    }
    const Texture* t = textures_.get(handle.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "webgpu: readback of an invalid texture handle"});
    }
    if (t->desc.sampleCount != 1) {
        return std::unexpected(multisampleReadback("webgpu"));
    }
    const Format fmt = t->desc.format;
    if (fmt != Format::RGBA8_UNORM && fmt != Format::RGBA8_SRGB && fmt != Format::BGRA8_UNORM && fmt != Format::BGRA8_SRGB) {
        return std::unexpected(Error{kExitUsage, std::string("webgpu: readback of ") + toString(fmt) + " not supported"});
    }
    if (!t->written) {
        return std::unexpected(Error{kExitUsage, "webgpu: readback of a texture that was never written"});
    }
    if (!any(t->desc.usage, TextureUsage::CopySrc)) {
        return std::unexpected(Error{kExitUsage, "webgpu: readback needs TextureUsage::CopySrc"});
    }
    auto bytes = copyOut(*t, 0, 0);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    Image img;
    img.width = t->desc.width;
    img.height = t->desc.height;
    img.rgba8.resize(bytes->size());
    std::memcpy(img.rgba8.data(), bytes->data(), bytes->size());
    if (fmt == Format::BGRA8_UNORM || fmt == Format::BGRA8_SRGB) {
        for (size_t i = 0; i < img.rgba8.size(); i += 4) {
            std::swap(img.rgba8[i], img.rgba8[i + 2]);
        }
    }
    return img;
}

Result<std::vector<std::byte>> WebGpuDevice::readbackSubresource(TextureHandle handle, uint32_t mip, uint32_t layer) {
    if (lost()) {
        return std::unexpected(lostError());
    }
    if (recording_) {
        return std::unexpected(
            Error{kExitUsage, "webgpu: readbackSubresource during an open frame (call submitAndWait first)"});
    }
    const Texture* t = textures_.get(handle.id);
    if (!t) {
        return std::unexpected(Error{kExitUsage, "webgpu: readbackSubresource of an invalid texture handle"});
    }
    const TextureDesc& d = t->desc;
    if (d.sampleCount != 1) {
        return std::unexpected(multisampleReadback("webgpu"));
    }
    if (mip >= d.mipLevels || layer >= d.arrayLayers) {
        return std::unexpected(Error{kExitUsage, std::format("webgpu: readbackSubresource mip {} layer {} out of range ({} "
                                                             "mips, {} layers)",
                                                             mip, layer, d.mipLevels, d.arrayLayers)});
    }
    if (isCompressed(d.format) || isDepthFormat(d.format)) {
        return std::unexpected(
            Error{kExitUsage, std::string("webgpu: readbackSubresource of ") + toString(d.format) + " not supported"});
    }
    if (!t->written) {
        return std::unexpected(Error{kExitUsage, "webgpu: readbackSubresource of a texture that was never written"});
    }
    if (!any(d.usage, TextureUsage::CopySrc)) {
        return std::unexpected(Error{kExitUsage, "webgpu: readbackSubresource needs TextureUsage::CopySrc"});
    }
    return copyOut(*t, mip, layer);
}

// --- tests ------------------------------------------------------------------------------------------

ObjectCounts objectCounts(const IDevice& device) {
    const auto& d = static_cast<const WebGpuDevice&>(device);
    return {d.layoutCount(), d.groupCount()};
}

void loseDevice(IDevice& device) {
    wgpuDeviceDestroy(static_cast<WebGpuDevice&>(device).device());
}

void failSurface(IDevice& device, SwapchainHandle swapchain, int times) {
    static_cast<WebGpuDevice&>(device).failSurface(swapchain, times);
}

void failWait(IDevice& device) {
    static_cast<WebGpuDevice&>(device).failWait();
}

} // namespace eng::rhi::webgpu

namespace eng::rhi {

Result<std::unique_ptr<IDevice>> createWebGpuDevice(const DeviceDesc& desc) {
    return webgpu::WebGpuDevice::create(desc);
}

} // namespace eng::rhi
