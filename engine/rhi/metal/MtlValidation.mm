// Validation and errors (plan F13 Task 5). The API validation layer has no message callback, so there is nothing to drain: a
// wrong call aborts the process (apps/common/MetalValidation.h). What Metal reports as an error is counted here.
#include "MtlCommon.h"

#include "core/Log.h"

#include <format>

namespace eng::rhi::metal {

namespace {

std::string text(NSError* error) {
    if (!error) {
        return "no further information";
    }
    return std::format("{} (domain {}, code {})", error.localizedDescription.UTF8String, error.domain.UTF8String,
                       static_cast<long long>(error.code));
}

} // namespace

bool validationLayerActive(id<MTLDevice> device) {
    // The layer wraps the device: class MTLDebugDevice (docs/spikes/f13-metal-runner.json, validation.api). Metal has no
    // query for it.
    return [NSStringFromClass([(NSObject*)device class]) hasPrefix:@"MTLDebug"];
}

bool isDeviceLoss(NSError* error) {
    if (!error || ![error.domain isEqualToString:MTLCommandBufferErrorDomain]) {
        return false;
    }
#if TARGET_OS_OSX
    if (error.code == MTLCommandBufferErrorDeviceRemoved) {
        return true;
    }
#endif
    return error.code == MTLCommandBufferErrorAccessRevoked || error.code == MTLCommandBufferErrorPageFault;
}

void MetalDevice::reportValidation(const std::string& message) {
    ++validationErrors_;
    if (firstMessage_.empty()) {
        firstMessage_ = message;
    }
    ENG_LOG_ERROR("metal rhi validation: {}", message);
}

Error MetalDevice::validationError() const {
    return Error{kExitValidation, std::format("metal: {} validation error(s); first: {}", validationErrors_, firstMessage_)};
}

Error MetalDevice::creationFailed(const char* what, NSError* error) {
    const std::string message = std::format("{} failed: {}", what, text(error));
    reportValidation(message);
    return Error{kExitValidation, "metal: " + message};
}

Error MetalDevice::deviceLost() const {
    return Error{kExitDeviceLost, "metal: device lost"};
}

Result<void> MetalDevice::finish(id<MTLCommandBuffer> commands, const char* what) {
    [commands waitUntilCompleted];
    if (commands.status != MTLCommandBufferStatusError) {
        return {};
    }
    const std::string message = std::format("command buffer ({}) failed: {}", what, text(commands.error));
    if (isDeviceLoss(commands.error)) {
        deviceLost_ = true;
        ENG_LOG_ERROR("metal: device lost: {}", message);
        return std::unexpected(Error{kExitDeviceLost, "metal: device lost: " + message});
    }
    reportValidation(message);
    return {};
}

} // namespace eng::rhi::metal
