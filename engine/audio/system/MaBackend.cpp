#include "audio/system/MaBackend.h"

#include "audio/NotBuilt.h"

namespace eng::audio {

// Neutral bodies: F17 Task 7 replaces them. Until then no build of the library opens a device.
CaptureFailure captureFailure(ma_result) noexcept {
    return CaptureFailure::Unsupported;
}

Result<std::unique_ptr<IBackend>> createSystemBackend(const AudioDesc&) {
    return notBuilt(7);
}

} // namespace eng::audio
