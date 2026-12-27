#pragma once
// The devices of the native platforms through miniaudio (plan F17 Task 7): createSystemBackend of Backend.h.
#include "audio/Backend.h"
#include "audio/third_party/Miniaudio.h"

namespace eng::audio {

CaptureFailure captureFailure(ma_result) noexcept;

} // namespace eng::audio
