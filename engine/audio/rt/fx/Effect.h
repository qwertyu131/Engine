#pragma once
// What the mixer needs from an effect, and the sample hygiene of the callback (plan F17 Task 4).
#include <engine/audio/Types.h>

#include <cstdint>
#include <memory>

namespace eng::audio::rt {

class IEffect {
public:
    virtual ~IEffect() = default;
    // Parameters ramp, without a step in the signal. A description of another kind of effect is ignored.
    virtual void set(const EffectDesc&) noexcept = 0;
    virtual void process(float* interleaved, uint32_t frames, uint32_t channels) noexcept = 0; // at most kBlockFrames
    virtual void reset() noexcept = 0;                                                         // forgets the signal, keeps the parameters
};

// Allocates here, never later. Never null. The master limiter is a LimiterDesc effect that the mixer makes for itself.
std::unique_ptr<IEffect> makeEffect(const EffectDesc&, uint32_t sampleRate, uint32_t channels);

// Replaces NaN and infinity by 0 and returns how many there were (Counters::badSamples). The mixer calls it for each bus that has
// effects, before the first one, and for the master.
uint32_t cleanSamples(float* samples, uint32_t count) noexcept;

// Flushes denormal numbers to zero on this thread and restores the old state. Renderer::render holds one.
class DenormalScope {
public:
    DenormalScope() noexcept;
    ~DenormalScope();
    DenormalScope(const DenormalScope&) = delete;
    DenormalScope& operator=(const DenormalScope&) = delete;

private:
    uint64_t old_ = 0;
};

} // namespace eng::audio::rt
