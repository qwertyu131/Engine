#pragma once
// Compressor, limiter and ducking (plan F17 Task 4). Compressor and limiter have one gain for all channels, from the loudest one,
// so the image does not move.
#include "audio/rt/fx/Effect.h"

#include <optional>

namespace eng::audio::rt {

// `attack` and `release` are time constants: after that time 63 % of the way is done.
std::unique_ptr<IEffect> makeCompressor(const CompressorDesc&, uint32_t sampleRate, uint32_t channels);
// No sample above the ceiling, whatever comes in: the gain is there before the sample that needs it.
std::unique_ptr<IEffect> makeLimiter(const LimiterDesc&, uint32_t sampleRate, uint32_t channels);

// The delay of a limiter, 240 frames at 48 kHz: Audio::outputLatencyFrames.
uint32_t limiterDelayFrames(uint32_t sampleRate) noexcept;

// One per bus, inside the mixer, which ramps between the gains of two blocks. Its gain moves on a line in decibels: down in the
// attack time, back in the release time.
class Ducker {
public:
    void prepare(uint32_t sampleRate) noexcept;
    void set(const std::optional<DuckDesc>&) noexcept; // empty: the gain returns to 1 in the release time
    float gain(float triggerPeak) noexcept;            // once per block, smoothed; exactly 1 at rest

private:
    float blockSeconds_ = 0;
    bool on_ = false;
    float threshold_ = 0; // linear
    float depthDb_ = 0, attack_ = 0, release_ = 0;
    float spanDb_ = 0; // the way that takes the attack or the release time
    float gainDb_ = 0;
};

} // namespace eng::audio::rt
