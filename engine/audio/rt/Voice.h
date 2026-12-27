#pragma once
// The state of one voice inside Mixer (plan F17 Task 2).
#include "audio/rt/Block.h"

namespace eng::audio::rt {

struct Voice {
    VoiceId id;
    double position = 0; // frames of the source

    void reset() noexcept;
};

} // namespace eng::audio::rt
