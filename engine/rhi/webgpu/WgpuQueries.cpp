// IDevice::gpuFrameMs on WebGPU (plan F10 Task 10). The API writes timestamps only at the begin and the end of a pass, and which
// pass of a frame is the last is known too late. So the frame starts and ends with an empty compute pass that writes one.
// A browser rounds the values (100 us and more), so a short frame can take 0 ms there. Natively that is off (WebGpuDevice.cpp).
#include "WgpuCommon.h"

#include <cstring>

namespace eng::rhi::webgpu {

namespace {

constexpr uint64_t kTimestampBytes = 2 * sizeof(uint64_t);

void writeTimestamp(WGPUCommandEncoder encoder, WGPUQuerySet queries, uint32_t begin, uint32_t end) {
    WGPUPassTimestampWrites writes = WGPU_PASS_TIMESTAMP_WRITES_INIT;
    writes.querySet = queries;
    writes.beginningOfPassWriteIndex = begin;
    writes.endOfPassWriteIndex = end;
    WGPUComputePassDescriptor pd = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
    pd.timestampWrites = &writes;
    const ComputePassRef pass(wgpuCommandEncoderBeginComputePass(encoder, &pd));
    wgpuComputePassEncoderEnd(pass.get());
}

} // namespace

void WebGpuDevice::beginTimer() {
    if (!limits_.timestamps) {
        return;
    }
    Frame& f = frames_[frameIndex_];
    if (!f.queries) {
        WGPUQuerySetDescriptor qd = WGPU_QUERY_SET_DESCRIPTOR_INIT;
        qd.type = WGPUQueryType_Timestamp;
        qd.count = 2;
        f.queries = QuerySetRef(wgpuDeviceCreateQuerySet(device_.get(), &qd));
        WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
        bd.size = kTimestampBytes;
        bd.usage = WGPUBufferUsage_QueryResolve | WGPUBufferUsage_CopySrc;
        f.resolved = BufferRef(wgpuDeviceCreateBuffer(device_.get(), &bd));
        bd.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
        f.timestamps = BufferRef(wgpuDeviceCreateBuffer(device_.get(), &bd));
    }
    writeTimestamp(encoder_.get(), f.queries.get(), 0, WGPU_QUERY_SET_INDEX_UNDEFINED);
}

void WebGpuDevice::endTimer(Frame& f) {
    if (!limits_.timestamps) {
        return;
    }
    writeTimestamp(encoder_.get(), f.queries.get(), WGPU_QUERY_SET_INDEX_UNDEFINED, 1);
    wgpuCommandEncoderResolveQuerySet(encoder_.get(), f.queries.get(), 0, 2, f.resolved.get(), 0);
    wgpuCommandEncoderCopyBufferToBuffer(encoder_.get(), f.resolved.get(), 0, f.timestamps.get(), 0, kTimestampBytes);
    f.timedEpoch = frameEpoch_;
}

void WebGpuDevice::mapTimer(Frame& f) {
    if (f.timedEpoch == 0) {
        return;
    }
    WGPUBufferMapCallbackInfo cb = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_WaitAnyOnly;
    cb.callback = [](WGPUMapAsyncStatus, WGPUStringView, void*, void*) {}; // readTimer sees it in the mapped range
    f.pending.push_back(wgpuBufferMapAsync(f.timestamps.get(), WGPUMapMode_Read, 0, kTimestampBytes, cb));
}

void WebGpuDevice::readTimer(Frame& f) {
    const uint64_t epoch = std::exchange(f.timedEpoch, 0);
    if (epoch == 0) {
        return;
    }
    const void* data = wgpuBufferGetConstMappedRange(f.timestamps.get(), 0, kTimestampBytes);
    if (!data) {
        return; // the device is lost
    }
    uint64_t ns[2];
    std::memcpy(ns, data, sizeof ns);
    wgpuBufferUnmap(f.timestamps.get());
    if (epoch > gpuMsEpoch_) { // submitAndWait looks at both frames
        gpuMsEpoch_ = epoch;
        gpuMs_ = ns[1] > ns[0] ? static_cast<double>(ns[1] - ns[0]) * 1e-6 : 0.0;
    }
}

void WebGpuDevice::dropTimer(Frame& f) {
    // The buffer is still being mapped, so no later frame can copy into it: beginTimer makes new objects.
    f.timedEpoch = 0;
    f.queries.reset();
    f.resolved.reset();
    f.timestamps.reset();
}

} // namespace eng::rhi::webgpu
