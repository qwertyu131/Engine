#pragma once
// The AVAudioSession of iOS (plan F17 Task 12): what the app does with the sound of the device, and what the system tells it. Only
// iOS has one; MaBackend without a session works as on the other platforms. The tests script one on every platform.
#include "audio/third_party/Miniaudio.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace eng::audio {

class DeviceSession {
public:
    enum class Use : uint8_t { Playback, PlayAndRecord };
    enum class Notice : uint8_t {
        Interrupted,  // a call or another app took the sound; the system has stopped every device
        MayGoOn,      // the interruption is over, or the app came to the front: try again. The system may leave out the first one
        RouteChanged, // e.g. headphones came or went; also after a change of `Use`
    };
    virtual ~DeviceSession() = default;
    // For the app alone, or it waits: MA_BUSY when another one has the sound. Again with the same `Use` it does nothing.
    virtual ma_result activate(Use) = 0;
    virtual void setUse(Use) = 0;  // without activating
    virtual void deactivate() = 0; // other apps may go on
    virtual std::vector<Notice> take() = 0; // since the last call, in order
};
std::unique_ptr<DeviceSession> createDeviceSession(); // SessionIos.mm

} // namespace eng::audio
