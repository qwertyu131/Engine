#pragma once
// The microphone permission of the system, one .cpp per platform (plan F17 Tasks 7, 11, 12, 14). Opens nothing.
#include <engine/audio/Capture.h>

#include <memory>

namespace eng::audio {

class MicrophonePermission {
public:
    virtual ~MicrophonePermission() = default;
    virtual MicPermission state() = 0;
    virtual void request() = 0; // the answer shows in `state`
};
std::unique_ptr<MicrophonePermission> createMicrophonePermission(const AudioDesc&);

} // namespace eng::audio
