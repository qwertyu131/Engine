#pragma once
// Reverb: a feedback delay network (plan F17 Task 4).
#include "audio/rt/fx/Effect.h"

namespace eng::audio::rt {

std::unique_ptr<IEffect> makeReverb(const ReverbDesc&, uint32_t sampleRate, uint32_t channels);

} // namespace eng::audio::rt
