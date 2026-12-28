// Can C++ in a browser wait for WebGPU? (plan F10 Task 11 Step 0). wgpuInstanceWaitAny under JSPI, together with
// -fwasm-exceptions, emdawnwebgpu and Firefox. Build and run: run.mjs in this directory.
//
//   (no argument)  adapter, device, copy 256 bytes, map, compare, exception after the wait; then the cost of a wait
//   spontaneous    a second wait inside a callback that JavaScript calls: expected to fail (a rule for the backend)
#include <webgpu/webgpu.h>

#include <emscripten/emscripten.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

constexpr uint64_t kMs = 1'000'000; // ns
constexpr size_t kBytes = 256;

WGPUInstance instance;
WGPUQueue queue;

// nudgeMs > 0: the wait is cut into slices of that length with an empty submit after each. Firefox looks for finished GPU
// work every 100 ms and at each submit.
void await(WGPUFuture future, const char* what, uint64_t nudgeMs = 0, double timeoutMs = 30000) {
    const double end = emscripten_get_now() + timeoutMs;
    WGPUFutureWaitInfo info{future, false};
    for (;;) {
        const uint64_t slice = nudgeMs ? nudgeMs : static_cast<uint64_t>(timeoutMs);
        const WGPUWaitStatus status = wgpuInstanceWaitAny(instance, 1, &info, slice * kMs);
        if (status == WGPUWaitStatus_Success) {
            return;
        }
        if (status != WGPUWaitStatus_TimedOut || emscripten_get_now() >= end) {
            throw std::runtime_error(std::string(what) + ": wait status " + std::to_string(status));
        }
        if (nudgeMs) {
            wgpuQueueSubmit(queue, 0, nullptr);
        }
    }
}

struct Unwound { // a destructor on the way of the exception
    bool& flag;
    ~Unwound() { flag = true; }
};

WGPUFuture mapRead(WGPUBuffer buffer, WGPUMapAsyncStatus* status) {
    WGPUBufferMapCallbackInfo cb = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_WaitAnyOnly;
    cb.userdata1 = status;
    cb.callback = [](WGPUMapAsyncStatus s, WGPUStringView, void* out, void*) { *static_cast<WGPUMapAsyncStatus*>(out) = s; };
    return wgpuBufferMapAsync(buffer, WGPUMapMode_Read, 0, kBytes, cb);
}

int run(bool spontaneous) {
    const WGPUInstanceFeatureName timedWait = WGPUInstanceFeatureName_TimedWaitAny; // needed for a timeout above 0
    WGPUInstanceDescriptor id = WGPU_INSTANCE_DESCRIPTOR_INIT;
    id.requiredFeatureCount = 1;
    id.requiredFeatures = &timedWait;
    instance = wgpuCreateInstance(&id);
    if (!instance) {
        throw std::runtime_error("no instance with TimedWaitAny (built without JSPI?)");
    }

    WGPUAdapter adapter = nullptr;
    WGPURequestAdapterCallbackInfo onAdapter = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    onAdapter.mode = WGPUCallbackMode_WaitAnyOnly;
    onAdapter.userdata1 = &adapter;
    onAdapter.callback = [](WGPURequestAdapterStatus, WGPUAdapter a, WGPUStringView, void* out, void*) { *static_cast<WGPUAdapter*>(out) = a; };
    await(wgpuInstanceRequestAdapter(instance, nullptr, onAdapter), "adapter");
    if (!adapter) {
        throw std::runtime_error("no adapter");
    }
    WGPUDevice device = nullptr;
    WGPUDeviceDescriptor dd = WGPU_DEVICE_DESCRIPTOR_INIT;
    dd.uncapturedErrorCallbackInfo.callback = [](WGPUDevice const*, WGPUErrorType, WGPUStringView m, void*, void*) {
        std::printf("uncaptured error: %.*s\n", static_cast<int>(m.length), m.data);
    };
    WGPURequestDeviceCallbackInfo onDevice = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
    onDevice.mode = WGPUCallbackMode_WaitAnyOnly;
    onDevice.userdata1 = &device;
    onDevice.callback = [](WGPURequestDeviceStatus, WGPUDevice d, WGPUStringView, void* out, void*) { *static_cast<WGPUDevice*>(out) = d; };
    await(wgpuAdapterRequestDevice(adapter, &dd, onDevice), "device");
    if (!device) {
        throw std::runtime_error("no device");
    }
    queue = wgpuDeviceGetQueue(device);

    std::array<uint8_t, kBytes> data;
    for (size_t i = 0; i < kBytes; ++i) {
        data[i] = static_cast<uint8_t>(i * 7 + 1);
    }
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.size = kBytes;
    bd.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc;
    WGPUBuffer source = wgpuDeviceCreateBuffer(device, &bd);
    bd.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
    WGPUBuffer target = wgpuDeviceCreateBuffer(device, &bd);
    wgpuQueueWriteBuffer(queue, source, 0, data.data(), kBytes);
    const auto submitCopy = [&] {
        WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device, nullptr);
        wgpuCommandEncoderCopyBufferToBuffer(encoder, source, 0, target, 0, kBytes);
        WGPUCommandBuffer commands = wgpuCommandEncoderFinish(encoder, nullptr);
        wgpuQueueSubmit(queue, 1, &commands);
        wgpuCommandBufferRelease(commands);
        wgpuCommandEncoderRelease(encoder);
    };

    if (spontaneous) {
        WGPUQueueWorkDoneCallbackInfo done = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
        done.mode = WGPUCallbackMode_AllowSpontaneous;
        done.userdata1 = target;
        done.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void* buffer, void*) {
            std::printf("callback from JavaScript: waiting again\n");
            WGPUMapAsyncStatus s{};
            await(mapRead(static_cast<WGPUBuffer>(buffer), &s), "nested map");
            std::printf("nested wait: it works, map status %d\n", s);
        };
        submitCopy();
        wgpuQueueOnSubmittedWorkDone(queue, done);
        emscripten_sleep(1000);
        return 0;
    }

    submitCopy();
    WGPUMapAsyncStatus status{};
    bool unwound = false, caught = false;
    try {
        Unwound u{unwound};
        await(mapRead(target, &status), "map");
        throw std::runtime_error("after the wait");
    } catch (const std::runtime_error& e) {
        caught = std::string_view(e.what()) == "after the wait";
    }
    const void* mapped = wgpuBufferGetConstMappedRange(target, 0, kBytes);
    const bool equal = status == WGPUMapAsyncStatus_Success && mapped && std::memcmp(mapped, data.data(), kBytes) == 0;
    wgpuBufferUnmap(target);
    const int code = equal && caught && unwound ? 0 : 1;
    std::printf("await probe: %zu bytes %s, exception %s, exit %d\n", kBytes, equal ? "equal" : "DIFFERENT",
                caught && unwound ? "caught" : "LOST", code);

    for (const uint64_t nudgeMs : {0, 1}) {
        constexpr int kRounds = 20;
        const double start = emscripten_get_now();
        for (int i = 0; i < kRounds; ++i) {
            submitCopy();
            await(mapRead(target, &status), "map", nudgeMs);
            wgpuBufferUnmap(target);
        }
        std::printf("submit and map, %s: %.1f ms each\n", nudgeMs ? "empty submit after every 1 ms of waiting" : "plain wait",
                    (emscripten_get_now() - start) / kRounds);
    }
    return code;
}

} // namespace

int main(int argc, char** argv) {
    try {
        return run(argc > 1 && std::string_view(argv[1]) == "spontaneous");
    } catch (const std::exception& e) {
        std::printf("await probe: %s\n", e.what());
        return 2;
    }
}
