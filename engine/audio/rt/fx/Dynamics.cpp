#include "audio/rt/fx/Dynamics.h"

namespace eng::audio::rt {

// Neutral bodies: F17 Task 4 replaces them.
std::unique_ptr<IEffect> makeCompressor(const CompressorDesc& desc, uint32_t sampleRate, uint32_t channels) {
    return makeEffect(desc, sampleRate, channels);
}

std::unique_ptr<IEffect> makeLimiter(const LimiterDesc& desc, uint32_t sampleRate, uint32_t channels) {
    return makeEffect(desc, sampleRate, channels);
}

uint32_t limiterDelayFrames(uint32_t) noexcept {
    return 0;
}

void Ducker::prepare(uint32_t sampleRate) noexcept {
    sampleRate_ = sampleRate;
    gainDb_ = 0;
}

void Ducker::set(const std::optional<DuckDesc>& desc) noexcept {
    desc_ = desc;
}

float Ducker::gain(float) noexcept {
    return 1;
}

} // namespace eng::audio::rt
