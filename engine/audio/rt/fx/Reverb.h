#pragma once
// Reverb: a feedback delay network (plan F17 Task 4). One room for all channels: what one channel gets is heard on every channel,
// each time with other signs, so left and right differ. The LFE channel of 5.1 and 7.1 neither feeds nor gets it.
#include "audio/rt/fx/Effect.h"

namespace eng::audio::rt {

std::unique_ptr<IEffect> makeReverb(const ReverbDesc&, uint32_t sampleRate, uint32_t channels);

} // namespace eng::audio::rt
