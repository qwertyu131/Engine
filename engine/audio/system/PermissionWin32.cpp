#include "audio/system/Permission.h"

namespace eng::audio {
namespace {

// Neutral body: F17 Task 7 replaces it.
class Win32Permission final : public MicrophonePermission {
public:
    MicPermission state() override { return MicPermission::Unknown; }
    void request() override {}
};

} // namespace

std::unique_ptr<MicrophonePermission> createMicrophonePermission(const AudioDesc&) {
    return std::make_unique<Win32Permission>();
}

} // namespace eng::audio
