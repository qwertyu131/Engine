#pragma once
// What the mixer needs from an effect, and the sample hygiene of the callback (plan F17 Task 4).
#include <engine/audio/Types.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace eng::audio::rt {

class IEffect {
public:
    IEffect() noexcept { alive_.fetch_add(1, std::memory_order_relaxed); }
    virtual ~IEffect() { alive_.fetch_sub(1, std::memory_order_relaxed); }
    IEffect(const IEffect&) = delete;
    IEffect& operator=(const IEffect&) = delete;
    static uint32_t alive() noexcept { return alive_.load(std::memory_order_relaxed); } // in the process: the tests of the owner

    // Parameters ramp, without a step in the signal. A description of another kind of effect is ignored.
    virtual void set(const EffectDesc&) noexcept = 0;
    virtual void process(float* interleaved, uint32_t frames, uint32_t channels) noexcept = 0; // at most kBlockFrames
    virtual void reset() noexcept = 0; // forgets the signal, keeps the parameters

private:
    static inline std::atomic<uint32_t> alive_{0};
};

// Allocates here, never later. Never null. The parameters are clamped to their range; they must be finite. Finite samples up to
// kLargestSample leave a finite state behind, so no effect stays silent because of one bad sample. The master limiter is a
// LimiterDesc effect that the mixer makes for itself.
std::unique_ptr<IEffect> makeEffect(const EffectDesc&, uint32_t sampleRate, uint32_t channels);

inline constexpr float kLargestSample = 1e30f; // 600 dB; a filter behind it would make infinity

// Replaces NaN, infinity and all beyond kLargestSample by 0 and returns how many there were (Counters::badSamples). The mixer
// calls it before each effect of a bus, and for the master.
uint32_t cleanSamples(float* samples, uint32_t count) noexcept;

// A change of a parameter takes 10 ms, as everywhere in the mixer.
inline uint32_t effectRampFrames(uint32_t sampleRate) noexcept {
    return std::max(sampleRate / 100, 1u);
}

inline float clampGain(float gain) noexcept { // wet and dry
    return std::clamp(gain, 0.0f, 16.0f);
}

// N parameters that move to new values together, one step per frame.
template <size_t N>
class Glide {
public:
    using Values = std::array<float, N>;

    explicit Glide(const Values& values) noexcept : now_(values), to_(values) {}

    void moveTo(const Values& values, uint32_t frames) noexcept { // from the values of now
        to_ = values;
        left_ = frames;
        for (size_t i = 0; i < N; ++i) {
            step_[i] = (to_[i] - now_[i]) / static_cast<float>(frames);
        }
    }
    const Values& next() noexcept { // of the next frame; the last one of a move has exactly the target
        if (left_ > 0) {
            --left_;
            for (size_t i = 0; i < N; ++i) {
                now_[i] = left_ == 0 ? to_[i] : now_[i] + step_[i];
            }
        }
        return now_;
    }

private:
    Values now_, to_, step_{};
    uint32_t left_ = 0;
};

// For the input of an effect. Where DenormalScope can do nothing (WebAssembly), the feedback in an effect that gets silence would fade
// into denormal numbers and cost up to eight times the time; this gives it something to settle at. Elsewhere it does nothing.
void keepNormal(float* samples, uint32_t count) noexcept;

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
