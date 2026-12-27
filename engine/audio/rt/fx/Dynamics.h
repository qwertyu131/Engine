#pragma once
// Compressor, limiter and ducking (plan F17 Task 4).
#include "audio/rt/fx/Effect.h"

#include <optional>

namespace eng::audio::rt {

std::unique_ptr<IEffect> makeCompressor(const CompressorDesc&, uint32_t sampleRate, uint32_t channels);
std::unique_ptr<IEffect> makeLimiter(const LimiterDesc&, uint32_t sampleRate, uint32_t channels);

// The delay of a limiter, 240 frames at 48 kHz: Audio::outputLatencyFrames.
uint32_t limiterDelayFrames(uint32_t sampleRate) noexcept;

// One per bus, inside the mixer, which ramps between the gains of two blocks.
class Ducker {
public:
    void prepare(uint32_t sampleRate) noexcept;
    void set(const std::optional<DuckDesc>&) noexcept; // empty: the gain returns to 1 in the release time
    float gain(float triggerPeak) noexcept;            // once per block, smoothed

private:
    uint32_t sampleRate_ = 48000;
    std::optional<DuckDesc> desc_;
    float gainDb_ = 0;
};

} // namespace eng::audio::rt
