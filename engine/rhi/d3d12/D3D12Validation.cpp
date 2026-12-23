// D3D12 validation hook (plan F7 Task 2): debug layer + GPU-based validation (GBV) + ID3D12InfoQueue. The queue is polled
// after every call that can produce messages and after each fence wait (GBV messages arrive with the GPU's results).
// WARNING, ERROR and CORRUPTION messages are logged through eng::log and counted; submitAndWait() then returns exit 4.
// Messages caused by a device removal are logged only: the run ends with exit 5.
#include "D3D12Common.h"

#include "D3D12Teardown.h"
#include "core/Log.h"

#include <algorithm>
#include <format>
#include <mutex>

namespace eng::rhi::d3d12 {

namespace {

// The process-wide debug-layer settings: the debug layer cannot change while a D3D12 device is live.
std::mutex g_mutex;
uint32_t g_devices = 0;
bool g_validation = false;
bool g_gpuValidation = false;
std::vector<std::pair<LUID, uint32_t>> g_adapters;
TeardownReport g_teardown;

bool sameLuid(LUID a, LUID b) {
    return a.LowPart == b.LowPart && a.HighPart == b.HighPart;
}

const char* severityName(D3D12_MESSAGE_SEVERITY s) {
    switch (s) {
    case D3D12_MESSAGE_SEVERITY_CORRUPTION: return "CORRUPTION";
    case D3D12_MESSAGE_SEVERITY_ERROR: return "ERROR";
    case D3D12_MESSAGE_SEVERITY_WARNING: return "WARNING";
    case D3D12_MESSAGE_SEVERITY_INFO: return "INFO";
    case D3D12_MESSAGE_SEVERITY_MESSAGE: return "MESSAGE";
    }
    return "?";
}

// Calls fn(message, text) for every stored message, then clears the queue.
template <class F>
void takeMessages(ID3D12InfoQueue& queue, F&& fn) {
    const UINT64 n = queue.GetNumStoredMessages();
    std::vector<char> buf;
    for (UINT64 i = 0; i < n; ++i) {
        SIZE_T len = 0;
        if (FAILED(queue.GetMessage(i, nullptr, &len)) || len == 0) {
            continue;
        }
        buf.resize(len);
        auto* m = reinterpret_cast<D3D12_MESSAGE*>(buf.data());
        if (FAILED(queue.GetMessage(i, m, &len))) {
            continue;
        }
        fn(*m, std::string(m->pDescription, m->DescriptionByteLength > 0 ? m->DescriptionByteLength - 1 : 0));
    }
    queue.ClearStoredMessages();
}

} // namespace

TeardownReport lastTeardown() {
    const std::lock_guard lock(g_mutex);
    return g_teardown;
}

Result<void> acquireValidationSettings(bool validation, bool gpuValidation) {
    const std::lock_guard lock(g_mutex);
    if (g_devices > 0) {
        if (g_validation != validation || g_gpuValidation != gpuValidation) {
            return std::unexpected(Error{
                kExitUsage, std::format("d3d12: two devices with different validation settings cannot coexist in one "
                                        "process (live: validation {}, GPU-based validation {}; asked: {}, {})",
                                        g_validation, g_gpuValidation, validation, gpuValidation)});
        }
        ++g_devices;
        return {};
    }
    ComPtr<ID3D12Debug1> debug;
    if (validation) {
        if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
            return std::unexpected(Error{kExitValidation,
                                         "validation layer not available: D3D12 debug layer (d3d12SDKLayers.dll, Windows "
                                         "optional feature 'Graphics Tools')"});
        }
        debug->EnableDebugLayer();
        debug->SetEnableGPUBasedValidation(gpuValidation ? TRUE : FALSE);
    } else if (g_validation) {
        // An earlier device of this process enabled the layer.
        ComPtr<ID3D12Debug4> debug4;
        if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug4)))) {
            return std::unexpected(Error{kExitUsage, "d3d12: the debug layer enabled earlier in this process cannot be "
                                                     "disabled (ID3D12Debug4 not available)"});
        }
        debug4->SetEnableGPUBasedValidation(FALSE);
        debug4->DisableDebugLayer();
    }
    g_validation = validation;
    g_gpuValidation = gpuValidation;
    g_devices = 1;
    return {};
}

void releaseValidationSettings() {
    const std::lock_guard lock(g_mutex);
    --g_devices;
}

void acquireAdapter(LUID luid) {
    const std::lock_guard lock(g_mutex);
    for (auto& [l, n] : g_adapters) {
        if (sameLuid(l, luid)) {
            ++n;
            return;
        }
    }
    g_adapters.emplace_back(luid, 1u);
}

bool releaseAdapter(LUID luid) {
    const std::lock_guard lock(g_mutex);
    const auto it = std::find_if(g_adapters.begin(), g_adapters.end(), [&](const auto& a) { return sameLuid(a.first, luid); });
    if (it == g_adapters.end() || --it->second > 0) {
        return false;
    }
    g_adapters.erase(it);
    return true;
}

void D3D12Device::drainMessages() {
    if (!infoQueue_ || infoQueue_->GetNumStoredMessages() == 0) { // called per draw: the common case is cheap
        return;
    }
    const bool lost = removed(); // before the messages are read: a removal explains them
    takeMessages(*infoQueue_.Get(), [&](const D3D12_MESSAGE& m, const std::string& description) {
        if (m.Severity > D3D12_MESSAGE_SEVERITY_WARNING) {
            return; // INFO / MESSAGE
        }
        const std::string text = std::format("{} id={} {}", severityName(m.Severity), static_cast<int>(m.ID), description);
        if (lost) {
            ENG_LOG_WARN("d3d12 debug layer (device removed, not counted): {}", text);
            return;
        }
        ++validationErrors_;
        if (firstMessage_.empty()) {
            firstMessage_ = text;
        }
        if (m.Severity == D3D12_MESSAGE_SEVERITY_WARNING) {
            ENG_LOG_WARN("d3d12 debug layer: {}", text);
        } else {
            ENG_LOG_ERROR("d3d12 debug layer: {}", text);
        }
    });
}

void D3D12Device::reportValidation(const std::string& message) {
    const std::string text = "ERROR rhi " + message;
    ++validationErrors_;
    if (firstMessage_.empty()) {
        firstMessage_ = text;
    }
    ENG_LOG_ERROR("d3d12 rhi validation: {}", message);
}

Error D3D12Device::validationError() const {
    return Error{kExitValidation, std::format("d3d12: {} debug-layer message(s) of severity WARNING or above; first: {}",
                                              validationErrors_, firstMessage_)};
}

// Every object of this device is released except the device and its info queue. The report writes one message per live
// object, of whatever severity; the device itself (LIVE_DEVICE) and the summary line do not count.
void D3D12Device::reportLiveObjects() {
    ComPtr<ID3D12DebugDevice> debugDevice;
    if (!infoQueue_ || !device_ || FAILED(device_.As(&debugDevice))) {
        return;
    }
    drainMessages();
    debugDevice->ReportLiveDeviceObjects(D3D12_RLDO_DETAIL | D3D12_RLDO_IGNORE_INTERNAL);
    uint32_t live = 0;
    std::string first;
    takeMessages(*infoQueue_.Get(), [&](const D3D12_MESSAGE& m, std::string description) {
        if (m.ID == D3D12_MESSAGE_ID_LIVE_DEVICE || m.ID == D3D12_MESSAGE_ID_LIVE_OBJECT_SUMMARY) {
            return;
        }
        description.erase(0, description.find_first_not_of(" \t")); // the report indents its lines
        ++live;
        if (first.empty()) {
            first = description;
        }
        ENG_LOG_ERROR("d3d12 debug layer: live object at device teardown: {} id={} {}", severityName(m.Severity),
                      static_cast<int>(m.ID), description);
    });
    const std::lock_guard lock(g_mutex);
    ++g_teardown.teardowns;
    g_teardown.liveObjects = live;
    g_teardown.validationErrors = validationErrors_;
    g_teardown.totalLiveObjects += live;
    if (g_teardown.firstOfAll.empty()) {
        g_teardown.firstOfAll = first;
    }
    g_teardown.first = std::move(first);
}

} // namespace eng::rhi::d3d12
