// Metal device: creation, frames, submission (plan F13 Task 5).
#include "MtlCommon.h"

#include "core/Assert.h"
#include "core/Log.h"

#include <format>
#include <utility>

namespace eng::rhi {

Result<std::unique_ptr<IDevice>> createMetalDevice(const DeviceDesc& desc) {
    using namespace metal;
    @autoreleasepool {
        if (desc.warp) {
            return std::unexpected(Error{kExitUsage, "metal: --warp is a Direct3D option"});
        }
        id<MTLDevice> device = nil;
        if (desc.adapterIndex < 0) {
            device = MTLCreateSystemDefaultDevice();
        } else {
#if TARGET_OS_OSX
            NSArray<id<MTLDevice>>* all = MTLCopyAllDevices();
#else
            id<MTLDevice> only = MTLCreateSystemDefaultDevice();
            NSArray<id<MTLDevice>>* all = only ? @[ only ] : @[];
#endif
            if (all.count > 0 && static_cast<NSUInteger>(desc.adapterIndex) >= all.count) {
                return std::unexpected(Error{kExitUsage, std::format("metal: adapter index {} out of range ({} devices)",
                                                                     desc.adapterIndex, static_cast<uint64_t>(all.count))});
            }
            device = all.count > 0 ? all[static_cast<NSUInteger>(desc.adapterIndex)] : nil;
        }
        if (!device) {
            return std::unexpected(Error{kExitNoBackend, "metal: no Metal device"});
        }
        if (desc.validation && !validationLayerActive(device)) {
            return std::unexpected(
                Error{kExitValidation, "metal: MTL_DEBUG_LAYER is not active; it must be set before the first MTLDevice (a "
                                       "program that embeds the engine sets it itself)"});
        }
        const MetalFeatures features = readFeatures(device);
        auto caps = capsFrom(features);
        if (!caps) {
            return std::unexpected(caps.error());
        }
        id<MTLCommandQueue> queue = [device newCommandQueue];
        if (!queue) {
            return std::unexpected(Error{kExitDeviceLost, "metal: newCommandQueue failed"});
        }
        ENG_LOG_INFO("metal: '{}', {}, {} memory, validation {}", features.name, caps->apiVersion,
                     features.unified ? "unified" : "separate", desc.validation ? "on" : "off");
        auto out = std::make_unique<MetalDevice>(device, queue, std::move(*caps));
        if (auto r = out->init(); !r) {
            return std::unexpected(r.error());
        }
        return out;
    }
}

namespace metal {

MetalDevice::MetalDevice(id<MTLDevice> device, id<MTLCommandQueue> queue, DeviceCaps caps)
    : device_(device), queue_(queue), caps_(std::move(caps)) {}

Result<void> MetalDevice::init() {
    BufferDesc ring;
    ring.size = kTransientRingBytes;
    ring.usage = BufferUsage::Uniform;
    ring.hostVisible = true;
    ring.debugName = "transient ring";
    for (Frame& f : frames_) {
        auto b = createBuffer(ring, {});
        if (!b) {
            return std::unexpected(b.error());
        }
        f.ring = *b;
    }
    stagingRing_ = [device_ newBufferWithLength:kStagingRingBytes options:MTLResourceStorageModeShared];
    if (!stagingRing_) {
        return std::unexpected(creationFailed("newBufferWithLength (staging ring)", nil));
    }
    stagingRing_.label = @"staging ring";
    return {};
}

MetalDevice::~MetalDevice() {
    @autoreleasepool {
        list_.end(); // an open frame is dropped
        commands_ = nil;
        for (const Upload& u : uploads_) {
            [u.commands waitUntilCompleted];
        }
        for (const Frame& f : frames_) {
            [f.commands waitUntilCompleted];
        }
    }
}

ICommandList& MetalDevice::beginFrame() {
    @autoreleasepool {
        ENG_ASSERT_MSG(!recording_, "beginFrame inside a frame");
        Frame& f = frames_[frameIndex_];
        (void)waitFrame(f); // an error stays in deviceLost_ / validationErrors_ and ends the frame's submit
        f.ringUsed = 0;
        ++frameNumber_;
        commands_ = [queue_ commandBuffer];
        commands_.label = @"frame";
        list_.begin(commands_);
        recording_ = true;
        return list_;
    }
}

Result<void> MetalDevice::waitFrame(Frame& f) {
    const id<MTLCommandBuffer> commands = std::exchange(f.commands, nil);
    if (!commands) {
        return {};
    }
    if (auto r = finish(commands, "frame"); !r) {
        return r;
    }
    gpuFrameMs_ = (commands.GPUEndTime - commands.GPUStartTime) * 1000.0;
    return {};
}

Result<void> MetalDevice::submitAndWait() {
    @autoreleasepool {
        if (recording_) {
            ENG_ASSERT_MSG(!list_.inRenderPass(), "submitAndWait inside a render pass");
            list_.end();
            recording_ = false;
            [commands_ commit];
            frames_[frameIndex_].commands = std::exchange(commands_, nil);
            frameIndex_ = (frameIndex_ + 1) % kFramesInFlight;
        }
        if (deviceLost_) {
            return std::unexpected(deviceLost());
        }
        for (uint32_t i = 0; i < kFramesInFlight; ++i) { // oldest first, so gpuFrameMs() is the newest frame's
            if (auto r = waitFrame(frames_[(frameIndex_ + i) % kFramesInFlight]); !r) {
                return r;
            }
        }
        if (auto r = waitUploads(); !r) {
            return r;
        }
        if (validationErrors_ > 0) {
            return std::unexpected(validationError());
        }
        return {};
    }
}

NativeHandles MetalDevice::nativeHandles() const {
    NativeHandles h;
    h.backend = Backend::Metal;
    h.metalDevice = (__bridge void*)device_;
    h.metalQueue = (__bridge void*)queue_;
    return h;
}

// --- Tasks 6 and 7 ----------------------------------------------------------------------------------

namespace {
std::unexpected<Error> notImplemented(const char* what) {
    return std::unexpected(Error{kExitUsage, std::format("metal: {} is not implemented", what)});
}
} // namespace

Result<PipelineHandle> MetalDevice::createGraphicsPipeline(const GraphicsPipelineDesc&) {
    return notImplemented("createGraphicsPipeline");
}
Result<PipelineHandle> MetalDevice::createComputePipeline(const ComputePipelineDesc&) {
    return notImplemented("createComputePipeline");
}
Result<BindGroupHandle> MetalDevice::createBindGroup(const BindGroupDesc&) { return notImplemented("createBindGroup"); }
Result<SwapchainHandle> MetalDevice::createSwapchain(const SwapchainDesc&) { return notImplemented("createSwapchain"); }
Result<TextureHandle> MetalDevice::acquireNextImage(SwapchainHandle) { return notImplemented("acquireNextImage"); }
Result<void> MetalDevice::resizeSwapchain(SwapchainHandle, uint32_t, uint32_t) { return notImplemented("resizeSwapchain"); }
Result<void> MetalDevice::setSwapchainVsync(SwapchainHandle, bool) { return notImplemented("setSwapchainVsync"); }
Result<void> MetalDevice::present(SwapchainHandle) { return notImplemented("present"); }

} // namespace metal
} // namespace eng::rhi
