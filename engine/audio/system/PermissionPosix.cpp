// The microphone permission where the system asks a native program for none (plan F17 Task 11): Linux. A sandbox such as Flatpak
// decides when the device is opened, and then openCapture reports it.
#include "audio/system/Permission.h"

namespace eng::audio {
namespace {

class PosixPermission final : public MicrophonePermission {
public:
    MicPermission state() override { return MicPermission::NotRequired; }
    void request() override {}
};

} // namespace

std::unique_ptr<MicrophonePermission> createMicrophonePermission(const AudioDesc&) {
    return std::make_unique<PosixPermission>();
}

} // namespace eng::audio
