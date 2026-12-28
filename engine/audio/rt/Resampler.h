#pragma once
// Reads the source of a voice at any speed (plan F17 Task 2): pitch and sample rate are one ratio. Linear interpolation, behind a
// 4th-order low-pass when the ratio is above 1. Ratio 1 copies.
#include "audio/rt/Block.h"
#include "audio/rt/fx/Biquad.h"

#include <array>
#include <cstdint>

namespace eng::audio::rt {

// Source frames per output frame.
double resampleRatio(uint32_t sourceRate, uint32_t engineRate, float pitch) noexcept;

// Two of these in a row are a Butterworth low-pass of 4th order. `cutoff` = frequency / sample rate, below 0.5.
std::array<BiquadCoefficients, 2> antiAliasFilter(double cutoff) noexcept;

// As if the input had always been `x`: a filter that is switched on makes no swing.
BiquadState primedState(const BiquadCoefficients&, float x) noexcept;

// Where a position lies in the sound. Positions count on without end; a loop folds them.
uint64_t foldPosition(uint64_t frame, bool loop, uint64_t loopStart, uint64_t loopEnd) noexcept;

struct ResamplerSource {
    SourceView memory; // used when stream is null
    ISourceStream* stream = nullptr;
    uint32_t channels = 1;
    bool loop = false; // a stream loops itself
    uint64_t loopStart = 0, loopEnd = 0;
};

class Resampler {
public:
    static constexpr uint32_t kWorkFrames = 1024; // more than one output frame needs at the largest ratio, 8 x 192000 / 8000

    void start(const ResamplerSource&, uint64_t frame) noexcept;
    void seek(uint64_t frame) noexcept; // a stream was moved already

    // Output frame k is the source `at[k]` frames after the position; at[0] = 0, at[frames] is the new position. `ratio` is the
    // distance from one to the next, or 0 when that changes within the call. Returns how many frames were there: fewer at the
    // end of the source, or when a stream starves, which then waits. `work` holds (kWorkFrames + 1) * channels samples.
    uint32_t render(const double* at, uint32_t frames, double ratio, float* out, float* work) noexcept;
    void skip(double sourceFrames, float* work) noexcept; // the position runs on, nothing is mixed

    double position() const noexcept { return static_cast<double>(base_) + phase_; } // not folded
    bool ended() const noexcept;
    ISourceStream* stream() const noexcept { return source_.stream; } // null = a sound in memory

private:
    uint32_t fetch(float* out, uint32_t frames) noexcept; // the next ones, in order
    void filter(float* samples, uint32_t frames) noexcept;
    void setFilter(double ratio) noexcept;

    ResamplerSource source_;
    uint64_t base_ = 0;                          // frame number of history_[0]
    double phase_ = 0;                           // position - base_
    uint32_t have_ = 0;                          // frames in history_: read from the source, needed again
    std::array<float, 2 * kMaxChannels> history_{};
    std::array<BiquadCoefficients, 2> coefficients_{};
    std::array<std::array<BiquadState, 2>, kMaxChannels> states_{};
    double filterRatio_ = 0; // of coefficients_; 0 = no filter
    bool primed_ = false;    // states_ belong to the signal
};

} // namespace eng::audio::rt
