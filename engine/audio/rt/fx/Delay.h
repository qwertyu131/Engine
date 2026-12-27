#pragma once
// Delay with feedback (plan F17 Task 4).
#include "audio/rt/fx/Effect.h"

namespace eng::audio::rt {

inline constexpr float kMaxDelaySeconds = 4.0f;

std::unique_ptr<IEffect> makeDelay(const DelayDesc&, uint32_t sampleRate, uint32_t channels);

} // namespace eng::audio::rt
