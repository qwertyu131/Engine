#include "audio/rt/Resampler.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace eng::audio::rt {

namespace {
// The filter delays the signal, more so at a higher ratio. While the ratio moves it follows in small steps, without a jump.
constexpr uint32_t kFilterStep = 16; // output frames
} // namespace

double resampleRatio(uint32_t sourceRate, uint32_t engineRate, float pitch) noexcept {
    return static_cast<double>(pitch) * sourceRate / engineRate;
}

std::array<BiquadCoefficients, 2> antiAliasFilter(double cutoff) noexcept {
    const double w = 2 * std::numbers::pi * cutoff;
    const double sine = std::sin(w), cosine = std::cos(w);
    std::array<BiquadCoefficients, 2> out;
    constexpr std::array kQ{0.54119610014619698, 1.3065629648763766}; // 1 / (2 cos(pi / 8)), 1 / (2 cos(3 pi / 8))
    for (size_t i = 0; i < out.size(); ++i) {
        const double alpha = sine / (2 * kQ[i]);
        const double a0 = 1 + alpha;
        const double b1 = (1 - cosine) / a0;
        out[i] = {static_cast<float>(b1 / 2), static_cast<float>(b1), static_cast<float>(b1 / 2),
                  static_cast<float>(-2 * cosine / a0), static_cast<float>((1 - alpha) / a0)};
    }
    return out;
}

BiquadState primedState(const BiquadCoefficients& c, float x) noexcept {
    return {(1 - c.b0) * x, (c.b2 - c.a2) * x}; // both filters here have gain 1 at 0 Hz
}

uint64_t foldPosition(uint64_t frame, bool loop, uint64_t loopStart, uint64_t loopEnd) noexcept {
    return loop && frame >= loopEnd ? loopStart + (frame - loopStart) % (loopEnd - loopStart) : frame;
}

void Resampler::start(const ResamplerSource& source, uint64_t frame) noexcept {
    source_ = source;
    filterRatio_ = 0;
    seek(frame);
}

void Resampler::seek(uint64_t frame) noexcept {
    base_ = frame;
    phase_ = 0;
    have_ = 0;
    primed_ = false;
}

bool Resampler::ended() const noexcept {
    const auto whole = static_cast<uint64_t>(phase_);
    if (source_.stream) {
        return whole >= have_ && source_.stream->finished();
    }
    return !source_.loop && base_ + whole >= source_.memory.frames;
}

uint32_t Resampler::fetch(float* out, uint32_t frames) noexcept {
    if (source_.stream) {
        return std::min(source_.stream->read(out, frames), frames);
    }
    const uint32_t channels = source_.channels;
    const uint64_t end = source_.loop ? source_.loopEnd : source_.memory.frames;
    uint32_t done = 0;
    while (done < frames) {
        const uint64_t from = foldPosition(base_ + have_ + done, source_.loop, source_.loopStart, source_.loopEnd);
        if (from >= end) {
            break;
        }
        const auto part = static_cast<uint32_t>(std::min<uint64_t>(frames - done, end - from));
        std::copy_n(source_.memory.samples + from * channels, size_t{part} * channels, out + size_t{done} * channels);
        done += part;
    }
    return done;
}

void Resampler::setFilter(double ratio) noexcept {
    if (ratio <= 1) {
        filterRatio_ = 0;
        primed_ = false;
    } else if (ratio != filterRatio_) {
        coefficients_ = antiAliasFilter(0.45 / ratio);
        filterRatio_ = ratio;
    }
}

void Resampler::filter(float* samples, uint32_t frames) noexcept {
    if (filterRatio_ == 0 || frames == 0) {
        return;
    }
    const uint32_t channels = source_.channels;
    for (uint32_t c = 0; c < channels; ++c) {
        std::array<BiquadState, 2> s = states_[c];
        if (!primed_) {
            s = {primedState(coefficients_[0], samples[c]), primedState(coefficients_[1], samples[c])};
        }
        for (uint32_t i = 0; i < frames; ++i) {
            float& x = samples[size_t{i} * channels + c];
            x = s[1].step(coefficients_[1], s[0].step(coefficients_[0], x));
        }
        states_[c] = s;
    }
    primed_ = true;
}

uint32_t Resampler::render(const double* at, uint32_t frames, double ratio, float* out, float* work) noexcept {
    const uint32_t channels = source_.channels;
    const bool constant = ratio > 0;
    if (constant) {
        setFilter(ratio);
    }
    if (ratio == 1 && phase_ == 0) { // a copy, which reads no frame ahead
        const uint32_t old = std::min(have_, frames);
        std::copy_n(history_.data(), size_t{old} * channels, out);
        std::copy(history_.data() + size_t{old} * channels, history_.data() + size_t{have_} * channels, history_.data());
        const uint32_t kept = have_ - old;
        const uint32_t got = old < frames ? fetch(out + size_t{old} * channels, frames - old) : 0;
        base_ += old + got;
        have_ = kept;
        return old + got;
    }

    uint32_t done = 0;
    while (done < frames) {
        // As many output frames as `work` can serve; positions are counted from base_.
        const double origin = phase_ - at[done];
        const uint32_t limit = constant ? frames : std::min(frames, done + kFilterStep);
        uint32_t end = done + 1;
        while (end < limit && origin + at[end] + 2 <= kWorkFrames) {
            ++end;
        }
        if (!constant) {
            setFilter(at[end] - at[end - 1]);
        }
        const double last = origin + at[end - 1];
        const auto lastWhole = static_cast<uint32_t>(last);
        const uint32_t want = lastWhole + (last > lastWhole ? 2 : 1);
        std::copy_n(history_.data(), size_t{have_} * channels, work);
        uint32_t total = have_;
        uint32_t valid = end; // output frames up to here have their source frames
        if (want > have_) {
            float* fresh = work + size_t{have_} * channels;
            const uint32_t got = fetch(fresh, want - have_);
            filter(fresh, got);
            total += got;
            if (total < want) {
                const bool atEnd = !source_.stream || source_.stream->finished();
                std::fill_n(work + size_t{total} * channels, channels, 0.0f); // the last frame fades to 0
                for (valid = done; valid < end; ++valid) {
                    const double x = origin + at[valid];
                    const auto i = static_cast<uint32_t>(x);
                    if (i >= total || (!atEnd && x > i && i + 1 >= total)) {
                        break;
                    }
                }
            }
        }
        for (uint32_t k = done; k < valid; ++k) {
            const double x = origin + at[k];
            const auto i = static_cast<uint32_t>(x);
            const auto f = static_cast<float>(x - i);
            const float* a = work + size_t{i} * channels;
            for (uint32_t c = 0; c < channels; ++c) {
                out[size_t{k} * channels + c] = f == 0 ? a[c] : a[c] + (a[c + channels] - a[c]) * f;
            }
        }
        const double next = origin + at[valid];
        const uint32_t whole = std::min(static_cast<uint32_t>(next), total);
        have_ = total - whole; // at most 2
        std::copy_n(work + size_t{whole} * channels, size_t{have_} * channels, history_.data());
        base_ += whole;
        phase_ = next - whole;
        done = valid;
        if (valid < end) {
            break;
        }
    }
    return done;
}

void Resampler::skip(double sourceFrames, float* work) noexcept {
    const double next = phase_ + sourceFrames;
    const auto whole = static_cast<uint32_t>(next);
    primed_ = false;
    phase_ = next - whole;
    if (!source_.stream) {
        base_ += whole;
        have_ = 0;
        return;
    }
    if (whole < have_) {
        std::copy(history_.data() + size_t{whole} * source_.channels, history_.data() + size_t{have_} * source_.channels,
                  history_.data());
        have_ -= whole;
        base_ += whole;
        return;
    }
    uint32_t left = whole - have_;
    base_ += have_;
    have_ = 0;
    while (left > 0) {
        const uint32_t part = std::min(left, kWorkFrames);
        const uint32_t got = fetch(work, part);
        base_ += got;
        left -= got;
        if (got < part) { // starved: it waits here
            phase_ = 0;
            return;
        }
    }
}

} // namespace eng::audio::rt
