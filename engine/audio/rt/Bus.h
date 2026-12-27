#pragma once
// The state of one bus inside Mixer (plan F17 Task 2).
#include "audio/rt/Block.h"

namespace eng::audio::rt {

struct Bus {
    uint32_t parent = 0;
    float volume = 1;

    void reset() noexcept;
};

} // namespace eng::audio::rt
