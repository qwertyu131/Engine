#include "audio/rt/fx/Biquad.h"

#include "audio/rt/Block.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>

namespace eng::audio::rt {
namespace {

// Double: a low corner frequency puts the poles so close to 1 that single precision moves it.
using Coefficients = BasicBiquadCoefficients<double>;
using State = BasicBiquadState<double>;

constexpr uint32_t kPartFrames = 16; // while the parameters move, the coefficients are computed this often

FilterDesc clamped(FilterDesc d, uint32_t sampleRate) noexcept {
    d.hz = std::clamp(d.hz, 1.0f, 0.49f * static_cast<float>(sampleRate));
    d.q = std::clamp(d.q, 0.01f, 1000.0f);
    d.gainDb = std::clamp(d.gainDb, -60.0f, 60.0f);
    return d;
}

Coefficients design(const FilterDesc& d, double sampleRate) noexcept {
    const double w = 2 * std::numbers::pi * d.hz / sampleRate;
    const double cosine = std::cos(w);
    const double alpha = std::sin(w) / (2.0 * d.q);
    const double a = std::pow(10.0, d.gainDb / 40.0);
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1 + alpha, a1 = -2 * cosine, a2 = 1 - alpha;
    switch (d.type) {
    case FilterDesc::Type::LowPass:
        b1 = 1 - cosine;
        b0 = b2 = b1 / 2;
        break;
    case FilterDesc::Type::HighPass:
        b1 = -(1 + cosine);
        b0 = b2 = -b1 / 2;
        break;
    case FilterDesc::Type::BandPass: // 0 dB at the centre
        b0 = alpha;
        b2 = -alpha;
        break;
    case FilterDesc::Type::Notch:
        b1 = a1;
        b2 = 1;
        break;
    case FilterDesc::Type::Peak:
        b0 = 1 + alpha * a;
        b1 = a1;
        b2 = 1 - alpha * a;
        a0 = 1 + alpha / a;
        a2 = 1 - alpha / a;
        break;
    case FilterDesc::Type::LowShelf:
    case FilterDesc::Type::HighShelf: {
        const double sign = d.type == FilterDesc::Type::LowShelf ? 1 : -1; // the high shelf mirrors the frequency
        const double c = sign * cosine;
        const double root = 2 * std::sqrt(a) * alpha;
        b0 = a * ((a + 1) - (a - 1) * c + root);
        b1 = sign * 2 * a * ((a - 1) - (a + 1) * c);
        b2 = a * ((a + 1) - (a - 1) * c - root);
        a0 = (a + 1) + (a - 1) * c + root;
        a1 = sign * -2 * ((a - 1) + (a + 1) * c);
        a2 = (a + 1) + (a - 1) * c - root;
        break;
    }
    }
    return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

Coefficients mix(const Coefficients& a, const Coefficients& b, double t) noexcept {
    return {std::lerp(a.b0, b.b0, t), std::lerp(a.b1, b.b1, t), std::lerp(a.b2, b.b2, t), std::lerp(a.a1, b.a1, t),
            std::lerp(a.a2, b.a2, t)};
}

class Filter final : public IEffect {
public:
    Filter(const FilterDesc& desc, uint32_t sampleRate)
        : sampleRate_(sampleRate), to_(clamped(desc, sampleRate)), from_(to_), now_(design(to_, sampleRate)) {}

    void set(const EffectDesc& desc) noexcept override {
        if (const auto* d = std::get_if<FilterDesc>(&desc)) {
            next_ = clamped(*d, sampleRate_); // after the move that runs now
        }
    }

    void process(float* samples, uint32_t frames, uint32_t channels) noexcept override {
        for (uint32_t at = 0; at < frames;) {
            if (left_ == 0 && next_) {
                from_ = to_;
                to_ = *next_;
                next_.reset();
                left_ = length();
            }
            if (left_ == 0) {
                filter(samples + size_t{at} * channels, frames - at, channels, {0, 0, 0, 0, 0});
                return;
            }
            const uint32_t part = std::min({kPartFrames, frames - at, left_});
            left_ -= part;
            const Coefficients target = left_ == 0 ? design(to_, sampleRate_) : between(1 - static_cast<double>(left_) / length());
            const double n = part;
            filter(samples + size_t{at} * channels, part, channels,
                   {(target.b0 - now_.b0) / n, (target.b1 - now_.b1) / n, (target.b2 - now_.b2) / n, (target.a1 - now_.a1) / n,
                    (target.a2 - now_.a2) / n});
            now_ = target;
            at += part;
        }
    }

    void reset() noexcept override { states_.fill({}); }

private:
    uint32_t length() const noexcept { return effectRampFrames(sampleRate_); }

    // The parameters move, not the coefficients: those of two far frequencies have a resonance half way.
    Coefficients between(double t) const noexcept {
        FilterDesc d = to_;
        d.hz = static_cast<float>(from_.hz * std::pow(double{to_.hz} / from_.hz, t));
        d.q = static_cast<float>(from_.q * std::pow(double{to_.q} / from_.q, t));
        d.gainDb = static_cast<float>(std::lerp(double{from_.gainDb}, double{to_.gainDb}, t));
        const Coefficients target = design(d, sampleRate_);
        if (from_.type == to_.type) {
            return target;
        }
        d.type = from_.type;
        return mix(design(d, sampleRate_), target, t);
    }

    void filter(float* samples, uint32_t frames, uint32_t channels, const Coefficients& step) noexcept {
        const bool moves = left_ > 0 || step.b0 != 0 || step.b1 != 0 || step.b2 != 0 ||
                           step.a1 != 0 || step.a2 != 0;
        for (uint32_t c = 0; c < channels; ++c) {
            State s = states_[c];
            Coefficients k = now_;
            float* x = samples + c;
            for (uint32_t i = 0; i < frames; ++i, x += channels) {
                if (moves) {
                    k = {k.b0 + step.b0, k.b1 + step.b1, k.b2 + step.b2, k.a1 + step.a1, k.a2 + step.a2};
                }
                *x = static_cast<float>(s.step(k, *x));
            }
            states_[c] = s;
        }
    }

    uint32_t sampleRate_;
    FilterDesc to_, from_;
    std::optional<FilterDesc> next_;
    uint32_t left_ = 0; // frames of the move from from_ to to_
    Coefficients now_;
    std::array<State, kMaxChannels> states_;
};

} // namespace

BiquadCoefficients biquadCoefficients(const FilterDesc& desc, uint32_t sampleRate) noexcept {
    const Coefficients c = design(clamped(desc, sampleRate), sampleRate);
    return {static_cast<float>(c.b0), static_cast<float>(c.b1), static_cast<float>(c.b2), static_cast<float>(c.a1),
            static_cast<float>(c.a2)};
}

std::unique_ptr<IEffect> makeFilter(const FilterDesc& desc, uint32_t sampleRate, uint32_t) {
    return std::make_unique<Filter>(desc, sampleRate);
}

} // namespace eng::audio::rt
