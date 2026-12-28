#pragma once
// Delay with feedback (plan F17 Task 4), and the line that the reverb uses for its pre-delay.
#include "audio/rt/fx/Effect.h"

#include <vector>

namespace eng::audio::rt {

inline constexpr float kMaxDelaySeconds = 4.0f;

// Keeps the last `longest` frames. A new delay fades from the old place to the new one, so there is no step and no change of pitch.
class DelayLine {
public:
    DelayLine(uint32_t longest, uint32_t delay, uint32_t channels, uint32_t rampFrames); // allocates

    void setDelay(uint32_t frames) noexcept; // 1..longest; after the fade that runs now
    void read(float* frame) noexcept;        // what was written `delay` calls ago; 1 = by the last write
    void write(const float* frame) noexcept;
    void clear() noexcept;

private:
    uint32_t bounded(uint32_t frames) const noexcept;
    const float* at(uint32_t delay) const noexcept;

    std::vector<float> ring_;
    uint32_t longest_, channels_, rampFrames_;
    uint32_t next_ = 0; // where the next frame goes
    uint32_t delay_, wanted_, old_;
    uint32_t left_ = 0; // of the fade from old_ to delay_
};

std::unique_ptr<IEffect> makeDelay(const DelayDesc&, uint32_t sampleRate, uint32_t channels);

} // namespace eng::audio::rt
