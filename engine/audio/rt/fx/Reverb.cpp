#include "audio/rt/fx/Reverb.h"

namespace eng::audio::rt {

// Neutral body: F17 Task 4 replaces it.
std::unique_ptr<IEffect> makeReverb(const ReverbDesc& desc, uint32_t sampleRate, uint32_t channels) {
    return makeEffect(desc, sampleRate, channels);
}

} // namespace eng::audio::rt
