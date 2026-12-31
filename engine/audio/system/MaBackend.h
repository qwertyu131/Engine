#pragma once
// The devices of the native platforms through miniaudio (plan F17 Task 7): createSystemBackend of Backend.h.
#include "audio/Backend.h"
#include "audio/system/Permission.h"
#include "audio/system/Session.h"
#include "audio/third_party/Miniaudio.h"

#include <optional>
#include <string>
#include <string_view>

namespace eng::audio {

CaptureFailure captureFailure(ma_result) noexcept;

// DeviceInfo::id = "<backend>:<hex>", the bytes of the ma_device_id without the zeros at the end. The way back is empty for text
// that is no id, or the id of another backend.
std::string deviceIdText(ma_backend, const ma_device_id&);
std::optional<ma_device_id> deviceIdFromText(ma_backend, std::string_view);
// false for ALSA's `null`: it is always there, throws the sound away, and as a microphone it is silence.
bool isRealDevice(ma_backend, const ma_device_id&) noexcept;

#if ENG_AUDIO_TEST_BACKENDS
// The open device of a backend from createSystemBackend, else null: a test stops it, as a device does that goes away.
ma_device* openDevice(IBackend&, DeviceKind);
// Instead of the permission of the system.
void usePermission(IBackend&, std::unique_ptr<MicrophonePermission>);
// The backend then works as on iOS.
void useSession(IBackend&, std::unique_ptr<DeviceSession>);
// What createSystemBackend gives from now on, also with ENG_AUDIO_NO_HARDWARE: a whole program on scripted devices.
void useSystemBackend(std::unique_ptr<IBackend> (*)(const AudioDesc&));
#endif

} // namespace eng::audio
